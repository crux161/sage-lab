// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

// Small editor-side vector/quaternion helpers. Conventions match SAGE's ECS:
// right-handed, +Y up, quaternions stored x, y, z, w, TRS composition
// a∘b = (a.pos + a.rot·(a.scale⊙b.pos), a.rot·b.rot, a.scale⊙b.scale).
namespace lab::math {
using Vec3 = std::array<float, 3>;
using Quat = std::array<float, 4>;
inline constexpr float pi = 3.14159265358979323846f;

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline Vec3 operator-(Vec3 a) { return {-a[0], -a[1], -a[2]}; }
inline Vec3 operator*(Vec3 a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
inline Vec3 mul(Vec3 a, Vec3 b) { return {a[0] * b[0], a[1] * b[1], a[2] * b[2]}; }
inline float dot(Vec3 a, Vec3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
inline float length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline Vec3 normalize(Vec3 a) { float l = length(a); return l > 1e-12f ? a * (1.0f / l) : Vec3{0, 0, 0}; }
inline float safeInverse(float v) { return std::fabs(v) > 1e-8f ? 1.0f / v : 0.0f; }

inline Quat identity() { return {0, 0, 0, 1}; }
inline Quat conjugate(Quat q) { return {-q[0], -q[1], -q[2], q[3]}; }
inline Quat operator*(Quat a, Quat b) {
    return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
            a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
            a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
            a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}
inline Quat normalize(Quat q) {
    float l = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    if (l <= 1e-12f) return identity();
    l = 1.0f / std::sqrt(l);
    return {q[0] * l, q[1] * l, q[2] * l, q[3] * l};
}
inline Quat axisAngle(Vec3 axis, float radians) {
    axis = normalize(axis);
    const float s = std::sin(radians * 0.5f);
    return normalize(Quat{axis[0] * s, axis[1] * s, axis[2] * s, std::cos(radians * 0.5f)});
}
inline Vec3 rotate(Quat q, Vec3 v) {
    const Vec3 u{q[0], q[1], q[2]};
    const Vec3 t = cross(u, v) * 2.0f;
    return v + t * q[3] + cross(u, t);
}

// Extrinsic X, then Y, then Z (q = qz·qy·qx), in radians.
inline Quat fromEuler(Vec3 r) {
    return normalize(axisAngle({0, 0, 1}, r[2]) * axisAngle({0, 1, 0}, r[1]) * axisAngle({1, 0, 0}, r[0]));
}
inline Vec3 toEuler(Quat q) {
    q = normalize(q);
    const float sinY = std::clamp(2 * (q[3] * q[1] - q[2] * q[0]), -1.0f, 1.0f);
    const float y = std::asin(sinY);
    if (std::fabs(sinY) > 0.999999f) {
        // Gimbal lock: X and Z turn about the same axis, so only their difference
        // (at +90°) or sum (at -90°) is defined. Put it all in Z.
        float z = (sinY > 0 ? -2.0f : 2.0f) * std::atan2(q[0], q[3]);
        while (z > pi) z -= 2 * pi;
        while (z <= -pi) z += 2 * pi;
        return {0, y, z};
    }
    const float x = std::atan2(2 * (q[3] * q[0] + q[1] * q[2]), 1 - 2 * (q[0] * q[0] + q[1] * q[1]));
    const float z = std::atan2(2 * (q[3] * q[2] + q[0] * q[1]), 1 - 2 * (q[1] * q[1] + q[2] * q[2]));
    return {x, y, z};
}

struct Trs {
    Vec3 position{0, 0, 0};
    Quat rotation{0, 0, 0, 1};
    Vec3 scale{1, 1, 1};
};
inline Trs compose(const Trs& a, const Trs& b) {
    return {a.position + rotate(a.rotation, mul(a.scale, b.position)), normalize(a.rotation * b.rotation), mul(a.scale, b.scale)};
}
inline Vec3 inverseScale(Vec3 s) { return {safeInverse(s[0]), safeInverse(s[1]), safeInverse(s[2])}; }
// Local transform that reproduces `world` beneath `parentWorld` (exact for
// position/rotation; non-uniform scale under rotation discards shear, as SAGE does).
inline Trs relativeTo(const Trs& parentWorld, const Trs& world) {
    const Vec3 inv = inverseScale(parentWorld.scale);
    return {mul(inv, rotate(conjugate(parentWorld.rotation), world.position - parentWorld.position)),
            normalize(conjugate(parentWorld.rotation) * world.rotation), mul(inv, world.scale)};
}
// Local position that places an entity's origin at `worldPosition` beneath `parentWorld`.
inline Vec3 localPosition(const Trs& parentWorld, Vec3 worldPosition) {
    return mul(inverseScale(parentWorld.scale), rotate(conjugate(parentWorld.rotation), worldPosition - parentWorld.position));
}
inline float snap(float value, float step) { return step > 0 ? std::round(value / step) * step : value; }
}
namespace lab {
// Vec3/Quat are std::array aliases, so argument-dependent lookup cannot find
// these operators; make them visible to all editor code.
using math::operator+;
using math::operator-;
using math::operator*;
}
