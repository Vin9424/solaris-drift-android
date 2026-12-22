#include "Renderer/Renderer.h"
#include "Core/Log.h"
#include "Terrain/WorldTerrain.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace nova {

namespace {
constexpr const char* kTag = "NOVA_REND";
} // namespace

Renderer::~Renderer() { Shutdown(); }

void Renderer::SetPaused(bool paused) noexcept {
    paused_ = paused;
    if (paused) game_.PauseAudio();
    else game_.ResumeAudio();
}

void Renderer::SetStoragePath(const std::string& path) {
    game_.SetStoragePath(path);
}

Result Renderer::Initialize(ANativeWindow* window, AAssetManager* assets, bool enableValidation) {
    if (!window || !assets) return Result::Fail(ResultCode::InvalidArg, "Window or AAssetManager is null");
    assets_ = assets;
    windowWidth_ = static_cast<u32>(std::max(1, ANativeWindow_getWidth(window)));
    windowHeight_ = static_cast<u32>(std::max(1, ANativeWindow_getHeight(window)));

    if (auto r = ctx_.Initialize(window, enableValidation); !r.ok()) return r;

    const auto& caps = ctx_.Capabilities();
    quality_ = GetQualitySettings(SelectAutoQualityPreset(caps.vendor, caps.deviceLocalMemoryBytes));
    profiler_.SetTargetFps(quality_.targetFps);
    MemoryTracker::Instance().SetCategoryBudget(
        MemoryCategory::VulkanGpu, static_cast<u64>(quality_.gpuMemoryBudgetMB) * 1024ull * 1024ull);

    game_.Initialize();

    if (auto r = CreateDescriptorLayouts(); !r.ok()) return r;
    if (auto r = CreateShadowResources(); !r.ok()) return r;
    if (auto r = swapchain_.Create(ctx_, windowWidth_, windowHeight_); !r.ok()) return r;
    if (auto r = CreatePipelines(); !r.ok()) return r;
    if (auto r = UploadSceneMeshes(); !r.ok()) return r;
    if (auto r = fontAtlasTexture_.CreateRGBA8(ctx_, hud_.FontAtlasRGBA().data(),
                                               HudOverlay::kAtlasWidth, HudOverlay::kAtlasHeight,
                                               true, MemoryCategory::Textures); !r.ok()) return r;
    if (auto r = CreateFrameResources(); !r.ok()) return r;

    initialized_ = true;
    hasSurface_ = true;
    swapchainDirty_ = false;
    NOVA_LOGI(kTag, "Solaris Drift Renderer v2 ready (%s, shadow=%ux%u, preset=%s)",
              caps.deviceName.c_str(), kShadowMapSize, kShadowMapSize, QualityPresetName(quality_.preset));
    return Result::Ok();
}

Result Renderer::OnWindowCreated(ANativeWindow* window) {
    if (!window) return Result::Fail(ResultCode::InvalidArg, "ANativeWindow is null");
    windowWidth_ = static_cast<u32>(std::max(1, ANativeWindow_getWidth(window)));
    windowHeight_ = static_cast<u32>(std::max(1, ANativeWindow_getHeight(window)));
    if (!initialized_) return Result::Fail(ResultCode::VulkanError, "Renderer not initialized");
    if (auto r = ctx_.RecreateSurface(window); !r.ok()) return r;
    if (auto r = RecreateSwapchainAndPipelines(); !r.ok()) return r;
    hasSurface_ = true;
    swapchainDirty_ = false;
    return Result::Ok();
}

void Renderer::OnWindowDestroyed() {
    if (!initialized_) return;
    ctx_.WaitIdle();
    DestroySwapchainDependent();
    ctx_.DestroySurface();
    hasSurface_ = false;
}

void Renderer::OnLowMemory(i32 trimLevel) {
    if (trimLevel >= 10) pendingLowMemTrim_.store(true, std::memory_order_relaxed);
}

void Renderer::Shutdown() {
    game_.ShutdownAudio();
    if (ctx_.HasDevice()) {
        ctx_.WaitIdle();
        VkDevice dev = ctx_.Device();
        DestroySwapchainDependent();
        DestroyShadowResources();
        for (u32 i = 0; i < kMaxFramesInFlight; ++i) {
            if (imageAvailable_[i]) { vkDestroySemaphore(dev, imageAvailable_[i], nullptr); imageAvailable_[i] = VK_NULL_HANDLE; }
            if (renderFinished_[i]) { vkDestroySemaphore(dev, renderFinished_[i], nullptr); renderFinished_[i] = VK_NULL_HANDLE; }
            if (inFlightFences_[i]) { vkDestroyFence(dev, inFlightFences_[i], nullptr); inFlightFences_[i] = VK_NULL_HANDLE; }
            globalUboBuffers_[i].Destroy();
            hudVertexBuffers_[i].Destroy();
        }
        if (commandPool_) { vkDestroyCommandPool(dev, commandPool_, nullptr); commandPool_ = VK_NULL_HANDLE; }
        if (descriptorPool_) { vkDestroyDescriptorPool(dev, descriptorPool_, nullptr); descriptorPool_ = VK_NULL_HANDLE; }
        if (globalSetLayout_) { vkDestroyDescriptorSetLayout(dev, globalSetLayout_, nullptr); globalSetLayout_ = VK_NULL_HANDLE; }
        if (hudSetLayout_) { vkDestroyDescriptorSetLayout(dev, hudSetLayout_, nullptr); hudSetLayout_ = VK_NULL_HANDLE; }
        for (auto& m : meshes_) { m.vertexBuffer.Destroy(); m.indexBuffer.Destroy(); }
        meshes_.clear();
        fontAtlasTexture_.Destroy();
    }
    ctx_.Shutdown();
    initialized_ = false;
    hasSurface_ = false;
}

Result Renderer::CreateDescriptorLayouts() {
    VkDevice dev = ctx_.Device();
    VkDescriptorSetLayoutBinding bindings[2]{
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
    };
    VkDescriptorSetLayoutCreateInfo gInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 2, bindings};
    if (vkCreateDescriptorSetLayout(dev, &gInfo, nullptr, &globalSetLayout_) != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, "Failed to create global descriptor layout");
    }
    VkDescriptorSetLayoutBinding hudBinding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo hInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &hudBinding};
    if (vkCreateDescriptorSetLayout(dev, &hInfo, nullptr, &hudSetLayout_) != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, "Failed to create HUD descriptor layout");
    }
    return Result::Ok();
}

Result Renderer::CreateShadowResources() {
    VkDevice dev = ctx_.Device();
    shadowFormat_ = ctx_.FindSupportedDepthFormat();

    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = shadowFormat_;
    ii.extent = {kShadowMapSize, kShadowMapSize, 1};
    ii.mipLevels = 1; ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateImage(dev, &ii, nullptr, &shadowImage_) != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, "Shadow image create failed");
    }

    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(dev, shadowImage_, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, req.size,
                            ctx_.FindMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    if (vkAllocateMemory(dev, &ai, nullptr, &shadowMemory_) != VK_SUCCESS) {
        return Result::Fail(ResultCode::OutOfMemory, "Shadow memory alloc failed");
    }
    vkBindImageMemory(dev, shadowImage_, shadowMemory_, 0);
    shadowAllocBytes_ = req.size;
    MemoryTracker::Instance().RecordAlloc(MemoryCategory::VulkanGpu, shadowAllocBytes_);

    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = shadowImage_; vi.viewType = VK_IMAGE_VIEW_TYPE_2D; vi.format = shadowFormat_;
    vi.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(dev, &vi, nullptr, &shadowView_) != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, "Shadow image view failed");
    }

    VkSamplerCreateInfo sm{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sm.magFilter = VK_FILTER_NEAREST; sm.minFilter = VK_FILTER_NEAREST;
    sm.addressModeU = sm.addressModeV = sm.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    sm.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    if (vkCreateSampler(dev, &sm, nullptr, &shadowSampler_) != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, "Shadow sampler failed");
    }

    VkAttachmentDescription depthAtt{};
    depthAtt.format = shadowFormat_; depthAtt.samples = VK_SAMPLE_COUNT_1_BIT;
    depthAtt.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; depthAtt.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depthAtt.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; depthAtt.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAtt.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depthAtt.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

    VkAttachmentReference dRef{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sp{};
    sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sp.pDepthStencilAttachment = &dRef;

    VkSubpassDependency deps[2]{};
    deps[0].srcSubpass = VK_SUBPASS_EXTERNAL; deps[0].dstSubpass = 0;
    deps[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    deps[0].dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    deps[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    deps[0].dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    deps[1].srcSubpass = 0; deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    deps[1].srcStageMask = VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    deps[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    deps[1].srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    deps[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

    VkRenderPassCreateInfo rpi{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 1, &depthAtt, 1, &sp, 2, deps};
    if (vkCreateRenderPass(dev, &rpi, nullptr, &shadowRenderPass_) != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, "Shadow render pass failed");
    }

    VkFramebufferCreateInfo fbi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, shadowRenderPass_,
                                1, &shadowView_, kShadowMapSize, kShadowMapSize, 1};
    if (vkCreateFramebuffer(dev, &fbi, nullptr, &shadowFramebuffer_) != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, "Shadow framebuffer failed");
    }
    return Result::Ok();
}

void Renderer::DestroyShadowResources() {
    VkDevice dev = ctx_.Device();
    if (!dev) return;
    if (shadowFramebuffer_) { vkDestroyFramebuffer(dev, shadowFramebuffer_, nullptr); shadowFramebuffer_ = VK_NULL_HANDLE; }
    if (shadowRenderPass_) { vkDestroyRenderPass(dev, shadowRenderPass_, nullptr); shadowRenderPass_ = VK_NULL_HANDLE; }
    if (shadowSampler_) { vkDestroySampler(dev, shadowSampler_, nullptr); shadowSampler_ = VK_NULL_HANDLE; }
    if (shadowView_) { vkDestroyImageView(dev, shadowView_, nullptr); shadowView_ = VK_NULL_HANDLE; }
    if (shadowImage_) { vkDestroyImage(dev, shadowImage_, nullptr); shadowImage_ = VK_NULL_HANDLE; }
    if (shadowMemory_) { vkFreeMemory(dev, shadowMemory_, nullptr); shadowMemory_ = VK_NULL_HANDLE; }
    if (shadowAllocBytes_ > 0) {
        MemoryTracker::Instance().RecordFree(MemoryCategory::VulkanGpu, shadowAllocBytes_);
        shadowAllocBytes_ = 0;
    }
}

Result Renderer::CreatePipelines() {
    VkDevice dev = ctx_.Device();
    VkRenderPass rp = swapchain_.RenderPass();
    auto makeLayout = [&](VkDescriptorSetLayout sl, u32 ps, VkShaderStageFlags st, VkPipelineLayout& out) {
        VkPushConstantRange pc{st, 0, ps};
        VkPipelineLayoutCreateInfo lci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &sl, ps ? 1u : 0u, ps ? &pc : nullptr};
        return vkCreatePipelineLayout(dev, &lci, nullptr, &out) == VK_SUCCESS;
    };

    const std::vector<VkVertexInputBindingDescription> mBind = {{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX}};
    const std::vector<VkVertexInputAttributeDescription> mAttr = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(Vertex, position)},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(Vertex, normal)},
        {2, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(Vertex, uv)},
        {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, color)},
    };

    // 0. Shadow Map Depth Pipeline
    {
        auto vs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/shadow.vert.spv");
        VkShaderModule vm = VulkanPipeline::CreateShaderModule(dev, vs);
        if (!vm) return Result::Fail(ResultCode::IoError, "Failed to load shadow.vert.spv");
        makeLayout(globalSetLayout_, sizeof(ObjectPushConstants), VK_SHADER_STAGE_VERTEX_BIT, shadowPipelineLayout_);
        PipelineConfig cfg{};
        cfg.renderPass = shadowRenderPass_; cfg.layout = shadowPipelineLayout_;
        cfg.cullMode = VK_CULL_MODE_BACK_BIT; cfg.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        cfg.depthTest = true; cfg.depthWrite = true;
        cfg.bindings = mBind; cfg.attributes = mAttr;
        Result r = VulkanPipeline::CreateGraphicsPipeline(dev, vm, VK_NULL_HANDLE, cfg, shadowPipeline_);
        vkDestroyShaderModule(dev, vm, nullptr);
        if (!r.ok()) return r;
    }

    // 1. Sky Dome
    {
        auto vs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/sky.vert.spv");
        auto fs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/sky.frag.spv");
        VkShaderModule vm = VulkanPipeline::CreateShaderModule(dev, vs);
        VkShaderModule fm = VulkanPipeline::CreateShaderModule(dev, fs);
        if (!vm || !fm) return Result::Fail(ResultCode::IoError, "Failed to load sky shaders");
        makeLayout(globalSetLayout_, 0, 0, skyPipelineLayout_);
        PipelineConfig cfg{}; cfg.renderPass = rp; cfg.layout = skyPipelineLayout_;
        cfg.cullMode = VK_CULL_MODE_NONE; cfg.depthTest = false; cfg.depthWrite = false;
        Result r = VulkanPipeline::CreateGraphicsPipeline(dev, vm, fm, cfg, skyPipeline_);
        vkDestroyShaderModule(dev, vm, nullptr); vkDestroyShaderModule(dev, fm, nullptr);
        if (!r.ok()) return r;
    }

    // 2. Opaque PBR 3D Scene (reused vert for both PBR & Terrain!)
    auto pbrVs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/pbr_basic.vert.spv");
    VkShaderModule sharedVert = VulkanPipeline::CreateShaderModule(dev, pbrVs);
    if (!sharedVert) return Result::Fail(ResultCode::IoError, "Failed to load pbr_basic.vert.spv");

    {
        auto fs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/pbr_basic.frag.spv");
        VkShaderModule fm = VulkanPipeline::CreateShaderModule(dev, fs);
        if (!fm) { vkDestroyShaderModule(dev, sharedVert, nullptr); return Result::Fail(ResultCode::IoError, "Failed to load pbr_basic.frag.spv"); }
        makeLayout(globalSetLayout_, sizeof(ObjectPushConstants), VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, pbrPipelineLayout_);
        PipelineConfig cfg{}; cfg.renderPass = rp; cfg.layout = pbrPipelineLayout_;
        cfg.cullMode = VK_CULL_MODE_BACK_BIT; cfg.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        cfg.depthTest = true; cfg.depthWrite = true; cfg.bindings = mBind; cfg.attributes = mAttr;
        Result r = VulkanPipeline::CreateGraphicsPipeline(dev, sharedVert, fm, cfg, pbrPipeline_);
        vkDestroyShaderModule(dev, fm, nullptr);
        if (!r.ok()) { vkDestroyShaderModule(dev, sharedVert, nullptr); return r; }
    }

    // 3. Dedicated Per-Pixel Terrain & Road Pipeline
    {
        auto fs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/terrain.frag.spv");
        VkShaderModule fm = VulkanPipeline::CreateShaderModule(dev, fs);
        if (!fm) { vkDestroyShaderModule(dev, sharedVert, nullptr); return Result::Fail(ResultCode::IoError, "Failed to load terrain.frag.spv"); }
        makeLayout(globalSetLayout_, sizeof(ObjectPushConstants), VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, terrainPipelineLayout_);
        PipelineConfig cfg{}; cfg.renderPass = rp; cfg.layout = terrainPipelineLayout_;
        cfg.cullMode = VK_CULL_MODE_BACK_BIT; cfg.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        cfg.depthTest = true; cfg.depthWrite = true; cfg.bindings = mBind; cfg.attributes = mAttr;
        Result r = VulkanPipeline::CreateGraphicsPipeline(dev, sharedVert, fm, cfg, terrainPipeline_);
        vkDestroyShaderModule(dev, fm, nullptr);
        vkDestroyShaderModule(dev, sharedVert, nullptr);
        if (!r.ok()) return r;
    }

    // 4. Ocean Water Pipeline
    {
        auto vs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/water.vert.spv");
        auto fs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/water.frag.spv");
        VkShaderModule vm = VulkanPipeline::CreateShaderModule(dev, vs);
        VkShaderModule fm = VulkanPipeline::CreateShaderModule(dev, fs);
        if (!vm || !fm) return Result::Fail(ResultCode::IoError, "Failed to load water shaders");
        makeLayout(globalSetLayout_, sizeof(ObjectPushConstants), VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, waterPipelineLayout_);
        PipelineConfig cfg{}; cfg.renderPass = rp; cfg.layout = waterPipelineLayout_;
        cfg.cullMode = VK_CULL_MODE_NONE; cfg.depthTest = true; cfg.depthWrite = false; cfg.alphaBlend = true;
        cfg.bindings = mBind; cfg.attributes = mAttr;
        Result r = VulkanPipeline::CreateGraphicsPipeline(dev, vm, fm, cfg, waterPipeline_);
        vkDestroyShaderModule(dev, vm, nullptr); vkDestroyShaderModule(dev, fm, nullptr);
        if (!r.ok()) return r;
    }

    // 5. Game HUD Overlay Pipeline
    {
        auto vs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/hud.vert.spv");
        auto fs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/hud.frag.spv");
        VkShaderModule vm = VulkanPipeline::CreateShaderModule(dev, vs);
        VkShaderModule fm = VulkanPipeline::CreateShaderModule(dev, fs);
        if (!vm || !fm) return Result::Fail(ResultCode::IoError, "Failed to load HUD shaders");
        makeLayout(hudSetLayout_, sizeof(Mat4), VK_SHADER_STAGE_VERTEX_BIT, hudPipelineLayout_);
        PipelineConfig cfg{}; cfg.renderPass = rp; cfg.layout = hudPipelineLayout_;
        cfg.cullMode = VK_CULL_MODE_NONE; cfg.depthTest = false; cfg.depthWrite = false; cfg.alphaBlend = true;
        cfg.bindings = {{0, sizeof(HudVertex), VK_VERTEX_INPUT_RATE_VERTEX}};
        cfg.attributes = {
            {0, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(HudVertex, pos)},
            {1, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(HudVertex, uv)},
            {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(HudVertex, color)},
        };
        Result r = VulkanPipeline::CreateGraphicsPipeline(dev, vm, fm, cfg, hudPipeline_);
        vkDestroyShaderModule(dev, vm, nullptr); vkDestroyShaderModule(dev, fm, nullptr);
        if (!r.ok()) return r;
    }
    return Result::Ok();
}

void Renderer::DestroyPipelines() {
    VkDevice dev = ctx_.Device();
    if (!dev) return;
    auto killPipe = [&](VkPipeline& p, VkPipelineLayout& l) {
        if (p) { vkDestroyPipeline(dev, p, nullptr); p = VK_NULL_HANDLE; }
        if (l) { vkDestroyPipelineLayout(dev, l, nullptr); l = VK_NULL_HANDLE; }
    };
    killPipe(shadowPipeline_, shadowPipelineLayout_);
    killPipe(skyPipeline_, skyPipelineLayout_);
    killPipe(pbrPipeline_, pbrPipelineLayout_);
    killPipe(terrainPipeline_, terrainPipelineLayout_);
    killPipe(waterPipeline_, waterPipelineLayout_);
    killPipe(hudPipeline_, hudPipelineLayout_);
}

void Renderer::DestroySwapchainDependent() { DestroyPipelines(); swapchain_.Destroy(); }

Result Renderer::RecreateSwapchainAndPipelines() {
    ctx_.WaitIdle();
    DestroySwapchainDependent();
    if (auto r = swapchain_.Create(ctx_, windowWidth_, windowHeight_); !r.ok()) return r;
    return CreatePipelines();
}

Result Renderer::CreateFrameResources() {
    VkDevice dev = ctx_.Device();
    VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
                               VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, ctx_.GraphicsQueueFamily()};
    if (vkCreateCommandPool(dev, &cp, nullptr, &commandPool_) != VK_SUCCESS) return Result::Fail(ResultCode::VulkanError, "CmdPool failed");
    VkCommandBufferAllocateInfo cbai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, commandPool_,
                                     VK_COMMAND_BUFFER_LEVEL_PRIMARY, kMaxFramesInFlight};
    if (vkAllocateCommandBuffers(dev, &cbai, commandBuffers_.data()) != VK_SUCCESS) return Result::Fail(ResultCode::VulkanError, "CmdBuf alloc failed");

    VkDescriptorPoolSize sizes[2] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kMaxFramesInFlight},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaxFramesInFlight * 2},
    };
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, kMaxFramesInFlight * 2, 2, sizes};
    if (vkCreateDescriptorPool(dev, &dp, nullptr, &descriptorPool_) != VK_SUCCESS) return Result::Fail(ResultCode::VulkanError, "DescPool failed");

    for (u32 i = 0; i < kMaxFramesInFlight; ++i) {
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, VK_FENCE_CREATE_SIGNALED_BIT};
        vkCreateSemaphore(dev, &si, nullptr, &imageAvailable_[i]);
        vkCreateSemaphore(dev, &si, nullptr, &renderFinished_[i]);
        vkCreateFence(dev, &fi, nullptr, &inFlightFences_[i]);

        if (auto r = globalUboBuffers_[i].Create(ctx_, sizeof(GlobalUBO), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT); !r.ok()) return r;
        if (auto r = hudVertexBuffers_[i].Create(ctx_, sizeof(HudVertex) * kMaxHudVertices, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT); !r.ok()) return r;

        VkDescriptorSetAllocateInfo ga{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, descriptorPool_, 1, &globalSetLayout_};
        vkAllocateDescriptorSets(dev, &ga, &globalDescSets_[i]);
        VkDescriptorBufferInfo bi{globalUboBuffers_[i].Handle(), 0, sizeof(GlobalUBO)};
        VkDescriptorImageInfo sii{shadowSampler_, shadowView_, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet gw[2]{};
        gw[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, globalDescSets_[i], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &bi};
        gw[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, globalDescSets_[i], 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &sii};
        vkUpdateDescriptorSets(dev, 2, gw, 0, nullptr);

        VkDescriptorSetAllocateInfo ha{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, descriptorPool_, 1, &hudSetLayout_};
        vkAllocateDescriptorSets(dev, &ha, &hudDescSets_[i]);
        VkDescriptorImageInfo fii{fontAtlasTexture_.Sampler(), fontAtlasTexture_.View(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet hw{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, hudDescSets_[i], 0, 0, 1,
                                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &fii};
        vkUpdateDescriptorSets(dev, 1, &hw, 0, nullptr);
    }
    return Result::Ok();
}

Result Renderer::UploadMesh(const MeshData& data, u32& outMeshId) {
    GpuMesh gpu;
    gpu.indexCount = static_cast<u32>(data.indices.size());
    gpu.localBounds = data.localBounds;
    if (auto r = gpu.vertexBuffer.UploadWithStaging(ctx_, data.vertices.data(), sizeof(Vertex) * data.vertices.size(),
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, MemoryCategory::Meshes); !r.ok()) return r;
    if (auto r = gpu.indexBuffer.UploadWithStaging(ctx_, data.indices.data(), sizeof(u32) * data.indices.size(),
            VK_BUFFER_USAGE_INDEX_BUFFER_BIT, MemoryCategory::Meshes); !r.ok()) return r;
    outMeshId = static_cast<u32>(meshes_.size());
    meshes_.push_back(std::move(gpu));
    return Result::Ok();
}

Result Renderer::UploadSceneMeshes() {
    const auto& chunks = game_.World().Chunks();
    for (u32 i = 0; i < OpenWorld::kChunkCount; ++i) {
        const f32 minX = -WorldTerrain::kWorldHalfSize + static_cast<f32>(chunks[i].cx) * OpenWorld::kChunkSize;
        const f32 minZ = -WorldTerrain::kWorldHalfSize + static_cast<f32>(chunks[i].cz) * OpenWorld::kChunkSize;
        if (auto r = UploadMesh(GenerateTerrainChunkMesh(minX, minZ, OpenWorld::kChunkSize, 28), chunkMeshIds_[i]); !r.ok()) return r;
    }
    if (auto r = UploadMesh(GenerateWaterPlaneMesh(780.0f, 52, WorldTerrain::kWaterLevel), waterMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateBoxMesh(1, 1, 1), boxMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateSphereMesh(1, 14, 10), sphereMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateCylinderMesh(0.5f, 1.0f, 10, false), cylinderMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateRoverChassisMesh(), roverMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateWheelMesh(RoverVehicle::kWheelRadius, 0.44f), wheelMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GeneratePineTreeMesh(), pineMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateRockMesh(), rockMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateRelayArchMesh(), relayArchMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateSkyscraperMesh(), skyscraperMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateObeliskMesh(), obeliskMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateCrystalMesh(), crystalMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateRampMesh(3.6f, 6.8f, 3.6f), rampMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateGliderMesh(), gliderMeshId_); !r.ok()) return r;
    return Result::Ok();
}

void Renderer::UpdateUniforms(u32 frameIdx, const Vec3& camEye, const Vec3& camTarget, f32 fovDeg) {
    const f32 aspect = static_cast<f32>(swapchain_.LogicalWidth()) /
                       static_cast<f32>(std::max(1u, swapchain_.LogicalHeight()));
    const f32 fovRad = Radians(fovDeg);
    view_ = Mat4::LookAt(camEye, camTarget, Vec3::Up());
    const Mat4 baseProj = Mat4::PerspectiveVulkan(fovRad, aspect, 0.35f, 680.0f, true);
    viewProjCull_ = baseProj * view_;
    const f32 preRot = swapchain_.PreRotationRadians();
    proj_ = std::fabs(preRot) > 1e-4f ? (Mat4::PreRotateZ(preRot) * baseProj) : baseProj;
    viewProj_ = proj_ * view_;

    // Directional sun orthographic shadow frustum following rover
    const auto& atm = game_.Weather().State();
    const Vec3 shadowFocus = game_.Rover().Position();
    const Vec3 sunPos = shadowFocus + atm.sunDir * 115.0f;
    const Mat4 lightView = Mat4::LookAt(sunPos, shadowFocus, Vec3::Up());
    const Mat4 lightProj = Mat4::OrthoVulkan(-78.0f, 78.0f, 78.0f, -78.0f, 10.0f, 240.0f);
    lightViewProj_ = lightProj * lightView;

    GlobalUBO ubo{};
    ubo.view = view_; ubo.proj = proj_; ubo.viewProj = viewProj_; ubo.lightViewProj = lightViewProj_;
    ubo.cameraPos = {camEye, game_.WorldTimeSec()};
    ubo.sunDir = {atm.sunDir, std::max(atm.fogDensity, quality_.fogDensity * 0.45f)};

    u32 flags = 16u; // enableShadows bit 4
    if (quality_.enableSpecularGGX)       flags |= 1u;
    if (quality_.enableAtmosphericClouds) flags |= 2u;
    if (quality_.enableAcesToneMap)       flags |= 4u;
    if (swapchain_.IsColorFormatSRGB())   flags |= 8u;
    if (quality_.preset == QualityPreset::Low) flags &= ~16u;
    ubo.sunColor = {atm.sunColor, static_cast<f32>(flags)};

    const Mat4& v = view_;
    ubo.camForward = {Vec3(-v.m[2], -v.m[6], -v.m[10]), std::tan(fovRad * 0.5f)};
    ubo.camRight = {Vec3(v.m[0], v.m[4], v.m[8]), aspect};
    ubo.camUp = {Vec3(v.m[1], v.m[5], v.m[9]), preRot};
    ubo.skyZenith = {atm.skyZenith, 1.0f};
    ubo.skyHorizon = {atm.skyHorizon, atm.waveChoppiness};
    globalUboBuffers_[frameIdx].WriteHost(&ubo, sizeof(GlobalUBO));
}

void Renderer::DrawMeshObject(VkCommandBuffer cmd, VkPipelineLayout layout, u32 meshId,
                              const Mat4& model, const Vec4& color, f32 metallic, f32 roughness,
                              f32 emissive, f32 facadeGrid, u32& drawCalls, u64& triangles) {
    const GpuMesh& mesh = meshes_[meshId];
    VkBuffer vb = mesh.vertexBuffer.Handle();
    VkDeviceSize off = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &vb, &off);
    vkCmdBindIndexBuffer(cmd, mesh.indexBuffer.Handle(), 0, VK_INDEX_TYPE_UINT32);
    ObjectPushConstants pc{model, color, {metallic, roughness, emissive, facadeGrid}};
    vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                       0, sizeof(ObjectPushConstants), &pc);
    vkCmdDrawIndexed(cmd, mesh.indexCount, 1, 0, 0, 0);
    ++drawCalls;
    triangles += mesh.indexCount / 3;
}

void Renderer::RecordShadowPass(VkCommandBuffer cmd, u32 frameIdx) {
    if (quality_.preset == QualityPreset::Low) return;

    VkClearValue clear{}; clear.depthStencil = {1.0f, 0};
    VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, nullptr, shadowRenderPass_,
                              shadowFramebuffer_, {{0, 0}, {kShadowMapSize, kShadowMapSize}}, 1, &clear};
    vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
    VkViewport vp{0, 0, static_cast<f32>(kShadowMapSize), static_cast<f32>(kShadowMapSize), 0.0f, 1.0f};
    vkCmdSetViewport(cmd, 0, 1, &vp);
    VkRect2D sc{{0, 0}, {kShadowMapSize, kShadowMapSize}};
    vkCmdSetScissor(cmd, 0, 1, &sc);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, shadowPipeline_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, shadowPipelineLayout_, 0, 1,
                            &globalDescSets_[frameIdx], 0, nullptr);

    auto drawShadow = [&](u32 meshId, const Mat4& model) {
        const GpuMesh& m = meshes_[meshId];
        VkBuffer vb = m.vertexBuffer.Handle(); VkDeviceSize off = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &vb, &off);
        vkCmdBindIndexBuffer(cmd, m.indexBuffer.Handle(), 0, VK_INDEX_TYPE_UINT32);
        ObjectPushConstants pc{model, {}, {}};
        vkCmdPushConstants(cmd, shadowPipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), &pc);
        vkCmdDrawIndexed(cmd, m.indexCount, 1, 0, 0, 0);
    };

    const Vec3 focus = game_.Rover().Position();
    for (const auto& p : game_.World().Props()) {
        if (p.minQualityTier > quality_.maxQualityTier) continue;
        const Vec3 d = p.position - focus;
        if (d.x * d.x + d.z * d.z > 95.0f * 95.0f) continue;
        u32 meshId = boxMeshId_;
        if (p.kind == PropKind::Building) meshId = skyscraperMeshId_;
        else if (p.kind == PropKind::PineTree) meshId = pineMeshId_;
        else if (p.kind == PropKind::Rock) meshId = rockMeshId_;
        else if (p.kind == PropKind::Obelisk) meshId = obeliskMeshId_;
        else if (p.kind == PropKind::SolarArch) meshId = relayArchMeshId_;
        drawShadow(meshId, Mat4::Translation(p.position) * Mat4::RotationY(p.yawRad) * Mat4::Scale(p.scale));
    }
    for (const auto& rm : game_.World().Ramps()) {
        const Vec3 d = rm.center - focus;
        if (d.x * d.x + d.z * d.z > 95.0f * 95.0f) continue;
        drawShadow(rampMeshId_, Mat4::Translation({rm.center.x, rm.baseY, rm.center.z}) * Mat4::RotationY(rm.yawRad));
    }
    for (const auto& rel : game_.World().Relays()) {
        const Vec3 d = rel.position - focus;
        if (d.x * d.x + d.z * d.z > 95.0f * 95.0f) continue;
        drawShadow(relayArchMeshId_, Mat4::Translation(rel.position) * Mat4::Scale({1.1f, 1.1f, 1.1f}));
    }
    const Mat4 ch = game_.Rover().ChassisMatrix();
    drawShadow(roverMeshId_, ch);
    const Vec3 wOff[4] = {{-1.18f, -0.34f, 1.32f}, {1.18f, -0.34f, 1.32f}, {-1.18f, -0.34f, -1.32f}, {1.18f, -0.34f, -1.32f}};
    for (int wi = 0; wi < 4; ++wi) {
        drawShadow(wheelMeshId_, ch * Mat4::Translation(wOff[wi]) * Mat4::RotationY(wi < 2 ? game_.Rover().SteerAngleRad() : 0.0f));
    }
    vkCmdEndRenderPass(cmd);
}

void Renderer::BuildGameHud(u32 frameIdx, const DeviceInfo& deviceInfo, u32 activePointers) {
    hud_.Clear();
    const f32 w = static_cast<f32>(swapchain_.LogicalWidth());
    const f32 h = static_cast<f32>(swapchain_.LogicalHeight());
    const f32 scale = std::clamp(w / 620.0f, 1.5f, 3.0f);
    const f32 pad = 10.0f * (scale * 0.55f);
    const f32 lineH = 9.8f * scale;

    const Vec4 cyan{0.16f, 0.88f, 1.0f, 1.0f};
    const Vec4 green{0.22f, 0.96f, 0.52f, 1.0f};
    const Vec4 amber{1.0f, 0.78f, 0.22f, 1.0f};
    const Vec4 white{0.96f, 0.98f, 1.0f, 1.0f};
    const Vec4 dim{0.72f, 0.80f, 0.88f, 1.0f};
    const Vec4 bgDark{0.02f, 0.05f, 0.10f, 0.78f};

    const auto& st = profiler_.Stats();
    const auto& rover = game_.Rover();
    const auto& world = game_.World();
    const u32 lit = world.LitRelayCount();
    const u32 crys = world.CollectedCrystalCount();

    if (game_.Phase() == GamePhase::Title) {
        const f32 cw = 266.0f * scale;
        const f32 ch = lineH * 4.5f;
        const f32 cx = (w - cw) * 0.5f;
        const f32 cy = h * 0.09f;
        hud_.AddRect(cx, cy, cw, ch, {0.02f, 0.05f, 0.11f, 0.80f});
        hud_.AddRect(cx, cy, cw, 3.2f, cyan);
        hud_.AddText(cx + 22.0f * scale, cy + 7.0f * scale, scale * 1.45f, white, "SOLARIS DRIFT");
        hud_.AddText(cx + 42.0f * scale, cy + 21.5f * scale, scale * 0.90f, cyan, "AETHEL-9 OPEN WORLD");
        hud_.AddText(cx + 28.0f * scale, cy + 32.0f * scale, scale * 0.78f, dim, "IGNITE ALL 12 SOLAR RELAYS");
        if (game_.Save().bestScore > 0) {
            char best[64];
            std::snprintf(best, sizeof(best), "BEST %u PTS  %.1FS", game_.Save().bestScore, game_.Save().bestTimeSec);
            hud_.AddText(cx + 44.0f * scale, cy + 40.5f * scale, scale * 0.70f, amber, best);
        }
        hud_.AddRect(pad, h - lineH * 1.3f - pad, 56.0f * scale, lineH * 1.2f, bgDark);
        char fpsBuf[24];
        std::snprintf(fpsBuf, sizeof(fpsBuf), "FPS %.0f", st.fps);
        hud_.AddText(pad + 5.0f * scale, h - lineH * 1.05f - pad, scale * 0.78f, green, fpsBuf);
    } else {
        // 1. Sleek CIRCULAR Mini-Radar showing road ring, player heading, relays, drones & crystals
        const f32 radR = 38.0f * scale;
        const f32 rcx = pad + radR;
        const f32 rcy = pad + radR;
        hud_.AddFilledCircle(rcx, rcy, radR, 32, bgDark);
        hud_.AddCircleRing(rcx, rcy, radR, 2.2f, 36, cyan);
        hud_.AddCircleRing(rcx, rcy, radR * 0.54f, 1.0f, 28, {0.35f, 0.55f, 0.72f, 0.35f});
        hud_.AddLine(rcx - radR + 4, rcy, rcx + radR - 4, rcy, 1.0f, {0.35f, 0.55f, 0.72f, 0.25f});
        hud_.AddLine(rcx, rcy - radR + 4, rcx, rcy + radR - 4, 1.0f, {0.35f, 0.55f, 0.72f, 0.25f});

        const f32 mapScale = (radR * 0.88f) / 170.0f;
        const f32 cyaw = std::cos(-rover.YawRad());
        const f32 syaw = std::sin(-rover.YawRad());
        auto projectBlip = [&](const Vec3& wp, f32 size, const Vec4& col) {
            const f32 dx = wp.x - rover.Position().x;
            const f32 dz = wp.z - rover.Position().z;
            f32 lx = (dx * cyaw - dz * syaw) * mapScale;
            f32 lz = (dx * syaw + dz * cyaw) * mapScale;
            const f32 d = std::sqrt(lx * lx + lz * lz);
            const f32 maxD = radR * 0.88f;
            if (d > maxD) { lx = lx / d * maxD; lz = lz / d * maxD; }
            hud_.AddFilledCircle(rcx - lx, rcy - lz, size * 0.5f, 10, col);
        };

        for (const auto& c : world.Crystals()) if (!c.collected) projectBlip(c.position, 2.8f * scale * 0.6f, amber);
        for (const auto& d : game_.Traffic().Drones()) projectBlip(d.position, 3.6f * scale * 0.6f, {1.0f, 0.36f, 0.18f, 1.0f});
        for (const auto& rel : world.Relays()) projectBlip(rel.position, 5.4f * scale * 0.7f, rel.activated ? green : cyan);
        // Forward-pointing player arrow chevron at center
        hud_.AddLine(rcx, rcy - 4.0f * scale * 0.6f, rcx - 3.0f * scale * 0.6f, rcy + 3.0f * scale * 0.6f, 2.0f, white);
        hud_.AddLine(rcx, rcy - 4.0f * scale * 0.6f, rcx + 3.0f * scale * 0.6f, rcy + 3.0f * scale * 0.6f, 2.0f, white);

        char fpsLine[32];
        std::snprintf(fpsLine, sizeof(fpsLine), "%.0f FPS | %s", st.fps, QualityPresetName(quality_.preset));
        hud_.AddRect(pad + 2.0f, rcy + radR + 3.0f, radR * 2.0f - 4.0f, lineH * 1.05f, bgDark);
        hud_.AddText(pad + 8.0f, rcy + radR + 5.8f, scale * 0.70f, st.fps >= 45 ? green : amber, fpsLine);

        // 2. Top-Center Objective Strip
        const f32 objW = 248.0f * scale;
        const f32 objX = std::max(rcx + radR + pad, (w - objW) * 0.5f - 28.0f * scale);
        const f32 objY = pad;
        hud_.AddRect(objX, objY, objW, lineH * 1.45f, bgDark);
        hud_.AddRect(objX, objY, objW, 2.2f, lit == 12 ? green : amber);
        const int mins = static_cast<int>(game_.RunTimeSec()) / 60;
        const int secs = static_cast<int>(game_.RunTimeSec()) % 60;
        char objBuf[96];
        std::snprintf(objBuf, sizeof(objBuf), "REL %u/12  CRY %u/36  %02d:%02d  %uPT",
                      lit, crys, mins, secs, game_.Score());
        hud_.AddText(objX + 8.0f * scale, objY + 3.2f * scale, scale * 0.80f, white, objBuf);

        if (game_.BannerTimer() > 0.0f) {
            const f32 bw = 236.0f * scale;
            const f32 bx = (w - bw) * 0.5f;
            const f32 by = objY + lineH * 1.85f;
            hud_.AddRect(bx, by, bw, lineH * 1.35f, {0.03f, 0.14f, 0.22f, 0.88f});
            hud_.AddText(bx + 10.0f * scale, by + 2.8f * scale, scale * 0.82f, green, game_.BannerText());
        }

        // 3. Bottom-Center Speedometer + Boost Bar
        const f32 sw = 128.0f * scale;
        const f32 sh = lineH * 2.85f;
        const f32 sx = (w - sw) * 0.5f;
        const f32 syPos = h - sh - pad;
        hud_.AddRect(sx, syPos, sw, sh, bgDark);
        hud_.AddRect(sx, syPos, sw, 2.0f, rover.IsBoosting() ? cyan : Vec4{0.3f, 0.45f, 0.6f, 0.7f});
        char spdBuf[32];
        std::snprintf(spdBuf, sizeof(spdBuf), "%3.0f KM/H", rover.SpeedKmh());
        hud_.AddText(sx + 10.0f * scale, syPos + 3.8f * scale, scale * 1.15f, rover.IsBoosting() ? cyan : white, spdBuf);

        const char* status = rover.IsAirborne() ? "AIR!"
                             : (rover.InWater() ? "WATER"
                             : (rover.IsBoosting() ? "BOOST"
                             : (rover.DriftSlip() > 0.30f ? "DRIFT" : CameraModeName(game_.ActiveCameraMode()))));
        hud_.AddText(sx + 12.0f * scale, syPos + 15.2f * scale, scale * 0.72f,
                     rover.IsAirborne() || rover.IsBoosting() ? amber : dim, status);

        const f32 barX = sx + 8.0f * scale, barY = syPos + sh - 7.5f * scale;
        const f32 barW = sw - 16.0f * scale, barH = 4.2f * scale;
        hud_.AddRect(barX, barY, barW, barH, {0.14f, 0.20f, 0.28f, 0.85f});
        hud_.AddRect(barX, barY, barW * (rover.BoostCharge() / 100.0f), barH, rover.IsBoosting() ? white : cyan);

        if (game_.Phase() == GamePhase::Victory) {
            const f32 vw = 230.0f * scale, vh = lineH * 3.8f;
            const f32 vx = (w - vw) * 0.5f, vy = h * 0.22f;
            hud_.AddRect(vx, vy, vw, vh, {0.03f, 0.14f, 0.10f, 0.90f});
            hud_.AddRect(vx, vy, vw, 3.0f, green);
            hud_.AddText(vx + 22.0f * scale, vy + 6.0f * scale, scale * 1.15f, green, "GRID RESTORED!");
            char vStat[64];
            std::snprintf(vStat, sizeof(vStat), "TIME %02d:%02d  SCORE %u", mins, secs, game_.Score());
            hud_.AddText(vx + 20.0f * scale, vy + 20.0f * scale, scale * 0.82f, white, vStat);
            hud_.AddText(vx + 20.0f * scale, vy + 30.0f * scale, scale * 0.72f, amber, "TAP RST TO PLAY AGAIN");
        }
    }

    if (game_.ShowDebugHud()) {
        const auto& caps = ctx_.Capabilities();
        const f32 dx = pad;
        const f32 dy = (game_.Phase() == GamePhase::Title) ? pad : (pad + 76.0f * scale + 18.0f * scale * 0.8f);
        const f32 dw = 216.0f * scale, dh = lineH * 5.2f;
        hud_.AddRect(dx, dy, dw, dh, {0.02f, 0.04f, 0.08f, 0.84f});
        char ln[96]; f32 ly = dy + 4.0f * scale;
        std::snprintf(ln, sizeof(ln), "NOVA %s [%s] VK%u.%u", kEngineVersionString, kTargetArch,
                      VK_API_VERSION_MAJOR(caps.apiVersion), VK_API_VERSION_MINOR(caps.apiVersion));
        hud_.AddText(dx + 6.0f, ly, scale * 0.72f, cyan, ln); ly += lineH * 0.86f;
        std::snprintf(ln, sizeof(ln), "GPU %.20s", caps.deviceName.c_str());
        hud_.AddText(dx + 6.0f, ly, scale * 0.68f, white, ln); ly += lineH * 0.86f;
        std::snprintf(ln, sizeof(ln), "DRW %u CULL %u TRI %.1fK", st.drawCalls, st.culledObjects,
                      static_cast<double>(st.triangleCount) / 1000.0);
        hud_.AddText(dx + 6.0f, ly, scale * 0.68f, white, ln); ly += lineH * 0.86f;
        std::snprintf(ln, sizeof(ln), "RAM %.0fMB VRAM %.1fMB %s", st.ramUsedMB, st.vramTrackedMB,
                      ThermalStatusName(deviceInfo.thermalStatus));
        hud_.AddText(dx + 6.0f, ly, scale * 0.68f, dim, ln); ly += lineH * 0.86f;
        std::snprintf(ln, sizeof(ln), "POS %.0f,%.0f,%.0f T%u %s",
                      rover.Position().x, rover.Position().y, rover.Position().z, activePointers,
                      WeatherModeName(game_.Weather().Mode()));
        hud_.AddText(dx + 6.0f, ly, scale * 0.68f, dim, ln);
    }

    const auto& verts = hud_.Vertices();
    const std::size_t count = std::min<std::size_t>(verts.size(), kMaxHudVertices);
    if (count > 0) hudVertexBuffers_[frameIdx].WriteHost(verts.data(), sizeof(HudVertex) * count);
}

void Renderer::RenderFrame(InputManager& input, const TouchDriveControls& touch,
                           const DeviceInfo& deviceInfo, f32 dt) {
    if (!initialized_ || !hasSurface_ || paused_) return;
    if (pendingLowMemTrim_.exchange(false, std::memory_order_relaxed)) {
        if (quality_.preset > QualityPreset::Low) {
            SetQualityPreset(static_cast<QualityPreset>(static_cast<int>(quality_.preset) - 1));
        }
    }
    if (swapchainDirty_) {
        if (!RecreateSwapchainAndPipelines().ok()) return;
        swapchainDirty_ = false;
    }

    profiler_.BeginFrame();
    profiler_.SetThermalStatus(deviceInfo.thermalStatus);
    const u64 cpuStartNs = Timer::NowNanoseconds();

    const InputState inputState = input.ConsumeFrameState();
    game_.Update(inputState, touch, dt);

    Vec3 camEye, camTarget; f32 camFovDeg = 58.0f;
    game_.ComputeCameraView(camEye, camTarget, camFovDeg);

    VkDevice dev = ctx_.Device();
    vkWaitForFences(dev, 1, &inFlightFences_[frameIndex_], VK_TRUE, UINT64_MAX);
    u32 imageIndex = 0;
    VkResult acqRes = vkAcquireNextImageKHR(dev, swapchain_.Handle(), UINT64_MAX,
                                            imageAvailable_[frameIndex_], VK_NULL_HANDLE, &imageIndex);
    if (acqRes == VK_ERROR_OUT_OF_DATE_KHR) { swapchainDirty_ = true; return; }
    if (acqRes != VK_SUCCESS && acqRes != VK_SUBOPTIMAL_KHR) return;

    vkResetFences(dev, 1, &inFlightFences_[frameIndex_]);
    UpdateUniforms(frameIndex_, camEye, camTarget, camFovDeg);
    BuildGameHud(frameIndex_, deviceInfo, inputState.activeTouchCount);

    VkCommandBuffer cmd = commandBuffers_[frameIndex_];
    vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    vkBeginCommandBuffer(cmd, &bi);

    // Pass 0: Real 2048x2048 Directional Sun Shadow Map!
    RecordShadowPass(cmd, frameIndex_);

    // Main Render Pass
    VkClearValue clears[2]{};
    clears[0].color = {{0.08f, 0.14f, 0.24f, 1.0f}};
    clears[1].depthStencil = {1.0f, 0};
    VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, nullptr, swapchain_.RenderPass(),
                              swapchain_.Framebuffer(imageIndex), {{0, 0}, swapchain_.Extent()}, 2, clears};
    vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport vp{0, 0, static_cast<f32>(swapchain_.Extent().width),
                  static_cast<f32>(swapchain_.Extent().height), 0.0f, 1.0f};
    vkCmdSetViewport(cmd, 0, 1, &vp);
    VkRect2D sc{{0, 0}, swapchain_.Extent()};
    vkCmdSetScissor(cmd, 0, 1, &sc);

    // Pass 1: Sky Dome
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, skyPipeline_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, skyPipelineLayout_, 0, 1, &globalDescSets_[frameIndex_], 0, nullptr);
    vkCmdDraw(cmd, 3, 1, 0, 0);

    const Frustum frustum = Frustum::FromViewProjVulkan(viewProjCull_);
    const auto& world = game_.World();
    const auto& props = world.Props();
    const auto& chunks = world.Chunks();
    const f32 drawDistSq = quality_.drawDistance * quality_.drawDistance;
    const f32 timeSec = game_.WorldTimeSec();
    u32 drawCalls = 1, culledObjects = 0; u64 triangleCount = 1;

    // Pass 2: Per-pixel Terrain & Razor-Sharp Roads!
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, terrainPipeline_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, terrainPipelineLayout_, 0, 1, &globalDescSets_[frameIndex_], 0, nullptr);
    for (u32 ci = 0; ci < OpenWorld::kChunkCount; ++ci) {
        if (!frustum.IntersectsAABB(chunks[ci].bounds)) {
            culledObjects += 1 + static_cast<u32>(chunks[ci].propIndices.size());
            continue;
        }
        DrawMeshObject(cmd, terrainPipelineLayout_, chunkMeshIds_[ci], Mat4::Identity(), {1,1,1,1}, 0.0f, 0.85f, 0.0f, 0.0f, drawCalls, triangleCount);
    }

    // Pass 3: PBR Props, Skyscrapers, Rover, Relays, Crystals, Traffic, Rain!
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pbrPipeline_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pbrPipelineLayout_, 0, 1, &globalDescSets_[frameIndex_], 0, nullptr);

    for (u32 ci = 0; ci < OpenWorld::kChunkCount; ++ci) {
        const auto& chunk = chunks[ci];
        if (!frustum.IntersectsAABB(chunk.bounds)) continue;
        for (u32 pidx : chunk.propIndices) {
            const auto& p = props[pidx];
            if (p.minQualityTier > quality_.maxQualityTier) { ++culledObjects; continue; }
            const Vec3 d = p.position - camEye;
            if (d.x * d.x + d.z * d.z > drawDistSq) { ++culledObjects; continue; }

            u32 meshId = boxMeshId_; f32 facade = 0.0f, emissive = 0.0f;
            switch (p.kind) {
                case PropKind::Building:   meshId = skyscraperMeshId_; facade = 1.0f; break;
                case PropKind::PineTree:   meshId = pineMeshId_; break;
                case PropKind::Rock:       meshId = rockMeshId_; break;
                case PropKind::Obelisk:    meshId = obeliskMeshId_; break;
                case PropKind::StreetLamp: meshId = boxMeshId_; break;
                case PropKind::SolarArch:  meshId = relayArchMeshId_; emissive = 0.14f; break;
            }
            const Mat4 model = Mat4::Translation(p.position) * Mat4::RotationY(p.yawRad) * Mat4::Scale(p.scale);
            DrawMeshObject(cmd, pbrPipelineLayout_, meshId, model, p.color, p.metallic, p.roughness, emissive, facade, drawCalls, triangleCount);
            if (p.kind == PropKind::StreetLamp && quality_.maxQualityTier >= 1) {
                DrawMeshObject(cmd, pbrPipelineLayout_, boxMeshId_,
                               Mat4::Translation(p.position + Vec3(0, 2.75f, 0)) * Mat4::Scale({0.58f, 0.24f, 0.58f}),
                               {1.0f, 0.88f, 0.52f, 1.0f}, 0.1f, 0.2f, 1.3f, 0.0f, drawCalls, triangleCount);
            }
        }
    }

    for (const auto& ramp : world.Ramps()) {
        DrawMeshObject(cmd, pbrPipelineLayout_, rampMeshId_,
                       Mat4::Translation({ramp.center.x, ramp.baseY, ramp.center.z}) * Mat4::RotationY(ramp.yawRad),
                       {1,1,1,1}, 0.45f, 0.50f, 0.0f, 0.0f, drawCalls, triangleCount);
    }
    for (const auto& pad : world.BoostPads()) {
        const f32 pulse = 0.7f + 0.5f * std::sin(timeSec * 5.0f);
        DrawMeshObject(cmd, pbrPipelineLayout_, boxMeshId_,
                       Mat4::Translation(pad.position) * Mat4::RotationY(pad.yawRad) * Mat4::Scale({4.4f, 0.14f, 6.2f}),
                       {0.10f, 0.86f, 1.0f, 1.0f}, 0.2f, 0.2f, pulse, 0.0f, drawCalls, triangleCount);
    }
    for (const auto& relay : world.Relays()) {
        const Vec4 beamCol = relay.activated ? Vec4{0.18f, 0.98f, 0.52f, 1.0f} : Vec4{0.18f, 0.85f, 1.0f, 1.0f};
        const f32 pulse = 0.95f + 0.45f * std::sin(timeSec * 3.2f + relay.pulsePhase);
        DrawMeshObject(cmd, pbrPipelineLayout_, relayArchMeshId_, Mat4::Translation(relay.position) * Mat4::Scale({1.1f, 1.1f, 1.1f}),
                       {0.88f, 0.92f, 0.98f, 1.0f}, 0.68f, 0.26f, relay.activated ? 0.32f : 0.05f, 0.0f, drawCalls, triangleCount);
        const f32 beamH = relay.activated ? 46.0f : 62.0f;
        const f32 beamW = relay.activated ? 1.0f : 0.68f;
        DrawMeshObject(cmd, pbrPipelineLayout_, cylinderMeshId_,
                       Mat4::Translation(relay.position + Vec3(0, beamH * 0.5f, 0)) * Mat4::Scale({beamW, beamH, beamW}),
                       beamCol, 0.0f, 0.2f, pulse * 1.15f, 0.0f, drawCalls, triangleCount);
        DrawMeshObject(cmd, pbrPipelineLayout_, crystalMeshId_,
                       Mat4::Translation(relay.position + Vec3(0, 4.6f + std::sin(timeSec * 2.5f + relay.pulsePhase) * 0.45f, 0)) *
                       Mat4::RotationY(timeSec * 1.8f + relay.pulsePhase) * Mat4::Scale({1.35f, 1.35f, 1.35f}),
                       beamCol, 0.6f, 0.15f, 1.4f, 0.0f, drawCalls, triangleCount);
    }
    for (const auto& c : world.Crystals()) {
        if (c.collected) continue;
        const Vec3 d = c.position - camEye;
        if (d.x * d.x + d.z * d.z > drawDistSq) { ++culledObjects; continue; }
        const f32 bob = std::sin(timeSec * 3.0f + c.phase) * 0.35f;
        DrawMeshObject(cmd, pbrPipelineLayout_, crystalMeshId_,
                       Mat4::Translation(c.position + Vec3(0, bob, 0)) * Mat4::RotationY(timeSec * 2.2f + c.phase),
                       {1.0f, 0.82f, 0.20f, 1.0f}, 0.85f, 0.15f, 1.05f, 0.0f, drawCalls, triangleCount);
    }

    // Player Helios MK-IV Rover
    {
        const auto& rover = game_.Rover();
        const Mat4 ch = rover.ChassisMatrix();
        DrawMeshObject(cmd, pbrPipelineLayout_, roverMeshId_, ch, {1,1,1,1}, 0.50f, 0.28f, 0.0f, 0.0f, drawCalls, triangleCount);
        const Vec3 wOff[4] = {{-1.18f,-0.34f,1.32f},{1.18f,-0.34f,1.32f},{-1.18f,-0.34f,-1.32f},{1.18f,-0.34f,-1.32f}};
        for (int wi = 0; wi < 4; ++wi) {
            const Mat4 wm = ch * Mat4::Translation(wOff[wi]) * Mat4::RotationY(wi < 2 ? rover.SteerAngleRad() : 0.0f) *
                            Mat4::RotationX(rover.WheelSpinRad());
            DrawMeshObject(cmd, pbrPipelineLayout_, wheelMeshId_, wm, {1,1,1,1}, 0.25f, 0.72f, 0.0f, 0.0f, drawCalls, triangleCount);
        }
        const f32 hl = game_.Weather().State().headlightFactor * 1.8f;
        for (f32 side : {-0.68f, 0.68f}) {
            DrawMeshObject(cmd, pbrPipelineLayout_, boxMeshId_, ch * Mat4::Translation({side, 0.44f, 2.15f}) * Mat4::Scale({0.42f, 0.16f, 0.10f}),
                           {0.96f, 0.96f, 0.84f, 1.0f}, 0.1f, 0.2f, hl, 0.0f, drawCalls, triangleCount);
        }
        const f32 brk = rover.IsBraking() ? 2.6f : 0.55f;
        for (f32 side : {-0.72f, 0.72f}) {
            DrawMeshObject(cmd, pbrPipelineLayout_, boxMeshId_, ch * Mat4::Translation({side, 0.54f, -1.94f}) * Mat4::Scale({0.48f, 0.14f, 0.10f}),
                           {1.0f, 0.16f, 0.10f, 1.0f}, 0.1f, 0.2f, brk, 0.0f, drawCalls, triangleCount);
        }
        if (rover.IsBoosting()) {
            const f32 fl = 1.1f + 0.5f * std::sin(timeSec * 42.0f);
            for (f32 side : {-0.44f, 0.44f}) {
                DrawMeshObject(cmd, pbrPipelineLayout_, boxMeshId_,
                               ch * Mat4::Translation({side, 0.26f, -2.28f - fl * 0.4f}) * Mat4::Scale({0.26f, 0.22f, fl}),
                               {0.18f, 0.90f, 1.0f, 1.0f}, 0.0f, 0.2f, 2.8f, 0.0f, drawCalls, triangleCount);
            }
        }
    }

    for (const auto& d : game_.Traffic().Drones()) {
        const Mat4 dm = Mat4::Translation(d.position) * Mat4::RotationY(d.yawRad) *
                        Mat4::RotationX(d.pitchRad) * Mat4::Scale({0.82f, 0.78f, 0.85f});
        DrawMeshObject(cmd, pbrPipelineLayout_, roverMeshId_, dm, d.color, 0.58f, 0.26f, 0.08f, 0.0f, drawCalls, triangleCount);
        DrawMeshObject(cmd, pbrPipelineLayout_, boxMeshId_, dm * Mat4::Translation({0, 1.48f, 0}) * Mat4::Scale({0.9f, 0.20f, 0.35f}),
                       d.yielding ? Vec4{1.0f, 0.22f, 0.18f, 1.0f} : Vec4{0.25f, 0.92f, 1.0f, 1.0f}, 0.1f, 0.2f, 1.5f, 0.0f, drawCalls, triangleCount);
    }
    for (const auto& g : game_.Traffic().Gliders()) {
        DrawMeshObject(cmd, pbrPipelineLayout_, gliderMeshId_,
                       Mat4::Translation(g.position) * Mat4::RotationY(g.yawRad) * Mat4::RotationX(std::sin(timeSec * 1.5f) * 0.06f),
                       {1,1,1,1}, 0.3f, 0.4f, 0.05f, 0.0f, drawCalls, triangleCount);
    }
    for (const auto& pt : game_.Particles()) {
        const f32 s = pt.size * Clamp(pt.life / pt.maxLife, 0.15f, 1.0f);
        DrawMeshObject(cmd, pbrPipelineLayout_, boxMeshId_, Mat4::Translation(pt.position) * Mat4::Scale({s, s, s}),
                       pt.color, 0.0f, 0.5f, 1.1f, 0.0f, drawCalls, triangleCount);
    }
    const f32 rain = game_.Weather().State().rainIntensity;
    if (rain > 0.15f) {
        const u32 dropCount = quality_.maxQualityTier >= 2 ? 42 : 24;
        const Vec3 base = game_.Rover().Position();
        for (u32 ri = 0; ri < dropCount; ++ri) {
            const f32 seed = static_cast<f32>(ri) * 1.6180339f;
            const f32 rx = base.x + std::sin(seed * 23.1f) * 26.0f;
            const f32 rz = base.z + std::cos(seed * 17.7f) * 26.0f;
            const f32 ry = base.y + 18.0f - static_cast<f32>(std::fmod(timeSec * 36.0f + seed * 19.0f, 22.0f));
            DrawMeshObject(cmd, pbrPipelineLayout_, boxMeshId_, Mat4::Translation({rx, ry, rz}) * Mat4::Scale({0.045f, 1.65f, 0.045f}),
                           {0.72f, 0.84f, 0.96f, 1.0f}, 0.0f, 0.2f, 0.9f * rain, 0.0f, drawCalls, triangleCount);
        }
    }

    // Pass 4: Ocean Water Plane
    {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, waterPipeline_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, waterPipelineLayout_, 0, 1, &globalDescSets_[frameIndex_], 0, nullptr);
        DrawMeshObject(cmd, waterPipelineLayout_, waterMeshId_, Mat4::Identity(), {0.1f, 0.45f, 0.6f, 0.85f},
                       0.0f, 0.1f, 0.0f, 0.0f, drawCalls, triangleCount);
    }

    // Pass 5: Crisp Circular Radar & Game HUD
    const u32 hudVertCount = static_cast<u32>(std::min<std::size_t>(hud_.Vertices().size(), kMaxHudVertices));
    if (hudVertCount > 0) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, hudPipeline_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, hudPipelineLayout_, 0, 1, &hudDescSets_[frameIndex_], 0, nullptr);
        const Mat4 baseOrtho = Mat4::OrthoVulkan(0.0f, static_cast<f32>(swapchain_.LogicalWidth()),
                                                 static_cast<f32>(swapchain_.LogicalHeight()), 0.0f, -1.0f, 1.0f);
        const f32 preRot = swapchain_.PreRotationRadians();
        const Mat4 ortho = std::fabs(preRot) > 1e-4f ? (Mat4::PreRotateZ(preRot) * baseOrtho) : baseOrtho;
        vkCmdPushConstants(cmd, hudPipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), &ortho);
        VkBuffer hvb = hudVertexBuffers_[frameIndex_].Handle(); VkDeviceSize hOff = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &hvb, &hOff);
        vkCmdDraw(cmd, hudVertCount, 1, 0, 0);
        ++drawCalls; triangleCount += hudVertCount / 3;
    }

    vkCmdEndRenderPass(cmd);
    vkEndCommandBuffer(cmd);

    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount = 1; submit.pWaitSemaphores = &imageAvailable_[frameIndex_];
    submit.pWaitDstStageMask = &waitStage;
    submit.commandBufferCount = 1; submit.pCommandBuffers = &cmd;
    submit.signalSemaphoreCount = 1; submit.pSignalSemaphores = &renderFinished_[frameIndex_];
    vkQueueSubmit(ctx_.GraphicsQueue(), 1, &submit, inFlightFences_[frameIndex_]);

    VkSwapchainKHR scHandle = swapchain_.Handle();
    VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount = 1; present.pWaitSemaphores = &renderFinished_[frameIndex_];
    present.swapchainCount = 1; present.pSwapchains = &scHandle; present.pImageIndices = &imageIndex;
    const VkResult presRes = vkQueuePresentKHR(ctx_.PresentQueue(), &present);
    if (presRes == VK_ERROR_OUT_OF_DATE_KHR || presRes == VK_SUBOPTIMAL_KHR) swapchainDirty_ = true;

    const f32 cpuMs = static_cast<f32>(Timer::NowNanoseconds() - cpuStartNs) / 1'000'000.0f;
    profiler_.EndFrame(cpuMs, drawCalls, culledObjects, triangleCount);
    profiler_.SleepForFramePace();
    frameIndex_ = (frameIndex_ + 1) % kMaxFramesInFlight;
}

void Renderer::SetQualityPreset(QualityPreset preset) {
    quality_ = GetQualitySettings(preset);
    profiler_.SetTargetFps(quality_.targetFps);
    MemoryTracker::Instance().SetCategoryBudget(
        MemoryCategory::VulkanGpu, static_cast<u64>(quality_.gpuMemoryBudgetMB) * 1024ull * 1024ull);
}
void Renderer::CycleQualityPreset() { SetQualityPreset(static_cast<QualityPreset>((static_cast<int>(quality_.preset) + 1) % 4)); }
void Renderer::SetTargetFps(u32 fps) { profiler_.SetTargetFps(fps); }
void Renderer::CycleTargetFps() {
    constexpr u32 kTiers[] = {30, 45, 60, 90, 120};
    const u32 cur = profiler_.TargetFps(); u32 next = 60;
    for (std::size_t i = 0; i < std::size(kTiers); ++i) if (kTiers[i] == cur) { next = kTiers[(i + 1) % std::size(kTiers)]; break; }
    SetTargetFps(next);
}

} // namespace nova
