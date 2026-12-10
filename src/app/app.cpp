// SPDX-License-Identifier: MPL-2.0
#include "app.hpp"
#include "project/project.hpp"
#include "build/build.hpp"
#include "asset_browser/thumbnail.hpp"
#include <functional>
#include <map>
#include <optional>
#include "backends/sage/sage_backend.hpp"
#include "backends/sage/sage_scene.hpp"
#include "project/scene_document.hpp"
#include "viewport/scene_panels.hpp"
#include "viewport/scene_view.hpp"
#include "ui/nodo.hpp"
#include "ui/phosphor.hpp"
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#ifdef SAGELAB_IMGUI_HAS_VULKAN
#include "imgui_impl_vulkan.h"
#include <SDL3/SDL_vulkan.h>
#endif
#include <SDL3/SDL.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cstring>
#include <future>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <type_traits>

namespace lab {
namespace {
namespace icon = nodo::icon;
namespace pane {
const std::string scene = std::string(icon::TreeStructure) + "  Scene###Scene";
const std::string viewport = std::string(icon::Cube) + "  Scene view###Viewport";
const std::string inspector = std::string(icon::SlidersHorizontal) + "  Inspector###Inspector";
const std::string preview = std::string(icon::BoundingBox) + "  Preview###Preview";
const std::string assets = std::string(icon::FolderSimple) + "  Assets###Assets";
const std::string activity = std::string(icon::TerminalWindow) + "  Activity###Activity";
}
struct DialogResult { std::mutex mutex; std::string path, error; int kind = 0; std::atomic<bool> pending{false}; };
#ifdef SAGELAB_IMGUI_HAS_VULKAN
// Thumbnail uploads resolve entry points through the same loader as the SAGE
// device (the build defines VK_NO_PROTOTYPES), never through a second loader.
struct ThumbVulkan {
    PFN_vkGetDeviceProcAddr GetDeviceProcAddr = nullptr;
    PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties = nullptr;
    PFN_vkCreateImage CreateImage = nullptr;
    PFN_vkDestroyImage DestroyImage = nullptr;
    PFN_vkGetImageMemoryRequirements GetImageMemoryRequirements = nullptr;
    PFN_vkAllocateMemory AllocateMemory = nullptr;
    PFN_vkFreeMemory FreeMemory = nullptr;
    PFN_vkBindImageMemory BindImageMemory = nullptr;
    PFN_vkCreateBuffer CreateBuffer = nullptr;
    PFN_vkDestroyBuffer DestroyBuffer = nullptr;
    PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements = nullptr;
    PFN_vkBindBufferMemory BindBufferMemory = nullptr;
    PFN_vkMapMemory MapMemory = nullptr;
    PFN_vkUnmapMemory UnmapMemory = nullptr;
    PFN_vkCreateCommandPool CreateCommandPool = nullptr;
    PFN_vkDestroyCommandPool DestroyCommandPool = nullptr;
    PFN_vkAllocateCommandBuffers AllocateCommandBuffers = nullptr;
    PFN_vkFreeCommandBuffers FreeCommandBuffers = nullptr;
    PFN_vkBeginCommandBuffer BeginCommandBuffer = nullptr;
    PFN_vkEndCommandBuffer EndCommandBuffer = nullptr;
    PFN_vkCmdPipelineBarrier CmdPipelineBarrier = nullptr;
    PFN_vkCmdCopyBufferToImage CmdCopyBufferToImage = nullptr;
    PFN_vkQueueSubmit QueueSubmit = nullptr;
    PFN_vkQueueWaitIdle QueueWaitIdle = nullptr;
    PFN_vkCreateImageView CreateImageView = nullptr;
    PFN_vkDestroyImageView DestroyImageView = nullptr;
    bool load(const NativeDevice& nd) {
        auto getInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
        if (!getInstanceProcAddr) return false;
        auto instance = reinterpret_cast<VkInstance>(nd.instance);
        GetDeviceProcAddr = reinterpret_cast<PFN_vkGetDeviceProcAddr>(getInstanceProcAddr(instance, "vkGetDeviceProcAddr"));
        GetPhysicalDeviceMemoryProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(getInstanceProcAddr(instance, "vkGetPhysicalDeviceMemoryProperties"));
        if (!GetDeviceProcAddr || !GetPhysicalDeviceMemoryProperties) return false;
        auto device = reinterpret_cast<VkDevice>(nd.device);
        auto resolve = [&](auto& fn, const char* name) {
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(GetDeviceProcAddr(device, name));
            return fn != nullptr;
        };
        return resolve(CreateImage, "vkCreateImage") && resolve(DestroyImage, "vkDestroyImage") &&
               resolve(GetImageMemoryRequirements, "vkGetImageMemoryRequirements") &&
               resolve(AllocateMemory, "vkAllocateMemory") && resolve(FreeMemory, "vkFreeMemory") &&
               resolve(BindImageMemory, "vkBindImageMemory") && resolve(CreateBuffer, "vkCreateBuffer") &&
               resolve(DestroyBuffer, "vkDestroyBuffer") && resolve(GetBufferMemoryRequirements, "vkGetBufferMemoryRequirements") &&
               resolve(BindBufferMemory, "vkBindBufferMemory") && resolve(MapMemory, "vkMapMemory") &&
               resolve(UnmapMemory, "vkUnmapMemory") && resolve(CreateCommandPool, "vkCreateCommandPool") &&
               resolve(DestroyCommandPool, "vkDestroyCommandPool") && resolve(AllocateCommandBuffers, "vkAllocateCommandBuffers") &&
               resolve(FreeCommandBuffers, "vkFreeCommandBuffers") && resolve(BeginCommandBuffer, "vkBeginCommandBuffer") &&
               resolve(EndCommandBuffer, "vkEndCommandBuffer") && resolve(CmdPipelineBarrier, "vkCmdPipelineBarrier") &&
               resolve(CmdCopyBufferToImage, "vkCmdCopyBufferToImage") && resolve(QueueSubmit, "vkQueueSubmit") &&
               resolve(QueueWaitIdle, "vkQueueWaitIdle") && resolve(CreateImageView, "vkCreateImageView") &&
               resolve(DestroyImageView, "vkDestroyImageView");
    }
};
#endif
void SDLCALL dialogCallback(void* data, const char* const* files, int) {
    std::unique_ptr<std::shared_ptr<DialogResult>> owner(static_cast<std::shared_ptr<DialogResult>*>(data));
    auto result = *owner;
    std::lock_guard<std::mutex> lock(result->mutex);
    if (!files) result->error = SDL_GetError();
    else if (files[0]) result->path = files[0];
    result->pending = false;
}
class Editor {
    Registry& registry_;
    nodo::Fonts fonts_;
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    std::unique_ptr<EngineBackend> backend_;
    bool platformReady_ = false, preferences_ = false, preferencesFocus_ = false, resetLayout_ = false;
    bool compact_ = false, applyTheme_ = false, shelfExpanded_ = true, commandPalette_ = false, commandFocus_ = false, about_ = false;
    int shelfTab_ = 0, settingsTab_ = 0;
    int commandSelection_ = 0, commandMatchCount_ = 0;
    char commandQuery_[128]{};
#ifdef SAGELAB_IMGUI_HAS_VULKAN
    bool vulkanReady_ = false;
#endif
    std::vector<Sdk> sdks_;
    std::vector<Toolchain> toolchains_;
    std::vector<std::string> registryErrors_;
    std::string active_, pending_, status_ = "Welcome to Mochi Club. Import an engine SDK to begin.";
    std::shared_ptr<DialogResult> dialog_ = std::make_shared<DialogResult>();
    std::future<std::string> import_;
    std::optional<Project> project_;
    std::future<Project> projectTask_;
    std::future<BuildReport> buildTask_;
    std::atomic<bool> cancelBuild_{false};
    std::optional<BuildReport> lastBuild_;
    std::string selectedAsset_, projectFolder_, removeAsset_;
    bool newProject_ = false, focusAssets_ = false, focusViewport_ = false;
    char projectName_[129] = "My game";
    ImGuiTextFilter assetFilter_;
    std::vector<std::string> buildLog_;
    struct Thumb {
        Thumbnail pixels;
        fs::file_time_type mtime{};
        uintmax_t size = 0;
        ImTextureID texture{};
        SDL_Texture* sdl = nullptr;
#ifdef SAGELAB_IMGUI_HAS_VULKAN
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
#endif
    };
    struct DecodedThumb { std::string id; Thumbnail pixels; fs::file_time_type mtime; uintmax_t size; };
    std::map<std::string, Thumb> thumbs_;
    std::future<std::vector<DecodedThumb>> thumbTask_;
    std::chrono::steady_clock::time_point lastThumbScan_{};
#ifdef SAGELAB_IMGUI_HAS_VULKAN
    VkCommandPool thumbPool_ = VK_NULL_HANDLE;
    ThumbVulkan thumbVk_;
    bool thumbVkReady_ = false;
#endif
    // E2 scene editing: one open scene document, its viewport and panels.
    std::unique_ptr<SceneRuntime> sceneRuntime_;
    std::unique_ptr<SceneDocument> scene_;
    SceneView sceneView_;
    ScenePanels scenePanels_;
    bool inspectEntity_ = false, newScene_ = false, savePrompt_ = false, quit_ = false;
    char sceneName_[65] = "Main";
    std::function<void()> afterSave_;
    fs::path initialProject_, screenshotPath_;
    std::string initialScene_;
    int windowWidth_ = 1440, windowHeight_ = 900;
#ifdef SAGELAB_IMGUI_HAS_VULKAN
    std::array<ViewportImage, 2> images_{};
#endif
    std::array<ImVec2, 2> sizes_{{{640, 360}, {320, 180}}};
    std::array<uint64_t, 2> imageViews_{};
    std::array<ImTextureID, 2> textures_{};
    std::string iniPath_;
    char sdkPath_[2048]{}, toolchainPath_[2048]{};
    char hostName_[128] = "Host compiler", hostTarget_[128]{}, cc_[2048]{}, cxx_[2048]{}, glslc_[2048]{}, cmake_[2048]{};
    unsigned rendered_ = 0;
    void setDensity(bool compact) {
        compact_ = compact; applyTheme_ = true;
        registry_.select("density", compact ? "compact" : "balanced");
    }
    void showPreferences(int tab = -1) { preferences_ = true; preferencesFocus_ = true; if (tab >= 0) settingsTab_ = tab; }
    void showCommands() { commandPalette_ = true; commandFocus_ = true; commandSelection_ = 0; commandQuery_[0] = 0; }
    bool busy() const { return import_.valid() || projectTask_.valid() || buildTask_.valid() || dialog_->pending; }
    void reload() {
        registryErrors_.clear(); sdks_ = registry_.sdks(&registryErrors_); toolchains_ = registry_.toolchains();
    }
    void closeWindow() {
        if (backend_) backend_->waitIdle();
        for (auto& entry : thumbs_) destroyThumbGpu(entry.second);
#ifdef SAGELAB_IMGUI_HAS_VULKAN
        if (thumbPool_ && backend_ && thumbVkReady_) {
            thumbVk_.DestroyCommandPool(reinterpret_cast<VkDevice>(backend_->nativeDevice().device), thumbPool_, nullptr);
        }
        thumbPool_ = VK_NULL_HANDLE; thumbVkReady_ = false; thumbVk_ = {};
        if (vulkanReady_) { ImGui_ImplVulkan_Shutdown(); vulkanReady_ = false; }
#endif
        textures_ = {}; imageViews_ = {};
        if (renderer_) { ImGui_ImplSDLRenderer3_Shutdown(); SDL_DestroyRenderer(renderer_); renderer_ = nullptr; }
        if (platformReady_) { ImGui_ImplSDL3_Shutdown(); platformReady_ = false; }
        backend_.reset(); active_.clear();
        if (window_) { SDL_DestroyWindow(window_); window_ = nullptr; }
    }
    void openWindow(const Sdk* sdk) {
        closeWindow();
        SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#ifdef SAGELAB_IMGUI_HAS_VULKAN
        if (sdk) flags |= SDL_WINDOW_VULKAN;
#else
        if (sdk) throw std::runtime_error("This build needs Vulkan enabled to load an engine viewport");
#endif
        window_ = SDL_CreateWindow("Mochi Club — powered by SAGE·Lab", windowWidth_, windowHeight_, flags);
        if (!window_) throw std::runtime_error(SDL_GetError());
        SDL_SetWindowMinimumSize(window_, 960, 640);
        if (sdk) {
            backend_ = loadSage(*sdk); backend_->attachWindow(window_); active_ = sdk->id;
            if (!ImGui_ImplSDL3_InitForVulkan(window_)) throw std::runtime_error("Cannot initialize ImGui SDL host");
        } else {
            renderer_ = SDL_CreateRenderer(window_, nullptr);
            if (!renderer_) throw std::runtime_error(SDL_GetError());
            SDL_SetRenderVSync(renderer_, 1);
            if (!ImGui_ImplSDL3_InitForSDLRenderer(window_, renderer_)) throw std::runtime_error("Cannot initialize ImGui SDL host");
            if (!ImGui_ImplSDLRenderer3_Init(renderer_)) throw std::runtime_error("Cannot initialize editor renderer");
        }
        platformReady_ = true; SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        SDL_RaiseWindow(window_);
    }
    void requestDialog(int kind) {
        dialog_->kind = kind; dialog_->pending = true;
        auto* data = new std::shared_ptr<DialogResult>(dialog_);
        if (kind == 1) {
            static const SDL_DialogFileFilter filters[] = {{"Engine SDK ZIP", "zip"}};
            SDL_ShowOpenFileDialog(dialogCallback, data, window_, filters, 1, nullptr, false);
        } else if (kind == 4) {
            static const SDL_DialogFileFilter filters[] = {{"Mochi Club project", "sagelab"}};
            SDL_ShowOpenFileDialog(dialogCallback, data, window_, filters, 1, nullptr, false);
        } else if (kind == 5) {
            SDL_ShowOpenFileDialog(dialogCallback, data, window_, nullptr, 0, nullptr, false);
        } else SDL_ShowOpenFolderDialog(dialogCallback, data, window_, nullptr, false);
    }
    void startImport(std::string path, int kind) {
        if (import_.valid()) return;
        status_ = kind == 1 ? "Validating engine SDK and SHA-256 hashes…" : "Inspecting toolchain…";
        import_ = std::async(std::launch::async, [this, path = std::move(path), kind] {
            if (kind == 1) { auto sdk = registry_.importSdk(path); return "Imported SAGE " + sdk.version + ". Select Use SDK to load it."; }
            auto t = inspectToolchain(path); registry_.saveToolchain(t);
            return "Registered " + t.name + (t.hashesVerified ? " · SHA-256 verified" : " · local compiler configuration");
        });
    }
    void openProject(const fs::path& path) {
        auto p = Project::open(path);
        closeScene(); sceneRuntime_.reset();
        for (auto& entry : thumbs_) destroyThumbGpu(entry.second);
        thumbs_.clear();
        project_ = std::move(p); selectedAsset_.clear(); lastBuild_.reset(); buildLog_.clear();
        registry_.select("project", project_->manifest.string());
        focusAssets_ = true;
        requestThumbs();
        auto sdk = std::find_if(sdks_.begin(),sdks_.end(),[&](const auto& x){return x.id==project_->sdkId;});
        if(sdk != sdks_.end()) { if(active_ != sdk->id) pending_=sdk->id; status_="Opened " + project_->name; }
        else { status_="Project opened. Its pinned SDK is not installed; import it in Preferences to build and edit scenes."; return; }
        const auto last = registry_.selected("scene");
        for (const auto& a : project_->assets) if (a.kind == "scene" && a.id == last) {
            try { openScene(a); } catch (const std::exception& e) { status_ = e.what(); }
            break;
        }
    }
    void buildProjectAssets() {
        if (!project_ || busy()) return;
        auto sdk=std::find_if(sdks_.begin(),sdks_.end(),[&](const auto& x){return x.id==project_->sdkId;});
        if(sdk==sdks_.end()) { status_="Install this project's pinned SDK before building."; return; }
        std::string compiler;
        if(!project_->toolchainId.empty()) {
            auto tool=std::find_if(toolchains_.begin(),toolchains_.end(),[&](const auto& x){return x.id==project_->toolchainId;});
            if(tool==toolchains_.end()){status_="The project's pinned toolchain is not installed.";return;}
            compiler=tool->glslc.string();
        }
        cancelBuild_=false; status_="Building project assets…"; buildLog_.clear();
        buildTask_=std::async(std::launch::async,[this, project=*project_, sdk=*sdk, compiler]{return buildProject(project,sdk,compiler,cancelBuild_);});
    }
    void closeProject() {
        closeScene(); sceneRuntime_.reset();
        for (auto& entry : thumbs_) destroyThumbGpu(entry.second);
        thumbs_.clear();
        project_.reset(); selectedAsset_.clear(); lastBuild_.reset(); buildLog_.clear();
        registry_.select("project", "");
    }
    SceneRuntime& scenes() {
        if (!project_) throw std::runtime_error("Open a project first");
        if (sceneRuntime_ && sceneRuntime_->sdkId() == project_->sdkId) return *sceneRuntime_;
        auto sdk = std::find_if(sdks_.begin(), sdks_.end(), [&](const auto& x) { return x.id == project_->sdkId; });
        if (sdk == sdks_.end()) throw std::runtime_error("Scenes need this project's pinned SDK (" + project_->sdkId + "); import it in Preferences.");
        sceneRuntime_ = loadSageScenes(*sdk);
        return *sceneRuntime_;
    }
    void showScene(std::unique_ptr<SceneDocument> doc) {
        closeScene();
        scene_ = std::move(doc);
        sceneView_.frameAll(*scene_);
        registry_.select("scene", scene_->assetId());
        inspectEntity_ = true; focusViewport_ = true;
    }
    static std::string sceneTitle(const ProjectAsset& asset) { return fs::path(asset.name).stem().string(); }
    void openScene(const ProjectAsset& asset) {
        if (asset.kind != "scene") throw std::runtime_error(asset.name + " is not a scene");
        const auto path = project_->sourcePath(asset);
        auto world = scenes().load(SceneDocument::read(path));
        showScene(std::make_unique<SceneDocument>(std::move(world), asset.id, sceneTitle(asset), path));
        status_ = "Opened scene " + scene_->name() + " · " + std::to_string(scene_->index().nodes.size()) + " entities";
    }
    void createScene() {
        if (!project_ || busy()) return;
        auto world = scenes().create();
        const auto asset = project_->createScene(sceneName_, world->serialize());
        showScene(std::make_unique<SceneDocument>(std::move(world), asset.id, sceneTitle(asset), project_->sourcePath(asset)));
        selectedAsset_ = asset.id;
        status_ = "Created scene " + scene_->name();
    }
    void closeScene() {
        if (!scene_) return;
        sceneView_.cancel(scene_.get());
        scene_.reset(); sceneView_.reset(); scenePanels_.reset();
        inspectEntity_ = false;
    }
    bool saveScene() {
        if (!scene_ || sceneView_.dragging()) return false;
        try { scene_->save(); status_ = "Saved " + scene_->name(); return true; }
        catch (const std::exception& e) { status_ = "Could not save " + scene_->name() + ": " + e.what(); return false; }
    }
    // Runs `action` now, or once the user saves or discards unsaved scene edits.
    void guard(std::function<void()> action) {
        if (scene_ && scene_->dirty()) { afterSave_ = std::move(action); savePrompt_ = true; return; }
        action();
    }
    bool sceneEditable() const { return scene_ && !sceneView_.dragging() && !ImGui::IsAnyItemActive(); }
    void undo() {
        if (!sceneEditable()) return;
        try { const auto name = scene_->journal().undoName(); if (scene_->undo()) status_ = "Undid " + name; }
        catch (const std::exception& e) { status_ = e.what(); }
    }
    void redo() {
        if (!sceneEditable()) return;
        try { const auto name = scene_->journal().redoName(); if (scene_->redo()) status_ = "Redid " + name; }
        catch (const std::exception& e) { status_ = e.what(); }
    }
    void runSceneCommand(const std::function<std::unique_ptr<Command>()>& make) {
        if (!sceneEditable()) return;
        try { scene_->execute(make()); inspectEntity_ = true; } catch (const std::exception& e) { status_ = e.what(); }
    }
    void addEntity(NewEntity kind, Guid parent) {
        runSceneCommand([&] {
            auto state = newEntity(*scene_, kind, parent, sceneView_.placement());
            const auto label = state.label;
            return createCommand({std::move(state)}, "Add " + label);
        });
    }
    void deleteSelection() {
        if (!scene_ || scene_->selection().null()) return;
        runSceneCommand([&] { return deleteCommand(scene_->world(), scene_->selection()); });
    }
    void handle(const ScenePanels::Requests& r) {
        if (!scene_) return;
        if (r.add) addEntity(*r.add, r.addParent);
        if (r.remove) deleteSelection();
        if (r.frame) sceneView_.frameSelection(*scene_);
    }
    void destroyThumbGpu(Thumb& t) {
        if (t.sdl) { SDL_DestroyTexture(t.sdl); t.sdl = nullptr; }
#ifdef SAGELAB_IMGUI_HAS_VULKAN
        if (t.view && backend_ && thumbVkReady_) {
            auto device = reinterpret_cast<VkDevice>(backend_->nativeDevice().device);
            ImGui_ImplVulkan_RemoveTexture(reinterpret_cast<VkDescriptorSet>(t.texture));
            thumbVk_.DestroyImageView(device, t.view, nullptr);
            thumbVk_.DestroyImage(device, t.image, nullptr);
            thumbVk_.FreeMemory(device, t.memory, nullptr);
            t.view = VK_NULL_HANDLE; t.image = VK_NULL_HANDLE; t.memory = VK_NULL_HANDLE;
        }
#endif
        t.texture = {};
    }
    void requestThumbs() {
        if (!project_ || thumbTask_.valid()) return;
        struct Job { std::string id; fs::path path; fs::file_time_type mtime; uintmax_t size; };
        std::vector<Job> jobs;
        for (const auto& a : project_->assets) {
            if (a.kind != "texture") continue;
            std::error_code ec;
            auto path = project_->root() / a.source;
            auto mtime = fs::last_write_time(path, ec); if (ec) continue;
            auto size = fs::file_size(path, ec); if (ec) continue;
            auto it = thumbs_.find(a.id);
            if (it != thumbs_.end() && it->second.mtime == mtime && it->second.size == size) continue;
            jobs.push_back({a.id, path, mtime, size});
        }
        if (jobs.empty()) return;
        thumbTask_ = std::async(std::launch::async, [jobs] {
            std::vector<DecodedThumb> out;
            for (const auto& j : jobs) out.push_back({j.id, makeThumbnail(j.path, 256), j.mtime, j.size});
            return out;
        });
    }
    void mergeThumbs() {
        if (thumbTask_.valid() && thumbTask_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try {
                for (auto& d : thumbTask_.get()) {
                    if (!project_) break;
                    bool known = false;
                    for (const auto& a : project_->assets) if (a.id == d.id) { known = true; break; }
                    if (!known) continue;
                    auto& t = thumbs_[d.id];
                    destroyThumbGpu(t);
                    t.pixels = std::move(d.pixels); t.mtime = d.mtime; t.size = d.size;
                }
            } catch (const std::exception& e) { status_ = e.what(); }
        }
        if (project_ && std::chrono::steady_clock::now() - lastThumbScan_ > std::chrono::seconds(1)) {
            lastThumbScan_ = std::chrono::steady_clock::now();
            for (auto it = thumbs_.begin(); it != thumbs_.end();) {
                bool known = false;
                for (const auto& a : project_->assets) if (a.id == it->first) { known = true; break; }
                if (known) ++it;
                else { destroyThumbGpu(it->second); it = thumbs_.erase(it); }
            }
            requestThumbs();
        }
    }
    void uploadThumbs() {
        for (auto& entry : thumbs_) {
            auto& t = entry.second;
            if (t.pixels.rgba.empty() || t.texture) continue;
            if (renderer_) {
                t.sdl = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, t.pixels.width, t.pixels.height);
                if (!t.sdl) continue;
                SDL_UpdateTexture(t.sdl, nullptr, t.pixels.rgba.data(), t.pixels.width * 4);
                t.texture = reinterpret_cast<ImTextureID>(t.sdl);
            }
#ifdef SAGELAB_IMGUI_HAS_VULKAN
            else if (backend_ && vulkanReady_) uploadThumbVulkan(t);
#endif
        }
    }
#ifdef SAGELAB_IMGUI_HAS_VULKAN
    void uploadThumbVulkan(Thumb& t) {
        auto nd = backend_->nativeDevice();
        if (!thumbVkReady_) { thumbVkReady_ = thumbVk_.load(nd); if (!thumbVkReady_) return; }
        auto device = reinterpret_cast<VkDevice>(nd.device);
        auto physical = reinterpret_cast<VkPhysicalDevice>(nd.physicalDevice);
        auto queue = reinterpret_cast<VkQueue>(nd.queue);
        const uint32_t w = uint32_t(t.pixels.width), h = uint32_t(t.pixels.height);
        const VkDeviceSize bytes = VkDeviceSize(w) * h * 4;
        auto fail = [&] {
            if (t.view) { thumbVk_.DestroyImageView(device, t.view, nullptr); t.view = VK_NULL_HANDLE; }
            if (t.image) { thumbVk_.DestroyImage(device, t.image, nullptr); t.image = VK_NULL_HANDLE; }
            if (t.memory) { thumbVk_.FreeMemory(device, t.memory, nullptr); t.memory = VK_NULL_HANDLE; }
        };
        VkPhysicalDeviceMemoryProperties props;
        thumbVk_.GetPhysicalDeviceMemoryProperties(physical, &props);
        auto memoryType = [&](uint32_t bits, VkMemoryPropertyFlags flags) -> uint32_t {
            for (uint32_t i = 0; i < props.memoryTypeCount; ++i)
                if ((bits & (1u << i)) && (props.memoryTypes[i].propertyFlags & flags) == flags) return i;
            return UINT32_MAX;
        };
        VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
        imageInfo.extent = {w, h, 1};
        imageInfo.mipLevels = 1; imageInfo.arrayLayers = 1;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (thumbVk_.CreateImage(device, &imageInfo, nullptr, &t.image) != VK_SUCCESS) { t.image = VK_NULL_HANDLE; return; }
        VkMemoryRequirements req;
        thumbVk_.GetImageMemoryRequirements(device, t.image, &req);
        uint32_t index = memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (index == UINT32_MAX) index = memoryType(req.memoryTypeBits, 0);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size; alloc.memoryTypeIndex = index;
        if (index == UINT32_MAX || thumbVk_.AllocateMemory(device, &alloc, nullptr, &t.memory) != VK_SUCCESS) { fail(); return; }
        thumbVk_.BindImageMemory(device, t.image, t.memory, 0);

        VkBuffer staging = VK_NULL_HANDLE;
        VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
        VkBufferCreateInfo bufferInfo{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bufferInfo.size = bytes; bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        if (thumbVk_.CreateBuffer(device, &bufferInfo, nullptr, &staging) != VK_SUCCESS) { fail(); return; }
        VkMemoryRequirements bufferReq;
        thumbVk_.GetBufferMemoryRequirements(device, staging, &bufferReq);
        index = memoryType(bufferReq.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        alloc.allocationSize = bufferReq.size; alloc.memoryTypeIndex = index;
        if (index == UINT32_MAX || thumbVk_.AllocateMemory(device, &alloc, nullptr, &stagingMemory) != VK_SUCCESS) {
            thumbVk_.DestroyBuffer(device, staging, nullptr); fail(); return;
        }
        thumbVk_.BindBufferMemory(device, staging, stagingMemory, 0);
        void* mapped = nullptr;
        thumbVk_.MapMemory(device, stagingMemory, 0, bytes, 0, &mapped);
        std::memcpy(mapped, t.pixels.rgba.data(), size_t(bytes));
        thumbVk_.UnmapMemory(device, stagingMemory);

        if (!thumbPool_) {
            VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
            poolInfo.queueFamilyIndex = nd.queueFamily;
            if (thumbVk_.CreateCommandPool(device, &poolInfo, nullptr, &thumbPool_) != VK_SUCCESS) {
                thumbPool_ = VK_NULL_HANDLE;
                thumbVk_.DestroyBuffer(device, staging, nullptr); thumbVk_.FreeMemory(device, stagingMemory, nullptr);
                fail(); return;
            }
        }
        VkCommandBuffer cmd;
        VkCommandBufferAllocateInfo cmdAlloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cmdAlloc.commandPool = thumbPool_; cmdAlloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; cmdAlloc.commandBufferCount = 1;
        thumbVk_.AllocateCommandBuffers(device, &cmdAlloc, &cmd);
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        thumbVk_.BeginCommandBuffer(cmd, &begin);
        auto barrier = [&](VkImageLayout from, VkImageLayout to, VkAccessFlags srcAccess, VkAccessFlags dstAccess,
                           VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage) {
            VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            b.srcAccessMask = srcAccess; b.dstAccessMask = dstAccess;
            b.oldLayout = from; b.newLayout = to;
            b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = t.image; b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            thumbVk_.CmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
        };
        barrier(VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {w, h, 1};
        thumbVk_.CmdCopyBufferToImage(cmd, staging, t.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        barrier(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        thumbVk_.EndCommandBuffer(cmd);
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1; submit.pCommandBuffers = &cmd;
        thumbVk_.QueueSubmit(queue, 1, &submit, VK_NULL_HANDLE);
        thumbVk_.QueueWaitIdle(queue);
        thumbVk_.FreeCommandBuffers(device, thumbPool_, 1, &cmd);
        thumbVk_.DestroyBuffer(device, staging, nullptr);
        thumbVk_.FreeMemory(device, stagingMemory, nullptr);

        VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        viewInfo.image = t.image; viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
        viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (thumbVk_.CreateImageView(device, &viewInfo, nullptr, &t.view) != VK_SUCCESS) { t.view = VK_NULL_HANDLE; fail(); return; }
        t.texture = reinterpret_cast<ImTextureID>(ImGui_ImplVulkan_AddTexture(t.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL));
        if (!t.texture) fail();
    }
#endif
    static const char* kindGlyph(const std::string& kind) {
        if (kind == "mesh") return icon::Cube;
        if (kind == "texture") return icon::BoundingBox;
        if (kind == "material") return icon::Palette;
        if (kind == "schema") return icon::FileCode;
        if (kind == "scene") return icon::TreeStructure;
        return icon::Package;
    }
    void poll() {
        {
            std::lock_guard<std::mutex> lock(dialog_->mutex);
            if (!dialog_->error.empty()) { status_ = dialog_->error; dialog_->error.clear(); }
            if (!dialog_->path.empty()) {
                auto path=std::move(dialog_->path); dialog_->path.clear();
                try {
                    if(dialog_->kind==3) { projectFolder_=path; newProject_=true; }
                    else if(dialog_->kind==4) guard([this,path]{ try { openProject(path); } catch(const std::exception& e) { status_=e.what(); } });
                    else if(dialog_->kind==5 && project_) {
                        status_="Importing source files…";
                        projectTask_=std::async(std::launch::async,[project=*project_,path]() mutable {project.importAsset(path);return project;});
                    } else startImport(path,dialog_->kind);
                } catch(const std::exception& e) {status_=e.what();}
            }
        }
        if (import_.valid() && import_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try { status_ = import_.get(); reload(); }
            catch (const std::exception& e) { status_ = e.what(); }
        }
        if(projectTask_.valid() && projectTask_.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            try { project_=projectTask_.get(); selectedAsset_=project_->assets.back().id; status_="Imported " + project_->assets.back().name; requestThumbs(); }
            catch(const std::exception& e) { status_=e.what(); }
        }
        mergeThumbs();
        if(buildTask_.valid() && buildTask_.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            try { lastBuild_=buildTask_.get(); buildLog_=lastBuild_->diagnostics;
                status_="Build complete · " + std::to_string(lastBuild_->rebuilt) + " rebuilt · " + std::to_string(lastBuild_->cached) + " cached";
                if (scene_ && scene_->dirty()) status_ += " · unsaved edits to " + scene_->name() + " were not built";
            } catch(const std::exception& e) { status_=e.what(); buildLog_.push_back(status_); }
        }
        // Screenshot runs read back the SDL renderer, so they keep the SDK-free workspace.
        if (!screenshotPath_.empty() && pending_ != "none") pending_.clear();
        if (!pending_.empty()) {
            const auto target = pending_; pending_.clear();
            try {
                if (target == "none") { openWindow(nullptr); registry_.select("engine", ""); status_ = "Engine unloaded."; }
                else {
                    auto it = std::find_if(sdks_.begin(), sdks_.end(), [&](const Sdk& s) { return s.id == target; });
                    if (it == sdks_.end()) throw std::runtime_error("Selected SDK is no longer installed");
                    openWindow(&*it); registry_.select("engine", target); status_ = "SAGE " + it->version + " loaded. Two viewports share one Vulkan device.";
                }
            } catch (const std::exception& e) { status_ = e.what(); openWindow(nullptr); preferences_ = true; }
        }
    }
    void layout(ImGuiID dock) {
        if (!resetLayout_ && ImGui::DockBuilderGetNode(dock)) return;
        resetLayout_ = false;
        ImGui::DockBuilderRemoveNode(dock);
        ImGui::DockBuilderAddNode(dock, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dock, ImGui::GetMainViewport()->WorkSize);
        ImGuiID center = dock, left, right, bottom;
        ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.18f, &left, &center);
        ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.26f, &right, &center);
        ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.24f, &bottom, &center);
        ImGuiID preview, inspector;
        ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.42f, &preview, &inspector);
        ImGui::DockBuilderDockWindow(pane::scene.c_str(), left); ImGui::DockBuilderDockWindow(pane::viewport.c_str(), center);
        ImGui::DockBuilderDockWindow(pane::inspector.c_str(), inspector); ImGui::DockBuilderDockWindow(pane::preview.c_str(), preview);
        ImGui::DockBuilderDockWindow(pane::activity.c_str(), bottom); ImGui::DockBuilderDockWindow(pane::assets.c_str(), bottom);
        ImGui::DockBuilderFinish(dock);
    }
    void pathField(const char* id, const char* hint, char* value, size_t capacity, int kind) {
        ImGui::PushID(id);
        ImGui::SetNextItemWidth(std::max(100.0f, ImGui::GetContentRegionAvail().x - 100));
        ImGui::InputTextWithHint("##path", hint, value, capacity);
        ImGui::SameLine();
        if (nodo::button(icon::FolderOpen, "Browse", "Choose a file or folder")) requestDialog(kind);
        ImGui::PopID();
    }
    void engineSettings() {
        nodo::heading(fonts_, "Engine SDKs");
        nodo::muted("Choose the engine behind your workspace. Installed versions live side by side.");
        nodo::rule(); nodo::eyebrow(fonts_, "ADD AN ENGINE");
        pathField("engine-path", "Path to a SAGE SDK .zip", sdkPath_, sizeof(sdkPath_), 1);
        ImGui::BeginDisabled(!sdkPath_[0]);
        if (nodo::button(icon::Plus, "Import SDK", "Validate and install the selected SDK", true)) startImport(sdkPath_, 1);
        ImGui::EndDisabled(); nodo::rule();
        nodo::eyebrow(fonts_, "INSTALLED ENGINES");
        if (sdks_.empty()) nodo::muted("Your installed engine versions will appear here.");
        for (const auto& sdk : sdks_) {
            ImGui::PushID(sdk.id.c_str());
            bool active = active_ == sdk.id;
            ImGui::PushFont(fonts_.medium, 21);
            bool open = ImGui::TreeNodeEx("sdk", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth,
                                         "%s  SAGE %s", icon::Cube, sdk.version.c_str());
            ImGui::PopFont();
            if (open) {
                nodo::badge(active ? "Active engine" : "Verified SDK");
                nodo::mono(fonts_, (sdk.target + "  /  " + sdk.license).c_str());
                nodo::muted((std::to_string(sdk.manifest.at("files").elements().size()) + " files checked · SHA-256 verified").c_str());
                if (!active && nodo::button(icon::Check, "Use SDK", "Load this engine into the editor", true)) pending_ = sdk.id;
                if (active && nodo::button(icon::X, "Unload SDK", "Return to the engine setup workspace")) pending_ = "none";
                if (ImGui::TreeNode("Installation & compatibility")) {
                    nodo::eyebrow(fonts_, "INSTALL LOCATION"); nodo::mono(fonts_, sdk.root.string().c_str());
                    nodo::rule();
                    for (const char* group : {"formats", "capabilities"}) {
                        nodo::eyebrow(fonts_, group[0] == 'f' ? "SUPPORTED FORMATS" : "CAPABILITIES");
                        auto values = sdk.manifest.at(group);
                        if (ImGui::BeginTable(group, 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                            for (const auto& key : values.keys()) {
                                ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextUnformatted(key.c_str()); ImGui::TableNextColumn();
                                if (group[0] == 'f') nodo::mono(fonts_, ("v" + std::to_string(values.at(key.c_str()).integer())).c_str());
                                else ImGui::TextColored(values.at(key.c_str()).boolean() ? nodo::color::accent : nodo::color::muted,
                                                       "%s", values.at(key.c_str()).boolean() ? "Available" : "Unavailable");
                            }
                            ImGui::EndTable();
                        }
                    }
                    ImGui::TreePop();
                }
                ImGui::TreePop();
            }
            nodo::rule(); ImGui::PopID();
        }
        for (const auto& error : registryErrors_) ImGui::TextWrapped("%s  %s", icon::WarningCircle, error.c_str());
    }
    void toolchainSettings() {
        nodo::heading(fonts_, "Toolchains");
        nodo::muted("Keep desktop and cross-platform build tools in one place.");
        nodo::rule(); nodo::eyebrow(fonts_, "REGISTER AN INSTALLED TOOLCHAIN");
        pathField("toolchain-path", "NIMBUS, KUMO, or a toolchain configuration folder", toolchainPath_, sizeof(toolchainPath_), 2);
        ImGui::BeginDisabled(!toolchainPath_[0]);
        if (nodo::button(icon::Plus, "Inspect & register", "Inspect the toolchain and verify its manifest", true)) startImport(toolchainPath_, 2);
        ImGui::EndDisabled(); nodo::rule();
        if (ImGui::CollapsingHeader("Configure host compilers")) {
            auto field = [this](const char* label, char* value, size_t capacity) {
                nodo::eyebrow(fonts_, label); ImGui::SetNextItemWidth(-1); const std::string id = std::string("##") + label;
                ImGui::InputText(id.c_str(), value, capacity);
            };
            field("NAME", hostName_, sizeof(hostName_)); field("TARGET TRIPLE", hostTarget_, sizeof(hostTarget_));
            field("C COMPILER", cc_, sizeof(cc_)); field("C++ COMPILER", cxx_, sizeof(cxx_));
            field("GLSLC · OPTIONAL", glslc_, sizeof(glslc_)); field("CMAKE TOOLCHAIN · OPTIONAL", cmake_, sizeof(cmake_));
            if (nodo::button(icon::Check, "Save host toolchain")) {
                try {
                    Toolchain t; t.name = hostName_; t.version = "host"; t.target = hostTarget_; t.cCompiler = cc_; t.cxxCompiler = cxx_; t.glslc = glslc_; t.cmakeToolchain = cmake_;
                    registry_.saveToolchain(t); reload(); status_ = "Host toolchain saved.";
                } catch (const std::exception& e) { status_ = e.what(); }
            }
            nodo::rule();
        }
        nodo::eyebrow(fonts_, "REGISTERED TOOLCHAINS");
        if (toolchains_.empty()) nodo::muted("Add a toolchain when you are ready to configure builds.");
        auto selected = registry_.selected("toolchain");
        for (const auto& t : toolchains_) {
            ImGui::PushID(t.id.c_str());
            if (ImGui::TreeNodeEx("toolchain", ImGuiTreeNodeFlags_DefaultOpen, "%s  %s", icon::Wrench, t.name.c_str())) {
                if (selected == t.id) nodo::badge("Selected toolchain");
                nodo::mono(fonts_, (t.version + "  /  " + t.target).c_str());
                nodo::muted(t.integrity.empty() ? "Local compiler configuration" : t.integrity.c_str());
                if (t.cxxCompiler.empty()) ImGui::TextWrapped("%s  C-only profile. SAGE builds require a C++ cross-toolchain.", icon::Info);
                nodo::eyebrow(fonts_, "C COMPILER"); nodo::mono(fonts_, t.cCompiler.string().c_str());
                if (!t.cxxCompiler.empty()) { nodo::eyebrow(fonts_, "C++ COMPILER"); nodo::mono(fonts_, t.cxxCompiler.string().c_str()); }
                if (!t.glslc.empty()) { nodo::eyebrow(fonts_, "GLSLC"); nodo::mono(fonts_, t.glslc.string().c_str()); }
                if (!t.cmakeToolchain.empty()) { nodo::eyebrow(fonts_, "CMAKE"); nodo::mono(fonts_, t.cmakeToolchain.string().c_str()); }
                bool available = true;
                try { validateToolchain(t); } catch (const std::exception& e) { available = false; nodo::muted(e.what()); }
                ImGui::BeginDisabled(!available || selected == t.id);
                if (nodo::button(icon::Check, "Select toolchain")) registry_.select("toolchain", t.id);
                ImGui::EndDisabled(); ImGui::TreePop();
            }
            nodo::rule(); ImGui::PopID();
        }
    }
    void appearanceSettings() {
        nodo::heading(fonts_, "Appearance");
        nodo::muted("NodoUI · a thoughtful space for making worlds.");
        nodo::rule(); nodo::eyebrow(fonts_, "WORKSPACE DENSITY");
        auto density = [&](const char* label, bool compact) {
            if (ImGui::RadioButton(label, compact_ == compact)) {
                setDensity(compact);
            }
        };
        density("Balanced", false); ImGui::SameLine(); density("Compact", true);
        nodo::muted("Balanced leaves room between groups. Compact keeps more controls in view.");
        nodo::rule(); nodo::eyebrow(fonts_, "INTERFACE · M PLUS 2");
        nodo::heading(fonts_, "A little space. A clearer idea.", 23);
        ImGui::TextUnformatted("Mochi Club  /  餅部  /  0123456789");
        nodo::muted("Regular for reading. Medium for hierarchy. The same family throughout the workspace.");
        nodo::rule(); nodo::eyebrow(fonts_, "CODE · M PLUS 1 CODE");
        nodo::muted("A related monospaced face for source, paths, and precise values.");
        ImGui::BeginChild("code-preview", {0, 150}, ImGuiChildFlags_Borders);
        ImGui::PushFont(fonts_.code, 16);
        ImGui::TextColored(nodo::color::muted, "-- Type specimen / Lua syntax");
        ImGui::TextColored(nodo::color::accent, "function update(dt)");
        ImGui::TextUnformatted("    local speed = 2.5\n    player:move(speed * dt)");
        ImGui::TextColored(nodo::color::accent, "end");
        ImGui::PopFont(); ImGui::EndChild();
        nodo::muted("Font preview only. The game scripting language is still an open design decision.");
        nodo::rule(); nodo::eyebrow(fonts_, "SMALL TEXT · GEIST PIXEL");
        ImGui::PushFont(fonts_.micro, 13);
        ImGui::TextUnformatted("FRAME 024  /  60 FPS  /  128 MiB");
        ImGui::PopFont();
        nodo::muted("A small type specimen for labels and compact metadata, around a 10pt scale.");
        nodo::rule(); nodo::eyebrow(fonts_, "ICONS · PHOSPHOR");
        ImGui::PushFont(fonts_.body, 22);
        ImGui::Text("%s   %s   %s   %s   %s   %s", icon::Cube, icon::TreeStructure, icon::Graph, icon::BezierCurve, icon::Code, icon::SlidersHorizontal);
        ImGui::PopFont();
        nodo::muted("One regular stroke weight, paired with labels and descriptive tooltips.");
    }
    void header() {
        if (ImGui::BeginMainMenuBar()) {
            const auto mark = ImGui::GetCursorScreenPos(); nodo::mark({mark.x, mark.y + 1}, 23);
            ImGui::Dummy({28, 24}); ImGui::SameLine(0, 4);
            ImGui::PushFont(fonts_.medium, 18); ImGui::TextUnformatted("Mochi Club"); ImGui::PopFont(); ImGui::SameLine(0, 24);
            if (ImGui::BeginMenu("File")) {
                ImGui::BeginDisabled(busy());
                if(ImGui::MenuItem("New project…", "Cmd+N")) requestDialog(3);
                if(ImGui::MenuItem("Open project…", "Cmd+O")) requestDialog(4);
                if(ImGui::MenuItem("Import asset…", nullptr, false, project_.has_value())) requestDialog(5);
                if(ImGui::MenuItem("Build assets", "Cmd+B", false, project_.has_value())) buildProjectAssets();
                ImGui::Separator();
                if(ImGui::MenuItem("New scene…", nullptr, false, project_.has_value())) newScene_ = true;
                ImGui::EndDisabled();
                if(ImGui::MenuItem("Save scene", "Cmd+S", false, scene_ && scene_->dirty() && !sceneView_.dragging())) saveScene();
                if(ImGui::MenuItem("Close scene", nullptr, false, scene_ != nullptr)) guard([this] { closeScene(); status_ = "Scene closed."; });
                ImGui::Separator();
                ImGui::BeginDisabled(busy());
                if(ImGui::MenuItem("Close project", nullptr, false, project_.has_value())) guard([this] { closeProject(); });
                ImGui::EndDisabled(); ImGui::Separator();
                if (ImGui::MenuItem("Preferences…", "Cmd+,")) showPreferences();
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Edit")) {
                const bool editable = scene_ && !sceneView_.dragging();
                const std::string undoLabel = scene_ && scene_->journal().canUndo() ? "Undo " + scene_->journal().undoName() : "Undo";
                const std::string redoLabel = scene_ && scene_->journal().canRedo() ? "Redo " + scene_->journal().redoName() : "Redo";
                if (ImGui::MenuItem(undoLabel.c_str(), "Cmd+Z", false, editable && scene_->journal().canUndo())) undo();
                if (ImGui::MenuItem(redoLabel.c_str(), "Cmd+Shift+Z", false, editable && scene_->journal().canRedo())) redo();
                ImGui::Separator();
                if (ImGui::BeginMenu("Add entity", editable)) {
                    const Guid parent = scene_ ? scene_->selection() : Guid{};
                    if (ImGui::MenuItem("Empty")) addEntity(NewEntity::Empty, {});
                    if (ImGui::MenuItem("Box")) addEntity(NewEntity::Box, {});
                    if (ImGui::MenuItem("Sphere")) addEntity(NewEntity::Sphere, {});
                    if (ImGui::MenuItem("Capsule")) addEntity(NewEntity::Capsule, {});
                    ImGui::Separator();
                    if (ImGui::MenuItem("Empty child of selection", nullptr, false, !parent.null())) addEntity(NewEntity::Empty, parent);
                    ImGui::EndMenu();
                }
                const bool selected = editable && !scene_->selection().null();
                if (ImGui::MenuItem("Delete", "Delete", false, selected)) deleteSelection();
                if (ImGui::MenuItem("Frame selection", "F", false, selected)) sceneView_.frameSelection(*scene_);
                if (ImGui::MenuItem("Frame all", "Home", false, scene_ != nullptr)) sceneView_.frameAll(*scene_);
                ImGui::Separator();
                const char* tools[] = {"Select", "Move", "Rotate", "Scale"};
                const char* keys[] = {"Q", "W", "E", "R"};
                for (int t = 0; t < 4; ++t)
                    if (ImGui::MenuItem(tools[t], keys[t], int(sceneView_.tool) == t, editable)) sceneView_.tool = Tool(t);
                if (ImGui::MenuItem("Snap to grid", nullptr, sceneView_.snap.enabled)) sceneView_.snap.enabled = !sceneView_.snap.enabled;
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("View")) {
                if (ImGui::MenuItem("Command shelf", nullptr, shelfExpanded_)) shelfExpanded_ = !shelfExpanded_;
                if (ImGui::MenuItem("Reset workspace")) resetLayout_ = true;
                if (ImGui::MenuItem("Appearance…")) showPreferences(2);
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Help")) {
                if (ImGui::MenuItem("Find a command…", "Cmd+K")) showCommands();
                if (ImGui::MenuItem("About Mochi Club")) about_ = true;
                ImGui::EndMenu();
            }
            const float width = ImGui::GetWindowWidth() > 1000 ? 246.0f : 130.0f;
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - width - 12));
            if (nodo::button(icon::MagnifyingGlass, ImGui::GetWindowWidth() > 1000 ? "Find a command   Cmd+K" : "Commands", "Search available editor actions (Cmd+K)", false, {width, 0})) showCommands();
            ImGui::EndMainMenuBar();
        }
        const auto flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16, 7});
        if (ImGui::BeginViewportSideBar("##NodoShelf", ImGui::GetMainViewport(), ImGuiDir_Up, shelfExpanded_ ? 100 : 44, flags)) {
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10, 4});
            auto tab = [&](const char* label, int index, float width) {
                if (shelfTab_ == index) ImGui::PushStyleColor(ImGuiCol_Button, nodo::color::selected);
                bool selected = ImGui::Button(label, {width, 30});
                if (shelfTab_ == index) ImGui::PopStyleColor();
                if (selected) shelfTab_ = index;
            };
            tab("Workspace", 0, 110); ImGui::SameLine(); tab("Engine & build", 1, 140);
            ImGui::SameLine(); ImGui::TextColored(nodo::color::muted, "  /  %s%s%s%s", project_ ? project_->name.c_str() : "No project open",
                scene_ ? "  /  " : "", scene_ ? scene_->name().c_str() : "", scene_ && scene_->dirty() ? " ·" : "");
            ImGui::SameLine(ImGui::GetWindowWidth() - 46);
            if (nodo::button(shelfExpanded_ ? icon::CaretUp : icon::CaretDown, "##collapse", "Expand or collapse the command shelf")) shelfExpanded_ = !shelfExpanded_;
            ImGui::PopStyleVar();
            if (shelfExpanded_) {
                ImGui::Spacing();
                if (shelfTab_ == 0) {
                    if (nodo::button(icon::Cube, "Scene view", "Focus the scene viewport")) ImGui::SetWindowFocus(pane::viewport.c_str());
                    ImGui::SameLine(); if (nodo::button(icon::TreeStructure, "Scene", "Focus the scene hierarchy")) ImGui::SetWindowFocus(pane::scene.c_str());
                    ImGui::SameLine(); if (nodo::button(icon::SlidersHorizontal, "Inspector", "Focus object properties")) ImGui::SetWindowFocus(pane::inspector.c_str());
                    ImGui::SameLine(); if (nodo::button(icon::FolderSimple, "Assets", "Focus the asset browser")) ImGui::SetWindowFocus(pane::assets.c_str());
                    if (ImGui::GetWindowWidth() > 850) {
                        ImGui::SameLine(0, 24); if (nodo::button(icon::ArrowCounterClockwise, "Reset layout", "Restore the default dock arrangement")) resetLayout_ = true;
                    }
                } else {
                    if (nodo::button(icon::Package, "Engine SDKs", "Manage installed engine versions")) showPreferences(0);
                    ImGui::SameLine(); if (nodo::button(icon::Wrench, "Toolchains", "Configure desktop and cross-platform builds")) showPreferences(1);
                    ImGui::SameLine(); if (nodo::button(icon::Palette, "Appearance", "Set density and inspect the type system")) showPreferences(2);
                }
            }
        }
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16, 5});
        if (ImGui::BeginViewportSideBar("##NodoStatus", ImGui::GetMainViewport(), ImGuiDir_Down, 34, flags)) {
            ImGui::TextColored(backend_ ? nodo::color::accent : nodo::color::muted, "%s  %s", backend_ ? icon::CheckCircle : icon::Circle,
                               backend_ ? "Engine connected" : "No engine selected");
            ImGui::SameLine(0, 24); ImGui::TextColored(nodo::color::muted, "%s", busy() ? "Working…" : "Ready");
            if (scene_) {
                ImGui::SameLine(0, 24);
                ImGui::TextColored(scene_->dirty() ? nodo::color::accent : nodo::color::muted, "%s  %s%s  ·  %zu undo  ·  %zu redo",
                    icon::TreeStructure, scene_->name().c_str(), scene_->dirty() ? " (unsaved)" : "",
                    scene_->journal().undoDepth(), scene_->journal().redoDepth());
            }
            ImGui::SameLine(ImGui::GetWindowWidth() - 205); ImGui::TextColored(nodo::color::muted, "powered by SAGE·Lab");
        }
        ImGui::End();
        ImGui::PopStyleVar();
    }
    void commandPalette() {
        if (commandPalette_) { ImGui::OpenPopup("Find a command"); commandPalette_ = false; }
        ImGui::SetNextWindowSize({560, 0}, ImGuiCond_Always);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
        if (ImGui::BeginPopupModal("Find a command", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize)) {
            nodo::muted("Search the actions available in this workspace.");
            if (commandFocus_) { ImGui::SetKeyboardFocusHere(); commandFocus_ = false; }
            ImGui::SetNextItemWidth(-1);
            const std::string previousQuery(commandQuery_);
            bool enter = ImGui::InputTextWithHint("##commands", "Type a command…", commandQuery_, sizeof(commandQuery_),
                ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory, [](ImGuiInputTextCallbackData* data) {
                    auto* editor = static_cast<Editor*>(data->UserData);
                    if (editor->commandMatchCount_ > 0) {
                        const int direction = data->EventKey == ImGuiKey_UpArrow ? -1 : 1;
                        editor->commandSelection_ = (editor->commandSelection_ + direction + editor->commandMatchCount_) % editor->commandMatchCount_;
                    }
                    return 0;
                }, this);
            if (previousQuery != commandQuery_) commandSelection_ = 0;
            nodo::rule();
            struct Command {
                std::string name; const char* glyph; int action; std::string asset;
                Command(std::string n, const char* g, int a, std::string id = {}) : name(std::move(n)), glyph(g), action(a), asset(std::move(id)) {}
            };
            std::vector<Command> commands = {{"Manage engine SDKs",icon::Package,0},{"Configure toolchains",icon::Wrench,1},{"Appearance & typography",icon::Palette,2},
                {"Focus scene view",icon::Cube,3},{"Focus scene hierarchy",icon::TreeStructure,4},{"Focus inspector",icon::SlidersHorizontal,5},
                {"Focus assets",icon::FolderSimple,6},{"Focus activity",icon::TerminalWindow,7},{"Reset workspace layout",icon::ArrowCounterClockwise,8},
                {"Toggle command shelf",icon::SidebarSimple,9},{"Use balanced density",icon::SquaresFour,10},{"Use compact density",icon::List,11}};
            if (!busy()) {
                commands.push_back({"New project…",icon::FolderSimple,12});
                commands.push_back({"Open project…",icon::FolderOpen,13});
                if (project_) {
                    commands.push_back({"Import asset…",icon::Plus,14});
                    commands.push_back({"Build assets",icon::Package,15});
                    commands.push_back({"Close project",icon::X,16});
                    commands.push_back({"New scene…",icon::TreeStructure,17});
                    for (const auto& a : project_->assets) if (a.kind == "scene") commands.push_back({"Open scene: " + sceneTitle(a), icon::TreeStructure, 18, a.id});
                }
            }
            if (scene_) {
                commands.push_back({"Save scene",icon::FloppyDisk,19});
                commands.push_back({"Close scene",icon::X,20});
                if (scene_->journal().canUndo()) commands.push_back({"Undo " + scene_->journal().undoName(),icon::ArrowUUpLeft,21});
                if (scene_->journal().canRedo()) commands.push_back({"Redo " + scene_->journal().redoName(),icon::ArrowUUpRight,22});
                commands.push_back({"Frame all entities",icon::FrameCorners,23});
                commands.push_back({"Move tool",icon::ArrowsOutCardinal,24});
                commands.push_back({"Rotate tool",icon::ArrowClockwise,25});
                commands.push_back({"Scale tool",icon::ArrowsOut,26});
                commands.push_back({sceneView_.snap.enabled ? "Turn snapping off" : "Turn snapping on",icon::Magnet,27});
                commands.push_back({"Add empty entity",icon::Plus,28});
                commands.push_back({"Add box",icon::Cube,29});
                if (!scene_->selection().null()) commands.push_back({"Delete selected entity",icon::Trash,30});
            }
            std::string query(commandQuery_); std::transform(query.begin(), query.end(), query.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            unsigned matches = 0;
            for (const auto& command : commands) {
                std::string name(command.name); std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
                if (name.find(query) == std::string::npos) continue;
                const bool selected = int(matches++) == commandSelection_;
                const std::string label = std::string(command.glyph) + "  " + command.name;
                if (ImGui::Selectable(label.c_str(), selected, 0, {0, 28}) || (enter && selected)) {
                    ImGui::CloseCurrentPopup();
                    if (command.action < 3) showPreferences(command.action);
                    else if (command.action == 8) resetLayout_ = true;
                    else if (command.action == 9) shelfExpanded_ = !shelfExpanded_;
                    else if (command.action == 10 || command.action == 11) setDensity(command.action == 11);
                    else if (command.action == 12) requestDialog(3);
                    else if (command.action == 13) requestDialog(4);
                    else if (command.action == 14) requestDialog(5);
                    else if (command.action == 15) buildProjectAssets();
                    else if (command.action == 16) guard([this] { closeProject(); });
                    else if (command.action == 17) newScene_ = true;
                    else if (command.action == 18) {
                        for (const auto& a : project_->assets) if (a.id == command.asset) {
                            auto asset = a;
                            guard([this, asset] { try { openScene(asset); } catch (const std::exception& e) { status_ = e.what(); } });
                        }
                    }
                    else if (command.action == 19) saveScene();
                    else if (command.action == 20) guard([this] { closeScene(); status_ = "Scene closed."; });
                    else if (command.action == 21) undo();
                    else if (command.action == 22) redo();
                    else if (command.action == 23) sceneView_.frameAll(*scene_);
                    else if (command.action >= 24 && command.action <= 26) sceneView_.tool = Tool(command.action - 23);
                    else if (command.action == 27) sceneView_.snap.enabled = !sceneView_.snap.enabled;
                    else if (command.action == 28) addEntity(NewEntity::Empty, {});
                    else if (command.action == 29) addEntity(NewEntity::Box, {});
                    else if (command.action == 30) deleteSelection();
                    else {
                        const char* panels[] = {pane::viewport.c_str(), pane::scene.c_str(), pane::inspector.c_str(), pane::assets.c_str(), pane::activity.c_str()};
                        ImGui::SetWindowFocus(panels[command.action - 3]);
                    }
                }
            }
            commandMatchCount_ = int(matches);
            if (commandSelection_ >= commandMatchCount_) commandSelection_ = 0;
            if (!matches) nodo::muted("No matching command. Try engine, assets, or layout.");
            nodo::rule(); nodo::eyebrow(fonts_, "ARROWS TO CHOOSE  ·  ENTER TO RUN  ·  ESC TO CLOSE");
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
    void preferences() {
        if (!preferences_) return;
        const auto viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowSize({std::min(980.0f, viewport->Size.x - 32), std::min(710.0f, viewport->Size.y - 64)}, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints({720, 480}, {std::numeric_limits<float>::max(), std::numeric_limits<float>::max()});
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_FirstUseEver, {0.5f, 0.5f});
        if (preferencesFocus_) { ImGui::SetNextWindowFocus(); preferencesFocus_ = false; }
        if (ImGui::Begin("Preferences", &preferences_, ImGuiWindowFlags_NoDocking)) {
            ImGui::BeginChild("settings-nav", {172, -47}, ImGuiChildFlags_None);
            nodo::eyebrow(fonts_, "MOCHI CLUB"); ImGui::Spacing();
            const char* names[] = {"Engine SDKs", "Toolchains", "Appearance"};
            const char* glyphs[] = {icon::Package, icon::Wrench, icon::Palette};
            for (int i = 0; i < 3; ++i) {
                const std::string label = std::string(glyphs[i]) + "  " + names[i];
                if (ImGui::Selectable(label.c_str(), settingsTab_ == i, 0, {0, 34})) settingsTab_ = i;
            }
            ImGui::EndChild(); ImGui::SameLine(0, 20);
            ImGui::BeginChild("settings-content", {0, -47}, ImGuiChildFlags_None);
            ImGui::BeginDisabled(busy());
            if (settingsTab_ == 0) engineSettings();
            else if (settingsTab_ == 1) toolchainSettings();
            else appearanceSettings();
            ImGui::EndDisabled(); ImGui::EndChild();
            ImGui::Separator(); nodo::muted(status_.c_str());
        }
        ImGui::End();
    }
    void ui() {
        header();
        ImGuiID dock = ImGui::GetID("MochibuDock"); layout(dock); ImGui::DockSpaceOverViewport(dock);
        if (focusAssets_ && ImGui::FindWindowByName(pane::assets.c_str())) {
            ImGui::SetWindowFocus(pane::assets.c_str()); focusAssets_ = false;
        }
        if (focusViewport_ && ImGui::FindWindowByName(pane::viewport.c_str())) {
            ImGui::SetWindowFocus(pane::viewport.c_str()); focusViewport_ = false;
        }
        ScenePanels::Requests requests;
        ImGui::Begin(pane::scene.c_str());
        if (scene_) {
            nodo::eyebrow(fonts_, ("SCENE / " + scene_->name() + (scene_->dirty() ? "  ·  UNSAVED" : "")).c_str());
            if (scenePanels_.outliner(*scene_, fonts_, requests, status_)) inspectEntity_ = true;
        } else {
            nodo::eyebrow(fonts_, "SCENE COLLECTION"); nodo::rule();
            const float left = nodo::empty(fonts_, icon::TreeStructure, "No scene open",
                project_ ? "Create a scene, or double-click one in Assets." : "Open a project to work on its scenes.", 200);
            if (project_) {
                ImGui::Spacing(); ImGui::SetCursorPosX(left);
                ImGui::BeginDisabled(busy());
                if (nodo::button(icon::Plus, "New scene…", "Create a scene in this project", true)) newScene_ = true;
                ImGui::EndDisabled();
            }
        }
        ImGui::End();
        const ProjectAsset* selected=nullptr;
        if(project_)for(auto& a:project_->assets)if(a.id==selectedAsset_)selected=&a;
        ImGui::Begin(pane::inspector.c_str());
        if (scene_ && inspectEntity_) {
            nodo::eyebrow(fonts_, "ENTITY"); nodo::rule();
            scenePanels_.inspector(*scene_, fonts_, requests, status_);
        } else {
        nodo::eyebrow(fonts_, "SELECTION"); nodo::rule();
        if(selected) {
            ImGui::TextWrapped("%s",selected->name.c_str()); nodo::muted(selected->kind.c_str()); nodo::rule();
            nodo::eyebrow(fonts_, "SOURCE"); ImGui::TextWrapped("%s", selected->source.c_str());
            if(ImGui::Button("Copy source path"))ImGui::SetClipboardText((project_->root()/selected->source).string().c_str());
            nodo::eyebrow(fonts_, "PACK PATH"); ImGui::TextWrapped("%s",selected->virtualPath.c_str());
            nodo::eyebrow(fonts_, "SOURCE FILES"); for(auto& d:selected->dependencies)ImGui::TextWrapped("%s",d.c_str());
            if (selected->kind == "scene") {
                nodo::muted("Scenes are edited in the scene view and saved as SAGEBIN1.");
                ImGui::BeginDisabled(busy());
                if (nodo::button(icon::TreeStructure, "Open scene", "Edit this scene in the scene view", true)) {
                    auto asset = *selected;
                    guard([this, asset] { try { openScene(asset); } catch (const std::exception& e) { status_ = e.what(); } });
                }
                ImGui::EndDisabled();
            } else nodo::muted("Edit source files externally, then Build assets to update their cooked data.");
            nodo::rule();
            if(ImGui::Button("Remove from project"))removeAsset_=selected->id;
        } else nodo::empty(fonts_, icon::SlidersHorizontal, "Nothing selected", "Select an asset to inspect its source and dependencies.", 220);
        }
        ImGui::End();
        ImGui::Begin(pane::viewport.c_str());
        if (!backend_ && !project_) {
            nodo::eyebrow(fonts_, "SCENE / NONE OPEN");
            const float left = nodo::empty(fonts_, icon::Cube, "Start with an engine", "Choose a SAGE SDK to open the scene view.", 285);
            ImGui::Spacing(); ImGui::SetCursorPosX(left);
            if (nodo::button(icon::Package, "Choose engine SDK", "Open engine preferences", true)) showPreferences(0);
        } else {
            nodo::eyebrow(fonts_, scene_ ? ("SCENE / " + scene_->name() + (scene_->dirty() ? "  ·  UNSAVED" : "")).c_str() : "SCENE / NONE OPEN");
            const Guid before = scene_ ? scene_->selection() : Guid{};
            const ImVec2 size = sceneView_.draw(scene_.get(), backend_ ? textures_[0] : ImTextureID{}, fonts_, status_);
            if (backend_) sizes_[0] = size;
            if (scene_ && scene_->selection() != before) inspectEntity_ = true;
            if (scene_ && sceneView_.takeDeleteRequest()) deleteSelection();
        }
        ImGui::End();
        {
            const unsigned i = 1;
            ImGui::Begin(pane::preview.c_str());
            nodo::eyebrow(fonts_, "ASSET PREVIEW");
            const Thumb* previewThumb = nullptr;
            if (selected && selected->kind == "texture") {
                auto it = thumbs_.find(selected->id);
                if (it != thumbs_.end() && it->second.texture) previewThumb = &it->second;
            }
            if (previewThumb) {
                auto avail = ImGui::GetContentRegionAvail();
                const auto& p = previewThumb->pixels;
                float scale = std::min(avail.x / float(p.width), std::max(avail.y - 22, 1.0f) / float(p.height));
                ImGui::Image(previewThumb->texture, {float(p.width) * scale, float(p.height) * scale});
                nodo::muted("Source preview · Build assets cooks it into the pack.");
            } else if (backend_) {
                auto size = ImGui::GetContentRegionAvail(); size.x = std::max(size.x, 1.0f); size.y = std::max(size.y, 1.0f);
                sizes_[i] = size; ImGui::Image(textures_[i], size);
            } else nodo::empty(fonts_, icon::BoundingBox, "No preview", "Select a texture asset to preview its source.", 210);
            ImGui::End();
        }
        handle(requests);
        ImGui::Begin(pane::assets.c_str());
        nodo::eyebrow(fonts_, "PROJECT / ASSETS"); nodo::rule();
        ImGui::BeginDisabled(busy());
        if(!project_) {
            nodo::muted("Create a project or open an existing workspace.");
            if(nodo::button(icon::FolderSimple,"New project…", "Choose a project folder",true))requestDialog(3);
            ImGui::SameLine(); if(ImGui::Button("Open project…"))requestDialog(4);
        } else {
            if(nodo::button(icon::FolderSimple,"Import asset…","Copy source files into this project",true))requestDialog(5);
            ImGui::SameLine(); if(nodo::button(icon::Package,"Build assets","Incrementally build using the project's pinned SDK"))buildProjectAssets();
            ImGui::SameLine(); assetFilter_.Draw("Search",180);
            ImGui::TextDisabled("%zu assets · %s",project_->assets.size(),project_->name.c_str());
            if(ImGui::BeginTable("asset-table",4,ImGuiTableFlags_RowBg|ImGuiTableFlags_Resizable|ImGuiTableFlags_ScrollY, {0,ImGui::GetContentRegionAvail().y})) {
                ImGui::TableSetupColumn("Preview",ImGuiTableColumnFlags_WidthFixed|ImGuiTableColumnFlags_NoHeaderLabel,44);
                ImGui::TableSetupColumn("Asset"); ImGui::TableSetupColumn("Type",ImGuiTableColumnFlags_WidthFixed,80); ImGui::TableSetupColumn("Source"); ImGui::TableHeadersRow();
                for(auto& a:project_->assets)if(assetFilter_.PassFilter(a.name.c_str())) {
                    ImGui::PushID(a.id.c_str()); ImGui::TableNextRow(); ImGui::TableNextColumn();
                    auto it=thumbs_.find(a.id);
                    if(it!=thumbs_.end() && it->second.texture) {
                        const auto& p=it->second.pixels;
                        float scale=std::min(30.0f/float(p.width),30.0f/float(p.height));
                        ImGui::Image(it->second.texture,{float(p.width)*scale,float(p.height)*scale});
                    } else ImGui::TextUnformatted(kindGlyph(a.kind));
                    ImGui::TableNextColumn();
                    if(ImGui::Selectable(a.name.c_str(),selectedAsset_==a.id,ImGuiSelectableFlags_SpanAllColumns|ImGuiSelectableFlags_AllowDoubleClick)) {
                        selectedAsset_=a.id; inspectEntity_=false;
                        if(a.kind=="scene" && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                            auto asset=a;
                            guard([this,asset]{ try { openScene(asset); } catch(const std::exception& e) { status_=e.what(); } });
                        }
                    }
                    ImGui::TableNextColumn(); ImGui::TextUnformatted(scene_ && scene_->assetId()==a.id ? "scene · open" : a.kind.c_str()); ImGui::TableNextColumn(); ImGui::TextUnformatted(a.source.c_str()); ImGui::PopID();
                }
                ImGui::EndTable();
            }
        }
        ImGui::EndDisabled();
        ImGui::End();
        ImGui::Begin(pane::activity.c_str());
        nodo::eyebrow(fonts_, "WORKSPACE ACTIVITY"); nodo::rule(); ImGui::TextWrapped("%s", status_.c_str());
        if (!active_.empty()) { nodo::eyebrow(fonts_, "ACTIVE ENGINE"); nodo::mono(fonts_, active_.c_str()); }
        for(auto& line:buildLog_)ImGui::TextWrapped("%s",line.c_str());
        if(buildTask_.valid() && ImGui::Button("Cancel asset build"))cancelBuild_=true;
        ImGui::End();
        preferences(); commandPalette();
        if(newProject_){ImGui::OpenPopup("New project");newProject_=false;}
        if(ImGui::BeginPopupModal("New project",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
            nodo::heading(fonts_,"A home for your game");
            ImGui::InputText("Project name",projectName_,sizeof(projectName_));
            ImGui::TextWrapped("%s",projectFolder_.c_str());
            nodo::muted("The selected SDK and toolchain will be pinned in project.sagelab.");
            if(registry_.selected("engine").empty())nodo::muted("Choose an engine SDK in Preferences before creating a project.");
            if(ImGui::Button("Create project")) {
                try {
                    auto p=Project::create(fs::path(projectFolder_)/"project.sagelab",projectName_,registry_.selected("engine"),registry_.selected("toolchain"));
                    const auto manifest=p.manifest; ImGui::CloseCurrentPopup();
                    guard([this,manifest]{ try { openProject(manifest); } catch(const std::exception& e) { status_=e.what(); } });
                } catch(const std::exception& e) {status_=e.what();}
            }
            ImGui::SameLine(); if(ImGui::Button("Cancel"))ImGui::CloseCurrentPopup();
            ImGui::TextWrapped("%s",status_.c_str()); ImGui::EndPopup();
        }
        if(newScene_){ImGui::OpenPopup("New scene");newScene_=false;}
        if(ImGui::BeginPopupModal("New scene",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
            nodo::heading(fonts_,"A new scene");
            ImGui::SetNextItemWidth(320); ImGui::InputText("Scene name",sceneName_,sizeof(sceneName_));
            nodo::muted("Saved as a SAGEBIN1 scene in this project's Sources folder.");
            if(nodo::button(icon::Check,"Create scene",nullptr,true)) {
                ImGui::CloseCurrentPopup();
                guard([this]{ try { createScene(); } catch(const std::exception& e) { status_=e.what(); } });
            }
            ImGui::SameLine(); if(ImGui::Button("Cancel"))ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        if(savePrompt_){ImGui::OpenPopup("Unsaved scene");savePrompt_=false;}
        if(ImGui::BeginPopupModal("Unsaved scene",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
            nodo::heading(fonts_,"Save changes to this scene?");
            ImGui::TextUnformatted(scene_?scene_->name().c_str():"");
            nodo::muted("Edits that are not saved will be lost.");
            auto finish=[&](bool proceed){ auto action=std::move(afterSave_); afterSave_=nullptr; ImGui::CloseCurrentPopup(); if(proceed && action) action(); };
            if(nodo::button(icon::FloppyDisk,"Save",nullptr,true)) finish(saveScene());
            ImGui::SameLine(); if(ImGui::Button("Don't save")) finish(true);
            ImGui::SameLine(); if(ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) finish(false);
            ImGui::EndPopup();
        }
        if(!removeAsset_.empty())ImGui::OpenPopup("Remove asset");
        if(ImGui::BeginPopupModal("Remove asset",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
            const ProjectAsset* target=nullptr;
            if(project_)for(auto& a:project_->assets)if(a.id==removeAsset_)target=&a;
            if(!target) { removeAsset_.clear(); ImGui::CloseCurrentPopup(); }
            else {
                nodo::heading(fonts_,"Remove this asset?");
                ImGui::TextWrapped("%s",target->name.c_str());
                nodo::muted("Unregisters the asset from the project. Source files stay on disk.");
                if(ImGui::Button("Remove")) {
                    try {
                        if(scene_ && scene_->assetId()==target->id) throw std::runtime_error("Close the scene before removing it from the project.");
                        project_->removeAsset(target->id);
                        auto it=thumbs_.find(target->id);
                        if(it!=thumbs_.end()){destroyThumbGpu(it->second);thumbs_.erase(it);}
                        if(selectedAsset_==target->id)selectedAsset_.clear();
                        status_="Removed " + target->name + " from the project.";
                    } catch(const std::exception& e) { status_=e.what(); }
                    removeAsset_.clear(); ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine(); if(ImGui::Button("Keep")){removeAsset_.clear();ImGui::CloseCurrentPopup();}
            }
            ImGui::EndPopup();
        }
        if (about_) { ImGui::OpenPopup("About Mochi Club"); about_ = false; }
        if (ImGui::BeginPopupModal("About Mochi Club", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            nodo::heading(fonts_, "Mochi Club  /  餅部"); nodo::muted("Powered by SAGE·Lab · 0.0.1");
            nodo::rule(); ImGui::TextUnformatted("NodoUI\nExcellence disguised by modesty.");
            nodo::muted("M PLUS 2 · M PLUS 1 Code · Geist Pixel · Phosphor Icons");
            if (nodo::button(icon::Check, "Done", nullptr, true)) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }

public:
    Editor(Registry& registry, bool preferences, fs::path initialProject, std::string initialScene, fs::path screenshot, int width, int height)
        : registry_(registry), preferences_(preferences), preferencesFocus_(preferences),
          initialProject_(std::move(initialProject)), screenshotPath_(std::move(screenshot)), initialScene_(std::move(initialScene)),
          windowWidth_(width), windowHeight_(height) {
        std::strncpy(hostTarget_, hostTriple().c_str(), sizeof(hostTarget_) - 1);
    }
    ~Editor() {
        cancelBuild_=true;
        if(buildTask_.valid())buildTask_.wait();
        if(projectTask_.valid())projectTask_.wait();
        if(thumbTask_.valid())thumbTask_.wait();
        if (import_.valid()) import_.wait();
        try { closeWindow(); } catch (...) {}
        if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
        SDL_Quit();
    }
    int run(int frameLimit) {
        if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
        SDL_SetAppMetadata("Mochi Club powered by SAGE·Lab", "0.0.1", "club.mochibu.sagelab");
        IMGUI_CHECKVERSION(); ImGui::CreateContext(); auto& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
        iniPath_ = (registry_.root() / "layout-nodo-v1.ini").string(); io.IniFilename = iniPath_.c_str();
        compact_ = registry_.selected("density") == "compact";
        nodo::apply(compact_); fonts_ = nodo::loadFonts();
        reload(); auto selected = registry_.selected("engine");
        openWindow(nullptr);
        if (!selected.empty()) pending_ = selected;
        auto recent=!initialProject_.empty()?initialProject_.string():registry_.selected("project");
        if(!recent.empty())try{openProject(recent);}catch(const std::exception& e){status_=e.what();}
        if (!initialScene_.empty()) {
            if (!project_) throw std::runtime_error("--scene needs a project; pass --project too");
            auto asset = std::find_if(project_->assets.begin(), project_->assets.end(),
                [&](const ProjectAsset& a) { return a.kind == "scene" && (sceneTitle(a) == initialScene_ || a.name == initialScene_ || a.id == initialScene_); });
            if (asset == project_->assets.end()) throw std::runtime_error("Project " + project_->name + " has no scene named " + initialScene_);
            openScene(*asset);
        }
        quit_ = false;
        while (!quit_ && (!frameLimit || rendered_ < unsigned(frameLimit))) {
            poll();
            if (!screenshotPath_.empty() && backend_) throw std::runtime_error("Screenshots need the SDK-free workspace; unload the engine first");
            if (applyTheme_) { nodo::apply(compact_); applyTheme_ = false; }
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                ImGui_ImplSDL3_ProcessEvent(&event);
                if (event.type == SDL_EVENT_QUIT || (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == SDL_GetWindowID(window_)))
                    guard([this] { quit_ = true; });
                const bool command = event.type==SDL_EVENT_KEY_DOWN && (event.key.mod & (SDL_KMOD_GUI|SDL_KMOD_CTRL)) && !ImGui::GetIO().WantTextInput;
                if(command && !event.key.repeat && !busy()) {
                    if(event.key.key==SDLK_N)requestDialog(3);
                    if(event.key.key==SDLK_O)requestDialog(4);
                    if(event.key.key==SDLK_B)buildProjectAssets();
                }
                // Undo and redo repeat while held, like other editors; neither waits on background work.
                if(command && scene_ && !ImGui::GetTopMostPopupModal()) {
                    const bool shift = event.key.mod & SDL_KMOD_SHIFT;
                    if(event.key.key==SDLK_Z) { if(shift) redo(); else undo(); }
                    if(event.key.key==SDLK_Y) redo();
                    if(event.key.key==SDLK_S && !event.key.repeat) saveScene();
                }
                if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_COMMA && (event.key.mod & (SDL_KMOD_GUI | SDL_KMOD_CTRL))) showPreferences();
                if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_K && (event.key.mod & (SDL_KMOD_GUI | SDL_KMOD_CTRL))) showCommands();
            }
            if (quit_) break;
            int width, height; SDL_GetWindowSizeInPixels(window_, &width, &height);
            if (width <= 0 || height <= 0 || (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED)) { SDL_Delay(20); continue; }
#ifdef SAGELAB_IMGUI_HAS_VULKAN
            NativePass pass{};
            if (backend_) {
                backend_->resize(width, height); backend_->beginFrame();
                for (unsigned i = 0; i < 2; ++i) images_[i] = backend_->clearViewport(i, unsigned(sizes_[i].x * io.DisplayFramebufferScale.x), unsigned(sizes_[i].y * io.DisplayFramebufferScale.y), {0.075f, 0.086f, 0.091f, 1});
                pass = backend_->beginUi();
                if (!vulkanReady_) {
                    auto device = backend_->nativeDevice(); ImGui_ImplVulkan_InitInfo info{};
                    // Resolve through the same loader as the SAGE device, including
                    // directly loaded MoltenVK, without mixing Vulkan loaders.
                    if (!ImGui_ImplVulkan_LoadFunctions(device.apiVersion, [](const char* name, void* instance) {
                        auto get = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
                        return get(static_cast<VkInstance>(instance), name);
                    }, device.instance)) throw std::runtime_error("Cannot load shared Vulkan entry points");
                    info.ApiVersion = device.apiVersion; info.Instance = static_cast<VkInstance>(device.instance);
                    info.PhysicalDevice = static_cast<VkPhysicalDevice>(device.physicalDevice); info.Device = static_cast<VkDevice>(device.device);
                    info.QueueFamily = device.queueFamily; info.Queue = static_cast<VkQueue>(device.queue);
                    // Sized for the 10,000-asset project cap plus viewports; the pool does not grow.
                    info.DescriptorPoolSize = 16384; info.MinImageCount = 2; info.ImageCount = device.imageCount;
                    info.PipelineInfoMain.RenderPass = reinterpret_cast<VkRenderPass>(pass.renderPass);
                    if (!ImGui_ImplVulkan_Init(&info)) throw std::runtime_error("Cannot initialize shared Vulkan UI renderer");
                    vulkanReady_ = true;
                }
                for (unsigned i = 0; i < 2; ++i) if (imageViews_[i] != images_[i].imageView) {
                    if (textures_[i]) ImGui_ImplVulkan_RemoveTexture(reinterpret_cast<VkDescriptorSet>(textures_[i]));
                    textures_[i] = reinterpret_cast<ImTextureID>(ImGui_ImplVulkan_AddTexture(reinterpret_cast<VkImageView>(images_[i].imageView), VkImageLayout(images_[i].layout)));
                    imageViews_[i] = images_[i].imageView;
                }
                ImGui_ImplVulkan_NewFrame();
            } else
#endif
                ImGui_ImplSDLRenderer3_NewFrame();
            uploadThumbs();
            ImGui_ImplSDL3_NewFrame(); ImGui::NewFrame(); ui(); ImGui::Render();
#ifdef SAGELAB_IMGUI_HAS_VULKAN
            if (backend_) {
                ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), static_cast<VkCommandBuffer>(pass.commands));
                backend_->endUi(); backend_->endFrame();
            } else
#endif
            {
                SDL_SetRenderScale(renderer_, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
                SDL_SetRenderDrawColor(renderer_, 20, 22, 29, 255); SDL_RenderClear(renderer_);
                ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer_);
                if (!screenshotPath_.empty() && frameLimit && rendered_ + 1 == unsigned(frameLimit)) {
                    SDL_Surface* pixels = SDL_RenderReadPixels(renderer_, nullptr);
                    if (!pixels) throw std::runtime_error(SDL_GetError());
                    bool saved = SDL_SaveBMP(pixels, screenshotPath_.string().c_str());
                    SDL_DestroySurface(pixels);
                    if (!saved) throw std::runtime_error(SDL_GetError());
                }
                SDL_RenderPresent(renderer_);
            }
            ++rendered_;
        }
        unsigned thumbnails = 0;
        for (const auto& entry : thumbs_) if (entry.second.texture) ++thumbnails;
        std::cout << "Mochi Club: rendered " << rendered_ << " frames" << (backend_ ? " · two SAGE Vulkan viewports" : " · SDK setup")
                  << " · " << thumbnails << " asset thumbnails";
        if (scene_) std::cout << " · scene " << scene_->name() << " (" << scene_->index().nodes.size() << " entities"
                              << (scene_->dirty() ? ", unsaved" : "") << ')';
        std::cout << '\n';
        if (!screenshotPath_.empty()) std::cout << "Screenshot: " << screenshotPath_.string() << '\n';
        return 0;
    }
};
}
int runEditor(Registry& registry, int frameLimit, bool preferences, const fs::path& project, const std::string& scene,
              const fs::path& screenshot, int width, int height) {
    return Editor(registry, preferences, project, scene, screenshot, width, height).run(frameLimit);
}
}
