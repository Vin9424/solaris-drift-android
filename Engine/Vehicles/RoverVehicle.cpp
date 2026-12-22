#include "Vehicles/RoverVehicle.h"
#include "Terrain/WorldTerrain.h"
#include "World/OpenWorld.h"
#include <algorithm>
#include <cmath>

namespace nova {

void RoverVehicle::Reset(const Vec3& startPos, f32 startYawRad) noexcept {
    position_ = startPos;
    velocity_ = Vec3::Zero();
    smoothedUp_ = Vec3::Up();
    yaw_ = startYawRad;
    speed_ = 0.0f;
    visualSteer_ = 0.0f;
    wheelSpin_ = 0.0f;
    boostCharge_ = 85.0f;
    driftSlip_ = 0.0f;
    bodyPitch_ = 0.0f;
    bodyRoll_ = 0.0f;
    suspensionOffset_ = 0.0f;
    suspensionVel_ = 0.0f;
    padCooldown_ = 0.0f;
    airborne_ = false;
    inWater_ = false;
    boosting_ = false;
    braking_ = false;
}

Vec3 RoverVehicle::Forward() const noexcept {
    return {std::sin(yaw_), 0.0f, std::cos(yaw_)};
}

Vec3 RoverVehicle::Right() const noexcept {
    return {std::cos(yaw_), 0.0f, -std::sin(yaw_)};
}

RoverEvents RoverVehicle::Update(const DriveInput& input, const OpenWorld& world, f32 dt) noexcept {
    RoverEvents events{};
    dt = Clamp(dt, 0.001f, 0.05f);
    if (padCooldown_ > 0.0f) padCooldown_ -= dt;

    const Vec3 fwd = Forward();
    const Vec3 right = Right();

    const f32 forwardSpeed = Vec3::Dot(velocity_, fwd);
    const f32 lateralSpeed = Vec3::Dot(velocity_, right);

    // Smooth steering wheel angle with high-speed stability reduction
    const f32 speedRatio = Clamp(std::fabs(forwardSpeed) / kMaxNormalSpeed, 0.0f, 1.0f);
    const f32 targetSteer = -Clamp(input.steer, -1.0f, 1.0f) * Lerp(0.62f, 0.36f, speedRatio);
    visualSteer_ = Lerp(visualSteer_, targetSteer, Clamp(dt * 10.0f, 0.0f, 1.0f));

    // Boost logic
    boosting_ = input.boost && boostCharge_ > 1.0f && input.throttle >= 0.0f && input.brake < 0.25f;
    if (boosting_) {
        boostCharge_ = std::max(0.0f, boostCharge_ - dt * 28.0f);
    } else {
        boostCharge_ = std::min(100.0f, boostCharge_ + dt * 4.2f);
    }

    // Check boost pads
    if (padCooldown_ <= 0.0f) {
        for (const auto& pad : world.BoostPads()) {
            const f32 dx = position_.x - pad.position.x;
            const f32 dz = position_.z - pad.position.z;
            if (dx * dx + dz * dz < pad.radius * pad.radius && std::fabs(position_.y - pad.position.y) < 3.0f) {
                const Vec3 padDir(std::sin(pad.yawRad), 0.0f, std::cos(pad.yawRad));
                velocity_ += (Vec3::Dot(padDir, fwd) >= 0.0f ? padDir : -padDir) * 20.0f;
                boostCharge_ = std::min(100.0f, boostCharge_ + 35.0f);
                padCooldown_ = 0.85f;
                events.hitBoostPad = true;
                break;
            }
        }
    }

    Vec3 groundNormal = Vec3::Up();
    bool onRamp = false;
    const f32 supportY = world.SampleSupportHeight(position_.x, position_.z, groundNormal, onRamp);
    const f32 rideHeight = kWheelRadius + 0.34f;
    inWater_ = supportY < WorldTerrain::kWaterLevel - 0.15f && position_.y < WorldTerrain::kWaterLevel + 0.85f;

    braking_ = false;
    f32 accelCmd = 0.0f;
    if (!airborne_) {
        if (input.throttle > 0.01f) {
            accelCmd += input.throttle * (boosting_ ? 46.0f : 26.5f);
        }
        if (input.brake > 0.01f) {
            if (forwardSpeed > 2.5f) {
                accelCmd -= input.brake * 36.0f;
                braking_ = true;
            } else {
                accelCmd -= input.brake * 15.5f; // Reverse
                braking_ = true;
            }
        }
        if (input.drift && std::fabs(forwardSpeed) > 6.0f) {
            accelCmd *= 0.72f;
            braking_ = true;
        }
        if (inWater_) {
            accelCmd *= 0.62f; // Shallow water drag
        }

        // Yaw turning proportional to moving velocity & direction
        const f32 steerFactor = Clamp(std::fabs(forwardSpeed) / 7.0f, 0.0f, 1.0f);
        const f32 revSign = (forwardSpeed >= -0.5f) ? 1.0f : -1.0f;
        const f32 driftTurnBoost = input.drift ? 1.48f : 1.0f;
        yaw_ -= input.steer * revSign * steerFactor * driftTurnBoost * Lerp(2.45f, 1.55f, speedRatio) * dt;

        // Recompute forward/right after yaw step for crisp arcade grip
        const Vec3 newFwd = Forward();
        const Vec3 newRight = Right();

        f32 newFwdSpeed = forwardSpeed + accelCmd * dt;
        // Rolling resistance + aerodynamic drag
        const f32 drag = (boosting_ ? 0.25f : (inWater_ ? 1.85f : 0.42f)) + (input.throttle < 0.01f ? 0.55f : 0.0f);
        newFwdSpeed *= std::exp(-drag * dt);
        if (boosting_) newFwdSpeed = std::max(newFwdSpeed, 30.0f);
        const f32 maxSpd = boosting_ ? kMaxBoostSpeed : kMaxNormalSpeed;
        newFwdSpeed = Clamp(newFwdSpeed, -kMaxReverseSpeed, maxSpd);

        // Lateral tire grip (lower while drifting for satisfying tail-out slides!)
        const f32 lateralGrip = input.drift ? 2.1f : (inWater_ ? 4.2f : 9.2f);
        const f32 newLatSpeed = lateralSpeed * std::exp(-lateralGrip * dt);

        driftSlip_ = Clamp(std::fabs(newLatSpeed) / 14.0f + (input.drift && std::fabs(newFwdSpeed) > 8.0f ? 0.35f : 0.0f),
                           0.0f, 1.0f);
        if (driftSlip_ > 0.30f) {
            boostCharge_ = std::min(100.0f, boostCharge_ + dt * 9.5f * driftSlip_);
        }

        velocity_.x = newFwd.x * newFwdSpeed + newRight.x * newLatSpeed;
        velocity_.z = newFwd.z * newFwdSpeed + newRight.z * newLatSpeed;

        // Launch cleanly up ramps & over sharp crests
        const f32 prevVelY = velocity_.y;
        const f32 slopeVelY = (newFwd.x * (-groundNormal.x) + newFwd.z * (-groundNormal.z)) /
                              std::max(0.25f, groundNormal.y) * newFwdSpeed;
        if (onRamp && newFwdSpeed > 10.0f) {
            velocity_.y = std::max(prevVelY, slopeVelY * 1.15f);
        } else {
            velocity_.y = slopeVelY;
        }
    } else {
        // Airborne physics: gentle air steering & realistic gravity
        yaw_ -= input.steer * 0.45f * dt;
        velocity_.y -= 26.5f * dt;
        driftSlip_ = Lerp(driftSlip_, 0.0f, dt * 6.0f);
    }

    // Integrate position
    const Vec3 prevPos = position_;
    position_ += velocity_ * dt;

    // Resolve horizontal collisions against towers, rocks, trees, and island boundary
    const Vec3 preColVel = velocity_;
    world.ResolveHorizontalCollision(position_, velocity_, kBodyRadius);
    const f32 speedLoss = (preColVel - velocity_).Length();
    if (speedLoss > 4.5f) {
        events.bumpedWall = true;
    }

    // Re-sample ground height at new position
    const f32 newSupportY = world.SampleSupportHeight(position_.x, position_.z, groundNormal, onRamp);
    const f32 waterFloorY = WorldTerrain::kWaterLevel - 0.55f + rideHeight;
    const f32 effectiveGroundY = std::max(newSupportY + rideHeight, waterFloorY);

    if (position_.y <= effectiveGroundY + (airborne_ ? 0.0f : 0.65f)) {
        if (airborne_ && velocity_.y < -5.5f) {
            events.justLanded = true;
            events.landingSpeed = -velocity_.y;
            suspensionVel_ -= std::min(5.0f, (-velocity_.y) * 0.22f);
            boostCharge_ = std::min(100.0f, boostCharge_ + 8.0f);
        }
        position_.y = effectiveGroundY;
        velocity_.y = std::max(0.0f, (position_.y - prevPos.y) / dt);
        airborne_ = false;
    } else {
        airborne_ = true;
    }

    // Spring-damper suspension bounce
    const f32 springForce = -48.0f * suspensionOffset_ - 8.5f * suspensionVel_;
    suspensionVel_ += springForce * dt;
    suspensionOffset_ = Clamp(suspensionOffset_ + suspensionVel_ * dt, -0.35f, 0.30f);

    // Smooth visual body attitude & wheel spin
    const Vec3 targetUp = airborne_ ? Vec3::Up() : groundNormal;
    smoothedUp_ = Vec3::Lerp(smoothedUp_, targetUp, Clamp(dt * (airborne_ ? 2.5f : 9.0f), 0.0f, 1.0f)).Normalized();

    const f32 targetPitch = Clamp(-accelCmd * 0.0022f + (airborne_ ? -velocity_.y * 0.015f : 0.0f), -0.18f, 0.18f);
    const f32 targetRoll = Clamp(input.steer * speedRatio * 0.12f, -0.16f, 0.16f);
    bodyPitch_ = Lerp(bodyPitch_, targetPitch, Clamp(dt * 8.0f, 0.0f, 1.0f));
    bodyRoll_ = Lerp(bodyRoll_, targetRoll, Clamp(dt * 8.0f, 0.0f, 1.0f));

    speed_ = Vec3::Dot(velocity_, Forward());
    wheelSpin_ += (speed_ / kWheelRadius) * dt;
    while (wheelSpin_ > kTwoPi) wheelSpin_ -= kTwoPi;
    while (wheelSpin_ < -kTwoPi) wheelSpin_ += kTwoPi;

    return events;
}

Mat4 RoverVehicle::ChassisMatrix() const noexcept {
    const Vec3 fwdFlat = Forward();
    const Vec3 up = smoothedUp_;
    const Vec3 right = Vec3::Cross(up, fwdFlat).Normalized();
    const Vec3 fwd = Vec3::Cross(right, up).Normalized();

    // Basis matrix aligning +Z to rover forward, +Y to terrain up, +X to right
    Mat4 basis = Mat4::Identity();
    basis.m[0] = right.x; basis.m[1] = right.y; basis.m[2] = right.z;
    basis.m[4] = up.x;    basis.m[5] = up.y;    basis.m[6] = up.z;
    basis.m[8] = fwd.x;   basis.m[9] = fwd.y;   basis.m[10] = fwd.z;

    const Quat lean = Quat::FromAxisAngle({1, 0, 0}, bodyPitch_) * Quat::FromAxisAngle({0, 0, 1}, bodyRoll_);
    const Vec3 bodyPos = position_ + Vec3(0.0f, suspensionOffset_, 0.0f);
    return Mat4::Translation(bodyPos) * basis * Mat4::FromQuat(lean);
}

} // namespace nova
