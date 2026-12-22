#pragma once

#include "Core/Types.h"
#include <string>

namespace nova {

enum class ThermalStatus : i32 {
    None = 0,
    Light = 1,
    Moderate = 2,
    Severe = 3,
    Critical = 4,
    Emergency = 5,
    Shutdown = 6,
};

inline const char* ThermalStatusName(ThermalStatus s) noexcept {
    switch (s) {
        case ThermalStatus::None:      return "OK";
        case ThermalStatus::Light:     return "LIGHT";
        case ThermalStatus::Moderate:  return "MOD";
        case ThermalStatus::Severe:    return "SEVERE";
        case ThermalStatus::Critical:  return "CRIT";
        case ThermalStatus::Emergency: return "EMERG";
        case ThermalStatus::Shutdown:  return "SHUTDN";
    }
    return "UNK";
}

struct DeviceInfo {
    u32 screenWidth = 1280;
    u32 screenHeight = 720;
    f32 refreshRateHz = 60.0f;
    f32 densityDpi = 320.0f;
    i32 sdkLevel = 0;
    ThermalStatus thermalStatus = ThermalStatus::None;
    std::string internalStoragePath;
    std::string externalStoragePath;

    [[nodiscard]] f32 AspectRatio() const noexcept {
        return screenHeight > 0 ? static_cast<f32>(screenWidth) / static_cast<f32>(screenHeight) : 16.0f / 9.0f;
    }
};

} // namespace nova
