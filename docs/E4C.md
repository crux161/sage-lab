# E4c — Game-input forwarding and deterministic input replay

Implemented locally on macOS, 2026-12-12, following [E4b](E4B.md). This closes
the neutral-input limitation in the original E4 play/replay implementation.
It does not mark every E4 follow-up complete.

## Capture and editor ownership

Start Play at the recording head, then choose **Capture game input** in the
Scene panel or press **Cmd/Ctrl+Enter**. Capture is explicit; the mouse stays
visible, and the editor does not grab, warp or confine the OS pointer.

- Captured keyboard/button events feed the game instead of editor shortcuts,
  selection, camera navigation or gizmos. **Escape** releases capture; it is
  reserved by the Lab even though the underlying engine contract has an
  Escape key.
- Clicking outside the scene canvas releases capture and delivers the click
  to the editor. Window focus loss, closing/hiding the scene view, SDK-window
  replacement, pause, scrub, stop, successful script reload, and simulation
  errors release ownership too. Capture does not automatically resume.
- Controls already held when capture begins are suppressed until released,
  so the activation click/hotkey cannot become a gameplay press.
- Mouse positions are logical pixels relative to the canvas's top-left;
  relative movement is accumulated. Coordinates can be outside the canvas
  while hovering; an outside **click** releases ownership.
- One recognized SDL gamepad is selected (lowest connected device ID when
  opening a controller). Hot unplug releases its buttons and zeros axes;
  a replacement can be opened on a later sample. Stick axes map to `[-1,1]`,
  triggers to `[0,1]`; no gameplay deadzone is imposed by the editor.

The versioned SAGE input ABI supports letters A–Z, digits 0–9, arrow keys,
Space, Return, Tab, Backspace, left/right Shift and Ctrl, F1–F12, three mouse
buttons, twelve gamepad buttons and six axes. Text/IME, mouse wheel,
Alt/GUI keys, touch, extra buttons and multiple simultaneous controllers are
not represented by this ABI. Captured wheel/text events do not operate the
editor. Text entry and editor shortcuts work again after releasing capture.

## Fixed-tick semantics

`GameInput` and `InputLatch` are editor-owned vocabulary with no engine types.
The SDL adapter is separate from the core and the dynamically loaded backend.

A render frame may produce zero or several simulation ticks. Press/release
edges and mouse deltas accumulate until the next **new** simulation tick;
they are consumed once. Held state, absolute mouse coordinates and axes carry
across subsequent ticks. A quick press and release between ticks retains both
edges. Transition synthesis against the last simulated input provides release
edges when focus/pause/resume changes the held state.

Paused input is discarded. Single-stepping at the head uses neutral live input;
stepping behind the head uses the recorded packet. Live input during replay
is discarded, including transient events before playback reaches the head.
**Resume here** starts a new future from the shown state and accepts fresh
input. Non-finite analog or mouse values are rejected before recording.

Simulation advancement runs after SDL event processing and before scene
rendering, so the GPU view and Inspector show the same tick.

## Deterministic recording

Each new transition records the full canonical packet before stepping. Forward
playback behind the head now uses SAGE's scrub/re-simulation API, rather than
replacing recorded input with neutral or current device state. Recorded script
reads and physics effects therefore reproduce at every retained tick.

The packaged S5 SDK's composite simulation snapshot **omits** `current_input`.
The adapter adds a private envelope containing the last applied packet to each
keyframe and session snapshot. Exact-keyframe restores now recover that packet
as well as ECS, physics and script state. Forward replay currently restores
its nearest retained keyframe and re-simulates up to the keyframe interval; an
indexed recorded-input API could reduce that cost later. The envelope is allocator-correct,
validated on restore, and included in keyframe budget accounting. It is a
same-session runtime blob, not a portable replay file format.

Script reload epochs retain their absolute simulation tick and use relative
log ticks, preserving the non-keyframe-aligned reload behavior from E4b.
Accepted reloads clear pending live input and release capture. Rejected code
keeps the existing VM and recording. Failed scripted ticks restore the packet
alongside the previous simulation state.

## Script reads

Inputs are read only inside running fibers, from the packet being simulated:

```text
fn main() {
    while (1) {
        if (key_pressed("space")) {
            push("your-entity-guid", 0, 6, 0);
        }
        let steering = gamepad_axis("left_x");
        yield;
    }
}
```

- `key_down`, `key_pressed`, `key_released`: a control string such as `"W"`,
  `"0"`, `"space"`, `"return"`, `"left_shift"`, `"right_ctrl"` or `"f12"`.
  Names are ASCII case-insensitive and letter keys follow SDL physical scancodes.
- `mouse_down`, `mouse_pressed`, `mouse_released`: `"left"`, `"middle"`, `"right"`.
- `mouse_x()`, `mouse_y()`, `mouse_dx()`, `mouse_dy()`.
- `gamepad_connected()`; `gamepad_down`, `gamepad_pressed`, `gamepad_released`:
  `"south"`, `"east"`, `"west"`, `"north"`, `"up"`, `"down"`, `"left"`,
  `"right"`, `"left_shoulder"`, `"right_shoulder"`, `"start"`, `"back"`.
- `gamepad_axis`: `"left_x"`, `"left_y"`, `"right_x"`, `"right_y"`,
  `"left_trigger"`, `"right_trigger"`.

Digital reads return 0 or 1. Invalid names/arguments and top-level input reads
report a script error without throwing across the C callback boundary. SAGE's
current language remains the `let`/`fn` VM, not Lua.

## Verification

All **17/17** configured tests pass in both normal and ASan/UBSan builds
(including optional desktop integration).
Coverage added for this increment:

- SDK-free SDL event ownership, key repeat, initial-held suppression, quick taps,
  mouse accumulation, outside clicks, foreign-window events, Escape/focus release,
  gamepad normalization, unplug, and invalid floating-point values.
- Fixed-tick latching at fractional render rates and several ticks per frame;
  pause, stepping, replay-to-head, and resume without stale presses/deltas.
- Real SDL event reducer → PlayController → SAGE script VM → replay, including
  focus-release effects and an untouched edit world.
- Mixed keyboard/mouse/gamepad input drives actual script globals and a physics
  impulse. Full session snapshots replay byte-identically through all 180
  recorded ticks, including keyframes and conflicting live input.
- Independent resumed sessions agree on transforms, velocities, globals and pose
  hashes; retained-window replay and script reload epochs preserve input too.
- Native macOS Play and capture activation via Cmd+Enter were observed. The
  desktop/app changed before completing the full native forwarding/release
  walkthrough; no full interactive- or physical-controller-QA claim is made.

The shipping editor's 600-frame live-reload regression remains in the suite.
Run `ctest --test-dir build --output-on-failure`; the optional desktop test uses
`SAGELAB_TEST_EDITOR_GUI=ON` and a compatible `SAGELAB_TEST_SAGE_SDK_ZIP`.

## Accurate remaining E4 work

1. Complete native keyboard/mouse release and focus-switch QA; exercise actual
   controllers/hot-plug on supported hosts, then dogfood a real game scene.
2. Replay-safe live component/structural mutations and script spawning, including
   physics re-registration and timeline event ownership.
3. Imported mesh/GUID/material-slot bindings, textures, and the complete material
   renderer connect to E5; current scene shading retains E4b's stated subset.
4. Action remapping, text/touch/wheel/extended-device input and portable on-disk
   replay export need explicit contracts; this increment does not claim them.

No SAGE source/header/static archive is compiled into Lab. Engine state and
replay still use the project's pinned, validated dynamic SDK.
