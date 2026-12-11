#include "vf_vk_internal.h"

void vk_begin_cmd_and_pass(int fb_w, int fb_h, const float clear_rgb[3], int with_depth) {
    if (g_vk.need_recreate) {
        g_vk.vkDeviceWaitIdle(g_vk.device);
        vk_destroy_swapchain();
        if (vk_create_swapchain(fb_w, fb_h) != 0) return;
        g_vk.need_recreate = 0;
    }

    vk_flush_pending_tex();
    uint32_t f = g_vk.frame_idx;
    g_vk.vkWaitForFences(g_vk.device, 1, &g_vk.in_flight_fence[f], VK_TRUE, UINT64_MAX);

    uint32_t img_idx = 0;
    VkResult acq = g_vk.vkAcquireNextImageKHR(g_vk.device, g_vk.swapchain, UINT64_MAX,
                                              g_vk.img_avail_sem[f], VK_NULL_HANDLE, &img_idx);
    if (acq == VK_ERROR_OUT_OF_DATE_KHR) {
        g_vk.vkDeviceWaitIdle(g_vk.device);
        vk_destroy_swapchain();
        if (vk_create_swapchain(fb_w, fb_h) != 0) return;
        acq = g_vk.vkAcquireNextImageKHR(g_vk.device, g_vk.swapchain, UINT64_MAX,
                                         g_vk.img_avail_sem[f], VK_NULL_HANDLE, &img_idx);
        if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) {
            printf("[VoxelFlow][VK] Acquire retry failed: %d\n", (int)acq);
            fflush(stdout);
            return;
        }
    }
    g_vk.cur_img_idx = img_idx;
    g_vk.ui_ssbo_cursor = 0u;
    g_vk.vkResetFences(g_vk.device, 1, &g_vk.in_flight_fence[f]);

    VkCommandBuffer cmd = g_vk.cmd_bufs[f];
    g_vk.vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    g_vk.vkBeginCommandBuffer(cmd, &bi);

    VkImageMemoryBarrier to_col = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = g_vk.swap_images[img_idx],
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
    };
    g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                              VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                              0, 0, NULL, 0, NULL, 1, &to_col);

    if (with_depth) {
        VkImageMemoryBarrier to_dep = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.depth_image,
            .subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 },
            .dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                  VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
                                  0, 0, NULL, 0, NULL, 1, &to_dep);
    }

    VkRenderingAttachmentInfo color_att = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = g_vk.swap_views[img_idx],
        .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue.color = {{ clear_rgb[0], clear_rgb[1], clear_rgb[2], 1.0f }}
    };
    VkRenderingAttachmentInfo depth_att = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = g_vk.depth_view,
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .clearValue.depthStencil = { 1.0f, 0u }
    };

    VkRenderingInfo ri = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = { {0, 0}, g_vk.swap_extent },
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &color_att,
        .pDepthAttachment = with_depth ? &depth_att : NULL
    };
    g_vk.vkCmdBeginRendering(cmd, &ri);
    g_vk.world_frame_open = 1;
}

void vk_end_pass_and_present(void) {
    if (!g_vk.world_frame_open) return;
    uint32_t f = g_vk.frame_idx;
    VkCommandBuffer cmd = g_vk.cmd_bufs[f];

    g_vk.vkCmdEndRendering(cmd);

    VkImageMemoryBarrier to_pres = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = g_vk.swap_images[g_vk.cur_img_idx],
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
    };
    g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                              VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                              0, 0, NULL, 0, NULL, 1, &to_pres);
    g_vk.vkEndCommandBuffer(cmd);

    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .waitSemaphoreCount = 1, .pWaitSemaphores = &g_vk.img_avail_sem[f],
        .pWaitDstStageMask = &wait_stage,
        .commandBufferCount = 1, .pCommandBuffers = &cmd,
        .signalSemaphoreCount = 1, .pSignalSemaphores = &g_vk.render_done_sem[g_vk.cur_img_idx]
    };
    static int s_pres_diag = 0;
    if (!s_pres_diag) { printf("[VoxelFlow][VK] end_pass: submitting frame f=%u img=%u\n", f, g_vk.cur_img_idx); fflush(stdout); }
    VkResult sub_res = g_vk.vkQueueSubmit(g_vk.gfx_queue, 1, &si, g_vk.in_flight_fence[f]);
    if (!s_pres_diag) { printf("[VoxelFlow][VK] end_pass: submit_res=%d\n", (int)sub_res); fflush(stdout); }

    VkPresentInfoKHR pi = {
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1, .pWaitSemaphores = &g_vk.render_done_sem[g_vk.cur_img_idx],
        .swapchainCount = 1, .pSwapchains = &g_vk.swapchain,
        .pImageIndices = &g_vk.cur_img_idx
    };
    VkResult pres = g_vk.vkQueuePresentKHR(g_vk.gfx_queue, &pi);
    if (!s_pres_diag) {
        s_pres_diag = 1;
        printf("[VoxelFlow][VK] end_pass: present_res=%d\n", (int)pres);
        fflush(stdout);
    }
    if (pres == VK_ERROR_OUT_OF_DATE_KHR || pres == VK_SUBOPTIMAL_KHR) {
        g_vk.need_recreate = 1;
    }

    g_vk.frame_idx = (f + 1u) % VF_VK_FRAMES_IN_FLIGHT;
    g_vk.global_frame++;
    g_vk.world_frame_open = 0;
}

void vk_set_3d_viewport(VkCommandBuffer cmd) {
    /* Negative height flips OpenGL clip-space Y into Vulkan clip-space Y while keeping CCW winding */
    VkViewport vp = { 0.0f, (float)g_vk.swap_extent.height, (float)g_vk.swap_extent.width, -(float)g_vk.swap_extent.height, 0.0f, 1.0f };
    VkRect2D   sc = { {0, 0}, g_vk.swap_extent };
    g_vk.vkCmdSetViewport(cmd, 0, 1, &vp);
    g_vk.vkCmdSetScissor(cmd, 0, 1, &sc);
}

void vk_update_world_ubo(const float vp[16], const float cam[3], const float fog[3], float fog_end) {
    vf_vk_world_ubo_t ubo = {0};
    memcpy(ubo.view_proj, vp, 64);
    ubo.cam_pos[0] = cam[0]; ubo.cam_pos[1] = cam[1]; ubo.cam_pos[2] = cam[2];
    ubo.fog_color_end[0] = fog[0]; ubo.fog_color_end[1] = fog[1]; ubo.fog_color_end[2] = fog[2];
    ubo.fog_color_end[3] = fog_end;
    uint32_t f_ubo = g_vk.frame_idx;
    ubo.occ_origin_count[0] = g_vk.occ_origin[f_ubo][0];
    ubo.occ_origin_count[1] = g_vk.occ_origin[f_ubo][1];
    ubo.occ_origin_count[2] = g_vk.occ_origin[f_ubo][2];
    ubo.occ_origin_count[3] = (int32_t)g_vk.light_count;
    ubo.ambient_frame[0] = g_vk.ambient[0];
    ubo.ambient_frame[1] = g_vk.ambient[1];
    ubo.ambient_frame[2] = g_vk.ambient[2];
    memcpy(&ubo.ambient_frame[3], &g_vk.global_frame, 4);
    memcpy(g_vk.world_ubo_mapped[g_vk.frame_idx], &ubo, sizeof(ubo));
}

void vk_flush_gbuf_to_swapchain(void) {
    if (!g_vk.gbuf_pass_open) return;
    uint32_t f = g_vk.frame_idx;
    VkCommandBuffer cmd = g_vk.cmd_bufs[f];

    g_vk.vkCmdEndRendering(cmd);

    VkImageMemoryBarrier to_comp[4] = {0};
    VkImage gimgs[3] = { g_vk.g_albedo, g_vk.g_normal, g_vk.g_relpos };
    for (int i = 0; i < 3; ++i) {
        to_comp[i].sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        to_comp[i].oldLayout           = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        to_comp[i].newLayout           = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        to_comp[i].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_comp[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_comp[i].image               = gimgs[i];
        to_comp[i].subresourceRange    = (VkImageSubresourceRange){ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        to_comp[i].srcAccessMask       = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        to_comp[i].dstAccessMask       = VK_ACCESS_SHADER_READ_BIT;
    }
    to_comp[3].sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    to_comp[3].oldLayout           = VK_IMAGE_LAYOUT_UNDEFINED;
    to_comp[3].newLayout           = VK_IMAGE_LAYOUT_GENERAL;
    to_comp[3].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_comp[3].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_comp[3].image               = g_vk.g_light;
    to_comp[3].subresourceRange    = (VkImageSubresourceRange){ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    to_comp[3].dstAccessMask       = VK_ACCESS_SHADER_WRITE_BIT;
    g_vk.vkCmdPipelineBarrier(cmd,
                              VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                              0, 0, NULL, 0, NULL, 4, to_comp);

    g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.w_pipe_light);
    VkDescriptorSet l_sets[2] = { g_vk.w_dsets[f], g_vk.light_dset };
    g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.light_pipe_layout,
                                 0, 2, l_sets, 0, NULL);
    uint32_t gx = (g_vk.swap_extent.width  + 7u) / 8u;
    uint32_t gy = (g_vk.swap_extent.height + 7u) / 8u;
    g_vk.vkCmdDispatch(cmd, gx, gy, 1u);

    /* Transition g_light GENERAL -> SHADER_READ_ONLY_OPTIMAL for Bloom, Exposure & Composite */
    VkImageMemoryBarrier light_ro = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .oldLayout = VK_IMAGE_LAYOUT_GENERAL, .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = g_vk.g_light, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
    };
    g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                              0, 0, NULL, 0, NULL, 1, &light_ro);

    /* Pass 2B: GPU Auto-Exposure (1 workgroup = 256 stratified samples) */
    {
        g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.w_pipe_exposure);
        g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.exp_pipe_layout, 0, 1, &g_vk.exp_dset, 0, NULL);
        float exp_pc[4] = {
            g_vk.world_clear_rgb[0] * g_vk.world_clear_rgb[0],
            g_vk.world_clear_rgb[1] * g_vk.world_clear_rgb[1],
            g_vk.world_clear_rgb[2] * g_vk.world_clear_rgb[2],
            0.045f
        };
        g_vk.vkCmdPushConstants(cmd, g_vk.exp_pipe_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 16u, exp_pc);
        g_vk.vkCmdDispatch(cmd, 1u, 1u, 1u);
    }

    /* Pass 2C: Dual-Kawase HDR Bloom Pyramid (4 down + 3 up) */
    g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.w_pipe_bloom_down);
    for (uint32_t i = 0; i < VF_VK_BLOOM_MIPS; ++i) {
        VkImageMemoryBarrier bs[2];
        uint32_t bcnt = 0u;
        if (i > 0u) {
            bs[bcnt++] = (VkImageMemoryBarrier){
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .oldLayout = VK_IMAGE_LAYOUT_GENERAL, .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = g_vk.g_bloom[i - 1u], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
                .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
            };
        }
        bs[bcnt++] = (VkImageMemoryBarrier){
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_GENERAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.g_bloom[i], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            .dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                  0, 0, NULL, 0, NULL, bcnt, bs);
        g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.bloom_pipe_layout, 0, 1, &g_vk.bloom_down_dset[i], 0, NULL);
        float bpc[4] = { 1.35f, 0.50f, (i == 0u) ? 1.0f : 0.0f, 0.0f };
        g_vk.vkCmdPushConstants(cmd, g_vk.bloom_pipe_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 16u, bpc);
        g_vk.vkCmdDispatch(cmd, (g_vk.bloom_ext[i].width + 7u) / 8u, (g_vk.bloom_ext[i].height + 7u) / 8u, 1u);
    }
    {
        VkImageMemoryBarrier b_last = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_GENERAL, .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.g_bloom[VF_VK_BLOOM_MIPS - 1u], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                  0, 0, NULL, 0, NULL, 1, &b_last);
    }
    g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.w_pipe_bloom_up);
    for (uint32_t i = 0; i < VF_VK_BLOOM_MIPS - 1u; ++i) {
        uint32_t dst_i = (VF_VK_BLOOM_MIPS - 2u) - i;
        VkImageMemoryBarrier to_gen = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, .newLayout = VK_IMAGE_LAYOUT_GENERAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.g_bloom[dst_i], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            .srcAccessMask = VK_ACCESS_SHADER_READ_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                  0, 0, NULL, 0, NULL, 1, &to_gen);
        g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_vk.bloom_pipe_layout, 0, 1, &g_vk.bloom_up_dset[i], 0, NULL);
        float upc[4] = { 1.25f, 0.85f, 0.0f, 0.0f };
        g_vk.vkCmdPushConstants(cmd, g_vk.bloom_pipe_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 16u, upc);
        g_vk.vkCmdDispatch(cmd, (g_vk.bloom_ext[dst_i].width + 7u) / 8u, (g_vk.bloom_ext[dst_i].height + 7u) / 8u, 1u);
        VkImageMemoryBarrier to_ro = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_GENERAL, .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.g_bloom[dst_i], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                  0, 0, NULL, 0, NULL, 1, &to_ro);
    }

    VkMemoryBarrier exp_bar = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
    };
    VkImageMemoryBarrier swap_bar = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = g_vk.swap_images[g_vk.cur_img_idx],
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
    };
    g_vk.vkCmdPipelineBarrier(cmd,
                              VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                              VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                              0, 1, &exp_bar, 0, NULL, 1, &swap_bar);

    VkRenderingAttachmentInfo col_att = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = g_vk.swap_views[g_vk.cur_img_idx],
        .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue.color = {{ g_vk.world_clear_rgb[0], g_vk.world_clear_rgb[1], g_vk.world_clear_rgb[2], 1.0f }}
    };
    VkRenderingAttachmentInfo dep_att = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = g_vk.depth_view,
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
        .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE
    };
    VkRenderingInfo ri = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = { {0, 0}, g_vk.swap_extent },
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &col_att,
        .pDepthAttachment = &dep_att
    };
    g_vk.vkCmdBeginRendering(cmd, &ri);

    /* 1) Sky (sun/moon) behind composite */
    if (g_vk.sky_has_data) {
        vk_set_3d_viewport(cmd);
        g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_sky);
        g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_layout,
                                     0, 1, &g_vk.w_dsets[f], 0, NULL);
        if (g_vk.sky_sun_alpha > 0.01f && g_vk.sky_sun_dir[1] > -0.25f) {
            vf_vk_sky_push_t sp = {
                { g_vk.sky_sun_dir[0], g_vk.sky_sun_dir[1], g_vk.sky_sun_dir[2], 18.0f },
                { g_vk.sky_sun_tint[0], g_vk.sky_sun_tint[1], g_vk.sky_sun_tint[2], g_vk.sky_sun_alpha }
            };
            g_vk.vkCmdPushConstants(cmd, g_vk.w_pipe_layout,
                                    VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                    0, sizeof(sp), &sp);
            g_vk.vkCmdDraw(cmd, 6, 1, 0, 0);
        }
        if (g_vk.sky_moon_alpha > 0.01f && g_vk.sky_moon_dir[1] > -0.25f) {
            vf_vk_sky_push_t sp = {
                { g_vk.sky_moon_dir[0], g_vk.sky_moon_dir[1], g_vk.sky_moon_dir[2], 13.0f },
                { g_vk.sky_moon_tint[0], g_vk.sky_moon_tint[1], g_vk.sky_moon_tint[2], g_vk.sky_moon_alpha }
            };
            g_vk.vkCmdPushConstants(cmd, g_vk.w_pipe_layout,
                                    VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                    0, sizeof(sp), &sp);
            g_vk.vkCmdDraw(cmd, 6, 1, 0, 0);
        }
    }

    /* 2) Composite G-Buffer + Checkerboard/VRS Light */
    {
        VkViewport vp = { 0.0f, 0.0f, (float)g_vk.swap_extent.width, (float)g_vk.swap_extent.height, 0.0f, 1.0f };
        VkRect2D   sc = { {0, 0}, g_vk.swap_extent };
        g_vk.vkCmdSetViewport(cmd, 0, 1, &vp);
        g_vk.vkCmdSetScissor(cmd, 0, 1, &sc);
        g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_comp);
        VkDescriptorSet c_sets[2] = { g_vk.w_dsets[f], g_vk.comp_dset };
        g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.comp_pipe_layout,
                                     0, 2, c_sets, 0, NULL);
        g_vk.vkCmdDraw(cmd, 3u, 1u, 0u, 0u);
    }

    /* 3) Exact Sub-Voxel Block Outline with depth test against G-Buffer depth */
    if (g_vk.out_has && g_vk.out_box_count > 0u) {
        vk_set_3d_viewport(cmd);
        g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_outline);
        g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_layout,
                                     0, 1, &g_vk.w_dsets[f], 0, NULL);
        for (uint32_t bi = 0u; bi < g_vk.out_box_count; ++bi) {
            vf_vk_out_push_t op;
            memcpy(op.box_min,  g_vk.out_box_min[bi],  16u);
            memcpy(op.box_size, g_vk.out_box_size[bi], 16u);
            g_vk.vkCmdPushConstants(cmd, g_vk.w_pipe_layout,
                                    VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                    0, sizeof(op), &op);
            g_vk.vkCmdDraw(cmd, 24u, 1u, 0u, 0u);
        }
    }

    g_vk.gbuf_pass_open = 0;
}

