// SPDX-License-Identifier: MPL-2.0
#include "app.hpp"
#include "backends/sage/sage_backend.hpp"
#include <SDL3/SDL.h>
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
        lab::fs::path registryPath, sdkZip, toolchainRoot;
        bool validate = false, smoke = false, preferences = false; int frames = 0;
        for (int i = 1; i < argc; ++i) {
            std::string option(argv[i]);
            auto value = [&]() -> std::string { if (++i >= argc) throw std::runtime_error("Missing value for " + option); return argv[i]; };
            if (option == "--registry") registryPath = value();
            else if (option == "--sdk") sdkZip = value();
            else if (option == "--validate-sdk") { validate = true; sdkZip = value(); }
            else if (option == "--smoke-sdk") { smoke = true; sdkZip = value(); }
            else if (option == "--import-toolchain") toolchainRoot = value();
            else if (option == "--frames") { frames = std::stoi(value()); if (frames < 1) throw std::runtime_error("Frame limit must be positive"); }
            else if (option == "--preferences") preferences = true;
            else if (option == "--help") {
                std::cout << "Mochi Club powered by SAGE·Lab\n"
                          << "  --sdk <zip>                 Import, select and launch an SDK\n"
                          << "  --validate-sdk <zip>        Validate a pack without launching\n"
                          << "  --smoke-sdk <zip>           Validate, dynamically load and check two Vulkan viewports\n"
                          << "  --import-toolchain <root>   Inspect and register a toolchain\n"
                          << "  --registry <directory>      Override the local registry\n"
                          << "  --preferences              Open Preferences on launch\n"
                          << "  --frames <count>            Exit after rendering this many frames\n";
                return 0;
            } else throw std::runtime_error("Unknown option: " + option);
        }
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
        return lab::runEditor(registry, frames, preferences);
    } catch (const std::exception& e) { std::cerr << "SAGE·Lab: " << e.what() << '\n'; return 1; }
}
