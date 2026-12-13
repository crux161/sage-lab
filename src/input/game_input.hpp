// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace lab {
// Editor-owned game controls. Text/IME, OS shortcuts, wheel, and additional
// devices are not part of this version of the engine's fixed-tick contract.
struct InputRect {
    float x = 0, y = 0, width = 0, height = 0;
    bool contains(float px, float py) const {
        return px >= x && py >= y && px < x + width && py < y + height;
    }
};
enum class GameKey : uint8_t {
    Unknown,
    A,
    B,
    C,
    D,
    E,
    F,
    G,
    H,
    I,
    J,
    K,
    L,
    M,
    N,
    O,
    P,
    Q,
    R,
    S,
    T,
    U,
    V,
    W,
    X,
    Y,
    Z,
    Num0,
    Num1,
    Num2,
    Num3,
    Num4,
    Num5,
    Num6,
    Num7,
    Num8,
    Num9,
    Up,
    Down,
    Left,
    Right,
    Space,
    Return,
    Escape,
    Tab,
    Backspace,
    LShift,
    RShift,
    LCtrl,
    RCtrl,
    F1,
    F2,
    F3,
    F4,
    F5,
    F6,
    F7,
    F8,
    F9,
    F10,
    F11,
    F12,
    Count
};
enum class GameMouse : uint8_t { Left, Middle, Right, Count };
enum class GameButton : uint8_t {
    South,
    East,
    West,
    North,
    Up,
    Down,
    Left,
    Right,
    LShoulder,
    RShoulder,
    Start,
    Back,
    Count
};
enum class GameAxis : uint8_t { LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger, Count };
template <class T> constexpr size_t inputIndex(T value) { return static_cast<size_t>(value); }
struct GameInput {
    std::array<uint8_t, inputIndex(GameKey::Count)> keys{}, keyPressed{}, keyReleased{};
    std::array<uint8_t, inputIndex(GameMouse::Count)> mouse{}, mousePressed{}, mouseReleased{};
    float mouseX = 0, mouseY = 0, mouseDx = 0, mouseDy = 0;
    bool gamepadConnected = false;
    std::array<uint8_t, inputIndex(GameButton::Count)> buttons{}, buttonPressed{}, buttonReleased{};
    std::array<float, inputIndex(GameAxis::Count)> axes{};
    void clearTransient();
};
// Refuse non-finite mouse/axis values before recording. Normalize buttons and
// clamp normalized axes; disconnected controllers carry no held state.
GameInput canonicalInput(GameInput);
GameInput inputTransitions(GameInput next, const GameInput &previous);
GameKey gameKey(const std::string &name); // Unknown on an unrecognized name.
int gameMouse(const std::string &name);
int gameButton(const std::string &name);
int gameAxis(const std::string &name);
// A render frame may produce zero or several simulation ticks. Preserve taps
// until a tick consumes them, then keep held state without repeating edges/deltas.
class InputLatch {
    GameInput pending_;

  public:
    void submit(const GameInput &);
    const GameInput &pending() const { return pending_; }
    void consumed() { pending_.clearTransient(); }
    void reset() { pending_ = {}; }
};
} // namespace lab
