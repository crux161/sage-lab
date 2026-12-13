// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/backend.hpp"
#include "engine/registry.hpp"
#include "engine/scene_render.hpp"
namespace lab {
class GpuScene {
  public:
    virtual ~GpuScene() = default;
    // Caller owns the enclosing SAGE frame; no render pass may be open.
    virtual ViewportImage draw(unsigned, uint32_t, uint32_t, const SceneWorld &, const RenderCamera &,
                               const SceneMaterial &) = 0;
    virtual std::vector<uint8_t> read(unsigned) = 0;
};
std::unique_ptr<GpuScene> loadSageGpuScene(const Sdk &, void *device);
} // namespace lab
