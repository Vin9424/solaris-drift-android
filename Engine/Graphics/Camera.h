#pragma once

#include "Core/Math.h"
#include "Platform/Input.h"

namespace nova {

class OrbitCamera {
public:
    OrbitCamera();

    void Reset() noexcept;
    void SetAspectRatio(f32 aspect) noexcept;
    void SetAutoOrbit(bool enabled) noexcept { autoOrbit_ = enabled; }
    [[nodiscard]] bool AutoOrbit() const noexcept { return autoOrbit_; }

    void ApplyInput(const InputState& input, f32 dt, f32 screenWidth, f32 screenHeight) noexcept;
    void UpdateMatrices(f32 preRotationRadians = 0.0f) noexcept;

    [[nodiscard]] const Mat4& View() const noexcept { return view_; }
    [[nodiscard]] const Mat4& Projection() const noexcept { return proj_; }
    [[nodiscard]] const Mat4& ViewProj() const noexcept { return viewProj_; }
    [[nodiscard]] const Vec3& Position() const noexcept { return eyePos_; }
    [[nodiscard]] const Vec3& Target() const noexcept { return target_; }
    [[nodiscard]] f32 YawDegrees() const noexcept { return Degrees(yaw_); }
    [[nodiscard]] f32 PitchDegrees() const noexcept { return Degrees(pitch_); }
    [[nodiscard]] f32 Distance() const noexcept { return distance_; }
    [[nodiscard]] f32 FovYRadians() const noexcept { return fovY_; }
    [[nodiscard]] f32 NearClip() const noexcept { return zNear_; }
    [[nodiscard]] f32 FarClip() const noexcept { return zFar_; }
    [[nodiscard]] Frustum GetFrustum() const noexcept { return Frustum::FromViewProjVulkan(viewProjCull_); }

private:
    Vec3 target_{0.0f, 1.5f, 0.0f};
    Vec3 eyePos_{0.0f, 8.0f, 22.0f};
    f32 yaw_ = Radians(32.0f);
    f32 pitch_ = Radians(22.0f);
    f32 distance_ = 26.0f;
    f32 fovY_ = Radians(55.0f);
    f32 aspect_ = 16.0f / 9.0f;
    f32 zNear_ = 0.25f;
    f32 zFar_ = 400.0f;
    bool autoOrbit_ = true;

    Mat4 view_ = Mat4::Identity();
    Mat4 proj_ = Mat4::Identity();
    Mat4 viewProj_ = Mat4::Identity();
    Mat4 viewProjCull_ = Mat4::Identity();
};

} // namespace nova
