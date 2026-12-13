// SPDX-License-Identifier: MPL-2.0
#include "sage_play.hpp"
#include "play_abi_v1.hpp"
#include "script_abi_v1.hpp"
#include "sdk_header.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace lab::sage_play {
namespace abi = sage_v1::play;
namespace scene = sage_v1::scene;
namespace {
constexpr uint32_t maxEntities = 65536, minEntities = 256;
std::string describe(abi::Result r) {
    switch (r) {
    case -1:
        return "invalid argument";
    case -2:
        return "limit reached";
    case -3:
        return "out of memory";
    case -4:
        return "stale entity";
    case -5:
        return "not found";
    case -6:
        return "world is busy";
    default:
        return "SAGE " + std::to_string(r);
    }
}
void ok(abi::Result r, const std::string &action) {
    if (r != 0)
        throw std::runtime_error(action + " failed (" + describe(r) + ")");
}
const abi::Allocator heap{[](size_t n, void *) { return std::malloc(n); },
                          [](void *p, size_t n, void *) { return std::realloc(p, n); },
                          [](void *p, void *) { std::free(p); }, nullptr};
} // namespace

class Api {
  public:
    SDL_SharedObject *handle = nullptr;
    Sdk sdk;
    scene::WorldConfig (*configDefault)() = nullptr;
    abi::World *(*worldCreate)(const scene::WorldConfig *) = nullptr;
    void (*worldDestroy)(abi::World *) = nullptr;
    abi::Result (*deserialize)(const uint8_t *, size_t, abi::World *, abi::PhysicsWorld *,
                               uint32_t *) = nullptr;
    abi::Entity (*find)(const abi::World *, abi::Guid) = nullptr;
    const scene::PhysicsBody *(*body)(const abi::World *, abi::Entity) = nullptr;
    float (*fixedStep)(const abi::World *) = nullptr;
    uint64_t (*simulationTick)(const abi::World *) = nullptr;
    abi::PhysicsConfig (*physicsDefault)() = nullptr;
    abi::PhysicsWorld *(*physicsCreate)(const abi::PhysicsConfig *) = nullptr;
    abi::Result (*physicsBind)(abi::PhysicsWorld *, abi::World *) = nullptr;
    abi::Result (*physicsDestroy)(abi::PhysicsWorld *) = nullptr;
    const char *(*backendName)() = nullptr;
    int32_t (*sleeping)(const abi::PhysicsWorld *, abi::Entity) = nullptr;
    uint64_t (*poseHash)(const abi::PhysicsWorld *) = nullptr;
    abi::Result (*velocity)(const abi::PhysicsWorld *, abi::Entity, float *, float *) = nullptr;
    abi::Result (*impulse)(abi::PhysicsWorld *, abi::Entity, const float *) = nullptr;
    abi::ReplayLog *(*logCreate)(const abi::ReplayOps *, uint32_t, uint32_t,
                                 const abi::Allocator *) = nullptr;
    void (*logDestroy)(abi::ReplayLog *) = nullptr;
    abi::Result (*record)(abi::ReplayLog *, uint64_t, const abi::Input *) = nullptr;
    abi::Result (*scrub)(abi::ReplayLog *, uint64_t) = nullptr;
    uint64_t (*firstTick)(const abi::ReplayLog *) = nullptr;
    uint64_t (*lastTick)(const abi::ReplayLog *) = nullptr;
    abi::ReplayOps (*simOps)(abi::SimState *) = nullptr;

    explicit Api(const Sdk &sdk) : sdk(sdk) {
        // Refuse before loading code if any frozen layout differs from the SDK's headers.
        for (const auto &d : scene::declarations)
            sdk_header::require(sdk.root / "include/sage" / d.header, d.begin, d.end, d.text, d.begin);
        for (const auto &d : abi::declarations) {
            const auto header = sdk.root / "include/sage" / d.header;
            if (!std::filesystem::exists(header))
                throw std::runtime_error("This SDK has no " + std::string(d.header) +
                                         " (deterministic replay arrived in SAGE S5)");
            sdk_header::require(header, d.begin, d.end, d.text, d.begin);
        }
        handle = SDL_LoadObject(sdk.engineLibrary.string().c_str());
        if (!handle)
            throw std::runtime_error("Cannot load " + sdk.engineLibrary.string() + ": " + SDL_GetError());
        try {
            if (symbol<uint32_t (*)()>("sage_sdk_abi_version")() != 1)
                throw std::runtime_error("Unsupported engine ABI");
            load(configDefault, "sage_ecs_config_default");
            load(worldCreate, "sage_ecs_world_create");
            load(worldDestroy, "sage_ecs_world_destroy");
            load(deserialize, "sage_scene_deserialize");
            load(find, "sage_ecs_entity_find_by_guid");
            load(body, "sage_ecs_physics_body_get");
            load(fixedStep, "sage_ecs_fixed_step");
            load(simulationTick, "sage_ecs_simulation_tick");
            load(physicsDefault, "sage_phys_config_default");
            load(physicsCreate, "sage_phys_world_create");
            load(physicsBind, "sage_phys_world_bind");
            load(physicsDestroy, "sage_phys_world_destroy");
            load(backendName, "sage_phys_backend_name");
            load(sleeping, "sage_phys_body_is_sleeping");
            load(poseHash, "sage_phys_world_pose_hash64");
            load(velocity, "sage_phys_body_get_velocity");
            load(impulse, "sage_phys_body_apply_impulse");
            load(logCreate, "sage_replay_log_create");
            load(logDestroy, "sage_replay_log_destroy");
            load(record, "sage_replay_log_record");
            load(scrub, "sage_replay_log_scrub");
            load(firstTick, "sage_replay_log_first_tick");
            load(lastTick, "sage_replay_log_last_tick");
            load(simOps, "sage_replay_ops_sim");
        } catch (...) {
            SDL_UnloadObject(handle);
            throw;
        }
    }
    ~Api() { SDL_UnloadObject(handle); }
    Api(const Api &) = delete;
    Api &operator=(const Api &) = delete;
    template <class T> T symbol(const char *name) {
        auto p = SDL_LoadFunction(handle, name);
        if (!p)
            throw std::runtime_error(std::string("SDK missing play symbol: ") + name);
        return reinterpret_cast<T>(p);
    }
    template <class T> void load(T &fn, const char *name) { fn = symbol<T>(name); }
};

namespace {
namespace script = sage_v1::script;
struct ScriptApi {
    void *(*create)(const script::Config *, const abi::Allocator *);
    void (*destroy)(void *);
    int32_t (*native)(void *, const char *, script::Native, void *);
    int32_t (*load)(void *, const char *, const char *);
    uint32_t (*spawn)(void *, const char *);
    void (*tick)(void *, float);
    uint32_t (*count)(const void *);
    int32_t (*global)(const void *, uint32_t, const char **, script::Value *);
    int32_t (*setNumber)(void *, const char *, double);
    int32_t (*setText)(void *, const char *, const char *);
    const char *(*error)(const void *);
    explicit ScriptApi(Api &a) {
        for (const auto &d : script::declarations)
            sdk_header::require(a.sdk.root / "include/sage" / d.header, d.begin, d.end, d.text, d.begin);
#define LOAD(member, name) member = a.symbol<decltype(member)>(name)
        LOAD(create, "sage_script_vm_create");
        LOAD(destroy, "sage_script_vm_destroy");
        LOAD(native, "sage_script_register_native");
        LOAD(load, "sage_script_load_source");
        LOAD(spawn, "sage_script_spawn_fiber");
        LOAD(tick, "sage_script_tick");
        LOAD(count, "sage_script_global_count");
        LOAD(global, "sage_script_global_at");
        LOAD(setNumber, "sage_script_set_global_num");
        LOAD(setText, "sage_script_set_global_str");
        LOAD(error, "sage_script_last_error");
#undef LOAD
    }
};
} // namespace

namespace {
abi::Guid toAbi(Guid g) { return {g.lo, g.hi}; }

abi::Input toAbiInput(const GameInput &input) {
    auto in = canonicalInput(input);
    abi::Input out;
    std::memset(&out, 0, sizeof(out));
    static_assert(inputIndex(GameMouse::Count) == abi::MouseButtonCount);
    static_assert(inputIndex(GameKey::Count) == abi::KeyCount &&
                  inputIndex(GameButton::Count) == abi::GamepadButtonCount &&
                  inputIndex(GameAxis::Count) == abi::GamepadAxisCount);
    std::copy(in.keys.begin(), in.keys.end(), out.keyDown);
    std::copy(in.keyPressed.begin(), in.keyPressed.end(), out.keyPressed);
    std::copy(in.keyReleased.begin(), in.keyReleased.end(), out.keyReleased);
    std::copy(in.mouse.begin(), in.mouse.end(), out.mouseDown);
    std::copy(in.mousePressed.begin(), in.mousePressed.end(), out.mousePressed);
    std::copy(in.mouseReleased.begin(), in.mouseReleased.end(), out.mouseReleased);
    out.mouseX = in.mouseX;
    out.mouseY = in.mouseY;
    out.mouseDx = in.mouseDx;
    out.mouseDy = in.mouseDy;
    out.gamepadConnected = in.gamepadConnected;
    std::copy(in.buttons.begin(), in.buttons.end(), out.gamepadDown);
    std::copy(in.buttonPressed.begin(), in.buttonPressed.end(), out.gamepadPressed);
    std::copy(in.buttonReleased.begin(), in.buttonReleased.end(), out.gamepadReleased);
    std::copy(in.axes.begin(), in.axes.end(), out.gamepadAxes);
    return out;
}
GameInput fromAbiInput(const abi::Input &in) {
    GameInput out;
    std::copy(std::begin(in.keyDown), std::end(in.keyDown), out.keys.begin());
    std::copy(std::begin(in.keyPressed), std::end(in.keyPressed), out.keyPressed.begin());
    std::copy(std::begin(in.keyReleased), std::end(in.keyReleased), out.keyReleased.begin());
    std::copy(std::begin(in.mouseDown), std::end(in.mouseDown), out.mouse.begin());
    std::copy(std::begin(in.mousePressed), std::end(in.mousePressed), out.mousePressed.begin());
    std::copy(std::begin(in.mouseReleased), std::end(in.mouseReleased), out.mouseReleased.begin());
    out.mouseX = in.mouseX;
    out.mouseY = in.mouseY;
    out.mouseDx = in.mouseDx;
    out.mouseDy = in.mouseDy;
    out.gamepadConnected = in.gamepadConnected != 0;
    std::copy(std::begin(in.gamepadDown), std::end(in.gamepadDown), out.buttons.begin());
    std::copy(std::begin(in.gamepadPressed), std::end(in.gamepadPressed), out.buttonPressed.begin());
    std::copy(std::begin(in.gamepadReleased), std::end(in.gamepadReleased), out.buttonReleased.begin());
    std::copy(std::begin(in.gamepadAxes), std::end(in.gamepadAxes), out.axes.begin());
    return out;
}
// SAGE stores the per-tick input alongside keyframes. Both seek and forward
// playback behind the head restore/re-simulate that log, never live devices.
class Session final : public PlaySession {
    std::shared_ptr<Api> api_;
    ViewFactory views_;
    abi::SimState sim_{};
    abi::ReplayOps engineOps_{}, ops_{};
    abi::ReplayLog *log_ = nullptr;
    abi::Input neutral_{};
    uint32_t interval_ = 30, history_ = 0;
    uint64_t tick_ = 0, head_ = 0;
    double step_ = 0;
    std::unique_ptr<ScriptApi> scriptApi_;
    uint64_t scriptGeneration_ = 0, epochStart_ = 0;
    bool scriptTick_ = false;
    std::string scriptNativeError_;
    std::vector<PlayEvent> events_; // sorted by tick

    // S5's composite snapshot omits current_input. Keep the last applied
    // packet in this adapter's private keyframe envelope as well as in the log.
    static abi::Result snapshotThunk(void *user, const abi::Allocator *allocator, uint8_t **bytes,
                                     size_t *size) {
        auto *s = static_cast<Session *>(user);
        const auto &a = allocator ? *allocator : heap;
        uint8_t *engine = nullptr;
        size_t length = 0;
        auto result = s->engineOps_.snapshot(s->engineOps_.user, &a, &engine, &length);
        if (result)
            return result;
        auto combined = static_cast<uint8_t *>(a.alloc(length + sizeof(abi::Input), a.user));
        if (!combined) {
            a.free(engine, a.user);
            return -3;
        }
        std::memcpy(combined, engine, length);
        std::memcpy(combined + length, &s->sim_.currentInput, sizeof(abi::Input));
        a.free(engine, a.user);
        *bytes = combined;
        *size = length + sizeof(abi::Input);
        return 0;
    }
    static abi::Result restoreThunk(void *user, const uint8_t *bytes, size_t size) {
        auto *s = static_cast<Session *>(user);
        if (size < sizeof(abi::Input))
            return -1;
        abi::Input input{};
        std::memcpy(&input, bytes + size - sizeof(input), sizeof(input));
        try {
            input = toAbiInput(fromAbiInput(input));
        } catch (...) {
            return -1;
        }
        auto result = s->engineOps_.restore(s->engineOps_.user, bytes, size - sizeof(input));
        if (!result)
            s->sim_.currentInput = input;
        return result;
    }
    static abi::Result stepUnchecked(void *user, const abi::Input *input) {
        auto *s = static_cast<Session *>(user);
        const uint64_t t = s->api_->simulationTick(s->sim_.world);
        auto it = std::lower_bound(s->events_.begin(), s->events_.end(), t,
                                   [](const PlayEvent &e, uint64_t v) { return e.tick < v; });
        for (; it != s->events_.end() && it->tick == t; ++it) {
            // push() checked the body; an entity removed since is simply skipped.
            if (const auto e = s->api_->find(s->sim_.world, toAbi(it->entity))) {
                const float v[3] = {it->impulse[0], it->impulse[1], it->impulse[2]};
                s->api_->impulse(s->sim_.physics, e, v);
            }
        }
        if (s->sim_.script) {
            s->sim_.currentInput = *input;
            s->scriptNativeError_.clear();
            s->scriptTick_ = true;
            s->scriptApi_->tick(s->sim_.script, float(s->step_));
            s->scriptTick_ = false;
            if (!s->scriptNativeError_.empty() ||
                (s->scriptApi_->error(s->sim_.script) && *s->scriptApi_->error(s->sim_.script)))
                return -1;
        }
        return s->engineOps_.step(s->engineOps_.user, input);
    }
    static abi::Result stepThunk(void *user, const abi::Input *input) {
        auto *s = static_cast<Session *>(user);
        if (!s->sim_.script)
            return stepUnchecked(user, input);
        uint8_t *bytes = nullptr;
        size_t size = 0;
        auto result = snapshotThunk(user, &heap, &bytes, &size);
        if (result)
            return result;
        try {
            result = stepUnchecked(user, input);
        } catch (...) {
            result = -3;
        }
        if (result) {
            auto restored = restoreThunk(user, bytes, size);
            if (restored)
                result = restored;
        }
        std::free(bytes);
        return result;
    }
    void release() {
        if (log_)
            api_->logDestroy(log_);
        if (sim_.script && scriptApi_)
            scriptApi_->destroy(sim_.script);
        sim_.script = nullptr;
        if (sim_.physics)
            api_->physicsDestroy(sim_.physics);
        if (sim_.world)
            api_->worldDestroy(sim_.world);
        log_ = nullptr;
        sim_.physics = nullptr;
        sim_.world = nullptr;
    }
    abi::World *createWorld(uint32_t capacity) {
        auto config = api_->configDefault();
        config.maxEntities = capacity;
        auto w = api_->worldCreate(&config);
        if (!w)
            throw std::runtime_error("SAGE could not create a play world");
        return w;
    }
    // Snapshots, and so keyframe memory, scale with world capacity: size the
    // play world to the scene rather than to the editor's 65,536-entity limit.
    uint32_t capacityFor(const std::vector<uint8_t> &scene) {
        auto probe = createWorld(maxEntities);
        uint32_t count = 0;
        const auto r = api_->deserialize(scene.data(), scene.size(), probe, nullptr, &count);
        api_->worldDestroy(probe);
        if (r != 0)
            throw std::runtime_error("This scene cannot be played: not a readable SAGEBIN1 scene (" +
                                     describe(r) + ")");
        uint32_t capacity = minEntities;
        while (capacity < maxEntities && capacity < count + count / 2 + 16)
            capacity *= 2;
        return capacity;
    }
    abi::Entity entity(Guid g) const {
        const auto e = g.null() ? 0 : api_->find(sim_.world, toAbi(g));
        if (!e)
            throw std::runtime_error("Entity " + formatGuid(g) + " is not in the simulation");
        return e;
    }
    void synced(const char *action) const {
        if (api_->simulationTick(sim_.world) != tick_)
            throw std::runtime_error(std::string(action) + " left the simulation at an unexpected tick");
    }
    static script::Value nativeTick(void *, uint32_t, const script::Value *, void *raw) {
        script::Value value{};
        value.type = 1;
        value.number = double(
            static_cast<Session *>(raw)->api_->simulationTick(static_cast<Session *>(raw)->sim_.world));
        return value;
    }
    static script::Value nativePush(void *, uint32_t argc, const script::Value *args, void *raw) {
        auto &s = *static_cast<Session *>(raw);
        script::Value value{};
        try {
            if (!s.scriptTick_)
                throw std::runtime_error("push() is only available inside a running script fiber");
            if (argc != 4 || args[0].type != 2)
                throw std::runtime_error("push(guid, x, y, z) requires a GUID string and three numbers");
            auto g = parseGuid(args[0].text);
            if (!g)
                throw std::runtime_error("push(): malformed GUID");
            float v[3];
            for (int i = 0; i < 3; ++i) {
                if (args[i + 1].type != 1 || !std::isfinite(args[i + 1].number))
                    throw std::runtime_error("push(): non-finite impulse");
                v[i] = float(args[i + 1].number);
                if (!std::isfinite(v[i]))
                    throw std::runtime_error("push(): impulse out of range");
            }
            ok(s.api_->impulse(s.sim_.physics, s.entity(*g), v), "Script push");
            value.type = 1;
            value.number = 1;
        } catch (const std::exception &e) {
            s.scriptNativeError_ = e.what();
        }
        return value;
    }
    enum class InputRead {
        KeyDown,
        KeyPressed,
        KeyReleased,
        MouseDown,
        MousePressed,
        MouseReleased,
        MouseX,
        MouseY,
        MouseDx,
        MouseDy,
        PadDown,
        PadPressed,
        PadReleased,
        Axis,
        Connected
    };
    template <InputRead read>
    static script::Value nativeInput(void *, uint32_t argc, const script::Value *args, void *raw) {
        auto &s = *static_cast<Session *>(raw);
        script::Value value{};
        value.type = 1;
        try {
            if (!s.scriptTick_)
                throw std::runtime_error("Input reads are only available inside a running script fiber");
            auto in = fromAbiInput(s.sim_.currentInput);
            constexpr bool named = read == InputRead::KeyDown || read == InputRead::KeyPressed ||
                                   read == InputRead::KeyReleased || read == InputRead::MouseDown ||
                                   read == InputRead::MousePressed || read == InputRead::MouseReleased ||
                                   read == InputRead::PadDown || read == InputRead::PadPressed ||
                                   read == InputRead::PadReleased || read == InputRead::Axis;
            if constexpr (named) {
                if (argc != 1 || args[0].type != 2)
                    throw std::runtime_error("Input control name must be one string");
                if constexpr (read == InputRead::KeyDown || read == InputRead::KeyPressed ||
                              read == InputRead::KeyReleased) {
                    auto key = gameKey(args[0].text);
                    if (key == GameKey::Unknown)
                        throw std::runtime_error("Unknown game key");
                    auto i = inputIndex(key);
                    value.number = read == InputRead::KeyDown      ? in.keys[i]
                                   : read == InputRead::KeyPressed ? in.keyPressed[i]
                                                                   : in.keyReleased[i];
                } else if constexpr (read == InputRead::MouseDown || read == InputRead::MousePressed ||
                                     read == InputRead::MouseReleased) {
                    auto i = gameMouse(args[0].text);
                    if (i < 0)
                        throw std::runtime_error("Unknown mouse button");
                    value.number = read == InputRead::MouseDown      ? in.mouse[i]
                                   : read == InputRead::MousePressed ? in.mousePressed[i]
                                                                     : in.mouseReleased[i];
                } else if constexpr (read == InputRead::Axis) {
                    auto i = gameAxis(args[0].text);
                    if (i < 0)
                        throw std::runtime_error("Unknown gamepad axis");
                    value.number = in.axes[i];
                } else {
                    auto i = gameButton(args[0].text);
                    if (i < 0)
                        throw std::runtime_error("Unknown gamepad button");
                    value.number = read == InputRead::PadDown      ? in.buttons[i]
                                   : read == InputRead::PadPressed ? in.buttonPressed[i]
                                                                   : in.buttonReleased[i];
                }
            } else {
                if (argc != 0)
                    throw std::runtime_error("This input read takes no arguments");
                value.number = read == InputRead::MouseX    ? in.mouseX
                               : read == InputRead::MouseY  ? in.mouseY
                               : read == InputRead::MouseDx ? in.mouseDx
                               : read == InputRead::MouseDy ? in.mouseDy
                                                            : in.gamepadConnected;
            }
        } catch (const std::exception &e) {
            s.scriptNativeError_ = e.what();
        }
        return value;
    }
    void *compileScript(const PlayScript &source, bool preserve) {
        if (source.source.size() > 1024 * 1024 || source.source.find('\0') != std::string::npos)
            throw std::runtime_error("Script source must be text up to 1 MiB");
        if (!scriptApi_)
            scriptApi_ = std::make_unique<ScriptApi>(*api_);
        script::Config config{4096, 16};
        auto vm = scriptApi_->create(&config, &heap);
        if (!vm)
            throw std::runtime_error("Cannot create script VM");
        try {
            ok(scriptApi_->native(vm, "tick", nativeTick, this), "Register tick");
            ok(scriptApi_->native(vm, "push", nativePush, this), "Register push");
            ok(scriptApi_->native(vm, "key_down", nativeInput<InputRead::KeyDown>, this),
               "Register key_down");
            ok(scriptApi_->native(vm, "key_pressed", nativeInput<InputRead::KeyPressed>, this),
               "Register key_pressed");
            ok(scriptApi_->native(vm, "key_released", nativeInput<InputRead::KeyReleased>, this),
               "Register key_released");
            ok(scriptApi_->native(vm, "mouse_down", nativeInput<InputRead::MouseDown>, this),
               "Register mouse_down");
            ok(scriptApi_->native(vm, "mouse_pressed", nativeInput<InputRead::MousePressed>, this),
               "Register mouse_pressed");
            ok(scriptApi_->native(vm, "mouse_released", nativeInput<InputRead::MouseReleased>, this),
               "Register mouse_released");
            ok(scriptApi_->native(vm, "mouse_x", nativeInput<InputRead::MouseX>, this), "Register mouse_x");
            ok(scriptApi_->native(vm, "mouse_y", nativeInput<InputRead::MouseY>, this), "Register mouse_y");
            ok(scriptApi_->native(vm, "mouse_dx", nativeInput<InputRead::MouseDx>, this),
               "Register mouse_dx");
            ok(scriptApi_->native(vm, "mouse_dy", nativeInput<InputRead::MouseDy>, this),
               "Register mouse_dy");
            ok(scriptApi_->native(vm, "gamepad_down", nativeInput<InputRead::PadDown>, this),
               "Register gamepad_down");
            ok(scriptApi_->native(vm, "gamepad_pressed", nativeInput<InputRead::PadPressed>, this),
               "Register gamepad_pressed");
            ok(scriptApi_->native(vm, "gamepad_released", nativeInput<InputRead::PadReleased>, this),
               "Register gamepad_released");
            ok(scriptApi_->native(vm, "gamepad_axis", nativeInput<InputRead::Axis>, this),
               "Register gamepad_axis");
            ok(scriptApi_->native(vm, "gamepad_connected", nativeInput<InputRead::Connected>, this),
               "Register gamepad_connected");
            scriptNativeError_.clear();
            if (scriptApi_->load(vm, source.module.c_str(), source.source.c_str()) != 0 ||
                *scriptApi_->error(vm) || !scriptNativeError_.empty())
                throw std::runtime_error("Script: " + (!scriptNativeError_.empty()
                                                           ? scriptNativeError_
                                                           : std::string(scriptApi_->error(vm))));
            if (preserve) {
                auto old = scriptGlobals();
                // Existing names keep state; newly introduced globals retain their defaults.
                for (uint32_t i = 0; i < scriptApi_->count(vm); ++i) {
                    const char *name = nullptr;
                    script::Value v{};
                    ok(scriptApi_->global(vm, i, &name, &v), "Read script global");
                    for (auto &g : old)
                        if (g.name == name && g.type == v.type) {
                            if (g.type == 1)
                                ok(scriptApi_->setNumber(vm, name, g.number), "Restore global");
                            else if (g.type == 2)
                                ok(scriptApi_->setText(vm, name, g.text.c_str()), "Restore global");
                            break;
                        }
                }
            }
            if (source.entry.empty() || !scriptApi_->spawn(vm, source.entry.c_str()))
                throw std::runtime_error("Script entry function not found: " + source.entry);
        } catch (...) {
            scriptApi_->destroy(vm);
            throw;
        }
        return vm;
    }

  public:
    Session(std::shared_ptr<Api> api, ViewFactory views, const std::vector<uint8_t> &scene,
            const PlayOptions &options)
        : api_(std::move(api)), views_(std::move(views)) {
        if (options.keyframeInterval == 0)
            throw std::runtime_error("The keyframe interval must be at least one tick");
        interval_ = options.keyframeInterval;
        try {
            sim_.world = createWorld(capacityFor(scene));
            const auto physics = api_->physicsDefault();
            sim_.physics = api_->physicsCreate(&physics);
            if (!sim_.physics)
                throw std::runtime_error("SAGE could not create a physics world");
            ok(api_->physicsBind(sim_.physics, sim_.world), "Bind physics");
            uint32_t count = 0;
            ok(api_->deserialize(scene.data(), scene.size(), sim_.world, sim_.physics, &count),
               "Load the scene into the simulation");
            step_ = api_->fixedStep(sim_.world);
            tick_ = head_ = api_->simulationTick(sim_.world);
            if (options.script) {
                sim_.script = compileScript(*options.script, false);
                scriptGeneration_ = 1;
            }
            epochStart_ = tick_;
            engineOps_ = api_->simOps(&sim_);
            ops_ = {snapshotThunk, restoreThunk, stepThunk, this};
            // Keep the history's keyframes inside the memory budget.
            uint8_t *bytes = nullptr;
            size_t size = 0;
            ok(snapshotThunk(this, &heap, &bytes, &size), "Snapshot the simulation");
            std::free(bytes);
            const uint64_t keyframes =
                std::max<uint64_t>(2, options.keyframeBudget / std::max<size_t>(size, 1));
            const uint64_t fit = std::min<uint64_t>(keyframes * interval_, UINT32_MAX);
            history_ = uint32_t(std::clamp<uint64_t>(options.historyTicks, uint64_t(interval_) * 2,
                                                     std::max<uint64_t>(fit, uint64_t(interval_) * 2)));
            log_ = api_->logCreate(&ops_, interval_, history_, nullptr);
            if (!log_)
                throw std::runtime_error("SAGE could not create a replay log");
            // The head is always recorded, so every tick in the recording is a scrub target.
            ok(api_->record(log_, head_ - epochStart_, &neutral_), "Record the first tick");
        } catch (...) {
            release();
            throw;
        }
    }
    ~Session() override { release(); }
    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;

    std::unique_ptr<SceneWorld> view() override { return views_(sim_.world); }
    uint64_t tick() const override { return tick_; }
    uint64_t firstTick() const override {
        // The oldest retained inputs may predate the oldest retained keyframe.
        const uint64_t first = api_->firstTick(log_) + epochStart_;
        if (first <= epochStart_)
            return epochStart_;
        const uint64_t keyframe = (first - epochStart_ + interval_ - 1) / interval_ * interval_ + epochStart_;
        return std::min(std::max(first, keyframe), head_);
    }
    uint64_t headTick() const override { return head_; }
    double fixedStep() const override { return step_; }
    uint32_t historyTicks() const override { return history_; }
    uint32_t keyframeInterval() const override { return interval_; }
    GameInput lastInput() const override { return fromAbiInput(sim_.currentInput); }
    void advance(const GameInput &input = {}) override {
        if (tick_ < head_) {
            seek(tick_ + 1);
        } else {
            auto recorded = toAbiInput(input);
            ok(api_->record(log_, tick_ - epochStart_, &recorded), "Record tick");
            ok(stepThunk(this, &recorded), "Simulate tick");
            head_ = ++tick_;
            ok(api_->record(log_, head_ - epochStart_, &neutral_), "Record tick");
            const uint64_t first = firstTick();
            events_.erase(events_.begin(),
                          std::lower_bound(events_.begin(), events_.end(), first,
                                           [](const PlayEvent &e, uint64_t v) { return e.tick < v; }));
        }
        synced("Stepping");
    }
    void seek(uint64_t t) override {
        if (t == tick_)
            return;
        if (t < firstTick() || t > head_)
            throw std::runtime_error("Tick " + std::to_string(t) + " is outside the recording (" +
                                     std::to_string(firstTick()) + "–" + std::to_string(head_) + ")");
        ok(api_->scrub(log_, t - epochStart_), "Seek to tick " + std::to_string(t));
        tick_ = t;
        synced("Seeking");
    }
    uint64_t truncate() override {
        if (tick_ >= head_)
            return 0;
        const uint64_t dropped = head_ - tick_;
        // Re-recording the shown tick cuts the log there and recaptures its keyframe when due.
        ok(api_->record(log_, tick_ - epochStart_, &neutral_), "Discard the recorded future");
        head_ = tick_;
        events_.erase(std::lower_bound(events_.begin(), events_.end(), tick_,
                                       [](const PlayEvent &e, uint64_t v) { return e.tick < v; }),
                      events_.end());
        return dropped;
    }
    void push(Guid g, math::Vec3 impulse) override {
        const auto e = entity(g);
        for (float c : impulse)
            if (!std::isfinite(c))
                throw std::runtime_error("The impulse must be finite");
        const auto *b = api_->body(sim_.world, e);
        float linear[3], angular[3];
        if (!b || (b->flags & (PhysicsBody::Static | PhysicsBody::Kinematic)) || !(b->mass > 0) ||
            api_->velocity(sim_.physics, e, linear, angular) != 0)
            throw std::runtime_error(
                "Only dynamic bodies (with mass, not static or kinematic) can be pushed");
        truncate();
        events_.push_back({tick_, g, impulse});
    }
    const std::vector<PlayEvent> &events() const override { return events_; }
    std::optional<BodyMotion> motion(Guid g) const override {
        const auto e = g.null() ? 0 : api_->find(sim_.world, toAbi(g));
        float linear[3], angular[3];
        if (!e || api_->velocity(sim_.physics, e, linear, angular) != 0)
            return std::nullopt;
        return BodyMotion{{linear[0], linear[1], linear[2]},
                          {angular[0], angular[1], angular[2]},
                          api_->sleeping(sim_.physics, e) == 1};
    }
    uint64_t stateHash() const override { return api_->poseHash(sim_.physics); }
    std::vector<uint8_t> snapshot() const override {
        uint8_t *bytes = nullptr;
        size_t size = 0;
        ok(snapshotThunk(const_cast<Session *>(this), &heap, &bytes, &size), "Snapshot the simulation");
        std::unique_ptr<void, decltype(&std::free)> owner(bytes, &std::free);
        return {bytes, bytes + size};
    }
    bool hasScript() const override { return sim_.script != nullptr; }
    uint64_t scriptGeneration() const override { return scriptGeneration_; }
    std::vector<ScriptGlobal> scriptGlobals() const override {
        std::vector<ScriptGlobal> result;
        if (!sim_.script)
            return result;
        for (uint32_t i = 0; i < scriptApi_->count(sim_.script); ++i) {
            const char *name = nullptr;
            script::Value v{};
            ok(scriptApi_->global(sim_.script, i, &name, &v), "Read script global");
            result.push_back({name ? name : "", v.type, v.number, v.type == 2 ? v.text : ""});
        }
        return result;
    }
    void reloadScript(const PlayScript &source) override {
        auto candidate = compileScript(source, true);
        auto previous = sim_.script;
        sim_.script = candidate;
        auto next = api_->logCreate(&ops_, interval_, history_, nullptr);
        try {
            if (!next)
                throw std::runtime_error("Cannot create replay epoch");
            ok(api_->record(next, 0, &neutral_), "Record script reload epoch");
        } catch (...) {
            if (next)
                api_->logDestroy(next);
            sim_.script = previous;
            scriptApi_->destroy(candidate);
            throw;
        }
        api_->logDestroy(log_);
        log_ = next;
        if (previous)
            scriptApi_->destroy(previous);
        head_ = epochStart_ = tick_;
        ++scriptGeneration_;
        events_.erase(
            std::remove_if(events_.begin(), events_.end(), [&](auto &e) { return e.tick != tick_; }),
            events_.end());
    }
    std::string physicsBackend() const override {
        auto n = api_->backendName();
        return n ? n : "unknown";
    }
};
} // namespace

std::shared_ptr<Api> load(const Sdk &sdk) { return std::make_shared<Api>(sdk); }
std::unique_ptr<PlaySession> start(std::shared_ptr<Api> api, ViewFactory views,
                                   const std::vector<uint8_t> &scene, const PlayOptions &options) {
    if (!api)
        throw std::runtime_error("This SDK cannot play scenes");
    return std::make_unique<Session>(std::move(api), std::move(views), scene, options);
}
} // namespace lab::sage_play
