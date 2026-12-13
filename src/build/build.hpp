// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/registry.hpp"
#include "project/project.hpp"
#include <atomic>
namespace lab {
struct BuildReport {
    uint32_t total=0, rebuilt=0, cached=0;
    uint64_t bytes=0;
    std::filesystem::path output;
    std::vector<std::string> diagnostics;
};
// Owns a separate dynamic pack-library context for the duration of the call.
BuildReport buildProject(const Project&, const Sdk&, const std::string& glslc,
                         const std::atomic<bool>& cancel);
}
