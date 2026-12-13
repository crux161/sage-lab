// SPDX-License-Identifier: MPL-2.0
#include "play_bar.hpp"
#include "ui/phosphor.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lab {
namespace icon = nodo::icon;
namespace {
constexpr float trackHeight = 22, trackPad = 8;
constexpr uint64_t minimumSpan = 600; // the track shows at least ten seconds at 60 Hz
ImU32 rgba(ImVec4 c, float alpha) { c.w = alpha; return ImGui::GetColorU32(c); }
float rowHeight() { return ImGui::GetFrameHeight() + 6; }
// Text vertically centred in the tool row that starts at `top`.
void label(float top, const char* text, ImVec4 color = nodo::color::muted) {
    ImGui::SameLine();
    ImGui::SetCursorPosY(top + (rowHeight() - ImGui::GetTextLineHeight()) * 0.5f);
    ImGui::TextColored(color, "%s", text);
}
}
float PlayBar::height() { return rowHeight() + trackHeight + ImGui::GetStyle().ItemSpacing.y * 3; }
std::string PlayBar::clock(uint64_t tick, double step) {
    char text[48];
    std::snprintf(text, sizeof(text), "%.2f s", double(tick) * step);
    return text;
}

PlayBar::Actions PlayBar::draw(PlayController* play, const std::string& support, bool canStart, const nodo::Fonts& fonts, std::string& status) {
    Actions a;
    ImGui::Spacing();
    const float top = ImGui::GetCursorPosY();
    if (!play) {
        ImGui::BeginDisabled(!support.empty() || !canStart);
        if (nodo::tool(icon::Play, false, "Play (Cmd+P) · simulates a copy of this scene; your edits stay as they are")) a.start = true;
        ImGui::EndDisabled();
        if (!support.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", support.c_str());
        ImGui::SameLine(0, 4);
        ImGui::BeginDisabled();
        nodo::tool(icon::CaretLeft, false, "Step back");
        ImGui::SameLine(0, 4);
        nodo::tool(icon::CaretRight, false, "Step forward");
        ImGui::SameLine(0, 4);
        nodo::tool(icon::Stop, false, "Stop");
        ImGui::EndDisabled();
        label(top, support.empty() ? "Editing  ·  Play simulates a copy of the scene and records every tick" : support.c_str());
    } else {
        auto& s = play->session();
        const bool running = play->running();
        if (nodo::tool(running ? icon::Pause : icon::Play, running, running ? "Pause (Cmd+P)" : "Play (Cmd+P)")) play->toggle();
        ImGui::SameLine(0, 4);
        ImGui::BeginDisabled(s.tick() <= s.firstTick());
        if (nodo::tool(icon::CaretLeft, false, "Step back one tick (Cmd+[)")) play->stepBack();
        ImGui::EndDisabled();
        ImGui::SameLine(0, 4);
        if (nodo::tool(icon::CaretRight, false, "Step forward one tick (Cmd+])")) {
            try { play->stepForward(); } catch (const std::exception& e) { status = e.what(); }
        }
        ImGui::SameLine(0, 4);
        if (nodo::tool(icon::Stop, false, "Stop (Cmd+Shift+P) · discards the simulation and returns to the edited scene")) a.stop = true;

        char readout[96];
        std::snprintf(readout, sizeof(readout), "TICK %llu  ·  %s", static_cast<unsigned long long>(s.tick()), clock(s.tick(), s.fixedStep()).c_str());
        ImGui::SameLine(0, 16);
        ImGui::SetCursorPosY(top + (rowHeight() - ImGui::GetTextLineHeight()) * 0.5f);
        ImGui::PushFont(fonts.code);
        ImGui::TextUnformatted(readout);
        ImGui::PopFont();
        const bool behind = play->behindHead();
        const char* state = !running ? "PAUSED" : behind ? "REPLAYING" : "SIMULATING";
        ImGui::SameLine(0, 12);
        ImGui::SetCursorPosY(top + (rowHeight() - ImGui::GetTextLineHeight() - 8) * 0.5f);
        nodo::badge(state, !running ? nodo::color::muted : behind ? nodo::color::warning : nodo::color::accent);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
            ImGui::SetTooltip("%s physics · keyframe every %u ticks · keeps the newest %u ticks (%s)\n"
                              "Playing behind the newest tick replays the recording, then simulates past it.",
                              s.physicsBackend().c_str(), s.keyframeInterval(), s.historyTicks(), clock(s.historyTicks(), s.fixedStep()).c_str());
        if (behind) {
            ImGui::SameLine(0, 12);
            ImGui::SetCursorPosY(top + 3);
            char tip[160];
            std::snprintf(tip, sizeof(tip), "Discard the %llu recorded ticks after this one and simulate a new future from here",
                          static_cast<unsigned long long>(s.headTick() - s.tick()));
            if (nodo::button(icon::ArrowCounterClockwise, "Resume here", tip)) {
                const auto dropped = play->resumeHere();
                status = "Resumed from tick " + std::to_string(s.tick()) + " · discarded " + std::to_string(dropped) + " recorded ticks";
            }
        }
        // Playback rate, right-aligned.
        static const float speeds[] = {0.25f, 0.5f, 1, 2, 4};
        static const char* names[] = {"0.25×", "0.5×", "1×", "2×", "4×"};
        int current = 2;
        for (int i = 0; i < 5; ++i) if (std::fabs(play->speed() - speeds[i]) < 1e-4f) current = i;
        const float width = 76;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - width));
        ImGui::SetCursorPosY(top + 3);
        ImGui::SetNextItemWidth(width);
        if (ImGui::BeginCombo("##speed", names[current])) {
            for (int i = 0; i < 5; ++i) if (ImGui::Selectable(names[i], i == current)) play->setSpeed(speeds[i]);
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("Playback rate");
    }
    ImGui::SetCursorPosY(top + rowHeight() + ImGui::GetStyle().ItemSpacing.y);

    // Timeline track.
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float width = std::max(ImGui::GetContentRegionAvail().x, 40.0f);
    ImGui::InvisibleButton("##timeline", {width, trackHeight});
    const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 end{p.x + width, p.y + trackHeight};
    dl->AddRectFilled(p, end, ImGui::GetColorU32(nodo::color::raised), 4);
    if (!play) {
        const char* text = "The timeline records every tick while the scene plays";
        const ImVec2 t = ImGui::CalcTextSize(text);
        dl->AddText({p.x + (width - t.x) * 0.5f, p.y + (trackHeight - t.y) * 0.5f}, rgba(nodo::color::muted, 0.7f), text);
        return a;
    }
    auto& s = play->session();
    const uint64_t first = s.firstTick(), head = s.headTick(), tick = s.tick();
    const uint64_t span = std::max<uint64_t>(head - first, minimumSpan);
    const float left = p.x + trackPad, inner = width - trackPad * 2;
    auto x = [&](uint64_t t) { return left + inner * float(double(t - first) / double(span)); };
    auto at = [&](float px) {
        const double f = std::clamp(double(px - left) / double(inner), 0.0, 1.0);
        return first + uint64_t(std::llround(f * double(span)));
    };
    const float mid = p.y + trackHeight * 0.5f;
    // Recorded range, then the recorded future when the cursor is behind the head.
    dl->AddRectFilled({x(first), mid - 4}, {x(head), mid + 4}, ImGui::GetColorU32(nodo::color::selected), 2);
    if (tick < head) dl->AddRectFilled({x(tick), mid - 4}, {x(head), mid + 4}, rgba(nodo::color::warning, 0.28f), 2);
    // A mark every second (every ten once the track spans over a minute).
    const uint64_t perSecond = std::max<uint64_t>(1, uint64_t(std::llround(1.0 / std::max(s.fixedStep(), 1e-6))));
    const uint64_t every = span / perSecond > 60 ? perSecond * 10 : perSecond;
    for (uint64_t t = (first + every - 1) / every * every; t <= first + span; t += every)
        dl->AddLine({x(t), end.y - 6}, {x(t), end.y - 2}, rgba(nodo::color::muted, 0.45f));
    // Recorded pushes.
    for (const auto& e : s.events()) {
        if (e.tick < first || e.tick > head) continue;
        const float ex = x(e.tick);
        dl->AddTriangleFilled({ex - 4, p.y + 2}, {ex + 4, p.y + 2}, {ex, p.y + 8}, ImGui::GetColorU32(nodo::color::warning));
    }
    // Cursor.
    const float cx = x(tick);
    dl->AddLine({cx, p.y + 2}, {cx, end.y - 2}, ImGui::GetColorU32(nodo::color::accent), 2);
    dl->AddCircleFilled({cx, mid}, 5, ImGui::GetColorU32(nodo::color::accent));
    if (active) {
        const auto target = std::min(at(ImGui::GetIO().MousePos.x), head);
        if (target != tick) {
            try { play->seek(target); } catch (const std::exception& e) { status = e.what(); }
        } else play->pause();
    }
    if (hovered || active) {
        const auto t = at(ImGui::GetIO().MousePos.x);
        if (t > head) ImGui::SetTooltip("Tick %llu · %s · not simulated yet", static_cast<unsigned long long>(t), clock(t, s.fixedStep()).c_str());
        else ImGui::SetTooltip("Tick %llu · %s", static_cast<unsigned long long>(t), clock(t, s.fixedStep()).c_str());
    }
    return a;
}
}
