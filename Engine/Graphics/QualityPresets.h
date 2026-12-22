#pragma once

#include "Core/Types.h"

namespace nova {

enum class QualityPreset : u8 {
    Low = 0,
    Medium = 1,
    High = 2,
    Ultra = 3,
};

enum class GpuVendor : u8 {
    Unknown = 0,
    QualcommAdreno,
    ArmMali,
    ImaginationPowerVR,
    SamsungXclipse,
    GoogleSwiftShader,
    Nvidia,
    Amd,
    Intel,
};

inline const char* QualityPresetName(QualityPreset p) noexcept {
    switch (p) {
        case QualityPreset::Low:    return "LOW";
        case QualityPreset::Medium: return "MED";
        case QualityPreset::High:   return "HIGH";
        case QualityPreset::Ultra:  return "ULTRA";
    }
    return "MED";
}

inline const char* GpuVendorName(GpuVendor v) noexcept {
    switch (v) {
        case GpuVendor::QualcommAdreno:     return "Adreno";
        case GpuVendor::ArmMali:            return "Mali";
        case GpuVendor::ImaginationPowerVR: return "PowerVR";
        case GpuVendor::SamsungXclipse:     return "Xclipse";
        case GpuVendor::GoogleSwiftShader:  return "SwiftShader";
        case GpuVendor::Nvidia:             return "NVIDIA";
        case GpuVendor::Amd:                return "AMD";
        case GpuVendor::Intel:              return "Intel";
        case GpuVendor::Unknown:            return "Unknown";
    }
    return "Unknown";
}

inline GpuVendor DetectGpuVendor(u32 vendorId, std::string_view deviceName) noexcept {
    if (vendorId == 0x5143 || deviceName.find("Adreno") != std::string_view::npos) {
        return GpuVendor::QualcommAdreno;
    }
    if (vendorId == 0x13B5 || deviceName.find("Mali") != std::string_view::npos ||
        deviceName.find("Immortalis") != std::string_view::npos) {
        return GpuVendor::ArmMali;
    }
    if (vendorId == 0x1010 || deviceName.find("PowerVR") != std::string_view::npos) {
        return GpuVendor::ImaginationPowerVR;
    }
    if (deviceName.find("Xclipse") != std::string_view::npos) {
        return GpuVendor::SamsungXclipse;
    }
    if (deviceName.find("SwiftShader") != std::string_view::npos || vendorId == 0x1AE0) {
        return GpuVendor::GoogleSwiftShader;
    }
    if (vendorId == 0x10DE) return GpuVendor::Nvidia;
    if (vendorId == 0x1002) return GpuVendor::Amd;
    if (vendorId == 0x8086) return GpuVendor::Intel;
    return GpuVendor::Unknown;
}

struct QualitySettings {
    QualityPreset preset = QualityPreset::Medium;
    f32 renderScale = 1.0f;       // Reserved for offscreen DRS pass (Phase 2)
    f32 drawDistance = 120.0f;    // Scene visibility distance in meters
    f32 fogDensity = 0.012f;      // Atmospheric fog strength
    u8 maxQualityTier = 2;        // Filters scene objects by minQualityTier
    bool enableSpecularGGX = true;
    bool enableAtmosphericClouds = true;
    bool enableAcesToneMap = true;
    bool enableAnisotropy = false;
    u32 targetFps = 60;
    u32 gpuMemoryBudgetMB = 384;
};

inline QualitySettings GetQualitySettings(QualityPreset preset) noexcept {
    QualitySettings s{};
    s.preset = preset;
    switch (preset) {
        case QualityPreset::Low:
            s.renderScale = 0.75f;
            s.drawDistance = 165.0f;
            s.fogDensity = 0.0085f;
            s.maxQualityTier = 0;
            s.enableSpecularGGX = false;
            s.enableAtmosphericClouds = false;
            s.enableAcesToneMap = true;
            s.enableAnisotropy = false;
            s.targetFps = 30;
            s.gpuMemoryBudgetMB = 256;
            break;
        case QualityPreset::Medium:
            s.renderScale = 0.90f;
            s.drawDistance = 240.0f;
            s.fogDensity = 0.0055f;
            s.maxQualityTier = 1;
            s.enableSpecularGGX = true;
            s.enableAtmosphericClouds = true;
            s.enableAcesToneMap = true;
            s.enableAnisotropy = false;
            s.targetFps = 60;
            s.gpuMemoryBudgetMB = 384;
            break;
        case QualityPreset::High:
            s.renderScale = 1.0f;
            s.drawDistance = 320.0f;
            s.fogDensity = 0.0040f;
            s.maxQualityTier = 2;
            s.enableSpecularGGX = true;
            s.enableAtmosphericClouds = true;
            s.enableAcesToneMap = true;
            s.enableAnisotropy = true;
            s.targetFps = 60;
            s.gpuMemoryBudgetMB = 512;
            break;
        case QualityPreset::Ultra:
            s.renderScale = 1.0f;
            s.drawDistance = 440.0f;
            s.fogDensity = 0.0030f;
            s.maxQualityTier = 3;
            s.enableSpecularGGX = true;
            s.enableAtmosphericClouds = true;
            s.enableAcesToneMap = true;
            s.enableAnisotropy = true;
            s.targetFps = 120;
            s.gpuMemoryBudgetMB = 768;
            break;
    }
    return s;
}

inline QualityPreset SelectAutoQualityPreset(GpuVendor vendor, u64 deviceLocalMemoryBytes) noexcept {
    const u64 mb = deviceLocalMemoryBytes / (1024ull * 1024ull);
    if (vendor == GpuVendor::GoogleSwiftShader || vendor == GpuVendor::ImaginationPowerVR) {
        return QualityPreset::Low;
    }
    if (mb >= 6144) return QualityPreset::High;
    if (mb >= 3072) return QualityPreset::Medium;
    return QualityPreset::Low;
}

} // namespace nova
