# Mochi Club — powered by SAGE·Lab

**Mochi Club** (餅部, read **mochibu**), *powered by SAGE·Lab*, is a standalone
desktop editor and designer for visually authoring scenes, materials, assets,
scripts, sequences, and game builds.

It is maintained as a **separate project** from [SAGE](https://github.com/crux161/sage).
**SAGE is NEVER embedded or statically compiled into SAGE-Lab.** Instead,
SAGE-Lab provides a **Settings / Preferences UI** that ingests, inspects, and
validates versioned engine SDK `.zip` bundles (starting with
`sage-sdk-<ver>-<triple>.zip` via `sage-sdk.json` + SHA-256 content hashes) and
loads the selected engine version dynamically at runtime (`dlopen()` of
`libsage_sdk.dylib` / `libsage_pack_shared.dylib` + SDK CLI tools). This lets
creators maintain multiple versions of SAGE — and other engines over time —
side-by-side without ever rebuilding the editor.

The exact same Settings / Preferences ingestion & inspection model applies to
**host and cross-compilation toolchains** (such as **NIMBUS / KUMO**
cross-toolchains via `NIMBUS-SDK.json` / `versions.json`), enabling project
builds and exports across desktop and custom target platforms.

> **Status:** E0–E3 and E4's play-in-editor and deterministic timeline are
> implemented and locally validated on macOS:
> docking app, SDK/toolchain Preferences, verified ZIP import, dynamic
> engine/build-library loading, two shared-device Vulkan viewports, `.sagelab`
> projects, an asset browser with source thumbnails, dependency-tracked
> incremental asset builds, and SAGEBIN1 scene editing (GUID selection, an
> outliner, move/rotate/scale gizmos with grid snapping, and an undo journal
> whose undo returns byte-identical saves), and inspector panels generated from
> SAGE's schema reflection for project schema files and scene components, and
> play-in-editor over SAGE's deterministic replay (pause, single-step, scrub to
> any recorded tick, resume from a chosen tick), startup scripts with safe live
> reload, and material reloads in a depth-tested SAGE Vulkan scene preview.
> Published-SDK CI is wired through a
> URL + SHA-256 workflow dispatch; a hosted run still needs a published pack.
> See [E0](docs/E0.md), [E1](docs/E1.md), [E2](docs/E2.md), [E3](docs/E3.md), [E4](docs/E4.md), [E4b](docs/E4B.md), [E4c](docs/E4C.md),
> [editor direction](docs/EDITOR_DIRECTION.md), and [SEED.md](SEED.md).

The authoring direction combines Flax-inspired game-making workflows with
Blender-like workspaces and interactions, using an original implementation.
A reusable node canvas is a core part of the planned material and scripting
tools. See [editor direction](docs/EDITOR_DIRECTION.md) for the scope and the
commercial/console integration boundaries.

**NodoUI** is the editor's visual language: restrained graphite and sage,
deliberate spacing, M PLUS 2 typography, M PLUS 1 Code for code and precise data,
Geist Pixel for small supporting text, and Phosphor icons. Its compact command
shelf and `Cmd+K` command search expose the available tools.
**Preferences → Appearance** provides Balanced/Compact
density and font specimens. See the [NodoUI specification](docs/NODOUI.md).

## Design Principles

- **Strict one-way dependency & zero embedding:** `Editor -> ingested Engine SDK zip`
  at runtime; **SAGE is NEVER embedded into SAGE-Lab** and `Engine -> Editor`
  never exists.
- **Runtime SDK `.zip` ingestion & multi-version registry:** Users import
  published engine SDK `.zip` packs via **Settings / Preferences**. SAGE-Lab
  inspects `sage-sdk.json`, verifies ABI compatibility and SHA-256 integrity,
  and maintains a versioned local SDK registry supporting multiple versions of
  the same engine (or additional engine backends).
- **Configurable host & cross-toolchains:** Toolchains (host C/C++ compilers,
  `glslc`, and cross-toolchains such as **NIMBUS / KUMO**) are ingested,
  inspected, and configured through the same Settings / Preferences UI rather
  than hardcoded into the editor.
- **Engine-agnostic core:** Editor panels (`viewport`, `inspector`,
  `asset_browser`, `timeline`, `export`) interact with abstract interfaces in
  `src/engine/`; engine-specific runtime adapters live under `src/backends/`
  (starting with `src/backends/sage/` dynamically loading `libsage_sdk` /
  `libsage_pack_shared`).
- **In-process dynamic authoring:** Loaded engine SDK shared libraries run
  in-process for responsive gizmo interaction, live material/script reload, and
  deterministic timeline scrubbing without IPC overhead — while staying 100%
  decoupled from the `sage-lab` binary at compile time.
- **Clean export boundary:** Exported games are built using a configured
  toolchain + engine SDK's static archives and permissive runtime player —
  **no SAGE-Lab object code ships in exported builds**.
- **Socket, not bridge (console export):** Console export is dispatched through
  an external plugin registry. No NDA-gated console SDK code lives in this
  public repository.

## Initial Stack

| Layer | Choice | License | Notes |
| --- | --- | --- | --- |
| Language | C++17 | — | Loads engine SDK C99 ABIs dynamically via `dlopen()` / `dlsym()` |
| Desktop UI | Dear ImGui (`docking` branch) | MIT | Vendored submodule (`third_party/imgui`) |
| Windowing & Input | SDL3 | zlib | Vendored submodule (`third_party/SDL`), optional system override |
| Build System | CMake (3.20+) | BSD-3 | macOS-first delivery; cross-platform-ready architecture |
| Engine SDKs | Versioned `.zip` packs (SAGE first: `sage-sdk-*.zip`) | Apache-2.0 (SAGE) | Ingested & inspected at runtime via Settings / Preferences (never embedded) |
| Toolchains | Host & cross-toolchain packs (e.g., NIMBUS / KUMO) | — | Ingested & inspected at runtime via Settings / Preferences |
| Project Format | `.sagelab` (JSON) | — | Git-diffable project manifest pinning engine SDK & toolchain IDs |

## Repository Layout

```text
sage-lab/
├── CMakeLists.txt          # Top-level CMake foundation
├── LICENSE                 # Mozilla Public License 2.0 (MPL-2.0)
├── README.md
├── SEED.md                 # Original SAGE-Lab editor proposal
├── cmake/                  # CMake helper modules and SDK finders
├── docs/                   # Architecture notes and specs
├── plugins/                # First-party MPL-2.0 plugins
├── src/
│   ├── app/                # Main loop, dock layout, command routing
│   ├── core/               # JSON and transform math shared by the editor
│   ├── engine/             # Engine-agnostic host, SDK and scene interfaces
│   ├── backends/
│   │   └── sage/           # In-process SAGE SDK pack adapter
│   ├── project/            # .sagelab manifest, scene documents, command journal
│   ├── asset_browser/      # Asset database view, thumbnails, import
│   ├── viewport/           # Scene view, camera, gizmos, outliner & entity inspector
│   ├── inspector/          # Schema-driven reflective property panels
│   ├── timeline/           # Deterministic replay scrubbing
│   ├── material_editor/    # Material parameter/graph authoring & previews
│   ├── build/              # Incremental asset-build integration
│   └── export/             # Export pipeline + console plugin registry
├── tests/                  # Headless validation, compatibility & journal tests
└── third_party/            # Vendored permissive submodules (ImGui, SDL3)
```

## Getting Started

### Clone with Submodules

```sh
git clone --recursive <repo-url> sage-lab
```

If already cloned without submodules:

```sh
git submodule update --init --recursive
```

### Prerequisites (macOS-first)

- CMake 3.20+ and Ninja (recommended)
- C++17 toolchain (Xcode Command Line Tools or LLVM Clang)
- LibArchive, OpenSSL Crypto and json-c
- Vulkan headers + MoltenVK for SAGE viewports (an SDK-free setup window also
  builds with Vulkan disabled)
- At runtime (never compile-time): a published `sage-sdk-<ver>-<triple>.zip`
  bundle imported through **Settings / Preferences -> Engine SDKs**, plus any
  desired host or cross-toolchains (e.g., NIMBUS/KUMO) imported through
  **Settings / Preferences -> Toolchains**.

### Configure (Standalone — Zero Embedded Engine)

```sh
brew install cmake ninja libarchive openssl json-c vulkan-headers vulkan-loader molten-vk shaderc
cmake -S . -B build -G Ninja \
  -DCMAKE_PREFIX_PATH="$(brew --prefix libarchive);$(brew --prefix openssl);$(brew --prefix json-c)"
cmake --build build --parallel
./build/sage-lab.app/Contents/MacOS/sage-lab
```

Open **Mochi Club → Preferences…** (`Cmd+,`) to import an SDK ZIP, inspect its
formats/capabilities, and choose **Use SDK**. The editor remembers the selected
engine, toolchain and dock layout. **View → Reset workspace** restores the
initial workspace. Toolchains can be registered from installed NIMBUS/KUMO
directories, a `sagelab-toolchain.json` folder, or explicit host compiler paths.

Create a project with **File → New project…** (`Cmd+N`), import sources with
**Import asset…**, and cook them with **Build assets** (`Cmd+B`). The
`.sagelab` manifest pins the selected engine SDK and toolchain, and builds
rebuild only the chunks whose sources changed. Headless check:
`sage-lab --build-assets /path/to/project.sagelab` — see [E1 notes](docs/E1.md).

Create a scene with **File → New scene…** or open one by double-clicking it in
Assets (`--scene <name>` opens one on launch). Add entities from the Scene pane,
drag them onto each other to parent them, and pick them in the scene view.
`Q`/`W`/`E`/`R` switch between select, move, rotate and scale gizmos, the magnet
toggles grid snapping (`Ctrl`/`Cmd` inverts it while dragging), and
`F`/`Home` frame the selection or the whole scene. Every edit is one undo step
(`Cmd+Z`, `Cmd+Shift+Z`). `Cmd+S` writes the engine's canonical SAGEBIN1 bytes,
so undoing back to the last save produces no diff — see [E2 notes](docs/E2.md).

Schema files (`.ini` assets) and entity components open in a generated
Inspector: SAGE compiles the file and reports each field's type, range, units,
enum or flag names, tooltip and category, and the panel is built from that —
no per-type UI code. The engine validates every value, edits undo one gesture
at a time, and saving a schema rewrites only the changed values (comments and
annotations stay put) before SAGE recompiles it to confirm the result
(`--asset <name>` opens one on launch; `--scene <name> --entity <label>`
selects an entity) — see [E3 notes](docs/E3.md).

Play (`Cmd+P`, or the button under the scene view) simulates a copy of the
open scene with the engine's physics at its fixed tick; the edited scene is
untouched, so stopping (`Cmd+Shift+P`) returns to it exactly. While playing,
the hierarchy and Inspector show the simulation live and read-only, and the
Inspector can push a selected body. Every tick is recorded: drag the timeline
or step (`Cmd+[`, `Cmd+]`) to inspect any recorded tick bit for bit, play to
replay the recording and continue past it, or choose **Resume here** to
discard the recorded future and simulate a new one from that tick. Pushes are
recorded too, so rewinding replays them exactly (`--play <ticks>`, `--push`
and `--seek` script this on launch) — see [E4 notes](docs/E4.md).

Import `.sage` or `.sagescript` files and choose a startup script in the Scene
panel. The current SDK runs SAGE's own `let` / `fn` language, not Lua; its entry
is `main()`. **Live reload** watches saved source changes, keeps compatible
globals, and starts a new replay epoch when code changes. Select a material in
the same panel to shade the scene's collider geometry; changes rebuild through
the pinned SDK and preserve named material handles. **PBR preview** uses the
shared SAGE Vulkan device with original editor shaders (built with `glslc`,
from `shaderc`). The SDK-free view uses explicitly labeled Ink proxies.
See [E4b](docs/E4B.md) for examples and verification.

While Play is simulating at the recording head, choose **Capture game input**
(or `Cmd/Ctrl+Enter`). Keyboard, mouse and one gamepad then feed the fixed
simulation ticks. `Escape`, an outside click or window focus loss returns
control to the editor. Pause and scrubbing release capture; replay uses the
recorded input even if live devices change. See [E4c](docs/E4C.md) for controls,
script input reads, edge semantics and remaining E4 work.

For a runtime check against an external packaged artifact:

```sh
cmake -S . -B build -DSAGELAB_TEST_SAGE_SDK_ZIP=/path/to/sage-sdk-version-target.zip
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Use `--help` for CLI validation, runtime smoke tests, registry overrides and
bounded GUI runs. [E0 notes](docs/E0.md) describe the ABI contract and limits.

Useful CMake options:

| Option | Default | Description |
| --- | --- | --- |
| `SAGELAB_USE_SYSTEM_SDL3` | `OFF` | Use a preinstalled system SDL3 (`find_package(SDL3)`) instead of building `third_party/SDL` |
| `SAGELAB_ENABLE_VULKAN` | `ON` | Include Dear ImGui's Vulkan backend (`imgui_impl_vulkan`) when Vulkan headers are found |
| `SAGELAB_TEST_EDITOR_GUI` | `OFF` | Enable the optional shipping-editor live-reload test (needs a desktop renderer and a packaged SDK) |
| `SAGELAB_BUILD_TESTS` | `ON` | Enable importer/toolchain regression tests (Python 3 required) |
| `SAGELAB_TEST_SAGE_SDK_ZIP` | `""` | Optional path to a packaged `sage-sdk-*.zip` used **only** by runtime ingestion integration tests (never linked into `sage-lab`) |

## Planned Milestones

Detailed exit criteria live in [SEED.md](SEED.md) (§8):

- **E0 — Implemented; published-artifact CI run pending:** SDL3 + ImGui docking window, SDK/toolchain Preferences, verified ZIP import, persistent multi-version registry, dynamic SAGE and build-library loading, two cleared Vulkan viewports, importer regressions and a published-SDK CI workflow.
- **E1 — Implemented and locally validated:** `.sagelab` manifest (pinning engine SDK & toolchain IDs), asset database with source thumbnails, incremental asset rebuilds via dynamic `libsage_pack_shared`, import flow.
- **E2 — Implemented and locally validated:** SAGEBIN1 scenes through the S3 entity ABI, stable GUID selection, outliner with reparenting, translate/rotate/scale gizmos, grid/snap, and a command journal (move, reparent, create, delete, property edit) whose undo and redo restore byte-identical scenes.
- **E3 — Implemented and locally validated:** Inspector panels generated from S4 schema metadata (types, ranges, units, enums, flags, tooltips, categories, display hints) with engine-side validation, for project schema INIs (saved by rewriting only changed values, then recompiled to verify) and scene components (undo to byte-identical scenes).
- **E4 — Play, timeline and live reload implemented; authoring limits documented:** In-process play/pause/stop, live inspection, recorded pushes, rewind/resume, SAGE script assets and global-preserving reload epochs, ID-preserving material reload in a shared-device Vulkan preview, and captured keyboard/mouse/gamepad input with deterministic replay. See [E4b](docs/E4B.md) and [E4c](docs/E4C.md) for limits and remaining asset-rendering, live-mutation and dogfood work.
- **E5 — Asset & material editors:** Material, texture, audio bank, schema, and volume authoring views.
- **E6 — Export pipeline & console plugin registry:** Standalone game packaging using configured host/cross-toolchains (e.g., NIMBUS/KUMO), external console plugin dispatch, license manifest gate.

## Upstream Engine Prerequisites (SAGE)

Status of upstream SAGE prerequisites (see `sage/docs/ROADMAP.md` S0–S6):

1. **[Done — S0]** Versioned SDK install pack & `.zip` bundle (`sage-sdk.json`, SHA-256 manifest, headers, static libs, loadable `libsage_sdk.dylib` / `libsage_pack_shared.dylib`, `bin/sage_pack`).
2. **[Done — S0]** Explicit top-level permissive `LICENSE` (Apache-2.0) and license/reverse-dependency CI gate in SAGE.
3. **[Done — S1]** Native Vulkan device/texture interop, multi-viewport/offscreen output textures, multi-swapchain handles, external SDL3 window hooks, and desktop authoring vs. KUMO 128 MiB VRAM budget separation.
4. **[Done — S2]** `libsage_pack` incremental build library with dependency/hash cache, delta patch overlays, deduplicated codecs, and `SAGEPAK2` entry/cold-trailer enumeration.
5. **[Done — S3]** Persistent `SageGuid` identifiers, entity hierarchy, labels/tags, ray picking, and `SAGEBIN1` scenes (used by E2).
6. **[Done — S4]** Editor-reflective `SAGEBIN1` schema metadata (`SCHM` + strippable `META` chunk) (used by E3).
7. **[Done — S5]** PIE sim/render split & unified deterministic replay snapshots (used by E4).
8. **[Planned — S6]** Formalized `SageConsoleOps` platform-layer vtable & standalone `sage_player` (unblocks E6).

## Licensing

- **SAGE-Lab / Mochibu** source files are licensed under the **Mozilla Public
  License 2.0 (MPL-2.0)** — see [LICENSE](LICENSE). File-level copyleft keeps
  modifications to the editor itself open while allowing linkage against
  permissive engine SDKs, proprietary editor plugins, and external NDA-gated
  console platform plugins.
- **Third-party submodules** in `third_party/` remain under their respective
  permissive upstream licenses — see [third_party/README.md](third_party/README.md).
- **Exported games** contain zero SAGE-Lab code and may be distributed under
  any license permitted by the chosen engine SDK and user assets.
