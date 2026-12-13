// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "core/json.hpp"
#include <filesystem>
#include <string>
#include <vector>
namespace lab {
struct ProjectAsset {
    std::string id, name, kind, source, virtualPath;
    std::vector<std::string> dependencies;
};
class Project {
public:
    std::filesystem::path manifest;
    std::string name, sdkId, toolchainId, startupScript;
    std::vector<ProjectAsset> assets;
    static Project create(const std::filesystem::path&, const std::string& name,
                          const std::string& sdk, const std::string& toolchain);
    static Project open(const std::filesystem::path&);
    void save() const;
    void validateSources() const;
    void importAsset(const std::filesystem::path&);
    void removeAsset(const std::string& id); // Unregister only; source files stay on disk.
    // Writes `scene` (SAGEBIN1 bytes) to Sources/<id>/<name>.scene and registers it.
    const ProjectAsset& createScene(const std::string& name, const std::vector<uint8_t>& scene);
    std::filesystem::path sourcePath(const ProjectAsset&) const;
    std::filesystem::path root() const { return manifest.parent_path(); }
};
}
