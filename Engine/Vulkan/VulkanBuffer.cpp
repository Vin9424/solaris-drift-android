#include "Vulkan/VulkanBuffer.h"
#include <cstring>

namespace nova {

VulkanBuffer::~VulkanBuffer() {
    Destroy();
}

VulkanBuffer::VulkanBuffer(VulkanBuffer&& other) noexcept
    : device_(other.device_),
      buffer_(other.buffer_),
      memory_(other.memory_),
      size_(other.size_),
      allocatedBytes_(other.allocatedBytes_),
      mapped_(other.mapped_),
      category_(other.category_) {
    other.device_ = VK_NULL_HANDLE;
    other.buffer_ = VK_NULL_HANDLE;
    other.memory_ = VK_NULL_HANDLE;
    other.size_ = 0;
    other.allocatedBytes_ = 0;
    other.mapped_ = nullptr;
}

VulkanBuffer& VulkanBuffer::operator=(VulkanBuffer&& other) noexcept {
    if (this != &other) {
        Destroy();
        device_ = other.device_;
        buffer_ = other.buffer_;
        memory_ = other.memory_;
        size_ = other.size_;
        allocatedBytes_ = other.allocatedBytes_;
        mapped_ = other.mapped_;
        category_ = other.category_;
        other.device_ = VK_NULL_HANDLE;
        other.buffer_ = VK_NULL_HANDLE;
        other.memory_ = VK_NULL_HANDLE;
        other.size_ = 0;
        other.allocatedBytes_ = 0;
        other.mapped_ = nullptr;
    }
    return *this;
}

Result VulkanBuffer::Create(VulkanContext& ctx,
                            VkDeviceSize size,
                            VkBufferUsageFlags usage,
                            VkMemoryPropertyFlags memProps,
                            MemoryCategory category) {
    Destroy();
    device_ = ctx.Device();
    size_ = size;
    category_ = category;

    VkBufferCreateInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bi.size = size;
    bi.usage = usage;
    bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VkResult res = vkCreateBuffer(device_, &bi, nullptr, &buffer_);
    if (res != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, std::string("vkCreateBuffer failed: ") + VkResultToString(res));
    }

    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(device_, buffer_, &req);

    VkMemoryAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = ctx.FindMemoryType(req.memoryTypeBits, memProps);

    res = vkAllocateMemory(device_, &ai, nullptr, &memory_);
    if (res != VK_SUCCESS) {
        vkDestroyBuffer(device_, buffer_, nullptr);
        buffer_ = VK_NULL_HANDLE;
        return Result::Fail(ResultCode::OutOfMemory, std::string("vkAllocateMemory failed: ") + VkResultToString(res));
    }

    vkBindBufferMemory(device_, buffer_, memory_, 0);
    allocatedBytes_ = req.size;
    MemoryTracker::Instance().RecordAlloc(category_, allocatedBytes_);

    if ((memProps & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0) {
        vkMapMemory(device_, memory_, 0, size, 0, &mapped_);
    }
    return Result::Ok();
}

Result VulkanBuffer::UploadWithStaging(VulkanContext& ctx,
                                       const void* data,
                                       VkDeviceSize size,
                                       VkBufferUsageFlags finalUsage,
                                       MemoryCategory category) {
    VulkanBuffer staging;
    if (auto r = staging.Create(ctx, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                MemoryCategory::VulkanGpu); !r.ok()) {
        return r;
    }
    staging.WriteHost(data, size);

    if (auto r = Create(ctx, size, finalUsage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, category); !r.ok()) {
        return r;
    }

    VkCommandBuffer cmd = ctx.BeginSingleTimeCommands();
    VkBufferCopy region{};
    region.size = size;
    vkCmdCopyBuffer(cmd, staging.Handle(), buffer_, 1, &region);
    ctx.EndSingleTimeCommands(cmd);
    return Result::Ok();
}

void VulkanBuffer::WriteHost(const void* data, VkDeviceSize size, VkDeviceSize offset) const {
    if (mapped_ && data && offset + size <= size_) {
        std::memcpy(static_cast<u8*>(mapped_) + offset, data, static_cast<std::size_t>(size));
    }
}

void VulkanBuffer::Destroy() noexcept {
    if (device_) {
        if (mapped_) {
            vkUnmapMemory(device_, memory_);
            mapped_ = nullptr;
        }
        if (buffer_) {
            vkDestroyBuffer(device_, buffer_, nullptr);
            buffer_ = VK_NULL_HANDLE;
        }
        if (memory_) {
            vkFreeMemory(device_, memory_, nullptr);
            memory_ = VK_NULL_HANDLE;
        }
        if (allocatedBytes_ > 0) {
            MemoryTracker::Instance().RecordFree(category_, allocatedBytes_);
            allocatedBytes_ = 0;
        }
    }
    size_ = 0;
    device_ = VK_NULL_HANDLE;
}

} // namespace nova
