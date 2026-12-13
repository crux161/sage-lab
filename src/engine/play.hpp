// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/scene.hpp"
#include "input/game_input.hpp"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

// Play-in-editor vocabulary. A play session simulates a private copy of a
// scene at the engine's fixed tick and records every tick, so any recorded
// tick can be shown again exactly (deterministic replay) and simulation can
// continue from it. The scene being edited is never touched.
//
// tick() is the state on show. The recording spans [firstTick(), headTick()]:
// headTick() is the newest simulated state, and the ticks after tick() are the
// recorded future. advance() and seek() move through the recording without
// changing it; truncate() and push() discard the recorded future first.
namespace lab {
struct PlayScript { std::string source, module = "game", entry = "main"; };
struct ScriptGlobal { std::string name; int type = 0; double number = 0; std::string text; };
struct PlayOptions {
    std::optional<PlayScript> script;
    uint32_t keyframeInterval = 30;       // ticks between full snapshots; a seek re-simulates fewer than this
    uint32_t historyTicks = 60 * 60 * 10; // newest ticks kept (ten minutes at 60 Hz); older ones are forgotten
    size_t keyframeBudget = size_t(256) << 20; // snapshot bytes; history shrinks to fit large scenes
};
struct BodyMotion { math::Vec3 linear{}, angular{}; bool sleeping = false; };
// An impulse (N·s) applied to a body immediately before simulating `tick` -> `tick` + 1.
struct PlayEvent { uint64_t tick = 0; Guid entity; math::Vec3 impulse{}; };

class PlaySession {
public:
    virtual ~PlaySession() = default;
    virtual bool hasScript() const { return false; }
    virtual std::vector<ScriptGlobal> scriptGlobals() const { return {}; }
    virtual uint64_t scriptGeneration() const { return 0; }
    // A code change starts a new replay epoch at the shown tick: old snapshots
    // carry instruction pointers for the previous program and cannot cross it.
    virtual void reloadScript(const PlayScript&) { throw std::runtime_error("This session has no script VM"); }
    // A new read-only view of the simulated world, valid while the session lives.
    virtual std::unique_ptr<SceneWorld> view() = 0;
    virtual uint64_t tick() const = 0;
    virtual uint64_t firstTick() const = 0;   // earliest tick seek() reaches
    virtual uint64_t headTick() const = 0;
    virtual double fixedStep() const = 0;     // seconds per tick
    virtual uint32_t historyTicks() const = 0; // effective history; may be below the requested one
    virtual uint32_t keyframeInterval() const = 0;
    // One tick forward: new ticks consume this packet. Behind the head, live
    // input is ignored and the recorded packet is restored/replayed instead.
    virtual void advance(const GameInput &input = {}) = 0;
    // Input applied to the transition ending at tick(); restored by seek().
    virtual GameInput lastInput() const = 0;
    // Shows the recorded state at `tick` (firstTick() <= tick <= headTick()).
    virtual void seek(uint64_t tick) = 0;
    // Discards the recording after tick(), which becomes the head. Returns the ticks discarded.
    virtual uint64_t truncate() = 0;
    // Records an impulse for a dynamic body at tick(), after truncate(). Seeking replays it.
    virtual void push(Guid entity, math::Vec3 impulse) = 0;
    virtual const std::vector<PlayEvent>& events() const = 0; // pushes in the recording, oldest first
    virtual std::optional<BodyMotion> motion(Guid) const = 0;  // nullopt without a simulated body
    virtual uint64_t stateHash() const = 0;                     // physics pose hash of tick()
    // Complete simulation state of tick(). It carries runtime handles, so two
    // snapshots compare equal only within one session; compare stateHash() across sessions.
    virtual std::vector<uint8_t> snapshot() const = 0;
    virtual std::string physicsBackend() const = 0;
};
}
