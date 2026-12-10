// SPDX-License-Identifier: MPL-2.0
#include "gizmo.hpp"
#include <cmath>
#include <cstdio>

namespace lab::gizmo {
namespace {
using math::Vec3;
constexpr const char* axisNames[] = {"X", "Y", "Z"};
float wrap(float a) {
    while (a > math::pi) a -= 2 * math::pi;
    while (a <= -math::pi) a += 2 * math::pi;
    return a;
}
float minimumMagnitude(float v) { return std::fabs(v) >= 0.001f ? v : (v < 0 ? -0.001f : 0.001f); }
std::string format(const char* pattern, double a, const char* b = "") {
    char text[96];
    std::snprintf(text, sizeof(text), pattern, a, b);
    return text;
}
}
std::optional<float> axisParameter(Vec3 origin, Vec3 axis, const Ray& ray) {
    // Closest point on the axis line to the view ray.
    axis = math::normalize(axis);
    const Vec3 w = origin - ray.origin;
    const float b = math::dot(axis, ray.direction), c = math::dot(ray.direction, ray.direction);
    const float d = math::dot(axis, w), e = math::dot(ray.direction, w);
    const float denominator = c - b * b;
    if (std::fabs(denominator) < 1e-6f) return std::nullopt; // looking straight down the axis
    return (b * e - c * d) / denominator;
}
std::optional<Vec3> planeHit(Vec3 origin, Vec3 normal, const Ray& ray) {
    const float facing = math::dot(normal, ray.direction);
    if (std::fabs(facing) < 1e-6f) return std::nullopt;
    const float t = math::dot(normal, origin - ray.origin) / facing;
    if (t < 0) return std::nullopt;
    return ray.origin + ray.direction * t;
}
Vec3 axisDirection(Tool tool, int handle, const Transform& world) {
    Vec3 axis{0, 0, 0};
    axis[size_t(handle)] = 1;
    return tool == Tool::Scale ? math::normalize(math::rotate(world.rotation, axis)) : axis;
}
Drag::Drag(Tool tool, int handle, Guid entity, std::optional<Transform> before, const Transform& parentWorld,
           const Transform& startWorld, const View& view, float mouseX, float mouseY)
    : tool_(tool), handle_(handle), entity_(entity), before_(std::move(before)), start_(before_.value_or(Transform{})),
      parentWorld_(parentWorld), startWorld_(startWorld), startMouseX_(mouseX), startMouseY_(mouseY) {
    const Ray ray = view.ray(mouseX, mouseY);
    if (handle_ < Free) {
        axis_ = axisDirection(tool_, handle_, startWorld_);
        startParam_ = axisParameter(startWorld_.position, axis_, ray).value_or(0.0f);
    }
    planeNormal_ = view.forward();
    startHit_ = planeHit(startWorld_.position, planeNormal_, ray).value_or(startWorld_.position);
    if (auto o = view.project(startWorld_.position)) lastAngle_ = std::atan2(mouseY - o->y, mouseX - o->x);
}
Transform Drag::update(const View& view, float mouseX, float mouseY, const Snap& snap, bool invertSnap) {
    const bool snapping = snap.enabled != invertSnap;
    const Ray ray = view.ray(mouseX, mouseY);
    Transform local = start_;
    if (tool_ == Tool::Move) {
        Vec3 target = startWorld_.position;
        if (handle_ < Free) {
            if (auto t = axisParameter(startWorld_.position, axis_, ray)) target = startWorld_.position + axis_ * (*t - startParam_);
            if (snapping) target[size_t(handle_)] = math::snap(target[size_t(handle_)], snap.move);
            readout_ = format("%+.3f m along %s", target[size_t(handle_)] - startWorld_.position[size_t(handle_)], axisNames[handle_]);
        } else {
            if (auto hit = planeHit(startWorld_.position, planeNormal_, ray)) target = startWorld_.position + (*hit - startHit_);
            if (snapping) for (auto& v : target) v = math::snap(v, snap.move);
            readout_ = format("%.3f m in view plane", math::length(target - startWorld_.position));
        }
        local.position = math::localPosition(parentWorld_, target);
    } else if (tool_ == Tool::Rotate) {
        if (auto o = view.project(startWorld_.position)) {
            const float angle = std::atan2(mouseY - o->y, mouseX - o->x);
            angle_ += wrap(angle - lastAngle_);
            lastAngle_ = angle;
        }
        // Screen y points down: a right-handed turn about an axis facing the viewer appears counter-clockwise.
        const float facing = math::dot(axis_, view.forward()) < 0 ? -1.0f : 1.0f;
        float radians = angle_ * facing;
        if (snapping) radians = math::snap(radians, snap.rotateDegrees * math::pi / 180.0f);
        const auto world = math::axisAngle(axis_, radians) * startWorld_.rotation;
        local.rotation = math::normalize(math::conjugate(parentWorld_.rotation) * world);
        readout_ = format("%+.1f° about %s", double(radians * 180.0f / math::pi), axisNames[handle_]);
    } else if (tool_ == Tool::Scale) {
        if (handle_ < Free) {
            float factor = 1;
            if (auto t = axisParameter(startWorld_.position, axis_, ray); t && std::fabs(startParam_) > 1e-6f) factor = *t / startParam_;
            float& s = local.scale[size_t(handle_)];
            s = start_.scale[size_t(handle_)] * factor;
            if (snapping) s = math::snap(s, snap.scale);
            s = minimumMagnitude(s);
            readout_ = format("scale %.3f along %s", s, axisNames[handle_]);
        } else {
            const float factor = std::max(0.01f, 1.0f + ((mouseX - startMouseX_) - (mouseY - startMouseY_)) / 150.0f);
            for (size_t i = 0; i < 3; ++i) {
                local.scale[i] = start_.scale[i] * factor;
                if (snapping) local.scale[i] = math::snap(local.scale[i], snap.scale);
                local.scale[i] = minimumMagnitude(local.scale[i]);
            }
            readout_ = format("uniform scale ×%.3f", factor);
        }
    }
    return local;
}
}
