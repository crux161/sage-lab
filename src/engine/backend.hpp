// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <array>
#include <cstdint>
#include <vector>
#include <stdexcept>
#include "scene_render.hpp"

namespace lab {
// Panels consume editor-owned interfaces. No engine headers cross this boundary.
struct NativeDevice {
    void* instance = nullptr;
    void* physicalDevice = nullptr;
    void* device = nullptr;
    void* queue = nullptr;
    uint32_t queueFamily = 0, apiVersion = 0, imageCount = 0;
};
struct NativePass { void* commands; uint64_t renderPass; };
struct ViewportImage { uint64_t imageView; int32_t layout; uint32_t width, height; };
class EngineBackend {
public:
    virtual ~EngineBackend() = default;
    virtual void attachWindow(void* window) = 0; // nullptr = headless smoke test
    virtual void waitIdle() = 0;
    virtual void resize(int width, int height) = 0;
    virtual void beginFrame() = 0;
    virtual ViewportImage clearViewport(unsigned index, unsigned width, unsigned height, const std::array<float, 4>& color) = 0;
    virtual std::string sceneSupport() const {return "This engine has no shaded scene adapter";}
    virtual ViewportImage renderScene(unsigned, unsigned, unsigned, const SceneWorld&, const RenderCamera&, const SceneMaterial&) {throw std::runtime_error(sceneSupport());}
    virtual NativeDevice nativeDevice() = 0;
    virtual NativePass beginUi() = 0;
    virtual void endUi() = 0;
    virtual void endFrame() = 0;
    virtual std::vector<uint8_t> readViewport(unsigned index) = 0;
};
}
