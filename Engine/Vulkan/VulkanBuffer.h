#pragma once

#include "Core/Memory.h"
#include "Vulkan/VulkanContext.h"

namespace nova {

class VulkanBuffer {
public:
    VulkanBuffer() = default;
    ~VulkanBuffer();

    VulkanBuffer(const VulkanBuffer&) = delete;
    VulkanBuffer& operator=(const VulkanBuffer&) = delete;
    VulkanBuffer(VulkanBuffer&& other) noexcept;
    VulkanBuffer& operator=(VulkanBuffer&& other) noexcept;

    Result Create(VulkanContext& ctx,
                  VkDeviceSize size,
                  VkBufferUsageFlags usage,
                  VkMemoryPropertyFlags memProps,
                  MemoryCategory category = MemoryCategory::VulkanGpu);

    Result UploadWithStaging(VulkanContext& ctx,
                             const void* data,
                             VkDeviceSize size,
                             VkBufferUsageFlags finalUsage,
                             MemoryCategory category = MemoryCategory::VulkanGpu);

    void WriteHost(const void* data, VkDeviceSize size, VkDeviceSize offset = 0) const;
    void Destroy() noexcept;

    [[nodiscard]] VkBuffer Handle() const noexcept { return buffer_; }
    [[nodiscard]] VkDeviceSize Size() const noexcept { return size_; }
    [[nodiscard]] void* Mapped() const noexcept { return mapped_; }

private:
    VkDevice device_ = VK_NULL_HANDLE;
    VkBuffer buffer_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkDeviceSize size_ = 0;
    u64 allocatedBytes_ = 0;
    void* mapped_ = nullptr;
    MemoryCategory category_ = MemoryCategory::VulkanGpu;
};

} // namespace nova
