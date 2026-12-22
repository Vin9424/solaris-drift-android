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

Renderer::~Renderer() {
    Shutdown();
}

void Renderer::SetPaused(bool paused) noexcept {
    paused_ = paused;
    if (paused) game_.PauseAudio();
    else game_.ResumeAudio();
}

void Renderer::SetStoragePath(const std::string& path) {
    game_.SetStoragePath(path);
}

Result Renderer::Initialize(ANativeWindow* window, AAssetManager* assets, bool enableValidation) {
    if (!window || !assets) {
        return Result::Fail(ResultCode::InvalidArg, "Window or AAssetManager is null");
    }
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
    if (auto r = swapchain_.Create(ctx_, windowWidth_, windowHeight_); !r.ok()) return r;
    if (auto r = CreatePipelines(); !r.ok()) return r;
    if (auto r = UploadSceneMeshes(); !r.ok()) return r;
    if (auto r = fontAtlasTexture_.CreateRGBA8(ctx_, hud_.FontAtlasRGBA().data(),
                                               HudOverlay::kAtlasWidth, HudOverlay::kAtlasHeight,
                                               true, MemoryCategory::Textures); !r.ok()) {
        return r;
    }
    if (auto r = CreateFrameResources(); !r.ok()) return r;

    initialized_ = true;
    hasSurface_ = true;
    swapchainDirty_ = false;
    NOVA_LOGI(kTag, "Solaris Drift Renderer initialized (%s, preset=%s, chunks=%u)",
              caps.deviceName.c_str(), QualityPresetName(quality_.preset), OpenWorld::kChunkCount);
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
    if (trimLevel >= 10) {
        pendingLowMemTrim_.store(true, std::memory_order_relaxed);
    }
}

void Renderer::Shutdown() {
    game_.ShutdownAudio();
    if (ctx_.HasDevice()) {
        ctx_.WaitIdle();
        VkDevice dev = ctx_.Device();
        DestroySwapchainDependent();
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
        for (auto& m : meshes_) {
            m.vertexBuffer.Destroy();
            m.indexBuffer.Destroy();
        }
        meshes_.clear();
        fontAtlasTexture_.Destroy();
    }
    ctx_.Shutdown();
    initialized_ = false;
    hasSurface_ = false;
}

Result Renderer::CreateDescriptorLayouts() {
    VkDevice dev = ctx_.Device();
    VkDescriptorSetLayoutBinding uboBinding{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1,
                                            VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo gInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &uboBinding};
    if (vkCreateDescriptorSetLayout(dev, &gInfo, nullptr, &globalSetLayout_) != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, "Failed to create global descriptor layout");
    }

    VkDescriptorSetLayoutBinding hudBinding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                            VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo hInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &hudBinding};
    if (vkCreateDescriptorSetLayout(dev, &hInfo, nullptr, &hudSetLayout_) != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, "Failed to create HUD descriptor layout");
    }
    return Result::Ok();
}

Result Renderer::CreatePipelines() {
    VkDevice dev = ctx_.Device();
    VkRenderPass rp = swapchain_.RenderPass();

    auto makeLayout = [&](VkDescriptorSetLayout setLayout, u32 pushSize, VkShaderStageFlags pushStages,
                          VkPipelineLayout& outLayout) {
        VkPushConstantRange pc{pushStages, 0, pushSize};
        VkPipelineLayoutCreateInfo lci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        lci.setLayoutCount = 1;
        lci.pSetLayouts = &setLayout;
        if (pushSize > 0) {
            lci.pushConstantRangeCount = 1;
            lci.pPushConstantRanges = &pc;
        }
        return vkCreatePipelineLayout(dev, &lci, nullptr, &outLayout) == VK_SUCCESS;
    };

    // 1. Sky Dome Pipeline
    {
        auto vs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/sky.vert.spv");
        auto fs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/sky.frag.spv");
        VkShaderModule vm = VulkanPipeline::CreateShaderModule(dev, vs);
        VkShaderModule fm = VulkanPipeline::CreateShaderModule(dev, fs);
        if (!vm || !fm) {
            if (vm) vkDestroyShaderModule(dev, vm, nullptr);
            if (fm) vkDestroyShaderModule(dev, fm, nullptr);
            return Result::Fail(ResultCode::IoError, "Failed to load sky shaders");
        }
        makeLayout(globalSetLayout_, 0, 0, skyPipelineLayout_);
        PipelineConfig cfg{};
        cfg.renderPass = rp;
        cfg.layout = skyPipelineLayout_;
        cfg.cullMode = VK_CULL_MODE_NONE;
        cfg.depthTest = false;
        cfg.depthWrite = false;
        Result r = VulkanPipeline::CreateGraphicsPipeline(dev, vm, fm, cfg, skyPipeline_);
        vkDestroyShaderModule(dev, vm, nullptr);
        vkDestroyShaderModule(dev, fm, nullptr);
        if (!r.ok()) return r;
    }

    const std::vector<VkVertexInputBindingDescription> meshBindings = {{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX}};
    const std::vector<VkVertexInputAttributeDescription> meshAttrs = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(Vertex, position)},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT,    offsetof(Vertex, normal)},
        {2, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(Vertex, uv)},
        {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, color)},
    };

    // 2. Opaque PBR 3D Scene Pipeline
    {
        auto vs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/pbr_basic.vert.spv");
        auto fs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/pbr_basic.frag.spv");
        VkShaderModule vm = VulkanPipeline::CreateShaderModule(dev, vs);
        VkShaderModule fm = VulkanPipeline::CreateShaderModule(dev, fs);
        if (!vm || !fm) {
            if (vm) vkDestroyShaderModule(dev, vm, nullptr);
            if (fm) vkDestroyShaderModule(dev, fm, nullptr);
            return Result::Fail(ResultCode::IoError, "Failed to load PBR shaders");
        }
        makeLayout(globalSetLayout_, sizeof(ObjectPushConstants),
                   VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, pbrPipelineLayout_);
        PipelineConfig cfg{};
        cfg.renderPass = rp;
        cfg.layout = pbrPipelineLayout_;
        cfg.cullMode = VK_CULL_MODE_BACK_BIT;
        cfg.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        cfg.depthTest = true;
        cfg.depthWrite = true;
        cfg.bindings = meshBindings;
        cfg.attributes = meshAttrs;
        Result r = VulkanPipeline::CreateGraphicsPipeline(dev, vm, fm, cfg, pbrPipeline_);
        vkDestroyShaderModule(dev, vm, nullptr);
        vkDestroyShaderModule(dev, fm, nullptr);
        if (!r.ok()) return r;
    }

    // 3. Animated Ocean Water Pipeline (alpha-blended, depth-tested)
    {
        auto vs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/water.vert.spv");
        auto fs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/water.frag.spv");
        VkShaderModule vm = VulkanPipeline::CreateShaderModule(dev, vs);
        VkShaderModule fm = VulkanPipeline::CreateShaderModule(dev, fs);
        if (!vm || !fm) {
            if (vm) vkDestroyShaderModule(dev, vm, nullptr);
            if (fm) vkDestroyShaderModule(dev, fm, nullptr);
            return Result::Fail(ResultCode::IoError, "Failed to load water shaders");
        }
        makeLayout(globalSetLayout_, sizeof(ObjectPushConstants),
                   VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, waterPipelineLayout_);
        PipelineConfig cfg{};
        cfg.renderPass = rp;
        cfg.layout = waterPipelineLayout_;
        cfg.cullMode = VK_CULL_MODE_NONE;
        cfg.depthTest = true;
        cfg.depthWrite = false;
        cfg.alphaBlend = true;
        cfg.bindings = meshBindings;
        cfg.attributes = meshAttrs;
        Result r = VulkanPipeline::CreateGraphicsPipeline(dev, vm, fm, cfg, waterPipeline_);
        vkDestroyShaderModule(dev, vm, nullptr);
        vkDestroyShaderModule(dev, fm, nullptr);
        if (!r.ok()) return r;
    }

    // 4. 2D Game HUD Overlay Pipeline
    {
        auto vs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/hud.vert.spv");
        auto fs = VulkanPipeline::LoadAssetBinary(assets_, "shaders/hud.frag.spv");
        VkShaderModule vm = VulkanPipeline::CreateShaderModule(dev, vs);
        VkShaderModule fm = VulkanPipeline::CreateShaderModule(dev, fs);
        if (!vm || !fm) {
            if (vm) vkDestroyShaderModule(dev, vm, nullptr);
            if (fm) vkDestroyShaderModule(dev, fm, nullptr);
            return Result::Fail(ResultCode::IoError, "Failed to load HUD shaders");
        }
        makeLayout(hudSetLayout_, sizeof(Mat4), VK_SHADER_STAGE_VERTEX_BIT, hudPipelineLayout_);
        PipelineConfig cfg{};
        cfg.renderPass = rp;
        cfg.layout = hudPipelineLayout_;
        cfg.cullMode = VK_CULL_MODE_NONE;
        cfg.depthTest = false;
        cfg.depthWrite = false;
        cfg.alphaBlend = true;
        cfg.bindings = {{0, sizeof(HudVertex), VK_VERTEX_INPUT_RATE_VERTEX}};
        cfg.attributes = {
            {0, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(HudVertex, pos)},
            {1, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(HudVertex, uv)},
            {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(HudVertex, color)},
        };
        Result r = VulkanPipeline::CreateGraphicsPipeline(dev, vm, fm, cfg, hudPipeline_);
        vkDestroyShaderModule(dev, vm, nullptr);
        vkDestroyShaderModule(dev, fm, nullptr);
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
    killPipe(skyPipeline_, skyPipelineLayout_);
    killPipe(pbrPipeline_, pbrPipelineLayout_);
    killPipe(waterPipeline_, waterPipelineLayout_);
    killPipe(hudPipeline_, hudPipelineLayout_);
}

void Renderer::DestroySwapchainDependent() {
    DestroyPipelines();
    swapchain_.Destroy();
}

Result Renderer::RecreateSwapchainAndPipelines() {
    ctx_.WaitIdle();
    DestroySwapchainDependent();
    if (auto r = swapchain_.Create(ctx_, windowWidth_, windowHeight_); !r.ok()) return r;
    return CreatePipelines();
}

Result Renderer::CreateFrameResources() {
    VkDevice dev = ctx_.Device();
    VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cp.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cp.queueFamilyIndex = ctx_.GraphicsQueueFamily();
    if (vkCreateCommandPool(dev, &cp, nullptr, &commandPool_) != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, "Failed to create command pool");
    }

    VkCommandBufferAllocateInfo cbai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cbai.commandPool = commandPool_;
    cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = kMaxFramesInFlight;
    if (vkAllocateCommandBuffers(dev, &cbai, commandBuffers_.data()) != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, "Failed to allocate command buffers");
    }

    VkDescriptorPoolSize sizes[2] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kMaxFramesInFlight},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaxFramesInFlight},
    };
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.maxSets = kMaxFramesInFlight * 2;
    dp.poolSizeCount = 2;
    dp.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(dev, &dp, nullptr, &descriptorPool_) != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError, "Failed to create descriptor pool");
    }

    for (u32 i = 0; i < kMaxFramesInFlight; ++i) {
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        vkCreateSemaphore(dev, &si, nullptr, &imageAvailable_[i]);
        vkCreateSemaphore(dev, &si, nullptr, &renderFinished_[i]);
        vkCreateFence(dev, &fi, nullptr, &inFlightFences_[i]);

        if (auto r = globalUboBuffers_[i].Create(
                ctx_, sizeof(GlobalUBO), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT); !r.ok()) {
            return r;
        }
        if (auto r = hudVertexBuffers_[i].Create(
                ctx_, sizeof(HudVertex) * kMaxHudVertices, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT); !r.ok()) {
            return r;
        }

        VkDescriptorSetAllocateInfo ga{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, descriptorPool_, 1, &globalSetLayout_};
        vkAllocateDescriptorSets(dev, &ga, &globalDescSets_[i]);
        VkDescriptorBufferInfo bi{globalUboBuffers_[i].Handle(), 0, sizeof(GlobalUBO)};
        VkWriteDescriptorSet gw{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        gw.dstSet = globalDescSets_[i]; gw.dstBinding = 0;
        gw.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; gw.descriptorCount = 1; gw.pBufferInfo = &bi;
        vkUpdateDescriptorSets(dev, 1, &gw, 0, nullptr);

        VkDescriptorSetAllocateInfo ha{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, descriptorPool_, 1, &hudSetLayout_};
        vkAllocateDescriptorSets(dev, &ha, &hudDescSets_[i]);
        VkDescriptorImageInfo ii{fontAtlasTexture_.Sampler(), fontAtlasTexture_.View(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet hw{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        hw.dstSet = hudDescSets_[i]; hw.dstBinding = 0;
        hw.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; hw.descriptorCount = 1; hw.pImageInfo = &ii;
        vkUpdateDescriptorSets(dev, 1, &hw, 0, nullptr);
    }
    return Result::Ok();
}

Result Renderer::UploadMesh(const MeshData& data, u32& outMeshId) {
    GpuMesh gpu;
    gpu.indexCount = static_cast<u32>(data.indices.size());
    gpu.localBounds = data.localBounds;
    if (auto r = gpu.vertexBuffer.UploadWithStaging(
            ctx_, data.vertices.data(), sizeof(Vertex) * data.vertices.size(),
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, MemoryCategory::Meshes); !r.ok()) return r;
    if (auto r = gpu.indexBuffer.UploadWithStaging(
            ctx_, data.indices.data(), sizeof(u32) * data.indices.size(),
            VK_BUFFER_USAGE_INDEX_BUFFER_BIT, MemoryCategory::Meshes); !r.ok()) return r;
    outMeshId = static_cast<u32>(meshes_.size());
    meshes_.push_back(std::move(gpu));
    return Result::Ok();
}

Result Renderer::UploadSceneMeshes() {
    // Upload 16 partitioned terrain chunks (4x4 grid, 24x24 quads per chunk = 18,432 terrain tris total)
    const auto& chunks = game_.World().Chunks();
    for (u32 i = 0; i < OpenWorld::kChunkCount; ++i) {
        const f32 minX = -WorldTerrain::kWorldHalfSize + static_cast<f32>(chunks[i].cx) * OpenWorld::kChunkSize;
        const f32 minZ = -WorldTerrain::kWorldHalfSize + static_cast<f32>(chunks[i].cz) * OpenWorld::kChunkSize;
        if (auto r = UploadMesh(GenerateTerrainChunkMesh(minX, minZ, OpenWorld::kChunkSize, 24), chunkMeshIds_[i]); !r.ok()) {
            return r;
        }
    }

    if (auto r = UploadMesh(GenerateWaterPlaneMesh(760.0f, 56, WorldTerrain::kWaterLevel), waterMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateBoxMesh(1, 1, 1), boxMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateSphereMesh(1, 14, 10), sphereMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateCylinderMesh(0.5f, 1.0f, 10, false), cylinderMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateRoverChassisMesh(), roverMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateWheelMesh(RoverVehicle::kWheelRadius, 0.44f), wheelMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GeneratePineTreeMesh(), pineMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateRockMesh(), rockMeshId_); !r.ok()) return r;
    if (auto r = UploadMesh(GenerateRelayArchMesh(), relayArchMeshId_); !r.ok()) return r;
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

    const auto& atm = game_.Weather().State();
    GlobalUBO ubo{};
    ubo.view = view_;
    ubo.proj = proj_;
    ubo.viewProj = viewProj_;
    ubo.cameraPos = {camEye, game_.WorldTimeSec()};
    ubo.sunDir = {atm.sunDir, std::max(atm.fogDensity, quality_.fogDensity * 0.5f)};

    u32 flags = 0;
    if (quality_.enableSpecularGGX)       flags |= 1u;
    if (quality_.enableAtmosphericClouds) flags |= 2u;
    if (quality_.enableAcesToneMap)       flags |= 4u;
    if (swapchain_.IsColorFormatSRGB())   flags |= 8u;
    ubo.sunColor = {atm.sunColor, static_cast<f32>(flags)};

    const Mat4& v = view_;
    ubo.camForward = {Vec3(-v.m[2], -v.m[6], -v.m[10]), std::tan(fovRad * 0.5f)};
    ubo.camRight = {Vec3(v.m[0], v.m[4], v.m[8]), aspect};
    ubo.camUp = {Vec3(v.m[1], v.m[5], v.m[9]), preRot};
    ubo.skyZenith = {atm.skyZenith, 1.0f};
    ubo.skyHorizon = {atm.skyHorizon, atm.waveChoppiness};
    globalUboBuffers_[frameIdx].WriteHost(&ubo, sizeof(GlobalUBO));
}

void Renderer::DrawMeshObject(VkCommandBuffer cmd, u32 meshId, const Mat4& model, const Vec4& color,
                              f32 metallic, f32 roughness, f32 emissive, f32 facadeGrid,
                              u32& drawCalls, u64& triangles) {
    const GpuMesh& mesh = meshes_[meshId];
    VkBuffer vb = mesh.vertexBuffer.Handle();
    VkDeviceSize off = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &vb, &off);
    vkCmdBindIndexBuffer(cmd, mesh.indexBuffer.Handle(), 0, VK_INDEX_TYPE_UINT32);
    ObjectPushConstants pc{model, color, {metallic, roughness, emissive, facadeGrid}};
    vkCmdPushConstants(cmd, pbrPipelineLayout_,
                       VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                       0, sizeof(ObjectPushConstants), &pc);
    vkCmdDrawIndexed(cmd, mesh.indexCount, 1, 0, 0, 0);
    ++drawCalls;
    triangles += mesh.indexCount / 3;
}

void Renderer::BuildGameHud(u32 frameIdx, const DeviceInfo& deviceInfo, u32 activePointers) {
    hud_.Clear();
    const f32 w = static_cast<f32>(swapchain_.LogicalWidth());
    const f32 h = static_cast<f32>(swapchain_.LogicalHeight());
    const f32 scale = std::clamp(w / 620.0f, 1.5f, 3.0f);
    const f32 pad = 10.0f * (scale * 0.55f);
    const f32 lineH = 9.8f * scale;

    const Vec4 cyan{0.18f, 0.88f, 1.0f, 1.0f};
    const Vec4 green{0.22f, 0.96f, 0.52f, 1.0f};
    const Vec4 amber{1.0f, 0.78f, 0.22f, 1.0f};
    const Vec4 white{0.94f, 0.97f, 1.0f, 1.0f};
    const Vec4 dim{0.68f, 0.76f, 0.84f, 1.0f};
    const Vec4 bgDark{0.03f, 0.06f, 0.11f, 0.72f};

    const auto& st = profiler_.Stats();
    const auto& rover = game_.Rover();
    const auto& world = game_.World();
    const u32 lit = world.LitRelayCount();
    const u32 crys = world.CollectedCrystalCount();

    if (game_.Phase() == GamePhase::Title) {
        // Sleek floating title banner over the live sunlit island!
        const f32 cw = 266.0f * scale;
        const f32 ch = lineH * 4.5f;
        const f32 cx = (w - cw) * 0.5f;
        const f32 cy = h * 0.11f;
        hud_.AddRect(cx, cy, cw, ch, {0.03f, 0.06f, 0.12f, 0.78f});
        hud_.AddRect(cx, cy, cw, 3.0f, cyan);
        hud_.AddText(cx + 22.0f * scale, cy + 7.0f * scale, scale * 1.45f, white, "SOLARIS DRIFT");
        hud_.AddText(cx + 42.0f * scale, cy + 21.5f * scale, scale * 0.9f, cyan, "AETHEL-9 OPEN WORLD");
        hud_.AddText(cx + 28.0f * scale, cy + 32.0f * scale, scale * 0.78f, dim, "IGNITE ALL 12 SOLAR RELAYS");
        if (game_.Save().bestScore > 0) {
            char best[64];
            std::snprintf(best, sizeof(best), "BEST %u PTS  %.1FS", game_.Save().bestScore, game_.Save().bestTimeSec);
            hud_.AddText(cx + 44.0f * scale, cy + 40.5f * scale, scale * 0.70f, amber, best);
        }
        const f32 fW = 54.0f * scale;
        hud_.AddRect(pad, h - lineH * 1.3f - pad, fW, lineH * 1.2f, bgDark);
        char fpsBuf[24];
        std::snprintf(fpsBuf, sizeof(fpsBuf), "FPS %.0f", st.fps);
        hud_.AddText(pad + 5.0f * scale, h - lineH * 1.05f - pad, scale * 0.78f, green, fpsBuf);
    } else {
        // 1. Top-Left Mini-Radar showing player heading, relays, drones & nearby crystals
        const f32 radSize = 68.0f * scale;
        const f32 rx = pad;
        const f32 ry = pad;
        const f32 rcx = rx + radSize * 0.5f;
        const f32 rcy = ry + radSize * 0.5f;
        hud_.AddRect(rx, ry, radSize, radSize, bgDark);
        hud_.AddRect(rx, ry, radSize, 2.0f, cyan);
        hud_.AddRect(rcx - 0.8f, ry + 4.0f, 1.6f, radSize - 8.0f, {0.3f, 0.5f, 0.65f, 0.30f});
        hud_.AddRect(rx + 4.0f, rcy - 0.8f, radSize - 8.0f, 1.6f, {0.3f, 0.5f, 0.65f, 0.30f});

        const f32 mapScale = (radSize * 0.44f) / 170.0f;
        const f32 cy = std::cos(-rover.YawRad());
        const f32 sy = std::sin(-rover.YawRad());
        auto projectBlip = [&](const Vec3& wp, f32 size, const Vec4& col) {
            const f32 dx = wp.x - rover.Position().x;
            const f32 dz = wp.z - rover.Position().z;
            // Rotate into player-forward-up radar coordinates
            const f32 lx = dx * cy - dz * sy;
            const f32 lz = dx * sy + dz * cy;
            const f32 px = rcx + Clamp(-lx * mapScale, -radSize * 0.45f, radSize * 0.45f);
            const f32 py = rcy + Clamp(-lz * mapScale, -radSize * 0.45f, radSize * 0.45f);
            hud_.AddRect(px - size * 0.5f, py - size * 0.5f, size, size, col);
        };

        for (const auto& c : world.Crystals()) {
            if (!c.collected) projectBlip(c.position, 2.6f * scale * 0.55f, amber);
        }
        for (const auto& d : game_.Traffic().Drones()) {
            projectBlip(d.position, 3.2f * scale * 0.6f, {1.0f, 0.38f, 0.20f, 1.0f});
        }
        for (const auto& rel : world.Relays()) {
            projectBlip(rel.position, 5.2f * scale * 0.65f, rel.activated ? green : cyan);
        }
        // Player center marker
        hud_.AddRect(rcx - 3.2f * scale * 0.5f, rcy - 3.2f * scale * 0.5f, 3.2f * scale, 3.2f * scale, white);

        // Compact FPS & quality tag under radar
        char fpsLine[32];
        std::snprintf(fpsLine, sizeof(fpsLine), "%.0f FPS | %s", st.fps, QualityPresetName(quality_.preset));
        hud_.AddText(rx + 2.0f, ry + radSize + 4.0f, scale * 0.72f, st.fps >= 45 ? green : amber, fpsLine);

        // 2. Top-Center Objective Strip (Relays, Crystals, Timer, Score)
        const f32 objW = 248.0f * scale;
        const f32 objX = std::max(rx + radSize + pad, (w - objW) * 0.5f - 28.0f * scale);
        const f32 objY = pad;
        hud_.AddRect(objX, objY, objW, lineH * 1.45f, bgDark);
        hud_.AddRect(objX, objY, objW, 2.0f, lit == 12 ? green : amber);
        const int mins = static_cast<int>(game_.RunTimeSec()) / 60;
        const int secs = static_cast<int>(game_.RunTimeSec()) % 60;
        char objBuf[96];
        std::snprintf(objBuf, sizeof(objBuf), "REL %u/12  CRY %u/36  %02d:%02d  %uPT",
                      lit, crys, mins, secs, game_.Score());
        hud_.AddText(objX + 8.0f * scale, objY + 3.2f * scale, scale * 0.80f, white, objBuf);

        // Event notification banner (e.g. "MESA ARCH IGNITED (4/12)")
        if (game_.BannerTimer() > 0.0f) {
            const f32 bw = 236.0f * scale;
            const f32 bx = (w - bw) * 0.5f;
            const f32 by = objY + lineH * 1.85f;
            hud_.AddRect(bx, by, bw, lineH * 1.35f, {0.04f, 0.14f, 0.22f, 0.84f});
            hud_.AddText(bx + 10.0f * scale, by + 2.8f * scale, scale * 0.82f, green, game_.BannerText());
        }

        // 3. Bottom-Center Speedometer + Boost Meter + State Flags
        const f32 sw = 126.0f * scale;
        const f32 sh = lineH * 2.8f;
        const f32 sx = (w - sw) * 0.5f;
        const f32 syPos = h - sh - pad;
        hud_.AddRect(sx, syPos, sw, sh, bgDark);
        char spdBuf[32];
        std::snprintf(spdBuf, sizeof(spdBuf), "%3.0f KM/H", rover.SpeedKmh());
        hud_.AddText(sx + 10.0f * scale, syPos + 3.5f * scale, scale * 1.15f,
                     rover.IsBoosting() ? cyan : white, spdBuf);

        const char* status = rover.IsAirborne() ? "AIR!"
                             : (rover.InWater() ? "WATER"
                             : (rover.IsBoosting() ? "BOOST"
                             : (rover.DriftSlip() > 0.30f ? "DRIFT" : CameraModeName(game_.ActiveCameraMode()))));
        hud_.AddText(sx + 12.0f * scale, syPos + 15.2f * scale, scale * 0.72f,
                     rover.IsAirborne() || rover.IsBoosting() ? amber : dim, status);

        // Boost charge progress bar
        const f32 barX = sx + 8.0f * scale;
        const f32 barY = syPos + sh - 7.5f * scale;
        const f32 barW = sw - 16.0f * scale;
        const f32 barH = 4.2f * scale;
        hud_.AddRect(barX, barY, barW, barH, {0.14f, 0.20f, 0.28f, 0.85f});
        hud_.AddRect(barX, barY, barW * (rover.BoostCharge() / 100.0f), barH,
                     rover.IsBoosting() ? white : cyan);

        // Victory overlay card when 12/12 relays are lit
        if (game_.Phase() == GamePhase::Victory) {
            const f32 vw = 230.0f * scale;
            const f32 vh = lineH * 3.8f;
            const f32 vx = (w - vw) * 0.5f;
            const f32 vy = h * 0.22f;
            hud_.AddRect(vx, vy, vw, vh, {0.03f, 0.14f, 0.10f, 0.88f});
            hud_.AddRect(vx, vy, vw, 3.0f, green);
            hud_.AddText(vx + 22.0f * scale, vy + 6.0f * scale, scale * 1.15f, green, "GRID RESTORED!");
            char vStat[64];
            std::snprintf(vStat, sizeof(vStat), "TIME %02d:%02d  SCORE %u", mins, secs, game_.Score());
            hud_.AddText(vx + 20.0f * scale, vy + 20.0f * scale, scale * 0.82f, white, vStat);
            hud_.AddText(vx + 20.0f * scale, vy + 30.0f * scale, scale * 0.72f, amber, "TAP RST TO PLAY AGAIN");
        }
    }

    // 4. Optional detailed NOVA Engine Profiler panel (toggled by DBG button)
    if (game_.ShowDebugHud()) {
        const auto& caps = ctx_.Capabilities();
        const f32 dx = pad;
        const f32 dy = (game_.Phase() == GamePhase::Title) ? pad : pad + 84.0f * scale;
        const f32 dw = 216.0f * scale;
        const f32 dh = lineH * 5.2f;
        hud_.AddRect(dx, dy, dw, dh, {0.02f, 0.04f, 0.08f, 0.82f});
        char ln[96];
        f32 ly = dy + 4.0f * scale;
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
    if (count > 0) {
        hudVertexBuffers_[frameIdx].WriteHost(verts.data(), sizeof(HudVertex) * count);
    }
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

    Vec3 camEye, camTarget;
    f32 camFovDeg = 58.0f;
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

    VkClearValue clears[2]{};
    clears[0].color = {{0.08f, 0.14f, 0.24f, 1.0f}};
    clears[1].depthStencil = {1.0f, 0};

    VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rbi.renderPass = swapchain_.RenderPass();
    rbi.framebuffer = swapchain_.Framebuffer(imageIndex);
    rbi.renderArea = {{0, 0}, swapchain_.Extent()};
    rbi.clearValueCount = 2;
    rbi.pClearValues = clears;
    vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport vp{0, 0, static_cast<f32>(swapchain_.Extent().width),
                  static_cast<f32>(swapchain_.Extent().height), 0.0f, 1.0f};
    vkCmdSetViewport(cmd, 0, 1, &vp);
    VkRect2D sc{{0, 0}, swapchain_.Extent()};
    vkCmdSetScissor(cmd, 0, 1, &sc);

    // Pass 1: Dynamic Atmospheric Sky Dome
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, skyPipeline_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, skyPipelineLayout_, 0, 1,
                            &globalDescSets_[frameIndex_], 0, nullptr);
    vkCmdDraw(cmd, 3, 1, 0, 0);

    // Pass 2: Frustum-culled Open-World PBR Pass
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pbrPipeline_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pbrPipelineLayout_, 0, 1,
                            &globalDescSets_[frameIndex_], 0, nullptr);

    const Frustum frustum = Frustum::FromViewProjVulkan(viewProjCull_);
    const auto& world = game_.World();
    const auto& props = world.Props();
    const auto& chunks = world.Chunks();
    const f32 drawDistSq = quality_.drawDistance * quality_.drawDistance;
    const f32 timeSec = game_.WorldTimeSec();
    u32 drawCalls = 1;
    u32 culledObjects = 0;
    u64 triangleCount = 1;

    // 2a. Partitioned 4x4 terrain chunks + assigned props
    for (u32 ci = 0; ci < OpenWorld::kChunkCount; ++ci) {
        const auto& chunk = chunks[ci];
        if (!frustum.IntersectsAABB(chunk.bounds)) {
            culledObjects += 1 + static_cast<u32>(chunk.propIndices.size());
            continue;
        }
        DrawMeshObject(cmd, chunkMeshIds_[ci], Mat4::Identity(), {1, 1, 1, 1},
                       0.02f, 0.90f, 0.0f, 0.0f, drawCalls, triangleCount);

        for (u32 pidx : chunk.propIndices) {
            const auto& p = props[pidx];
            if (p.minQualityTier > quality_.maxQualityTier) { ++culledObjects; continue; }
            const Vec3 d = p.position - camEye;
            if (d.x * d.x + d.z * d.z > drawDistSq) { ++culledObjects; continue; }

            u32 meshId = boxMeshId_;
            f32 facade = 0.0f;
            f32 emissive = 0.0f;
            switch (p.kind) {
                case PropKind::Building:   meshId = boxMeshId_; facade = 1.0f; break;
                case PropKind::PineTree:   meshId = pineMeshId_; break;
                case PropKind::Rock:       meshId = rockMeshId_; break;
                case PropKind::Obelisk:    meshId = boxMeshId_; break;
                case PropKind::StreetLamp: meshId = boxMeshId_; break;
                case PropKind::SolarArch:  meshId = relayArchMeshId_; emissive = 0.12f; break;
            }
            const Mat4 model = Mat4::Translation(p.position) * Mat4::RotationY(p.yawRad) * Mat4::Scale(p.scale);
            DrawMeshObject(cmd, meshId, model, p.color, p.metallic, p.roughness, emissive, facade, drawCalls, triangleCount);

            // Subtle glowing lamp bulb at top of streetlamp
            if (p.kind == PropKind::StreetLamp && quality_.maxQualityTier >= 1) {
                const Mat4 bulb = Mat4::Translation(p.position + Vec3(0, 2.95f, 0)) * Mat4::Scale({0.55f, 0.25f, 0.55f});
                DrawMeshObject(cmd, boxMeshId_, bulb, {1.0f, 0.88f, 0.55f, 1.0f}, 0.1f, 0.2f, 1.2f, 0.0f, drawCalls, triangleCount);
            }
        }
    }

    // 2b. Stunt Jump Ramps & Speed Boost Pads
    for (const auto& ramp : world.Ramps()) {
        const Mat4 model = Mat4::Translation({ramp.center.x, ramp.baseY, ramp.center.z}) * Mat4::RotationY(ramp.yawRad);
        DrawMeshObject(cmd, rampMeshId_, model, {1, 1, 1, 1}, 0.45f, 0.55f, 0.0f, 0.0f, drawCalls, triangleCount);
    }
    for (const auto& pad : world.BoostPads()) {
        const f32 pulse = 0.7f + 0.5f * std::sin(timeSec * 5.0f);
        const Mat4 model = Mat4::Translation(pad.position) * Mat4::RotationY(pad.yawRad) * Mat4::Scale({4.4f, 0.14f, 6.2f});
        DrawMeshObject(cmd, boxMeshId_, model, {0.10f, 0.86f, 1.0f, 1.0f}, 0.2f, 0.2f, pulse, 0.0f, drawCalls, triangleCount);
    }

    // 2c. 12 Ancient Solar Relays (arch + sky-high beacon beam!)
    for (const auto& relay : world.Relays()) {
        const Vec4 beamCol = relay.activated ? Vec4{0.18f, 0.98f, 0.52f, 1.0f} : Vec4{0.18f, 0.82f, 1.0f, 1.0f};
        const f32 pulse = 0.95f + 0.45f * std::sin(timeSec * 3.2f + relay.pulsePhase);
        const Mat4 archM = Mat4::Translation(relay.position) * Mat4::Scale({1.1f, 1.1f, 1.1f});
        DrawMeshObject(cmd, relayArchMeshId_, archM, {0.82f, 0.90f, 0.98f, 1.0f}, 0.65f, 0.28f,
                       relay.activated ? 0.35f : 0.05f, 0.0f, drawCalls, triangleCount);
        // Soaring light pillar visible across the entire island!
        const f32 beamH = relay.activated ? 46.0f : 62.0f;
        const f32 beamW = relay.activated ? 1.1f : 0.75f;
        const Mat4 beamM = Mat4::Translation(relay.position + Vec3(0, beamH * 0.5f, 0)) *
                           Mat4::Scale({beamW, beamH, beamW});
        DrawMeshObject(cmd, cylinderMeshId_, beamM, beamCol, 0.0f, 0.2f, pulse * 1.15f, 0.0f, drawCalls, triangleCount);
        // Rotating energy core floating inside the arch
        const Mat4 coreM = Mat4::Translation(relay.position + Vec3(0, 4.6f + std::sin(timeSec * 2.5f + relay.pulsePhase) * 0.45f, 0)) *
                           Mat4::RotationY(timeSec * 1.8f + relay.pulsePhase) * Mat4::Scale({1.35f, 1.35f, 1.35f});
        DrawMeshObject(cmd, crystalMeshId_, coreM, beamCol, 0.6f, 0.15f, 1.4f, 0.0f, drawCalls, triangleCount);
    }

    // 2d. 36 Collectible Solar Crystals
    for (const auto& c : world.Crystals()) {
        if (c.collected) continue;
        const Vec3 d = c.position - camEye;
        if (d.x * d.x + d.z * d.z > drawDistSq) { ++culledObjects; continue; }
        const f32 bob = std::sin(timeSec * 3.0f + c.phase) * 0.35f;
        const Mat4 cm = Mat4::Translation(c.position + Vec3(0, bob, 0)) *
                        Mat4::RotationY(timeSec * 2.2f + c.phase) * Mat4::Scale({0.95f, 0.95f, 0.95f});
        DrawMeshObject(cmd, crystalMeshId_, cm, {1.0f, 0.82f, 0.20f, 1.0f}, 0.85f, 0.15f, 0.95f, 0.0f, drawCalls, triangleCount);
    }

    // 2e. Player Helios MK-IV Rover (chassis + 4 animated wheels + headlights + taillights + boost exhaust)
    {
        const auto& rover = game_.Rover();
        const Mat4 chassis = rover.ChassisMatrix();
        DrawMeshObject(cmd, roverMeshId_, chassis, {1, 1, 1, 1}, 0.45f, 0.32f, 0.0f, 0.0f, drawCalls, triangleCount);

        const Vec3 wheelOffsets[4] = {
            {-1.18f, -0.34f,  1.32f}, // FL
            { 1.18f, -0.34f,  1.32f}, // FR
            {-1.18f, -0.34f, -1.32f}, // RL
            { 1.18f, -0.34f, -1.32f}, // RR
        };
        for (int wi = 0; wi < 4; ++wi) {
            const f32 steer = (wi < 2) ? rover.SteerAngleRad() : 0.0f;
            const Mat4 wm = chassis * Mat4::Translation(wheelOffsets[wi]) *
                            Mat4::RotationY(steer) * Mat4::RotationX(rover.WheelSpinRad());
            DrawMeshObject(cmd, wheelMeshId_, wm, {1, 1, 1, 1}, 0.25f, 0.72f, 0.0f, 0.0f, drawCalls, triangleCount);
        }

        // Headlights
        const f32 hl = game_.Weather().State().headlightFactor * 1.8f;
        for (f32 side : {-0.68f, 0.68f}) {
            DrawMeshObject(cmd, boxMeshId_, chassis * Mat4::Translation({side, 0.46f, 2.15f}) * Mat4::Scale({0.42f, 0.18f, 0.10f}),
                           {0.96f, 0.96f, 0.84f, 1.0f}, 0.1f, 0.2f, hl, 0.0f, drawCalls, triangleCount);
        }
        // Brake lights
        const f32 brk = rover.IsBraking() ? 2.4f : 0.45f;
        for (f32 side : {-0.72f, 0.72f}) {
            DrawMeshObject(cmd, boxMeshId_, chassis * Mat4::Translation({side, 0.56f, -1.84f}) * Mat4::Scale({0.44f, 0.16f, 0.10f}),
                           {1.0f, 0.16f, 0.10f, 1.0f}, 0.1f, 0.2f, brk, 0.0f, drawCalls, triangleCount);
        }
        // Twin turbo thruster flames while boosting
        if (rover.IsBoosting()) {
            const f32 flameLen = 1.1f + 0.5f * std::sin(timeSec * 42.0f);
            for (f32 side : {-0.44f, 0.44f}) {
                DrawMeshObject(cmd, boxMeshId_,
                               chassis * Mat4::Translation({side, 0.28f, -2.15f - flameLen * 0.4f}) *
                               Mat4::Scale({0.28f, 0.24f, flameLen}),
                               {0.18f, 0.90f, 1.0f, 1.0f}, 0.0f, 0.2f, 2.6f, 0.0f, drawCalls, triangleCount);
            }
        }
    }

    // 2f. Autonomous Traffic Drones on the 92m Ring Highway
    for (const auto& d : game_.Traffic().Drones()) {
        const Mat4 dm = Mat4::Translation(d.position) * Mat4::RotationY(d.yawRad) *
                        Mat4::RotationX(d.pitchRad) * Mat4::Scale({0.82f, 0.78f, 0.85f});
        DrawMeshObject(cmd, roverMeshId_, dm, d.color, 0.55f, 0.28f, 0.08f, 0.0f, drawCalls, triangleCount);
        DrawMeshObject(cmd, boxMeshId_, dm * Mat4::Translation({0, 1.48f, 0}) * Mat4::Scale({0.9f, 0.20f, 0.35f}),
                       d.yielding ? Vec4{1.0f, 0.22f, 0.18f, 1.0f} : Vec4{0.25f, 0.92f, 1.0f, 1.0f},
                       0.1f, 0.2f, 1.5f, 0.0f, drawCalls, triangleCount);
    }

    // 2g. Soaring Sky-Gliders overhead
    for (const auto& g : game_.Traffic().Gliders()) {
        const Mat4 gm = Mat4::Translation(g.position) * Mat4::RotationY(g.yawRad) *
                        Mat4::RotationX(std::sin(timeSec * 1.5f) * 0.06f);
        DrawMeshObject(cmd, gliderMeshId_, gm, {1, 1, 1, 1}, 0.3f, 0.4f, 0.05f, 0.0f, drawCalls, triangleCount);
    }

    // 2h. Sparks, Dust & Burst Particles
    for (const auto& pt : game_.Particles()) {
        const f32 s = pt.size * Clamp(pt.life / pt.maxLife, 0.15f, 1.0f);
        const Mat4 pm = Mat4::Translation(pt.position) * Mat4::Scale({s, s, s});
        DrawMeshObject(cmd, boxMeshId_, pm, pt.color, 0.0f, 0.5f, 1.1f, 0.0f, drawCalls, triangleCount);
    }

    // 2i. 3D Rain Streaks around rover during STORM weather
    const f32 rain = game_.Weather().State().rainIntensity;
    if (rain > 0.15f) {
        const u32 dropCount = quality_.maxQualityTier >= 2 ? 42 : 24;
        const Vec3 base = game_.Rover().Position();
        for (u32 ri = 0; ri < dropCount; ++ri) {
            const f32 seed = static_cast<f32>(ri) * 1.6180339f;
            const f32 rx = base.x + std::sin(seed * 23.1f) * 26.0f;
            const f32 rz = base.z + std::cos(seed * 17.7f) * 26.0f;
            const f32 ry = base.y + 18.0f - std::fmod(timeSec * 36.0f + seed * 19.0f, 22.0f);
            const Mat4 rm = Mat4::Translation({rx, ry, rz}) * Mat4::Scale({0.05f, 1.65f, 0.05f});
            DrawMeshObject(cmd, boxMeshId_, rm, {0.72f, 0.84f, 0.96f, 1.0f}, 0.0f, 0.2f, 0.85f * rain, 0.0f,
                           drawCalls, triangleCount);
        }
    }

    // Pass 3: Animated Translucent Ocean & Cove Water Plane
    {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, waterPipeline_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, waterPipelineLayout_, 0, 1,
                                &globalDescSets_[frameIndex_], 0, nullptr);
        const GpuMesh& wm = meshes_[waterMeshId_];
        VkBuffer vb = wm.vertexBuffer.Handle();
        VkDeviceSize off = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &vb, &off);
        vkCmdBindIndexBuffer(cmd, wm.indexBuffer.Handle(), 0, VK_INDEX_TYPE_UINT32);
        ObjectPushConstants pc{Mat4::Identity(), {0.1f, 0.45f, 0.6f, 0.85f}, {0.0f, 0.1f, 0.0f, 0.0f}};
        vkCmdPushConstants(cmd, waterPipelineLayout_,
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                           0, sizeof(ObjectPushConstants), &pc);
        vkCmdDrawIndexed(cmd, wm.indexCount, 1, 0, 0, 0);
        ++drawCalls;
        triangleCount += wm.indexCount / 3;
    }

    // Pass 4: Crisp Vulkan Game HUD (Radar, Speedometer, Objective, Boost, Title/Victory, Debug Telemetry)
    const u32 hudVertCount = static_cast<u32>(std::min<std::size_t>(hud_.Vertices().size(), kMaxHudVertices));
    if (hudVertCount > 0) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, hudPipeline_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, hudPipelineLayout_, 0, 1,
                                &hudDescSets_[frameIndex_], 0, nullptr);
        const Mat4 baseOrtho = Mat4::OrthoVulkan(
            0.0f, static_cast<f32>(swapchain_.LogicalWidth()),
            static_cast<f32>(swapchain_.LogicalHeight()), 0.0f, -1.0f, 1.0f);
        const f32 preRot = swapchain_.PreRotationRadians();
        const Mat4 ortho = std::fabs(preRot) > 1e-4f ? (Mat4::PreRotateZ(preRot) * baseOrtho) : baseOrtho;
        vkCmdPushConstants(cmd, hudPipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), &ortho);
        VkBuffer hvb = hudVertexBuffers_[frameIndex_].Handle();
        VkDeviceSize hOff = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &hvb, &hOff);
        vkCmdDraw(cmd, hudVertCount, 1, 0, 0);
        ++drawCalls;
        triangleCount += hudVertCount / 3;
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
    if (presRes == VK_ERROR_OUT_OF_DATE_KHR || presRes == VK_SUBOPTIMAL_KHR) {
        swapchainDirty_ = true;
    }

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

void Renderer::CycleQualityPreset() {
    SetQualityPreset(static_cast<QualityPreset>((static_cast<int>(quality_.preset) + 1) % 4));
}

void Renderer::SetTargetFps(u32 fps) {
    profiler_.SetTargetFps(fps);
}

void Renderer::CycleTargetFps() {
    constexpr u32 kTiers[] = {30, 45, 60, 90, 120};
    const u32 cur = profiler_.TargetFps();
    u32 next = 60;
    for (std::size_t i = 0; i < std::size(kTiers); ++i) {
        if (kTiers[i] == cur) { next = kTiers[(i + 1) % std::size(kTiers)]; break; }
    }
    SetTargetFps(next);
}

} // namespace nova
