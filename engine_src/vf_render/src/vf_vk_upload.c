#include "vf_vk_internal.h"

void vk_flush_pending_tex(void) {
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

