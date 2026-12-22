#pragma once

#include "Core/Memory.h"
#include "Game/SolarisGame.h"
#include "Graphics/Mesh.h"
#include "Graphics/QualityPresets.h"
#include "Platform/DeviceInfo.h"
#include "Platform/Input.h"
#include "Profiling/Profiler.h"
#include "Renderer/HudOverlay.h"
#include "Vulkan/VulkanBuffer.h"
#include "Vulkan/VulkanContext.h"
#include "Vulkan/VulkanPipeline.h"
#include "Vulkan/VulkanSwapchain.h"
#include "Vulkan/VulkanTexture.h"

#include <android/asset_manager.h>
#include <android/native_window.h>
#include <array>
#include <atomic>
#include <string>
#include <vector>

namespace nova {

struct GpuMesh {
    VulkanBuffer vertexBuffer;
    VulkanBuffer indexBuffer;
    u32 indexCount = 0;
    AABB localBounds{};
};

class Renderer {
public:
    static constexpr u32 kMaxFramesInFlight = 2;

    Renderer() = default;
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    Result Initialize(ANativeWindow* window, AAssetManager* assets, bool enableValidation);
    Result OnWindowCreated(ANativeWindow* window);
    void OnWindowDestroyed();
    void OnLowMemory(i32 trimLevel);
    void Shutdown();

    void RenderFrame(InputManager& input, const TouchDriveControls& touch, const DeviceInfo& deviceInfo, f32 dt);

    // Real runtime controls callable from Android JNI / UI
    void SetQualityPreset(QualityPreset preset);
    [[nodiscard]] QualityPreset GetQualityPreset() const noexcept { return quality_.preset; }
    void CycleQualityPreset();
    void SetTargetFps(u32 fps);
    void CycleTargetFps();
    void SetStoragePath(const std::string& path);

    void StartGame() { game_.StartGame(); }
    void RestartRun() { game_.RestartRun(); }
    void CycleCameraMode() { game_.CycleCameraMode(); }
    void CycleWeather() { game_.CycleWeather(); }
    void ToggleMute() { game_.ToggleMute(); }
    void ToggleDebugHud() { game_.ToggleDebugHud(); }
    void SetPaused(bool paused) noexcept;

    [[nodiscard]] bool IsReady() const noexcept { return initialized_ && hasSurface_ && !paused_; }
    [[nodiscard]] bool IsInitialized() const noexcept { return initialized_; }
    [[nodiscard]] bool HasSurface() const noexcept { return hasSurface_; }
    [[nodiscard]] const FrameStats& Stats() const noexcept { return profiler_.Stats(); }
    [[nodiscard]] const GpuCapabilities& Capabilities() const noexcept { return ctx_.Capabilities(); }
    [[nodiscard]] const SolarisGame& Game() const noexcept { return game_; }

private:
    Result CreateDescriptorLayouts();
    Result CreateShadowResources();
    void DestroyShadowResources();
    Result CreatePipelines();
    Result CreateFrameResources();
    Result UploadSceneMeshes();
    Result RecreateSwapchainAndPipelines();
    void DestroySwapchainDependent();
    void DestroyPipelines();
    Result UploadMesh(const MeshData& data, u32& outMeshId);

    void UpdateUniforms(u32 frameIdx, const Vec3& camEye, const Vec3& camTarget, f32 fovDeg);
    void DrawMeshObject(VkCommandBuffer cmd, VkPipelineLayout layout, u32 meshId, const Mat4& model, const Vec4& color,
                        f32 metallic, f32 roughness, f32 emissive, f32 facadeGrid,
                        u32& drawCalls, u64& triangles);
    void RecordShadowPass(VkCommandBuffer cmd, u32 frameIdx);
    void BuildGameHud(u32 frameIdx, const DeviceInfo& deviceInfo, u32 activePointers);

    VulkanContext ctx_;
    VulkanSwapchain swapchain_;
    AAssetManager* assets_ = nullptr;

    VkDescriptorSetLayout globalSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout hudSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;

    static constexpr u32 kShadowMapSize = 2048;
    VkImage shadowImage_ = VK_NULL_HANDLE;
    VkDeviceMemory shadowMemory_ = VK_NULL_HANDLE;
    VkImageView shadowView_ = VK_NULL_HANDLE;
    VkSampler shadowSampler_ = VK_NULL_HANDLE;
    VkRenderPass shadowRenderPass_ = VK_NULL_HANDLE;
    VkFramebuffer shadowFramebuffer_ = VK_NULL_HANDLE;
    VkFormat shadowFormat_ = VK_FORMAT_D32_SFLOAT;
    u64 shadowAllocBytes_ = 0;

    VkPipelineLayout shadowPipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline shadowPipeline_ = VK_NULL_HANDLE;

    VkPipelineLayout skyPipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline skyPipeline_ = VK_NULL_HANDLE;

    VkPipelineLayout pbrPipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline pbrPipeline_ = VK_NULL_HANDLE;

    VkPipelineLayout terrainPipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline terrainPipeline_ = VK_NULL_HANDLE;

    VkPipelineLayout waterPipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline waterPipeline_ = VK_NULL_HANDLE;

    VkPipelineLayout hudPipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline hudPipeline_ = VK_NULL_HANDLE;

    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    std::array<VkCommandBuffer, kMaxFramesInFlight> commandBuffers_{};
    std::array<VkSemaphore, kMaxFramesInFlight> imageAvailable_{};
    std::array<VkSemaphore, kMaxFramesInFlight> renderFinished_{};
    std::array<VkFence, kMaxFramesInFlight> inFlightFences_{};
    std::array<VulkanBuffer, kMaxFramesInFlight> globalUboBuffers_{};
    std::array<VkDescriptorSet, kMaxFramesInFlight> globalDescSets_{};
    std::array<VulkanBuffer, kMaxFramesInFlight> hudVertexBuffers_{};
    std::array<VkDescriptorSet, kMaxFramesInFlight> hudDescSets_{};

    static constexpr VkDeviceSize kMaxHudVertices = 16384;

    std::vector<GpuMesh> meshes_;
    std::array<u32, OpenWorld::kChunkCount> chunkMeshIds_{};
    u32 waterMeshId_ = 0;
    u32 boxMeshId_ = 0;
    u32 sphereMeshId_ = 0;
    u32 cylinderMeshId_ = 0;
    u32 roverMeshId_ = 0;
    u32 wheelMeshId_ = 0;
    u32 pineMeshId_ = 0;
    u32 rockMeshId_ = 0;
    u32 relayArchMeshId_ = 0;
    u32 skyscraperMeshId_ = 0;
    u32 obeliskMeshId_ = 0;
    u32 crystalMeshId_ = 0;
    u32 rampMeshId_ = 0;
    u32 gliderMeshId_ = 0;

    VulkanTexture fontAtlasTexture_;
    HudOverlay hud_;
    SolarisGame game_;
    Profiler profiler_;
    QualitySettings quality_{};

    Mat4 view_ = Mat4::Identity();
    Mat4 proj_ = Mat4::Identity();
    Mat4 viewProj_ = Mat4::Identity();
    Mat4 viewProjCull_ = Mat4::Identity();
    Mat4 lightViewProj_ = Mat4::Identity();

    u32 frameIndex_ = 0;
    u32 windowWidth_ = 1280;
    u32 windowHeight_ = 720;
    bool initialized_ = false;
    bool hasSurface_ = false;
    bool paused_ = false;
    bool swapchainDirty_ = false;
    std::atomic<bool> pendingLowMemTrim_{false};
};

} // namespace nova
