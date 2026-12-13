// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/registry.hpp"
namespace lab {
int runEditor(Registry& registry, int frameLimit, bool showPreferences, const std::filesystem::path& project = {},
              const std::filesystem::path& screenshot = {}, int windowWidth = 1440, int windowHeight = 900);
}
