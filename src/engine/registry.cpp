// SPDX-License-Identifier: MPL-2.0
#include "registry.hpp"
#include <archive.h>
#include <archive_entry.h>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <memory>
#include <regex>
#include <set>
#include <stdexcept>

namespace lab {
namespace {
void check(bool ok, const std::string& why) { if (!ok) throw std::runtime_error(why); }
bool safeId(const std::string& s) { return !s.empty() && s != "." && s != ".." && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isalnum(c) || c == '.' || c == '-' || c == '_' || c == '+'; }); }
void regular(const fs::path& root, const fs::path& rel) {
    fs::path p = root;
    for (const auto& c : rel) { p /= c; check(!fs::is_symlink(fs::symlink_status(p)), "Symbolic link in SDK: " + rel.string()); }
    check(fs::is_regular_file(p), "Missing SDK file: " + rel.string());
}
void verifyFile(const fs::path& root, const std::string& name, const Json& desc, const char* bytes) {
    auto rel = relativePath(name);
    regular(root, rel);
    check(fs::file_size(root / rel) == desc.at(bytes).integer(), "Size mismatch: " + name);
    const auto hash = desc.at("sha256").string();
    check(std::regex_match(hash, std::regex("[0-9a-f]{64}")), "Invalid SHA-256: " + name);
    check(sha256(root / rel) == hash, "SHA-256 mismatch: " + name);
}
void atomicJson(const fs::path& path, const Json& json) {
    const fs::path temp = path.string() + ".tmp";
    writeText(temp, json.dump() + "\n");
    fs::rename(temp, path);
}
void extractZip(const fs::path& zip, const fs::path& destination) {
    auto a = std::unique_ptr<archive, decltype(&archive_read_free)>(archive_read_new(), archive_read_free);
    archive_read_support_format_zip(a.get());
    check(archive_read_open_filename(a.get(), zip.string().c_str(), 65536) == ARCHIVE_OK, "Cannot open SDK ZIP: " + zip.string());
    archive_entry* entry = nullptr;
    std::set<std::string> seen;
    uint64_t total = 0; unsigned count = 0; int result;
    while ((result = archive_read_next_header(a.get(), &entry)) == ARCHIVE_OK) {
        check(++count < 100000, "SDK ZIP contains too many entries");
        const char* raw = archive_entry_pathname(entry);
        check(raw, "Unnamed ZIP entry");
        if (std::string(raw) == "./" || std::string(raw) == ".") continue;
        auto rel = relativePath(raw);
        // macOS and Windows filesystems commonly fold case. Reject aliases everywhere.
        std::string key = rel.generic_string();
        std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        check(seen.insert(key).second, "Duplicate ZIP entry: " + rel.string());
        check(!archive_entry_symlink(entry) && !archive_entry_hardlink(entry), "Links are not allowed in SDK ZIPs");
        auto kind = archive_entry_filetype(entry);
        check(kind == AE_IFDIR || kind == AE_IFREG, "Special file in SDK ZIP");
        if (kind == AE_IFDIR) { fs::create_directories(destination / rel); continue; }
        check(archive_entry_size(entry) >= 0 && uint64_t(archive_entry_size(entry)) <= 2ull * 1024 * 1024 * 1024, "Oversized ZIP entry");
        fs::create_directories((destination / rel).parent_path());
        std::ofstream file(destination / rel, std::ios::binary);
        check(bool(file), "Cannot create SDK file");
        char buffer[65536]; la_ssize_t n; uint64_t size = 0;
        while ((n = archive_read_data(a.get(), buffer, sizeof(buffer))) > 0) {
            total += uint64_t(n); size += uint64_t(n);
            check(total <= 4ull * 1024 * 1024 * 1024 && size <= uint64_t(archive_entry_size(entry)), "SDK ZIP expansion limit exceeded");
            file.write(buffer, n); check(bool(file), "Cannot write SDK file");
        }
        check(n == 0 && size == uint64_t(archive_entry_size(entry)), "Truncated or corrupt SDK ZIP entry");
        file.close(); check(bool(file), "Cannot finish SDK file");
        auto permissions = fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read | fs::perms::others_read;
        if (archive_entry_perm(entry) & 0111) permissions |= fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec;
        fs::permissions(destination / rel, permissions);
    }
    check(result == ARCHIVE_EOF, "Corrupt SDK ZIP directory");
}
}
std::string hostTriple() {
#if defined(__aarch64__) || defined(__arm64__)
    const std::string arch = "arm64";
#else
    const std::string arch = "x86_64";
#endif
#if defined(__APPLE__)
    return arch + "-apple-darwin";
#elif defined(_WIN32)
    return arch + "-windows-msvc";
#else
    return (arch == "arm64" ? "aarch64" : arch) + "-unknown-linux-gnu";
#endif
}
Sdk validateSdk(const fs::path& input, bool requireHost) {
    Sdk sdk; sdk.root = fs::canonical(input);
    regular(sdk.root, "sage-sdk.json");
    sdk.manifest = Json::parse(readText(sdk.root / "sage-sdk.json"));
    const auto& j = sdk.manifest;
    check(j.at("schema_version").integer() == 1, "Unsupported SDK manifest schema (expected 1)");
    check(j.at("engine").string() == "sage", "Unsupported engine adapter");
    check(j.at("abi_version").integer() == 1, "Unsupported SAGE ABI (expected 1)");
    sdk.version = j.at("version").string(); sdk.target = j.at("target_triple").string(); sdk.license = j.at("license").string();
    check(std::regex_match(sdk.version, std::regex("[0-9]+\\.[0-9]+\\.[0-9]+([+-][A-Za-z0-9.+-]+)?")), "Invalid SDK version");
    check(safeId(sdk.target), "Invalid SDK target triple");
    check(!requireHost || sdk.target == hostTriple(), "SDK target " + sdk.target + " cannot run on " + hostTriple());
    const std::pair<const char*, uint64_t> formats[] = {{"SAGEPAK2",2},{"SAGETEX1",1},{"SAGEAUD1",1},{"SAGEBIN1",1},{"SAGEMSH2",2},{"SAGEMTL1",1},{"SAGESDF1",1},{"SAGEANM1",1},{"SAGESCN1",1},{"SAGEPHY1",1}};
    auto f = j.at("formats");
    for (const auto& format : formats) check(f.at(format.first).integer() == format.second, std::string("Unsupported format version: ") + format.first);
    for (const char* capability : {"vulkan", "vk_interop", "multi_viewport", "authoring_budget"})
        check(j.at("capabilities").at(capability).boolean(), std::string("SDK lacks E0 capability: ") + capability);
    std::set<std::string> files;
    for (const auto& file : j.at("files").elements()) {
        auto path = relativePath(file.at("path").string()).generic_string();
        check(path != "sage-sdk.json" && files.insert(path).second, "Duplicate or recursive SDK hash entry");
        verifyFile(sdk.root, path, file, "bytes");
    }
    for (const auto& entry : fs::recursive_directory_iterator(sdk.root)) {
        check(!entry.is_symlink(), "Symbolic link in installed SDK");
        if (entry.is_directory()) continue;
        auto rel = entry.path().lexically_relative(sdk.root).generic_string();
        check(entry.is_regular_file() && (rel == "sage-sdk.json" || files.count(rel)), "Unlisted SDK file: " + rel);
    }
    auto runtime = j.at("runtime");
    auto runtimePath = [&](const char* key) {
        auto rel = relativePath(runtime.at(key).string());
        check(files.count(rel.generic_string()), std::string("Runtime file is not hashed: ") + key);
        return sdk.root / rel;
    };
    sdk.engineLibrary = runtimePath("engine_dylib"); sdk.packLibrary = runtimePath("pack_dylib"); sdk.packCli = runtimePath("pack_cli");
    check(files.count("LICENSE"), "SDK has no hashed LICENSE");
    sdk.digest = sha256(sdk.root / "sage-sdk.json");
    sdk.id = "sage-" + sdk.version + "-" + sdk.target + "-" + sdk.digest.substr(0, 12);
    return sdk;
}
Registry::Registry(fs::path root) : root_(fs::absolute(std::move(root))) { fs::create_directories(root_ / "engines"); fs::create_directories(root_ / "toolchains"); }
Sdk Registry::importSdk(const fs::path& zip) const {
    check(fs::is_regular_file(zip), "SDK ZIP does not exist");
    auto stage = root_ / (".import-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(stage);
    try {
        extractZip(zip, stage);
        auto sdk = validateSdk(stage);
        auto dest = root_ / "engines" / sdk.id;
        if (fs::exists(dest)) { auto existing = validateSdk(dest); fs::remove_all(stage); return existing; }
        fs::rename(stage, dest);
        // validateSdk canonicalized the staging root (e.g. /var → /private/var on
        // macOS), so rebase the runtime paths from that root, not from `stage`.
        const auto staged = sdk.root;
        sdk.root = fs::canonical(dest);
        sdk.engineLibrary = sdk.root / sdk.engineLibrary.lexically_relative(staged);
        sdk.packLibrary = sdk.root / sdk.packLibrary.lexically_relative(staged);
        sdk.packCli = sdk.root / sdk.packCli.lexically_relative(staged);
        return sdk;
    } catch (...) { fs::remove_all(stage); throw; }
}
std::vector<Sdk> Registry::sdks(std::vector<std::string>* errors) const {
    std::vector<Sdk> out;
    for (const auto& item : fs::directory_iterator(root_ / "engines")) {
        try { out.push_back(validateSdk(item.path())); }
        catch (const std::exception& e) { if (errors) errors->push_back(item.path().filename().string() + ": " + e.what()); }
    }
    std::sort(out.begin(), out.end(), [](const Sdk& a, const Sdk& b) { return a.id < b.id; });
    return out;
}
Json Toolchain::json() const {
    Json j = Json::object();
    for (const auto& p : std::vector<std::pair<const char*, std::string>>{{"id",id},{"name",name},{"version",version},{"target",target},{"integrity",integrity},{"root",root.string()},{"c_compiler",cCompiler.string()},{"cxx_compiler",cxxCompiler.string()},{"glslc",glslc.string()},{"cmake_toolchain",cmakeToolchain.string()}}) j.set(p.first, Json::text(p.second));
    return j;
}
Toolchain Toolchain::fromJson(const Json& j) {
    Toolchain t; t.id = j.at("id").string(); t.name = j.at("name").string(); t.version = j.at("version").string(); t.target = j.at("target").string();
    t.integrity = j.has("integrity") ? j.at("integrity").string() : "Local configuration";
    t.root = j.at("root").string(); t.cCompiler = j.at("c_compiler").string(); t.cxxCompiler = j.at("cxx_compiler").string();
    t.glslc = j.at("glslc").string(); t.cmakeToolchain = j.at("cmake_toolchain").string(); return t;
}
void validateToolchain(const Toolchain& t) {
    check(!t.name.empty() && !t.target.empty(), "Toolchain name and target are required");
    check(!t.cCompiler.empty(), "A C compiler is required");
    for (const auto& p : {t.cCompiler, t.cxxCompiler}) {
        if (p.empty()) continue;
        check(p.is_absolute() && fs::is_regular_file(p), "Compiler does not exist: " + p.string());
#ifndef _WIN32
        check((fs::status(p).permissions() & (fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec)) != fs::perms::none, "Compiler is not executable: " + p.string());
#endif
    }
    for (const auto& p : {t.glslc, t.cmakeToolchain}) check(p.empty() || (p.is_absolute() && fs::is_regular_file(p)), "Toolchain file does not exist: " + p.string());
}
Toolchain inspectToolchain(const fs::path& input) {
    auto root = fs::canonical(input);
    if (fs::is_regular_file(root)) root = root.parent_path();
    Toolchain t; t.root = root;
    if (fs::exists(root / "NIMBUS-SDK.json")) {
        auto manifest = Json::parse(readText(root / "NIMBUS-SDK.json"));
        check(manifest.at("schema").integer() == 1, "Unsupported NIMBUS manifest schema");
        t.name = manifest.at("name").string(); t.version = manifest.at("version").string(); t.target = manifest.at("target").string();
        auto files = manifest.at("files");
        for (const auto& key : files.keys()) {
            auto desc = files.at(key.c_str());
            if (desc.has("symlink")) {
                auto rel = relativePath(key);
                const auto expected = desc.at("symlink").string();
                check(fs::is_symlink(root / rel) && fs::read_symlink(root / rel).generic_string() == expected, "NIMBUS symlink mismatch: " + key);
                auto resolved = fs::canonical(root / rel).lexically_relative(root);
                auto safe = relativePath(resolved.generic_string());
                check(files.has(safe.generic_string().c_str()) && !files.at(safe.generic_string().c_str()).has("symlink"), "NIMBUS alias has no hashed target: " + key);
            } else verifyFile(root, key, desc, "size");
        }
        for (const char* key : {"bin/nimbus-cc", "bin/nimbus-c++", "share/cmake/nimbus.toolchain.cmake", "versions.json"}) check(files.has(key), std::string("NIMBUS file is not hashed: ") + key);
        auto versions = Json::parse(readText(root / "versions.json"));
        check(versions.at("target").string() == t.target, "NIMBUS versions.json target mismatch");
        t.cCompiler = root / "bin/nimbus-cc"; t.cxxCompiler = root / "bin/nimbus-c++"; t.cmakeToolchain = root / "share/cmake/nimbus.toolchain.cmake";
        t.hashesVerified = true; t.integrity = "Manifest file hashes and aliases verified at import";
    } else if (fs::exists(root / "versions.json")) {
        auto versions = Json::parse(readText(root / "versions.json"));
        check(versions.at("schema").integer() == 1 && versions.at("layout").string() == "kumo-sdk/1", "Unsupported KUMO SDK manifest");
        t.name = "KUMO SDK"; t.version = versions.at("assembled").string(); t.target = versions.at("target").string();
        auto artifacts = versions.at("artifacts");
        check(!artifacts.keys().empty(), "KUMO SDK has no artifact hashes");
        for (const auto& key : artifacts.keys()) {
            auto rel = relativePath(key); regular(root, rel);
            auto hash = artifacts.at(key.c_str()).string();
            check(std::regex_match(hash, std::regex("[0-9a-f]{64}")) && sha256(root / rel) == hash, "KUMO artifact SHA-256 mismatch: " + key);
        }
        t.cCompiler = root / "bin/kumo-cc";
        if (fs::exists(root / "bin/kumo-c++")) t.cxxCompiler = root / "bin/kumo-c++";
        t.hashesVerified = true; t.integrity = "Listed artifact hashes verified at import; compiler wrappers are local configuration";
    } else if (fs::exists(root / "sagelab-toolchain.json")) {
        auto j = Json::parse(readText(root / "sagelab-toolchain.json"));
        check(j.at("schema_version").integer() == 1, "Unsupported toolchain manifest schema");
        t.name = j.at("name").string(); t.version = j.at("version").string(); t.target = j.at("target").string();
        auto resolve = [&](const char* key) -> fs::path { if (!j.has(key) || j.at(key).string().empty()) return {}; fs::path p(j.at(key).string()); return p.is_absolute() ? p : root / relativePath(p.string()); };
        t.cCompiler = resolve("c_compiler"); t.cxxCompiler = resolve("cxx_compiler"); t.glslc = resolve("glslc"); t.cmakeToolchain = resolve("cmake_toolchain");
        t.integrity = "Local compiler configuration; no content hash manifest";
    } else throw std::runtime_error("Choose a NIMBUS/KUMO SDK root or a folder containing sagelab-toolchain.json");
    validateToolchain(t); return t;
}
std::vector<Toolchain> Registry::toolchains() const {
    std::vector<Toolchain> out;
    for (const auto& item : fs::directory_iterator(root_ / "toolchains")) if (item.path().extension() == ".json") out.push_back(Toolchain::fromJson(Json::parse(readText(item.path()))));
    std::sort(out.begin(), out.end(), [](const Toolchain& a, const Toolchain& b) { return a.id < b.id; }); return out;
}
void Registry::saveToolchain(Toolchain t) const {
    validateToolchain(t);
    auto stage = root_ / "toolchains" / ".identity.tmp";
    t.id.clear(); writeText(stage, t.json().dump()); t.id = "toolchain-" + sha256(stage).substr(0, 16); fs::remove(stage);
    atomicJson(root_ / "toolchains" / (t.id + ".json"), t.json());
}
std::string Registry::selected(const char* kind) const {
    if (!fs::exists(root_ / "settings.json")) return {};
    auto j = Json::parse(readText(root_ / "settings.json")); return j.has(kind) ? j.at(kind).string() : "";
}
void Registry::select(const char* kind, const std::string& id) const {
    auto path = root_ / "settings.json"; auto j = fs::exists(path) ? Json::parse(readText(path)) : Json::object();
    j.set(kind, Json::text(id)); atomicJson(path, j);
}
}
