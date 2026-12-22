#pragma once

#include "AI/TrafficSystem.h"
#include "Audio/AudioEngine.h"
#include "Core/Math.h"
#include "Core/Types.h"
#include "Platform/Input.h"
#include "Vehicles/RoverVehicle.h"
#include "Weather/WeatherSystem.h"
#include "World/OpenWorld.h"
#include <string>
#include <vector>

namespace nova {

enum class GamePhase : u8 {
    Title = 0,
    Playing = 1,
    Victory = 2,
};

enum class CameraMode : u8 {
    Chase = 0,
    FarChase = 1,
    Hood = 2,
    Orbit = 3,
};

inline const char* CameraModeName(CameraMode m) noexcept {
    switch (m) {
        case CameraMode::Chase:    return "CHASE";
        case CameraMode::FarChase: return "FAR";
        case CameraMode::Hood:     return "HOOD";
        case CameraMode::Orbit:    return "ORBIT";
    }
    return "CHASE";
}

struct Particle {
    Vec3 position{};
    Vec3 velocity{};
    Vec4 color{1, 1, 1, 1};
    f32 size = 0.25f;
    f32 life = 0.0f;
    f32 maxLife = 1.0f;
};

struct TouchDriveControls {
    bool left = false;
    bool right = false;
    bool gas = false;
    bool brake = false;
    bool boost = false;
    bool drift = false;
};

struct SaveData {
    u32 bestScore = 0;
    f32 bestTimeSec = 0.0f; // 0 means no completion yet
    u32 totalRelaysLit = 0;
};

class SolarisGame {
public:
    void Initialize();
    void SetStoragePath(const std::string& internalDir);
    void StartGame();
    void RestartRun();
    void Update(const InputState& input, const TouchDriveControls& touch, f32 dt);

    void CycleCameraMode() noexcept {
        camMode_ = static_cast<CameraMode>((static_cast<u8>(camMode_) + 1) % 4);
    }
    void CycleWeather() noexcept { weather_.CycleMode(); }
    void ToggleMute() noexcept { audio_.ToggleMute(); }
    void ToggleDebugHud() noexcept { showDebugHud_ = !showDebugHud_; }
    void PauseAudio() { audio_.Pause(); }
    void ResumeAudio() { audio_.Resume(); }
    void ShutdownAudio() { audio_.Shutdown(); }

    // Camera matrices evaluated smoothly from active mode + rover transform
    void ComputeCameraView(Vec3& outEye, Vec3& outTarget, f32& outFovDeg) const noexcept;

    [[nodiscard]] GamePhase Phase() const noexcept { return phase_; }
    [[nodiscard]] CameraMode ActiveCameraMode() const noexcept { return camMode_; }
    [[nodiscard]] bool ShowDebugHud() const noexcept { return showDebugHud_; }
    [[nodiscard]] bool IsMuted() const noexcept { return audio_.IsMuted(); }
    [[nodiscard]] const OpenWorld& World() const noexcept { return world_; }
    [[nodiscard]] const RoverVehicle& Rover() const noexcept { return rover_; }
    [[nodiscard]] const TrafficSystem& Traffic() const noexcept { return traffic_; }
    [[nodiscard]] const WeatherSystem& Weather() const noexcept { return weather_; }
    [[nodiscard]] const std::vector<Particle>& Particles() const noexcept { return particles_; }
    [[nodiscard]] const SaveData& Save() const noexcept { return save_; }

    [[nodiscard]] u32 Score() const noexcept { return score_; }
    [[nodiscard]] f32 RunTimeSec() const noexcept { return runTimeSec_; }
    [[nodiscard]] f32 WorldTimeSec() const noexcept { return worldTimeSec_; }
    [[nodiscard]] f32 RelayProgress() const noexcept {
        return static_cast<f32>(world_.LitRelayCount()) / 12.0f;
    }
    [[nodiscard]] const char* BannerText() const noexcept { return bannerText_.c_str(); }
    [[nodiscard]] f32 BannerTimer() const noexcept { return bannerTimer_; }

private:
    void LoadSave();
    void WriteSave() const;
    void SpawnBurst(const Vec3& pos, const Vec4& col, u32 count, f32 speed);
    void UpdateParticles(f32 dt);
    void ShowBanner(const std::string& text, f32 durationSec);

    OpenWorld world_;
    RoverVehicle rover_;
    TrafficSystem traffic_;
    WeatherSystem weather_;
    AudioEngine audio_;
    std::vector<Particle> particles_;

    GamePhase phase_ = GamePhase::Title;
    CameraMode camMode_ = CameraMode::Chase;
    bool showDebugHud_ = false;
    std::string savePath_;
    SaveData save_{};

    u32 score_ = 0;
    f32 runTimeSec_ = 0.0f;
    f32 worldTimeSec_ = 0.0f;
    std::string bannerText_;
    f32 bannerTimer_ = 0.0f;

    // Smooth camera state
    Vec3 camEye_{0, 12, -32};
    Vec3 camTarget_{0, 2, 0};
    f32 camFovDeg_ = 58.0f;
    f32 camPeekYaw_ = 0.0f;
    f32 camOrbitYaw_ = 0.55f;
    f32 camOrbitPitch_ = 0.34f;
    f32 camOrbitDist_ = 28.0f;
    f32 particleSpawnAccum_ = 0.0f;
    u32 fxRng_ = 0x55AA1234u;
};

} // namespace nova
