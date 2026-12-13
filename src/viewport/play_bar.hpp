// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "project/play_controller.hpp"
#include "ui/nodo.hpp"
#include <string>

namespace lab {
// Transport controls and the timeline under the scene view. The layout is the
// same whether or not the scene is playing, so starting play never moves the canvas.
class PlayBar {
public:
    struct Actions { bool start = false, stop = false; };
    static float height(); // points to reserve below the canvas
    // `play` is null when stopped. `support` is empty when the scene can play,
    // otherwise the reason it cannot; `canStart` is false while an edit is in progress.
    Actions draw(PlayController* play, const std::string& support, bool canStart, const nodo::Fonts& fonts, std::string& status);
    static std::string clock(uint64_t tick, double step); // "12.35 s"
};
}
