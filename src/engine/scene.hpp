// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "core/math.hpp"
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Editor-owned scene vocabulary. Engine adapters translate to and from their
// own ABI; panels, the command journal and tests never see engine types.
// Entities are addressed only by persistent GUID, never by runtime handle, so
// undo/redo survives destroy/recreate cycles.
namespace lab {
class PlaySession;
struct PlayOptions;
struct Guid {
    uint64_t lo = 0, hi = 0;
    bool null() const { return !lo && !hi; }
    friend bool operator==(Guid a, Guid b) { return a.lo == b.lo && a.hi == b.hi; }
    friend bool operator!=(Guid a, Guid b) { return !(a == b); }
    friend bool operator<(Guid a, Guid b) { return a.hi != b.hi ? a.hi < b.hi : a.lo < b.lo; }
};
std::string formatGuid(Guid guid);                // canonical lowercase 8-4-4-4-12 UUID text
std::optional<Guid> parseGuid(const std::string& text);
Guid randomGuid();                                // 128 bits from the OS CSPRNG, never null

using Transform = math::Trs;
inline bool sameTransform(const Transform& a, const Transform& b) {
    return a.position == b.position && a.rotation == b.rotation && a.scale == b.scale;
}
enum class ColliderShape : int32_t { Box = 1, Sphere = 2, Capsule = 3, ConvexHull = 4, Mesh = 5, Heightfield = 6, Compound = 7 };
struct PhysicsBody {
    ColliderShape shape = ColliderShape::Box;
    uint32_t flags = 0, materialTag = 0, layer = 0, mask = 0;
    float mass = 0, friction = 0.5f, restitution = 0;
    math::Vec3 dimensions{0.5f, 0.5f, 0.5f}; // box half extents; sphere radius in x; capsule radius x, half-height y
    static constexpr uint32_t Static = 1, Kinematic = 2, Trigger = 4;
};
struct RenderBinding { uint32_t shader = 0, material = 0, flags = 0; };
struct AudioTrigger { uint32_t event = 0, flags = 0; float gain = 1, pitch = 1; };
struct AssetRef { Guid guid; uint32_t kind = 0, slot = 0; };
// Complete persistent state of one entity: enough to destroy and recreate it
// byte-identically in a saved scene.
struct EntityState {
    Guid guid, parent;
    std::string label;
    std::vector<std::string> tags;
    std::optional<Transform> transform;
    std::optional<PhysicsBody> physics;
    std::optional<RenderBinding> render;
    std::optional<AudioTrigger> audio;
    std::vector<AssetRef> assets;
    // The engine keeps a hierarchy record once an entity has had a parent or a
    // child, and saves it even after the link is gone. Restoring it keeps saved
    // bytes identical across delete/undo.
    bool hierarchyRecord = false;
};
struct PickHit { Guid guid; float distance = 0; math::Vec3 point{}, normal{}; };

class SceneWorld {
public:
    virtual ~SceneWorld() = default;
    virtual std::vector<Guid> entities() const = 0;
    virtual bool exists(Guid) const = 0;
    virtual Guid parent(Guid) const = 0; // null for roots
    virtual std::string label(Guid) const = 0;
    virtual std::optional<Transform> transform(Guid) const = 0;
    virtual Transform worldTransform(Guid) const = 0;
    virtual std::optional<PhysicsBody> physics(Guid) const = 0;
    virtual bool hierarchyRecord(Guid) const = 0;
    virtual EntityState capture(Guid) const = 0;
    // Mutations. Throw std::runtime_error and leave the world unchanged on failure.
    virtual void restore(const EntityState&) = 0; // recreate by GUID; a non-null parent must already exist
    virtual void destroy(Guid) = 0;               // children are reparented by the engine; callers destroy leaves first
    virtual void setParent(Guid child, Guid parent) = 0; // rejects cycles; null parent makes a root; records both
    // Forgets the hierarchy record of a root without children, so undoing the
    // edit that created it restores identical scene bytes.
    virtual void dropHierarchyRecord(Guid) = 0;
    virtual void setTransform(Guid, const std::optional<Transform>&) = 0;
    virtual void setLabel(Guid, const std::string&) = 0;
    // Engine components edited through the engine's reflected type schemas
    // (SchemaRuntime::type). Bytes use the engine's own record layout for `type`;
    // nullopt means the entity lacks the component.
    virtual std::vector<std::string> componentTypes() const = 0;
    virtual std::optional<std::vector<uint8_t>> component(Guid, const std::string& type) const = 0;
    virtual void setComponent(Guid, const std::string& type, const std::optional<std::vector<uint8_t>>&) = 0;
    // Nearest hit against entity colliders, or nullopt.
    virtual std::optional<PickHit> pick(math::Vec3 origin, math::Vec3 direction, float maxDistance) const = 0;
    virtual std::vector<uint8_t> serialize() const = 0; // canonical, deterministic scene bytes
};
// Creates and loads worlds for one engine SDK. Worlds keep the runtime's code loaded.
class SceneRuntime {
public:
    virtual ~SceneRuntime() = default;
    virtual std::unique_ptr<SceneWorld> create() = 0;
    virtual std::unique_ptr<SceneWorld> load(const std::vector<uint8_t>& bytes) = 0;
    virtual std::string sdkId() const = 0;
    // Empty when play() works with this engine; otherwise the reason it does not.
    virtual std::string playSupport() const;
    // Starts simulating a copy of the scene `bytes` (engine/play.hpp). Throws if unsupported.
    virtual std::unique_ptr<PlaySession> play(const std::vector<uint8_t>& bytes, const PlayOptions& options);
};
}
