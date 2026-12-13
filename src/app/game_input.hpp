// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "input/game_input.hpp"
#include <SDL3/SDL.h>
namespace lab {
// SDL host adapter. Capture is explicit, local to one scene canvas, and never
// hides/warps/grabs the OS cursor. Escape, focus loss or an outside click release it.
class GameInputCapture {
    uint32_t window_ = 0;
    SDL_JoystickID padId_ = 0;
    SDL_Gamepad *pad_ = nullptr;
    bool active_ = false, managePads_ = false;
    InputRect bounds_;
    GameInput state_, blocked_;
    void connectPad();
    void disconnectPad();

  public:
    ~GameInputCapture();
    GameInputCapture() = default;
    GameInputCapture(const GameInputCapture &) = delete;
    GameInputCapture &operator=(const GameInputCapture &) = delete;
    void start(SDL_Window *, InputRect);
    // Shared reducer entry point for host snapshots and SDK-free event tests.
    void capture(uint32_t window, InputRect, const GameInput &initiallyHeld = {}, SDL_JoystickID pad = 0);
    void release();
    bool active() const { return active_; }
    void setBounds(InputRect bounds) { bounds_ = bounds; }
    bool event(const SDL_Event &); // true when the game owns this event
    GameInput sample();            // one render-frame packet; clears edges/deltas
};
GameKey sdlGameKey(SDL_Scancode);
} // namespace lab
