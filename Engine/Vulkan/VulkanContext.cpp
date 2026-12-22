#include "Vulkan/VulkanContext.h"
#include "Core/Log.h"

#include <cstring>
#include <set>
#include <vector>

namespace nova {

namespace {
constexpr const char* kTag = "NOVA_VK";
} // namespace

VulkanContext::~VulkanContext() {
    Shutdown();
}

Result VulkanContext::Initialize(ANativeWindow* window, bool enableValidation) {
    if (!window) {
        return Result::Fail(ResultCode::InvalidArg, "ANativeWindow is null");
    }
    if (!instance_) {
        if (auto r = CreateInstance(enableValidation); !r.ok()) return r;
    }
    DestroySurface();
    if (auto r = CreateSurface(window); !r.ok()) return r;

    if (!device_) {
        if (auto r = PickPhysicalDevice(); !r.ok()) return r;
        if (auto r = CreateLogicalDevice(); !r.ok()) return r;
        if (auto r = CreateTransientPool(); !r.ok()) return r;
    } else {
        // Verify existing graphics/present queues still support the recreated Android surface
        VkBool32 supported = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(physicalDevice_, presentFamily_, surface_, &supported);
        if (!supported) {
            NOVA_LOGW(kTag, "Recreated surface requires re-evaluating present queue");
        }
    }
    return Result::Ok();
}

Result VulkanContext::RecreateSurface(ANativeWindow* window) {
    if (!window || !instance_) {
        return Result::Fail(ResultCode::InvalidArg, "Cannot recreate surface without instance/window");
    }
    WaitIdle();
    DestroySurface();
    return CreateSurface(window);
}

void VulkanContext::DestroySurface() {
    if (instance_ && surface_) {
        vkDestroySurfaceKHR(instance_, surface_, nullptr);
        surface_ = VK_NULL_HANDLE;
    }
}

void VulkanContext::Shutdown() {
    if (device_) {
        vkDeviceWaitIdle(device_);
        if (transientPool_) {
            vkDestroyCommandPool(device_, transientPool_, nullptr);
            transientPool_ = VK_NULL_HANDLE;
        }
        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
    }
    DestroySurface();
    if (instance_) {
        vkDestroyInstance(instance_, nullptr);
        instance_ = VK_NULL_HANDLE;
    }
    physicalDevice_ = VK_NULL_HANDLE;
    graphicsQueue_ = VK_NULL_HANDLE;
    presentQueue_ = VK_NULL_HANDLE;
    graphicsFamily_ = UINT32_MAX;
    presentFamily_ = UINT32_MAX;
}

Result VulkanContext::CreateInstance(bool enableValidation) {
    u32 extCount = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &extCount, nullptr);
    std::vector<VkExtensionProperties> availExts(extCount);
    vkEnumerateInstanceExtensionProperties(nullptr, &extCount, availExts.data());

    std::vector<const char*> exts = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_KHR_ANDROID_SURFACE_EXTENSION_NAME,
    };

    auto hasLayer = [](const char* name) {
        u32 count = 0;
        vkEnumerateInstanceLayerProperties(&count, nullptr);
        std::vector<VkLayerProperties> layers(count);
        vkEnumerateInstanceLayerProperties(&count, layers.data());
        for (const auto& l : layers) {
            if (std::strcmp(l.layerName, name) == 0) return true;
        }
        return false;
    };

    std::vector<const char*> layers;
    validationEnabled_ = false;
    if (enableValidation && hasLayer("VK_LAYER_KHRONOS_validation")) {
        layers.push_back("VK_LAYER_KHRONOS_validation");
        validationEnabled_ = true;
        NOVA_LOGI(kTag, "Enabling VK_LAYER_KHRONOS_validation");
    }

    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "NOVA Engine Android";
    appInfo.applicationVersion = VK_MAKE_VERSION(kEngineVersionMajor, kEngineVersionMinor, kEngineVersionPatch);
    appInfo.pEngineName = "NOVA ENGINE";
    appInfo.engineVersion = VK_MAKE_VERSION(kEngineVersionMajor, kEngineVersionMinor, kEngineVersionPatch);
    appInfo.apiVersion = VK_API_VERSION_1_1;

    VkInstanceCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo = &appInfo;
    ci.enabledExtensionCount = static_cast<u32>(exts.size());
    ci.ppEnabledExtensionNames = exts.data();
    ci.enabledLayerCount = static_cast<u32>(layers.size());
    ci.ppEnabledLayerNames = layers.empty() ? nullptr : layers.data();

    VkResult res = vkCreateInstance(&ci, nullptr, &instance_);
    if (res != VK_SUCCESS) {
        // Fallback to Vulkan 1.0 API version on older drivers
        appInfo.apiVersion = VK_API_VERSION_1_0;
        res = vkCreateInstance(&ci, nullptr, &instance_);
        if (res != VK_SUCCESS) {
            return Result::Fail(ResultCode::VulkanError, std::string("vkCreateInstance failed: ") + VkResultToString(res));
        }
    }
    NOVA_LOGI(kTag, "Vulkan instance created (validation=%d)", validationEnabled_ ? 1 : 0);
    return Result::Ok();
}

Result VulkanContext::CreateSurface(ANativeWindow* window) {
    VkAndroidSurfaceCreateInfoKHR ci{};
    ci.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
    ci.window = window;
    const VkResult res = vkCreateAndroidSurfaceKHR(instance_, &ci, nullptr, &surface_);
    if (res != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError,
                            std::string("vkCreateAndroidSurfaceKHR failed: ") + VkResultToString(res));
    }
    return Result::Ok();
}

void VulkanContext::QueryCapabilities(VkPhysicalDevice dev) {
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(dev, &props);

    VkPhysicalDeviceFeatures feats{};
    vkGetPhysicalDeviceFeatures(dev, &feats);

    VkPhysicalDeviceMemoryProperties memProps{};
    vkGetPhysicalDeviceMemoryProperties(dev, &memProps);

    caps_ = {};
    caps_.deviceName = props.deviceName;
    caps_.vendorId = props.vendorID;
    caps_.deviceId = props.deviceID;
    caps_.apiVersion = props.apiVersion;
    caps_.driverVersion = props.driverVersion;
    caps_.deviceType = props.deviceType;
    caps_.vendor = DetectGpuVendor(props.vendorID, props.deviceName);
    caps_.maxImageDimension2D = props.limits.maxImageDimension2D;
    caps_.maxPushConstantsSize = props.limits.maxPushConstantsSize;

    caps_.supportsAstcLdr = feats.textureCompressionASTC_LDR == VK_TRUE;
    caps_.supportsEtc2 = feats.textureCompressionETC2 == VK_TRUE;
    caps_.supportsSamplerAnisotropy = feats.samplerAnisotropy == VK_TRUE;
    caps_.supportsShaderInt16 = feats.shaderInt16 == VK_TRUE;
    caps_.supportsMultiDrawIndirect = feats.multiDrawIndirect == VK_TRUE;

    u64 localBytes = 0;
    for (u32 i = 0; i < memProps.memoryHeapCount; ++i) {
        if ((memProps.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0) {
            localBytes += memProps.memoryHeaps[i].size;
        }
    }
    caps_.deviceLocalMemoryBytes = localBytes;
}

Result VulkanContext::PickPhysicalDevice() {
    u32 count = 0;
    vkEnumeratePhysicalDevices(instance_, &count, nullptr);
    if (count == 0) {
        return Result::Fail(ResultCode::NotSupported, "No Vulkan physical device available");
    }
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(instance_, &count, devices.data());

    int bestScore = -1;
    VkPhysicalDevice bestDev = VK_NULL_HANDLE;
    u32 bestGraphics = UINT32_MAX;
    u32 bestPresent = UINT32_MAX;

    for (VkPhysicalDevice dev : devices) {
        u32 qCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(dev, &qCount, nullptr);
        std::vector<VkQueueFamilyProperties> qProps(qCount);
        vkGetPhysicalDeviceQueueFamilyProperties(dev, &qCount, qProps.data());

        u32 gFam = UINT32_MAX;
        u32 pFam = UINT32_MAX;
        for (u32 i = 0; i < qCount; ++i) {
            if ((qProps[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0 && gFam == UINT32_MAX) {
                gFam = i;
            }
            VkBool32 presentSupport = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(dev, i, surface_, &presentSupport);
            if (presentSupport == VK_TRUE && pFam == UINT32_MAX) {
                pFam = i;
            }
            // Prefer unified graphics+present queue on mobile GPUs
            if (gFam == i && presentSupport == VK_TRUE) {
                pFam = i;
                break;
            }
        }
        if (gFam == UINT32_MAX || pFam == UINT32_MAX) continue;

        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(dev, &props);
        int score = 100;
        if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) score += 1000;
        else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) score += 500;
        else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU) score += 200;

        if (score > bestScore) {
            bestScore = score;
            bestDev = dev;
            bestGraphics = gFam;
            bestPresent = pFam;
        }
    }

    if (bestDev == VK_NULL_HANDLE) {
        return Result::Fail(ResultCode::NotSupported, "No Vulkan GPU supports graphics + Android presentation");
    }

    physicalDevice_ = bestDev;
    graphicsFamily_ = bestGraphics;
    presentFamily_ = bestPresent;
    QueryCapabilities(physicalDevice_);

    NOVA_LOGI(kTag, "Selected GPU: %s (vendor=%s, API=%u.%u.%u, VRAM=%.0f MB, ASTC=%d, ETC2=%d, aniso=%d)",
              caps_.deviceName.c_str(),
              GpuVendorName(caps_.vendor),
              VK_API_VERSION_MAJOR(caps_.apiVersion),
              VK_API_VERSION_MINOR(caps_.apiVersion),
              VK_API_VERSION_PATCH(caps_.apiVersion),
              static_cast<double>(caps_.deviceLocalMemoryBytes) / (1024.0 * 1024.0),
              caps_.supportsAstcLdr ? 1 : 0,
              caps_.supportsEtc2 ? 1 : 0,
              caps_.supportsSamplerAnisotropy ? 1 : 0);
    return Result::Ok();
}

Result VulkanContext::CreateLogicalDevice() {
    std::set<u32> uniqueFamilies = {graphicsFamily_, presentFamily_};
    std::vector<VkDeviceQueueCreateInfo> queueInfos;
    f32 priority = 1.0f;
    for (u32 fam : uniqueFamilies) {
        VkDeviceQueueCreateInfo qi{};
        qi.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        qi.queueFamilyIndex = fam;
        qi.queueCount = 1;
        qi.pQueuePriorities = &priority;
        queueInfos.push_back(qi);
    }

    VkPhysicalDeviceFeatures enabledFeatures{};
    if (caps_.supportsSamplerAnisotropy) {
        enabledFeatures.samplerAnisotropy = VK_TRUE;
    }

    const char* deviceExts[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    VkDeviceCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    ci.queueCreateInfoCount = static_cast<u32>(queueInfos.size());
    ci.pQueueCreateInfos = queueInfos.data();
    ci.enabledExtensionCount = 1;
    ci.ppEnabledExtensionNames = deviceExts;
    ci.pEnabledFeatures = &enabledFeatures;

    const VkResult res = vkCreateDevice(physicalDevice_, &ci, nullptr, &device_);
    if (res != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, std::string("vkCreateDevice failed: ") + VkResultToString(res));
    }
    vkGetDeviceQueue(device_, graphicsFamily_, 0, &graphicsQueue_);
    vkGetDeviceQueue(device_, presentFamily_, 0, &presentQueue_);
    return Result::Ok();
}

Result VulkanContext::CreateTransientPool() {
    VkCommandPoolCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    ci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    ci.queueFamilyIndex = graphicsFamily_;
    const VkResult res = vkCreateCommandPool(device_, &ci, nullptr, &transientPool_);
    if (res != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError,
                            std::string("vkCreateCommandPool failed: ") + VkResultToString(res));
    }
    return Result::Ok();
}

u32 VulkanContext::FindMemoryType(u32 typeFilter, VkMemoryPropertyFlags properties) const noexcept {
    VkPhysicalDeviceMemoryProperties memProps{};
    vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memProps);
    for (u32 i = 0; i < memProps.memoryTypeCount; ++i) {
        if ((typeFilter & (1u << i)) != 0 &&
            (memProps.memoryTypes[i].propertyFlags & properties) == properties) {
            return i;
        }
    }
    // Fallback: match any type satisfying the filter if exact property set wasn't available
    for (u32 i = 0; i < memProps.memoryTypeCount; ++i) {
        if ((typeFilter & (1u << i)) != 0) return i;
    }
    return 0;
}

VkFormat VulkanContext::FindSupportedDepthFormat() const noexcept {
    const VkFormat candidates[] = {
        VK_FORMAT_D32_SFLOAT,
        VK_FORMAT_D24_UNORM_S8_UINT,
        VK_FORMAT_D16_UNORM,
    };
    for (VkFormat fmt : candidates) {
        VkFormatProperties props{};
        vkGetPhysicalDeviceFormatProperties(physicalDevice_, fmt, &props);
        if ((props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0) {
            return fmt;
        }
    }
    return VK_FORMAT_D16_UNORM;
}

VkCommandBuffer VulkanContext::BeginSingleTimeCommands() const {
    VkCommandBufferAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool = transientPool_;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;

    VkCommandBuffer cmd = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(device_, &ai, &cmd);

    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);
    return cmd;
}

void VulkanContext::EndSingleTimeCommands(VkCommandBuffer cmd) const {
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    vkQueueSubmit(graphicsQueue_, 1, &si, VK_NULL_HANDLE);
    vkQueueWaitIdle(graphicsQueue_);
    vkFreeCommandBuffers(device_, transientPool_, 1, &cmd);
}

void VulkanContext::WaitIdle() const noexcept {
    if (device_) {
        vkDeviceWaitIdle(device_);
    }
}

} // namespace nova
