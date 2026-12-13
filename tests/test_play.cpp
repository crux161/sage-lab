// SPDX-License-Identifier: MPL-2.0
// Play-in-editor regressions. Without arguments the play controller and the
// read-only scene document run against a scripted session. With an SDK zip
// they also run against the real engine: SAGE's deterministic replay must
// reproduce every recorded tick bit for bit, including recorded pushes, and
// resuming from a chosen tick must simulate the same future a fresh run does.
#include "backends/sage/sage_scene.hpp"
#include "engine/play.hpp"
#include "engine/registry.hpp"
#include "project/journal.hpp"
#include "project/play_controller.hpp"
#include "project/scene_document.hpp"
#include "fake_world.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace lab;
using lab::testing::FakeWorld;
#define CHECK(x) do { if (!(x)) throw std::runtime_error("Failed line " + std::to_string(__LINE__) + ": " #x); } while (0)
template <class F> void rejects(F fn, int line = __builtin_LINE()) {
    bool rejected = false;
    try { fn(); } catch (const std::exception&) { rejected = true; }
    if (!rejected) throw std::runtime_error("Not rejected at line " + std::to_string(line));
}
namespace {
Guid id(uint64_t n) { return {n, 0x9a7e000000000000ull + n}; }
bool near(float a, float b, float e = 1e-3f) { return std::fabs(a - b) <= e; }

// A scripted session: one body moving along x, whose velocity pushes change.
// It keeps every state, so it is the reference the controller is checked against.
class ScriptedSession final : public PlaySession {
    struct State {
        double x = 0, v = 0;
        GameInput input;
    };
    std::vector<State> states_{State{}};
    std::vector<PlayEvent> events_;
    uint64_t tick_ = 0;
public:
    int failAfter = -1; // advance() throws once this many have succeeded
    std::unique_ptr<SceneWorld> view() override { return std::make_unique<FakeWorld>(); }
    uint64_t tick() const override { return tick_; }
    uint64_t firstTick() const override { return 0; }
    uint64_t headTick() const override { return states_.size() - 1; }
    double fixedStep() const override { return 1.0 / 60; }
    uint32_t historyTicks() const override { return 36000; }
    uint32_t keyframeInterval() const override { return 30; }
    GameInput lastInput() const override { return states_[tick_].input; }
    void advance(const GameInput &input = {}) override {
        if (failAfter == 0) throw std::runtime_error("Injected failure");
        if (failAfter > 0) --failAfter;
        if (tick_ < headTick()) { ++tick_; return; }
        State next = states_.back();
        next.input = input;
        for (const auto& e : events_) if (e.tick == tick_) next.v += e.impulse[0];
        next.x += next.v;
        states_.push_back(next);
        ++tick_;
    }
    void seek(uint64_t t) override { if (t > headTick()) throw std::runtime_error("Outside the recording"); tick_ = t; }
    uint64_t truncate() override {
        const uint64_t dropped = headTick() - tick_;
        states_.resize(tick_ + 1);
        while (!events_.empty() && events_.back().tick >= tick_) events_.pop_back();
        return dropped;
    }
    void push(Guid g, math::Vec3 impulse) override { truncate(); events_.push_back({tick_, g, impulse}); }
    const std::vector<PlayEvent>& events() const override { return events_; }
    std::optional<BodyMotion> motion(Guid) const override { return BodyMotion{{float(states_[tick_].v), 0, 0}, {}, false}; }
    uint64_t stateHash() const override { return uint64_t(states_[tick_].x * 1000); }
    std::vector<uint8_t> snapshot() const override { return {}; }
    std::string physicsBackend() const override { return "scripted"; }
    double x() const { return states_[tick_].x; }
};

void readOnlyDocument() {
    auto world = std::make_unique<FakeWorld>();
    EntityState s; s.guid = id(1); s.label = "Crate";
    world->restore(s);
    SceneDocument doc(std::move(world), "asset", "Scene", "/nonexistent/scene.scene");
    doc.select(id(1));
    doc.setReadOnly(true);
    const auto revision = doc.revision();
    rejects([&] { doc.execute(renameCommand(id(1), "Crate", "Box")); });
    rejects([&] { doc.record(renameCommand(id(1), "Crate", "Box")); });
    rejects([&] { doc.preview(id(1), Transform{}); });
    rejects([&] { doc.previewComponent(id(1), "Test", std::vector<uint8_t>{1}); });
    rejects([&] { doc.undo(); });
    rejects([&] { doc.redo(); });
    rejects([&] { doc.save(); });
    CHECK(doc.world().label(id(1)) == "Crate" && !doc.dirty() && doc.revision() == revision);
    doc.simulated();
    CHECK(doc.revision() == revision + 1);
    // Selection still works: playing scenes are inspected.
    doc.select({});
    CHECK(doc.selection().null());
    doc.select(id(1));
    CHECK(doc.selection() == id(1));
}

void controller() {
    auto edited = std::make_unique<FakeWorld>();
    EntityState s; s.guid = id(7); s.label = "Ball";
    edited->restore(s);
    SceneDocument doc(std::move(edited), "asset", "Scene", "/nonexistent/scene.scene");
    doc.select(id(7));
    auto session = std::make_unique<ScriptedSession>();
    auto* script = session.get();
    PlayController play(std::move(session), doc);
    CHECK(play.document().readOnly() && play.document().name() == "Scene" && play.document().selection().null());
    CHECK(!play.running() && play.update(1.0) == 0);

    // Wall-clock playback at the fixed tick, carrying the remainder.
    const double step = 1.0 / 60;
    play.play();
    const auto revision = play.document().revision();
    CHECK(play.update(step * 0.5) == 0);
    CHECK(play.update(step * 0.75) == 1);   // 1.25 ticks: one now, a quarter carried
    CHECK(play.update(step * 0.75) == 1);   // the carry completes the next
    CHECK(script->tick() == 2 && play.document().revision() > revision);
    CHECK(play.update(step * 0.75) == 0 && play.update(step * 0.75) == 1);
    // A long frame is clamped and capped rather than replayed at once.
    CHECK(play.update(5.0) == PlayController::maxTicksPerUpdate);
    CHECK(play.update(0) == 0); // and the backlog was dropped
    // Frame times near whole ticks keep a steady cadence despite timing noise.
    for (double jitter : {1.03, 0.97, 1.04, 0.96, 1.0}) CHECK(play.update(step * jitter) == 1);
    play.setSpeed(0.5f);
    CHECK(play.update(step * 4) == 2);
    play.setSpeed(std::nanf(""));
    CHECK(play.speed() == 0.5f);
    play.setSpeed(100);
    CHECK(play.speed() == 8);
    play.setSpeed(1);
    const uint64_t at = script->tick();

    // Push at the head discards nothing; it shows up from the next tick.
    CHECK(play.push(id(7), {1, 0, 0}) == 0);
    play.stepForward();
    CHECK(!play.running() && script->tick() == at + 1 && near(float(script->x()), 1));
    for (int i = 0; i < 9; ++i) play.stepForward();
    CHECK(script->headTick() == at + 10 && near(float(script->x()), 10));

    // Seeking and stepping back move through the recording without changing it.
    play.play();
    play.seek(at + 4);
    CHECK(!play.running() && play.behindHead() && near(float(script->x()), 4));
    play.stepBack();
    CHECK(script->tick() == at + 3);
    play.seek(1000000); // clamped to the head
    CHECK(script->tick() == at + 10 && !play.behindHead());
    play.seek(0);
    play.stepBack(); // at the first tick: nothing to show
    CHECK(script->tick() == 0);

    // Playing behind the head replays the recording, then simulates past it.
    play.seek(at + 6);
    play.play();
    CHECK(play.update(step * 4) == 4 && script->headTick() == at + 10 && near(float(script->x()), 10));
    CHECK(play.update(step * 2) == 2 && script->headTick() == at + 12 && near(float(script->x()), 12));

    // Resuming from a chosen tick discards the future, the push included.
    play.seek(at);
    CHECK(play.resumeHere() == 12 && play.running() && script->headTick() == at && script->events().empty());
    CHECK(play.update(step * 3) == 3 && near(float(script->x()), 0));
    // A push in the past reports what it discarded.
    play.seek(at + 1);
    CHECK(play.push(id(7), {2, 0, 0}) == 2 && script->events().size() == 1);

    // A failing tick pauses playback and surfaces the error.
    play.play();
    script->failAfter = 2;
    rejects([&] { play.update(step * 5); });
    CHECK(!play.running() && script->tick() == at + 3);
}

void controllerInput() {
    SceneDocument doc(std::make_unique<FakeWorld>(), "asset", "Input", "/nonexistent/input.scene");
    auto session = std::make_unique<ScriptedSession>();
    auto *backend = session.get();
    PlayController play(std::move(session), doc);
    const auto w = inputIndex(GameKey::W);
    const double step = 1.0 / 60;
    play.play();
    GameInput in;
    in.keys[w] = 1;
    in.keyPressed[w] = 1;
    in.mouseDx = 3;
    play.submitInput(in);
    CHECK(play.update(step * .2) == 0);
    in = {};
    in.keyReleased[w] = 1;
    in.mouseDx = 4;
    play.submitInput(in);
    CHECK(play.update(step * .8) == 1);
    CHECK(backend->lastInput().keyPressed[w] && backend->lastInput().keyReleased[w] &&
          backend->lastInput().mouseDx == 7);
    in = {};
    in.keys[w] = 1;
    in.keyPressed[w] = 1;
    in.mouseDx = 9;
    play.submitInput(in);
    CHECK(play.update(step * 3) == 3);
    CHECK(backend->lastInput().keys[w] && !backend->lastInput().keyPressed[w] &&
          backend->lastInput().mouseDx == 0);
    play.pause();
    play.submitInput(in);
    CHECK(play.update(step) == 0);
    play.play();
    CHECK(play.update(step) == 1);
    CHECK(!backend->lastInput().keys[w] && backend->lastInput().keyReleased[w]);
    play.seek(2);
    play.play();
    play.submitInput(in);
    CHECK(play.update(step * 4) == 4);
    CHECK(backend->tick() == 6 && !backend->lastInput().keys[w]);
    play.seek(2);
    play.resumeHere();
    CHECK(play.update(step) == 1);
    CHECK(backend->lastInput().keyReleased[w]);
}

void unsupported() {
    struct NoPlay final : SceneRuntime {
        std::unique_ptr<SceneWorld> create() override { return std::make_unique<FakeWorld>(); }
        std::unique_ptr<SceneWorld> load(const std::vector<uint8_t>&) override { return std::make_unique<FakeWorld>(); }
        std::string sdkId() const override { return "none"; }
    } runtime;
    CHECK(!runtime.playSupport().empty());
    rejects([&] { runtime.play({}, PlayOptions{}); });
}

// ---------------------------------------------------------------------------
// Against the real engine.
EntityState body(Guid g, const char* label, math::Vec3 at, ColliderShape shape, math::Vec3 size, float mass, uint32_t flags = 0) {
    EntityState s;
    s.guid = g; s.label = label;
    Transform t; t.position = at;
    s.transform = t;
    PhysicsBody b;
    b.shape = shape; b.dimensions = size; b.mass = mass; b.flags = flags; b.friction = 0.5f; b.restitution = 0.2f;
    s.physics = b;
    return s;
}
const Guid ground = id(100), crate = id(101), ball = id(102), marker = id(103);
std::vector<uint8_t> physicsScene(SceneRuntime& runtime) {
    auto w = runtime.create();
    w->restore(body(ground, "Ground", {0, -0.5f, 0}, ColliderShape::Box, {10, 0.5f, 10}, 0, PhysicsBody::Static));
    w->restore(body(crate, "Crate", {0, 2, 0}, ColliderShape::Box, {0.5f, 0.5f, 0.5f}, 2));
    w->restore(body(ball, "Ball", {0.3f, 6, 0}, ColliderShape::Sphere, {0.4f, 0, 0}, 1));
    EntityState m; m.guid = marker; m.label = "Spawn point"; m.transform = Transform{};
    w->restore(m);
    return w->serialize();
}
const math::Vec3 kick{6, 3, 0}; // N·s on the 2 kg crate: 3 m/s sideways, 1.5 m/s up
constexpr uint64_t kickTick = 150, runTicks = 300;

// Snapshots carry runtime handles, so they compare only within one session.
// Across sessions, compare what the simulation shows: the pose hash and the
// exact transforms and velocities of the moving bodies.
std::vector<float> observe(const PlaySession& s, const SceneWorld& view) {
    std::vector<float> out;
    for (Guid g : {crate, ball}) {
        const auto t = *view.transform(g);
        const auto m = *s.motion(g);
        out.insert(out.end(), t.position.begin(), t.position.end());
        out.insert(out.end(), t.rotation.begin(), t.rotation.end());
        out.insert(out.end(), m.linear.begin(), m.linear.end());
        out.insert(out.end(), m.angular.begin(), m.angular.end());
    }
    const uint64_t h = s.stateHash();
    out.push_back(float(h & 0xffffff)); out.push_back(float((h >> 24) & 0xffffff)); out.push_back(float(h >> 48));
    return out;
}
struct Run { std::vector<std::vector<uint8_t>> states; std::vector<std::vector<float>> seen; std::vector<uint64_t> hashes; std::vector<float> crateX; };
// Simulates from the session's current tick to `until`, pushing the crate at kickTick when `withKick`.
void simulate(PlaySession& s, SceneWorld& view, uint64_t until, bool withKick, Run* run) {
    while (true) {
        if (run) {
            const auto t = s.tick();
            if (run->states.size() <= t) { run->states.resize(t + 1); run->seen.resize(t + 1); run->hashes.resize(t + 1); run->crateX.resize(t + 1); }
            run->states[t] = s.snapshot();
            run->seen[t] = observe(s, view);
            run->hashes[t] = s.stateHash();
            run->crateX[t] = view.transform(crate)->position[0];
        }
        if (s.tick() == until) return;
        if (withKick && s.tick() == kickTick) s.push(crate, kick);
        s.advance();
    }
}

void sdk(const std::filesystem::path& zip) {
    const auto root = std::filesystem::temp_directory_path() / ("sagelab-play-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup { std::filesystem::path p; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(p, ec); } } cleanup{root};
    Registry registry(root / "registry");
    const auto sdk = registry.importSdk(zip);
    auto runtime = loadSageScenes(sdk);
    CHECK(runtime->playSupport().empty());
    rejects([&] { runtime->play({1, 2, 3, 4, 5, 6, 7, 8, 9}, PlayOptions{}); });

    // The edited world is untouched by play: its bytes are the same afterwards.
    auto edited = runtime->load(physicsScene(*runtime));
    const auto bytes = edited->serialize();

    auto a = runtime->play(bytes, PlayOptions{});
    auto view = a->view();
    CHECK(a->tick() == 0 && a->firstTick() == 0 && a->headTick() == 0 && a->keyframeInterval() == 30);
    CHECK(near(float(a->fixedStep()), 1.0f / 60, 1e-6f) && !a->physicsBackend().empty());
    CHECK(view->entities().size() == 4 && view->label(crate) == "Crate");
    rejects([&] { a->push(ground, {1, 0, 0}); });      // static
    rejects([&] { a->push(marker, {1, 0, 0}); });      // no body
    rejects([&] { a->push(id(999), {1, 0, 0}); });     // not in the scene
    rejects([&] { a->push(crate, {std::nanf(""), 0, 0}); });
    CHECK(!a->motion(marker) && a->motion(crate));

    Run reference;
    simulate(*a, *view, runTicks, true, &reference);
    CHECK(a->headTick() == runTicks && a->events().size() == 1 && a->events()[0].tick == kickTick);
    // The crate fell and settled, then the push slid it along x.
    CHECK(near(view->transform(crate)->position[1], 0.5f, 0.05f) || view->transform(crate)->position[1] < 1.5f);
    // (The ball lands on the crate first, nudging it by a fraction of a millimetre.)
    CHECK(std::fabs(reference.crateX[kickTick]) < 0.01f && reference.crateX[runTicks] > reference.crateX[kickTick] + 0.5f);
    CHECK(view->transform(ball)->position[1] < 6);
    CHECK(edited->serialize() == bytes);

    // Inspect any tick: every recorded state comes back bit for bit, through
    // keyframes before and after the push and in either direction.
    for (uint64_t t = 0; t <= runTicks; t += 7) {
        a->seek(t);
        CHECK(a->tick() == t && a->snapshot() == reference.states[t] && a->stateHash() == reference.hashes[t]);
        CHECK(view->transform(crate)->position[0] == reference.crateX[t]);
    }
    for (uint64_t t : {uint64_t(runTicks), uint64_t(kickTick + 1), uint64_t(kickTick), uint64_t(kickTick - 1), uint64_t(0)}) {
        a->seek(t);
        CHECK(a->snapshot() == reference.states[t]);
    }
    rejects([&] { a->seek(runTicks + 1); });
    a->seek(kickTick + 2);
    const auto motion = a->motion(crate);
    CHECK(motion && near(motion->linear[0], 3.0f, 0.5f) && !motion->sleeping);

    // Replay forward from behind the head reapplies the recorded push.
    a->seek(100);
    while (a->tick() < 200) a->advance();
    CHECK(a->headTick() == runTicks && a->snapshot() == reference.states[200] && a->events().size() == 1);

    // Rewind before the push and resume: the push is discarded, and the new
    // future matches a fresh session that never pushed.
    a->seek(100);
    CHECK(a->truncate() == runTicks - 100 && a->headTick() == 100 && a->events().empty());
    simulate(*a, *view, runTicks, false, nullptr);
    auto b = runtime->play(bytes, PlayOptions{});
    auto bView = b->view();
    Run plain;
    simulate(*b, *bView, runTicks, false, &plain);
    CHECK(observe(*a, *view) == plain.seen[runTicks] && a->snapshot() != reference.states[runTicks]);
    // Two sessions of the same scene agree tick for tick until the push.
    CHECK(plain.seen[100] == reference.seen[100] && plain.seen[kickTick] == reference.seen[kickTick]);
    CHECK(plain.seen[kickTick + 1] != reference.seen[kickTick + 1]);
    // Resume from a chosen tick and push again: the original future, exactly.
    a->seek(120);
    a->truncate();
    simulate(*a, *view, runTicks, true, nullptr);
    CHECK(a->snapshot() == reference.states[runTicks] && a->stateHash() == reference.hashes[runTicks]);
    // A push in the past discards the future first.
    a->seek(200);
    a->push(crate, {0, 0, 4});
    CHECK(a->headTick() == 200 && a->events().size() == 2 && a->events()[1].tick == 200);
    a->advance();
    CHECK(a->snapshot() != reference.states[201]);
    a->seek(200);
    CHECK(a->snapshot() == reference.states[200]);
    CHECK(edited->serialize() == bytes);

    // Bounded history: the oldest ticks are forgotten, keyframe-aligned.
    PlayOptions shortHistory;
    shortHistory.historyTicks = 100;
    auto c = runtime->play(bytes, shortHistory);
    CHECK(c->historyTicks() == 100);
    auto cView = c->view();
    simulate(*c, *cView, runTicks, true, nullptr);
    const auto first = c->firstTick();
    CHECK(first > 0 && first % 30 == 0 && first + 100 >= runTicks);
    c->seek(first);
    CHECK(observe(*c, *cView) == reference.seen[first]);
    rejects([&] { c->seek(first - 1); });
    c->seek(runTicks);
    CHECK(observe(*c, *cView) == reference.seen[runTicks]);
    // The keyframe budget shrinks history for large worlds, to two keyframes at least.
    PlayOptions tinyBudget;
    tinyBudget.keyframeBudget = 1;
    CHECK(runtime->play(bytes, tinyBudget)->historyTicks() == 60);
    PlayOptions noKeyframes;
    noKeyframes.keyframeInterval = 0;
    rejects([&] { runtime->play(bytes, noKeyframes); });

    // Script VM snapshots participate in replay; code changes start a safe epoch.
    PlayOptions scripted;
    scripted.script=PlayScript{"let count = 0; fn main() { while (1) { count = count + 1; yield; } }", "game", "main"};
    auto script=runtime->play(bytes,scripted);
    CHECK(script->hasScript() && script->scriptGeneration()==1);
    auto count=[&]{for(auto& g:script->scriptGlobals())if(g.name=="count")return g.number;return -1.0;};
    for(int i=0;i<17;++i)script->advance();
    CHECK(count()==17);auto at17=script->snapshot();
    script->seek(7);CHECK(count()==7);script->seek(17);CHECK(script->snapshot()==at17);
    auto firstBefore=script->firstTick();
    rejects([&]{script->reloadScript({"fn main( {", "game", "main"});});
    CHECK(script->snapshot()==at17 && script->firstTick()==firstBefore && script->scriptGeneration()==1);
    rejects([&]{script->reloadScript({"let count = 999; fn missing() {}", "game", "main"});});
    CHECK(script->snapshot()==at17);
    script->seek(11);
    script->reloadScript({"let count = 900; let introduced = 42; fn main() { while (1) { count = count + 2; yield; } }", "game", "main"});
    CHECK(count()==11 && script->firstTick()==11 && script->headTick()==11 && script->scriptGeneration()==2);
    rejects([&]{script->seek(10);});
    script->advance();CHECK(count()==13);auto at12=script->snapshot();
    script->advance();script->seek(12);CHECK(script->snapshot()==at12 && count()==13);
    script->seek(11);script->truncate();script->advance();CHECK(script->snapshot()==at12);
    PlayOptions pushed;pushed.script=PlayScript{"fn main() { push(\""+formatGuid(crate)+"\", 6, 0, 0); yield; }","game","main"};
    auto native=runtime->play(bytes,pushed);native->advance();CHECK(native->motion(crate)->linear[0]>2.9f);
    auto nativeState=native->snapshot();
    rejects([&]{native->reloadScript({"let broken = push(\""+formatGuid(crate)+"\", 99, 0, 0); fn main() {}","game","main"});});CHECK(native->snapshot()==nativeState);
    PlayOptions broken;broken.script=PlayScript{"let value = 0; fn main() { value = 9; push(\"bad-guid\", 1, 0, 0); }","game","main"};
    auto bad=runtime->play(bytes,broken);auto beforeError=bad->snapshot();rejects([&]{bad->advance();});CHECK(bad->snapshot()==beforeError && bad->tick()==0);
    CHECK(edited->serialize()==bytes);

    // Non-neutral device input drives scripts and physics and survives every replay path.
    PlayOptions inputOptions;
    inputOptions.script = PlayScript{
        "let held = 0; let presses = 0; let releases = 0; let mouse = 0; let analog = 0; let buttons = 0; "
        "fn main() { while (1) { held = held + key_down(\"W\"); presses = presses + key_pressed(\"W\"); "
        "releases = releases + key_released(\"W\"); "
        "mouse = mouse + mouse_dx() + mouse_dy() + mouse_pressed(\"left\"); analog = analog + "
        "gamepad_axis(\"left_x\") + gamepad_axis(\"right_trigger\"); buttons = buttons + "
        "gamepad_pressed(\"south\") + gamepad_connected(); "
        "if (key_pressed(\"space\")) { push(\"" +
            formatGuid(crate) + "\", 2, 0, 0); } yield; } }",
        "input", "main"};
    auto pattern = [](uint64_t t) {
        GameInput in;
        in.keys[inputIndex(GameKey::W)] = (t % 70) >= 5 && (t % 70) < 35;
        in.keys[inputIndex(GameKey::Space)] = (t % 31) == 7;
        in.mouse[0] = (t % 25) > 10;
        in.mouseX = float(t % 100);
        in.mouseY = float(t % 60);
        in.mouseDx = float(int(t % 7) - 3) * .25f;
        in.mouseDy = float(t % 3);
        in.gamepadConnected = (t % 60) >= 10;
        in.buttons[0] = in.gamepadConnected && (t % 15) < 4;
        in.axes[0] = float(int(t % 9) - 4) / 4;
        in.axes[5] = float(t % 11) / 10;
        return in;
    };
    auto global = [](const PlaySession &session, const std::string &name) {
        for (auto &g : session.scriptGlobals())
            if (g.name == name)
                return g.number;
        return -1.0;
    };
    auto globals = [&](const PlaySession &session) {
        std::vector<double> out;
        for (auto name : {"held", "presses", "releases", "mouse", "analog", "buttons"})
            out.push_back(global(session, name));
        return out;
    };
    auto controlled = runtime->play(bytes, inputOptions);
    auto controlledView = controlled->view();
    std::vector<std::vector<uint8_t>> inputStates{controlled->snapshot()};
    std::vector<GameInput> packets{controlled->lastInput()};
    std::vector<std::vector<double>> expectedGlobals{globals(*controlled)};
    std::vector<uint64_t> inputHashes{controlled->stateHash()};
    for (uint64_t t = 0; t < 180; ++t) {
        auto input = inputTransitions(pattern(t), controlled->lastInput());
        controlled->advance(input);
        inputStates.push_back(controlled->snapshot());
        packets.push_back(input);
        expectedGlobals.push_back(globals(*controlled));
        inputHashes.push_back(controlled->stateHash());
    }
    CHECK(global(*controlled, "held") > 0 && global(*controlled, "presses") > 0 &&
          global(*controlled, "releases") > 0 && global(*controlled, "buttons") > 0);
    for (uint64_t t : {0u, 1u, 29u, 30u, 31u, 77u, 151u, 180u}) {
        controlled->seek(t);
        CHECK(controlled->snapshot() == inputStates[t]);
        CHECK(controlled->lastInput().keys == packets[t].keys &&
              controlled->lastInput().axes == packets[t].axes &&
              controlled->lastInput().mouseDx == packets[t].mouseDx);
    }
    controlled->seek(0);
    GameInput hostile;
    hostile.keys.fill(1);
    hostile.mouseDx = 900;
    for (uint64_t t = 1; t <= 180; ++t) {
        controlled->advance(hostile);
        CHECK(controlled->snapshot() == inputStates[t]);
    }
    controlled->seek(43);
    controlled->truncate();
    auto fresh = runtime->play(bytes, inputOptions);
    for (uint64_t t = 0; t < 43; ++t)
        fresh->advance(inputTransitions(pattern(t), fresh->lastInput()));
    for (int i = 0; i < 20; ++i) {
        controlled->advance(inputTransitions({}, controlled->lastInput()));
        fresh->advance(inputTransitions({}, fresh->lastInput()));
        CHECK(global(*controlled, "held") == global(*fresh, "held") &&
              observe(*controlled, *controlledView) == observe(*fresh, *fresh->view()));
    }
    auto beforeInvalid = controlled->snapshot();
    auto invalid = GameInput{};
    invalid.axes[0] = std::nanf("");
    rejects([&] { controlled->advance(invalid); });
    CHECK(controlled->snapshot() == beforeInvalid);
    controlled->reloadScript(*inputOptions.script);
    auto epoch = controlled->tick();
    CHECK(controlled->firstTick() == epoch);
    controlled->advance(inputTransitions(pattern(64), controlled->lastInput()));
    auto epochInput = controlled->snapshot();
    controlled->advance(inputTransitions(pattern(65), controlled->lastInput()));
    controlled->seek(epoch + 1);
    CHECK(controlled->snapshot() == epochInput);
    controlled->reloadScript({"fn main() { key_down(\"unknown-key\"); }", "invalid-input", "main"});
    auto unchanged = controlled->snapshot();
    rejects([&] { controlled->advance(pattern(70)); });
    CHECK(controlled->snapshot() == unchanged);
    PlayOptions limited = inputOptions;
    limited.historyTicks = 100;
    auto bounded = runtime->play(bytes, limited);
    for (uint64_t t = 0; t < 180; ++t)
        bounded->advance(inputTransitions(pattern(t), bounded->lastInput()));
    auto firstInput = bounded->firstTick();
    CHECK(firstInput > 0);
    bounded->seek(firstInput);
    CHECK(globals(*bounded) == expectedGlobals[firstInput]);
    for (uint64_t t = firstInput; t <= 180; t += 7) {
        bounded->seek(t);
        CHECK(bounded->lastInput().keys == packets[t].keys && bounded->lastInput().axes == packets[t].axes &&
              globals(*bounded) == expectedGlobals[t] && bounded->stateHash() == inputHashes[t]);
    }

    // The controller over the real engine: the read-only document follows the
    // simulation, and stopping (destroying it) leaves the edited scene as it was.
    {
        SceneDocument doc(runtime->load(bytes), "scene", "Physics", root / "physics.scene");
        doc.select(crate);
        PlayController play(runtime->play(doc.world().serialize(), PlayOptions{}), doc);
        CHECK(play.document().selection() == crate);
        rejects([&] { play.document().execute(renameCommand(crate, "Crate", "Box")); });
        play.play();
        uint32_t shown = 0;
        for (int frame = 0; frame < 30; ++frame) shown += play.update(1.0 / 60);
        CHECK(shown == 30 && play.session().tick() == 30);
        CHECK(play.document().world().transform(crate)->position[1] < 2);
        CHECK(doc.world().transform(crate)->position[1] == 2);
        play.seek(10);
        CHECK(observe(play.session(), play.document().world()) == reference.seen[10]);
        CHECK(play.document().world().transform(crate)->position[0] == reference.crateX[10]);
    }
    CHECK(edited->serialize() == bytes);

    // Throughput: a timeline second of this scene simulates far faster than real time.
    auto d = runtime->play(bytes, PlayOptions{});
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 600; ++i) d->advance();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    const auto seekStart = std::chrono::steady_clock::now();
    for (uint64_t t = 1; t < 600; t += 37) d->seek(t);
    const double seekMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - seekStart).count() / 17;
    std::cout << "SDK play (" << a->physicsBackend() << "): " << runTicks << " ticks replay bit-identically through a recorded push; "
              << "600 ticks in " << ms << " ms; mean seek " << seekMs << " ms\n";
}
}

int main(int argc, char** argv) {
    try {
        readOnlyDocument();
        controller();
        controllerInput();
        unsupported();
        if (argc > 1) sdk(argv[1]);
        std::cout << "play tests passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
