// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/registry.hpp"
#include "engine/scene_render.hpp"
namespace lab {
std::unique_ptr<SceneRenderer> loadSageRenderer(const Sdk&);
}
