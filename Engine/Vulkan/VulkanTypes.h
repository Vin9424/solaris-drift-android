#pragma once

#include "Core/Math.h"
#include "Core/Types.h"
#include "Graphics/QualityPresets.h"

#include <vulkan/vulkan.h>
#include <string>

namespace nova {

struct GpuCapabilities {
    std::string deviceName = "Unknown GPU";
    u32 vendorId = 0;
    u32 deviceId = 0;
    u32 apiVersion = 0;
    u32 driverVersion = 0;
    GpuVendor vendor = GpuVendor::Unknown;
    VkPhysicalDeviceType deviceType = VK_PHYSICAL_DEVICE_TYPE_OTHER;

    u64 deviceLocalMemoryBytes = 0;
    u32 maxImageDimension2D = 4096;
    u32 maxPushConstantsSize = 128;

    bool supportsAstcLdr = false;
    bool supportsEtc2 = false;
    bool supportsSamplerAnisotropy = false;
    bool supportsShaderInt16 = false;
    bool supportsMultiDrawIndirect = false;
};

// Matches GlobalUBO layout in sky.frag / pbr_basic.vert / pbr_basic.frag (std140)
struct alignas(16) GlobalUBO {
    Mat4 view;
    Mat4 proj;
    Mat4 viewProj;
    Mat4 lightViewProj;
    Vec4 cameraPos;   // xyz = pos, w = timeSec
    Vec4 sunDir;      // xyz = dir TO sun, w = fogDensity
    Vec4 sunColor;    // rgb = radiance, w = flags bitfield
    Vec4 camForward;  // xyz = forward, w = tanHalfFovY
    Vec4 camRight;    // xyz = right, w = aspect
    Vec4 camUp;       // xyz = up, w = preRotationRad
    Vec4 skyZenith;   // rgb = zenith
    Vec4 skyHorizon;  // rgb = horizon
};

// 96 bytes (safely under Vulkan's 128-byte guaranteed mobile minimum)
struct alignas(16) ObjectPushConstants {
    Mat4 model;
    Vec4 baseColor;
    Vec4 materialParams; // x=metallic, y=roughness, z=emissive, w=facadeGrid
};

static_assert(sizeof(ObjectPushConstants) <= 128, "Push constant exceeds mobile Vulkan minimum");

inline const char* VkResultToString(VkResult r) noexcept {
    switch (r) {
        case VK_SUCCESS: return "VK_SUCCESS";
        case VK_NOT_READY: return "VK_NOT_READY";
        case VK_TIMEOUT: return "VK_TIMEOUT";
        case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
        case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
        case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
        case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
        case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
        case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
        case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
        case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
        default: return "VK_ERROR_OTHER";
    }
}

} // namespace nova
