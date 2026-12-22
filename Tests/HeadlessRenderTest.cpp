#include "Game/SolarisGame.h"
#include "Graphics/Mesh.h"
#include "Renderer/HudOverlay.h"
#include "Terrain/WorldTerrain.h"
#include "Vulkan/VulkanTypes.h"

#include <vulkan/vulkan.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace nova;

namespace {

constexpr uint32_t kW = 1280;
constexpr uint32_t kH = 720;
constexpr uint32_t kShadowSz = 2048;
int gValidationErrors = 0;
int gValidationWarnings = 0;

VKAPI_ATTR VkBool32 VKAPI_CALL DebugCb(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                       VkDebugUtilsMessageTypeFlagsEXT,
                                       const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
    if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) { ++gValidationErrors; std::cerr << "[VK ERROR] " << data->pMessage << "\n"; }
    else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) { ++gValidationWarnings; std::cerr << "[VK WARN] " << data->pMessage << "\n"; }
    return VK_FALSE;
}
#define VK_MUST(expr) do { VkResult _r = (expr); if (_r != VK_SUCCESS) { std::cerr << "FAIL line " << __LINE__ << ": " #expr " -> " << _r << "\n"; std::exit(1); } } while (0)

std::vector<uint8_t> ReadBin(const std::string& p) {
    std::ifstream in(p, std::ios::binary | std::ios::ate);
    if (!in) { std::cerr << "Cannot open " << p << "\n"; std::exit(1); }
    auto sz = in.tellg(); std::vector<uint8_t> b((size_t)sz); in.seekg(0); in.read((char*)b.data(), sz); return b;
}
void WritePPM(const std::string& path, const uint8_t* rgba, uint32_t w, uint32_t h) {
    std::ofstream out(path, std::ios::binary); out << "P6\n" << w << " " << h << "\n255\n";
    std::vector<uint8_t> rgb(w * h * 3);
    for (uint32_t i = 0; i < w * h; ++i) { rgb[i*3] = rgba[i*4]; rgb[i*3+1] = rgba[i*4+1]; rgb[i*3+2] = rgba[i*4+2]; }
    out.write((const char*)rgb.data(), rgb.size());
}
struct Buf { VkBuffer buf=VK_NULL_HANDLE; VkDeviceMemory mem=VK_NULL_HANDLE; void* mapped=nullptr; };
struct MeshGpu { Buf vb, ib; uint32_t indexCount=0; };

uint32_t FindMem(VkPhysicalDevice phys, uint32_t filter, VkMemoryPropertyFlags props) {
    VkPhysicalDeviceMemoryProperties mp{}; vkGetPhysicalDeviceMemoryProperties(phys, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) if ((filter & (1u << i)) && (mp.memoryTypes[i].propertyFlags & props) == props) return i;
    return 0;
}
Buf MakeBuf(VkDevice dev, VkPhysicalDevice phys, VkDeviceSize sz, VkBufferUsageFlags u, const void* init=nullptr) {
    Buf b; VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, sz, u, VK_SHARING_MODE_EXCLUSIVE};
    VK_MUST(vkCreateBuffer(dev, &bi, nullptr, &b.buf));
    VkMemoryRequirements r{}; vkGetBufferMemoryRequirements(dev, b.buf, &r);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, FindMem(phys, r.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    VK_MUST(vkAllocateMemory(dev, &ai, nullptr, &b.mem));
    VK_MUST(vkBindBufferMemory(dev, b.buf, b.mem, 0));
    VK_MUST(vkMapMemory(dev, b.mem, 0, sz, 0, &b.mapped));
    if (init) std::memcpy(b.mapped, init, sz);
    return b;
}
VkShaderModule LoadMod(VkDevice dev, const std::string& p) {
    auto spv = ReadBin(p);
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, spv.size(), (const uint32_t*)spv.data()};
    VkShaderModule m; VK_MUST(vkCreateShaderModule(dev, &ci, nullptr, &m)); return m;
}
VkPipeline BuildPipe(VkDevice dev, VkRenderPass rp, VkPipelineLayout layout, const std::string& vs, const std::string& fs,
                     const std::vector<VkVertexInputBindingDescription>& binds,
                     const std::vector<VkVertexInputAttributeDescription>& attrs,
                     VkCullModeFlags cull, bool depthTest, bool depthWrite, bool blend) {
    VkShaderModule vm = LoadMod(dev, vs);
    VkShaderModule fm = fs.empty() ? VK_NULL_HANDLE : LoadMod(dev, fs);
    VkPipelineShaderStageCreateInfo stages[2] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vm, "main"},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fm, "main"},
    };
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0,
        (uint32_t)binds.size(), binds.empty()?nullptr:binds.data(), (uint32_t)attrs.size(), attrs.empty()?nullptr:attrs.data()};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, nullptr, 0, 1, nullptr, 1, nullptr};
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = cull; rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rs.lineWidth = 1.0f;
    if (fm == VK_NULL_HANDLE) { rs.depthBiasEnable = VK_TRUE; rs.depthBiasConstantFactor = 1.6f; rs.depthBiasSlopeFactor = 1.8f; }
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO}; ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = depthTest ? VK_TRUE : VK_FALSE; ds.depthWriteEnable = depthWrite ? VK_TRUE : VK_FALSE; ds.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState cba{}; cba.colorWriteMask = 0xF;
    if (blend) {
        cba.blendEnable = VK_TRUE; cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA; cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        cba.colorBlendOp = VK_BLEND_OP_ADD; cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE; cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; cba.alphaBlendOp = VK_BLEND_OP_ADD;
    }
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, nullptr, 0, VK_FALSE, VK_LOGIC_OP_COPY, fm?1u:0u, fm?&cba:nullptr};
    VkDynamicState dSt[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, 2, dSt};
    VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pi.stageCount = fm ? 2u : 1u; pi.pStages = stages; pi.pVertexInputState = &vi; pi.pInputAssemblyState = &ia;
    pi.pViewportState = &vp; pi.pRasterizationState = &rs; pi.pMultisampleState = &ms;
    pi.pDepthStencilState = &ds; pi.pColorBlendState = &cb; pi.pDynamicState = &dyn; pi.layout = layout; pi.renderPass = rp;
    VkPipeline out; VK_MUST(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &pi, nullptr, &out));
    vkDestroyShaderModule(dev, vm, nullptr); if (fm) vkDestroyShaderModule(dev, fm, nullptr);
    return out;
}

} // namespace

int main() {
    const std::string sd = "AndroidApp/assets/shaders/";
    const char* layers[] = {"VK_LAYER_KHRONOS_validation"};
    const char* exts[] = {VK_EXT_DEBUG_UTILS_EXTENSION_NAME};
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "NOVA Test v2", 1, "NOVA", 1, VK_API_VERSION_1_1};
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, &app, 1, layers, 1, exts};
    VkInstance inst; VK_MUST(vkCreateInstance(&ici, nullptr, &inst));
    auto createDbg = (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(inst, "vkCreateDebugUtilsMessengerEXT");
    VkDebugUtilsMessengerEXT dbg = VK_NULL_HANDLE;
    if (createDbg) {
        VkDebugUtilsMessengerCreateInfoEXT dc{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        dc.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
        dc.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
        dc.pfnUserCallback = DebugCb; createDbg(inst, &dc, nullptr, &dbg);
    }

    uint32_t gc = 0; vkEnumeratePhysicalDevices(inst, &gc, nullptr); std::vector<VkPhysicalDevice> gpus(gc); vkEnumeratePhysicalDevices(inst, &gc, gpus.data());
    VkPhysicalDevice phys = gpus[0];
    float prio = 1.0f; VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, 0, 1, &prio};
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, nullptr, 0, 1, &qci};
    VkDevice dev; VK_MUST(vkCreateDevice(phys, &dci, nullptr, &dev));
    VkQueue queue; vkGetDeviceQueue(dev, 0, 0, &queue);

    auto makeImg = [&](uint32_t w, uint32_t h, VkFormat fmt, VkImageUsageFlags usage, VkImageAspectFlags aspect, VkImage& img, VkDeviceMemory& mem, VkImageView& view) {
        VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D, fmt, {w,h,1}, 1, 1, VK_SAMPLE_COUNT_1_BIT,
            VK_IMAGE_TILING_OPTIMAL, usage, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr, VK_IMAGE_LAYOUT_UNDEFINED};
        VK_MUST(vkCreateImage(dev, &ii, nullptr, &img));
        VkMemoryRequirements r{}; vkGetImageMemoryRequirements(dev, img, &r);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, FindMem(phys, r.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
        VK_MUST(vkAllocateMemory(dev, &ai, nullptr, &mem)); VK_MUST(vkBindImageMemory(dev, img, mem, 0));
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, img, VK_IMAGE_VIEW_TYPE_2D, fmt, {}, {aspect, 0, 1, 0, 1}};
        VK_MUST(vkCreateImageView(dev, &vi, nullptr, &view));
    };

    VkImage cImg, dImg, sImg; VkDeviceMemory cMem, dMem, sMem; VkImageView cView, dView, sView;
    makeImg(kW, kH, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT, cImg, cMem, cView);
    makeImg(kW, kH, VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, dImg, dMem, dView);
    makeImg(kShadowSz, kShadowSz, VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, sImg, sMem, sView);

    VkSamplerCreateInfo sSmp{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sSmp.magFilter = sSmp.minFilter = VK_FILTER_NEAREST;
    sSmp.addressModeU = sSmp.addressModeV = sSmp.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    sSmp.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    VkSampler shadowSampler; VK_MUST(vkCreateSampler(dev, &sSmp, nullptr, &shadowSampler));

    // Shadow RenderPass
    VkAttachmentDescription sAtt{0, VK_FORMAT_D32_SFLOAT, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE,
        VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
    VkAttachmentReference sRef{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sSp{0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, nullptr, 0, nullptr, nullptr, &sRef};
    VkSubpassDependency sDeps[2]{};
    sDeps[0] = {VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
    sDeps[1] = {0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT};
    VkRenderPassCreateInfo sRpi{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 1, &sAtt, 1, &sSp, 2, sDeps};
    VkRenderPass sRp; VK_MUST(vkCreateRenderPass(dev, &sRpi, nullptr, &sRp));
    VkFramebufferCreateInfo sFbi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, sRp, 1, &sView, kShadowSz, kShadowSz, 1};
    VkFramebuffer sFb; VK_MUST(vkCreateFramebuffer(dev, &sFbi, nullptr, &sFb));

    // Main RenderPass
    VkAttachmentDescription atts[2]{
        {0, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE,
         VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL},
        {0, VK_FORMAT_D32_SFLOAT, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_DONT_CARE,
         VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL},
    };
    VkAttachmentReference cRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, dRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sp{0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, nullptr, 1, &cRef, nullptr, &dRef};
    VkRenderPassCreateInfo rpi{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 2, atts, 1, &sp};
    VkRenderPass rp; VK_MUST(vkCreateRenderPass(dev, &rpi, nullptr, &rp));
    VkImageView fbViews[2] = {cView, dView};
    VkFramebufferCreateInfo fbi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, rp, 2, fbViews, kW, kH, 1};
    VkFramebuffer fb; VK_MUST(vkCreateFramebuffer(dev, &fbi, nullptr, &fb));

    VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, 0};
    VkCommandPool pool; VK_MUST(vkCreateCommandPool(dev, &cpi, nullptr, &pool));
    VkCommandBufferAllocateInfo cbai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VkCommandBuffer cmd; VK_MUST(vkAllocateCommandBuffers(dev, &cbai, &cmd));
    Buf readback = MakeBuf(dev, phys, kW * kH * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT);

    // Descriptors
    VkDescriptorSetLayoutBinding gb[2] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT},
    };
    VkDescriptorSetLayoutCreateInfo gLci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 2, gb};
    VkDescriptorSetLayout gSL; VK_MUST(vkCreateDescriptorSetLayout(dev, &gLci, nullptr, &gSL));
    VkDescriptorSetLayoutBinding hb{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT};
    VkDescriptorSetLayoutCreateInfo hLci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 1, &hb};
    VkDescriptorSetLayout hSL; VK_MUST(vkCreateDescriptorSetLayout(dev, &hLci, nullptr, &hSL));
    VkDescriptorPoolSize dps[2] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2}};
    VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 2, 2, dps};
    VkDescriptorPool dPool; VK_MUST(vkCreateDescriptorPool(dev, &dpi, nullptr, &dPool));

    Buf uboBuf = MakeBuf(dev, phys, sizeof(GlobalUBO), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    Buf hudVb = MakeBuf(dev, phys, sizeof(HudVertex) * 16384, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);

    // Upload Font Atlas
    HudOverlay hud;
    VkImage fImg; VkDeviceMemory fMem; VkImageView fView;
    makeImg(HudOverlay::kAtlasWidth, HudOverlay::kAtlasHeight, VK_FORMAT_R8G8B8A8_UNORM,
            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, fImg, fMem, fView);
    Buf fStage = MakeBuf(dev, phys, hud.FontAtlasRGBA().size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, hud.FontAtlasRGBA().data());
    {
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; VK_MUST(vkBeginCommandBuffer(cmd, &bi));
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, fImg, {VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1}};
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
        VkBufferImageCopy cp{0,0,0,{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{0,0,0},{HudOverlay::kAtlasWidth,HudOverlay::kAtlasHeight,1}};
        vkCmdCopyBufferToImage(cmd, fStage.buf, fImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &cp);
        b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
        VK_MUST(vkEndCommandBuffer(cmd));
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1, &cmd};
        VK_MUST(vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE)); VK_MUST(vkQueueWaitIdle(queue));
    }
    VkSamplerCreateInfo fSm{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO}; fSm.magFilter = fSm.minFilter = VK_FILTER_NEAREST;
    fSm.addressModeU = fSm.addressModeV = fSm.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VkSampler fSampler; VK_MUST(vkCreateSampler(dev, &fSm, nullptr, &fSampler));

    VkDescriptorSetAllocateInfo ga{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, dPool, 1, &gSL};
    VkDescriptorSet gSet; VK_MUST(vkAllocateDescriptorSets(dev, &ga, &gSet));
    VkDescriptorBufferInfo bi0{uboBuf.buf, 0, sizeof(GlobalUBO)};
    VkDescriptorImageInfo sii{shadowSampler, sView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet gw[2] = {
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, gSet, 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &bi0},
        {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, gSet, 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &sii},
    };
    vkUpdateDescriptorSets(dev, 2, gw, 0, nullptr);
    VkDescriptorSetAllocateInfo ha{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, dPool, 1, &hSL};
    VkDescriptorSet hSet; VK_MUST(vkAllocateDescriptorSets(dev, &ha, &hSet));
    VkDescriptorImageInfo fii{fSampler, fView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet hw{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, hSet, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &fii};
    vkUpdateDescriptorSets(dev, 1, &hw, 0, nullptr);

    auto makePL = [&](VkDescriptorSetLayout sl, uint32_t ps, VkShaderStageFlags st) {
        VkPushConstantRange pc{st, 0, ps};
        VkPipelineLayoutCreateInfo lci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &sl, ps?1u:0u, ps?&pc:nullptr};
        VkPipelineLayout l; VK_MUST(vkCreatePipelineLayout(dev, &lci, nullptr, &l)); return l;
    };
    VkPipelineLayout sPL = makePL(gSL, sizeof(ObjectPushConstants), VK_SHADER_STAGE_VERTEX_BIT);
    VkPipelineLayout skyPL = makePL(gSL, 0, 0);
    VkPipelineLayout pbrPL = makePL(gSL, sizeof(ObjectPushConstants), VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT);
    VkPipelineLayout terPL = makePL(gSL, sizeof(ObjectPushConstants), VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT);
    VkPipelineLayout wtrPL = makePL(gSL, sizeof(ObjectPushConstants), VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT);
    VkPipelineLayout hudPL = makePL(hSL, sizeof(Mat4), VK_SHADER_STAGE_VERTEX_BIT);

    std::vector<VkVertexInputBindingDescription> mBind = {{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX}};
    std::vector<VkVertexInputAttributeDescription> mAttr = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, position)},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal)},
        {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv)},
        {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, color)},
    };
    std::vector<VkVertexInputBindingDescription> hBind = {{0, sizeof(HudVertex), VK_VERTEX_INPUT_RATE_VERTEX}};
    std::vector<VkVertexInputAttributeDescription> hAttr = {
        {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(HudVertex, pos)},
        {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(HudVertex, uv)},
        {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(HudVertex, color)},
    };
    VkPipeline sPipe = BuildPipe(dev, sRp, sPL, sd+"shadow.vert.spv", "", mBind, mAttr, VK_CULL_MODE_BACK_BIT, true, true, false);
    VkPipeline skyPipe = BuildPipe(dev, rp, skyPL, sd+"sky.vert.spv", sd+"sky.frag.spv", {}, {}, VK_CULL_MODE_NONE, false, false, false);
    VkPipeline pbrPipe = BuildPipe(dev, rp, pbrPL, sd+"pbr_basic.vert.spv", sd+"pbr_basic.frag.spv", mBind, mAttr, VK_CULL_MODE_BACK_BIT, true, true, false);
    VkPipeline terPipe = BuildPipe(dev, rp, terPL, sd+"pbr_basic.vert.spv", sd+"terrain.frag.spv", mBind, mAttr, VK_CULL_MODE_BACK_BIT, true, true, false);
    VkPipeline wtrPipe = BuildPipe(dev, rp, wtrPL, sd+"water.vert.spv", sd+"water.frag.spv", mBind, mAttr, VK_CULL_MODE_NONE, true, false, true);
    VkPipeline hudPipe = BuildPipe(dev, rp, hudPL, sd+"hud.vert.spv", sd+"hud.frag.spv", hBind, hAttr, VK_CULL_MODE_NONE, false, false, true);

    SolarisGame game; game.Initialize();
    auto upM = [&](const MeshData& md) {
        MeshGpu g; g.vb = MakeBuf(dev, phys, sizeof(Vertex)*md.vertices.size(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, md.vertices.data());
        g.ib = MakeBuf(dev, phys, sizeof(uint32_t)*md.indices.size(), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, md.indices.data());
        g.indexCount = (uint32_t)md.indices.size(); return g;
    };
    std::vector<MeshGpu> chunks(16);
    for (uint32_t i = 0; i < 16; ++i) {
        const auto& c = game.World().Chunks()[i];
        chunks[i] = upM(GenerateTerrainChunkMesh(-WorldTerrain::kWorldHalfSize+c.cx*128.f, -WorldTerrain::kWorldHalfSize+c.cz*128.f, 128.f, 28));
    }
    MeshGpu waterM = upM(GenerateWaterPlaneMesh(780, 52, WorldTerrain::kWaterLevel));
    MeshGpu boxM = upM(GenerateBoxMesh(1,1,1));
    MeshGpu cylM = upM(GenerateCylinderMesh(0.5f, 1.f, 10, false));
    MeshGpu roverM = upM(GenerateRoverChassisMesh());
    MeshGpu wheelM = upM(GenerateWheelMesh(RoverVehicle::kWheelRadius, 0.44f));
    MeshGpu pineM = upM(GeneratePineTreeMesh());
    MeshGpu rockM = upM(GenerateRockMesh());
    MeshGpu archM = upM(GenerateRelayArchMesh());
    MeshGpu towerM = upM(GenerateSkyscraperMesh());
    MeshGpu obelM = upM(GenerateObeliskMesh());
    MeshGpu crysM = upM(GenerateCrystalMesh());
    MeshGpu rampM = upM(GenerateRampMesh(3.6f, 6.8f, 3.6f));
    MeshGpu gliderM = upM(GenerateGliderMesh());

    auto drawM = [&](VkPipelineLayout pl, const MeshGpu& m, const Mat4& model, Vec4 col, f32 met, f32 rough, f32 em, f32 fac) {
        VkDeviceSize off = 0; vkCmdBindVertexBuffers(cmd, 0, 1, &m.vb.buf, &off); vkCmdBindIndexBuffer(cmd, m.ib.buf, 0, VK_INDEX_TYPE_UINT32);
        ObjectPushConstants pc{model, col, {met, rough, em, fac}};
        vkCmdPushConstants(cmd, pl, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
        vkCmdDrawIndexed(cmd, m.indexCount, 1, 0, 0, 0);
    };

    auto renderShot = [&](const std::string& filename, Vec3 eyeO, Vec3 tgtO, bool overrideCam, bool withHud) {
        Vec3 eye, tgt; f32 fov = 58.f; game.ComputeCameraView(eye, tgt, fov);
        if (overrideCam) { eye = eyeO; tgt = tgtO; }
        const f32 aspect = (f32)kW / (f32)kH;
        const Mat4 view = Mat4::LookAt(eye, tgt, Vec3::Up());
        const Mat4 proj = Mat4::PerspectiveVulkan(Radians(fov), aspect, 0.35f, 680.f, true);
        const Mat4 vp = proj * view;
        const auto& atm = game.Weather().State();
        const Vec3 focus = game.Rover().Position();
        const Mat4 lvp = Mat4::OrthoVulkan(-78, 78, 78, -78, 10, 240) * Mat4::LookAt(focus + atm.sunDir * 115.f, focus, Vec3::Up());

        GlobalUBO ubo{}; ubo.view = view; ubo.proj = proj; ubo.viewProj = vp; ubo.lightViewProj = lvp;
        ubo.cameraPos = {eye, game.WorldTimeSec()}; ubo.sunDir = {atm.sunDir, atm.fogDensity};
        ubo.sunColor = {atm.sunColor, 23.0f}; // GGX(1)+clouds(2)+ACES(4)+shadows(16)
        ubo.camForward = {Vec3(-view.m[2], -view.m[6], -view.m[10]), std::tan(Radians(fov)*0.5f)};
        ubo.camRight = {Vec3(view.m[0], view.m[4], view.m[8]), aspect};
        ubo.camUp = {Vec3(view.m[1], view.m[5], view.m[9]), 0.0f};
        ubo.skyZenith = {atm.skyZenith, 1.0f}; ubo.skyHorizon = {atm.skyHorizon, atm.waveChoppiness};
        std::memcpy(uboBuf.mapped, &ubo, sizeof(ubo));

        hud.Clear();
        if (withHud) {
            const f32 scale = (f32)kW / 620.f;
            const Vec4 cyan{0.16f, 0.88f, 1.f, 1.f}, green{0.22f, 0.96f, 0.52f, 1.f}, amber{1.f, 0.78f, 0.22f, 1.f}, white{0.96f, 0.98f, 1.f, 1.f};
            const f32 radR = 38.f * scale, rcx = 16.f + radR, rcy = 16.f + radR;
            hud.AddFilledCircle(rcx, rcy, radR, 32, {0.02f, 0.05f, 0.10f, 0.78f});
            hud.AddCircleRing(rcx, rcy, radR, 2.2f, 36, cyan);
            hud.AddCircleRing(rcx, rcy, radR * 0.54f, 1.0f, 28, {0.35f, 0.55f, 0.72f, 0.35f});
            const f32 ms = (radR * 0.88f) / 170.f;
            const f32 cyaw = std::cos(-game.Rover().YawRad()), syaw = std::sin(-game.Rover().YawRad());
            for (const auto& rel : game.World().Relays()) {
                f32 dx = rel.position.x - game.Rover().Position().x, dz = rel.position.z - game.Rover().Position().z;
                f32 lx = (dx*cyaw - dz*syaw)*ms, lz = (dx*syaw + dz*cyaw)*ms;
                f32 d = std::sqrt(lx*lx + lz*lz); if (d > radR*0.88f) { lx = lx/d*radR*0.88f; lz = lz/d*radR*0.88f; }
                hud.AddFilledCircle(rcx - lx, rcy - lz, 4.0f, 10, rel.activated ? green : cyan);
            }
            hud.AddLine(rcx, rcy - 6, rcx - 4, rcy + 4, 2.f, white);
            hud.AddLine(rcx, rcy - 6, rcx + 4, rcy + 4, 2.f, white);
            hud.AddText(16.f, rcy + radR + 6.f, scale * 0.72f, green, "60 FPS | HIGH");
            const f32 ow = 248.f * scale, ox = (kW - ow) * 0.5f;
            hud.AddRect(ox, 12.f, ow, 28.f, {0.02f, 0.05f, 0.10f, 0.78f});
            hud.AddRect(ox, 12.f, ow, 2.5f, amber);
            hud.AddText(ox + 16.f, 19.f, scale * 0.8f, white, "REL 1/12  CRY 2/36  00:18  700PT");
            const f32 sw = 128.f * scale, sx = (kW - sw) * 0.5f;
            hud.AddRect(sx, kH - 64.f, sw, 52.f, {0.02f, 0.05f, 0.10f, 0.78f});
            hud.AddRect(sx, kH - 64.f, sw, 2.5f, cyan);
            hud.AddText(sx + 20.f, kH - 56.f, scale * 1.15f, white, "128 KM/H");
            hud.AddRect(sx + 16.f, kH - 24.f, sw - 32.f, 8.f, {0.14f, 0.20f, 0.28f, 0.85f});
            hud.AddRect(sx + 16.f, kH - 24.f, (sw - 32.f) * 0.78f, 8.f, cyan);
            std::memcpy(hudVb.mapped, hud.Vertices().data(), sizeof(HudVertex) * hud.Vertices().size());
        }

        VK_MUST(vkResetCommandBuffer(cmd, 0));
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; VK_MUST(vkBeginCommandBuffer(cmd, &bi));

        // Shadow pass
        VkClearValue sClr{}; sClr.depthStencil = {1.0f, 0};
        VkRenderPassBeginInfo sRbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, nullptr, sRp, sFb, {{0,0},{kShadowSz,kShadowSz}}, 1, &sClr};
        vkCmdBeginRenderPass(cmd, &sRbi, VK_SUBPASS_CONTENTS_INLINE);
        VkViewport svp{0,0,(f32)kShadowSz,(f32)kShadowSz,0,1}; vkCmdSetViewport(cmd, 0, 1, &svp);
        VkRect2D ssc{{0,0},{kShadowSz,kShadowSz}}; vkCmdSetScissor(cmd, 0, 1, &ssc);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, sPipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, sPL, 0, 1, &gSet, 0, nullptr);
        auto drawS = [&](const MeshGpu& m, const Mat4& model) {
            VkDeviceSize off = 0; vkCmdBindVertexBuffers(cmd, 0, 1, &m.vb.buf, &off); vkCmdBindIndexBuffer(cmd, m.ib.buf, 0, VK_INDEX_TYPE_UINT32);
            ObjectPushConstants pc{model, {}, {}}; vkCmdPushConstants(cmd, sPL, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), &pc);
            vkCmdDrawIndexed(cmd, m.indexCount, 1, 0, 0, 0);
        };
        for (const auto& p : game.World().Props()) {
            const Vec3 d = p.position - focus; if (d.x*d.x + d.z*d.z > 95*95) continue;
            const MeshGpu* mg = &boxM;
            if (p.kind == PropKind::Building) mg = &towerM;
            else if (p.kind == PropKind::PineTree) mg = &pineM;
            else if (p.kind == PropKind::Rock) mg = &rockM;
            else if (p.kind == PropKind::Obelisk) mg = &obelM;
            else if (p.kind == PropKind::SolarArch) mg = &archM;
            drawS(*mg, Mat4::Translation(p.position) * Mat4::RotationY(p.yawRad) * Mat4::Scale(p.scale));
        }
        for (const auto& rel : game.World().Relays()) drawS(archM, Mat4::Translation(rel.position) * Mat4::Scale({1.1f,1.1f,1.1f}));
        drawS(roverM, game.Rover().ChassisMatrix());
        vkCmdEndRenderPass(cmd);

        // Main pass
        VkClearValue cl[2]{}; cl[0].color = {{0.08f,0.14f,0.24f,1}}; cl[1].depthStencil = {1,0};
        VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, nullptr, rp, fb, {{0,0},{kW,kH}}, 2, cl};
        vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
        VkViewport vpt{0,0,(f32)kW,(f32)kH,0,1}; vkCmdSetViewport(cmd, 0, 1, &vpt);
        VkRect2D sc{{0,0},{kW,kH}}; vkCmdSetScissor(cmd, 0, 1, &sc);

        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, skyPipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, skyPL, 0, 1, &gSet, 0, nullptr);
        vkCmdDraw(cmd, 3, 1, 0, 0);

        const Frustum fr = Frustum::FromViewProjVulkan(vp);
        const f32 t = game.WorldTimeSec();

        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, terPipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, terPL, 0, 1, &gSet, 0, nullptr);
        for (uint32_t ci = 0; ci < 16; ++ci) {
            if (!fr.IntersectsAABB(game.World().Chunks()[ci].bounds)) continue;
            drawM(terPL, chunks[ci], Mat4::Identity(), {1,1,1,1}, 0, 0.85f, 0, 0);
        }

        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pbrPipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pbrPL, 0, 1, &gSet, 0, nullptr);
        for (uint32_t ci = 0; ci < 16; ++ci) {
            const auto& ch = game.World().Chunks()[ci];
            if (!fr.IntersectsAABB(ch.bounds)) continue;
            for (uint32_t pi : ch.propIndices) {
                const auto& p = game.World().Props()[pi];
                const MeshGpu* mg = &boxM; f32 fac = 0, em = 0;
                if (p.kind == PropKind::Building) { mg = &towerM; fac = 1.0f; }
                else if (p.kind == PropKind::PineTree) mg = &pineM;
                else if (p.kind == PropKind::Rock) mg = &rockM;
                else if (p.kind == PropKind::Obelisk) mg = &obelM;
                else if (p.kind == PropKind::SolarArch) { mg = &archM; em = 0.14f; }
                drawM(pbrPL, *mg, Mat4::Translation(p.position)*Mat4::RotationY(p.yawRad)*Mat4::Scale(p.scale), p.color, p.metallic, p.roughness, em, fac);
            }
        }
        for (const auto& rm : game.World().Ramps()) drawM(pbrPL, rampM, Mat4::Translation({rm.center.x, rm.baseY, rm.center.z})*Mat4::RotationY(rm.yawRad), {1,1,1,1}, 0.45f, 0.5f, 0, 0);
        for (const auto& pad : game.World().BoostPads()) drawM(pbrPL, boxM, Mat4::Translation(pad.position)*Mat4::RotationY(pad.yawRad)*Mat4::Scale({4.4f,0.14f,6.2f}), {0.1f,0.86f,1,1}, 0.2f, 0.2f, 1.0f, 0);
        for (const auto& rel : game.World().Relays()) {
            Vec4 col = rel.activated ? Vec4{0.18f,0.98f,0.52f,1} : Vec4{0.18f,0.85f,1,1};
            drawM(pbrPL, archM, Mat4::Translation(rel.position)*Mat4::Scale({1.1f,1.1f,1.1f}), {0.88f,0.92f,0.98f,1}, 0.68f, 0.26f, rel.activated?0.32f:0.05f, 0);
            drawM(pbrPL, cylM, Mat4::Translation(rel.position + Vec3(0,30,0))*Mat4::Scale({0.75f,60,0.75f}), col, 0, 0.2f, 1.15f, 0);
            drawM(pbrPL, crysM, Mat4::Translation(rel.position + Vec3(0,4.6f,0))*Mat4::RotationY(t*1.8f)*Mat4::Scale({1.35f,1.35f,1.35f}), col, 0.6f, 0.15f, 1.4f, 0);
        }
        for (const auto& c : game.World().Crystals()) if (!c.collected) drawM(pbrPL, crysM, Mat4::Translation(c.position)*Mat4::RotationY(t*2.2f+c.phase), {1,0.82f,0.2f,1}, 0.85f, 0.15f, 1.05f, 0);
        const Mat4 ch = game.Rover().ChassisMatrix();
        drawM(pbrPL, roverM, ch, {1,1,1,1}, 0.50f, 0.28f, 0, 0);
        const Vec3 wOff[4] = {{-1.18f,-0.34f,1.32f},{1.18f,-0.34f,1.32f},{-1.18f,-0.34f,-1.32f},{1.18f,-0.34f,-1.32f}};
        for (int wi=0; wi<4; ++wi) drawM(pbrPL, wheelM, ch*Mat4::Translation(wOff[wi])*Mat4::RotationY(wi<2?game.Rover().SteerAngleRad():0)*Mat4::RotationX(game.Rover().WheelSpinRad()), {1,1,1,1}, 0.25f, 0.72f, 0, 0);
        for (const auto& d : game.Traffic().Drones()) drawM(pbrPL, roverM, Mat4::Translation(d.position)*Mat4::RotationY(d.yawRad)*Mat4::Scale({0.82f,0.78f,0.85f}), d.color, 0.58f, 0.26f, 0.08f, 0);
        for (const auto& g : game.Traffic().Gliders()) drawM(pbrPL, gliderM, Mat4::Translation(g.position)*Mat4::RotationY(g.yawRad), {1,1,1,1}, 0.3f, 0.4f, 0.05f, 0);
        if (game.Weather().State().rainIntensity > 0.15f) {
            Vec3 base = game.Rover().Position();
            for (int ri = 0; ri < 42; ++ri) {
                f32 sd = ri * 1.618f;
                drawM(pbrPL, boxM, Mat4::Translation({base.x + std::sin(sd*23.1f)*26.f, base.y + 18.f - static_cast<f32>(std::fmod(t*36.f + sd*19.f, 22.f)), base.z + std::cos(sd*17.7f)*26.f})*Mat4::Scale({0.045f,1.65f,0.045f}), {0.72f,0.84f,0.96f,1}, 0, 0.2f, 0.9f, 0);
            }
        }

        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, wtrPipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, wtrPL, 0, 1, &gSet, 0, nullptr);
        drawM(wtrPL, waterM, Mat4::Identity(), {0.1f,0.45f,0.6f,0.85f}, 0, 0.1f, 0, 0);

        if (withHud && !hud.Vertices().empty()) {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, hudPipe);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, hudPL, 0, 1, &hSet, 0, nullptr);
            Mat4 ortho = Mat4::OrthoVulkan(0, (f32)kW, (f32)kH, 0, -1, 1);
            vkCmdPushConstants(cmd, hudPL, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(ortho), &ortho);
            VkDeviceSize hOff = 0; vkCmdBindVertexBuffers(cmd, 0, 1, &hudVb.buf, &hOff);
            vkCmdDraw(cmd, (uint32_t)hud.Vertices().size(), 1, 0, 0);
        }

        vkCmdEndRenderPass(cmd);
        VkBufferImageCopy cp{0,0,0,{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{0,0,0},{kW,kH,1}};
        vkCmdCopyImageToBuffer(cmd, cImg, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback.buf, 1, &cp);
        VK_MUST(vkEndCommandBuffer(cmd));
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1, &cmd};
        VK_MUST(vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE)); VK_MUST(vkQueueWaitIdle(queue));
        WritePPM("test_renders/" + filename, (const uint8_t*)readback.mapped, kW, kH);
        std::cout << "Rendered test_renders/" << filename << "\n";
    };

    InputState empty{}; TouchDriveControls idle{};
    for (int i = 0; i < 40; ++i) game.Update(empty, idle, 1.f/60.f);
    renderShot("v2_01_title.ppm", {}, {}, false, false);

    game.StartGame();
    TouchDriveControls gas{}; gas.gas = true;
    for (int i = 0; i < 45; ++i) game.Update(empty, gas, 1.f/60.f);
    renderShot("v2_02_chase_hud.ppm", {}, {}, false, true);

    renderShot("v2_03_cove_water.ppm", {-68, 15, 148}, {-112, -1, 86}, true, false);

    game.CycleWeather(); // Golden
    for (int i = 0; i < 100; ++i) game.Update(empty, idle, 0.05f);
    renderShot("v2_04_golden_canyon.ppm", {72, 22, 42}, {146, 8, -32}, true, false);

    game.CycleWeather(); game.CycleWeather(); // Storm
    for (int i = 0; i < 120; ++i) game.Update(empty, idle, 0.05f);
    renderShot("v2_05_storm_rain.ppm", {}, {}, false, true);

    std::cout << "Vulkan Validation v2: " << gValidationErrors << " errors, " << gValidationWarnings << " warnings\n";
    return gValidationErrors == 0 ? 0 : 1;
}
