// SPDX-License-Identifier: MPL-2.0
#include "app.hpp"
#include "backends/sage/sage_backend.hpp"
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
    bool busy() const { return import_.valid() || dialog_->pending; }
    void reload() {
        registryErrors_.clear(); sdks_ = registry_.sdks(&registryErrors_); toolchains_ = registry_.toolchains();
    }
    void closeWindow() {
        if (backend_) backend_->waitIdle();
#ifdef SAGELAB_IMGUI_HAS_VULKAN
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
        window_ = SDL_CreateWindow("Mochi Club — powered by SAGE·Lab", 1440, 900, flags);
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
    void poll() {
        {
            std::lock_guard<std::mutex> lock(dialog_->mutex);
            if (!dialog_->error.empty()) { status_ = dialog_->error; dialog_->error.clear(); }
            if (!dialog_->path.empty()) { startImport(dialog_->path, dialog_->kind); dialog_->path.clear(); }
        }
        if (import_.valid() && import_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try { status_ = import_.get(); reload(); }
            catch (const std::exception& e) { status_ = e.what(); }
        }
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
                if (ImGui::MenuItem("Preferences…", "Cmd+,")) showPreferences();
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
            ImGui::SameLine(); ImGui::TextColored(nodo::color::muted, "  /  No project open");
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
            struct Command { const char* name; const char* glyph; int action; };
            const Command commands[] = {{"Manage engine SDKs",icon::Package,0},{"Configure toolchains",icon::Wrench,1},{"Appearance & typography",icon::Palette,2},
                {"Focus scene view",icon::Cube,3},{"Focus scene hierarchy",icon::TreeStructure,4},{"Focus inspector",icon::SlidersHorizontal,5},
                {"Focus assets",icon::FolderSimple,6},{"Focus activity",icon::TerminalWindow,7},{"Reset workspace layout",icon::ArrowCounterClockwise,8},
                {"Toggle command shelf",icon::SidebarSimple,9},{"Use balanced density",icon::SquaresFour,10},{"Use compact density",icon::List,11}};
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
                    else if (command.action >= 10) setDensity(command.action == 11);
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
        ImGui::Begin(pane::scene.c_str());
        nodo::eyebrow(fonts_, "SCENE COLLECTION"); nodo::rule();
        nodo::empty(fonts_, icon::TreeStructure, "No scene open", "Your scene hierarchy will appear here.", 180);
        ImGui::End();
        ImGui::Begin(pane::inspector.c_str());
        nodo::eyebrow(fonts_, "OBJECT PROPERTIES"); nodo::rule();
        nodo::empty(fonts_, icon::SlidersHorizontal, "Nothing selected", "Properties follow your selection.", 220);
        ImGui::End();
        for (unsigned i = 0; i < 2; ++i) {
            ImGui::Begin(i == 0 ? pane::viewport.c_str() : pane::preview.c_str());
            nodo::eyebrow(fonts_, i == 0 ? "SCENE / UNTITLED" : "ASSET PREVIEW");
            if (backend_) {
                auto size = ImGui::GetContentRegionAvail(); size.x = std::max(size.x, 1.0f); size.y = std::max(size.y, 1.0f);
                sizes_[i] = size; ImGui::Image(textures_[i], size);
            } else if (i == 0) {
                const float left = nodo::empty(fonts_, icon::Cube, "Start with an engine", "Choose a SAGE SDK to open the scene view.", 285);
                ImGui::Spacing(); ImGui::SetCursorPosX(left);
                if (nodo::button(icon::Package, "Choose engine SDK", "Open engine preferences", true)) showPreferences(0);
            } else nodo::empty(fonts_, icon::BoundingBox, "No preview", "A selected asset will appear here.", 210);
            ImGui::End();
        }
        ImGui::Begin(pane::assets.c_str());
        nodo::eyebrow(fonts_, "PROJECT / ASSETS"); nodo::rule();
        ImGui::Text("%s  No project open", icon::FolderSimple); nodo::muted("Your project's files and imported assets will appear here.");
        ImGui::End();
        ImGui::Begin(pane::activity.c_str());
        nodo::eyebrow(fonts_, "WORKSPACE ACTIVITY"); nodo::rule(); ImGui::TextWrapped("%s", status_.c_str());
        if (!active_.empty()) { nodo::eyebrow(fonts_, "ACTIVE ENGINE"); nodo::mono(fonts_, active_.c_str()); }
        ImGui::End();
        preferences(); commandPalette();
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
    Editor(Registry& registry, bool preferences) : registry_(registry), preferences_(preferences), preferencesFocus_(preferences) {
        std::strncpy(hostTarget_, hostTriple().c_str(), sizeof(hostTarget_) - 1);
    }
    ~Editor() {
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
        bool running = true;
        while (running && (!frameLimit || rendered_ < unsigned(frameLimit))) {
            poll();
            if (applyTheme_) { nodo::apply(compact_); applyTheme_ = false; }
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                ImGui_ImplSDL3_ProcessEvent(&event);
                if (event.type == SDL_EVENT_QUIT || (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == SDL_GetWindowID(window_))) running = false;
                if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_COMMA && (event.key.mod & (SDL_KMOD_GUI | SDL_KMOD_CTRL))) showPreferences();
                if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_K && (event.key.mod & (SDL_KMOD_GUI | SDL_KMOD_CTRL))) showCommands();
            }
            if (!running) break;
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
                    info.DescriptorPoolSize = 128; info.MinImageCount = 2; info.ImageCount = device.imageCount;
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
                ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer_); SDL_RenderPresent(renderer_);
            }
            ++rendered_;
        }
        std::cout << "Mochi Club: rendered " << rendered_ << " frames" << (backend_ ? " · two SAGE Vulkan viewports" : " · SDK setup") << '\n';
        return 0;
    }
};
}
int runEditor(Registry& registry, int frameLimit, bool preferences) { return Editor(registry, preferences).run(frameLimit); }
}
