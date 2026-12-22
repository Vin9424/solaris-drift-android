#include "Weather/WeatherSystem.h"
#include <cmath>

namespace nova {

void WeatherSystem::Update(f32 dt, f32 timeSec, f32 relayProgress) noexcept {
    const f32 p = Clamp(relayProgress, 0.0f, 1.0f);
    AtmosphereState target{};

    // Crisp LINEAR-space sky & sun palettes — vibrant daylight without milky fog soup!
    switch (mode_) {
        case WeatherMode::Sunny:
            target.skyZenith = Vec3::Lerp({0.045f, 0.16f, 0.58f}, {0.035f, 0.24f, 0.78f}, p);
            target.skyHorizon = Vec3::Lerp({0.34f, 0.54f, 0.78f}, {0.32f, 0.62f, 0.88f}, p);
            target.sunDir = Vec3(0.58f, Lerp(0.54f, 0.78f, p) + std::sin(timeSec * 0.03f) * 0.04f, 0.42f).Normalized();
            target.sunColor = Vec3::Lerp({3.9f, 3.5f, 2.85f}, {4.4f, 4.15f, 3.65f}, p);
            target.fogDensity = Lerp(0.0022f, 0.0014f, p);
            target.rainIntensity = 0.0f;
            target.windStrength = 0.8f;
            target.headlightFactor = Lerp(0.45f, 0.12f, p);
            target.waveChoppiness = 0.35f;
            break;

        case WeatherMode::Golden:
            target.skyZenith = {0.055f, 0.11f, 0.42f};
            target.skyHorizon = {0.92f, 0.36f, 0.14f};
            target.sunDir = Vec3(0.84f, 0.25f, 0.48f).Normalized();
            target.sunColor = {5.2f, 2.35f, 0.92f};
            target.fogDensity = 0.0024f;
            target.rainIntensity = 0.0f;
            target.windStrength = 1.0f;
            target.headlightFactor = 1.1f;
            target.waveChoppiness = 0.45f;
            break;

        case WeatherMode::Mist:
            target.skyZenith = {0.10f, 0.20f, 0.32f};
            target.skyHorizon = {0.36f, 0.48f, 0.56f};
            target.sunDir = Vec3(-0.42f, 0.48f, 0.68f).Normalized();
            target.sunColor = {2.1f, 2.35f, 2.55f};
            target.fogDensity = 0.0052f;
            target.rainIntensity = 0.0f;
            target.windStrength = 0.5f;
            target.headlightFactor = 1.0f;
            target.waveChoppiness = 0.22f;
            break;

        case WeatherMode::Storm:
            target.skyZenith = {0.025f, 0.042f, 0.088f};
            target.skyHorizon = {0.095f, 0.135f, 0.195f};
            target.sunDir = Vec3(0.32f, 0.46f, 0.64f).Normalized();
            target.sunColor = {1.15f, 1.35f, 1.65f};
            target.fogDensity = 0.0056f;
            target.rainIntensity = 1.0f;
            target.windStrength = 2.4f;
            target.headlightFactor = 1.8f;
            target.waveChoppiness = 1.15f;
            break;
    }

    if (mode_ == WeatherMode::Storm) {
        lightningCooldown_ -= dt;
        if (lightningCooldown_ <= 0.0f) {
            lightningFlash_ = 1.0f;
            lightningCooldown_ = 4.2f + std::fmod(std::fabs(std::sin(timeSec * 17.3f)) * 5.0f, 5.0f);
        }
        lightningFlash_ = std::max(0.0f, lightningFlash_ - dt * 5.2f);
        target.skyZenith += Vec3(0.32f, 0.38f, 0.58f) * lightningFlash_;
        target.skyHorizon += Vec3(0.42f, 0.48f, 0.68f) * lightningFlash_;
        target.sunColor += Vec3(2.8f, 3.0f, 4.0f) * lightningFlash_;
    } else {
        lightningFlash_ = 0.0f;
    }

    if (!initialized_) {
        current_ = target;
        initialized_ = true;
        return;
    }

    const f32 blend = Clamp(dt * 2.4f, 0.0f, 1.0f);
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
