#include "vf_vk_internal.h"
#include "vf_vk_spv.h"

void vk_update_deferred_dsets(void) {
    if (!g_vk.world_ready || !g_vk.light_dset || !g_vk.comp_dset) return;
    VkDescriptorImageInfo ii_a  = { g_vk.gbuf_sampler,  g_vk.g_albedo_view,   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkDescriptorImageInfo ii_n  = { g_vk.gbuf_sampler,  g_vk.g_normal_view,   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkDescriptorImageInfo ii_r  = { g_vk.gbuf_sampler,  g_vk.g_relpos_view,   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkDescriptorImageInfo ii_ls = { VK_NULL_HANDLE,     g_vk.g_light_view,    VK_IMAGE_LAYOUT_GENERAL };
    VkDescriptorImageInfo ii_lt = { g_vk.gbuf_sampler,  g_vk.g_light_view,    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkDescriptorImageInfo ii_b0 = { g_vk.bloom_sampler, g_vk.g_bloom_view[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkDescriptorBufferInfo bi_e = { g_vk.ssbo_exposure, 0, 16u };

    VkWriteDescriptorSet wr[10] = {0};
    wr[0] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.light_dset, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_a };
    wr[1] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.light_dset, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_n };
    wr[2] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.light_dset, .dstBinding = 2, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_r };
    wr[3] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.light_dset, .dstBinding = 3, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,          .pImageInfo = &ii_ls };
    wr[4] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.comp_dset,  .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_a };
    wr[5] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.comp_dset,  .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_n };
    wr[6] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.comp_dset,  .dstBinding = 2, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_r };
    wr[7] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.comp_dset,  .dstBinding = 3, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_lt };
    wr[8] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.comp_dset,  .dstBinding = 4, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_b0 };
    wr[9] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.comp_dset,  .dstBinding = 5, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         .pBufferInfo = &bi_e };
    g_vk.vkUpdateDescriptorSets(g_vk.device, 10, wr, 0, NULL);

    if (g_vk.exp_dset) {
        VkWriteDescriptorSet ew[2] = {0};
        ew[0] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.exp_dset, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_lt };
        ew[1] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.exp_dset, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         .pBufferInfo = &bi_e };
        g_vk.vkUpdateDescriptorSets(g_vk.device, 2, ew, 0, NULL);
    }
    for (uint32_t i = 0; i < VF_VK_BLOOM_MIPS; ++i) {
        if (!g_vk.bloom_down_dset[i]) continue;
        VkDescriptorImageInfo s_ii = { g_vk.bloom_sampler, (i == 0u) ? g_vk.g_light_view : g_vk.g_bloom_view[i - 1u], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkDescriptorImageInfo d_ii = { VK_NULL_HANDLE,     g_vk.g_bloom_view[i], VK_IMAGE_LAYOUT_GENERAL };
        VkWriteDescriptorSet bw[2] = {0};
        bw[0] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.bloom_down_dset[i], .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &s_ii };
        bw[1] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.bloom_down_dset[i], .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,          .pImageInfo = &d_ii };
        g_vk.vkUpdateDescriptorSets(g_vk.device, 2, bw, 0, NULL);
    }
    for (uint32_t i = 0; i < VF_VK_BLOOM_MIPS - 1u; ++i) {
        if (!g_vk.bloom_up_dset[i]) continue;
        /* i=0: bloom[3]->bloom[2], i=1: bloom[2]->bloom[1], i=2: bloom[1]->bloom[0] */
        uint32_t src_i = (VF_VK_BLOOM_MIPS - 1u) - i;
        uint32_t dst_i = src_i - 1u;
        VkDescriptorImageInfo s_ii = { g_vk.bloom_sampler, g_vk.g_bloom_view[src_i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkDescriptorImageInfo d_ii = { VK_NULL_HANDLE,     g_vk.g_bloom_view[dst_i], VK_IMAGE_LAYOUT_GENERAL };
        VkWriteDescriptorSet bw[2] = {0};
        bw[0] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.bloom_up_dset[i], .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &s_ii };
        bw[1] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.bloom_up_dset[i], .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,          .pImageInfo = &d_ii };
        g_vk.vkUpdateDescriptorSets(g_vk.device, 2, bw, 0, NULL);
    }
}


static VkShaderModule vk_make_shader(const uint32_t *code, size_t bytes) {
    VkShaderModuleCreateInfo smci = {0};
    smci.sType    = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    smci.codeSize = bytes;
    smci.pCode    = code;
    VkShaderModule mod = VK_NULL_HANDLE;
    if (g_vk.vkCreateShaderModule(g_vk.device, &smci, NULL, &mod) != VK_SUCCESS) return VK_NULL_HANDLE;
    return mod;
}

static VkPipeline vk_build_pipeline_ex(const uint32_t *vs_code, size_t vs_sz,
                                       const uint32_t *fs_code, size_t fs_sz,
                                       VkPipelineLayout layout,
                                       VkPrimitiveTopology topo,
                                       VkCullModeFlags cull_mode,
                                       VkBool32 depth_test, VkBool32 depth_write,
                                       VkBool32 blend_enable,
                                       uint32_t color_cnt, const VkFormat *color_fmts,
                                       VkFormat depth_fmt) {
    VkShaderModule vs = vk_make_shader(vs_code, vs_sz);
    VkShaderModule fs = vk_make_shader(fs_code, fs_sz);
    if (!vs || !fs) return VK_NULL_HANDLE;

    VkPipelineShaderStageCreateInfo stages[2] = {0};
    stages[0].sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage  = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vs;
    stages[0].pName  = "main";

    stages[1].sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage  = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fs;
    stages[1].pName  = "main";

    VkPipelineVertexInputStateCreateInfo vis = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ias = {
        .sType    = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = topo
    };
    VkPipelineViewportStateCreateInfo vps = {
        .sType         = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1,
        .scissorCount  = 1
    };
    VkPipelineRasterizationStateCreateInfo ras = {
        .sType       = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode    = cull_mode,
        .frontFace   = VK_FRONT_FACE_COUNTER_CLOCKWISE,
        .lineWidth   = 1.0f
    };
    VkPipelineMultisampleStateCreateInfo mss = {
        .sType                = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT
    };
    VkPipelineDepthStencilStateCreateInfo dss = {
        .sType            = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable  = depth_test,
        .depthWriteEnable = depth_write,
        .depthCompareOp   = VK_COMPARE_OP_LESS_OR_EQUAL
    };
    VkPipelineColorBlendAttachmentState cbas[4] = {0};
    for (uint32_t ci = 0; ci < color_cnt && ci < 4u; ++ci) {
        cbas[ci] = (VkPipelineColorBlendAttachmentState){
            .blendEnable         = blend_enable,
            .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
            .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
            .colorBlendOp        = VK_BLEND_OP_ADD,
            .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
            .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
            .alphaBlendOp        = VK_BLEND_OP_ADD,
            .colorWriteMask      = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                   VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT
        };
    }
    VkPipelineColorBlendStateCreateInfo cbs = {
        .sType           = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = color_cnt,
        .pAttachments    = cbas
    };
    VkDynamicState dyn_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dys = {
        .sType             = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = 2,
        .pDynamicStates    = dyn_states
    };
    VkPipelineRenderingCreateInfo rci = {
        .sType                   = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
        .colorAttachmentCount    = color_cnt,
        .pColorAttachmentFormats = color_fmts,
        .depthAttachmentFormat   = depth_fmt
    };

    VkGraphicsPipelineCreateInfo gpci = {0};
    gpci.sType               = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    gpci.pNext               = &rci;
    gpci.stageCount          = 2;
    gpci.pStages             = stages;
    gpci.pVertexInputState   = &vis;
    gpci.pInputAssemblyState = &ias;
    gpci.pViewportState      = &vps;
    gpci.pRasterizationState = &ras;
    gpci.pMultisampleState   = &mss;
    gpci.pDepthStencilState  = &dss;
    gpci.pColorBlendState    = &cbs;
    gpci.pDynamicState       = &dys;
    gpci.layout              = layout;

    VkPipeline pipe = VK_NULL_HANDLE;
    VkResult res = g_vk.vkCreateGraphicsPipelines(g_vk.device, VK_NULL_HANDLE, 1, &gpci, NULL, &pipe);
    g_vk.vkDestroyShaderModule(g_vk.device, vs, NULL);
    g_vk.vkDestroyShaderModule(g_vk.device, fs, NULL);
    return (res == VK_SUCCESS) ? pipe : VK_NULL_HANDLE;
}

static VkPipeline vk_build_pipeline(const uint32_t *vs_code, size_t vs_sz,
                                    const uint32_t *fs_code, size_t fs_sz,
                                    VkPipelineLayout layout,
                                    VkPrimitiveTopology topo,
                                    VkCullModeFlags cull_mode,
                                    VkBool32 depth_test, VkBool32 depth_write,
                                    VkBool32 blend_enable,
                                    VkFormat depth_fmt) {
    return vk_build_pipeline_ex(vs_code, vs_sz, fs_code, fs_sz, layout, topo,
                                cull_mode, depth_test, depth_write, blend_enable,
                                1u, &g_vk.swap_format, depth_fmt);
}

int vk_create_ui_resources(void) {
    if (vk_create_image_2d(16, 16, VF_VK_UI_TEX_LAYERS, VK_FORMAT_R8G8B8A8_UNORM,
                           VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                           VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D_ARRAY,
                           &g_vk.ui_tex_array, &g_vk.ui_tex_mem, &g_vk.ui_tex_view) != 0) return -1;

    VkSamplerCreateInfo sci = {0};
    sci.sType        = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sci.magFilter    = VK_FILTER_NEAREST;
    sci.minFilter    = VK_FILTER_NEAREST;
    sci.mipmapMode   = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (g_vk.vkCreateSampler(g_vk.device, &sci, NULL, &g_vk.ui_sampler) != VK_SUCCESS) return -1;

    if (vk_create_buffer(65536u, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                         &g_vk.staging_buf, &g_vk.staging_mem, &g_vk.staging_mapped) != 0) return -1;

    uint8_t fallback[16 * 16 * 4];
    for (uint32_t y = 0; y < 16; ++y) {
        for (uint32_t x = 0; x < 16; ++x) {
            uint32_t o = (y * 16u + x) * 4u;
            uint8_t n = (uint8_t)(((x ^ y) & 1u) ? 92 : 112);
            fallback[o + 0] = n; fallback[o + 1] = (uint8_t)(n * 7 / 10);
            fallback[o + 2] = (uint8_t)(n / 2); fallback[o + 3] = 255;
        }
    }
    /* Transition all 16 UI texture layers to SHADER_READ_ONLY_OPTIMAL (fixes VUID-vkCmdDraw-None-09600) */
    {
        g_vk.vkDeviceWaitIdle(g_vk.device);
        VkCommandBuffer cmd = g_vk.cmd_bufs[0];
        g_vk.vkResetCommandBuffer(cmd, 0);
        VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
        g_vk.vkBeginCommandBuffer(cmd, &bi);
        VkImageSubresourceRange rng = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, VF_VK_UI_TEX_LAYERS };
        VkImageMemoryBarrier b1 = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.ui_tex_array, .subresourceRange = rng, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b1);
        VkClearColorValue clr = {{ 0.25f, 0.25f, 0.30f, 1.0f }};
        g_vk.vkCmdClearColorImage(cmd, g_vk.ui_tex_array, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &clr, 1, &rng);
        VkImageMemoryBarrier b2 = b1;
        b2.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b2.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        b2.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b2.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &b2);
        g_vk.vkEndCommandBuffer(cmd);
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
        g_vk.vkQueueSubmit(g_vk.gfx_queue, 1, &si, VK_NULL_HANDLE);
        g_vk.vkDeviceWaitIdle(g_vk.device);
    }
    vk_upload_image_layer(g_vk.ui_tex_array, 16, 16, 1, VF_VK_UI_TEX_LAYERS, fallback);

    VkDescriptorSetLayoutBinding bindings[3] = {0};
    bindings[0] = (VkDescriptorSetLayoutBinding){ 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL };
    bindings[1] = (VkDescriptorSetLayoutBinding){ 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    bindings[2] = (VkDescriptorSetLayoutBinding){ 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };

    VkDescriptorSetLayoutCreateInfo dslci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 3, .pBindings = bindings
    };
    if (g_vk.vkCreateDescriptorSetLayout(g_vk.device, &dslci, NULL, &g_vk.ui_dsl) != VK_SUCCESS) return -1;

    VkDescriptorPoolSize sizes[3] = {
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         VF_VK_FRAMES_IN_FLIGHT },
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,         VF_VK_FRAMES_IN_FLIGHT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VF_VK_FRAMES_IN_FLIGHT }
    };
    VkDescriptorPoolCreateInfo dpci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = VF_VK_FRAMES_IN_FLIGHT, .poolSizeCount = 3, .pPoolSizes = sizes
    };
    if (g_vk.vkCreateDescriptorPool(g_vk.device, &dpci, NULL, &g_vk.ui_dpool) != VK_SUCCESS) return -1;

    VkDescriptorSetLayout layouts[VF_VK_FRAMES_IN_FLIGHT] = { g_vk.ui_dsl, g_vk.ui_dsl };
    VkDescriptorSetAllocateInfo dsai = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = g_vk.ui_dpool, .descriptorSetCount = VF_VK_FRAMES_IN_FLIGHT, .pSetLayouts = layouts
    };
    if (g_vk.vkAllocateDescriptorSets(g_vk.device, &dsai, g_vk.ui_dsets) != VK_SUCCESS) return -1;

    for (uint32_t f = 0; f < VF_VK_FRAMES_IN_FLIGHT; ++f) {
        if (vk_create_buffer(VF_VK_UI_SSBO_BYTES, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ui_ssbo[f], &g_vk.ui_ssbo_mem[f], &g_vk.ui_ssbo_mapped[f]) != 0) return -1;
        if (vk_create_buffer(VF_VK_UI_UBO_BYTES, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ui_ubo[f], &g_vk.ui_ubo_mem[f], &g_vk.ui_ubo_mapped[f]) != 0) return -1;

        VkDescriptorBufferInfo b_ssbo = { g_vk.ui_ssbo[f], 0, VF_VK_UI_SSBO_BYTES };
        VkDescriptorBufferInfo b_ubo  = { g_vk.ui_ubo[f],  0, VF_VK_UI_UBO_BYTES };
        VkDescriptorImageInfo  i_tex  = { g_vk.ui_sampler, g_vk.ui_tex_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };

        VkWriteDescriptorSet writes[3] = {0};
        writes[0] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.ui_dsets[f], .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &b_ssbo };
        writes[1] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.ui_dsets[f], .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &b_ubo };
        writes[2] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.ui_dsets[f], .dstBinding = 2, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &i_tex };
        g_vk.vkUpdateDescriptorSets(g_vk.device, 3, writes, 0, NULL);
    }

    VkPushConstantRange pcr = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(vf_vk_push_ui_t) };
    VkPipelineLayoutCreateInfo plci = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &g_vk.ui_dsl,
        .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr
    };
    if (g_vk.vkCreatePipelineLayout(g_vk.device, &plci, NULL, &g_vk.ui_pipe_layout) != VK_SUCCESS) return -1;

    g_vk.ui_pipe = vk_build_pipeline(spv_vk_ui_vert, spv_vk_ui_vert_size,
                                     spv_vk_ui_frag, spv_vk_ui_frag_size,
                                     g_vk.ui_pipe_layout, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                     VK_CULL_MODE_NONE, VK_FALSE, VK_FALSE, VK_TRUE,
                                     VK_FORMAT_D32_SFLOAT);
    return g_vk.ui_pipe ? 0 : -1;
}


int vf_vk_world_init(uint32_t tex_size, uint32_t tex_layers) {
    if (!g_vk.initialized) return -1;
    if (g_vk.world_ready) return 0;

    g_vk.tex_size   = tex_size ? tex_size : 16u;
    g_vk.tex_layers = (tex_layers > 0 && tex_layers <= VF_VK_MAX_TEX_LAYERS) ? tex_layers : 256u;

    if (vk_create_buffer((VkDeviceSize)VF_VK_MAX_FACES * 8u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                         &g_vk.ssbo_faces, &g_vk.ssbo_faces_mem, &g_vk.ssbo_faces_mapped) != 0) return -1;
    if (vk_create_buffer((VkDeviceSize)VF_VK_MAX_SECTIONS * 16u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                         &g_vk.ssbo_origins, &g_vk.ssbo_origins_mem, &g_vk.ssbo_origins_mapped) != 0) return -1;
    if (vk_create_buffer((VkDeviceSize)VF_VK_MAX_TEX_LAYERS * 4u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                         &g_vk.ssbo_tex_meta, &g_vk.ssbo_tex_meta_mem, &g_vk.ssbo_tex_meta_mapped) != 0) return -1;
    memcpy(g_vk.ssbo_tex_meta_mapped, g_vk.tex_meta_cpu, (size_t)VF_VK_MAX_TEX_LAYERS * 4u);
    g_vk.occ_cpu_words = (uint32_t *)calloc(1u, VF_VK_OCC_BYTES);
    if (!g_vk.occ_cpu_words) return -1;
    for (uint32_t f = 0; f < VF_VK_FRAMES_IN_FLIGHT; ++f) {
        if (vk_create_buffer(VF_VK_OCC_BYTES, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ssbo_occ[f], &g_vk.ssbo_occ_mem[f], &g_vk.ssbo_occ_mapped[f]) != 0) return -1;
        if (vk_create_buffer(VF_VK_MACRO_BYTES, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ssbo_macro[f], &g_vk.ssbo_macro_mem[f], &g_vk.ssbo_macro_mapped[f]) != 0) return -1;
    }

    if (vk_create_image_2d_mips(g_vk.tex_size, g_vk.tex_size, g_vk.tex_layers, VF_VK_TEX_MIPS, VK_FORMAT_R8G8B8A8_UNORM,
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D_ARRAY,
                                &g_vk.tex_array, &g_vk.tex_array_mem, &g_vk.tex_array_view) != 0) return -1;

    /* Transition all layers & mips of tex_array to SHADER_READ_ONLY_OPTIMAL */
    {
        uint8_t blank16[16 * 16 * 4];
        memset(blank16, 255, sizeof(blank16));
        g_vk.vkDeviceWaitIdle(g_vk.device);
        VkCommandBuffer cmd = g_vk.cmd_bufs[0];
        g_vk.vkResetCommandBuffer(cmd, 0);
        VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
        g_vk.vkBeginCommandBuffer(cmd, &bi);
        VkImageSubresourceRange rng = { VK_IMAGE_ASPECT_COLOR_BIT, 0, VF_VK_TEX_MIPS, 0, g_vk.tex_layers };
        VkImageMemoryBarrier b1 = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.tex_array, .subresourceRange = rng, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b1);
        VkClearColorValue clr = {{ 0.25f, 0.25f, 0.30f, 1.0f }};
        g_vk.vkCmdClearColorImage(cmd, g_vk.tex_array, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &clr, 1, &rng);
        VkImageMemoryBarrier b2 = b1;
        b2.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b2.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        b2.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b2.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &b2);
        g_vk.vkEndCommandBuffer(cmd);
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
        g_vk.vkQueueSubmit(g_vk.gfx_queue, 1, &si, VK_NULL_HANDLE);
        g_vk.vkDeviceWaitIdle(g_vk.device);
        (void)blank16;
    }

    if (vk_create_image_2d(32, 32, 1, VK_FORMAT_R8G8B8A8_UNORM,
                           VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                           VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D,
                           &g_vk.sun_tex, &g_vk.sun_mem, &g_vk.sun_view) != 0) return -1;
    if (vk_create_image_2d(32, 32, 1, VK_FORMAT_R8G8B8A8_UNORM,
                           VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                           VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D,
                           &g_vk.moon_tex, &g_vk.moon_mem, &g_vk.moon_view) != 0) return -1;

    /* Transition sun/moon to SHADER_READ_ONLY_OPTIMAL with blank fallback */
    uint8_t blank32[32 * 32 * 4];
    memset(blank32, 255, sizeof(blank32));
    vk_upload_image_layer(g_vk.sun_tex, 32, 32, 0, 1, blank32);
    vk_upload_image_layer(g_vk.moon_tex, 32, 32, 0, 1, blank32);

    /* Toroidal 64x64 RGBA16F footprint trail map (binding 12) */
    if (vk_create_image_2d(64, 64, 1, VK_FORMAT_R16G16B16A16_SFLOAT,
                           VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                           VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_VIEW_TYPE_2D,
                           &g_vk.fp_tex, &g_vk.fp_mem, &g_vk.fp_view) != 0) return -1;
    {
        VkCommandBuffer cmd = g_vk.cmd_bufs[0];
        g_vk.vkResetCommandBuffer(cmd, 0);
        VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
        g_vk.vkBeginCommandBuffer(cmd, &bi);
        VkImageMemoryBarrier b = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.fp_tex,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
        g_vk.vkEndCommandBuffer(cmd);
        VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
        g_vk.vkQueueSubmit(g_vk.gfx_queue, 1, &si, VK_NULL_HANDLE);
        g_vk.vkDeviceWaitIdle(g_vk.device);
    }
    VkSamplerCreateInfo fpsci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT
    };
    if (g_vk.vkCreateSampler(g_vk.device, &fpsci, NULL, &g_vk.fp_sampler) != VK_SUCCESS) return -1;

    /* Block sampler: NEAREST up close (crisp pixel art), LINEAR mipmaps + 8x Aniso far (zero noise) */
    VkSamplerCreateInfo tsci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_LINEAR,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .mipLodBias = -0.25f,
        .anisotropyEnable = VK_TRUE,
        .maxAnisotropy = 8.0f,
        .minLod = 0.0f,
        .maxLod = (float)(VF_VK_TEX_MIPS - 1u)
    };
    if (g_vk.vkCreateSampler(g_vk.device, &tsci, NULL, &g_vk.tex_sampler) != VK_SUCCESS) return -1;

    VkSamplerCreateInfo ssci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
    };
    if (g_vk.vkCreateSampler(g_vk.device, &ssci, NULL, &g_vk.sky_sampler) != VK_SUCCESS) return -1;

    VkSamplerCreateInfo bsci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
    };
    if (g_vk.vkCreateSampler(g_vk.device, &bsci, NULL, &g_vk.bloom_sampler) != VK_SUCCESS) return -1;

    VkDescriptorSetLayoutBinding wb[15] = {0};
    wb[0]  = (VkDescriptorSetLayoutBinding){ 0,  VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL };
    wb[1]  = (VkDescriptorSetLayoutBinding){ 1,  VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL };
    wb[2]  = (VkDescriptorSetLayoutBinding){ 2,  VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT, NULL };
    wb[3]  = (VkDescriptorSetLayoutBinding){ 3,  VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL };
    wb[4]  = (VkDescriptorSetLayoutBinding){ 4,  VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT, NULL };
    wb[5]  = (VkDescriptorSetLayoutBinding){ 5,  VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT, NULL };
    wb[6]  = (VkDescriptorSetLayoutBinding){ 6,  VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    wb[7]  = (VkDescriptorSetLayoutBinding){ 7,  VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    wb[8]  = (VkDescriptorSetLayoutBinding){ 8,  VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    wb[9]  = (VkDescriptorSetLayoutBinding){ 9,  VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT, NULL };
    wb[10] = (VkDescriptorSetLayoutBinding){ 10, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL };
    wb[11] = (VkDescriptorSetLayoutBinding){ 11, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL };
    wb[12] = (VkDescriptorSetLayoutBinding){ 12, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL };
    wb[13] = (VkDescriptorSetLayoutBinding){ 13, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    wb[14] = (VkDescriptorSetLayoutBinding){ 14, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL };

    VkDescriptorSetLayoutCreateInfo dslci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 15, .pBindings = wb
    };
    if (g_vk.vkCreateDescriptorSetLayout(g_vk.device, &dslci, NULL, &g_vk.w_dsl) != VK_SUCCESS) return -1;

    VkDescriptorPoolSize psizes[3] = {
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         10u * VF_VK_FRAMES_IN_FLIGHT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4u * VF_VK_FRAMES_IN_FLIGHT },
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,         1u * VF_VK_FRAMES_IN_FLIGHT }
    };
    VkDescriptorPoolCreateInfo dpci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = VF_VK_FRAMES_IN_FLIGHT, .poolSizeCount = 3, .pPoolSizes = psizes
    };
    if (g_vk.vkCreateDescriptorPool(g_vk.device, &dpci, NULL, &g_vk.w_dpool) != VK_SUCCESS) return -1;

    VkDescriptorSetLayout dlayouts[VF_VK_FRAMES_IN_FLIGHT] = { g_vk.w_dsl, g_vk.w_dsl };
    VkDescriptorSetAllocateInfo dsai = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = g_vk.w_dpool, .descriptorSetCount = VF_VK_FRAMES_IN_FLIGHT, .pSetLayouts = dlayouts
    };
    if (g_vk.vkAllocateDescriptorSets(g_vk.device, &dsai, g_vk.w_dsets) != VK_SUCCESS) return -1;

    for (uint32_t f = 0; f < VF_VK_FRAMES_IN_FLIGHT; ++f) {
        if (vk_create_buffer((VkDeviceSize)VF_VK_MAX_DYN * 48u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ssbo_dyn[f], &g_vk.ssbo_dyn_mem[f], &g_vk.ssbo_dyn_mapped[f]) != 0) return -1;
        if (vk_create_buffer((VkDeviceSize)VF_VK_MAX_LIGHTS * 48u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ssbo_lights[f], &g_vk.ssbo_lights_mem[f], &g_vk.ssbo_lights_mapped[f]) != 0) return -1;
        if (vk_create_buffer((VkDeviceSize)VF_VK_MAX_CMDS * 16u, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.indirect_buf[f], &g_vk.indirect_mem[f], &g_vk.indirect_mapped[f]) != 0) return -1;
        if (vk_create_buffer(sizeof(vf_vk_world_ubo_t), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.world_ubo[f], &g_vk.world_ubo_mem[f], &g_vk.world_ubo_mapped[f]) != 0) return -1;
        if (vk_create_buffer((VkDeviceSize)VF_VK_MAX_FLORA * 8u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ssbo_flora[f], &g_vk.ssbo_flora_mem[f], &g_vk.ssbo_flora_mapped[f]) != 0) return -1;
        if (vk_create_buffer(17u * 16u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ssbo_flora_field[f], &g_vk.ssbo_flora_field_mem[f], &g_vk.ssbo_flora_field_mapped[f]) != 0) return -1;
        if (vk_create_buffer(VF_VK_FP_BYTES, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.fp_stage[f], &g_vk.fp_stage_mem[f], &g_vk.fp_stage_mapped[f]) != 0) return -1;
        if (vk_create_buffer(64u * 32u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                             &g_vk.ssbo_bodies[f], &g_vk.ssbo_bodies_mem[f], &g_vk.ssbo_bodies_mapped[f]) != 0) return -1;
        memset(g_vk.ssbo_bodies_mapped[f], 0, 64u * 32u);
        {
            float *b0 = (float *)g_vk.ssbo_bodies_mapped[f];
            b0[3] = 1.0f; /* scale = 1.0 */
            b0[7] = 1.0f; /* quat.w = 1.0 */
        }

        VkDescriptorBufferInfo bi_faces   = { g_vk.ssbo_faces,     0, (VkDeviceSize)VF_VK_MAX_FACES * 8u };
        VkDescriptorBufferInfo bi_origins = { g_vk.ssbo_origins,   0, (VkDeviceSize)VF_VK_MAX_SECTIONS * 16u };
        VkDescriptorBufferInfo bi_occ     = { g_vk.ssbo_occ[f],    0, VF_VK_OCC_BYTES };
        VkDescriptorBufferInfo bi_dyn     = { g_vk.ssbo_dyn[f],    0, (VkDeviceSize)VF_VK_MAX_DYN * 48u };
        VkDescriptorBufferInfo bi_macro   = { g_vk.ssbo_macro[f],  0, VF_VK_MACRO_BYTES };
        VkDescriptorBufferInfo bi_lights  = { g_vk.ssbo_lights[f], 0, (VkDeviceSize)VF_VK_MAX_LIGHTS * 48u };
        VkDescriptorBufferInfo bi_ubo     = { g_vk.world_ubo[f],   0, sizeof(vf_vk_world_ubo_t) };

        VkDescriptorImageInfo ii_arr  = { g_vk.tex_sampler, g_vk.tex_array_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkDescriptorImageInfo ii_sun  = { g_vk.sky_sampler, g_vk.sun_view,       VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkDescriptorImageInfo ii_moon = { g_vk.sky_sampler, g_vk.moon_view,      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };

        VkDescriptorBufferInfo bi_flora  = { g_vk.ssbo_flora[f],       0, (VkDeviceSize)VF_VK_MAX_FLORA * 8u };
        VkDescriptorBufferInfo bi_ffield = { g_vk.ssbo_flora_field[f], 0, 17u * 16u };
        VkDescriptorImageInfo  ii_fp     = { g_vk.fp_sampler, g_vk.fp_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkDescriptorBufferInfo bi_tmeta  = { g_vk.ssbo_tex_meta, 0, (VkDeviceSize)VF_VK_MAX_TEX_LAYERS * 4u };
        VkDescriptorBufferInfo bi_bodies = { g_vk.ssbo_bodies[f], 0, (VkDeviceSize)(64u * 32u) };

        VkWriteDescriptorSet wr[15] = {0};
        wr[0]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 0,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_faces };
        wr[1]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 1,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_origins };
        wr[2]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 2,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_occ };
        wr[3]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 3,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_dyn };
        wr[4]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 4,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_macro };
        wr[5]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 5,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_lights };
        wr[6]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 6,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_arr };
        wr[7]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 7,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_sun };
        wr[8]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 8,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_moon };
        wr[9]  = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 9,  .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &bi_ubo };
        wr[10] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 10, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_flora };
        wr[11] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 11, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_ffield };
        wr[12] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 12, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii_fp };
        wr[13] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 13, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_tmeta };
        wr[14] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_vk.w_dsets[f], .dstBinding = 14, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi_bodies };
        g_vk.vkUpdateDescriptorSets(g_vk.device, 15, wr, 0, NULL);
    }

    VkPushConstantRange pcr = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(vf_vk_sky_push_t) };
    VkPipelineLayoutCreateInfo plci = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &g_vk.w_dsl,
        .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr
    };
    if (g_vk.vkCreatePipelineLayout(g_vk.device, &plci, NULL, &g_vk.w_pipe_layout) != VK_SUCCESS) return -1;

    VkFormat gbuf_fmts[3] = {
        VK_FORMAT_R8G8B8A8_UNORM,
        VK_FORMAT_R8G8B8A8_UNORM,
        VK_FORMAT_R16G16B16A16_SFLOAT
    };
    g_vk.w_pipe_solid = vk_build_pipeline_ex(spv_vk_solid_vert, spv_vk_solid_vert_size,
                                             spv_vk_solid_frag, spv_vk_solid_frag_size,
                                             g_vk.w_pipe_layout, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                             VK_CULL_MODE_BACK_BIT, VK_TRUE, VK_TRUE, VK_FALSE,
                                             3u, gbuf_fmts, VK_FORMAT_D32_SFLOAT);
    g_vk.w_pipe_dyn = vk_build_pipeline_ex(spv_vk_dyn_vert, spv_vk_dyn_vert_size,
                                           spv_vk_solid_frag, spv_vk_solid_frag_size,
                                           g_vk.w_pipe_layout, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                           VK_CULL_MODE_BACK_BIT, VK_TRUE, VK_TRUE, VK_FALSE,
                                           3u, gbuf_fmts, VK_FORMAT_D32_SFLOAT);
    g_vk.w_pipe_flora = vk_build_pipeline_ex(spv_vk_flora_vert, spv_vk_flora_vert_size,
                                             spv_vk_flora_frag, spv_vk_flora_frag_size,
                                             g_vk.w_pipe_layout, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                             VK_CULL_MODE_NONE, VK_TRUE, VK_TRUE, VK_FALSE,
                                             3u, gbuf_fmts, VK_FORMAT_D32_SFLOAT);
    g_vk.w_pipe_sky = vk_build_pipeline(spv_vk_sky_vert, spv_vk_sky_vert_size,
                                        spv_vk_sky_frag, spv_vk_sky_frag_size,
                                        g_vk.w_pipe_layout, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                        VK_CULL_MODE_NONE, VK_FALSE, VK_FALSE, VK_TRUE,
                                        VK_FORMAT_D32_SFLOAT);
    g_vk.w_pipe_outline = vk_build_pipeline(spv_vk_outline_vert, spv_vk_outline_vert_size,
                                            spv_vk_outline_frag, spv_vk_outline_frag_size,
                                            g_vk.w_pipe_layout, VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
                                            VK_CULL_MODE_NONE, VK_TRUE, VK_FALSE, VK_TRUE,
                                            VK_FORMAT_D32_SFLOAT);
    if (!g_vk.w_pipe_solid || !g_vk.w_pipe_dyn || !g_vk.w_pipe_flora || !g_vk.w_pipe_sky || !g_vk.w_pipe_outline) return -1;

    VkSamplerCreateInfo gsci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
    };
    if (g_vk.vkCreateSampler(g_vk.device, &gsci, NULL, &g_vk.gbuf_sampler) != VK_SUCCESS) return -1;

    VkDescriptorSetLayoutBinding lb[4] = {
        { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 3, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,          1, VK_SHADER_STAGE_COMPUTE_BIT, NULL }
    };
    VkDescriptorSetLayoutCreateInfo ldci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 4, .pBindings = lb };
    if (g_vk.vkCreateDescriptorSetLayout(g_vk.device, &ldci, NULL, &g_vk.light_dsl) != VK_SUCCESS) return -1;

    VkDescriptorSetLayoutBinding cb[6] = {
        { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { 3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { 4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { 5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL }
    };
    VkDescriptorSetLayoutCreateInfo cdci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 6, .pBindings = cb };
    if (g_vk.vkCreateDescriptorSetLayout(g_vk.device, &cdci, NULL, &g_vk.comp_dsl) != VK_SUCCESS) return -1;

    VkDescriptorPoolSize lc_sizes[3] = {
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 8u },
        { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,          1u },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         1u }
    };
    VkDescriptorPoolCreateInfo lcpci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 2u, .poolSizeCount = 3u, .pPoolSizes = lc_sizes
    };
    if (g_vk.vkCreateDescriptorPool(g_vk.device, &lcpci, NULL, &g_vk.lc_dpool) != VK_SUCCESS) return -1;

    VkDescriptorSetLayout lc_layouts[2] = { g_vk.light_dsl, g_vk.comp_dsl };
    VkDescriptorSet       lc_sets[2] = {0};
    VkDescriptorSetAllocateInfo lcsai = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = g_vk.lc_dpool, .descriptorSetCount = 2u, .pSetLayouts = lc_layouts
    };
    if (g_vk.vkAllocateDescriptorSets(g_vk.device, &lcsai, lc_sets) != VK_SUCCESS) return -1;
    g_vk.light_dset = lc_sets[0];
    g_vk.comp_dset  = lc_sets[1];

    /* Auto-Exposure SSBO (16B: exposure, avg_lum, pad, pad) */
    if (vk_create_buffer(16u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                         &g_vk.ssbo_exposure, &g_vk.ssbo_exposure_mem, &g_vk.ssbo_exposure_mapped) != 0) return -1;
    { float init_exp[4] = { 1.0f, 0.25f, 0.0f, 0.0f }; memcpy(g_vk.ssbo_exposure_mapped, init_exp, 16u); }

    /* Bloom & Exposure Descriptor Set Layouts + Pool */
    VkDescriptorSetLayoutBinding bb[2] = {
        { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,          1, VK_SHADER_STAGE_COMPUTE_BIT, NULL }
    };
    VkDescriptorSetLayoutCreateInfo bdci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2, .pBindings = bb };
    if (g_vk.vkCreateDescriptorSetLayout(g_vk.device, &bdci, NULL, &g_vk.bloom_dsl) != VK_SUCCESS) return -1;

    VkDescriptorSetLayoutBinding eb[2] = {
        { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL },
        { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         1, VK_SHADER_STAGE_COMPUTE_BIT, NULL }
    };
    VkDescriptorSetLayoutCreateInfo edci = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2, .pBindings = eb };
    if (g_vk.vkCreateDescriptorSetLayout(g_vk.device, &edci, NULL, &g_vk.exp_dsl) != VK_SUCCESS) return -1;

    VkDescriptorPoolSize bp_sizes[3] = {
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 8u },
        { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,          7u },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         1u }
    };
    VkDescriptorPoolCreateInfo bppci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 8u, .poolSizeCount = 3u, .pPoolSizes = bp_sizes
    };
    if (g_vk.vkCreateDescriptorPool(g_vk.device, &bppci, NULL, &g_vk.bloom_dpool) != VK_SUCCESS) return -1;

    VkDescriptorSetLayout bp_layouts[8] = {
        g_vk.bloom_dsl, g_vk.bloom_dsl, g_vk.bloom_dsl, g_vk.bloom_dsl,
        g_vk.bloom_dsl, g_vk.bloom_dsl, g_vk.bloom_dsl, g_vk.exp_dsl
    };
    VkDescriptorSet bp_sets[8] = {0};
    VkDescriptorSetAllocateInfo bpsai = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = g_vk.bloom_dpool, .descriptorSetCount = 8u, .pSetLayouts = bp_layouts
    };
    if (g_vk.vkAllocateDescriptorSets(g_vk.device, &bpsai, bp_sets) != VK_SUCCESS) return -1;
    for (uint32_t i = 0; i < VF_VK_BLOOM_MIPS; ++i) g_vk.bloom_down_dset[i] = bp_sets[i];
    for (uint32_t i = 0; i < VF_VK_BLOOM_MIPS - 1u; ++i) g_vk.bloom_up_dset[i] = bp_sets[4u + i];
    g_vk.exp_dset = bp_sets[7];

    VkDescriptorSetLayout l_sets[2] = { g_vk.w_dsl, g_vk.light_dsl };
    VkPipelineLayoutCreateInfo lplci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 2, .pSetLayouts = l_sets };
    if (g_vk.vkCreatePipelineLayout(g_vk.device, &lplci, NULL, &g_vk.light_pipe_layout) != VK_SUCCESS) return -1;

    VkShaderModule cs = vk_make_shader(spv_vk_light_comp, spv_vk_light_comp_size);
    if (!cs) return -1;
    VkComputePipelineCreateInfo cpci = {
        .sType  = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage  = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = cs, .pName = "main" },
        .layout = g_vk.light_pipe_layout
    };
    if (g_vk.vkCreateComputePipelines(g_vk.device, VK_NULL_HANDLE, 1, &cpci, NULL, &g_vk.w_pipe_light) != VK_SUCCESS) return -1;
    g_vk.vkDestroyShaderModule(g_vk.device, cs, NULL);

    /* Bloom Down / Up & Exposure Compute Pipelines */
    VkPushConstantRange pc16 = { VK_SHADER_STAGE_COMPUTE_BIT, 0u, 16u };
    VkPipelineLayoutCreateInfo bplci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &g_vk.bloom_dsl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pc16 };
    if (g_vk.vkCreatePipelineLayout(g_vk.device, &bplci, NULL, &g_vk.bloom_pipe_layout) != VK_SUCCESS) return -1;

    VkPipelineLayoutCreateInfo eplci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &g_vk.exp_dsl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pc16 };
    if (g_vk.vkCreatePipelineLayout(g_vk.device, &eplci, NULL, &g_vk.exp_pipe_layout) != VK_SUCCESS) return -1;

    { VkShaderModule m = vk_make_shader(spv_vk_bloom_down_comp, spv_vk_bloom_down_comp_size); if (!m) return -1;
      VkComputePipelineCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = m, .pName = "main" }, .layout = g_vk.bloom_pipe_layout };
      if (g_vk.vkCreateComputePipelines(g_vk.device, VK_NULL_HANDLE, 1, &ci, NULL, &g_vk.w_pipe_bloom_down) != VK_SUCCESS) return -1;
      g_vk.vkDestroyShaderModule(g_vk.device, m, NULL); }
    { VkShaderModule m = vk_make_shader(spv_vk_bloom_up_comp, spv_vk_bloom_up_comp_size); if (!m) return -1;
      VkComputePipelineCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = m, .pName = "main" }, .layout = g_vk.bloom_pipe_layout };
      if (g_vk.vkCreateComputePipelines(g_vk.device, VK_NULL_HANDLE, 1, &ci, NULL, &g_vk.w_pipe_bloom_up) != VK_SUCCESS) return -1;
      g_vk.vkDestroyShaderModule(g_vk.device, m, NULL); }
    { VkShaderModule m = vk_make_shader(spv_vk_exposure_comp, spv_vk_exposure_comp_size); if (!m) return -1;
      VkComputePipelineCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = m, .pName = "main" }, .layout = g_vk.exp_pipe_layout };
      if (g_vk.vkCreateComputePipelines(g_vk.device, VK_NULL_HANDLE, 1, &ci, NULL, &g_vk.w_pipe_exposure) != VK_SUCCESS) return -1;
      g_vk.vkDestroyShaderModule(g_vk.device, m, NULL); }

    VkDescriptorSetLayout c_sets[2] = { g_vk.w_dsl, g_vk.comp_dsl };
    VkPipelineLayoutCreateInfo cplci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 2, .pSetLayouts = c_sets };
    if (g_vk.vkCreatePipelineLayout(g_vk.device, &cplci, NULL, &g_vk.comp_pipe_layout) != VK_SUCCESS) return -1;

    g_vk.w_pipe_comp = vk_build_pipeline(spv_vk_composite_vert, spv_vk_composite_vert_size,
                                         spv_vk_composite_frag, spv_vk_composite_frag_size,
                                         g_vk.comp_pipe_layout, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                                         VK_CULL_MODE_NONE, VK_FALSE, VK_FALSE, VK_FALSE,
                                         VK_FORMAT_D32_SFLOAT);
    if (!g_vk.w_pipe_comp) return -1;

    g_vk.world_ready = 1;
    vk_update_deferred_dsets();
    printf("[VoxelFlow][VK] 3D World Pipeline ready (Mipmaps+Aniso8x + HDR GGX + Bloom + Auto-Exposure + AgX)\n");
    fflush(stdout);
    return 0;
}

