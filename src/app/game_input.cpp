// SPDX-License-Identifier: MPL-2.0
#include "game_input.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace lab {
namespace {
const SDL_GamepadButton buttons[] = {
    SDL_GAMEPAD_BUTTON_SOUTH,          SDL_GAMEPAD_BUTTON_EAST,       SDL_GAMEPAD_BUTTON_WEST,
    SDL_GAMEPAD_BUTTON_NORTH,          SDL_GAMEPAD_BUTTON_DPAD_UP,    SDL_GAMEPAD_BUTTON_DPAD_DOWN,
    SDL_GAMEPAD_BUTTON_DPAD_LEFT,      SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
    SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_START,      SDL_GAMEPAD_BUTTON_BACK};
const SDL_GamepadAxis axes[] = {SDL_GAMEPAD_AXIS_LEFTX,        SDL_GAMEPAD_AXIS_LEFTY,
                                SDL_GAMEPAD_AXIS_RIGHTX,       SDL_GAMEPAD_AXIS_RIGHTY,
                                SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};
float axisValue(int16_t value, size_t axis) {
    return axis >= 4   ? std::max(0.f, float(value) / 32767.f)
           : value < 0 ? float(value) / 32768.f
                       : float(value) / 32767.f;
}
int mouseIndex(uint8_t button) {
    return button == SDL_BUTTON_LEFT     ? 0
           : button == SDL_BUTTON_MIDDLE ? 1
           : button == SDL_BUTTON_RIGHT  ? 2
                                         : -1;
}
void digital(uint8_t &held, uint8_t &pressed, uint8_t &released, uint8_t &blocked, bool down) {
    if (blocked) {
        if (!down)
            blocked = 0;
        return;
    }
    if (down && !held)
        pressed = 1;
    if (!down && held)
        released = 1;
    held = down;
}
} // namespace
GameKey sdlGameKey(SDL_Scancode code) {
    if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z)
        return GameKey(inputIndex(GameKey::A) + code - SDL_SCANCODE_A);
    if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_9)
        return GameKey(inputIndex(GameKey::Num1) + code - SDL_SCANCODE_1);
    if (code >= SDL_SCANCODE_F1 && code <= SDL_SCANCODE_F12)
        return GameKey(inputIndex(GameKey::F1) + code - SDL_SCANCODE_F1);
    switch (code) {
#define KEY(sdl, game)                                                                                       \
    case SDL_SCANCODE_##sdl:                                                                                 \
        return GameKey::game
        KEY(0, Num0);
        KEY(UP, Up);
        KEY(DOWN, Down);
        KEY(LEFT, Left);
        KEY(RIGHT, Right);
        KEY(SPACE, Space);
        KEY(RETURN, Return);
        KEY(ESCAPE, Escape);
        KEY(TAB, Tab);
        KEY(BACKSPACE, Backspace);
        KEY(LSHIFT, LShift);
        KEY(RSHIFT, RShift);
        KEY(LCTRL, LCtrl);
        KEY(RCTRL, RCtrl);
#undef KEY
    default:
        return GameKey::Unknown;
    }
}
GameInputCapture::~GameInputCapture() {
    if (pad_)
        SDL_CloseGamepad(pad_);
}
void GameInputCapture::capture(uint32_t window, InputRect bounds, const GameInput &held, SDL_JoystickID pad) {
    if (!window || !std::isfinite(bounds.x) || !std::isfinite(bounds.y) || !std::isfinite(bounds.width) ||
        !std::isfinite(bounds.height) || bounds.width <= 0 || bounds.height <= 0)
        throw std::runtime_error("Game input needs a finite, visible scene canvas");
    release();
    state_ = {};
    blocked_ = canonicalInput(held);
    window_ = window;
    bounds_ = bounds;
    padId_ = pad;
    state_.gamepadConnected = pad != 0;
    active_ = true;
    managePads_ = false;
}
void GameInputCapture::start(SDL_Window *window, InputRect bounds) {
    if (!window || !(SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) || bounds.width <= 0 ||
        bounds.height <= 0)
        throw std::runtime_error("Focus an open scene viewport to capture game input");
    GameInput held;
    int count = 0;
    const bool *keys = SDL_GetKeyboardState(&count);
    for (int i = 0; i < count; ++i) {
        auto key = sdlGameKey(SDL_Scancode(i));
        if (key != GameKey::Unknown)
            held.keys[inputIndex(key)] = keys[i];
    }
    auto mouse = SDL_GetMouseState(nullptr, nullptr);
    held.mouse = {uint8_t(bool(mouse & SDL_BUTTON_LMASK)), uint8_t(bool(mouse & SDL_BUTTON_MMASK)),
                  uint8_t(bool(mouse & SDL_BUTTON_RMASK))};
    capture(SDL_GetWindowID(window), bounds, held);
    managePads_ = true;
    connectPad();
}
void GameInputCapture::connectPad() {
    if (pad_ || !managePads_ || !active_)
        return;
    int count = 0;
    auto ids = SDL_GetGamepads(&count);
    if (ids && count) {
        pad_ = SDL_OpenGamepad(*std::min_element(ids, ids + count));
        if (pad_) {
            padId_ = SDL_GetGamepadID(pad_);
            state_.gamepadConnected = true;
            for (size_t i = 0; i < std::size(buttons); ++i)
                blocked_.buttons[i] = SDL_GetGamepadButton(pad_, buttons[i]);
        }
    }
    SDL_free(ids);
}
void GameInputCapture::disconnectPad() {
    for (size_t i = 0; i < state_.buttons.size(); ++i) {
        state_.buttonReleased[i] |= state_.buttons[i];
        state_.buttons[i] = 0;
    }
    state_.gamepadConnected = false;
    state_.axes.fill(0);
    blocked_.buttons.fill(0);
    padId_ = 0;
    if (pad_)
        SDL_CloseGamepad(pad_);
    pad_ = nullptr;
}
void GameInputCapture::release() {
    if (!active_ && !pad_)
        return;
    auto old = state_;
    old.clearTransient();
    state_ = {};
    state_.keyReleased = old.keys;
    state_.mouseReleased = old.mouse;
    state_.buttonReleased = old.buttons;
    active_ = false;
    managePads_ = false;
    padId_ = 0;
    if (pad_)
        SDL_CloseGamepad(pad_);
    pad_ = nullptr;
    blocked_ = {};
}
bool GameInputCapture::event(const SDL_Event &e) {
    if (!active_)
        return false;
    if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST && e.window.windowID == window_) {
        release();
        return false;
    }
    if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && e.key.windowID == window_) {
        if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE) {
            release();
            return true;
        }
        auto key = sdlGameKey(e.key.scancode);
        if (key != GameKey::Unknown) {
            auto i = inputIndex(key);
            digital(state_.keys[i], state_.keyPressed[i], state_.keyReleased[i], blocked_.keys[i],
                    e.type == SDL_EVENT_KEY_DOWN);
        }
        return true;
    }
    if (e.type == SDL_EVENT_TEXT_INPUT && e.text.windowID == window_)
        return true;
    if (e.type == SDL_EVENT_TEXT_EDITING && e.edit.windowID == window_)
        return true;
    if ((e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
        e.button.windowID == window_) {
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && !bounds_.contains(e.button.x, e.button.y)) {
            release();
            return false;
        }
        state_.mouseX = e.button.x - bounds_.x;
        state_.mouseY = e.button.y - bounds_.y;
        int i = mouseIndex(e.button.button);
        if (i >= 0)
            digital(state_.mouse[i], state_.mousePressed[i], state_.mouseReleased[i], blocked_.mouse[i],
                    e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
        return true;
    }
    if (e.type == SDL_EVENT_MOUSE_MOTION && e.motion.windowID == window_) {
        state_.mouseX = e.motion.x - bounds_.x;
        state_.mouseY = e.motion.y - bounds_.y;
        state_.mouseDx += e.motion.xrel;
        state_.mouseDy += e.motion.yrel;
        return true;
    }
    if (e.type == SDL_EVENT_MOUSE_WHEEL && e.wheel.windowID == window_)
        return true;
    if (e.type == SDL_EVENT_GAMEPAD_REMOVED && padId_ && e.gdevice.which == padId_) {
        disconnectPad();
        return true;
    }
    if ((e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) && padId_ &&
        e.gbutton.which == padId_) {
        state_.gamepadConnected = true;
        for (size_t i = 0; i < std::size(buttons); ++i)
            if (e.gbutton.button == buttons[i])
                digital(state_.buttons[i], state_.buttonPressed[i], state_.buttonReleased[i],
                        blocked_.buttons[i], e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
        return true;
    }
    if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && padId_ && e.gaxis.which == padId_) {
        state_.gamepadConnected = true;
        for (size_t i = 0; i < std::size(axes); ++i)
            if (e.gaxis.axis == axes[i])
                state_.axes[i] = axisValue(e.gaxis.value, i);
        return true;
    }
    return false;
}
GameInput GameInputCapture::sample() {
    if (active_ && managePads_) {
        if (pad_ && !SDL_GamepadConnected(pad_))
            disconnectPad();
        connectPad();
        if (pad_) {
            state_.gamepadConnected = true;
            for (size_t i = 0; i < std::size(buttons); ++i)
                digital(state_.buttons[i], state_.buttonPressed[i], state_.buttonReleased[i],
                        blocked_.buttons[i], SDL_GetGamepadButton(pad_, buttons[i]));
            for (size_t i = 0; i < std::size(axes); ++i)
                state_.axes[i] = axisValue(SDL_GetGamepadAxis(pad_, axes[i]), i);
        }
    }
    auto result = canonicalInput(state_);
    state_.clearTransient();
    return result;
}
} // namespace lab
