// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/play.hpp"
#include "project/scene_document.hpp"
#include <memory>

namespace lab {
// The editor side of play-in-editor: a play session, the read-only document
// the panels show while it runs, and wall-clock playback at the engine's fixed
// tick. Stopping is destroying the controller; the edited scene is untouched.
//
// Playing behind the head replays the recording and then simulates past it,
// so rewinding to watch something again loses nothing. Only resumeHere() and
// push() discard the recorded future, to simulate a different one.
class PlayController {
  public:
    PlayController(std::unique_ptr<PlaySession> session, const SceneDocument &edited);
    PlaySession &session() { return *session_; }
    const PlaySession &session() const { return *session_; }
    SceneDocument &document() { return *doc_; }
    const SceneDocument &document() const { return *doc_; }
    bool running() const { return running_; }
    bool behindHead() const { return session_->tick() < session_->headTick(); }
    void submitInput(const GameInput &);
    void reloadScript(const PlayScript &);
    void clearInput() { input_.reset(); }
    void play();
    void pause();
    void toggle() { running_ ? pause() : play(); }
    void stepForward();       // pauses, then shows the next tick (simulating it at the head)
    void stepBack();          // pauses, then shows the previous recorded tick
    void seek(uint64_t tick); // pauses
    uint64_t resumeHere();    // discards the recording after tick() and plays; returns the ticks discarded
    // Recorded at tick(); while paused the push takes effect on the next step. Returns the ticks discarded.
    uint64_t push(Guid entity, math::Vec3 impulse);
    // Advances playback by `seconds` of wall-clock time; returns the ticks shown.
    uint32_t update(double seconds);
    float speed() const { return speed_; }
    void setSpeed(float s);
    static constexpr uint32_t maxTicksPerUpdate =
        8; // a slow frame slows playback rather than stalling the editor

  private:
    std::unique_ptr<PlaySession> session_;
    std::unique_ptr<SceneDocument> doc_; // declared after session_: its view of the world dies first
    bool running_ = false;
    float speed_ = 1;
    double carry_ = 0;
    InputLatch input_;
};
} // namespace lab
