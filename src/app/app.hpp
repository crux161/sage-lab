// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/registry.hpp"
#include <string>
namespace lab {
int runEditor(Registry& registry, int frameLimit, bool showPreferences, const std::filesystem::path& project = {},
              const std::string& scene = {}, const std::filesystem::path& screenshot = {}, int windowWidth = 1440,
              int windowHeight = 900, const std::string& asset = {}, const std::string& entity = {});
}
