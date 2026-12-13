// SPDX-License-Identifier: MPL-2.0
#include "game_input.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace lab {
namespace {
std::string lower(std::string s) {
    for (char &c : s)
        if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    return s;
}
template <size_t N> void flags(std::array<uint8_t, N> &a) {
    for (auto &v : a)
        v = v ? 1 : 0;
}
template <size_t N>
void edges(std::array<uint8_t, N> &pressed, std::array<uint8_t, N> &released,
           const std::array<uint8_t, N> &next, const std::array<uint8_t, N> &old) {
    for (size_t i = 0; i < N; ++i) {
        pressed[i] |= next[i] && !old[i];
        released[i] |= !next[i] && old[i];
    }
}
template <size_t N> void merge(std::array<uint8_t, N> &a, const std::array<uint8_t, N> &b) {
    for (size_t i = 0; i < N; ++i)
        a[i] |= b[i];
}
} // namespace
void GameInput::clearTransient() {
    keyPressed.fill(0);
    keyReleased.fill(0);
    mousePressed.fill(0);
    mouseReleased.fill(0);
    buttonPressed.fill(0);
    buttonReleased.fill(0);
    mouseDx = mouseDy = 0;
}
GameInput canonicalInput(GameInput in) {
    flags(in.keys);
    flags(in.keyPressed);
    flags(in.keyReleased);
    flags(in.mouse);
    flags(in.mousePressed);
    flags(in.mouseReleased);
    flags(in.buttons);
    flags(in.buttonPressed);
    flags(in.buttonReleased);
    in.keys[0] = in.keyPressed[0] = in.keyReleased[0] = 0;
    for (float v : {in.mouseX, in.mouseY, in.mouseDx, in.mouseDy})
        if (!std::isfinite(v))
            throw std::runtime_error("Game mouse input must be finite");
    for (size_t i = 0; i < in.axes.size(); ++i) {
        auto &v = in.axes[i];
        if (!std::isfinite(v))
            throw std::runtime_error("Gamepad axes must be finite");
        v = std::clamp(v, i >= 4 ? 0.f : -1.f, 1.f);
    }
    if (!in.gamepadConnected) {
        in.buttons.fill(0);
        in.axes.fill(0);
    }
    return in;
}
GameInput inputTransitions(GameInput next, const GameInput &previous) {
    next = canonicalInput(next);
    edges(next.keyPressed, next.keyReleased, next.keys, previous.keys);
    edges(next.mousePressed, next.mouseReleased, next.mouse, previous.mouse);
    edges(next.buttonPressed, next.buttonReleased, next.buttons, previous.buttons);
    return next;
}
void InputLatch::submit(const GameInput &sample) {
    auto next = canonicalInput(sample);
    merge(next.keyPressed, pending_.keyPressed);
    merge(next.keyReleased, pending_.keyReleased);
    merge(next.mousePressed, pending_.mousePressed);
    merge(next.mouseReleased, pending_.mouseReleased);
    merge(next.buttonPressed, pending_.buttonPressed);
    merge(next.buttonReleased, pending_.buttonReleased);
    next.mouseDx += pending_.mouseDx;
    next.mouseDy += pending_.mouseDy;
    pending_ = canonicalInput(next);
}
GameKey gameKey(const std::string &text) {
    auto s = lower(text);
    if (s.size() == 1) {
        if (s[0] >= 'a' && s[0] <= 'z')
            return GameKey(inputIndex(GameKey::A) + s[0] - 'a');
        if (s[0] >= '0' && s[0] <= '9')
            return GameKey(inputIndex(GameKey::Num0) + s[0] - '0');
    }
    const char *names[] = {"up",          "down",      "left",       "right",     "space",
                           "return",      "escape",    "tab",        "backspace", "left_shift",
                           "right_shift", "left_ctrl", "right_ctrl", "f1",        "f2",
                           "f3",          "f4",        "f5",         "f6",        "f7",
                           "f8",          "f9",        "f10",        "f11",       "f12"};
    for (size_t i = 0; i < std::size(names); ++i)
        if (s == names[i])
            return GameKey(inputIndex(GameKey::Up) + i);
    return GameKey::Unknown;
}
int gameMouse(const std::string &name) {
    auto n = lower(name);
    return n == "left" ? 0 : n == "middle" ? 1 : n == "right" ? 2 : -1;
}
int gameButton(const std::string &name) {
    auto n = lower(name);
    const char *names[] = {"south", "east",  "west",          "north",          "up",    "down",
                           "left",  "right", "left_shoulder", "right_shoulder", "start", "back"};
    for (size_t i = 0; i < std::size(names); ++i)
        if (n == names[i])
            return int(i);
    return -1;
}
int gameAxis(const std::string &name) {
    auto n = lower(name);
    const char *names[] = {"left_x", "left_y", "right_x", "right_y", "left_trigger", "right_trigger"};
    for (size_t i = 0; i < std::size(names); ++i)
        if (n == names[i])
            return int(i);
    return -1;
}
} // namespace lab
