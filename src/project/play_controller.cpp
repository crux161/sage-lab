// SPDX-License-Identifier: MPL-2.0
#include "play_controller.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace lab {
PlayController::PlayController(std::unique_ptr<PlaySession> session, const SceneDocument &edited)
    : session_(std::move(session)) {
    if (!session_)
        throw std::runtime_error("Play needs a session");
    doc_ = std::make_unique<SceneDocument>(session_->view(), edited.assetId(), edited.name(), edited.path());
    doc_->setReadOnly(true);
    doc_->select(edited.selection());
}
void PlayController::submitInput(const GameInput &input) {
    if (!running_ || behindHead()) {
        input_.reset();
        return;
    }
    input_.submit(input);
}
void PlayController::reloadScript(const PlayScript &source) {
    session_->reloadScript(source);
    input_.reset();
    doc_->simulated();
}
void PlayController::play() {
    input_.reset();
    running_ = true;
    carry_ = 0;
}
void PlayController::pause() {
    input_.reset();
    running_ = false;
    carry_ = 0;
}
void PlayController::stepForward() {
    pause();
    session_->advance(behindHead() ? GameInput{} : inputTransitions({}, session_->lastInput()));
    doc_->simulated();
}
void PlayController::stepBack() {
    pause();
    if (session_->tick() <= session_->firstTick())
        return;
    session_->seek(session_->tick() - 1);
    doc_->simulated();
}
void PlayController::seek(uint64_t tick) {
    pause();
    tick = std::clamp(tick, session_->firstTick(), session_->headTick());
    if (tick == session_->tick())
        return;
    session_->seek(tick);
    doc_->simulated();
}
uint64_t PlayController::resumeHere() {
    const auto dropped = session_->truncate();
    play();
    return dropped;
}
uint64_t PlayController::push(Guid entity, math::Vec3 impulse) {
    const auto before = session_->headTick() - session_->tick();
    session_->push(entity, impulse);
    return before;
}
void PlayController::setSpeed(float s) {
    if (!std::isfinite(s))
        return;
    speed_ = std::clamp(s, 0.05f, 8.0f);
}
uint32_t PlayController::update(double seconds) {
    if (!running_)
        return 0;
    const double step = session_->fixedStep();
    if (!(step > 0))
        throw std::runtime_error("The engine reported no fixed tick");
    // A stalled frame (a debugger break, a window drag) must not replay seconds at once.
    double add = std::clamp(seconds, 0.0, 0.25) * speed_;
    // Frame times within 5% of whole ticks count as whole ticks: a 60 Hz display
    // at 60 Hz ticks then shows one tick every frame instead of alternating 0 and 2.
    const double whole = std::round(add / step);
    if (whole >= 1 && std::fabs(add - whole * step) < step * 0.05)
        add = whole * step;
    carry_ += add;
    auto ticks = uint32_t(std::floor(carry_ / step + 1e-9));
    if (ticks > maxTicksPerUpdate) {
        ticks = maxTicksPerUpdate;
        carry_ = 0;
    } else
        carry_ = std::max(0.0, carry_ - ticks * step);
    for (uint32_t i = 0; i < ticks; ++i) {
        try {
            if (behindHead()) {
                input_.reset();
                session_->advance();
            } else {
                session_->advance(inputTransitions(input_.pending(), session_->lastInput()));
                input_.consumed();
            }
        } catch (...) {
            pause();
            if (i)
                doc_->simulated();
            throw;
        }
    }
    if (ticks)
        doc_->simulated();
    return ticks;
}
} // namespace lab
