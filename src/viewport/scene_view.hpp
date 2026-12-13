// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "imgui.h"
#include "input/game_input.hpp"
#include "project/scene_document.hpp"
#include "ui/nodo.hpp"
#include "viewport/gizmo.hpp"
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lab {
// The scene viewport: tool row, editor overlay (grid, entity proxies, gizmo),
// camera navigation, picking and transform drags. The engine image, when one
// is attached, is drawn underneath the overlay.
class SceneView {
public:
    Camera camera;
    Tool tool = Tool::Move;
    Snap snap;
    bool gameInputCaptured = false;
    InputRect inputBounds;
    // Draws into the current window, leaving `footer` points below the canvas;
    // returns the canvas size in points. Read-only documents get no gizmo.
    ImVec2 draw(SceneDocument* doc, ImTextureID background, const nodo::Fonts& fonts, std::string& status, float footer = 0);
    bool dragging() const { return drag_.has_value(); }
    void cancel(SceneDocument* doc);
    void frameSelection(SceneDocument& doc);
    void frameAll(SceneDocument& doc);
    bool takeDeleteRequest() { const bool r = deleteRequested_; deleteRequested_ = false; return r; }
    // Forget cached state when a scene opens or closes (any drag must already be cancelled).
    void reset() { drag_.reset(); items_.clear(); lookup_.clear(); cachedDoc_ = nullptr; cachedRevision_ = 0; hoverHandle_ = -1; deleteRequested_ = false; }
    // Where new entities appear: the orbit target, on the grid when snapping.
    math::Vec3 placement() const;

private:
    struct Item { Guid guid, parent; Transform world; std::optional<PhysicsBody> body; };
    std::optional<gizmo::Drag> drag_;
    std::vector<Item> items_;
    std::map<Guid, size_t> lookup_;
    uint64_t cachedRevision_ = 0;
    const SceneDocument* cachedDoc_ = nullptr;
    int hoverHandle_ = -1;
    bool deleteRequested_ = false;
    void refresh(SceneDocument& doc);
    void toolbar(SceneDocument* doc);
    int hitHandle(const View& view, const Transform& world, ImVec2 mouse) const;
    Guid pick(SceneDocument& doc, const View& view, ImVec2 mouse) const;
    void drawEntity(ImDrawList* dl, const View& view, const Item& item, ImU32 color) const;
    void drawGizmo(ImDrawList* dl, const View& view, const Transform& world, int highlight) const;
};
}
