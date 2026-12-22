#include "Vulkan/VulkanTexture.h"
#include "Vulkan/VulkanBuffer.h"

namespace nova {

namespace {
void TransitionImageLayout(VkCommandBuffer cmd,
                           VkImage image,
                           VkImageLayout oldLayout,
                           VkImageLayout newLayout) {
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.baseMipLevel = 0;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = 1;

    VkPipelineStageFlags srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    VkPipelineStageFlags dstStage = VK_PIPELINE_STAGE_TRANSFER_BIT;

    if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED && newLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) {
        barrier.srcAccessMask = 0;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        srcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        dstStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    } else if (oldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL &&
               newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        srcStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        dstStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    }

    vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
}
} // namespace

VulkanTexture::~VulkanTexture() {
    Destroy();
}

Result VulkanTexture::CreateRGBA8(VulkanContext& ctx,
                                  const u8* rgbaPixels,
                                  u32 width,
                                  u32 height,
                                  bool nearestFilter,
                                  MemoryCategory category) {
    if (!rgbaPixels || width == 0 || height == 0) {
        return Result::Fail(ResultCode::InvalidArg, "Invalid texture dimensions or pixels");
    }
    Destroy();
    device_ = ctx.Device();
    width_ = width;
    height_ = height;
    category_ = category;

    const VkDeviceSize imageSize = static_cast<VkDeviceSize>(width) * height * 4;
    VulkanBuffer staging;
    if (auto r = staging.Create(ctx, imageSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                MemoryCategory::VulkanGpu); !r.ok()) {
        return r;
    }
    staging.WriteHost(rgbaPixels, imageSize);

    VkImageCreateInfo ii{};
    ii.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = VK_FORMAT_R8G8B8A8_UNORM;
    ii.extent = {width, height, 1};
    ii.mipLevels = 1;
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VkResult res = vkCreateImage(device_, &ii, nullptr, &image_);
    if (res != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, std::string("vkCreateImage failed: ") + VkResultToString(res));
    }

    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(device_, image_, &req);

    VkMemoryAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = ctx.FindMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

    res = vkAllocateMemory(device_, &ai, nullptr, &memory_);
    if (res != VK_SUCCESS) {
        Destroy();
        return Result::Fail(ResultCode::OutOfMemory, std::string("vkAllocateMemory image failed: ") + VkResultToString(res));
    }

    vkBindImageMemory(device_, image_, memory_, 0);
    allocatedBytes_ = req.size;
    MemoryTracker::Instance().RecordAlloc(category_, allocatedBytes_);

    VkCommandBuffer cmd = ctx.BeginSingleTimeCommands();
    TransitionImageLayout(cmd, image_, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

    VkBufferImageCopy copy{};
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.mipLevel = 0;
    copy.imageSubresource.baseArrayLayer = 0;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent = {width, height, 1};
    vkCmdCopyBufferToImage(cmd, staging.Handle(), image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

    TransitionImageLayout(cmd, image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    ctx.EndSingleTimeCommands(cmd);

    VkImageViewCreateInfo vi{};
    vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    vi.image = image_;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = VK_FORMAT_R8G8B8A8_UNORM;
    vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    vi.subresourceRange.levelCount = 1;
    vi.subresourceRange.layerCount = 1;

    res = vkCreateImageView(device_, &vi, nullptr, &view_);
    if (res != VK_SUCCESS) {
        Destroy();
        return Result::Fail(ResultCode::VulkanError, std::string("vkCreateImageView failed: ") + VkResultToString(res));
    }

    VkSamplerCreateInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    si.magFilter = nearestFilter ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    si.minFilter = nearestFilter ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    si.mipmapMode = nearestFilter ? VK_SAMPLER_MIPMAP_MODE_NEAREST : VK_SAMPLER_MIPMAP_MODE_LINEAR;
    si.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.maxLod = 1.0f;

    res = vkCreateSampler(device_, &si, nullptr, &sampler_);
    if (res != VK_SUCCESS) {
        Destroy();
        return Result::Fail(ResultCode::VulkanError, std::string("vkCreateSampler failed: ") + VkResultToString(res));
    }
    return Result::Ok();
}

void VulkanTexture::Destroy() noexcept {
    if (device_) {
        if (sampler_) { vkDestroySampler(device_, sampler_, nullptr); sampler_ = VK_NULL_HANDLE; }
        if (view_)    { vkDestroyImageView(device_, view_, nullptr);  view_ = VK_NULL_HANDLE; }
        if (image_)   { vkDestroyImage(device_, image_, nullptr);     image_ = VK_NULL_HANDLE; }
        if (memory_)  { vkFreeMemory(device_, memory_, nullptr);      memory_ = VK_NULL_HANDLE; }
        if (allocatedBytes_ > 0) {
            MemoryTracker::Instance().RecordFree(category_, allocatedBytes_);
            allocatedBytes_ = 0;
        }
    }
    width_ = height_ = 0;
    device_ = VK_NULL_HANDLE;
}

} // namespace nova
