// SPDX-License-Identifier: MPL-2.0
#include "sage_schema.hpp"
#include "schema_abi_v1.hpp"
#include "schema_ini.hpp"
#include "sdk_header.hpp"
#include "engine/scene.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>

namespace lab {
namespace {
namespace abi = sage_v1::schema;
void ok(abi::Result r, const std::string& action) {
    if (r != 0) throw std::runtime_error(action + " failed (SAGE " + std::to_string(r) + ")");
}
const abi::Allocator heap{[](size_t n, void*) { return std::malloc(n); }, [](void* p, size_t n, void*) { return std::realloc(p, n); },
                          [](void* p, void*) { std::free(p); }, nullptr};

struct Library {
    SDL_SharedObject* handle = nullptr;
    explicit Library(const fs::path& path) : handle(SDL_LoadObject(path.string().c_str())) {
        if (!handle) throw std::runtime_error("Cannot load " + path.string() + ": " + SDL_GetError());
    }
    ~Library() { SDL_UnloadObject(handle); }
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
    template<class T> void load(T& fn, const char* name) {
        auto p = SDL_LoadFunction(handle, name);
        if (!p) throw std::runtime_error(std::string("SDK missing schema symbol: ") + name);
        fn = reinterpret_cast<T>(p);
    }
};

struct Api {
    Library engine, pack;
    abi::Result (*parse)(const uint8_t*, size_t, abi::View*) = nullptr;
    abi::Result (*validate)(const abi::View*) = nullptr;
    abi::Result (*validateValue)(const abi::FieldMeta*, const abi::EnumChoice*, uint32_t, int32_t, const void*) = nullptr;
    uint32_t (*builtinCount)() = nullptr;
    abi::Result (*builtinName)(uint32_t, const char**) = nullptr;
    abi::Result (*builtinSerialize)(const char*, const abi::Allocator*, uint8_t**, size_t*) = nullptr;
    abi::ManagerConfig (*managerDefaults)() = nullptr;
    abi::Manager* (*managerCreate)(const abi::ManagerConfig*, const abi::Allocator*) = nullptr;
    void (*managerDestroy)(abi::Manager*) = nullptr;
    abi::Result (*mount)(abi::Manager*, const abi::Vfs*, const char*) = nullptr;
    abi::Result (*load)(abi::Manager*, const char*, uint32_t, abi::AssetHandle*) = nullptr;
    abi::Result (*blob)(const abi::Manager*, abi::AssetHandle, const uint8_t**, size_t*) = nullptr;
    abi::Result (*release)(abi::Manager*, abi::AssetHandle) = nullptr;
    abi::Vfs* (*vfsStdio)(const char*, const abi::Allocator*) = nullptr;
    void (*vfsDestroy)(abi::Vfs*) = nullptr;
    abi::PackContext* (*packCreate)(const abi::PackConfig*) = nullptr;
    void (*packDestroy)(abi::PackContext*) = nullptr;
    abi::Result (*addSchema)(abi::PackContext*, const char*, const char*) = nullptr;
    abi::Result (*build)(abi::PackContext*, const char*, const char*, abi::PackStats*) = nullptr;

    static const Sdk& verified(const Sdk& sdk) {
        // Refuse before loading code if any frozen layout differs from the SDK's headers.
        for (const auto& d : abi::declarations)
            sdk_header::require(sdk.root / "include/sage" / d.header, d.begin, d.end, d.text, d.begin);
        if (!sdk.manifest.at("formats").has("SAGEBIN1") || sdk.manifest.at("formats").at("SAGEBIN1").integer() != 1)
            throw std::runtime_error("This SDK does not declare SAGEBIN1 version 1 schemas");
        return sdk;
    }
    explicit Api(const Sdk& sdk) : engine(verified(sdk).engineLibrary), pack(sdk.packLibrary) {
        uint32_t (*abiVersion)() = nullptr;
        engine.load(abiVersion, "sage_sdk_abi_version");
        if (abiVersion() != 1) throw std::runtime_error("Unsupported engine ABI");
        engine.load(parse, "sage_schema_parse"); engine.load(validate, "sage_schema_validate");
        engine.load(validateValue, "sage_schema_validate_value");
        engine.load(builtinCount, "sage_schema_builtin_count"); engine.load(builtinName, "sage_schema_builtin_name");
        engine.load(builtinSerialize, "sage_schema_builtin_serialize");
        engine.load(managerDefaults, "sage_asset_manager_config_default"); engine.load(managerCreate, "sage_asset_manager_create");
        engine.load(managerDestroy, "sage_asset_manager_destroy"); engine.load(mount, "sage_asset_mount_pack");
        engine.load(load, "sage_asset_load"); engine.load(blob, "sage_asset_get_blob"); engine.load(release, "sage_asset_release");
        engine.load(vfsStdio, "sage_vfs_stdio_create"); engine.load(vfsDestroy, "sage_vfs_destroy");
        pack.load(packCreate, "sage_pack_context_create"); pack.load(packDestroy, "sage_pack_context_destroy");
        pack.load(addSchema, "sage_pack_add_schema"); pack.load(build, "sage_pack_build");
    }
};

template<class T> struct Owned {
    T* value;
    void (*destroy)(T*);
    ~Owned() { if (value) destroy(value); }
};
struct TempDir {
    fs::path path;
    TempDir() : path(fs::temp_directory_path() / ("sage-lab-schema-" + formatGuid(randomGuid()))) { fs::create_directory(path); }
    ~TempDir() { std::error_code ec; fs::remove_all(path, ec); }
};

// Converts a parsed, validated SAGEBIN1 schema to editor vocabulary.
Schema reflect(const abi::View& v, const std::string& what) {
    if (!v.structMeta || !v.fieldMeta)
        throw std::runtime_error(what + " has no editor metadata (META); it was built with metadata stripped");
    auto text = [&](uint32_t off) -> std::string {
        if (off == abi::NoString) return {};
        if (!v.strings || off >= v.stringsSize) throw std::runtime_error(what + " has a string outside its string table");
        const char* s = v.strings + off;
        return std::string(s, strnlen(s, v.stringsSize - off));
    };
    Schema out;
    for (uint32_t s = 0; s < v.structCount; ++s) {
        const auto& d = v.structs[s];
        const auto& m = v.structMeta[s];
        SchemaStruct st;
        st.name = text(m.name); st.display = text(m.display); st.tooltip = text(m.tooltip); st.category = text(m.category);
        st.flags = m.flags; st.stride = d.stride;
        for (uint32_t i = d.firstField; i < d.firstField + d.fieldCount; ++i) {
            const auto& fd = v.fields[i];
            const auto& fm = v.fieldMeta[i];
            Field f;
            f.type = FieldType(fd.type);
            if (!fieldSize(f.type)) throw std::runtime_error(what + " uses field type " + std::to_string(fd.type) + ", which this editor does not know");
            f.offset = fd.offset;
            f.name = text(fm.name); f.display = text(fm.display); f.units = text(fm.units);
            f.tooltip = text(fm.tooltip); f.category = text(fm.category);
            f.flags = fm.flags; f.min = fm.min; f.max = fm.max; f.step = fm.step; f.defaultValue = fm.defaultValue;
            f.assetType = fm.assetType;
            if (uint64_t(fm.firstChoice) + fm.choiceCount > v.choiceCount) throw std::runtime_error(what + " has enum choices out of range");
            for (uint32_t c = 0; c < fm.choiceCount; ++c) {
                const auto& choice = v.choices[fm.firstChoice + c];
                f.choices.push_back({choice.value, text(choice.label)});
            }
            st.fields.push_back(std::move(f));
        }
        for (uint32_t r = 0; r < d.instanceCount; ++r) {
            Record record;
            for (const auto& f : st.fields) {
                const size_t at = size_t(d.dataOffset) + size_t(r) * d.stride + f.offset, size = fieldSize(f.type);
                if (at + size > v.dataSize) throw std::runtime_error(what + " has data outside its DATA chunk");
                Value value;
                if (f.type == FieldType::Str) {
                    uint32_t off;
                    std::memcpy(&off, v.data + at, 4);
                    value.text = text(off);
                } else value.bytes.assign(v.data + at, v.data + at + size);
                record.push_back(std::move(value));
            }
            st.records.push_back(std::move(record));
        }
        out.structs.push_back(std::move(st));
    }
    return out;
}

class SageSchemas final : public SchemaRuntime {
    std::shared_ptr<Api> api_;
    std::string sdk_;
    std::vector<std::string> types_;
    mutable std::mutex mutex_;
    mutable std::map<std::string, SchemaStruct> cache_;
    Schema read(const uint8_t* bytes, size_t size, const std::string& what) const {
        abi::View view{};
        ok(api_->parse(bytes, size, &view), "Read " + what);
        ok(api_->validate(&view), "Validate " + what);
        return reflect(view, what);
    }
public:
    SageSchemas(std::shared_ptr<Api> api, std::string sdk) : api_(std::move(api)), sdk_(std::move(sdk)) {
        for (uint32_t i = 0, n = api_->builtinCount(); i < n; ++i) {
            const char* name = nullptr;
            ok(api_->builtinName(i, &name), "List engine schemas");
            if (name) types_.emplace_back(name);
        }
    }
    std::string sdkId() const override { return sdk_; }
    Schema compile(const std::string& text, const std::string& name) const override {
        // The SDK compiles schemas only from files into packs, so build a one-entry pack
        // in a private directory and read the entry back through the engine's asset manager.
        TempDir dir;
        const auto source = dir.path / "source.ini";
        {
            std::ofstream out(source, std::ios::binary);
            out.write(text.data(), std::streamsize(text.size()));
            if (!out) throw std::runtime_error("Cannot stage " + name + " for compilation");
        }
        struct Diagnostics { std::vector<std::string> warnings; std::string error; } diag;
        const auto cache = (dir.path / "cache").string(), sourceText = source.string();
        abi::PackConfig config{cache.c_str(), nullptr, 1, 1, 0,
            [](int32_t severity, const char*, uint32_t line, const char* message, void* user) {
                auto& d = *static_cast<Diagnostics*>(user);
                std::string text = (line ? "Line " + std::to_string(line) + ": " : std::string()) + (message ? message : "");
                if (severity >= abi::DiagError) d.error = text;
                else if (d.warnings.size() < 100) d.warnings.push_back(text);
            }, &diag, nullptr, nullptr};
        {
            Owned<abi::PackContext> ctx{api_->packCreate(&config), api_->packDestroy};
            if (!ctx.value) throw std::runtime_error("Cannot create a schema compiler context");
            ok(api_->addSchema(ctx.value, "schema", sourceText.c_str()), "Register " + name);
            abi::PackStats stats{};
            const auto packPath = (dir.path / "schema.sagepack").string();
            if (api_->build(ctx.value, packPath.c_str(), nullptr, &stats) != 0)
                throw std::runtime_error("SAGE could not compile " + name + (diag.error.empty() ? " (it needs at least one [Struct] section)" : ": " + diag.error));
        }
        const auto root = dir.path.string();
        Owned<abi::Vfs> vfs{api_->vfsStdio(root.c_str(), &heap), api_->vfsDestroy};
        if (!vfs.value) throw std::runtime_error("Cannot open the compiled schema");
        auto managerConfig = api_->managerDefaults();
        Owned<abi::Manager> manager{api_->managerCreate(&managerConfig, &heap), api_->managerDestroy};
        if (!manager.value) throw std::runtime_error("Cannot create an asset manager");
        ok(api_->mount(manager.value, vfs.value, "schema.sagepack"), "Mount compiled " + name);
        abi::AssetHandle handle = 0;
        ok(api_->load(manager.value, "schema", abi::AssetSchema, &handle), "Load compiled " + name);
        const uint8_t* bytes = nullptr;
        size_t size = 0;
        std::vector<uint8_t> copy;
        const auto r = api_->blob(manager.value, handle, &bytes, &size);
        if (r == 0) copy.assign(bytes, bytes + size);
        api_->release(manager.value, handle);
        ok(r, "Read compiled " + name);
        auto schema = read(copy.data(), copy.size(), name);
        schema.diagnostics = std::move(diag.warnings);
        return schema;
    }
    std::string rewrite(const std::string& source, const Schema& compiled, const Schema& edited) const override {
        return sage_ini::rewrite(source, compiled, edited);
    }
    std::vector<std::string> types() const override { return types_; }
    const SchemaStruct& type(const std::string& name) const override {
        std::lock_guard lock(mutex_);
        if (auto it = cache_.find(name); it != cache_.end()) return it->second;
        if (std::find(types_.begin(), types_.end(), name) == types_.end()) throw std::runtime_error("This SDK has no " + name + " schema");
        uint8_t* bytes = nullptr;
        size_t size = 0;
        ok(api_->builtinSerialize(name.c_str(), &heap, &bytes, &size), "Describe " + name);
        std::vector<uint8_t> copy(bytes, bytes + size);
        std::free(bytes);
        auto schema = read(copy.data(), copy.size(), name);
        if (schema.structs.size() != 1) throw std::runtime_error(name + " does not describe exactly one struct");
        return cache_.emplace(name, std::move(schema.structs[0])).first->second;
    }
    std::string check(const Field& field, const Value& value) const override {
        if (field.type == FieldType::Str || value.bytes.size() != fieldSize(field.type)) return explain(field, value);
        abi::FieldMeta meta{};
        meta.flags = field.flags; meta.min = field.min; meta.max = field.max; meta.step = field.step;
        meta.defaultValue = field.defaultValue; meta.choiceCount = uint32_t(field.choices.size());
        meta.name = meta.display = meta.units = meta.tooltip = meta.category = abi::NoString;
        std::vector<abi::EnumChoice> choices;
        for (const auto& c : field.choices) choices.push_back({abi::NoString, 0, c.value});
        if (api_->validateValue(&meta, choices.data(), uint32_t(choices.size()), int32_t(field.type), value.bytes.data()) == 0) return "";
        const auto why = explain(field, value);
        return why.empty() ? "is not accepted by the engine" : why;
    }
};
}
std::unique_ptr<SchemaRuntime> loadSageSchemas(const Sdk& sdk) {
    // Revalidate immediately before loading; installed files may have changed.
    auto verified = validateSdk(sdk.root);
    if (verified.id != sdk.id) throw std::runtime_error("Installed SDK identity changed; reimport it");
    return std::make_unique<SageSchemas>(std::make_shared<Api>(verified), verified.id);
}
}
