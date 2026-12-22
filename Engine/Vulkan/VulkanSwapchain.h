#pragma once

#include "Vulkan/VulkanContext.h"
#include <vector>

namespace nova {

class VulkanSwapchain {
public:
    VulkanSwapchain() = default;
    ~VulkanSwapchain();

    VulkanSwapchain(const VulkanSwapchain&) = delete;
    VulkanSwapchain& operator=(const VulkanSwapchain&) = delete;

    Result Create(VulkanContext& ctx, u32 fallbackWidth, u32 fallbackHeight);
    void Destroy() noexcept;

    [[nodiscard]] VkSwapchainKHR Handle() const noexcept { return swapchain_; }
    [[nodiscard]] VkRenderPass RenderPass() const noexcept { return renderPass_; }
    [[nodiscard]] VkExtent2D Extent() const noexcept { return extent_; }
    [[nodiscard]] u32 LogicalWidth() const noexcept { return logicalWidth_; }
    [[nodiscard]] u32 LogicalHeight() const noexcept { return logicalHeight_; }
    [[nodiscard]] f32 PreRotationRadians() const noexcept { return preRotationRadians_; }
    [[nodiscard]] VkFormat ColorFormat() const noexcept { return colorFormat_; }
    [[nodiscard]] bool IsColorFormatSRGB() const noexcept { return isSRGB_; }
    [[nodiscard]] VkFramebuffer Framebuffer(u32 imageIndex) const noexcept { return framebuffers_[imageIndex]; }
    [[nodiscard]] u32 ImageCount() const noexcept { return static_cast<u32>(images_.size()); }

private:
    Result CreateDepthResources(VulkanContext& ctx);
    Result CreateRenderPass(VulkanContext& ctx);
    Result CreateFramebuffers(VulkanContext& ctx);

    VkDevice device_ = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat colorFormat_ = VK_FORMAT_R8G8B8A8_UNORM;
    VkFormat depthFormat_ = VK_FORMAT_D32_SFLOAT;
    bool isSRGB_ = false;
    VkExtent2D extent_{};
    u32 logicalWidth_ = 1280;
    u32 logicalHeight_ = 720;
    f32 preRotationRadians_ = 0.0f;

    std::vector<VkImage> images_;
    std::vector<VkImageView> imageViews_;

    VkImage depthImage_ = VK_NULL_HANDLE;
    VkDeviceMemory depthMemory_ = VK_NULL_HANDLE;
    VkImageView depthView_ = VK_NULL_HANDLE;
    u64 depthAllocatedBytes_ = 0;

    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> framebuffers_;
};

} // namespace nova
