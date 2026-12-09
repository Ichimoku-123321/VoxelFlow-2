#include "vf_vk_internal.h"

static void vk_flush_pending_tex(void) {
    if (g_vk.pending_tex_count == 0u || !g_vk.device) return;
    uint32_t cnt = g_vk.pending_tex_count;
    g_vk.pending_tex_count = 0u;
    for (uint32_t i = 0u; i < cnt; ++i) {
        const vf_vk_pending_tex_t *pt = &g_vk.pending_tex[i];
        if (pt->is_ui) {
            if (g_vk.ui_tex_array && pt->layer < VF_VK_UI_TEX_LAYERS) {
                vk_upload_image_layer(g_vk.ui_tex_array, 16u, 16u, pt->layer, VF_VK_UI_TEX_LAYERS, pt->rgba);
            }
        } else {
            if (g_vk.world_ready && g_vk.tex_array && pt->layer < g_vk.tex_layers) {
                vk_upload_image_layer_mips(g_vk.tex_array, pt->w, pt->h, pt->layer, VF_VK_TEX_MIPS, pt->rgba);
            }
        }
    }
}

void vf_vk_upload_ui_tex(uint32_t layer, const void *rgba16) {
    if (!g_vk.device || !rgba16 || layer >= VF_VK_UI_TEX_LAYERS) return;
    if (g_vk.world_frame_open) {
        if (g_vk.pending_tex_count < VF_VK_PENDING_TEX_MAX) {
            vf_vk_pending_tex_t *pt = &g_vk.pending_tex[g_vk.pending_tex_count++];
            pt->is_ui = 1u; pt->layer = (uint16_t)layer; pt->w = 16u; pt->h = 16u;
            memcpy(pt->rgba, rgba16, 16u * 16u * 4u);
        }
        return;
    }
    vk_upload_image_layer(g_vk.ui_tex_array, 16, 16, layer, VF_VK_UI_TEX_LAYERS, rgba16);
}

/* ============================================================================
 * 3D World Vulkan 1.3 Initialization & Resources
 * ============================================================================ */


int vf_vk_upload_sprite_rgba(uint32_t layer, const void *rgba, uint32_t w, uint32_t h) {
    if (!g_vk.world_ready || !rgba || layer >= g_vk.tex_layers) return -1;
    if (g_vk.world_frame_open) {
        if (w <= 16u && h <= 16u && g_vk.pending_tex_count < VF_VK_PENDING_TEX_MAX) {
            vf_vk_pending_tex_t *pt = &g_vk.pending_tex[g_vk.pending_tex_count++];
            pt->is_ui = 0u; pt->layer = (uint16_t)layer; pt->w = (uint16_t)w; pt->h = (uint16_t)h;
            memcpy(pt->rgba, rgba, (size_t)w * (size_t)h * 4u);
        }
        return 0;
    }
    vk_upload_image_layer_mips(g_vk.tex_array, w, h, layer, VF_VK_TEX_MIPS, rgba);
    return 0;
}

void vf_vk_upload_sky_textures(const void *sun_rgba32, const void *moon_rgba32) {
    if (!g_vk.world_ready) return;
    if (sun_rgba32)  vk_upload_image_layer(g_vk.sun_tex,  32, 32, 0, 1, sun_rgba32);
    if (moon_rgba32) vk_upload_image_layer(g_vk.moon_tex, 32, 32, 0, 1, moon_rgba32);
}

void vf_vk_upload_tex_meta(const uint32_t *meta, uint32_t count) {
    if (!meta || count == 0u) return;
    if (count > VF_VK_MAX_TEX_LAYERS) count = VF_VK_MAX_TEX_LAYERS;
    memcpy(g_vk.tex_meta_cpu, meta, (size_t)count * 4u);
    if (g_vk.world_ready && g_vk.ssbo_tex_meta_mapped) {
        memcpy(g_vk.ssbo_tex_meta_mapped, g_vk.tex_meta_cpu, (size_t)count * 4u);
    }
}

void vf_vk_upload_section_body(uint32_t sec_idx, int32_t sx, int32_t sy, int32_t sz,
                               const void *faces, uint32_t face_offset, uint32_t face_count,
                               uint16_t body_id) {
    if (!g_vk.world_ready || sec_idx >= VF_VK_MAX_SECTIONS) return;
    int32_t *orig = (int32_t *)g_vk.ssbo_origins_mapped + (size_t)sec_idx * 4u;
    orig[0] = sx; orig[1] = sy; orig[2] = sz; orig[3] = (int32_t)(body_id & 63u);
    if (faces && face_count > 0 && face_offset + face_count <= VF_VK_MAX_FACES) {
        uint8_t *dst = (uint8_t *)g_vk.ssbo_faces_mapped + (size_t)face_offset * 8u;
        memcpy(dst, faces, (size_t)face_count * 8u);
    }
}

void vf_vk_upload_section(uint32_t sec_idx, int32_t sx, int32_t sy, int32_t sz,
                          const void *faces, uint32_t face_offset, uint32_t face_count) {
    vf_vk_upload_section_body(sec_idx, sx, sy, sz, faces, face_offset, face_count, 0u);
}

void vf_vk_upload_bodies(const void *xforms32, uint32_t count) {
    if (!g_vk.world_ready || !xforms32 || count == 0u) return;
    if (count > 64u) count = 64u;
    uint32_t f = g_vk.frame_idx;
    if (g_vk.ssbo_bodies_mapped[f]) {
        memcpy(g_vk.ssbo_bodies_mapped[f], xforms32, (size_t)count * 32u);
    }
}

void vf_vk_upload_occ(const int32_t origin[3], const uint32_t *occ_words, uint32_t occ_cnt,
                      const uint32_t *macro_words, uint32_t macro_cnt) {
    if (!g_vk.world_ready) return;
    memcpy(g_vk.occ_cpu_origin, origin, 12);
    if (occ_words && occ_cnt > 0 && g_vk.occ_cpu_words) {
        size_t b = (size_t)occ_cnt * 4u;
        if (b > VF_VK_OCC_BYTES) b = VF_VK_OCC_BYTES;
        memcpy(g_vk.occ_cpu_words, occ_words, b);
    }
    if (macro_words && macro_cnt > 0) {
        size_t b = (size_t)macro_cnt * 4u;
        if (b > VF_VK_MACRO_BYTES) b = VF_VK_MACRO_BYTES;
        memcpy(g_vk.occ_cpu_macro, macro_words, b);
    }
    g_vk.occ_dirty_mask = (1u << VF_VK_FRAMES_IN_FLIGHT) - 1u;
    if (g_vk.world_frame_open) {
        uint32_t f = g_vk.frame_idx;
        memcpy(g_vk.occ_origin[f], g_vk.occ_cpu_origin, 12);
        if (g_vk.occ_cpu_words) memcpy(g_vk.ssbo_occ_mapped[f], g_vk.occ_cpu_words, VF_VK_OCC_BYTES);
        memcpy(g_vk.ssbo_macro_mapped[f], g_vk.occ_cpu_macro, VF_VK_MACRO_BYTES);
        g_vk.occ_dirty_mask &= ~(1u << f);
    }
}

void vf_vk_set_lights(const void *lights, uint32_t count, const float ambient[3]) {
    if (!g_vk.world_ready) return;
    if (count > VF_VK_MAX_LIGHTS) count = VF_VK_MAX_LIGHTS;
    g_vk.light_count = count;
    memcpy(g_vk.ambient, ambient, 12);
    if (lights && count > 0) {
        memcpy(g_vk.ssbo_lights_mapped[g_vk.frame_idx], lights, (size_t)count * 48u);
    }
}

static void vk_begin_cmd_and_pass(int fb_w, int fb_h, const float clear_rgb[3], int with_depth) {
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

static void vk_end_pass_and_present(void) {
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

static void vk_set_3d_viewport(VkCommandBuffer cmd) {
    /* Negative height flips OpenGL clip-space Y into Vulkan clip-space Y while keeping CCW winding */
    VkViewport vp = { 0.0f, (float)g_vk.swap_extent.height, (float)g_vk.swap_extent.width, -(float)g_vk.swap_extent.height, 0.0f, 1.0f };
    VkRect2D   sc = { {0, 0}, g_vk.swap_extent };
    g_vk.vkCmdSetViewport(cmd, 0, 1, &vp);
    g_vk.vkCmdSetScissor(cmd, 0, 1, &sc);
}

static void vk_update_world_ubo(const float vp[16], const float cam[3], const float fog[3], float fog_end) {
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

static void vk_flush_gbuf_to_swapchain(void) {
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

void vf_vk_begin_world_frame(int fb_w, int fb_h, const float clear_rgb[3]) {
    static int s_bwf_diag = 0;
    if (!g_vk.initialized || !g_vk.world_ready) {
        if (!s_bwf_diag) {
            s_bwf_diag = 1;
            printf("[VoxelFlow][VK] begin_world_frame SKIPPED: init=%d ready=%d\n", g_vk.initialized, g_vk.world_ready);
            fflush(stdout);
        }
        return;
    }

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
        if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) return;
    }
    g_vk.cur_img_idx = img_idx;
    g_vk.ui_ssbo_cursor = 0u;
    g_vk.vkResetFences(g_vk.device, 1, &g_vk.in_flight_fence[f]);

    VkCommandBuffer cmd = g_vk.cmd_bufs[f];
    g_vk.vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    g_vk.vkBeginCommandBuffer(cmd, &bi);

    if (g_vk.fp_dirty_mask & (1u << f)) {
        memcpy(g_vk.fp_stage_mapped[f], g_vk.fp_cpu, VF_VK_FP_BYTES);
        VkImageMemoryBarrier b1 = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.fp_tex,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            .srcAccessMask = VK_ACCESS_SHADER_READ_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b1);
        VkBufferImageCopy reg = {
            .bufferOffset = 0, .bufferRowLength = 0, .bufferImageHeight = 0,
            .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
            .imageOffset = { 0, 0, 0 }, .imageExtent = { 64, 64, 1 }
        };
        g_vk.vkCmdCopyBufferToImage(cmd, g_vk.fp_stage[f], g_vk.fp_tex, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
        VkImageMemoryBarrier b2 = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_vk.fp_tex,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT
        };
        g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &b2);
        g_vk.fp_dirty_mask &= ~(1u << f);
    }
    VkImageMemoryBarrier to_gbuf[4] = {0};
    VkImage gimgs[3] = { g_vk.g_albedo, g_vk.g_normal, g_vk.g_relpos };
    for (int i = 0; i < 3; ++i) {
        to_gbuf[i].sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        to_gbuf[i].oldLayout           = VK_IMAGE_LAYOUT_UNDEFINED;
        to_gbuf[i].newLayout           = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        to_gbuf[i].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_gbuf[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        to_gbuf[i].image               = gimgs[i];
        to_gbuf[i].subresourceRange    = (VkImageSubresourceRange){ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        to_gbuf[i].dstAccessMask       = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    }
    to_gbuf[3].sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    to_gbuf[3].oldLayout           = VK_IMAGE_LAYOUT_UNDEFINED;
    to_gbuf[3].newLayout           = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    to_gbuf[3].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_gbuf[3].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_gbuf[3].image               = g_vk.depth_image;
    to_gbuf[3].subresourceRange    = (VkImageSubresourceRange){ VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 };
    to_gbuf[3].dstAccessMask       = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    g_vk.vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                              VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
                              0, 0, NULL, 0, NULL, 4, to_gbuf);

    VkRenderingAttachmentInfo g_atts[3] = {0};
    VkImageView gviews[3] = { g_vk.g_albedo_view, g_vk.g_normal_view, g_vk.g_relpos_view };
    for (int i = 0; i < 3; ++i) {
        g_atts[i].sType       = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        g_atts[i].imageView   = gviews[i];
        g_atts[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        g_atts[i].loadOp      = VK_ATTACHMENT_LOAD_OP_CLEAR;
        g_atts[i].storeOp     = VK_ATTACHMENT_STORE_OP_STORE;
        g_atts[i].clearValue.color = (VkClearColorValue){{ 0.0f, 0.0f, 0.0f, 0.0f }};
    }
    VkRenderingAttachmentInfo depth_att = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = g_vk.depth_view,
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue.depthStencil = { 1.0f, 0u }
    };
    VkRenderingInfo ri = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = { {0, 0}, g_vk.swap_extent },
        .layerCount = 1,
        .colorAttachmentCount = 3u,
        .pColorAttachments = g_atts,
        .pDepthAttachment = &depth_att
    };
    g_vk.vkCmdBeginRendering(cmd, &ri);

    memcpy(g_vk.world_clear_rgb, clear_rgb, 12);
    g_vk.sky_has_data     = 0;
    g_vk.out_has          = 0;
    g_vk.gbuf_pass_open   = 1;
    g_vk.world_frame_open = 1;

    if (g_vk.occ_dirty_mask & (1u << f)) {
        memcpy(g_vk.occ_origin[f], g_vk.occ_cpu_origin, 12);
        if (g_vk.occ_cpu_words) memcpy(g_vk.ssbo_occ_mapped[f], g_vk.occ_cpu_words, VF_VK_OCC_BYTES);
        memcpy(g_vk.ssbo_macro_mapped[f], g_vk.occ_cpu_macro, VF_VK_MACRO_BYTES);
        g_vk.occ_dirty_mask &= ~(1u << f);
    }
    if (!s_bwf_diag) {
        s_bwf_diag = 1;
        printf("[VoxelFlow][VK] begin_world_frame AFTER: open=%d fb=%dx%d clr=(%.2f,%.2f,%.2f)\n",
               g_vk.world_frame_open, fb_w, fb_h, clear_rgb[0], clear_rgb[1], clear_rgb[2]);
        fflush(stdout);
    }
}

void vf_vk_draw_sky(const float vp[16], const float sun_dir[3], const float sun_tint[3], float sun_alpha,
                    const float moon_dir[3], const float moon_tint[3], float moon_alpha) {
    if (!g_vk.world_frame_open || !g_vk.world_ready) return;
    memcpy(g_vk.sky_vp, vp, 64);
    memcpy(g_vk.sky_sun_dir, sun_dir, 12);
    memcpy(g_vk.sky_sun_tint, sun_tint, 12);
    g_vk.sky_sun_alpha = sun_alpha;
    memcpy(g_vk.sky_moon_dir, moon_dir, 12);
    memcpy(g_vk.sky_moon_tint, moon_tint, 12);
    g_vk.sky_moon_alpha = moon_alpha;
    g_vk.sky_has_data = 1;
}

void vf_vk_draw_solid(const void *cmds, uint32_t cmd_count, const float vp[16],
                      const float cam_pos[3], const float fog_color[3], float fog_end) {
    if (!g_vk.world_frame_open || !g_vk.world_ready || !cmds || cmd_count == 0u) return;
    if (cmd_count > VF_VK_MAX_CMDS) cmd_count = VF_VK_MAX_CMDS;

    uint32_t f = g_vk.frame_idx;
    memcpy(g_vk.indirect_mapped[f], cmds, (size_t)cmd_count * 16u);
    vk_update_world_ubo(vp, cam_pos, fog_color, fog_end);

    VkCommandBuffer cmd = g_vk.cmd_bufs[f];
    vk_set_3d_viewport(cmd);
    g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_solid);
    g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_layout,
                                 0, 1, &g_vk.w_dsets[f], 0, NULL);
    static int s_vk_solid_diag = 0;
    if (!s_vk_solid_diag) {
        s_vk_solid_diag = 1;
        const uint32_t *c0 = (const uint32_t *)cmds;
        printf("[VoxelFlow][VK] draw_solid: cmd_cnt=%u first=(cnt=%u inst=%u first=%u base=%u) cam=(%.1f,%.1f,%.1f) lights=%u\n",
               cmd_count, c0[0], c0[1], c0[2], c0[3], cam_pos[0], cam_pos[1], cam_pos[2], g_vk.light_count);
        fflush(stdout);
    }
    g_vk.vkCmdDrawIndirect(cmd, g_vk.indirect_buf[f], 0, cmd_count, 16u);
}

void vf_vk_draw_dynamic(const void *instances, uint32_t instance_count, const float vp[16],
                        const float cam_pos[3], const float fog_color[3], float fog_end) {
    if (!g_vk.world_frame_open || !g_vk.world_ready || !instances || instance_count == 0u) return;
    if (instance_count > VF_VK_MAX_DYN) instance_count = VF_VK_MAX_DYN;

    uint32_t f = g_vk.frame_idx;
    memcpy(g_vk.ssbo_dyn_mapped[f], instances, (size_t)instance_count * 48u);
    vk_update_world_ubo(vp, cam_pos, fog_color, fog_end);

    VkCommandBuffer cmd = g_vk.cmd_bufs[f];
    vk_set_3d_viewport(cmd);
    g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_dyn);
    g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_layout,
                                 0, 1, &g_vk.w_dsets[f], 0, NULL);
    uint32_t max_segs = 1u;
    const uint32_t *raw_dyn = (const uint32_t *)instances;
    for (uint32_t i = 0u; i < instance_count; ++i) {
        uint32_t sg = raw_dyn[i * 12u + 11u];
        if (sg > max_segs && sg <= 4u) { max_segs = sg; if (max_segs == 4u) break; }
    }
    g_vk.vkCmdDraw(cmd, max_segs * 36u, instance_count, 0u, 0u);
}

void vf_vk_upload_footprints(const uint16_t *rgba16f_64x64) {
    if (!g_vk.world_ready || !rgba16f_64x64) return;
    memcpy(g_vk.fp_cpu, rgba16f_64x64, VF_VK_FP_BYTES);
    g_vk.fp_dirty_mask = (1u << VF_VK_FRAMES_IN_FLIGHT) - 1u;
}

void vf_vk_draw_flora(const void *flora_insts, uint32_t flora_count,
                      const float wind_time[4], const float benders16[64],
                      const float vp[16], const float cam_pos[3],
                      const float fog_color[3], float fog_end)
{
    if (!g_vk.world_frame_open || !g_vk.world_ready || !flora_insts || flora_count == 0u) return;
    if (flora_count > VF_VK_MAX_FLORA) flora_count = VF_VK_MAX_FLORA;

    uint32_t f = g_vk.frame_idx;
    memcpy(g_vk.ssbo_flora_mapped[f], flora_insts, (size_t)flora_count * 8u);
    float *fld = (float *)g_vk.ssbo_flora_field_mapped[f];
    if (wind_time) memcpy(fld, wind_time, 16u);
    else memset(fld, 0, 16u);
    if (benders16) memcpy(fld + 4, benders16, 64u * sizeof(float));
    else memset(fld + 4, 0, 64u * sizeof(float));

    vk_update_world_ubo(vp, cam_pos, fog_color, fog_end);

    VkCommandBuffer cmd = g_vk.cmd_bufs[f];
    vk_set_3d_viewport(cmd);
    g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_flora);
    g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.w_pipe_layout,
                                 0, 1, &g_vk.w_dsets[f], 0, NULL);
    /* 5 blades * 2 segments * 6 verts = 60 verts per block instance */
    g_vk.vkCmdDraw(cmd, 60u, flora_count, 0u, 0u);
}

void vf_vk_draw_outline_boxes(const float vp[16], const float cam_pos[3],
                              const float *boxes_min_size_8f, uint32_t box_count) {
    if (!g_vk.world_frame_open || !g_vk.world_ready || !boxes_min_size_8f || box_count == 0u) return;
    memcpy(g_vk.out_vp, vp, 64);
    memcpy(g_vk.out_cam, cam_pos, 12);
    if (box_count > VF_VK_OUTLINE_MAX_BOXES) box_count = VF_VK_OUTLINE_MAX_BOXES;
    for (uint32_t i = 0u; i < box_count; ++i) {
        memcpy(g_vk.out_box_min[i],  boxes_min_size_8f + (size_t)i * 8u,      16u);
        memcpy(g_vk.out_box_size[i], boxes_min_size_8f + (size_t)i * 8u + 4u, 16u);
    }
    g_vk.out_box_count = box_count;
    g_vk.out_has = 1;
}

void vf_vk_draw_outline(const float vp[16], const float cam_pos[3], int32_t hx, int32_t hy, int32_t hz) {
    float box8[8] = { (float)hx, (float)hy, (float)hz, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f };
    vf_vk_draw_outline_boxes(vp, cam_pos, box8, 1u);
}

void vf_vk_end_world_frame(void) {
    static int s_wf = 0;
    if (s_wf < 2) { printf("[VoxelFlow][VK] end_world_frame #%d begin\n", s_wf); fflush(stdout); }
    if (g_vk.gbuf_pass_open) vk_flush_gbuf_to_swapchain();
    vk_end_pass_and_present();
    if (s_wf < 2) { printf("[VoxelFlow][VK] end_world_frame #%d done\n", s_wf); fflush(stdout); s_wf++; }
}

int vf_vk_render_ui(int fb_w, int fb_h, const float clear_rgb[3],
                    const void *quads, uint32_t quad_count,
                    const void *clips, uint32_t clip_count) {
    if (!g_vk.initialized || fb_w <= 0 || fb_h <= 0) return -1;

    if (g_vk.gbuf_pass_open) vk_flush_gbuf_to_swapchain();
    int standalone = !g_vk.world_frame_open;
    if (standalone) {
        vk_begin_cmd_and_pass(fb_w, fb_h, clear_rgb, 1);
    }
    if (!g_vk.world_frame_open) return -1;

    uint32_t f = g_vk.frame_idx;
    uint32_t max_quads = VF_VK_UI_SSBO_BYTES / 48u;
    uint32_t base_q = g_vk.ui_ssbo_cursor;
    uint32_t draw_q = quad_count;
    if (base_q + draw_q > max_quads) {
        draw_q = (base_q < max_quads) ? (max_quads - base_q) : 0u;
    }
    if (quads && draw_q > 0u) {
        memcpy((uint8_t *)g_vk.ui_ssbo_mapped[f] + (size_t)base_q * 48u, quads, (size_t)draw_q * 48u);
        g_vk.ui_ssbo_cursor += draw_q;
    }
    if (clips && clip_count > 0u) {
        size_t bytes = (size_t)clip_count * 16u;
        if (bytes > VF_VK_UI_UBO_BYTES) bytes = VF_VK_UI_UBO_BYTES;
        memcpy(g_vk.ui_ubo_mapped[f], clips, bytes);
    }

    if (draw_q > 0u) {
        VkCommandBuffer cmd = g_vk.cmd_bufs[f];
        VkViewport vp = { 0.0f, 0.0f, (float)g_vk.swap_extent.width, (float)g_vk.swap_extent.height, 0.0f, 1.0f };
        VkRect2D   sc = { {0, 0}, g_vk.swap_extent };
        g_vk.vkCmdSetViewport(cmd, 0, 1, &vp);
        g_vk.vkCmdSetScissor(cmd, 0, 1, &sc);
        g_vk.vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.ui_pipe);
        g_vk.vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_vk.ui_pipe_layout,
                                     0, 1, &g_vk.ui_dsets[f], 0, NULL);
        vf_vk_push_ui_t push = {
            { (float)g_vk.swap_extent.width, (float)g_vk.swap_extent.height },
            0u, 0u
        };
        g_vk.vkCmdPushConstants(cmd, g_vk.ui_pipe_layout,
                                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                0, sizeof(push), &push);
        g_vk.vkCmdDraw(cmd, draw_q * 6u, 1u, base_q * 6u, 0u);
    }

    if (standalone) {
        vk_end_pass_and_present();
    }
    return 0;
}

