// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "engine/scene.hpp"
#include "viewport/camera.hpp"
#include <optional>
#include <string>

namespace lab {
enum class Tool { Select, Move, Rotate, Scale };
struct Snap {
    bool enabled = false;
    float move = 0.25f, rotateDegrees = 15.0f, scale = 0.1f;
};
namespace gizmo {
constexpr int Free = 3; // handle index: 0..2 are X/Y/Z, Free is view-plane move or uniform scale
std::optional<float> axisParameter(math::Vec3 origin, math::Vec3 axis, const Ray& ray);
std::optional<math::Vec3> planeHit(math::Vec3 origin, math::Vec3 normal, const Ray& ray);
math::Vec3 axisDirection(Tool tool, int handle, const Transform& world); // world axes for move/rotate, local for scale

// One drag of a transform handle. Positions snap to absolute grid values,
// rotation snaps in increments from the starting orientation and scale snaps
// its resulting values. The entity's rotation/scale stay bit-exact while moving
// (and position while rotating/scaling), so an edit never adds float drift.
class Drag {
public:
    Drag(Tool tool, int handle, Guid entity, std::optional<Transform> before, const Transform& parentWorld,
         const Transform& startWorld, const View& view, float mouseX, float mouseY);
    Transform update(const View& view, float mouseX, float mouseY, const Snap& snap, bool invertSnap);
    Tool tool() const { return tool_; }
    int handle() const { return handle_; }
    Guid entity() const { return entity_; }
    const std::optional<Transform>& before() const { return before_; }
    const std::string& readout() const { return readout_; }
    const char* commandName() const { return tool_ == Tool::Move ? "Move" : tool_ == Tool::Rotate ? "Rotate" : "Scale"; }
private:
    Tool tool_;
    int handle_;
    Guid entity_;
    std::optional<Transform> before_;
    Transform start_, parentWorld_, startWorld_;
    math::Vec3 axis_{}, planeNormal_{}, startHit_{};
    float startParam_ = 0, startMouseX_, startMouseY_, lastAngle_ = 0, angle_ = 0;
    std::string readout_;
};
}
}
