#pragma once

#include "Vulkan/VulkanContext.h"
#include <android/asset_manager.h>
#include <vector>

namespace nova {

struct PipelineConfig {
    VkRenderPass renderPass = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    std::vector<VkVertexInputBindingDescription> bindings;
    std::vector<VkVertexInputAttributeDescription> attributes;
    VkCullModeFlags cullMode = VK_CULL_MODE_BACK_BIT;
    VkFrontFace frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    bool depthTest = true;
    bool depthWrite = true;
    bool alphaBlend = false;
};

class VulkanPipeline {
public:
    static std::vector<u8> LoadAssetBinary(AAssetManager* assets, const char* path);
    static VkShaderModule CreateShaderModule(VkDevice device, const std::vector<u8>& spirv);

    static Result CreateGraphicsPipeline(VkDevice device,
                                         VkShaderModule vertModule,
                                         VkShaderModule fragModule,
                                         const PipelineConfig& config,
                                         VkPipeline& outPipeline);
};

} // namespace nova
