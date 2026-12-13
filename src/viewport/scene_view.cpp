// SPDX-License-Identifier: MPL-2.0
#include "scene_view.hpp"
#include "ui/phosphor.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lab {
namespace {
using math::Vec3;
namespace icon = nodo::icon;
constexpr float handlePixels = 92.0f;
const ImU32 axisColors[3] = {IM_COL32(226, 104, 104, 255), IM_COL32(140, 200, 104, 255), IM_COL32(104, 150, 232, 255)};
const ImU32 highlightColor = IM_COL32(244, 222, 160, 255);
constexpr const char* axisLetters[3] = {"X", "Y", "Z"};

ImVec2 point(const ScreenPoint& p) { return {p.x, p.y}; }
float distanceToSegment(ImVec2 p, ImVec2 a, ImVec2 b) {
    const float dx = b.x - a.x, dy = b.y - a.y, len = dx * dx + dy * dy;
    float t = len > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / len : 0;
    t = std::clamp(t, 0.0f, 1.0f);
    const float ex = a.x + dx * t - p.x, ey = a.y + dy * t - p.y;
    return std::sqrt(ex * ex + ey * ey);
}
void line(ImDrawList* dl, const View& v, Vec3 a, Vec3 b, ImU32 c, float thickness = 1.0f) {
    ScreenPoint sa{}, sb{};
    if (v.segment(a, b, sa, sb)) dl->AddLine(point(sa), point(sb), c, thickness);
}
template<class F> void arc(Vec3 center, Vec3 u, Vec3 w, float radius, float from, float to, int segments, F&& emit) {
    Vec3 previous = center + u * (radius * std::cos(from)) + w * (radius * std::sin(from));
    for (int i = 1; i <= segments; ++i) {
        const float a = from + (to - from) * float(i) / float(segments);
        const Vec3 next = center + u * (radius * std::cos(a)) + w * (radius * std::sin(a));
        emit(previous, next);
        previous = next;
    }
}
void circle(ImDrawList* dl, const View& v, Vec3 center, Vec3 u, Vec3 w, float radius, ImU32 c, float thickness = 1.0f,
            float from = 0, float to = 2 * math::pi) {
    arc(center, u, w, radius, from, to, 48, [&](Vec3 a, Vec3 b) { line(dl, v, a, b, c, thickness); });
}
Vec3 basis(int i) { Vec3 a{0, 0, 0}; a[size_t(i)] = 1; return a; }
float gizmoLength(const View& v, Vec3 origin) { return handlePixels * v.pixelSize(origin); }
ImU32 withAlpha(ImU32 c, int alpha) { return (c & ~IM_COL32_A_MASK) | (ImU32(alpha) << IM_COL32_A_SHIFT); }
float boundingRadius(const std::optional<PhysicsBody>& body) {
    if (!body) return 0.5f;
    const auto& d = body->dimensions;
    if (body->shape == ColliderShape::Sphere) return d[0];
    if (body->shape == ColliderShape::Capsule) return d[0] + d[1];
    return math::length(d);
}
void drawGrid(ImDrawList* dl, const View& v) {
    const auto& cam = v.camera();
    const float step = std::pow(10.0f, std::floor(std::log10(std::max(cam.distance, 0.05f) / 2.5f)));
    const int lines = 30;
    const float cx = std::round(cam.target[0] / step), cz = std::round(cam.target[2] / step);
    const ImU32 minor = IM_COL32(255, 255, 255, 16), major = IM_COL32(255, 255, 255, 34);
    for (int i = -lines; i <= lines; ++i) {
        const float x = (cx + float(i)) * step, z = (cz + float(i)) * step;
        const float x0 = (cx - lines) * step, x1 = (cx + lines) * step, z0 = (cz - lines) * step, z1 = (cz + lines) * step;
        const bool majorX = std::fmod(std::fabs(cx + float(i)), 10.0f) < 0.5f, majorZ = std::fmod(std::fabs(cz + float(i)), 10.0f) < 0.5f;
        if (std::fabs(x) > step * 0.25f) line(dl, v, {x, 0, z0}, {x, 0, z1}, majorX ? major : minor);
        if (std::fabs(z) > step * 0.25f) line(dl, v, {x0, 0, z}, {x1, 0, z}, majorZ ? major : minor);
    }
    const float reach = (lines + std::max(std::fabs(cx), std::fabs(cz))) * step;
    line(dl, v, {-reach, 0, 0}, {reach, 0, 0}, withAlpha(axisColors[0], 150), 1.5f);
    line(dl, v, {0, 0, -reach}, {0, 0, reach}, withAlpha(axisColors[2], 150), 1.5f);
}
void orientation(ImDrawList* dl, const View& v, ImVec2 origin, const nodo::Fonts& fonts) {
    for (int i = 0; i < 3; ++i) {
        const Vec3 a = basis(i);
        const ImVec2 tip{origin.x + math::dot(a, v.right()) * 22, origin.y - math::dot(a, v.up()) * 22};
        dl->AddLine(origin, tip, axisColors[i], 2.0f);
        dl->AddText(fonts.micro, 13, {tip.x + 2, tip.y - 7}, axisColors[i], axisLetters[i]);
    }
}
}

math::Vec3 SceneView::placement() const {
    Vec3 p = camera.target;
    if (snap.enabled) for (auto& v : p) v = math::snap(v, snap.move);
    return p;
}
void SceneView::cancel(SceneDocument* doc) {
    if (drag_ && doc) {
        try { doc->preview(drag_->entity(), drag_->before()); } catch (...) {}
    }
    drag_.reset();
}
void SceneView::refresh(SceneDocument& doc) {
    if (cachedDoc_ == &doc && cachedRevision_ == doc.revision()) return;
    if (cachedDoc_ != &doc) drag_.reset();
    cachedDoc_ = &doc;
    cachedRevision_ = doc.revision();
    items_.clear();
    lookup_.clear();
    const auto& world = doc.world();
    for (const auto& [guid, node] : doc.index().nodes) {
        if (!world.exists(guid)) continue;
        try { items_.push_back({guid, node.parent, world.worldTransform(guid), world.physics(guid)}); } catch (...) {}
    }
    lookup_.clear();
    for (size_t i = 0; i < items_.size(); ++i) lookup_[items_[i].guid] = i;
}
void SceneView::frameSelection(SceneDocument& doc) {
    refresh(doc);
    for (const auto& item : items_) if (item.guid == doc.selection()) {
        camera.target = item.world.position;
        camera.distance = std::clamp(boundingRadius(item.body) * 5.0f, 1.5f, 500.0f);
    }
}
void SceneView::frameAll(SceneDocument& doc) {
    refresh(doc);
    if (items_.empty()) { camera.target = {0, 0, 0}; camera.distance = 9; return; }
    Vec3 low = items_.front().world.position, high = low;
    for (const auto& item : items_) for (size_t i = 0; i < 3; ++i) {
        const float r = boundingRadius(item.body);
        low[i] = std::min(low[i], item.world.position[i] - r);
        high[i] = std::max(high[i], item.world.position[i] + r);
    }
    camera.target = (low + high) * 0.5f;
    camera.distance = std::clamp(math::length(high - low) * 1.4f, 3.0f, 2000.0f);
}
void SceneView::toolbar(SceneDocument* doc) {
    ImGui::BeginDisabled(doc && doc->readOnly());
    auto choose = [&](const char* glyph, Tool value, const char* tip) {
        if (nodo::tool(glyph, tool == value, tip)) tool = value;
        ImGui::SameLine(0, 4);
    };
    choose(icon::Cursor, Tool::Select, "Select (Q)");
    choose(icon::ArrowsOutCardinal, Tool::Move, "Move (W)");
    choose(icon::ArrowClockwise, Tool::Rotate, "Rotate (E)");
    choose(icon::ArrowsOut, Tool::Scale, "Scale (R)");
    ImGui::SameLine(0, 16);
    if (nodo::tool(icon::Magnet, snap.enabled, "Snap to the grid and to increments. Hold Ctrl or Cmd while dragging to invert.")) snap.enabled = !snap.enabled;
    ImGui::SameLine(0, 4);
    if (nodo::tool(icon::DotsThree, false, "Snap increments")) ImGui::OpenPopup("snap-increments");
    if (ImGui::BeginPopup("snap-increments")) {
        ImGui::SetNextItemWidth(140); ImGui::DragFloat("Move (m)", &snap.move, 0.01f, 0.001f, 100.0f, "%.3f");
        ImGui::SetNextItemWidth(140); ImGui::DragFloat("Rotate (°)", &snap.rotateDegrees, 0.5f, 0.1f, 180.0f, "%.1f");
        ImGui::SetNextItemWidth(140); ImGui::DragFloat("Scale", &snap.scale, 0.01f, 0.001f, 10.0f, "%.3f");
        snap.move = std::max(snap.move, 0.001f); snap.rotateDegrees = std::max(snap.rotateDegrees, 0.1f); snap.scale = std::max(snap.scale, 0.001f);
        ImGui::EndPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0, 16);
    ImGui::BeginDisabled(!doc || doc->selection().null());
    if (nodo::tool(icon::FrameCorners, false, "Frame selection (F)") && doc) frameSelection(*doc);
    ImGui::EndDisabled();
    ImGui::SameLine(0, 4);
    ImGui::BeginDisabled(!doc);
    if (nodo::tool(icon::SquaresFour, false, "Frame all (Home)") && doc) frameAll(*doc);
    ImGui::EndDisabled();
}
int SceneView::hitHandle(const View& v, const Transform& world, ImVec2 mouse) const {
    if (tool == Tool::Select) return -1;
    const auto o = v.project(world.position);
    if (!o) return -1;
    if (tool != Tool::Rotate && std::hypot(mouse.x - o->x, mouse.y - o->y) < 9.0f) return gizmo::Free;
    const float length = gizmoLength(v, world.position);
    int best = -1;
    float bestDistance = 8.0f;
    for (int i = 0; i < 3; ++i) {
        const Vec3 axis = gizmo::axisDirection(tool, i, world);
        float d = 1e9f;
        if (tool == Tool::Rotate) {
            const Vec3 u = basis((i + 1) % 3), w = basis((i + 2) % 3);
            arc(world.position, u, w, length, 0, 2 * math::pi, 48, [&](Vec3 a, Vec3 b) {
                ScreenPoint sa{}, sb{};
                if (v.segment(a, b, sa, sb)) d = std::min(d, distanceToSegment(mouse, point(sa), point(sb)));
            });
        } else {
            ScreenPoint sa{}, sb{};
            if (v.segment(world.position, world.position + axis * length, sa, sb)) d = distanceToSegment(mouse, point(sa), point(sb));
        }
        if (d < bestDistance) { bestDistance = d; best = i; }
    }
    return best;
}
Guid SceneView::pick(SceneDocument& doc, const View& v, ImVec2 mouse) const {
    const Ray ray = v.ray(mouse.x, mouse.y);
    Guid best;
    float bestDistance = 1e30f;
    try {
        if (auto hit = doc.world().pick(ray.origin, ray.direction, 100000.0f)) { best = hit->guid; bestDistance = hit->distance; }
    } catch (...) {}
    // Entities without colliders are picked by their on-screen marker.
    for (const auto& item : items_) {
        if (item.body) continue;
        const auto s = v.project(item.world.position);
        if (!s || std::hypot(mouse.x - s->x, mouse.y - s->y) > 9.0f) continue;
        const float d = math::length(item.world.position - ray.origin);
        if (d < bestDistance) { bestDistance = d; best = item.guid; }
    }
    return best;
}
void SceneView::drawEntity(ImDrawList* dl, const View& v, const Item& item, ImU32 color) const {
    const auto& w = item.world;
    auto at = [&](Vec3 local) { return w.position + math::rotate(w.rotation, local); };
    if (!item.body) {
        const float l = 18.0f * v.pixelSize(w.position);
        for (int i = 0; i < 3; ++i) line(dl, v, w.position - math::rotate(w.rotation, basis(i)) * l, at(basis(i) * l), color, 1.5f);
        if (auto s = v.project(w.position)) dl->AddCircleFilled(point(*s), 3.0f, color);
        return;
    }
    const auto d = item.body->dimensions;
    const Vec3 x = math::rotate(w.rotation, {1, 0, 0}), y = math::rotate(w.rotation, {0, 1, 0}), z = math::rotate(w.rotation, {0, 0, 1});
    if (item.body->shape == ColliderShape::Sphere) {
        circle(dl, v, w.position, x, y, d[0], color); circle(dl, v, w.position, y, z, d[0], color); circle(dl, v, w.position, z, x, d[0], color);
    } else if (item.body->shape == ColliderShape::Capsule) {
        const float r = d[0], h = d[1];
        const Vec3 top = w.position + y * h, bottom = w.position - y * h;
        circle(dl, v, top, x, z, r, color); circle(dl, v, bottom, x, z, r, color);
        for (Vec3 side : {x, z, -x, -z}) line(dl, v, top + side * r, bottom + side * r, color);
        for (Vec3 side : {x, z}) {
            circle(dl, v, top, side, y, r, color, 1.0f, 0, math::pi);
            circle(dl, v, bottom, side, y, r, color, 1.0f, math::pi, 2 * math::pi);
        }
    } else {
        // Boxes, and the dimensions AABB that SAGE picking uses for other shapes.
        Vec3 corners[8];
        for (int i = 0; i < 8; ++i) corners[i] = at({i & 1 ? d[0] : -d[0], i & 2 ? d[1] : -d[1], i & 4 ? d[2] : -d[2]});
        for (int i = 0; i < 8; ++i) for (int bit : {1, 2, 4}) if (!(i & bit)) line(dl, v, corners[i], corners[i | bit], color);
    }
    if (auto s = v.project(w.position)) dl->AddCircleFilled(point(*s), 2.0f, color);
}
void SceneView::drawGizmo(ImDrawList* dl, const View& v, const Transform& world, int highlight) const {
    if (tool == Tool::Select) return;
    const auto o = v.project(world.position);
    if (!o) return;
    const float length = gizmoLength(v, world.position);
    for (int i = 0; i < 3; ++i) {
        const ImU32 c = highlight == i ? highlightColor : (drag_ ? withAlpha(axisColors[i], 90) : axisColors[i]);
        const Vec3 axis = gizmo::axisDirection(tool, i, world);
        if (tool == Tool::Rotate) {
            circle(dl, v, world.position, basis((i + 1) % 3), basis((i + 2) % 3), length, c, highlight == i ? 3.0f : 2.0f);
            continue;
        }
        ScreenPoint a{}, b{};
        if (!v.segment(world.position, world.position + axis * length, a, b)) continue;
        dl->AddLine(point(a), point(b), c, highlight == i ? 3.0f : 2.0f);
        float dx = b.x - a.x, dy = b.y - a.y;
        const float n = std::max(std::hypot(dx, dy), 1e-3f);
        dx /= n; dy /= n;
        if (tool == Tool::Move) dl->AddTriangleFilled({b.x + dx * 10, b.y + dy * 10}, {b.x - dy * 5, b.y + dx * 5}, {b.x + dy * 5, b.y - dx * 5}, c);
        else dl->AddRectFilled({b.x - 4.5f, b.y - 4.5f}, {b.x + 4.5f, b.y + 4.5f}, c);
        dl->AddText({b.x + dx * 16 - 4, b.y + dy * 16 - 8}, c, axisLetters[i]);
    }
    if (tool != Tool::Rotate) {
        const ImU32 c = highlight == gizmo::Free ? highlightColor : IM_COL32(224, 232, 230, drag_ ? 90 : 220);
        dl->AddRect({o->x - 6, o->y - 6}, {o->x + 6, o->y + 6}, c, 1.0f, 0, highlight == gizmo::Free ? 2.5f : 1.5f);
    }
}
ImVec2 SceneView::draw(SceneDocument* doc, ImTextureID background, const nodo::Fonts& fonts, std::string& status, float footer) {
    auto& io = ImGui::GetIO();
    toolbar(doc);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImVec2 size = ImGui::GetContentRegionAvail();
    size.y -= footer;
    size.x = std::max(size.x, 1.0f); size.y = std::max(size.y, 1.0f);
    const ImVec2 end{pos.x + size.x, pos.y + size.y};
    inputBounds = {pos.x, pos.y, size.x, size.y};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (background) dl->AddImage(background, pos, end);
    else dl->AddRectFilled(pos, end, ImGui::GetColorU32(nodo::color::canvas));
    ImGui::InvisibleButton("##scene-canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    const bool leftClicked = !gameInputCaptured && ImGui::IsItemClicked(ImGuiMouseButton_Left);
    dl->PushClipRect(pos, end, true);
    const ImVec2 mouse = io.MousePos;

    // Camera: middle drag or Alt+left drag orbits; add Shift to pan; the wheel zooms.
    if (!gameInputCaptured && active && !drag_) {
        const bool navigate = ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0) || (io.KeyAlt && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0));
        if (navigate && io.KeyShift) {
            const View now(camera, pos.x, pos.y, size.x, size.y);
            const float pixel = now.pixelSize(camera.target);
            camera.target = camera.target - now.right() * (io.MouseDelta.x * pixel) + now.up() * (io.MouseDelta.y * pixel);
        } else if (navigate) camera.orbit(io.MouseDelta.x * 0.008f, io.MouseDelta.y * 0.008f);
    }
    if (!gameInputCaptured && hovered && !drag_) {
        if (io.MouseWheel != 0) camera.zoom(io.MouseWheel);
        if (io.MouseWheelH != 0) camera.orbit(-io.MouseWheelH * 0.05f, 0);
    }
    const View view(camera, pos.x, pos.y, size.x, size.y);
    drawGrid(dl, view);
    if (!doc) {
        const char* text = "Open a scene from the Assets pane, or create one with File → New scene.";
        const ImVec2 t = ImGui::CalcTextSize(text);
        dl->AddText({pos.x + (size.x - t.x) * 0.5f, pos.y + (size.y - t.y) * 0.5f}, ImGui::GetColorU32(nodo::color::muted), text);
        orientation(dl, view, {pos.x + 34, end.y - 34}, fonts);
        dl->PopClipRect();
        return size;
    }
    refresh(*doc);
    const bool editable = !doc->readOnly(); // a playing scene is shown, picked and framed, never edited
    if (!editable && drag_) cancel(doc);
    const Item* selected = nullptr;
    for (const auto& item : items_) if (item.guid == doc->selection()) selected = &item;

    if (!gameInputCaptured && !io.WantTextInput && (hovered || focused) && !drag_ &&
        io.KeyMods == ImGuiMod_None) {
        if (ImGui::IsKeyPressed(ImGuiKey_Q, false)) tool = Tool::Select;
        if (ImGui::IsKeyPressed(ImGuiKey_W, false)) tool = Tool::Move;
        if (ImGui::IsKeyPressed(ImGuiKey_E, false)) tool = Tool::Rotate;
        if (ImGui::IsKeyPressed(ImGuiKey_R, false)) tool = Tool::Scale;
        if (ImGui::IsKeyPressed(ImGuiKey_F, false) && selected) frameSelection(*doc);
        if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) frameAll(*doc);
        if (editable && (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false)) && selected) deleteRequested_ = true;
    }
    if (!drag_) hoverHandle_ = hovered && selected && editable ? hitHandle(view, selected->world, mouse) : -1;
    if (leftClicked && !io.KeyAlt && !drag_) {
        if (hoverHandle_ >= 0 && selected) {
            try {
                const Guid parent = doc->world().parent(selected->guid);
                drag_.emplace(tool, hoverHandle_, selected->guid, doc->world().transform(selected->guid),
                              parent.null() ? Transform{} : doc->world().worldTransform(parent), selected->world, view, mouse.x, mouse.y);
            } catch (const std::exception& e) { status = e.what(); }
        } else doc->select(pick(*doc, view, mouse));
    }
    if (drag_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            cancel(doc);
            status = "Transform cancelled.";
        } else if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            try { doc->preview(drag_->entity(), drag_->update(view, mouse.x, mouse.y, snap, io.KeyCtrl || io.KeySuper)); }
            catch (const std::exception& e) { status = e.what(); cancel(doc); }
        } else {
            // Release: one journal entry for the whole drag, or nothing if it did not move.
            try {
                const auto now = doc->world().transform(drag_->entity());
                const auto& before = drag_->before();
                if (now && !sameTransform(*now, before.value_or(Transform{}))) {
                    doc->record(transformCommand(drag_->entity(), before, now, drag_->commandName()));
                    status = std::string(drag_->commandName()) + " · " + drag_->readout();
                } else doc->preview(drag_->entity(), before);
            } catch (const std::exception& e) { status = e.what(); }
            drag_.reset();
        }
        refresh(*doc);
        selected = nullptr;
        for (const auto& item : items_) if (item.guid == doc->selection()) selected = &item;
    }

    // Overlay: relationship lines, entity proxies, selection, gizmo.
    const ImU32 normal = ImGui::GetColorU32(nodo::color::muted), accent = ImGui::GetColorU32(nodo::color::accent);
    for (const auto& item : items_) {
        auto parent = item.parent.null() ? lookup_.end() : lookup_.find(item.parent);
        if (parent != lookup_.end()) line(dl, view, item.world.position, items_[parent->second].world.position, IM_COL32(156, 171, 166, 70));
    }
    for (const auto& item : items_) if (&item != selected) drawEntity(dl, view, item, withAlpha(normal, 210));
    if (selected) {
        drawEntity(dl, view, *selected, accent);
        if (auto s = view.project(selected->world.position)) {
            const auto label = doc->displayName(selected->guid);
            dl->AddText(fonts.body, 16, {s->x + 10, s->y + 8}, accent, label.c_str());
        }
        if (editable) drawGizmo(dl, view, selected->world, drag_ ? drag_->handle() : hoverHandle_);
    }
    const char* toolName = tool == Tool::Select ? "Select" : tool == Tool::Move ? "Move" : tool == Tool::Rotate ? "Rotate" : "Scale";
    char overlay[160];
    if (drag_) std::snprintf(overlay, sizeof(overlay), "%s  ·  %s", toolName, drag_->readout().c_str());
    else if (snap.enabled) std::snprintf(overlay, sizeof(overlay), "%s  ·  snap %.2f m / %.0f° / %.2f", toolName, double(snap.move), double(snap.rotateDegrees), double(snap.scale));
    else if (!editable) std::snprintf(overlay, sizeof(overlay), "Playing  ·  read-only");
    else std::snprintf(overlay, sizeof(overlay), "%s", toolName);
    if (gameInputCaptured)
        std::snprintf(overlay, sizeof(overlay), "GAME INPUT  ·  ESC to release");
    dl->AddText(fonts.micro, 13, {pos.x + 12, pos.y + 10}, ImGui::GetColorU32(nodo::color::muted), overlay);
    char count[48];
    std::snprintf(count, sizeof(count), "%zu entities", items_.size());
    const ImVec2 cs = fonts.micro ? fonts.micro->CalcTextSizeA(13, FLT_MAX, 0, count) : ImGui::CalcTextSize(count);
    dl->AddText(fonts.micro, 13, {end.x - cs.x - 12, end.y - cs.y - 10}, ImGui::GetColorU32(nodo::color::muted), count);
    orientation(dl, view, {pos.x + 34, end.y - 34}, fonts);
    if (!editable) {
        auto frame = nodo::color::warning;
        frame.w = 0.55f;
        dl->AddRect({pos.x + 1, pos.y + 1}, {end.x - 1, end.y - 1}, ImGui::GetColorU32(frame), 0.0f, ImDrawFlags_None, 2.0f);
    }
    dl->PopClipRect();
    return size;
}
}
