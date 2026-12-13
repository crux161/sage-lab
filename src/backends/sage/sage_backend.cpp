// SPDX-License-Identifier: MPL-2.0
#include "sage_backend.hpp"
#include "gpu_scene.hpp"
#include "abi_v1.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

namespace lab {
namespace {
using namespace sage_v1;
void ok(Result result, const char* action) { if (result != 0) throw std::runtime_error(std::string(action) + " failed (SAGE " + std::to_string(result) + ")"); }
class Library {
    SDL_SharedObject* handle_ = nullptr;
public:
    explicit Library(const fs::path& p) : handle_(SDL_LoadObject(p.string().c_str())) {
        if (!handle_) throw std::runtime_error("Cannot load " + p.string() + ": " + SDL_GetError());
    }
    ~Library() { SDL_UnloadObject(handle_); }
    template<class T> T symbol(const char* name) {
        auto ptr = SDL_LoadFunction(handle_, name);
        if (!ptr) throw std::runtime_error(std::string("SDK missing symbol: ") + name);
        return reinterpret_cast<T>(ptr);
    }
};
class SageBackend final : public EngineBackend {
    Library engine_, pack_;
    Sdk sdk_;
    std::unique_ptr<GpuScene> scene_;
    std::string sceneError_="No authoring device";
    std::array<bool,2> shaded_{};
    Device* gpu_ = nullptr;
    Handle uiPass_ = 0, viewPass_ = 0;
    struct View { Handle texture = 0; unsigned width = 0, height = 0; };
    std::array<View, 2> views_{};
    int width_ = 1280, height_ = 800;
    bool window_ = false;
    DeviceConfig (*configDefault_)();
    Device* (*create_)(const DeviceConfig*);
    void (*destroy_)(Device*);
    Result (*idle_)(Device*);
    Result (*resize_)(Device*, int32_t, int32_t, int32_t);
    Result (*frameBegin_)(Device*);
    Result (*frameEnd_)(Device*);
    Result (*passCreate_)(Device*, const RenderPassDesc*, Handle*);
    void (*passDestroy_)(Device*, Handle);
    Result (*passBegin_)(Device*, const PassBegin*);
    Result (*passEnd_)(Device*);
    Result (*textureCreate_)(Device*, const TextureDesc*, Handle*);
    void (*textureDestroy_)(Device*, Handle);
    Result (*sample_)(Device*, Handle);
    Result (*interop_)(const Device*, VkInterop*);
    Result (*textureInterop_)(const Device*, Handle, VkTexture*);
    Result (*read_)(Device*, Handle, uint8_t*, int32_t);
public:
    explicit SageBackend(const Sdk& sdk) : engine_(sdk.engineLibrary), pack_(sdk.packLibrary), sdk_(sdk) {
        auto abi = engine_.symbol<uint32_t (*)()>("sage_sdk_abi_version");
        auto version = engine_.symbol<const char* (*)()>("sage_version_string");
        auto target = engine_.symbol<const char* (*)()>("sage_target_triple_string");
        if (abi() != 1 || !version() || sdk.version != version() || !target() || sdk.target != target())
            throw std::runtime_error("Loaded SAGE runtime does not match its manifest version, target or ABI");
        // The build library is loaded independently now; E1 can use its opaque context.
        auto packCreate = pack_.symbol<void* (*)(const void*)>("sage_pack_context_create");
        auto packDestroy = pack_.symbol<void (*)(void*)>("sage_pack_context_destroy");
        void* context = packCreate(nullptr);
        if (!context) throw std::runtime_error("SAGE pack runtime context creation failed");
        packDestroy(context);
#define LOAD(member, name) member = engine_.symbol<decltype(member)>(name)
        LOAD(configDefault_, "sage_gpu_device_config_default"); LOAD(create_, "sage_gpu_device_create");
        LOAD(destroy_, "sage_gpu_device_destroy"); LOAD(idle_, "sage_gpu_device_wait_idle");
        LOAD(resize_, "sage_gpu_swapchain_resize"); LOAD(frameBegin_, "sage_gpu_frame_begin"); LOAD(frameEnd_, "sage_gpu_frame_end");
        LOAD(passCreate_, "sage_gpu_render_pass_create"); LOAD(passDestroy_, "sage_gpu_render_pass_destroy");
        LOAD(passBegin_, "sage_gpu_cmd_begin_render_pass"); LOAD(passEnd_, "sage_gpu_cmd_end_render_pass");
        LOAD(textureCreate_, "sage_gpu_texture_create"); LOAD(textureDestroy_, "sage_gpu_texture_destroy");
        LOAD(sample_, "sage_gpu_texture_transition_for_sampling"); LOAD(interop_, "sage_gpu_vk_get_interop_info");
        LOAD(textureInterop_, "sage_gpu_vk_get_texture_interop"); LOAD(read_, "sage_gpu_texture_readback_rgba8");
#undef LOAD
    }
    ~SageBackend() override {
        if (!gpu_) return;
        idle_(gpu_);
        scene_.reset();
        for (auto& view : views_) if (view.texture) textureDestroy_(gpu_, view.texture);
        if (uiPass_) passDestroy_(gpu_, uiPass_);
        if (viewPass_) passDestroy_(gpu_, viewPass_);
        destroy_(gpu_);
    }
    void attachWindow(void* window) override {
        if (gpu_) throw std::runtime_error("Engine already has a GPU device");
        auto config = configDefault_();
        config.backend = 3; config.presentMode = window ? 1 : 0;
        config.width = width_; config.height = height_; config.vsync = 1;
        config.budgetProfile = 1; config.memoryBudget = 0;
        window_ = window != nullptr;
        if (window) {
            SDL_GetWindowSizeInPixels(static_cast<SDL_Window*>(window), &width_, &height_);
            config.width = width_; config.height = height_;
            config.host.user = window;
            config.host.vkProc = [](void*, void* instance, const char* name) -> Proc {
                auto get = reinterpret_cast<Proc (*)(void*, const char*)>(SDL_Vulkan_GetVkGetInstanceProcAddr());
                return get ? get(instance, name) : nullptr;
            };
            config.host.vkExtensions = [](void*, uint32_t* count) { return SDL_Vulkan_GetInstanceExtensions(count); };
            config.host.createSurface = [](void* w, void* instance, uint64_t* surface) -> Result {
                VkSurfaceKHR s{};
                if (!SDL_Vulkan_CreateSurface(static_cast<SDL_Window*>(w), static_cast<VkInstance>(instance), nullptr, &s)) return -7;
                *surface = reinterpret_cast<uint64_t>(s); return 0;
            };
            config.host.destroySurface = [](void*, void* instance, uint64_t surface) { SDL_Vulkan_DestroySurface(static_cast<VkInstance>(instance), reinterpret_cast<VkSurfaceKHR>(surface), nullptr); };
            config.host.drawableSize = [](void* w, int32_t* width, int32_t* height) { SDL_GetWindowSizeInPixels(static_cast<SDL_Window*>(w), width, height); };
        }
        gpu_ = create_(&config);
        if (!gpu_) throw std::runtime_error("SAGE could not create a Vulkan authoring device");
        try{scene_=loadSageGpuScene(sdk_,gpu_);sceneError_.clear();}catch(const std::exception& e){sceneError_=e.what();}
        RenderPassDesc desc{}; desc.colorCount = 1;
        desc.colors[0] = {1, 1, 0, 0, 0}; // RGBA8, clear, store, offscreen
        ok(passCreate_(gpu_, &desc, &viewPass_), "Create viewport render pass");
        if (window) {
            VkInterop native{}; ok(interop_(gpu_, &native), "Query Vulkan device");
            desc.colors[0].format = native.format == 44 ? 2 : 1; // BGRA8_UNORM or RGBA8_UNORM
            desc.colors[0].swapchain = 1;
            ok(passCreate_(gpu_, &desc, &uiPass_), "Create editor render pass");
        }
    }
    std::string sceneSupport() const override {return sceneError_;}
    ViewportImage renderScene(unsigned index,unsigned width,unsigned height,const SceneWorld& world,const RenderCamera& camera,const SceneMaterial& material) override {
        if(!scene_)throw std::runtime_error(sceneError_);
        auto result=scene_->draw(index,width,height,world,camera,material);shaded_.at(index)=true;return result;
    }
    void waitIdle() override { if (gpu_) ok(idle_(gpu_), "Wait for GPU"); }
    void resize(int width, int height) override {
        if (width == width_ && height == height_) return;
        waitIdle(); ok(resize_(gpu_, width, height, 1), "Resize editor"); width_ = width; height_ = height;
    }
    void beginFrame() override { ok(frameBegin_(gpu_), "Begin frame"); }
    ViewportImage clearViewport(unsigned index, unsigned width, unsigned height, const std::array<float, 4>& color) override {
        shaded_.at(index)=false;
        auto& view = views_.at(index);
        width = std::clamp(width, 1u, 4096u); height = std::clamp(height, 1u, 4096u);
        if (width != view.width || height != view.height) {
            // Prior submissions must finish before replacing a sampled image.
            waitIdle(); if (view.texture) textureDestroy_(gpu_, view.texture);
            view.texture = 0;
            TextureDesc texture{width, height, 1, 1, 1u | 2u | 16u};
            ok(textureCreate_(gpu_, &texture, &view.texture), "Create viewport image");
            view.width = width; view.height = height;
        }
        PassBegin begin{}; begin.pass = viewPass_; begin.colorCount = 1; begin.colors[0] = view.texture;
        begin.width = int(width); begin.height = int(height);
        std::copy(color.begin(), color.end(), begin.clears[0].color);
        ok(passBegin_(gpu_, &begin), "Clear viewport"); ok(passEnd_(gpu_), "End viewport pass");
        ok(sample_(gpu_, view.texture), "Prepare viewport for UI sampling");
        VkTexture native{}; ok(textureInterop_(gpu_, view.texture, &native), "Query viewport image");
        return {native.imageView, native.layout, native.width, native.height};
    }
    NativeDevice nativeDevice() override {
        VkInterop native{}; ok(interop_(gpu_, &native), "Query Vulkan interop");
        return {native.instance, native.physicalDevice, native.device, native.queue, native.queueFamily, native.apiVersion, native.imageCount};
    }
    NativePass beginUi() override {
        if (!window_) throw std::runtime_error("Headless backend has no UI swapchain");
        PassBegin begin{}; begin.pass = uiPass_; begin.useSwapchain = 1; begin.width = width_; begin.height = height_;
        begin.clears[0] = {{0.08f, 0.09f, 0.12f, 1.0f}, 0, 0};
        ok(passBegin_(gpu_, &begin), "Begin UI pass");
        VkInterop native{}; ok(interop_(gpu_, &native), "Query UI pass"); return {native.commands, native.renderPass};
    }
    void endUi() override { ok(passEnd_(gpu_), "End UI pass"); }
    void endFrame() override { ok(frameEnd_(gpu_), "Submit frame"); }
    std::vector<uint8_t> readViewport(unsigned index) override {
        if(shaded_.at(index))return scene_->read(index);
        const auto& view = views_.at(index); waitIdle();
        std::vector<uint8_t> pixels(size_t(view.width) * view.height * 4);
        ok(read_(gpu_, view.texture, pixels.data(), int32_t(view.width * 4)), "Read viewport pixels"); return pixels;
    }
};
}
std::unique_ptr<EngineBackend> loadSage(const Sdk& sdk) {
    // Revalidate immediately before loading; installed files may have changed.
    auto verified = validateSdk(sdk.root);
    if (verified.id != sdk.id) throw std::runtime_error("Installed SDK identity changed; reimport it");
    return std::make_unique<SageBackend>(verified);
}
}
