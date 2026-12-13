// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <filesystem>
#include "engine/scene.hpp"
namespace lab {
struct RenderCamera {
    math::Vec3 eye{5, 4, 5}, target{}, up{0, 1, 0};
    float fovDegrees = 50, nearPlane = 0.02f, farPlane = 10000;
};
struct SceneMaterial {
    std::array<float, 4> color{0.6f, 0.65f, 0.6f, 1};
    float metallic = 0, roughness = 0.5f, emissive = 0, ao = 1;
};
struct ScenePixels {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgba;
};
// SDK-owned PBR rendering through its CPU Ink backend. The UI uploads the
// resulting image to its own SDL/Vulkan context. No SDK headers are compiled.
class SceneRenderer {
  public:
    virtual ~SceneRenderer() = default;
    virtual ScenePixels render(const SceneWorld &, const RenderCamera &, uint32_t width, uint32_t height) = 0;
    // Reads a cooked SAGEMTL1 asset from a successful project build. Upserts
    // preserve the existing material handle; failures retain the last good one.
    virtual void material(const std::filesystem::path &pack, const std::string &virtualPath) = 0;
    virtual SceneMaterial previewMaterial() const = 0;
    virtual uint32_t materialHandle() const = 0;
    virtual uint64_t materialRevision() const = 0;
};

} // namespace lab
