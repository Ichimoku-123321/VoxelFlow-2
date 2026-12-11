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


VkShaderModule vk_make_shader(const uint32_t *code, size_t bytes) {
    VkShaderModuleCreateInfo smci = {0};
    smci.sType    = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    smci.codeSize = bytes;
    smci.pCode    = code;
    VkShaderModule mod = VK_NULL_HANDLE;
    if (g_vk.vkCreateShaderModule(g_vk.device, &smci, NULL, &mod) != VK_SUCCESS) return VK_NULL_HANDLE;
    return mod;
}

VkPipeline vk_build_pipeline_ex(const uint32_t *vs_code, size_t vs_sz,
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

VkPipeline vk_build_pipeline(const uint32_t *vs_code, size_t vs_sz,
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


