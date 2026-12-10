// SPDX-License-Identifier: MPL-2.0
// Viewport math regressions: TRS composition, Euler round trips, camera
// projection/unprojection and gizmo drags (axis move, rotate direction, scale, snapping).
#include "viewport/camera.hpp"
#include "viewport/gizmo.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
using namespace lab;
#define CHECK(x) do { if (!(x)) throw std::runtime_error("Failed line " + std::to_string(__LINE__) + ": " #x); } while (0)
namespace {
bool near(float a, float b, float e = 1e-4f) { return std::fabs(a - b) <= e; }
bool near(math::Vec3 a, math::Vec3 b, float e = 1e-4f) { return math::length(a - b) <= e; }
bool nearQ(math::Quat a, math::Quat b, float e = 1e-5f) {
    return std::fabs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]) >= 1 - e;
}
float degrees(float r) { return r * 180.0f / math::pi; }
float radians(float d) { return d * math::pi / 180.0f; }

void trs() {
    using namespace math;
    // rotate() matches the right-handed convention: +90° about Y takes +X to -Z.
    CHECK(near(rotate(axisAngle({0, 1, 0}, pi / 2), {1, 0, 0}), {0, 0, -1}));
    CHECK(near(rotate(axisAngle({0, 0, 1}, pi / 2), {1, 0, 0}), {0, 1, 0}));
    const Trs parent{{1, 2, 3}, axisAngle({0, 1, 0}, 0.7f), {2, 2, 2}};
    const Trs child{{0.5f, -1, 4}, axisAngle(normalize(Vec3{1, 1, 0}), 0.3f), {1, 0.5f, 3}};
    const Trs world = compose(parent, child);
    // Matches sage_transform_mul: position scales and rotates through the parent.
    CHECK(near(world.position, parent.position + rotate(parent.rotation, mul(parent.scale, child.position))));
    const Trs back = relativeTo(parent, world);
    CHECK(near(back.position, child.position) && nearQ(back.rotation, child.rotation) && near(back.scale, child.scale));
    CHECK(near(localPosition(parent, world.position), child.position));
    // A zero-scale parent does not produce NaNs.
    const Trs flat{{0, 0, 0}, identity(), {0, 1, 1}};
    for (float v : relativeTo(flat, world).position) CHECK(std::isfinite(v));
    CHECK(near(snap(0.37f, 0.25f), 0.25f) && near(snap(-0.38f, 0.25f), -0.5f) && snap(1.3f, 0) == 1.3f);
}

void euler() {
    using namespace math;
    for (float x : {-170.0f, -45.0f, 0.0f, 30.0f, 120.0f})
        for (float y : {-80.0f, -10.0f, 0.0f, 60.0f, 85.0f})
            for (float z : {-135.0f, 0.0f, 15.0f, 179.0f}) {
                const Vec3 r{radians(x), radians(y), radians(z)};
                const Quat q = fromEuler(r);
                CHECK(near(toEuler(q), r, 1e-3f));
                // extrinsic X, then Y, then Z
                const Vec3 v{0.3f, -0.7f, 1.1f};
                const Vec3 stepwise = rotate(axisAngle({0, 0, 1}, r[2]), rotate(axisAngle({0, 1, 0}, r[1]), rotate(axisAngle({1, 0, 0}, r[0]), v)));
                CHECK(near(rotate(q, v), stepwise));
            }
    // Gimbal lock still yields an equivalent rotation, with X folded into Z.
    for (float pitch : {90.0f, -90.0f}) {
        const Quat locked = fromEuler({radians(20), radians(pitch), radians(40)});
        const Vec3 e = toEuler(locked);
        CHECK(e[0] == 0 && near(std::fabs(degrees(e[1])), 90, 0.1f));
        CHECK(nearQ(fromEuler(e), locked, 1e-6f));
    }
}

void camera() {
    Camera c;
    c.target = {1, 0, -2};
    const View view(c, 100, 50, 800, 600);
    // The target projects to the centre of the rectangle.
    const auto centre = view.project(c.target);
    CHECK(centre && near(centre->x, 500, 0.01f) && near(centre->y, 350, 0.01f) && near(centre->depth, c.distance, 1e-3f));
    // Up in the world is up on screen; camera right is right on screen.
    CHECK(view.project(c.target + math::Vec3{0, 1, 0})->y < 350);
    CHECK(view.project(c.target + view.right())->x > 500);
    // Behind the camera does not project.
    CHECK(!view.project(view.eye() - view.forward()));
    // ray() inverts project() across the viewport.
    for (math::Vec3 p : {math::Vec3{0, 0, 0}, math::Vec3{3, 1, -4}, math::Vec3{-2, 2.5f, 1}}) {
        const auto s = view.project(p);
        CHECK(s);
        const Ray r = view.ray(s->x, s->y);
        const auto closest = r.origin + r.direction * math::dot(p - r.origin, r.direction);
        CHECK(near(closest, p, 1e-3f));
    }
    // Near-plane clipping keeps the visible part of a segment.
    ScreenPoint a{}, b{};
    CHECK(view.segment(c.target, view.eye() - view.forward() * 5, a, b));
    CHECK(near(a.x, 500, 0.01f) && near(b.depth, View::nearPlane, 1e-4f));
    CHECK(!view.segment(view.eye() - view.forward(), view.eye() - view.forward() * 2, a, b));
    // One pixel at the target spans its share of the vertical field of view.
    CHECK(near(view.pixelSize(c.target) * 600, 2 * c.distance * std::tan(c.fovY / 2), 1e-3f));
    Camera z;
    z.zoom(100); CHECK(z.distance >= 0.05f);
    z.orbit(0, 10); CHECK(z.pitch <= 1.55f);
}

// Screen position of a world point.
ScreenPoint at(const View& v, math::Vec3 p) { return *v.project(p); }

void moveDrag() {
    Camera c;
    c.target = {12, 1, 0};
    const View view(c, 0, 0, 1000, 700);
    const Transform parent{{10, 0, 0}, math::identity(), {2, 2, 2}};
    const Transform local{{1, 0.5f, 0}, math::axisAngle({0, 1, 0}, 0.3f), {1, 1, 1}};
    const Transform world = math::compose(parent, local);
    const auto start = at(view, world.position);
    gizmo::Drag drag(Tool::Move, 0, Guid{1, 1}, local, parent, world, view, start.x, start.y);
    // Drag to where world +1.6 X projects: the entity moves exactly 1.6 m in world X.
    const auto goal = at(view, world.position + math::Vec3{1.6f, 0, 0});
    const Transform moved = drag.update(view, goal.x, goal.y, Snap{}, false);
    CHECK(near(math::compose(parent, moved).position, world.position + math::Vec3{1.6f, 0, 0}, 1e-3f));
    CHECK(moved.rotation == local.rotation && moved.scale == local.scale); // untouched bits
    // Absolute snapping in world space; Ctrl inverts it.
    Snap snap; snap.enabled = true; snap.move = 0.5f;
    const Transform snapped = drag.update(view, goal.x, goal.y, snap, false);
    const float x = math::compose(parent, snapped).position[0];
    CHECK(near(x, std::round(x / 0.5f) * 0.5f, 1e-4f));
    CHECK(near(drag.update(view, goal.x, goal.y, snap, true).position, moved.position, 1e-5f));
    CHECK(drag.readout().find("along X") != std::string::npos && std::string(drag.commandName()) == "Move");
    // Mouse moves perpendicular to the axis do not move off it.
    const Transform sideways = drag.update(view, goal.x, goal.y + 80, Snap{}, false);
    const auto sw = math::compose(parent, sideways).position;
    CHECK(near(sw[1], world.position[1], 1e-4f) && near(sw[2], world.position[2], 1e-4f));
    // View-plane move follows the cursor.
    gizmo::Drag free(Tool::Move, gizmo::Free, Guid{1, 1}, local, parent, world, view, start.x, start.y);
    const Transform f = free.update(view, start.x + 40, start.y - 25, Snap{}, false);
    const auto fs = at(view, math::compose(parent, f).position);
    CHECK(near(fs.x, start.x + 40, 0.05f) && near(fs.y, start.y - 25, 0.05f));
    // Returning to the start reproduces the original transform.
    CHECK(near(drag.update(view, start.x, start.y, Snap{}, false).position, local.position, 1e-4f));
}

void rotateDrag() {
    Camera c; // looks down from +X/+Y/+Z, so +Y faces the viewer
    const View view(c, 0, 0, 1000, 700);
    const Transform world{{0, 0, 0}, math::identity(), {1, 1, 1}};
    const auto o = at(view, world.position);
    gizmo::Drag drag(Tool::Rotate, 1, Guid{1, 1}, world, Transform{}, world, view, o.x + 100, o.y);
    // Counter-clockwise on screen (screen y is down) about an axis facing the viewer is a positive turn.
    const float step = radians(30);
    const Transform r = drag.update(view, o.x + 100 * std::cos(step), o.y - 100 * std::sin(step), Snap{}, false);
    const auto e = math::toEuler(r.rotation);
    CHECK(near(degrees(e[1]), 30, 0.05f) && near(e[0], 0, 1e-4f) && near(e[2], 0, 1e-4f));
    CHECK(r.position == world.position && r.scale == world.scale);
    // Accumulates past 180° without wrapping back.
    for (int deg = 60; deg <= 270; deg += 30)
        drag.update(view, o.x + 100 * std::cos(radians(float(deg))), o.y - 100 * std::sin(radians(float(deg))), Snap{}, false);
    CHECK(drag.readout().find("+270.0") != std::string::npos);
    // Increment snapping.
    Snap snap; snap.enabled = true; snap.rotateDegrees = 45;
    const Transform s = drag.update(view, o.x + 100 * std::cos(step), o.y - 100 * std::sin(step), snap, false);
    CHECK(drag.readout().find("+405.0") != std::string::npos);
    CHECK(nearQ(s.rotation, math::axisAngle({0, 1, 0}, radians(45))));
    // Under a rotated parent the world rotation is applied, then made local.
    const Transform parent{{0, 0, 0}, math::axisAngle({1, 0, 0}, 0.5f), {1, 1, 1}};
    gizmo::Drag child(Tool::Rotate, 1, Guid{1, 1}, Transform{}, parent, parent, view, o.x + 100, o.y);
    const Transform cr = child.update(view, o.x + 100 * std::cos(step), o.y - 100 * std::sin(step), Snap{}, false);
    CHECK(nearQ(math::compose(parent, cr).rotation, math::axisAngle({0, 1, 0}, step) * parent.rotation));
}

void scaleDrag() {
    Camera c;
    const View view(c, 0, 0, 1000, 700);
    const Transform world{{0, 0, 0}, math::axisAngle({0, 1, 0}, 0.6f), {2, 1, 1}};
    const math::Vec3 axis = gizmo::axisDirection(Tool::Scale, 0, world);
    CHECK(near(axis, math::rotate(world.rotation, {1, 0, 0}))); // local axis
    CHECK(near(gizmo::axisDirection(Tool::Move, 0, world), {1, 0, 0}));     // world axis
    const auto from = at(view, axis * 1.0f), to = at(view, axis * 1.5f);
    gizmo::Drag drag(Tool::Scale, 0, Guid{1, 1}, world, Transform{}, world, view, from.x, from.y);
    const Transform s = drag.update(view, to.x, to.y, Snap{}, false);
    CHECK(near(s.scale[0], 3.0f, 2e-3f) && s.scale[1] == 1 && s.scale[2] == 1 && s.rotation == world.rotation);
    Snap snap; snap.enabled = true; snap.scale = 0.25f;
    CHECK(near(drag.update(view, to.x, to.y, snap, false).scale[0], 3.0f));
    // Dragging through the origin never reaches zero scale.
    const auto origin = at(view, {0, 0, 0});
    CHECK(std::fabs(drag.update(view, origin.x, origin.y, Snap{}, false).scale[0]) >= 0.001f);
    // Uniform scale grows right/up and keeps proportions.
    gizmo::Drag uniform(Tool::Scale, gizmo::Free, Guid{1, 1}, world, Transform{}, world, view, 500, 350);
    const Transform u = uniform.update(view, 575, 350, Snap{}, false);
    CHECK(near(u.scale[0], 3.0f) && near(u.scale[1], 1.5f) && near(u.scale[2], 1.5f));
    // Missing transforms start from identity.
    gizmo::Drag none(Tool::Scale, gizmo::Free, Guid{1, 1}, std::nullopt, Transform{}, Transform{}, view, 500, 350);
    CHECK(near(none.update(view, 650, 350, Snap{}, false).scale, {2, 2, 2}));
    CHECK(!none.before());
}

void helpers() {
    // A ray straight down an axis has no closest point on it.
    CHECK(!gizmo::axisParameter({0, 0, 0}, {0, 0, 1}, Ray{{0, 0, 5}, {0, 0, -1}}));
    CHECK(near(*gizmo::axisParameter({0, 0, 0}, {1, 0, 0}, Ray{{2, 5, 0}, {0, -1, 0}}), 2));
    CHECK(near(*gizmo::planeHit({0, 0, 0}, {0, 1, 0}, Ray{{1, 4, 2}, {0, -1, 0}}), {1, 0, 2}));
    CHECK(!gizmo::planeHit({0, 0, 0}, {0, 1, 0}, Ray{{1, 4, 2}, {0, 1, 0}})); // behind
    CHECK(!gizmo::planeHit({0, 0, 0}, {0, 1, 0}, Ray{{1, 4, 2}, {1, 0, 0}})); // parallel
}
}

int main() {
    try {
        trs();
        euler();
        camera();
        moveDrag();
        rotateDrag();
        scaleDrag();
        helpers();
        std::cout << "Viewport regressions passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
