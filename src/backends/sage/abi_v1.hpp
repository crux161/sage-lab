// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cstdint>

// Frozen, editor-owned declarations for the published SAGE ABI 1 wire contract.
// Deliberately no SDK headers, include paths, archives or working-tree dependency.
// Check sage_sdk_abi_version BEFORE calling any entry point using these layouts.
// A new upstream ABI requires a separate adapter; never silently reuse layouts.
namespace lab::sage_v1 {
using Result = int32_t;
using Handle = uint64_t;
using Proc = void (*)(void);
struct Device;
struct HostHooks {
    void* user;
    Proc (*vkProc)(void*, void*, const char*);
    const char* const* (*vkExtensions)(void*, uint32_t*);
    Result (*createSurface)(void*, void*, uint64_t*);
    void (*destroySurface)(void*, void*, uint64_t);
    Proc (*glProc)(void*, const char*);
    Result (*glCurrent)(void*);
    Result (*glSwap)(void*);
    void (*drawableSize)(void*, int32_t*, int32_t*);
};
struct DeviceConfig {
    int32_t backend, presentMode, width, height, vsync, validation;
    uint64_t memoryBudget;
    void* jobs;
    HostHooks host;
    int32_t budgetProfile;
    uint64_t warningBudget;
    uint32_t maxBuffers, maxTextures, maxShaders, maxPipelines;
};
struct Attachment { int32_t format, load, store, swapchain, transient; };
struct Subpass { uint32_t colorCount, colors[4], inputCount, inputs[4]; int32_t hasDepth; };
struct RenderPassDesc {
    uint32_t colorCount;
    Attachment colors[4];
    int32_t hasDepth;
    Attachment depth;
    uint32_t subpassCount;
    Subpass subpasses[4];
};
struct TextureDesc { uint32_t width, height, mipLevels; int32_t format; uint32_t usage; };
struct Clear { float color[4], depth; uint32_t stencil; };
struct PassBegin {
    Handle pass;
    int32_t useSwapchain;
    uint32_t colorCount;
    Handle colors[4], depth;
    Clear clears[4], depthClear;
    int32_t width, height;
    Handle swapchain;
};
struct VkInterop {
    void* instance;
    void* physicalDevice;
    void* device;
    void* queue;
    uint32_t queueFamily, apiVersion;
    uint64_t descriptorPool, pipelineCache;
    void* commands;
    uint64_t renderPass;
    int32_t format;
    uint32_t imageCount;
};
struct VkTexture { uint64_t image, imageView; int32_t format, layout; uint32_t width, height, mips; };
}
