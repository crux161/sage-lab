// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "core/math.hpp"
#include "engine/registry.hpp"
#include <cstdint>
#include <string>
namespace lab {
// Scripted play on launch, for reviews and screenshots: simulate `ticks`
// ticks (paused afterwards), pushing the selected entity by `push` m/s just
// before tick `pushTick`, then show tick `seek`. Negative values are unset.
struct PlayLaunch { int64_t ticks = -1, seek = -1, pushTick = -1; math::Vec3 push{}; };
int runEditor(Registry& registry, int frameLimit, bool showPreferences, const std::filesystem::path& project = {},
              const std::string& scene = {}, const std::filesystem::path& screenshot = {}, int windowWidth = 1440,
              int windowHeight = 900, const std::string& asset = {}, const std::string& entity = {}, const PlayLaunch& play = {});
}
