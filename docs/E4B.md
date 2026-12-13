# E4b — Live scripts, material reload, and shaded scene preview

Implemented and locally verified on macOS, 2026-12-12, after reconciling
Claude's E2/E3/E4 branch into `main`. The integration merge is `0e8c18f`.
The independent `codex/e2-overlap-checkpoint` remains available; its useful
scene-save symlink rejection is retained, with a regression. Claude's
engine-agnostic scene interfaces, inspector and journal remain the baseline.

## Using live reload

1. Import a `.sage` or `.sagescript` source. The project stores it as a
   `script` asset. Choose it in the Scene panel's startup-script selector;
   the optional `startup_script` asset ID is saved in the existing version-1
   `.sagelab` manifest. Old manifests continue to open. Removing the selected
   script clears the startup selection without deleting its source.
2. Define `main()` and start Play. This is the packaged SDK's existing SAGE
   scripting language; Lua support has not been introduced.
3. Keep **Live reload** enabled and save an external source edit. Script
   globals and the generation number are visible in the Scene panel. Status,
   Activity and CLI output report success or the compiler diagnostic.
4. Select a `.mat.ini` source from the preview-material selector. The first
   named material in that source shades the preview. Saved changes trigger an
   asynchronous incremental build with the project's pinned SDK and toolchain.
   A successful build upserts that named material in SAGE's material library;
   the handle remains stable when its name stays the same.

A minimal startup script:

```text
let count = 0;
fn main() {
    while (1) {
        count = count + 1;
        yield;
    }
}
```

The host registers `tick()` and `push("canonical-entity-guid", x, y, z)`.
Push values are impulses in N·s, matching SAGE physics. Mutating natives are
available inside running fibers, not during top-level initialization. Native
arguments and failures are checked without throwing across the C boundary.
The VM's instruction/fiber limits remain in force. Each scripted step keeps
an engine snapshot and restores it if a script/native fails; playback pauses
with the previous state intact. Stopping still leaves the edit world and its
journal unchanged.

## Code changes and deterministic replay

Script VM globals and fiber state participate in SAGE's simulation snapshots.
A reload compiles and initializes a candidate VM, verifies its entry, and
copies existing globals whose names and types still match. New globals use
their new defaults; running fibers restart at `main()`.

Only after validation does the session replace its VM and replay log. A code
change starts a **new replay epoch at the shown tick**: old snapshots contain
instruction pointers for the previous program and cannot safely cross that
boundary. The old recorded past/future is discarded, with an explicit status
message. The absolute simulation tick is preserved, while the new log uses
relative ticks so a reload between normal keyframe boundaries remains seekable.
Compilation, missing-entry and epoch-allocation failures preserve the old VM
and recording. Material changes affect the preview, so they do not reset physics
or its replay log.

Source polling hashes content on a background worker at roughly 500 ms
intervals, including edits that preserve file size and mtime. Project-generation
checks discard results from a previously open project. Sources are limited to
1 MiB for live reload; path checks reject missing files and symlink components.
Each failed version reports once and a subsequent edit can recover. Turning
live reload off ignores changes until it is enabled and another edit is saved.

## Engine rendering and boundary

The primary SDK-backed scene view now draws real indexed triangles through
SAGE's GPU ABI on the same Vulkan device as the editor UI. It has an offscreen
RGBA8 color attachment, D32 depth testing, perspective camera, box/sphere/capsule
geometry, and the existing grid, selection and gizmo overlays. Physics dimensions
are explicit and do not inherit transform scale, matching SAGE's collider rules.
Other collider types currently use a box proxy; render-bound entities without a
collider use a unit box.

The original MPL-2.0 editor shaders implement a small metallic/roughness GGX
preview with directional light, ambient fill, emissive contribution and tone
mapping. Parameters come from SAGE's conversion of the cooked SAGEMTL1
material. This is an authoring preview, with a defined subset: base color,
metallic, roughness, emissive and AO. Texture sampling, transparency/transmission,
the full unified BSDF, shadows and imported mesh/material-slot bindings remain
asset/rendering work. No equivalence to the complete `sage_render3d` renderer
is claimed.

`glslc` compiles the editor shaders to Vulkan-1.2 SPIR-V during the Lab build.
They ship as editor resources and require no engine source checkout. The
compiler is a build dependency only. Without it, wireframe editing remains
available and the shaded adapter reports why it is unavailable.

The SDK-free workspace can display SAGE's CPU Ink material proxies. Ink's
fallback shades bounding proxies rather than exact mesh triangles; this view
is labeled **INK PROXIES** and its tooltip explains the difference. It is
bounded to 640 px on either edge. The SDK-backed GPU view is sampled directly,
without scene-image CPU readback/upload.

All runtime APIs are dynamically resolved from the pinned, hash-validated SDK.
Frozen, editor-owned declarations are compared to the installed headers before
use. No SAGE header, static archive or source is added to Lab's compile inputs.
Preview shaders and editor code do not enter exported games.

GPU resources remain alive until the consuming frame finishes. Texture
retirement happens at frame boundaries. The camera UBO currently uses one
in-flight authoring frame, with a device-idle boundary before updates; a UBO
ring and instanced submissions are future performance upgrades.

## Verification

At E4b, the configured suite passed **15/15**, including the optional desktop
integration test, in normal and AddressSanitizer/UndefinedBehaviorSanitizer
builds. [E4c](E4C.md) extends this coverage to game input.
The 13 reconciled suites still cover SDK ingestion, viewports, projects,
thumbnails, scene/journal behavior, reflection and replay. Added coverage includes:

- Script globals and fiber state seek back byte-identically; malformed code,
  missing entry functions, invalid native initialization and runtime native
  failures preserve the previous state. Valid reload preserves compatible
  globals and seeks correctly after a non-keyframe-aligned epoch change.
- A script applies an actual physics impulse through the host native.
- Content polling detects an edit with unchanged size/mtime.
- A real material build changes CPU and GPU pixels, keeps the named handle,
  survives a rejected material lookup, and renders after resize.
- Shared-device Vulkan readback distinguishes boxes, spheres and capsules,
  verifies a second independent viewport, and confirms that a fully hidden
  object does not change the depth-tested image.
- The shipping editor opens a disposable project and paused play session,
  notices source edits, reloads valid code, rejects bad code, recovers, reloads
  a material with the same handle, and exits cleanly after **600 Vulkan frames**.

Run the SDK suites using `scripts/build.sh`, or enable the desktop test:

```sh
cmake -S . -B build -DSAGELAB_TEST_EDITOR_GUI=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

`SAGELAB_TEST_SAGE_SDK_ZIP` must point at a compatible packaged SDK. Desktop
integration is optional because general CI hosts may lack a desktop renderer.
The local Mac was locked during native computer-use QA; direct mouse/keyboard
interaction remains unverified. Bounded screenshot runs and the shipping-binary
reload test ran successfully. Hosted/published-artifact CI still awaits a
published pack and was not triggered.

## Remaining work

- Game-input capture/forwarding and recorded playback landed in [E4c](E4C.md).
  That follow-up also wraps the last applied input in Lab keyframes because
  the SDK's composite simulation snapshot does not include it.
- Imported meshes, asset GUID bindings/material slots, textures and the complete
  material renderer; these connect to E5's asset/material authoring work.
- Live structural edits/spawning and arbitrary component mutations while playing,
  with replay-safe events and physics re-registration.
- A real game-project dogfood pass beyond disposable regression/review scenes.
- Interactive native QA when an unlocked desktop is available.
