#include "Vulkan/VulkanSwapchain.h"
#include "Core/Log.h"
#include "Core/Memory.h"
#include <algorithm>

namespace nova {

namespace {
constexpr const char* kTag = "NOVA_SWAP";

bool FormatIsSRGB(VkFormat fmt) noexcept {
    return fmt == VK_FORMAT_R8G8B8A8_SRGB || fmt == VK_FORMAT_B8G8R8A8_SRGB;
}
} // namespace

VulkanSwapchain::~VulkanSwapchain() {
    Destroy();
}

Result VulkanSwapchain::Create(VulkanContext& ctx, u32 fallbackWidth, u32 fallbackHeight) {
    Destroy();
    device_ = ctx.Device();
    VkPhysicalDevice phys = ctx.PhysicalDevice();
    VkSurfaceKHR surface = ctx.Surface();

    VkSurfaceCapabilitiesKHR caps{};
    VkResult res = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys, surface, &caps);
    if (res != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError,
                            std::string("vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed: ") + VkResultToString(res));
    }

    u32 fmtCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface, &fmtCount, nullptr);
    if (fmtCount == 0) {
        return Result::Fail(ResultCode::VulkanError, "Surface exposes zero formats");
    }
    std::vector<VkSurfaceFormatKHR> formats(fmtCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface, &fmtCount, formats.data());

    VkSurfaceFormatKHR chosen = formats[0];
    for (const auto& f : formats) {
        if (f.format == VK_FORMAT_R8G8B8A8_SRGB && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosen = f;
            break;
        }
        if (f.format == VK_FORMAT_R8G8B8A8_UNORM && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosen = f;
        }
    }
    colorFormat_ = chosen.format;
    isSRGB_ = FormatIsSRGB(colorFormat_);

    // Prefer FIFO on mobile for guaranteed support and optimal thermal/battery pacing
    u32 pmCount = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(phys, surface, &pmCount, nullptr);
    std::vector<VkPresentModeKHR> modes(pmCount);
    vkGetPhysicalDeviceSurfacePresentModesKHR(phys, surface, &pmCount, modes.data());
    VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
    for (auto m : modes) {
        if (m == VK_PRESENT_MODE_FIFO_KHR) {
            presentMode = m;
            break;
        }
    }

    VkExtent2D logicalExtent{};
    if (caps.currentExtent.width != UINT32_MAX && caps.currentExtent.width > 0) {
        logicalExtent = caps.currentExtent;
    } else {
        logicalExtent.width = std::clamp(fallbackWidth, caps.minImageExtent.width, caps.maxImageExtent.width);
        logicalExtent.height = std::clamp(fallbackHeight, caps.minImageExtent.height, caps.maxImageExtent.height);
    }

    // Per official Android Vulkan pre-rotation guide:
    // Swap logicalExtent -> displaySizeIdentity for imageExtent when ROTATE_90 or ROTATE_270!
    VkSurfaceTransformFlagBitsKHR preTransform = caps.currentTransform;
    preRotationRadians_ = 0.0f;
    logicalWidth_ = logicalExtent.width;
    logicalHeight_ = logicalExtent.height;
    extent_ = logicalExtent;

    if (preTransform == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR) {
        preRotationRadians_ = kHalfPi;
        std::swap(extent_.width, extent_.height);
    } else if (preTransform == VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR) {
        preRotationRadians_ = -kHalfPi;
        std::swap(extent_.width, extent_.height);
    } else if (preTransform == VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR) {
        preRotationRadians_ = kPi;
    } else {
        preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    }

    u32 imageCount = std::max(caps.minImageCount, 3u);
    if (caps.maxImageCount > 0 && imageCount > caps.maxImageCount) {
        imageCount = caps.maxImageCount;
    }

    VkCompositeAlphaFlagBitsKHR compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    const VkCompositeAlphaFlagBitsKHR alphaCandidates[] = {
        VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
        VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
        VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
    };
    for (auto a : alphaCandidates) {
        if ((caps.supportedCompositeAlpha & a) != 0) {
            compositeAlpha = a;
            break;
        }
    }

    VkSwapchainCreateInfoKHR ci{};
    ci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    ci.surface = surface;
    ci.minImageCount = imageCount;
    ci.imageFormat = chosen.format;
    ci.imageColorSpace = chosen.colorSpace;
    ci.imageExtent = extent_;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ci.preTransform = preTransform;
    ci.compositeAlpha = compositeAlpha;
    ci.presentMode = presentMode;
    ci.clipped = VK_TRUE;

    const u32 queueFamilies[2] = {ctx.GraphicsQueueFamily(), ctx.PresentQueueFamily()};
    if (queueFamilies[0] != queueFamilies[1]) {
        ci.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        ci.queueFamilyIndexCount = 2;
        ci.pQueueFamilyIndices = queueFamilies;
    } else {
        ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }

    res = vkCreateSwapchainKHR(device_, &ci, nullptr, &swapchain_);
    if (res != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError,
                            std::string("vkCreateSwapchainKHR failed: ") + VkResultToString(res));
    }

    u32 actualCount = 0;
    vkGetSwapchainImagesKHR(device_, swapchain_, &actualCount, nullptr);
    images_.resize(actualCount);
    vkGetSwapchainImagesKHR(device_, swapchain_, &actualCount, images_.data());

    imageViews_.resize(actualCount, VK_NULL_HANDLE);
    for (u32 i = 0; i < actualCount; ++i) {
        VkImageViewCreateInfo vi{};
        vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        vi.image = images_[i];
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = colorFormat_;
        vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        vi.subresourceRange.levelCount = 1;
        vi.subresourceRange.layerCount = 1;
        res = vkCreateImageView(device_, &vi, nullptr, &imageViews_[i]);
        if (res != VK_SUCCESS) {
            Destroy();
            return Result::Fail(ResultCode::VulkanError,
                                std::string("vkCreateImageView swapchain failed: ") + VkResultToString(res));
        }
    }

    if (auto r = CreateDepthResources(ctx); !r.ok()) { Destroy(); return r; }
    if (auto r = CreateRenderPass(ctx); !r.ok()) { Destroy(); return r; }
    if (auto r = CreateFramebuffers(ctx); !r.ok()) { Destroy(); return r; }

    NOVA_LOGI(kTag, "Swapchain ready: %ux%u (logical %ux%u, imgs=%u, fmt=%d, sRGB=%d, preRot=%.0f deg)",
              extent_.width, extent_.height, logicalWidth_, logicalHeight_,
              actualCount, static_cast<int>(colorFormat_), isSRGB_ ? 1 : 0, Degrees(preRotationRadians_));
    return Result::Ok();
}

Result VulkanSwapchain::CreateDepthResources(VulkanContext& ctx) {
    depthFormat_ = ctx.FindSupportedDepthFormat();

    VkImageCreateInfo ii{};
    ii.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = depthFormat_;
    ii.extent = {extent_.width, extent_.height, 1};
    ii.mipLevels = 1;
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VkResult res = vkCreateImage(device_, &ii, nullptr, &depthImage_);
    if (res != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, std::string("Depth image creation failed: ") + VkResultToString(res));
    }

    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(device_, depthImage_, &req);

    VkMemoryAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = ctx.FindMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

    res = vkAllocateMemory(device_, &ai, nullptr, &depthMemory_);
    if (res != VK_SUCCESS) {
        return Result::Fail(ResultCode::OutOfMemory, std::string("Depth memory alloc failed: ") + VkResultToString(res));
    }
    vkBindImageMemory(device_, depthImage_, depthMemory_, 0);
    depthAllocatedBytes_ = req.size;
    MemoryTracker::Instance().RecordAlloc(MemoryCategory::VulkanGpu, depthAllocatedBytes_);

    VkImageViewCreateInfo vi{};
    vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    vi.image = depthImage_;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = depthFormat_;
    vi.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    vi.subresourceRange.levelCount = 1;
    vi.subresourceRange.layerCount = 1;

    res = vkCreateImageView(device_, &vi, nullptr, &depthView_);
    if (res != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, std::string("Depth image view failed: ") + VkResultToString(res));
    }
    return Result::Ok();
}

Result VulkanSwapchain::CreateRenderPass(VulkanContext&) {
    VkAttachmentDescription colorAtt{};
    colorAtt.format = colorFormat_;
    colorAtt.samples = VK_SAMPLE_COUNT_1_BIT;
    colorAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAtt.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAtt.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colorAtt.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    colorAtt.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    // STORE_OP_DONT_CARE on depth avoids writing depth back from TBDR tile RAM to DRAM (Mali/Adreno optimization)
    VkAttachmentDescription depthAtt{};
    depthAtt.format = depthFormat_;
    depthAtt.samples = VK_SAMPLE_COUNT_1_BIT;
    depthAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthAtt.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAtt.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depthAtt.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAtt.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depthAtt.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference depthRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorRef;
    subpass.pDepthStencilAttachment = &depthRef;

    VkSubpassDependency dep{};
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.dstSubpass = 0;
    dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dep.srcAccessMask = 0;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    VkAttachmentDescription attachments[2] = {colorAtt, depthAtt};
    VkRenderPassCreateInfo rpInfo{};
    rpInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    rpInfo.attachmentCount = 2;
    rpInfo.pAttachments = attachments;
    rpInfo.subpassCount = 1;
    rpInfo.pSubpasses = &subpass;
    rpInfo.dependencyCount = 1;
    rpInfo.pDependencies = &dep;

    const VkResult res = vkCreateRenderPass(device_, &rpInfo, nullptr, &renderPass_);
    if (res != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, std::string("vkCreateRenderPass failed: ") + VkResultToString(res));
    }
    return Result::Ok();
}

Result VulkanSwapchain::CreateFramebuffers(VulkanContext&) {
    framebuffers_.resize(imageViews_.size(), VK_NULL_HANDLE);
    for (std::size_t i = 0; i < imageViews_.size(); ++i) {
        VkImageView attachments[2] = {imageViews_[i], depthView_};
        VkFramebufferCreateInfo fb{};
        fb.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fb.renderPass = renderPass_;
        fb.attachmentCount = 2;
        fb.pAttachments = attachments;
        fb.width = extent_.width;
        fb.height = extent_.height;
        fb.layers = 1;
        const VkResult res = vkCreateFramebuffer(device_, &fb, nullptr, &framebuffers_[i]);
        if (res != VK_SUCCESS) {
            return Result::Fail(ResultCode::VulkanError,
                                std::string("vkCreateFramebuffer failed: ") + VkResultToString(res));
        }
    }
    return Result::Ok();
}

void VulkanSwapchain::Destroy() noexcept {
    if (device_) {
        for (auto fb : framebuffers_) {
            if (fb) vkDestroyFramebuffer(device_, fb, nullptr);
        }
        framebuffers_.clear();
        if (renderPass_) { vkDestroyRenderPass(device_, renderPass_, nullptr); renderPass_ = VK_NULL_HANDLE; }
        if (depthView_)  { vkDestroyImageView(device_, depthView_, nullptr); depthView_ = VK_NULL_HANDLE; }
        if (depthImage_) { vkDestroyImage(device_, depthImage_, nullptr); depthImage_ = VK_NULL_HANDLE; }
        if (depthMemory_){ vkFreeMemory(device_, depthMemory_, nullptr); depthMemory_ = VK_NULL_HANDLE; }
        if (depthAllocatedBytes_ > 0) {
            MemoryTracker::Instance().RecordFree(MemoryCategory::VulkanGpu, depthAllocatedBytes_);
            depthAllocatedBytes_ = 0;
        }
        for (auto iv : imageViews_) {
            if (iv) vkDestroyImageView(device_, iv, nullptr);
        }
        imageViews_.clear();
        images_.clear();
        if (swapchain_) { vkDestroySwapchainKHR(device_, swapchain_, nullptr); swapchain_ = VK_NULL_HANDLE; }
    }
    device_ = VK_NULL_HANDLE;
}

} // namespace nova
