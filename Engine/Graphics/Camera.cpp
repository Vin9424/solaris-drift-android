#include "Graphics/Camera.h"
#include <cmath>

namespace nova {

OrbitCamera::OrbitCamera() {
    Reset();
}

void OrbitCamera::Reset() noexcept {
    target_ = {0.0f, 1.5f, 0.0f};
    yaw_ = Radians(34.0f);
    pitch_ = Radians(22.0f);
    distance_ = 28.0f;
    UpdateMatrices(0.0f);
}

void OrbitCamera::SetAspectRatio(f32 aspect) noexcept {
    aspect_ = aspect > 0.05f ? aspect : (16.0f / 9.0f);
}

void OrbitCamera::ApplyInput(const InputState& input, f32 dt, f32 screenWidth, f32 screenHeight) noexcept {
    if (input.doubleTapTriggered) {
        Reset();
        return;
    }

    const f32 refDim = std::max(300.0f, std::min(screenWidth, screenHeight));
    const bool userInteracting =
        (input.orbitDeltaPx.LengthSq() > 0.01f) ||
        (input.panDeltaPx.LengthSq() > 0.01f) ||
        (std::fabs(input.pinchDeltaPx) > 0.01f) ||
        (input.moveAxes.LengthSq() > 0.001f) ||
        (input.lookAxes.LengthSq() > 0.001f) ||
        (std::fabs(input.zoomAxis) > 0.001f);

    if (userInteracting) {
        autoOrbit_ = false;
    }

    // Gentle showcase orbit until the user grabs the scene
    if (autoOrbit_) {
        yaw_ += dt * 0.14f;
    }

    // Single-finger drag orbit
    const f32 orbitSensitivity = 3.2f / refDim;
    yaw_ -= input.orbitDeltaPx.x * orbitSensitivity;
    pitch_ += input.orbitDeltaPx.y * orbitSensitivity;

    // Keyboard / right-stick look
    yaw_ -= input.lookAxes.x * 1.8f * dt;
    pitch_ += input.lookAxes.y * 1.3f * dt;
    pitch_ = Clamp(pitch_, Radians(3.0f), Radians(82.0f));

    // Keep yaw wrapped cleanly
    while (yaw_ > kTwoPi) yaw_ -= kTwoPi;
    while (yaw_ < -kTwoPi) yaw_ += kTwoPi;

    // Pinch dolly zoom
    distance_ -= input.pinchDeltaPx * (distance_ * 0.0038f);
    distance_ += input.zoomAxis * distance_ * 1.2f * dt;
    distance_ = Clamp(distance_, 6.0f, 95.0f);

    // Camera-basis horizontal right & forward vectors for panning
    const Vec3 forwardFlat(-std::sin(yaw_), 0.0f, -std::cos(yaw_));
    const Vec3 rightFlat(std::cos(yaw_), 0.0f, -std::sin(yaw_));

    const f32 panScale = distance_ * 0.0016f;
    target_ -= rightFlat * (input.panDeltaPx.x * panScale);
    target_ += forwardFlat * (input.panDeltaPx.y * panScale);

    // Keyboard / left-stick pan movement
    const f32 moveSpeed = std::max(8.0f, distance_ * 0.75f);
    target_ += rightFlat * (input.moveAxes.x * moveSpeed * dt);
    target_ += forwardFlat * (input.moveAxes.y * moveSpeed * dt);

    // Keep camera inside the open-world preview arena
    target_.x = Clamp(target_.x, -65.0f, 65.0f);
    target_.z = Clamp(target_.z, -65.0f, 65.0f);
    target_.y = Clamp(target_.y, 0.5f, 12.0f);
}

void OrbitCamera::UpdateMatrices(f32 preRotationRadians) noexcept {
    const f32 cp = std::cos(pitch_);
    const f32 sp = std::sin(pitch_);
    const f32 sy = std::sin(yaw_);
    const f32 cy = std::cos(yaw_);

    const Vec3 offset(sy * cp * distance_, sp * distance_, cy * cp * distance_);
    eyePos_ = target_ + offset;

    view_ = Mat4::LookAt(eyePos_, target_, Vec3::Up());
    const Mat4 baseProj = Mat4::PerspectiveVulkan(fovY_, aspect_, zNear_, zFar_, true);
    viewProjCull_ = baseProj * view_;

    if (std::fabs(preRotationRadians) > 1e-4f) {
        proj_ = Mat4::PreRotateZ(preRotationRadians) * baseProj;
    } else {
        proj_ = baseProj;
    }
    viewProj_ = proj_ * view_;
}

} // namespace nova
