#pragma once

#include "Core/Types.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace nova {

inline constexpr f32 kPi = 3.14159265358979323846f;
inline constexpr f32 kTwoPi = 6.28318530717958647692f;
inline constexpr f32 kHalfPi = 1.57079632679489661923f;

constexpr f32 Radians(f32 degrees) noexcept { return degrees * (kPi / 180.0f); }
constexpr f32 Degrees(f32 radians) noexcept { return radians * (180.0f / kPi); }
constexpr f32 Clamp(f32 v, f32 lo, f32 hi) noexcept { return v < lo ? lo : (v > hi ? hi : v); }
constexpr f32 Lerp(f32 a, f32 b, f32 t) noexcept { return a + (b - a) * t; }

struct Vec2 {
    f32 x = 0.0f;
    f32 y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(f32 x_, f32 y_) : x(x_), y(y_) {}

    constexpr Vec2 operator+(const Vec2& o) const noexcept { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(const Vec2& o) const noexcept { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(f32 s) const noexcept { return {x * s, y * s}; }
    constexpr Vec2& operator+=(const Vec2& o) noexcept { x += o.x; y += o.y; return *this; }
    constexpr Vec2& operator-=(const Vec2& o) noexcept { x -= o.x; y -= o.y; return *this; }

    [[nodiscard]] f32 LengthSq() const noexcept { return x * x + y * y; }
    [[nodiscard]] f32 Length() const noexcept { return std::sqrt(LengthSq()); }
};

struct Vec3 {
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 z = 0.0f;

    constexpr Vec3() = default;
    constexpr Vec3(f32 x_, f32 y_, f32 z_) : x(x_), y(y_), z(z_) {}
    static constexpr Vec3 Zero() noexcept { return {0.0f, 0.0f, 0.0f}; }
    static constexpr Vec3 One() noexcept { return {1.0f, 1.0f, 1.0f}; }
    static constexpr Vec3 Up() noexcept { return {0.0f, 1.0f, 0.0f}; }

    constexpr Vec3 operator+(const Vec3& o) const noexcept { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3 operator-(const Vec3& o) const noexcept { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3 operator-() const noexcept { return {-x, -y, -z}; }
    constexpr Vec3 operator*(f32 s) const noexcept { return {x * s, y * s, z * s}; }
    constexpr Vec3 operator*(const Vec3& o) const noexcept { return {x * o.x, y * o.y, z * o.z}; }
    constexpr Vec3 operator/(f32 s) const noexcept { return {x / s, y / s, z / s}; }
    constexpr Vec3& operator+=(const Vec3& o) noexcept { x += o.x; y += o.y; z += o.z; return *this; }
    constexpr Vec3& operator-=(const Vec3& o) noexcept { x -= o.x; y -= o.y; z -= o.z; return *this; }

    static constexpr f32 Dot(const Vec3& a, const Vec3& b) noexcept {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    static constexpr Vec3 Cross(const Vec3& a, const Vec3& b) noexcept {
        return {
            a.y * b.z - a.z * b.y,
            a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x
        };
    }

    [[nodiscard]] f32 LengthSq() const noexcept { return Dot(*this, *this); }
    [[nodiscard]] f32 Length() const noexcept { return std::sqrt(LengthSq()); }

    [[nodiscard]] Vec3 Normalized() const noexcept {
        const f32 len = Length();
        if (len <= 1e-6f) return {0.0f, 0.0f, 0.0f};
        return *this * (1.0f / len);
    }

    static constexpr Vec3 Min(const Vec3& a, const Vec3& b) noexcept {
        return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
    }
    static constexpr Vec3 Max(const Vec3& a, const Vec3& b) noexcept {
        return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
    }
    static constexpr Vec3 Lerp(const Vec3& a, const Vec3& b, f32 t) noexcept {
        return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
    }
};

struct Vec4 {
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 z = 0.0f;
    f32 w = 0.0f;

    constexpr Vec4() = default;
    constexpr Vec4(f32 x_, f32 y_, f32 z_, f32 w_) : x(x_), y(y_), z(z_), w(w_) {}
    constexpr Vec4(const Vec3& v, f32 w_) : x(v.x), y(v.y), z(v.z), w(w_) {}

    [[nodiscard]] constexpr Vec3 XYZ() const noexcept { return {x, y, z}; }
    static constexpr f32 Dot(const Vec4& a, const Vec4& b) noexcept {
        return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    }
};

struct Quat {
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 z = 0.0f;
    f32 w = 1.0f;

    static constexpr Quat Identity() noexcept { return {0.0f, 0.0f, 0.0f, 1.0f}; }

    static Quat FromAxisAngle(const Vec3& axis, f32 radians) noexcept {
        const Vec3 n = axis.Normalized();
        const f32 half = radians * 0.5f;
        const f32 s = std::sin(half);
        return {n.x * s, n.y * s, n.z * s, std::cos(half)};
    }

    static Quat FromEuler(f32 pitchRad, f32 yawRad, f32 rollRad) noexcept {
        const f32 cp = std::cos(pitchRad * 0.5f);
        const f32 sp = std::sin(pitchRad * 0.5f);
        const f32 cy = std::cos(yawRad * 0.5f);
        const f32 sy = std::sin(yawRad * 0.5f);
        const f32 cr = std::cos(rollRad * 0.5f);
        const f32 sr = std::sin(rollRad * 0.5f);
        return {
            sr * cp * cy - cr * sp * sy,
            cr * sp * cy + sr * cp * sy,
            cr * cp * sy - sr * sp * cy,
            cr * cp * cy + sr * sp * sy
        };
    }

    [[nodiscard]] Quat Normalized() const noexcept {
        const f32 len = std::sqrt(x * x + y * y + z * z + w * w);
        if (len <= 1e-6f) return Identity();
        const f32 inv = 1.0f / len;
        return {x * inv, y * inv, z * inv, w * inv};
    }

    Quat operator*(const Quat& o) const noexcept {
        return {
            w * o.x + x * o.w + y * o.z - z * o.y,
            w * o.y - x * o.z + y * o.w + z * o.x,
            w * o.z + x * o.y - y * o.x + z * o.w,
            w * o.w - x * o.x - y * o.y - z * o.z
        };
    }
};

// Column-major 4x4 matrix matching GLSL/SPIR-V layout (m[col * 4 + row])
struct Mat4 {
    f32 m[16] = {
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1
    };

    static constexpr Mat4 Identity() noexcept { return {}; }

    f32& At(int col, int row) noexcept { return m[col * 4 + row]; }
    f32 At(int col, int row) const noexcept { return m[col * 4 + row]; }

    Mat4 operator*(const Mat4& b) const noexcept {
        Mat4 r{};
        for (int c = 0; c < 4; ++c) {
            for (int row = 0; row < 4; ++row) {
                r.m[c * 4 + row] =
                    m[0 * 4 + row] * b.m[c * 4 + 0] +
                    m[1 * 4 + row] * b.m[c * 4 + 1] +
                    m[2 * 4 + row] * b.m[c * 4 + 2] +
                    m[3 * 4 + row] * b.m[c * 4 + 3];
            }
        }
        return r;
    }

    Vec4 operator*(const Vec4& v) const noexcept {
        return {
            m[0] * v.x + m[4] * v.y + m[8]  * v.z + m[12] * v.w,
            m[1] * v.x + m[5] * v.y + m[9]  * v.z + m[13] * v.w,
            m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14] * v.w,
            m[3] * v.x + m[7] * v.y + m[11] * v.z + m[15] * v.w
        };
    }

    [[nodiscard]] Vec3 TransformPoint(const Vec3& p) const noexcept {
        const Vec4 r = (*this) * Vec4(p, 1.0f);
        if (std::fabs(r.w) > 1e-6f) {
            return {r.x / r.w, r.y / r.w, r.z / r.w};
        }
        return r.XYZ();
    }

    [[nodiscard]] Vec3 TransformVector(const Vec3& v) const noexcept {
        const Vec4 r = (*this) * Vec4(v, 0.0f);
        return r.XYZ();
    }

    static Mat4 Translation(const Vec3& t) noexcept {
        Mat4 r = Identity();
        r.m[12] = t.x;
        r.m[13] = t.y;
        r.m[14] = t.z;
        return r;
    }

    static Mat4 Scale(const Vec3& s) noexcept {
        Mat4 r{};
        std::memset(r.m, 0, sizeof(r.m));
        r.m[0] = s.x;
        r.m[5] = s.y;
        r.m[10] = s.z;
        r.m[15] = 1.0f;
        return r;
    }

    static Mat4 RotationY(f32 radians) noexcept {
        const f32 c = std::cos(radians);
        const f32 s = std::sin(radians);
        Mat4 r = Identity();
        r.m[0] = c;  r.m[8]  = s;
        r.m[2] = -s; r.m[10] = c;
        return r;
    }

    static Mat4 RotationX(f32 radians) noexcept {
        const f32 c = std::cos(radians);
        const f32 s = std::sin(radians);
        Mat4 r = Identity();
        r.m[5] = c; r.m[9]  = -s;
        r.m[6] = s; r.m[10] = c;
        return r;
    }

    static Mat4 FromQuat(const Quat& qIn) noexcept {
        const Quat q = qIn.Normalized();
        const f32 xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
        const f32 xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
        const f32 wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
        Mat4 r = Identity();
        r.m[0] = 1.0f - 2.0f * (yy + zz);
        r.m[1] = 2.0f * (xy + wz);
        r.m[2] = 2.0f * (xz - wy);

        r.m[4] = 2.0f * (xy - wz);
        r.m[5] = 1.0f - 2.0f * (xx + zz);
        r.m[6] = 2.0f * (yz + wx);

        r.m[8]  = 2.0f * (xz + wy);
        r.m[9]  = 2.0f * (yz - wx);
        r.m[10] = 1.0f - 2.0f * (xx + yy);
        return r;
    }

    static Mat4 TRS(const Vec3& t, const Quat& q, const Vec3& s) noexcept {
        return Translation(t) * FromQuat(q) * Scale(s);
    }

    static Mat4 LookAt(const Vec3& eye, const Vec3& target, const Vec3& worldUp) noexcept {
        const Vec3 f = (target - eye).Normalized();
        const Vec3 s = Vec3::Cross(f, worldUp).Normalized();
        const Vec3 u = Vec3::Cross(s, f);
        Mat4 r = Identity();
        r.m[0] = s.x;  r.m[4] = s.y;  r.m[8]  = s.z;
        r.m[1] = u.x;  r.m[5] = u.y;  r.m[9]  = u.z;
        r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
        r.m[12] = -Vec3::Dot(s, eye);
        r.m[13] = -Vec3::Dot(u, eye);
        r.m[14] =  Vec3::Dot(f, eye);
        return r;
    }

    // Vulkan clip-space perspective: depth [0, 1], optional Y-flip (default true for Vulkan NDC)
    static Mat4 PerspectiveVulkan(f32 fovYRadians, f32 aspect, f32 zNear, f32 zFar, bool flipY = true) noexcept {
        const f32 safeAspect = aspect > 1e-4f ? aspect : 1.0f;
        const f32 tanHalf = std::tan(fovYRadians * 0.5f);
        Mat4 r{};
        std::memset(r.m, 0, sizeof(r.m));
        r.m[0] = 1.0f / (safeAspect * tanHalf);
        r.m[5] = (flipY ? -1.0f : 1.0f) / tanHalf;
        r.m[10] = zFar / (zNear - zFar);
        r.m[11] = -1.0f;
        r.m[14] = (zNear * zFar) / (zNear - zFar);
        return r;
    }

    // Screen-space orthographic projection for Vulkan HUD (top-left origin (0,0) -> (w,h))
    static Mat4 OrthoVulkan(f32 left, f32 right, f32 bottom, f32 top, f32 zNear, f32 zFar) noexcept {
        Mat4 r{};
        std::memset(r.m, 0, sizeof(r.m));
        r.m[0] = 2.0f / (right - left);
        r.m[5] = 2.0f / (bottom - top);
        r.m[10] = 1.0f / (zNear - zFar);
        r.m[12] = -(right + left) / (right - left);
        r.m[13] = -(top + bottom) / (bottom - top);
        r.m[14] = zNear / (zNear - zFar);
        r.m[15] = 1.0f;
        return r;
    }

    // Pre-rotates projection matrix around Z axis to match Android swapchain preTransform
    static Mat4 PreRotateZ(f32 radians) noexcept {
        const f32 c = std::cos(radians);
        const f32 s = std::sin(radians);
        Mat4 r = Identity();
        r.m[0] = c;  r.m[4] = -s;
        r.m[1] = s;  r.m[5] = c;
        return r;
    }
};

struct AABB {
    Vec3 min{0.0f, 0.0f, 0.0f};
    Vec3 max{0.0f, 0.0f, 0.0f};

    [[nodiscard]] Vec3 Center() const noexcept { return (min + max) * 0.5f; }
    [[nodiscard]] Vec3 Extents() const noexcept { return (max - min) * 0.5f; }

    [[nodiscard]] AABB Transformed(const Mat4& mat) const noexcept {
        const Vec3 c = Center();
        const Vec3 e = Extents();
        const Vec3 worldC = mat.TransformPoint(c);
        const Vec3 ax = {std::fabs(mat.m[0]), std::fabs(mat.m[1]), std::fabs(mat.m[2])};
        const Vec3 ay = {std::fabs(mat.m[4]), std::fabs(mat.m[5]), std::fabs(mat.m[6])};
        const Vec3 az = {std::fabs(mat.m[8]), std::fabs(mat.m[9]), std::fabs(mat.m[10])};
        const Vec3 worldE = ax * e.x + ay * e.y + az * e.z;
        return {worldC - worldE, worldC + worldE};
    }
};

// Gribb-Hartmann frustum planes extracted from clip matrix (Vulkan depth [0, 1])
struct Frustum {
    Vec4 planes[6]{}; // left, right, bottom, top, near, far (inward normals)

    static Frustum FromViewProjVulkan(const Mat4& vp) noexcept {
        Frustum f{};
        const auto row = [&](int r) {
            return Vec4(vp.m[r], vp.m[4 + r], vp.m[8 + r], vp.m[12 + r]);
        };
        const Vec4 r0 = row(0);
        const Vec4 r1 = row(1);
        const Vec4 r2 = row(2);
        const Vec4 r3 = row(3);

        auto normalizePlane = [](const Vec4& p) {
            const f32 len = p.XYZ().Length();
            if (len <= 1e-6f) return p;
            const f32 inv = 1.0f / len;
            return Vec4(p.x * inv, p.y * inv, p.z * inv, p.w * inv);
        };

        auto add = [](const Vec4& a, const Vec4& b) {
            return Vec4(a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w);
        };
        auto sub = [](const Vec4& a, const Vec4& b) {
            return Vec4(a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w);
        };

        f.planes[0] = normalizePlane(add(r3, r0)); // Left
        f.planes[1] = normalizePlane(sub(r3, r0)); // Right
        f.planes[2] = normalizePlane(add(r3, r1)); // Bottom / Top (independent of Y sign)
        f.planes[3] = normalizePlane(sub(r3, r1)); // Top / Bottom
        f.planes[4] = normalizePlane(r2);          // Near (z >= 0 in Vulkan)
        f.planes[5] = normalizePlane(sub(r3, r2)); // Far  (z <= w in Vulkan)
        return f;
    }

    [[nodiscard]] bool IntersectsAABB(const AABB& box) const noexcept {
        for (const auto& p : planes) {
            const Vec3 posVertex(
                p.x >= 0.0f ? box.max.x : box.min.x,
                p.y >= 0.0f ? box.max.y : box.min.y,
                p.z >= 0.0f ? box.max.z : box.min.z
            );
            if (Vec3::Dot(p.XYZ(), posVertex) + p.w < 0.0f) {
                return false;
            }
        }
        return true;
    }
};

} // namespace nova
