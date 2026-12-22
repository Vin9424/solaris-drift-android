#include "Weather/WeatherSystem.h"
#include <cmath>

namespace nova {

void WeatherSystem::Update(f32 dt, f32 timeSec, f32 relayProgress) noexcept {
    const f32 p = Clamp(relayProgress, 0.0f, 1.0f);
    AtmosphereState target{};

    // World starts slightly dusky until player restores the 12 Solar Relays
    switch (mode_) {
        case WeatherMode::Sunny:
            target.skyZenith = Vec3::Lerp({0.10f, 0.22f, 0.50f}, {0.13f, 0.42f, 0.88f}, p);
            target.skyHorizon = Vec3::Lerp({0.78f, 0.54f, 0.46f}, {0.72f, 0.86f, 0.98f}, p);
            target.sunDir = Vec3(0.55f, Lerp(0.32f, 0.82f, p) + std::sin(timeSec * 0.03f) * 0.06f, 0.45f).Normalized();
            target.sunColor = Vec3::Lerp({3.0f, 2.1f, 1.55f}, {3.8f, 3.65f, 3.30f}, p);
            target.fogDensity = Lerp(0.0052f, 0.0026f, p);
            target.rainIntensity = 0.0f;
            target.windStrength = 0.8f;
            target.headlightFactor = Lerp(0.65f, 0.10f, p);
            target.waveChoppiness = 0.35f;
            break;

        case WeatherMode::Golden:
            target.skyZenith = {0.12f, 0.20f, 0.48f};
            target.skyHorizon = {0.98f, 0.52f, 0.26f};
            target.sunDir = Vec3(0.82f, 0.24f, 0.52f).Normalized();
            target.sunColor = {4.2f, 2.25f, 1.15f};
            target.fogDensity = 0.0044f;
            target.rainIntensity = 0.0f;
            target.windStrength = 1.1f;
            target.headlightFactor = 0.85f;
            target.waveChoppiness = 0.45f;
            break;

        case WeatherMode::Mist:
            target.skyZenith = {0.20f, 0.32f, 0.42f};
            target.skyHorizon = {0.58f, 0.68f, 0.72f};
            target.sunDir = Vec3(-0.35f, 0.48f, 0.70f).Normalized();
            target.sunColor = {1.8f, 2.0f, 2.15f};
            target.fogDensity = 0.0088f;
            target.rainIntensity = 0.0f;
            target.windStrength = 0.5f;
            target.headlightFactor = 0.90f;
            target.waveChoppiness = 0.22f;
            break;

        case WeatherMode::Storm:
            target.skyZenith = {0.06f, 0.09f, 0.15f};
            target.skyHorizon = {0.22f, 0.28f, 0.35f};
            target.sunDir = Vec3(0.30f, 0.45f, 0.65f).Normalized();
            target.sunColor = {0.95f, 1.10f, 1.30f};
            target.fogDensity = 0.0092f;
            target.rainIntensity = 1.0f;
            target.windStrength = 2.4f;
            target.headlightFactor = 1.4f;
            target.waveChoppiness = 1.15f;
            break;
    }

    // Periodic subtle lightning flash during Storm weather
    if (mode_ == WeatherMode::Storm) {
        lightningCooldown_ -= dt;
        if (lightningCooldown_ <= 0.0f) {
            lightningFlash_ = 1.0f;
            lightningCooldown_ = 4.2f + std::fmod(std::fabs(std::sin(timeSec * 17.3f)) * 5.0f, 5.0f);
        }
        lightningFlash_ = std::max(0.0f, lightningFlash_ - dt * 5.2f);
        target.skyZenith += Vec3(0.45f, 0.52f, 0.70f) * lightningFlash_;
        target.skyHorizon += Vec3(0.55f, 0.62f, 0.78f) * lightningFlash_;
        target.sunColor += Vec3(2.8f, 3.0f, 3.8f) * lightningFlash_;
    } else {
        lightningFlash_ = 0.0f;
    }

    if (!initialized_) {
        current_ = target;
        initialized_ = true;
        return;
    }

    const f32 blend = Clamp(dt * 2.2f, 0.0f, 1.0f);
    current_.skyZenith = Vec3::Lerp(current_.skyZenith, target.skyZenith, blend);
    current_.skyHorizon = Vec3::Lerp(current_.skyHorizon, target.skyHorizon, blend);
    current_.sunDir = Vec3::Lerp(current_.sunDir, target.sunDir, blend).Normalized();
    current_.sunColor = Vec3::Lerp(current_.sunColor, target.sunColor, blend);
    current_.fogDensity = Lerp(current_.fogDensity, target.fogDensity, blend);
    current_.rainIntensity = Lerp(current_.rainIntensity, target.rainIntensity, blend);
    current_.windStrength = Lerp(current_.windStrength, target.windStrength, blend);
    current_.headlightFactor = Lerp(current_.headlightFactor, target.headlightFactor, blend);
    current_.waveChoppiness = Lerp(current_.waveChoppiness, target.waveChoppiness, blend);
}

} // namespace nova
