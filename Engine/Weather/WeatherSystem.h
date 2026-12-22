#pragma once

#include "Core/Math.h"
#include "Core/Types.h"

namespace nova {

enum class WeatherMode : u8 {
    Sunny = 0,
    Golden = 1,
    Mist = 2,
    Storm = 3,
};

inline const char* WeatherModeName(WeatherMode m) noexcept {
    switch (m) {
        case WeatherMode::Sunny:  return "SUN";
        case WeatherMode::Golden: return "GOLD";
        case WeatherMode::Mist:   return "MIST";
        case WeatherMode::Storm:  return "STRM";
    }
    return "SUN";
}

struct AtmosphereState {
    Vec3 skyZenith{};
    Vec3 skyHorizon{};
    Vec3 sunDir{};
    Vec3 sunColor{};
    f32 fogDensity = 0.0045f;
    f32 rainIntensity = 0.0f;
    f32 windStrength = 1.0f;
    f32 headlightFactor = 0.15f;
    f32 waveChoppiness = 0.35f;
};

class WeatherSystem {
public:
    void SetMode(WeatherMode mode) noexcept { mode_ = mode; }
    void CycleMode() noexcept { mode_ = static_cast<WeatherMode>((static_cast<u8>(mode_) + 1) % 4); }
    [[nodiscard]] WeatherMode Mode() const noexcept { return mode_; }

    // Evaluates blended atmosphere influenced by both chosen weather AND lit Solar Relay grid progress [0..1]
    void Update(f32 dt, f32 timeSec, f32 relayProgress) noexcept;
    [[nodiscard]] const AtmosphereState& State() const noexcept { return current_; }

private:
    WeatherMode mode_ = WeatherMode::Sunny;
    AtmosphereState current_{};
    f32 lightningFlash_ = 0.0f;
    f32 lightningCooldown_ = 4.5f;
    bool initialized_ = false;
};

} // namespace nova
