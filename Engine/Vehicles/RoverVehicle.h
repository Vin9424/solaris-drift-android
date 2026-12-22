#pragma once

#include "Core/Math.h"
#include "Core/Types.h"

namespace nova {

class OpenWorld;

struct DriveInput {
    f32 throttle = 0.0f; // 0..1
    f32 brake = 0.0f;    // 0..1 (also reverses when stopped)
    f32 steer = 0.0f;    // -1 (left) .. +1 (right)
    bool boost = false;
    bool drift = false;
};

struct RoverEvents {
    bool justLanded = false;
    f32 landingSpeed = 0.0f;
    bool hitBoostPad = false;
    bool bumpedWall = false;
};

// Arcade-sim 4-wheel electric-turbine off-road rover ("Helios MK-IV")
class RoverVehicle {
public:
    static constexpr f32 kWheelRadius = 0.52f;
    static constexpr f32 kBodyRadius = 1.65f;
    static constexpr f32 kMaxNormalSpeed = 38.0f; // ~137 km/h
    static constexpr f32 kMaxBoostSpeed = 54.0f;  // ~194 km/h
    static constexpr f32 kMaxReverseSpeed = 14.0f;

    void Reset(const Vec3& startPos, f32 startYawRad = 0.0f) noexcept;
    RoverEvents Update(const DriveInput& input, const OpenWorld& world, f32 dt) noexcept;

    void AddBoostCharge(f32 amount) noexcept { boostCharge_ = Clamp(boostCharge_ + amount, 0.0f, 100.0f); }

    [[nodiscard]] const Vec3& Position() const noexcept { return position_; }
    [[nodiscard]] const Vec3& Velocity() const noexcept { return velocity_; }
    [[nodiscard]] f32 YawRad() const noexcept { return yaw_; }
    [[nodiscard]] f32 SpeedMs() const noexcept { return speed_; }
    [[nodiscard]] f32 SpeedKmh() const noexcept { return std::fabs(speed_) * 3.6f; }
    [[nodiscard]] f32 SteerAngleRad() const noexcept { return visualSteer_; }
    [[nodiscard]] f32 WheelSpinRad() const noexcept { return wheelSpin_; }
    [[nodiscard]] f32 BoostCharge() const noexcept { return boostCharge_; }
    [[nodiscard]] f32 DriftSlip() const noexcept { return driftSlip_; }
    [[nodiscard]] bool IsBoosting() const noexcept { return boosting_; }
    [[nodiscard]] bool IsBraking() const noexcept { return braking_; }
    [[nodiscard]] bool IsAirborne() const noexcept { return airborne_; }
    [[nodiscard]] bool InWater() const noexcept { return inWater_; }
    [[nodiscard]] f32 SuspensionOffset() const noexcept { return suspensionOffset_; }

    // Full oriented chassis transform incorporating terrain slope, acceleration pitch, cornering roll, and suspension
    [[nodiscard]] Mat4 ChassisMatrix() const noexcept;
    [[nodiscard]] Vec3 Forward() const noexcept;
    [[nodiscard]] Vec3 Right() const noexcept;

private:
    Vec3 position_{0, 1.0f, 0};
    Vec3 velocity_{0, 0, 0};
    Vec3 smoothedUp_{0, 1, 0};
    f32 yaw_ = 0.0f;
    f32 speed_ = 0.0f;
    f32 visualSteer_ = 0.0f;
    f32 wheelSpin_ = 0.0f;
    f32 boostCharge_ = 75.0f;
    f32 driftSlip_ = 0.0f;
    f32 bodyPitch_ = 0.0f;
    f32 bodyRoll_ = 0.0f;
    f32 suspensionOffset_ = 0.0f;
    f32 suspensionVel_ = 0.0f;
    f32 padCooldown_ = 0.0f;

    bool airborne_ = false;
    bool inWater_ = false;
    bool boosting_ = false;
    bool braking_ = false;
};

} // namespace nova
