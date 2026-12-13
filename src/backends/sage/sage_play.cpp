// SPDX-License-Identifier: MPL-2.0
#include "sage_play.hpp"
#include "play_abi_v1.hpp"
#include "sdk_header.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>

namespace lab::sage_play {
namespace abi = sage_v1::play;
namespace scene = sage_v1::scene;
namespace {
constexpr uint32_t maxEntities = 65536, minEntities = 256;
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
const abi::Allocator heap{[](size_t n, void*) { return std::malloc(n); }, [](void* p, size_t n, void*) { return std::realloc(p, n); },
                          [](void* p, void*) { std::free(p); }, nullptr};
}

class Api {
public:
    SDL_SharedObject* handle = nullptr;
    scene::WorldConfig (*configDefault)() = nullptr;
    abi::World* (*worldCreate)(const scene::WorldConfig*) = nullptr;
    void (*worldDestroy)(abi::World*) = nullptr;
    abi::Result (*deserialize)(const uint8_t*, size_t, abi::World*, abi::PhysicsWorld*, uint32_t*) = nullptr;
    abi::Entity (*find)(const abi::World*, abi::Guid) = nullptr;
    const scene::PhysicsBody* (*body)(const abi::World*, abi::Entity) = nullptr;
    float (*fixedStep)(const abi::World*) = nullptr;
    uint64_t (*simulationTick)(const abi::World*) = nullptr;
    abi::PhysicsConfig (*physicsDefault)() = nullptr;
    abi::PhysicsWorld* (*physicsCreate)(const abi::PhysicsConfig*) = nullptr;
    abi::Result (*physicsBind)(abi::PhysicsWorld*, abi::World*) = nullptr;
    abi::Result (*physicsDestroy)(abi::PhysicsWorld*) = nullptr;
    const char* (*backendName)() = nullptr;
    int32_t (*sleeping)(const abi::PhysicsWorld*, abi::Entity) = nullptr;
    uint64_t (*poseHash)(const abi::PhysicsWorld*) = nullptr;
    abi::Result (*velocity)(const abi::PhysicsWorld*, abi::Entity, float*, float*) = nullptr;
    abi::Result (*impulse)(abi::PhysicsWorld*, abi::Entity, const float*) = nullptr;
    abi::ReplayLog* (*logCreate)(const abi::ReplayOps*, uint32_t, uint32_t, const abi::Allocator*) = nullptr;
    void (*logDestroy)(abi::ReplayLog*) = nullptr;
    abi::Result (*record)(abi::ReplayLog*, uint64_t, const abi::Input*) = nullptr;
    abi::Result (*scrub)(abi::ReplayLog*, uint64_t) = nullptr;
    uint64_t (*firstTick)(const abi::ReplayLog*) = nullptr;
    uint64_t (*lastTick)(const abi::ReplayLog*) = nullptr;
    abi::Result (*simSnapshot)(const abi::SimState*, const abi::Allocator*, uint8_t**, size_t*) = nullptr;
    abi::ReplayOps (*simOps)(abi::SimState*) = nullptr;

    explicit Api(const Sdk& sdk) {
        // Refuse before loading code if any frozen layout differs from the SDK's headers.
        for (const auto& d : scene::declarations)
            sdk_header::require(sdk.root / "include/sage" / d.header, d.begin, d.end, d.text, d.begin);
        for (const auto& d : abi::declarations) {
            const auto header = sdk.root / "include/sage" / d.header;
            if (!std::filesystem::exists(header)) throw std::runtime_error("This SDK has no " + std::string(d.header) + " (deterministic replay arrived in SAGE S5)");
            sdk_header::require(header, d.begin, d.end, d.text, d.begin);
        }
        handle = SDL_LoadObject(sdk.engineLibrary.string().c_str());
        if (!handle) throw std::runtime_error("Cannot load " + sdk.engineLibrary.string() + ": " + SDL_GetError());
        try {
            if (symbol<uint32_t (*)()>("sage_sdk_abi_version")() != 1) throw std::runtime_error("Unsupported engine ABI");
            load(configDefault, "sage_ecs_config_default"); load(worldCreate, "sage_ecs_world_create");
            load(worldDestroy, "sage_ecs_world_destroy"); load(deserialize, "sage_scene_deserialize");
            load(find, "sage_ecs_entity_find_by_guid"); load(body, "sage_ecs_physics_body_get");
            load(fixedStep, "sage_ecs_fixed_step"); load(simulationTick, "sage_ecs_simulation_tick");
            load(physicsDefault, "sage_phys_config_default"); load(physicsCreate, "sage_phys_world_create");
            load(physicsBind, "sage_phys_world_bind"); load(physicsDestroy, "sage_phys_world_destroy");
            load(backendName, "sage_phys_backend_name"); load(sleeping, "sage_phys_body_is_sleeping");
            load(poseHash, "sage_phys_world_pose_hash64"); load(velocity, "sage_phys_body_get_velocity");
            load(impulse, "sage_phys_body_apply_impulse");
            load(logCreate, "sage_replay_log_create"); load(logDestroy, "sage_replay_log_destroy");
            load(record, "sage_replay_log_record"); load(scrub, "sage_replay_log_scrub");
            load(firstTick, "sage_replay_log_first_tick"); load(lastTick, "sage_replay_log_last_tick");
            load(simSnapshot, "sage_sim_snapshot"); load(simOps, "sage_replay_ops_sim");
        } catch (...) { SDL_UnloadObject(handle); throw; }
    }
    ~Api() { SDL_UnloadObject(handle); }
    Api(const Api&) = delete;
    Api& operator=(const Api&) = delete;
    template<class T> T symbol(const char* name) {
        auto p = SDL_LoadFunction(handle, name);
        if (!p) throw std::runtime_error(std::string("SDK missing play symbol: ") + name);
        return reinterpret_cast<T>(p);
    }
    template<class T> void load(T& fn, const char* name) { fn = symbol<T>(name); }
};

namespace {
abi::Guid toAbi(Guid g) { return {g.lo, g.hi}; }

// One simulated copy of a scene. SAGE's replay log keeps the inputs and the
// periodic keyframes; this session wraps the engine's step so recorded pushes
// are applied at their tick both live and when the log re-simulates. Every
// input is neutral until the editor forwards game input (a later milestone),
// which is what lets advance() replay behind the head by stepping directly.
class Session final : public PlaySession {
    std::shared_ptr<Api> api_;
    ViewFactory views_;
    abi::SimState sim_{};
    abi::ReplayOps engineOps_{}, ops_{};
    abi::ReplayLog* log_ = nullptr;
    abi::Input neutral_{};
    uint32_t interval_ = 30, history_ = 0;
    uint64_t tick_ = 0, head_ = 0;
    double step_ = 0;
    std::vector<PlayEvent> events_; // sorted by tick

    static abi::Result snapshotThunk(void* user, const abi::Allocator* a, uint8_t** bytes, size_t* size) {
        auto* s = static_cast<Session*>(user);
        return s->engineOps_.snapshot(s->engineOps_.user, a, bytes, size);
    }
    static abi::Result restoreThunk(void* user, const uint8_t* bytes, size_t size) {
        auto* s = static_cast<Session*>(user);
        return s->engineOps_.restore(s->engineOps_.user, bytes, size);
    }
    static abi::Result stepThunk(void* user, const abi::Input* input) {
        auto* s = static_cast<Session*>(user);
        const uint64_t t = s->api_->simulationTick(s->sim_.world);
        auto it = std::lower_bound(s->events_.begin(), s->events_.end(), t, [](const PlayEvent& e, uint64_t v) { return e.tick < v; });
        for (; it != s->events_.end() && it->tick == t; ++it) {
            // push() checked the body; an entity removed since is simply skipped.
            if (const auto e = s->api_->find(s->sim_.world, toAbi(it->entity))) {
                const float v[3] = {it->impulse[0], it->impulse[1], it->impulse[2]};
                s->api_->impulse(s->sim_.physics, e, v);
            }
        }
        return s->engineOps_.step(s->engineOps_.user, input);
    }
    void release() {
        if (log_) api_->logDestroy(log_);
        if (sim_.physics) api_->physicsDestroy(sim_.physics);
        if (sim_.world) api_->worldDestroy(sim_.world);
        log_ = nullptr; sim_.physics = nullptr; sim_.world = nullptr;
    }
    abi::World* createWorld(uint32_t capacity) {
        auto config = api_->configDefault();
        config.maxEntities = capacity;
        auto w = api_->worldCreate(&config);
        if (!w) throw std::runtime_error("SAGE could not create a play world");
        return w;
    }
    // Snapshots, and so keyframe memory, scale with world capacity: size the
    // play world to the scene rather than to the editor's 65,536-entity limit.
    uint32_t capacityFor(const std::vector<uint8_t>& scene) {
        auto probe = createWorld(maxEntities);
        uint32_t count = 0;
        const auto r = api_->deserialize(scene.data(), scene.size(), probe, nullptr, &count);
        api_->worldDestroy(probe);
        if (r != 0) throw std::runtime_error("This scene cannot be played: not a readable SAGEBIN1 scene (" + describe(r) + ")");
        uint32_t capacity = minEntities;
        while (capacity < maxEntities && capacity < count + count / 2 + 16) capacity *= 2;
        return capacity;
    }
    abi::Entity entity(Guid g) const {
        const auto e = g.null() ? 0 : api_->find(sim_.world, toAbi(g));
        if (!e) throw std::runtime_error("Entity " + formatGuid(g) + " is not in the simulation");
        return e;
    }
    void synced(const char* action) const {
        if (api_->simulationTick(sim_.world) != tick_) throw std::runtime_error(std::string(action) + " left the simulation at an unexpected tick");
    }
public:
    Session(std::shared_ptr<Api> api, ViewFactory views, const std::vector<uint8_t>& scene, const PlayOptions& options)
        : api_(std::move(api)), views_(std::move(views)) {
        if (options.keyframeInterval == 0) throw std::runtime_error("The keyframe interval must be at least one tick");
        interval_ = options.keyframeInterval;
        try {
            sim_.world = createWorld(capacityFor(scene));
            const auto physics = api_->physicsDefault();
            sim_.physics = api_->physicsCreate(&physics);
            if (!sim_.physics) throw std::runtime_error("SAGE could not create a physics world");
            ok(api_->physicsBind(sim_.physics, sim_.world), "Bind physics");
            uint32_t count = 0;
            ok(api_->deserialize(scene.data(), scene.size(), sim_.world, sim_.physics, &count), "Load the scene into the simulation");
            step_ = api_->fixedStep(sim_.world);
            tick_ = head_ = api_->simulationTick(sim_.world);
            engineOps_ = api_->simOps(&sim_);
            ops_ = {snapshotThunk, restoreThunk, stepThunk, this};
            // Keep the history's keyframes inside the memory budget.
            uint8_t* bytes = nullptr;
            size_t size = 0;
            ok(api_->simSnapshot(&sim_, &heap, &bytes, &size), "Snapshot the simulation");
            std::free(bytes);
            const uint64_t keyframes = std::max<uint64_t>(2, options.keyframeBudget / std::max<size_t>(size, 1));
            const uint64_t fit = std::min<uint64_t>(keyframes * interval_, UINT32_MAX);
            history_ = uint32_t(std::clamp<uint64_t>(options.historyTicks, uint64_t(interval_) * 2, std::max<uint64_t>(fit, uint64_t(interval_) * 2)));
            log_ = api_->logCreate(&ops_, interval_, history_, nullptr);
            if (!log_) throw std::runtime_error("SAGE could not create a replay log");
            // The head is always recorded, so every tick in the recording is a scrub target.
            ok(api_->record(log_, head_, &neutral_), "Record the first tick");
        } catch (...) { release(); throw; }
    }
    ~Session() override { release(); }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    std::unique_ptr<SceneWorld> view() override { return views_(sim_.world); }
    uint64_t tick() const override { return tick_; }
    uint64_t firstTick() const override {
        // The oldest retained inputs may predate the oldest retained keyframe.
        const uint64_t first = api_->firstTick(log_);
        const uint64_t keyframe = (first + interval_ - 1) / interval_ * interval_;
        return std::min(std::max(first, keyframe), head_);
    }
    uint64_t headTick() const override { return head_; }
    double fixedStep() const override { return step_; }
    uint32_t historyTicks() const override { return history_; }
    uint32_t keyframeInterval() const override { return interval_; }
    void advance() override {
        if (tick_ < head_) {
            // Replay: the recorded input is neutral and recorded pushes reapply in the thunk.
            ok(stepThunk(this, &neutral_), "Replay tick");
            ++tick_;
        } else {
            ok(api_->record(log_, tick_, &neutral_), "Record tick");
            ok(stepThunk(this, &neutral_), "Simulate tick");
            head_ = ++tick_;
            ok(api_->record(log_, head_, &neutral_), "Record tick");
            const uint64_t first = firstTick();
            events_.erase(events_.begin(), std::lower_bound(events_.begin(), events_.end(), first,
                                                            [](const PlayEvent& e, uint64_t v) { return e.tick < v; }));
        }
        synced("Stepping");
    }
    void seek(uint64_t t) override {
        if (t == tick_) return;
        if (t < firstTick() || t > head_)
            throw std::runtime_error("Tick " + std::to_string(t) + " is outside the recording (" + std::to_string(firstTick()) + "–" + std::to_string(head_) + ")");
        ok(api_->scrub(log_, t), "Seek to tick " + std::to_string(t));
        tick_ = t;
        synced("Seeking");
    }
    uint64_t truncate() override {
        if (tick_ >= head_) return 0;
        const uint64_t dropped = head_ - tick_;
        // Re-recording the shown tick cuts the log there and recaptures its keyframe when due.
        ok(api_->record(log_, tick_, &neutral_), "Discard the recorded future");
        head_ = tick_;
        events_.erase(std::lower_bound(events_.begin(), events_.end(), tick_, [](const PlayEvent& e, uint64_t v) { return e.tick < v; }), events_.end());
        return dropped;
    }
    void push(Guid g, math::Vec3 impulse) override {
        const auto e = entity(g);
        for (float c : impulse) if (!std::isfinite(c)) throw std::runtime_error("The impulse must be finite");
        const auto* b = api_->body(sim_.world, e);
        float linear[3], angular[3];
        if (!b || (b->flags & (PhysicsBody::Static | PhysicsBody::Kinematic)) || !(b->mass > 0) || api_->velocity(sim_.physics, e, linear, angular) != 0)
            throw std::runtime_error("Only dynamic bodies (with mass, not static or kinematic) can be pushed");
        truncate();
        events_.push_back({tick_, g, impulse});
    }
    const std::vector<PlayEvent>& events() const override { return events_; }
    std::optional<BodyMotion> motion(Guid g) const override {
        const auto e = g.null() ? 0 : api_->find(sim_.world, toAbi(g));
        float linear[3], angular[3];
        if (!e || api_->velocity(sim_.physics, e, linear, angular) != 0) return std::nullopt;
        return BodyMotion{{linear[0], linear[1], linear[2]}, {angular[0], angular[1], angular[2]}, api_->sleeping(sim_.physics, e) == 1};
    }
    uint64_t stateHash() const override { return api_->poseHash(sim_.physics); }
    std::vector<uint8_t> snapshot() const override {
        uint8_t* bytes = nullptr;
        size_t size = 0;
        ok(api_->simSnapshot(&sim_, &heap, &bytes, &size), "Snapshot the simulation");
        std::vector<uint8_t> out(bytes, bytes + size);
        std::free(bytes);
        return out;
    }
    std::string physicsBackend() const override { auto n = api_->backendName(); return n ? n : "unknown"; }
};
}

std::shared_ptr<Api> load(const Sdk& sdk) { return std::make_shared<Api>(sdk); }
std::unique_ptr<PlaySession> start(std::shared_ptr<Api> api, ViewFactory views, const std::vector<uint8_t>& scene, const PlayOptions& options) {
    if (!api) throw std::runtime_error("This SDK cannot play scenes");
    return std::make_unique<Session>(std::move(api), std::move(views), scene, options);
}
}
