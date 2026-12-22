#pragma once

#include "Core/Memory.h"
#include "Vulkan/VulkanContext.h"

namespace nova {

class VulkanTexture {
public:
    VulkanTexture() = default;
    ~VulkanTexture();

    VulkanTexture(const VulkanTexture&) = delete;
    VulkanTexture& operator=(const VulkanTexture&) = delete;

    Result CreateRGBA8(VulkanContext& ctx,
                       const u8* rgbaPixels,
                       u32 width,
                       u32 height,
                       bool nearestFilter = false,
                       MemoryCategory category = MemoryCategory::Textures);

    void Destroy() noexcept;

    [[nodiscard]] VkImageView View() const noexcept { return view_; }
    [[nodiscard]] VkSampler Sampler() const noexcept { return sampler_; }
    [[nodiscard]] u32 Width() const noexcept { return width_; }
    [[nodiscard]] u32 Height() const noexcept { return height_; }

private:
    VkDevice device_ = VK_NULL_HANDLE;
    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkImageView view_ = VK_NULL_HANDLE;
    VkSampler sampler_ = VK_NULL_HANDLE;
    u32 width_ = 0;
    u32 height_ = 0;
    u64 allocatedBytes_ = 0;
    MemoryCategory category_ = MemoryCategory::Textures;
};

} // namespace nova
