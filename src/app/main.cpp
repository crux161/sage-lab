// SPDX-License-Identifier: MPL-2.0
#include "app.hpp"
#include "backends/sage/sage_backend.hpp"
#include "project/project.hpp"
#include "build/build.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
struct TempDirectory {
    lab::fs::path path;
    ~TempDirectory() { if (!path.empty()) { std::error_code ec; lab::fs::remove_all(path, ec); } }
};
}
int main(int argc, char** argv) {
    try {
        lab::fs::path registryPath, sdkZip, toolchainRoot, projectPath, buildAssetsPath, screenshotPath;
        std::string sceneName, assetName, entityName;
        lab::PlayLaunch play;
        auto count = [](const std::string& option, const std::string& text) {
            size_t used = 0;
            long long n = -1;
            try { n = std::stoll(text, &used); } catch (const std::exception&) { used = 0; }
            if (used == 0 || used != text.size() || n < 0) throw std::runtime_error(option + " needs a tick count, not " + text);
            return int64_t(n);
        };
        bool validate = false, smoke = false, preferences = false; int frames = 0, windowWidth = 1440, windowHeight = 900;
        for (int i = 1; i < argc; ++i) {
            std::string option(argv[i]);
            auto value = [&]() -> std::string { if (++i >= argc) throw std::runtime_error("Missing value for " + option); return argv[i]; };
            if (option == "--registry") registryPath = value();
            else if (option == "--sdk") sdkZip = value();
            else if (option == "--validate-sdk") { validate = true; sdkZip = value(); }
            else if (option == "--smoke-sdk") { smoke = true; sdkZip = value(); }
            else if (option == "--import-toolchain") toolchainRoot = value();
            else if (option == "--project") projectPath = value();
            else if (option == "--scene") sceneName = value();
            else if (option == "--asset") assetName = value();
            else if (option == "--entity") entityName = value();
            else if (option == "--play") play.ticks = count(option, value());
            else if (option == "--seek") play.seek = count(option, value());
            else if (option == "--push") {
                // <tick>:<x>,<y>,<z>
                const auto text = value();
                const auto colon = text.find(':');
                if (colon == std::string::npos) throw std::runtime_error("--push must look like 60:3,0,0");
                play.pushTick = count(option, text.substr(0, colon));
                std::string rest = text.substr(colon + 1);
                for (int axis = 0; axis < 3; ++axis) {
                    const auto comma = rest.find(',');
                    if ((axis < 2) != (comma != std::string::npos)) throw std::runtime_error("--push must look like 60:3,0,0");
                    size_t used = 0;
                    const auto part = axis < 2 ? rest.substr(0, comma) : rest;
                    try { play.push[size_t(axis)] = std::stof(part, &used); } catch (const std::exception&) { used = 0; }
                    if (used == 0 || used != part.size() || !std::isfinite(play.push[size_t(axis)])) throw std::runtime_error("--push has a bad number: " + part);
                    if (axis < 2) rest = rest.substr(comma + 1);
                }
            }
            else if (option == "--build-assets") buildAssetsPath = value();
            else if (option == "--screenshot") screenshotPath = value();
            else if (option == "--window") {
                auto size = value();
                auto split = size.find('x');
                if (split == std::string::npos) throw std::runtime_error("Window size must look like 1440x900");
                windowWidth = std::stoi(size.substr(0, split)); windowHeight = std::stoi(size.substr(split + 1));
                if (windowWidth < 960 || windowHeight < 640) throw std::runtime_error("Window must be at least 960x640");
            }
            else if (option == "--frames") { frames = std::stoi(value()); if (frames < 1) throw std::runtime_error("Frame limit must be positive"); }
            else if (option == "--preferences") preferences = true;
            else if (option == "--help") {
                std::cout << "Mochi Club powered by SAGE·Lab\n"
                          << "  --sdk <zip>                 Import, select and launch an SDK\n"
                          << "  --validate-sdk <zip>        Validate a pack without launching\n"
                          << "  --smoke-sdk <zip>           Validate, dynamically load and check two Vulkan viewports\n"
                          << "  --import-toolchain <root>   Inspect and register a toolchain\n"
                          << "  --project <path>            Open a .sagelab project on launch\n"
                          << "  --scene <name>              Open one of the project's scenes on launch (needs --project)\n"
                          << "  --entity <label>            Select an entity of that scene on launch (needs --scene)\n"
                          << "  --asset <name>              Select a project asset on launch; schemas open in the Inspector\n"
                          << "  --play <ticks>              Play the scene on launch, simulate that many ticks and pause (needs --scene)\n"
                          << "  --push <tick>:<x>,<y>,<z>   While --play runs, push the --entity selection by that velocity (m/s) at a tick\n"
                          << "  --seek <tick>               After --play, show that recorded tick\n"
                          << "  --build-assets <path>       Build a project's assets headlessly with its pinned SDK\n"
                          << "  --registry <directory>      Override the local registry\n"
                          << "  --preferences              Open Preferences on launch\n"
                          << "  --frames <count>            Exit after rendering this many frames\n"
                          << "  --screenshot <path>         Save the final frame as BMP (SDK-free workspace, needs --frames)\n"
                          << "  --window <width>x<height>   Initial window size (default 1440x900, minimum 960x640)\n";
                return 0;
            } else throw std::runtime_error("Unknown option: " + option);
        }
        if (!screenshotPath.empty() && frames == 0) throw std::runtime_error("--screenshot requires --frames");
        if (!sceneName.empty() && projectPath.empty()) throw std::runtime_error("--scene requires --project");
        if (!assetName.empty() && projectPath.empty()) throw std::runtime_error("--asset requires --project");
        if (!entityName.empty() && sceneName.empty()) throw std::runtime_error("--entity requires --scene");
        if (play.ticks >= 0 && sceneName.empty()) throw std::runtime_error("--play requires --scene");
        if ((play.seek >= 0 || play.pushTick >= 0) && play.ticks < 0) throw std::runtime_error("--seek and --push require --play");
        if (play.pushTick >= 0 && entityName.empty()) throw std::runtime_error("--push requires --entity");
        if (play.seek > play.ticks || (play.pushTick >= 0 && play.pushTick >= play.ticks)) throw std::runtime_error("--seek and --push must fall within the --play ticks");
        TempDirectory temporary;
        if (registryPath.empty()) {
            if (validate || smoke) {
                temporary.path = lab::fs::temp_directory_path() / ("sagelab-check-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
                registryPath = temporary.path;
            } else {
                char* pref = SDL_GetPrefPath("Mochibu", "SAGE-Lab");
                if (!pref) throw std::runtime_error(SDL_GetError());
                registryPath = pref; SDL_free(pref);
            }
        }
        lab::Registry registry(registryPath);
        if (!toolchainRoot.empty()) {
            auto toolchain = lab::inspectToolchain(toolchainRoot); registry.saveToolchain(toolchain);
            std::cout << "Registered " << toolchain.name << " (" << toolchain.target << ")\n";
            return 0;
        }
        if (!sdkZip.empty()) {
            auto sdk = registry.importSdk(sdkZip); registry.select("engine", sdk.id);
            std::cout << "Validated " << sdk.id << " (SHA-256 verified)\n";
            if (smoke) {
                auto backend = lab::loadSage(sdk); backend->attachWindow(nullptr);
                const std::array<float, 4> colors[2] = {{{0.12f, 0.15f, 0.22f, 1}}, {{0.24f, 0.18f, 0.32f, 1}}};
                for (int frame = 0; frame < 3; ++frame) {
                    backend->beginFrame();
                    for (unsigned i = 0; i < 2; ++i) backend->clearViewport(i, 320 + frame * 16, 180 + frame * 8, colors[i]);
                    backend->endFrame();
                    for (unsigned i = 0; i < 2; ++i) {
                        auto pixels = backend->readViewport(i);
                        for (size_t p = 0; p < pixels.size(); ++p)
                            if (std::abs(int(pixels[p]) - int(std::lround(colors[i][p % 4] * 255))) > 1)
                                throw std::runtime_error("Viewport clear readback mismatch");
                    }
                }
                std::cout << "SDK runtime smoke passed: dynamic engine + pack, two Vulkan viewports, resize and pixel readback\n";
                return 0;
            }
            if (validate) return 0;
        }
        if (!buildAssetsPath.empty()) {
            auto project = lab::Project::open(buildAssetsPath);
            auto sdks = registry.sdks();
            auto sdk = std::find_if(sdks.begin(), sdks.end(), [&](const lab::Sdk& s) { return s.id == project.sdkId; });
            if (sdk == sdks.end()) throw std::runtime_error("Project pins SDK " + project.sdkId + ", which is not installed; import it with --sdk <zip>");
            std::string compiler;
            if (!project.toolchainId.empty()) {
                auto toolchains = registry.toolchains();
                auto tool = std::find_if(toolchains.begin(), toolchains.end(), [&](const lab::Toolchain& t) { return t.id == project.toolchainId; });
                if (tool == toolchains.end()) throw std::runtime_error("Project pins toolchain " + project.toolchainId + ", which is not registered");
                compiler = tool->glslc.string();
            }
            std::atomic<bool> cancel{false};
            auto report = lab::buildProject(project, *sdk, compiler, cancel);
            std::cout << "Built " << project.name << ": " << report.total << " assets · " << report.rebuilt << " rebuilt · "
                      << report.cached << " cached · " << report.bytes << " bytes\nPack: " << report.output.string() << '\n';
            for (const auto& diagnostic : report.diagnostics) std::cout << diagnostic << '\n';
            return 0;
        }
        return lab::runEditor(registry, frames, preferences, projectPath, sceneName, screenshotPath, windowWidth, windowHeight, assetName, entityName, play);
    } catch (const std::exception& e) { std::cerr << "SAGE·Lab: " << e.what() << '\n'; return 1; }
}
