#pragma once

#include "Vulkan/VulkanTypes.h"
#include <android/native_window.h>

namespace nova {

class VulkanContext {
public:
    VulkanContext() = default;
    ~VulkanContext();

    VulkanContext(const VulkanContext&) = delete;
    VulkanContext& operator=(const VulkanContext&) = delete;

    Result Initialize(ANativeWindow* window, bool enableValidation);
    Result RecreateSurface(ANativeWindow* window);
    void DestroySurface();
    void Shutdown();

    [[nodiscard]] bool IsReady() const noexcept { return device_ != VK_NULL_HANDLE && surface_ != VK_NULL_HANDLE; }
    [[nodiscard]] bool HasDevice() const noexcept { return device_ != VK_NULL_HANDLE; }

    [[nodiscard]] VkInstance Instance() const noexcept { return instance_; }
    [[nodiscard]] VkPhysicalDevice PhysicalDevice() const noexcept { return physicalDevice_; }
    [[nodiscard]] VkDevice Device() const noexcept { return device_; }
    [[nodiscard]] VkSurfaceKHR Surface() const noexcept { return surface_; }
    [[nodiscard]] VkQueue GraphicsQueue() const noexcept { return graphicsQueue_; }
    [[nodiscard]] VkQueue PresentQueue() const noexcept { return presentQueue_; }
    [[nodiscard]] u32 GraphicsQueueFamily() const noexcept { return graphicsFamily_; }
    [[nodiscard]] u32 PresentQueueFamily() const noexcept { return presentFamily_; }
    [[nodiscard]] VkCommandPool TransientCommandPool() const noexcept { return transientPool_; }
    [[nodiscard]] const GpuCapabilities& Capabilities() const noexcept { return caps_; }

    u32 FindMemoryType(u32 typeFilter, VkMemoryPropertyFlags properties) const noexcept;
    VkFormat FindSupportedDepthFormat() const noexcept;

    VkCommandBuffer BeginSingleTimeCommands() const;
    void EndSingleTimeCommands(VkCommandBuffer cmd) const;
    void WaitIdle() const noexcept;

private:
    Result CreateInstance(bool enableValidation);
    Result CreateSurface(ANativeWindow* window);
    Result PickPhysicalDevice();
    Result CreateLogicalDevice();
    Result CreateTransientPool();
    void QueryCapabilities(VkPhysicalDevice dev);

    VkInstance instance_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue graphicsQueue_ = VK_NULL_HANDLE;
    VkQueue presentQueue_ = VK_NULL_HANDLE;
    VkCommandPool transientPool_ = VK_NULL_HANDLE;
    u32 graphicsFamily_ = UINT32_MAX;
    u32 presentFamily_ = UINT32_MAX;
    GpuCapabilities caps_{};
    bool validationEnabled_ = false;
};

} // namespace nova
