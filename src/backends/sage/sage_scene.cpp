// SPDX-License-Identifier: MPL-2.0
#include "sage_scene.hpp"
#include "sage_play.hpp"
#include "scene_abi_v1.hpp"
#include "sdk_header.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace lab {
namespace {
namespace abi = sage_v1::scene;
constexpr uint32_t maxSceneEntities = 65536;
constexpr uint32_t maxTags = 256, maxRefs = 1024;

std::string describe(abi::Result r) {
    switch (r) {
    case -1: return "invalid argument";
    case -2: return "limit reached";
    case -3: return "out of memory";
    case -4: return "stale entity";
    case -5: return "not found";
    case -6: return "world is busy";
    default: return "SAGE " + std::to_string(r);
    }
}
void ok(abi::Result r, const std::string& action) { if (r != 0) throw std::runtime_error(action + " failed (" + describe(r) + ")"); }
abi::Guid toAbi(Guid g) { return {g.lo, g.hi}; }
Guid fromAbi(abi::Guid g) { return {g.lo, g.hi}; }
abi::Transform toAbi(const Transform& t) {
    abi::Transform out{};
    std::copy(t.position.begin(), t.position.end(), out.position);
    std::copy(t.rotation.begin(), t.rotation.end(), out.rotation);
    std::copy(t.scale.begin(), t.scale.end(), out.scale);
    return out;
}
Transform fromAbi(const abi::Transform& t) {
    Transform out;
    std::copy(t.position, t.position + 3, out.position.begin());
    std::copy(t.rotation, t.rotation + 4, out.rotation.begin());
    std::copy(t.scale, t.scale + 3, out.scale.begin());
    return out;
}
abi::PhysicsBody toAbi(const PhysicsBody& b) {
    return {int32_t(b.shape), b.flags, b.materialTag, b.layer, b.mask, b.mass, b.friction, b.restitution,
            {b.dimensions[0], b.dimensions[1], b.dimensions[2]}, 0};
}
PhysicsBody fromAbi(const abi::PhysicsBody& b) {
    PhysicsBody out;
    out.shape = ColliderShape(b.shape); out.flags = b.flags; out.materialTag = b.materialTag; out.layer = b.layer; out.mask = b.mask;
    out.mass = b.mass; out.friction = b.friction; out.restitution = b.restitution;
    out.dimensions = {b.dimensions[0], b.dimensions[1], b.dimensions[2]};
    return out;
}

struct Api {
    SDL_SharedObject* handle = nullptr;
    abi::WorldConfig (*configDefault)() = nullptr;
    abi::World* (*worldCreate)(const abi::WorldConfig*) = nullptr;
    void (*worldDestroy)(abi::World*) = nullptr;
    abi::Entity (*createWithGuid)(abi::World*, abi::Guid) = nullptr;
    abi::Result (*destroy)(abi::World*, abi::Entity) = nullptr;
    uint32_t (*count)(const abi::World*) = nullptr;
    uint32_t (*snapshot)(const abi::World*, abi::Entity*, uint32_t) = nullptr;
    abi::Guid (*guid)(const abi::World*, abi::Entity) = nullptr;
    abi::Entity (*find)(const abi::World*, abi::Guid) = nullptr;
    template<class T> struct Component {
        abi::Result (*set)(abi::World*, abi::Entity, const T*) = nullptr;
        abi::Result (*remove)(abi::World*, abi::Entity) = nullptr;
        const T* (*get)(const abi::World*, abi::Entity) = nullptr;
    };
    Component<abi::Transform> transform;
    Component<abi::RenderBinding> render;
    Component<abi::PhysicsBody> physics;
    Component<abi::AudioTrigger> audio;
    abi::Result (*setParent)(abi::World*, abi::Entity, abi::Entity) = nullptr;
    const abi::Hierarchy* (*hierarchy)(const abi::World*, abi::Entity) = nullptr;
    abi::Result (*worldTransform)(const abi::World*, abi::Entity, abi::Transform*) = nullptr;
    abi::Result (*setLabel)(abi::World*, abi::Entity, const char*) = nullptr;
    const char* (*label)(const abi::World*, abi::Entity) = nullptr;
    abi::Result (*addTag)(abi::World*, abi::Entity, const char*) = nullptr;
    uint32_t (*tagCount)(const abi::World*, abi::Entity) = nullptr;
    const char* (*tag)(const abi::World*, abi::Entity, uint32_t) = nullptr;
    abi::Result (*refSet)(abi::World*, abi::Entity, const abi::AssetRef*) = nullptr;
    uint32_t (*refCount)(const abi::World*, abi::Entity) = nullptr;
    abi::Result (*refGet)(const abi::World*, abi::Entity, uint32_t, abi::AssetRef*) = nullptr;
    abi::Result (*pick)(const abi::World*, const float*, const float*, float, uint32_t, abi::PickHit*) = nullptr;
    abi::Result (*serialize)(abi::World*, const abi::Allocator*, uint8_t**, size_t*) = nullptr;
    abi::Result (*deserialize)(const uint8_t*, size_t, abi::World*, void*, uint32_t*) = nullptr;

    explicit Api(const Sdk& sdk) {
        // Refuse before loading code if any frozen layout differs from the SDK's headers.
        for (const auto& d : abi::declarations)
            sdk_header::require(sdk.root / "include/sage" / d.header, d.begin, d.end, d.text, d.begin);
        if (!sdk.manifest.at("formats").has("SAGEBIN1") || sdk.manifest.at("formats").at("SAGEBIN1").integer() != 1)
            throw std::runtime_error("This SDK does not declare SAGEBIN1 version 1 scenes");
        handle = SDL_LoadObject(sdk.engineLibrary.string().c_str());
        if (!handle) throw std::runtime_error("Cannot load " + sdk.engineLibrary.string() + ": " + SDL_GetError());
        try {
            if (symbol<uint32_t (*)()>("sage_sdk_abi_version")() != 1) throw std::runtime_error("Unsupported engine ABI");
            load(configDefault, "sage_ecs_config_default"); load(worldCreate, "sage_ecs_world_create");
            load(worldDestroy, "sage_ecs_world_destroy"); load(createWithGuid, "sage_ecs_entity_create_with_guid");
            load(destroy, "sage_ecs_entity_destroy"); load(count, "sage_ecs_entity_count");
            load(snapshot, "sage_ecs_entity_snapshot"); load(guid, "sage_ecs_entity_guid"); load(find, "sage_ecs_entity_find_by_guid");
            component(transform, "transform"); component(render, "render_binding");
            component(physics, "physics_body"); component(audio, "audio_trigger");
            load(setParent, "sage_ecs_set_parent"); load(hierarchy, "sage_ecs_hierarchy_get");
            load(worldTransform, "sage_ecs_transform_world_get"); load(setLabel, "sage_ecs_entity_set_label");
            load(label, "sage_ecs_entity_label"); load(addTag, "sage_ecs_entity_add_tag");
            load(tagCount, "sage_ecs_entity_tag_count"); load(tag, "sage_ecs_entity_tag");
            load(refSet, "sage_ecs_asset_ref_set"); load(refCount, "sage_ecs_asset_ref_count"); load(refGet, "sage_ecs_asset_ref_get");
            load(pick, "sage_ecs_pick_ray"); load(serialize, "sage_scene_serialize"); load(deserialize, "sage_scene_deserialize");
        } catch (...) { SDL_UnloadObject(handle); throw; }
    }
    ~Api() { SDL_UnloadObject(handle); }
    Api(const Api&) = delete;
    Api& operator=(const Api&) = delete;
    template<class T> T symbol(const char* name) {
        auto p = SDL_LoadFunction(handle, name);
        if (!p) throw std::runtime_error(std::string("SDK missing scene symbol: ") + name);
        return reinterpret_cast<T>(p);
    }
    template<class T> void load(T& fn, const char* name) { fn = symbol<T>(name); }
    template<class T> void component(Component<T>& c, const std::string& name) {
        load(c.set, ("sage_ecs_" + name + "_set").c_str());
        load(c.remove, ("sage_ecs_" + name + "_remove").c_str());
        load(c.get, ("sage_ecs_" + name + "_get").c_str());
    }
};

class SageWorld final : public SceneWorld {
    std::shared_ptr<Api> api_;
    abi::World* world_ = nullptr;
    bool owned_ = true; // false for views of a play session's world
    abi::Entity entity(Guid g) const {
        auto e = g.null() ? 0 : api_->find(world_, toAbi(g));
        if (!e) throw std::runtime_error("Scene entity " + formatGuid(g) + " does not exist");
        return e;
    }
    template<class T> static void setOptional(const Api::Component<T>& c, abi::World* w, abi::Entity e, const T* value, const char* what) {
        if (value) ok(c.set(w, e, value), std::string("Set ") + what);
        else if (c.get(w, e)) ok(c.remove(w, e), std::string("Remove ") + what);
    }
    template<class T> static std::optional<std::vector<uint8_t>> bytesOf(const T* value) {
        if (!value) return std::nullopt;
        std::vector<uint8_t> out(sizeof(T));
        std::memcpy(out.data(), value, sizeof(T));
        return out;
    }
    template<class T> static std::optional<T> valueOf(const std::optional<std::vector<uint8_t>>& bytes, const std::string& type) {
        if (!bytes) return std::nullopt;
        if (bytes->size() != sizeof(T)) throw std::runtime_error(type + " data has the wrong size");
        T value;
        std::memcpy(&value, bytes->data(), sizeof(T));
        return value;
    }
public:
    SageWorld(std::shared_ptr<Api> api, abi::World* world, bool owned = true) : api_(std::move(api)), world_(world), owned_(owned) {}
    ~SageWorld() override { if (owned_) api_->worldDestroy(world_); }
    SageWorld(const SageWorld&) = delete;
    SageWorld& operator=(const SageWorld&) = delete;
    abi::World* handle() const { return world_; }
    std::vector<Guid> entities() const override {
        std::vector<abi::Entity> handles(api_->count(world_));
        handles.resize(std::min<size_t>(handles.size(), api_->snapshot(world_, handles.data(), uint32_t(handles.size()))));
        std::vector<Guid> out;
        out.reserve(handles.size());
        for (auto e : handles) out.push_back(fromAbi(api_->guid(world_, e)));
        return out;
    }
    bool exists(Guid g) const override { return !g.null() && api_->find(world_, toAbi(g)) != 0; }
    Guid parent(Guid g) const override {
        auto h = api_->hierarchy(world_, entity(g));
        return h && h->parent ? fromAbi(api_->guid(world_, h->parent)) : Guid{};
    }
    std::string label(Guid g) const override { auto l = api_->label(world_, entity(g)); return l ? l : ""; }
    std::optional<Transform> transform(Guid g) const override {
        auto t = api_->transform.get(world_, entity(g));
        return t ? std::optional<Transform>(fromAbi(*t)) : std::nullopt;
    }
    Transform worldTransform(Guid g) const override {
        abi::Transform t{};
        ok(api_->worldTransform(world_, entity(g), &t), "Resolve world transform");
        return fromAbi(t);
    }
    std::optional<PhysicsBody> physics(Guid g) const override {
        auto b = api_->physics.get(world_, entity(g));
        return b ? std::optional<PhysicsBody>(fromAbi(*b)) : std::nullopt;
    }
    bool hierarchyRecord(Guid g) const override { return api_->hierarchy(world_, entity(g)) != nullptr; }
    EntityState capture(Guid g) const override {
        const auto e = entity(g);
        EntityState s;
        s.guid = g; s.parent = parent(g); s.label = label(g); s.hierarchyRecord = hierarchyRecord(g);
        const uint32_t tags = std::min(api_->tagCount(world_, e), maxTags);
        for (uint32_t i = 0; i < tags; ++i) if (auto t = api_->tag(world_, e, i)) s.tags.emplace_back(t);
        s.transform = transform(g); s.physics = physics(g);
        if (auto r = api_->render.get(world_, e)) s.render = RenderBinding{r->shader, r->material, r->flags};
        if (auto a = api_->audio.get(world_, e)) s.audio = AudioTrigger{a->event, a->flags, a->gain, a->pitch};
        const uint32_t refs = std::min(api_->refCount(world_, e), maxRefs);
        for (uint32_t i = 0; i < refs; ++i) {
            abi::AssetRef r{};
            ok(api_->refGet(world_, e, i, &r), "Read asset reference");
            s.assets.push_back({fromAbi(r.guid), r.kind, r.slot});
        }
        return s;
    }
    void restore(const EntityState& s) override {
        if (s.guid.null() || exists(s.guid)) throw std::runtime_error("Scene entity " + formatGuid(s.guid) + " already exists");
        const abi::Entity parentEntity = s.parent.null() ? 0 : entity(s.parent);
        const auto e = api_->createWithGuid(world_, toAbi(s.guid));
        if (!e) throw std::runtime_error("The scene is full (" + std::to_string(maxSceneEntities) + " entities)");
        try {
            if (!s.label.empty()) ok(api_->setLabel(world_, e, s.label.c_str()), "Set label");
            for (const auto& t : s.tags) ok(api_->addTag(world_, e, t.c_str()), "Add tag");
            if (s.transform) { auto t = toAbi(*s.transform); ok(api_->transform.set(world_, e, &t), "Set transform"); }
            if (s.physics) { auto b = toAbi(*s.physics); ok(api_->physics.set(world_, e, &b), "Set collider"); }
            if (s.render) { abi::RenderBinding r{s.render->shader, s.render->material, s.render->flags}; ok(api_->render.set(world_, e, &r), "Set render binding"); }
            if (s.audio) { abi::AudioTrigger a{s.audio->event, s.audio->flags, s.audio->gain, s.audio->pitch}; ok(api_->audio.set(world_, e, &a), "Set audio trigger"); }
            for (const auto& r : s.assets) { abi::AssetRef ref{toAbi(r.guid), r.kind, r.slot}; ok(api_->refSet(world_, e, &ref), "Set asset reference"); }
            if (parentEntity || s.hierarchyRecord) ok(api_->setParent(world_, e, parentEntity), "Set parent");
        } catch (...) { api_->destroy(world_, e); throw; }
    }
    void destroy(Guid g) override { ok(api_->destroy(world_, entity(g)), "Delete entity"); }
    void dropHierarchyRecord(Guid g) override {
        const auto h = api_->hierarchy(world_, entity(g));
        if (!h) return;
        if (h->parent || h->firstChild) throw std::runtime_error("Only a root without children can drop its hierarchy record");
        // SAGE has no call to remove the record, so recreate the entity without it.
        // Saved scenes address entities by GUID only, so the new handle is invisible.
        auto s = capture(g);
        s.hierarchyRecord = false;
        destroy(g);
        try { restore(s); }
        catch (...) {
            s.hierarchyRecord = true;
            try { restore(s); } catch (...) {}
            throw;
        }
    }
    void setParent(Guid child, Guid parent) override {
        const auto r = api_->setParent(world_, entity(child), parent.null() ? 0 : entity(parent));
        if (r == -1) throw std::runtime_error("An entity cannot be parented to itself or one of its children");
        ok(r, "Set parent");
    }
    void setTransform(Guid g, const std::optional<Transform>& t) override {
        if (t) { auto v = toAbi(*t); setOptional(api_->transform, world_, entity(g), &v, "transform"); }
        else setOptional<abi::Transform>(api_->transform, world_, entity(g), nullptr, "transform");
    }
    void setLabel(Guid g, const std::string& label) override { ok(api_->setLabel(world_, entity(g), label.c_str()), "Rename entity"); }
    // Components the inspector edits through SAGE's reflected type schemas. The
    // built-in schemas use offsetof on these very structs, so bytes map 1:1.
    std::vector<std::string> componentTypes() const override { return {"SagePhysicsBody", "SageAudioTrigger"}; }
    std::optional<std::vector<uint8_t>> component(Guid g, const std::string& type) const override {
        const auto e = entity(g);
        if (type == "SagePhysicsBody") return bytesOf(api_->physics.get(world_, e));
        if (type == "SageAudioTrigger") return bytesOf(api_->audio.get(world_, e));
        throw std::runtime_error("Scenes have no " + type + " component");
    }
    void setComponent(Guid g, const std::string& type, const std::optional<std::vector<uint8_t>>& bytes) override {
        const auto e = entity(g);
        if (type == "SagePhysicsBody") {
            auto body = valueOf<abi::PhysicsBody>(bytes, type);
            if (body) body->backendHandle = 0; // runtime-only; editor worlds have no physics backend
            setOptional(api_->physics, world_, e, body ? &*body : nullptr, "collider");
        } else if (type == "SageAudioTrigger") {
            auto audio = valueOf<abi::AudioTrigger>(bytes, type);
            setOptional(api_->audio, world_, e, audio ? &*audio : nullptr, "audio trigger");
        } else throw std::runtime_error("Scenes have no " + type + " component");
    }
    std::optional<PickHit> pick(math::Vec3 origin, math::Vec3 direction, float maxDistance) const override {
        abi::PickHit hit{};
        const auto r = api_->pick(world_, origin.data(), direction.data(), maxDistance, abi::PickIncludeTriggers, &hit);
        if (r == -5) return std::nullopt;
        ok(r, "Pick entity");
        return PickHit{fromAbi(hit.guid), hit.distance, {hit.point[0], hit.point[1], hit.point[2]}, {hit.normal[0], hit.normal[1], hit.normal[2]}};
    }
    std::vector<uint8_t> serialize() const override {
        abi::Allocator heap{[](size_t n, void*) { return std::malloc(n); }, [](void* p, size_t n, void*) { return std::realloc(p, n); },
                            [](void* p, void*) { std::free(p); }, nullptr};
        uint8_t* bytes = nullptr;
        size_t size = 0;
        ok(api_->serialize(world_, &heap, &bytes, &size), "Serialize scene");
        std::vector<uint8_t> out(bytes, bytes + size);
        std::free(bytes);
        return out;
    }
};

class SageRuntime final : public SceneRuntime {
    std::shared_ptr<Api> api_;
    std::string sdk_;
    std::shared_ptr<sage_play::Api> play_;
    std::string playError_;
    abi::World* fresh() {
        auto config = api_->configDefault();
        config.maxEntities = maxSceneEntities;
        auto w = api_->worldCreate(&config);
        if (!w) throw std::runtime_error("SAGE could not create a scene world");
        return w;
    }
public:
    SageRuntime(std::shared_ptr<Api> api, const Sdk& sdk) : api_(std::move(api)), sdk_(sdk.id) {
        // Play is optional: SDKs without S5 replay still edit scenes.
        try { play_ = sage_play::load(sdk); }
        catch (const std::exception& e) { playError_ = std::string("This SDK cannot play scenes: ") + e.what(); }
    }
    std::unique_ptr<SceneWorld> create() override { return std::make_unique<SageWorld>(api_, fresh()); }
    std::unique_ptr<SceneWorld> load(const std::vector<uint8_t>& bytes) override {
        // Wrapped before loading so a rejected file still releases the world.
        auto world = std::make_unique<SageWorld>(api_, fresh());
        uint32_t count = 0;
        const auto r = api_->deserialize(bytes.data(), bytes.size(), world->handle(), nullptr, &count);
        if (r != 0) throw std::runtime_error("This file is not a readable SAGEBIN1 scene (" + describe(r) + ")");
        return world;
    }
    std::string sdkId() const override { return sdk_; }
    std::string playSupport() const override { return playError_; }
    std::unique_ptr<PlaySession> play(const std::vector<uint8_t>& bytes, const PlayOptions& options) override {
        if (!play_) throw std::runtime_error(playError_);
        return sage_play::start(play_, [api = api_](abi::World* w) { return std::make_unique<SageWorld>(api, w, false); }, bytes, options);
    }
};
}
std::unique_ptr<SceneRuntime> loadSageScenes(const Sdk& sdk) {
    // Revalidate immediately before loading; installed files may have changed.
    auto verified = validateSdk(sdk.root);
    if (verified.id != sdk.id) throw std::runtime_error("Installed SDK identity changed; reimport it");
    return std::make_unique<SageRuntime>(std::make_shared<Api>(verified), verified);
}
}
