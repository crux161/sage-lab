// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "core/math.hpp"
#include <algorithm>
#include <cmath>
#include <optional>

namespace lab {
// Orbit camera around a target point, right-handed with +Y up.
struct Camera {
    math::Vec3 target{0, 0, 0};
    float yaw = 0.7853982f, pitch = 0.4636476f, distance = 9.0f, fovY = 0.8726646f; // radians; 50° vertical FOV
    math::Vec3 eye() const {
        return target + math::Vec3{std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw)} * distance;
    }
    void orbit(float dx, float dy) { yaw -= dx; pitch = std::clamp(pitch + dy, -1.55f, 1.55f); }
    void zoom(float steps) { distance = std::clamp(distance * std::pow(0.85f, steps), 0.05f, 5000.0f); }
};
struct ScreenPoint { float x, y, depth; };
struct Ray { math::Vec3 origin, direction; };

// A camera bound to a pixel rectangle: projection, unprojection and near-plane clipping.
class View {
    Camera camera_;
    float x_, y_, w_, h_, tan_, aspect_;
    math::Vec3 eye_, forward_, right_, up_;
public:
    static constexpr float nearPlane = 0.02f;
    View(const Camera& c, float x, float y, float w, float h)
        : camera_(c), x_(x), y_(y), w_(std::max(w, 1.0f)), h_(std::max(h, 1.0f)), tan_(std::tan(c.fovY * 0.5f)), aspect_(w_ / h_) {
        eye_ = c.eye();
        forward_ = math::normalize(c.target - eye_);
        right_ = math::normalize(math::cross(forward_, {0, 1, 0}));
        if (math::length(right_) < 0.5f) right_ = {1, 0, 0};
        up_ = math::cross(right_, forward_);
    }
    const Camera& camera() const { return camera_; }
    math::Vec3 eye() const { return eye_; }
    math::Vec3 forward() const { return forward_; }
    math::Vec3 right() const { return right_; }
    math::Vec3 up() const { return up_; }
    float width() const { return w_; }
    float height() const { return h_; }
    math::Vec3 toView(math::Vec3 p) const { const auto d = p - eye_; return {math::dot(d, right_), math::dot(d, up_), math::dot(d, forward_)}; }
    ScreenPoint fromView(math::Vec3 v) const {
        return {x_ + (v[0] / (v[2] * tan_ * aspect_) * 0.5f + 0.5f) * w_, y_ + (0.5f - v[1] / (v[2] * tan_) * 0.5f) * h_, v[2]};
    }
    std::optional<ScreenPoint> project(math::Vec3 p) const {
        const auto v = toView(p);
        if (v[2] <= nearPlane) return std::nullopt;
        return fromView(v);
    }
    // Clips a world segment against the near plane; false if wholly behind it.
    bool segment(math::Vec3 a, math::Vec3 b, ScreenPoint& sa, ScreenPoint& sb) const {
        auto va = toView(a), vb = toView(b);
        if (va[2] <= nearPlane && vb[2] <= nearPlane) return false;
        if (va[2] <= nearPlane) va = va + (vb - va) * ((nearPlane - va[2]) / (vb[2] - va[2]));
        else if (vb[2] <= nearPlane) vb = vb + (va - vb) * ((nearPlane - vb[2]) / (va[2] - vb[2]));
        sa = fromView(va); sb = fromView(vb);
        return true;
    }
    Ray ray(float sx, float sy) const {
        const float nx = ((sx - x_) / w_ - 0.5f) * 2.0f, ny = (0.5f - (sy - y_) / h_) * 2.0f;
        return {eye_, math::normalize(forward_ + right_ * (nx * tan_ * aspect_) + up_ * (ny * tan_))};
    }
    // World length of one pixel at the depth of `p` (for constant-size gizmos and panning).
    float pixelSize(math::Vec3 p) const { return std::max(toView(p)[2], nearPlane) * 2.0f * tan_ / h_; }
};
}
