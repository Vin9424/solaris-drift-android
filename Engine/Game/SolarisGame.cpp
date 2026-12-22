#include "Game/SolarisGame.h"
#include "Core/Log.h"
#include "Terrain/WorldTerrain.h"

#include <algorithm>
#include <cmath>
#include <fstream>

namespace nova {

namespace {
constexpr const char* kTag = "SOLARIS";
constexpr f32 kRelayTriggerRadius = 7.6f;
constexpr f32 kCrystalPickupRadius = 3.8f;

f32 Rand01(u32& s) noexcept {
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    return static_cast<f32>(s & 0x00FFFFFFu) / static_cast<f32>(0x01000000u);
}
} // namespace

void SolarisGame::Initialize() {
    world_.Build();
    traffic_.Initialize();
    audio_.Initialize();
    particles_.reserve(256);

    const f32 startY = WorldTerrain::SampleHeight(0.0f, 8.0f) + RoverVehicle::kWheelRadius + 0.35f;
    rover_.Reset({0.0f, startY, 8.0f}, kPi); // Facing North straight toward Citadel Gate relay!
    weather_.SetMode(WeatherMode::Sunny);
    weather_.Update(0.016f, 0.0f, 0.0f);

    phase_ = GamePhase::Title;
    score_ = 0;
    runTimeSec_ = 0.0f;
    worldTimeSec_ = 0.0f;
    camMode_ = CameraMode::Chase;
    camEye_ = {0, 12, -26};
    camTarget_ = {0, 2, 0};
    ShowBanner("IGNITE ALL 12 SOLAR RELAYS", 0.0f);
    NOVA_LOGI(kTag, "Solaris Drift initialized (%zu props, %zu relays, %zu crystals, %zu ramps)",
              world_.Props().size(), world_.Relays().size(), world_.Crystals().size(), world_.Ramps().size());
}

void SolarisGame::SetStoragePath(const std::string& internalDir) {
    if (internalDir.empty()) return;
    savePath_ = internalDir + "/solaris_save.txt";
    LoadSave();
}

void SolarisGame::LoadSave() {
    if (savePath_.empty()) return;
    std::ifstream in(savePath_);
    if (!in.is_open()) return;
    in >> save_.bestScore >> save_.bestTimeSec >> save_.totalRelaysLit;
    NOVA_LOGI(kTag, "Loaded save: bestScore=%u bestTime=%.1fs totalRelays=%u",
              save_.bestScore, save_.bestTimeSec, save_.totalRelaysLit);
}

void SolarisGame::WriteSave() const {
    if (savePath_.empty()) return;
    std::ofstream out(savePath_);
    if (!out.is_open()) return;
    out << save_.bestScore << " " << save_.bestTimeSec << " " << save_.totalRelaysLit << "\n";
}

void SolarisGame::StartGame() {
    if (phase_ == GamePhase::Title) {
        phase_ = GamePhase::Playing;
        runTimeSec_ = 0.0f;
        camPeekYaw_ = 0.0f;
        ShowBanner("DRIVE THROUGH CITADEL GATE", 3.2f);
        audio_.TriggerBoostPad();
    } else if (phase_ == GamePhase::Victory) {
        RestartRun();
    }
}

void SolarisGame::RestartRun() {
    world_.ResetCollectibles();
    particles_.clear();
    const f32 startY = WorldTerrain::SampleHeight(0.0f, 8.0f) + RoverVehicle::kWheelRadius + 0.35f;
    rover_.Reset({0.0f, startY, 8.0f}, kPi);
    score_ = 0;
    runTimeSec_ = 0.0f;
    phase_ = GamePhase::Playing;
    camPeekYaw_ = 0.0f;
    camMode_ = CameraMode::Chase;
    ShowBanner("NEW EXPEDITION STARTED", 2.8f);
    audio_.TriggerBoostPad();
}

void SolarisGame::ShowBanner(const std::string& text, f32 durationSec) {
    bannerText_ = text;
    bannerTimer_ = durationSec;
}

void SolarisGame::SpawnBurst(const Vec3& pos, const Vec4& col, u32 count, f32 speed) {
    for (u32 i = 0; i < count && particles_.size() < 240; ++i) {
        const f32 ang = Rand01(fxRng_) * kTwoPi;
        const f32 up = Rand01(fxRng_) * 0.9f + 0.3f;
        const f32 spd = (0.4f + Rand01(fxRng_) * 0.8f) * speed;
        Particle p{};
        p.position = pos;
        p.velocity = {std::cos(ang) * spd, up * spd, std::sin(ang) * spd};
        p.color = col;
        p.size = 0.22f + Rand01(fxRng_) * 0.26f;
        p.maxLife = 0.45f + Rand01(fxRng_) * 0.55f;
        p.life = p.maxLife;
        particles_.push_back(p);
    }
}

void SolarisGame::UpdateParticles(f32 dt) {
    // Emit exhaust/boost sparks and drift dust while driving
    particleSpawnAccum_ += dt;
    const f32 emitInterval = rover_.IsBoosting() ? 0.018f : (rover_.DriftSlip() > 0.30f ? 0.025f : 0.06f);
    if (phase_ != GamePhase::Title && particleSpawnAccum_ >= emitInterval && particles_.size() < 220) {
        particleSpawnAccum_ = 0.0f;
        const Vec3 fwd = rover_.Forward();
        const Vec3 right = rover_.Right();
        if (rover_.IsBoosting()) {
            Particle p{};
            p.position = rover_.Position() - fwd * 2.2f + right * ((Rand01(fxRng_) - 0.5f) * 1.1f) + Vec3(0, 0.2f, 0);
            p.velocity = -fwd * 8.0f + Vec3((Rand01(fxRng_) - 0.5f) * 2.0f, 1.2f, (Rand01(fxRng_) - 0.5f) * 2.0f);
            p.color = {0.18f, 0.88f, 1.0f, 1.0f};
            p.size = 0.28f;
            p.maxLife = 0.28f;
            p.life = p.maxLife;
            particles_.push_back(p);
        } else if (rover_.DriftSlip() > 0.30f && !rover_.IsAirborne()) {
            Particle p{};
            p.position = rover_.Position() - fwd * 1.5f + right * ((Rand01(fxRng_) > 0.5f ? 1.0f : -1.0f) * 1.05f) - Vec3(0, 0.45f, 0);
            p.velocity = Vec3((Rand01(fxRng_) - 0.5f) * 2.0f, 1.5f, (Rand01(fxRng_) - 0.5f) * 2.0f);
            p.color = rover_.InWater() ? Vec4{0.72f, 0.92f, 0.98f, 1.0f} : Vec4{0.78f, 0.72f, 0.60f, 1.0f};
            p.size = 0.32f;
            p.maxLife = 0.42f;
            p.life = p.maxLife;
            particles_.push_back(p);
        }
    }

    for (std::size_t i = 0; i < particles_.size();) {
        auto& p = particles_[i];
        p.life -= dt;
        if (p.life <= 0.0f) {
            particles_[i] = particles_.back();
            particles_.pop_back();
            continue;
        }
        p.velocity.y -= 9.5f * dt;
        p.position += p.velocity * dt;
        ++i;
    }
}

void SolarisGame::Update(const InputState& input, const TouchDriveControls& touch, f32 dt) {
    dt = Clamp(dt, 0.001f, 0.05f);
    worldTimeSec_ += dt;
    if (bannerTimer_ > 0.0f) bannerTimer_ = std::max(0.0f, bannerTimer_ - dt);

    // Combine touch driving buttons + hardware keyboard/gamepad axes
    DriveInput di{};
    if (phase_ != GamePhase::Title) {
        di.steer = (touch.right ? 1.0f : 0.0f) - (touch.left ? 1.0f : 0.0f) + input.moveAxes.x;
        di.steer = Clamp(di.steer, -1.0f, 1.0f);
        di.throttle = std::max(touch.gas ? 1.0f : 0.0f, input.moveAxes.y > 0.0f ? input.moveAxes.y : 0.0f);
        di.brake = std::max(touch.brake ? 1.0f : 0.0f, input.moveAxes.y < 0.0f ? -input.moveAxes.y : 0.0f);
        di.boost = touch.boost || (input.zoomAxis < -0.2f);
        di.drift = touch.drift || (input.zoomAxis > 0.2f);
    }

    if (phase_ == GamePhase::Playing) {
        runTimeSec_ += dt;
    }

    const RoverEvents ev = rover_.Update(di, world_, dt);
    if (ev.justLanded) {
        audio_.TriggerLanding(Clamp(ev.landingSpeed / 22.0f, 0.2f, 1.0f));
        SpawnBurst(rover_.Position() - Vec3(0, 0.5f, 0), {0.85f, 0.80f, 0.68f, 1.0f}, 10, 5.0f);
    }
    if (ev.hitBoostPad) {
        audio_.TriggerBoostPad();
        score_ += 50;
        SpawnBurst(rover_.Position(), {0.15f, 0.90f, 1.0f, 1.0f}, 12, 8.0f);
    }
    if (ev.bumpedWall) {
        audio_.TriggerBump();
    }

    // Check 12 Solar Relay activations
    if (phase_ != GamePhase::Title) {
        const Vec3 rp = rover_.Position();
        for (auto& relay : world_.Relays()) {
            if (relay.activated) continue;
            const f32 dx = rp.x - relay.position.x;
            const f32 dz = rp.z - relay.position.z;
            if (dx * dx + dz * dz <= kRelayTriggerRadius * kRelayTriggerRadius) {
                relay.activated = true;
                rover_.AddBoostCharge(55.0f);
                score_ += 500;
                save_.totalRelaysLit += 1;
                audio_.TriggerRelayActivated();
                SpawnBurst(relay.position + Vec3(0, 4.0f, 0), {0.20f, 0.95f, 0.55f, 1.0f}, 24, 13.0f);
                const u32 lit = world_.LitRelayCount();
                if (lit >= world_.Relays().size() && phase_ == GamePhase::Playing) {
                    phase_ = GamePhase::Victory;
                    score_ += 2000;
                    if (score_ > save_.bestScore) save_.bestScore = score_;
                    if (save_.bestTimeSec <= 0.0f || runTimeSec_ < save_.bestTimeSec) {
                        save_.bestTimeSec = runTimeSec_;
                    }
                    WriteSave();
                    audio_.TriggerVictory();
                    ShowBanner("SOLAR GRID RESTORED! VICTORY", 8.0f);
                } else {
                    if (score_ > save_.bestScore) {
                        save_.bestScore = score_;
                        WriteSave();
                    }
                    ShowBanner(std::string(relay.name) + " IGNITED (" + std::to_string(lit) + "/12)", 3.0f);
                }
            }
        }

        // Check 36 Collectible Solar Crystals
        for (auto& c : world_.Crystals()) {
            if (c.collected) continue;
            const f32 dx = rp.x - c.position.x;
            const f32 dz = rp.z - c.position.z;
            const f32 dy = std::fabs(rp.y - c.position.y);
            if (dx * dx + dz * dz <= kCrystalPickupRadius * kCrystalPickupRadius && dy < 4.5f) {
                c.collected = true;
                rover_.AddBoostCharge(28.0f);
                score_ += 100;
                if (score_ > save_.bestScore) save_.bestScore = score_;
                audio_.TriggerCrystalPickup();
                SpawnBurst(c.position, {1.0f, 0.84f, 0.22f, 1.0f}, 12, 6.5f);
            }
        }
    }

    // Update world AI, weather, particles & procedural AAudio synth
    traffic_.Update(dt, rover_.Position());
    weather_.Update(dt, worldTimeSec_, RelayProgress());
    UpdateParticles(dt);
    audio_.UpdateVehicleState(Clamp(std::fabs(rover_.SpeedMs()) / RoverVehicle::kMaxNormalSpeed, 0.0f, 1.4f),
                              rover_.DriftSlip(), rover_.IsBoosting(), rover_.IsAirborne(),
                              weather_.State().rainIntensity);

    // Update dynamic camera state
    if (phase_ == GamePhase::Title) {
        camOrbitYaw_ += dt * 0.22f;
        camOrbitYaw_ -= input.orbitDeltaPx.x * 0.005f;
        camOrbitPitch_ = Clamp(camOrbitPitch_ + input.orbitDeltaPx.y * 0.004f, 0.14f, 0.95f);
        camOrbitDist_ = Clamp(camOrbitDist_ - input.pinchDeltaPx * 0.05f, 10.0f, 70.0f);
        const Vec3 target = rover_.Position() + Vec3(0, 2.2f, 0);
        const Vec3 eye = target + Vec3(std::sin(camOrbitYaw_) * std::cos(camOrbitPitch_) * camOrbitDist_,
                                       std::sin(camOrbitPitch_) * camOrbitDist_,
                                       std::cos(camOrbitYaw_) * std::cos(camOrbitPitch_) * camOrbitDist_);
        camEye_ = Vec3::Lerp(camEye_, eye, Clamp(dt * 4.5f, 0.0f, 1.0f));
        camTarget_ = Vec3::Lerp(camTarget_, target, Clamp(dt * 5.0f, 0.0f, 1.0f));
        camFovDeg_ = Lerp(camFovDeg_, 56.0f, dt * 4.0f);
    } else if (camMode_ == CameraMode::Orbit) {
        camOrbitYaw_ -= input.orbitDeltaPx.x * 0.006f + input.lookAxes.x * 1.6f * dt;
        camOrbitPitch_ = Clamp(camOrbitPitch_ + input.orbitDeltaPx.y * 0.005f, 0.12f, 1.1f);
        camOrbitDist_ = Clamp(camOrbitDist_ - input.pinchDeltaPx * 0.04f, 8.0f, 52.0f);
        const Vec3 target = rover_.Position() + Vec3(0, 1.6f, 0);
        const Vec3 eye = target + Vec3(std::sin(camOrbitYaw_) * std::cos(camOrbitPitch_) * camOrbitDist_,
                                       std::sin(camOrbitPitch_) * camOrbitDist_,
                                       std::cos(camOrbitYaw_) * std::cos(camOrbitPitch_) * camOrbitDist_);
        camEye_ = Vec3::Lerp(camEye_, eye, Clamp(dt * 10.0f, 0.0f, 1.0f));
        camTarget_ = Vec3::Lerp(camTarget_, target, Clamp(dt * 12.0f, 0.0f, 1.0f));
        camFovDeg_ = Lerp(camFovDeg_, 58.0f, dt * 5.0f);
    } else {
        // Touch-drag peek around rover (returns smoothly behind when accelerating)
        if (std::fabs(input.orbitDeltaPx.x) > 0.5f) {
            camPeekYaw_ -= input.orbitDeltaPx.x * 0.005f;
        } else if (std::fabs(rover_.SpeedMs()) > 3.0f) {
            camPeekYaw_ = Lerp(camPeekYaw_, 0.0f, Clamp(dt * 2.5f, 0.0f, 1.0f));
        }

        const f32 totalYaw = rover_.YawRad() + camPeekYaw_;
        const Vec3 fwd(std::sin(totalYaw), 0.0f, std::cos(totalYaw));
        Vec3 desiredEye, desiredTarget;
        f32 desiredFov = 58.0f + Clamp(std::fabs(rover_.SpeedMs()) / RoverVehicle::kMaxBoostSpeed, 0.0f, 1.0f) * 14.0f;
        if (rover_.IsBoosting()) desiredFov += 6.0f;

        if (camMode_ == CameraMode::Hood) {
            desiredEye = rover_.Position() + rover_.Forward() * 0.85f + Vec3(0, 1.38f, 0);
            desiredTarget = desiredEye + rover_.Forward() * 24.0f - Vec3(0, 0.8f, 0);
        } else {
            const f32 dist = (camMode_ == CameraMode::FarChase) ? 17.5f : 11.2f;
            const f32 height = (camMode_ == CameraMode::FarChase) ? 7.2f : 4.6f;
            desiredEye = rover_.Position() - fwd * dist + Vec3(0, height, 0);
            const f32 groundAtEye = WorldTerrain::SampleHeight(desiredEye.x, desiredEye.z);
            desiredEye.y = std::max(desiredEye.y, groundAtEye + 1.8f);
            desiredTarget = rover_.Position() + rover_.Forward() * 5.0f + Vec3(0, 1.5f, 0);
        }

        const f32 followRate = (camMode_ == CameraMode::Hood) ? 24.0f : 9.0f;
        camEye_ = Vec3::Lerp(camEye_, desiredEye, Clamp(dt * followRate, 0.0f, 1.0f));
        camTarget_ = Vec3::Lerp(camTarget_, desiredTarget, Clamp(dt * 14.0f, 0.0f, 1.0f));
        camFovDeg_ = Lerp(camFovDeg_, desiredFov, Clamp(dt * 6.0f, 0.0f, 1.0f));
    }
}

void SolarisGame::ComputeCameraView(Vec3& outEye, Vec3& outTarget, f32& outFovDeg) const noexcept {
    outEye = camEye_;
    outTarget = camTarget_;
    outFovDeg = camFovDeg_;
}

} // namespace nova
