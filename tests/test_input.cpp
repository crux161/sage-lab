// SPDX-License-Identifier: MPL-2.0
#include "app/game_input.hpp"
#include "backends/sage/sage_scene.hpp"
#include "project/play_controller.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace lab;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        if (!(x))                                                                                            \
            throw std::runtime_error("Failed line " + std::to_string(__LINE__) + ": " #x);                   \
    } while (0)
template <class F> void rejects(F f) {
    bool bad = false;
    try {
        f();
    } catch (const std::exception &) {
        bad = true;
    }
    CHECK(bad);
}
SDL_Event key(uint32_t type, SDL_Scancode key, uint32_t window = 7) {
    SDL_Event e{};
    e.type = type;
    e.key.windowID = window;
    e.key.scancode = key;
    return e;
}
SDL_Event mouse(uint32_t type, uint8_t button, float x, float y) {
    SDL_Event e{};
    e.type = type;
    e.button.windowID = 7;
    e.button.button = button;
    e.button.x = x;
    e.button.y = y;
    return e;
}
int main(int argc, char **argv) {
    try {
        auto w = inputIndex(GameKey::W);
        CHECK(gameKey("W") == GameKey::W && gameKey("right_shift") == GameKey::RShift &&
              gameKey("nope") == GameKey::Unknown);
        CHECK(gameKey("0") == GameKey::Num0 && gameKey("f12") == GameKey::F12);
        InputLatch latch;
        GameInput sample;
        sample.keys[w] = 1;
        sample.keyPressed[w] = 1;
        sample.mouseDx = 3;
        latch.submit(sample);
        sample = {};
        sample.keyReleased[w] = 1;
        sample.mouseDx = 4;
        latch.submit(sample);
        CHECK(!latch.pending().keys[w] && latch.pending().keyPressed[w] && latch.pending().keyReleased[w] &&
              latch.pending().mouseDx == 7);
        latch.consumed();
        CHECK(!latch.pending().keyPressed[w] && latch.pending().mouseDx == 0);
        sample = {};
        sample.keys[w] = 1;
        latch.submit(sample);
        latch.consumed();
        CHECK(latch.pending().keys[w]);
        latch.reset();
        CHECK(!latch.pending().keys[w]);
        sample.mouseDx = std::numeric_limits<float>::quiet_NaN();
        rejects([&] { latch.submit(sample); });
        CHECK(!latch.pending().keys[w]);
        sample = {};
        sample.gamepadConnected = true;
        sample.axes = {-2, 2, 0, 0, -1, 2};
        auto clean = canonicalInput(sample);
        CHECK(clean.axes[0] == -1 && clean.axes[1] == 1 && clean.axes[4] == 0 && clean.axes[5] == 1);
        sample.axes[0] = INFINITY;
        rejects([&] { canonicalInput(sample); });
        sample = {};
        sample.keys[w] = 255;
        clean = canonicalInput(sample);
        CHECK(clean.keys[w] == 1);
        auto transitioned = inputTransitions({}, clean);
        CHECK(transitioned.keyReleased[w]);
        GameInputCapture capture;
        GameInput held;
        held.keys[w] = 1;
        held.mouse[0] = 1;
        capture.capture(7, {100, 100, 200, 150}, held, 99);
        CHECK(!capture.event(key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_A, 8)));
        CHECK(capture.event(key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_W)));
        CHECK(!capture.sample().keys[w]);
        capture.event(key(SDL_EVENT_KEY_UP, SDL_SCANCODE_W));
        CHECK(!capture.sample().keyReleased[w]);
        capture.event(key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_W));
        auto in = capture.sample();
        CHECK(in.keys[w] && in.keyPressed[w]);
        auto repeated = key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_W);
        repeated.key.repeat = true;
        capture.event(repeated);
        CHECK(!capture.sample().keyPressed[w]);
        capture.event(key(SDL_EVENT_KEY_UP, SDL_SCANCODE_W));
        CHECK(capture.sample().keyReleased[w]);
        capture.event(mouse(SDL_EVENT_MOUSE_BUTTON_UP, SDL_BUTTON_LEFT, 150, 120));
        CHECK(!capture.sample().mouseReleased[0]);
        capture.event(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_BUTTON_LEFT, 150, 120));
        in = capture.sample();
        CHECK(in.mouse[0] && in.mousePressed[0] && in.mouseX == 50 && in.mouseY == 20);
        SDL_Event motion{};
        motion.type = SDL_EVENT_MOUSE_MOTION;
        motion.motion.windowID = 7;
        motion.motion.x = 160;
        motion.motion.y = 130;
        motion.motion.xrel = 10;
        motion.motion.yrel = -4;
        capture.event(motion);
        capture.event(motion);
        in = capture.sample();
        CHECK(in.mouseDx == 20 && in.mouseDy == -8 && in.mouseX == 60);
        CHECK(capture.sample().mouseDx == 0);
        SDL_Event axis{};
        axis.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
        axis.gaxis.which = 99;
        axis.gaxis.axis = SDL_GAMEPAD_AXIS_LEFTX;
        axis.gaxis.value = -32768;
        CHECK(capture.event(axis));
        in = capture.sample();
        CHECK(in.gamepadConnected && in.axes[0] == -1);
        axis.gaxis.axis = SDL_GAMEPAD_AXIS_LEFT_TRIGGER;
        axis.gaxis.value = -32768;
        capture.event(axis);
        CHECK(capture.sample().axes[4] == 0);
        SDL_Event button{};
        button.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        button.gbutton.which = 99;
        button.gbutton.button = SDL_GAMEPAD_BUTTON_SOUTH;
        capture.event(button);
        CHECK(capture.sample().buttonPressed[0]);
        SDL_Event removed{};
        removed.type = SDL_EVENT_GAMEPAD_REMOVED;
        removed.gdevice.which = 99;
        capture.event(removed);
        in = capture.sample();
        CHECK(!in.gamepadConnected && in.buttonReleased[0] && !in.buttons[0] && in.axes[0] == 0);
        capture.event(key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_A));
        CHECK(capture.event(key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_ESCAPE)));
        CHECK(!capture.active());
        capture.release();
        in = capture.sample();
        CHECK(in.keyReleased[inputIndex(GameKey::A)] && !in.keys[inputIndex(GameKey::A)] &&
              in.mouseReleased[0]);
        CHECK(!capture.event(key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_A)));
        capture.capture(7, {100, 100, 200, 150});
        capture.event(key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_W));
        CHECK(!capture.event(mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_BUTTON_LEFT, 99, 110)));
        CHECK(!capture.active() && capture.sample().keyReleased[w]);
        capture.capture(7, {100, 100, 200, 150});
        SDL_Event focus{};
        focus.type = SDL_EVENT_WINDOW_FOCUS_LOST;
        focus.window.windowID = 8;
        capture.event(focus);
        CHECK(capture.active());
        focus.window.windowID = 7;
        capture.event(focus);
        CHECK(!capture.active());
        capture.capture(7, {100, 100, 200, 150}, {}, 99);
        capture.event(button);
        capture.event(removed);
        in = capture.sample();
        CHECK(!in.gamepadConnected && in.buttonPressed[0] && in.buttonReleased[0] && !in.buttons[0]);
        rejects([&] { capture.capture(0, {0, 0, 10, 10}); });
        rejects([&] { capture.capture(7, {0, 0, NAN, 10}); });
        CHECK(sdlGameKey(SDL_SCANCODE_LCTRL) == GameKey::LCtrl &&
              sdlGameKey(SDL_SCANCODE_LGUI) == GameKey::Unknown);
        if (argc == 2) {
            auto root = fs::temp_directory_path() /
                        ("mochibu-input-sdk-" +
                         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
            Registry registry(root);
            auto sdk = registry.importSdk(argv[1]);
            auto runtime = loadSageScenes(sdk);
            auto world = runtime->create();
            auto original = world->serialize();
            SceneDocument document(std::move(world), "input", "Input", root / "input.scene");
            PlayOptions options;
            options.script =
                PlayScript{"let held = 0; let presses = 0; let releases = 0; let movement = 0; let stick = "
                           "0; fn main() { while (1) { held = held + key_down(\"W\"); presses = presses + "
                           "key_pressed(\"W\"); releases = releases + key_released(\"W\"); movement = "
                           "movement + mouse_dx(); stick = stick + gamepad_axis(\"left_x\"); yield; } }",
                           "input", "main"};
            PlayController play(runtime->play(original, options), document);
            play.play();
            GameInputCapture source;
            source.capture(7, {100, 100, 200, 150}, {}, 99);
            source.event(key(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_W));
            source.event(motion);
            axis.gaxis.axis = SDL_GAMEPAD_AXIS_LEFTX;
            axis.gaxis.value = 16384;
            source.event(axis);
            const auto seconds = play.session().fixedStep();
            play.submitInput(source.sample());
            CHECK(play.update(seconds * .2) == 0);
            play.submitInput(source.sample());
            CHECK(play.update(seconds * .8) == 1);
            play.submitInput(source.sample());
            CHECK(play.update(seconds * 3) == 3);
            auto value = [&](const char *name) {
                for (auto &g : play.session().scriptGlobals())
                    if (g.name == name)
                        return g.number;
                return -1.0;
            };
            CHECK(value("held") == 4 && value("presses") == 1 && value("movement") == 10 &&
                  value("stick") > 1.9);
            auto recording = play.session().snapshot();
            source.event(focus);
            play.submitInput(source.sample());
            CHECK(play.update(seconds) == 1);
            CHECK(value("releases") == 1 && !play.session().lastInput().keys[w]);
            play.seek(0);
            play.play();
            GameInput unrelated;
            unrelated.keys.fill(1);
            play.submitInput(unrelated);
            CHECK(play.update(seconds * 4) == 4);
            CHECK(play.session().snapshot() == recording);
            CHECK(document.world().serialize() == original);
            fs::remove_all(root);
            std::cout << "SDL event reducer -> fixed-tick controller -> SAGE script VM -> deterministic "
                         "replay passed\n";
        }
        std::cout << "Input reducers: tap/hold/delta latching, finite validation, SDL ownership, focus "
                     "release, initial-held suppression, normalized gamepad, and unplug passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
