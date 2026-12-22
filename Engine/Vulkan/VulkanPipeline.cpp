#include "Vulkan/VulkanPipeline.h"
#include "Core/Log.h"

namespace nova {

std::vector<u8> VulkanPipeline::LoadAssetBinary(AAssetManager* assets, const char* path) {
    if (!assets || !path) return {};
    AAsset* asset = AAssetManager_open(assets, path, AASSET_MODE_BUFFER);
    if (!asset) {
        NOVA_LOGE("NOVA_VK", "Failed to open asset: %s", path);
        return {};
    }
    const off_t length = AAsset_getLength(asset);
    std::vector<u8> data(static_cast<std::size_t>(length));
    const int readBytes = AAsset_read(asset, data.data(), static_cast<std::size_t>(length));
    AAsset_close(asset);
    if (readBytes != length) {
        NOVA_LOGE("NOVA_VK", "Short read for asset %s (%d/%ld)", path, readBytes, static_cast<long>(length));
        return {};
    }
    return data;
}

VkShaderModule VulkanPipeline::CreateShaderModule(VkDevice device, const std::vector<u8>& spirv) {
    if (!device || spirv.empty() || (spirv.size() % 4) != 0) return VK_NULL_HANDLE;
    VkShaderModuleCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    ci.codeSize = spirv.size();
    ci.pCode = reinterpret_cast<const u32*>(spirv.data());
    VkShaderModule mod = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &ci, nullptr, &mod) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return mod;
}

Result VulkanPipeline::CreateGraphicsPipeline(VkDevice device,
                                              VkShaderModule vertModule,
                                              VkShaderModule fragModule,
                                              const PipelineConfig& config,
                                              VkPipeline& outPipeline) {
    VkPipelineShaderStageCreateInfo stages[2]{};
    u32 stageCount = 1;
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertModule;
    stages[0].pName = "main";

    if (fragModule != VK_NULL_HANDLE) {
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fragModule;
        stages[1].pName = "main";
        stageCount = 2;
    }

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = static_cast<u32>(config.bindings.size());
    vertexInput.pVertexBindingDescriptions = config.bindings.empty() ? nullptr : config.bindings.data();
    vertexInput.vertexAttributeDescriptionCount = static_cast<u32>(config.attributes.size());
    vertexInput.pVertexAttributeDescriptions = config.attributes.empty() ? nullptr : config.attributes.data();

    VkPipelineInputAssemblyStateCreateInfo ia{};
    ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo vp{};
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = 1;
    vp.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rs{};
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = config.cullMode;
    rs.frontFace = config.frontFace;
    rs.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms{};
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo ds{};
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = config.depthTest ? VK_TRUE : VK_FALSE;
    ds.depthWriteEnable = config.depthWrite ? VK_TRUE : VK_FALSE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

    VkPipelineColorBlendAttachmentState cbAtt{};
    cbAtt.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                           VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    if (config.alphaBlend) {
        cbAtt.blendEnable = VK_TRUE;
        cbAtt.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        cbAtt.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        cbAtt.colorBlendOp = VK_BLEND_OP_ADD;
        cbAtt.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        cbAtt.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        cbAtt.alphaBlendOp = VK_BLEND_OP_ADD;
    }

    VkPipelineColorBlendStateCreateInfo cb{};
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = (fragModule != VK_NULL_HANDLE) ? 1 : 0;
    cb.pAttachments = (fragModule != VK_NULL_HANDLE) ? &cbAtt : nullptr;

    if (fragModule == VK_NULL_HANDLE) {
        rs.depthBiasEnable = VK_TRUE;
        rs.depthBiasConstantFactor = 1.6f;
        rs.depthBiasSlopeFactor = 1.8f;
    }

    const VkDynamicState dynStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{};
    dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dynStates;

    VkGraphicsPipelineCreateInfo pi{};
    pi.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pi.stageCount = stageCount;
    pi.pStages = stages;
    pi.pVertexInputState = &vertexInput;
    pi.pInputAssemblyState = &ia;
    pi.pViewportState = &vp;
    pi.pRasterizationState = &rs;
    pi.pMultisampleState = &ms;
    pi.pDepthStencilState = &ds;
    pi.pColorBlendState = &cb;
    pi.pDynamicState = &dyn;
    pi.layout = config.layout;
    pi.renderPass = config.renderPass;
    pi.subpass = 0;

    const VkResult res = vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pi, nullptr, &outPipeline);
    if (res != VK_SUCCESS) {
        return Result::Fail(ResultCode::VulkanError,
                            std::string("vkCreateGraphicsPipelines failed: ") + VkResultToString(res));
    }
    return Result::Ok();
}

} // namespace nova
