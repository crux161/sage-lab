// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "core/json.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace lab {
namespace fs = std::filesystem;
struct Sdk {
    fs::path root;
    std::string id, version, target, license, digest;
    fs::path engineLibrary, packLibrary, packCli;
    Json manifest;
};
struct Toolchain {
    std::string id, name, version, target, integrity;
    fs::path root, cCompiler, cxxCompiler, glslc, cmakeToolchain;
    bool hashesVerified = false;
    Json json() const;
    static Toolchain fromJson(const Json& json);
};
std::string hostTriple();
Sdk validateSdk(const fs::path& root, bool requireHost = true);
Toolchain inspectToolchain(const fs::path& root);
void validateToolchain(const Toolchain& toolchain);
class Registry {
    fs::path root_;
public:
    explicit Registry(fs::path root);
    const fs::path& root() const { return root_; }
    Sdk importSdk(const fs::path& zip) const;
    std::vector<Sdk> sdks(std::vector<std::string>* errors = nullptr) const;
    std::vector<Toolchain> toolchains() const;
    void saveToolchain(Toolchain toolchain) const;
    std::string selected(const char* kind) const;
    void select(const char* kind, const std::string& id) const;
};
}
