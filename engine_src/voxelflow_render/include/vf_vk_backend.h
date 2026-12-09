#ifndef VF_VK_BACKEND_H
#define VF_VK_BACKEND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow Vulkan 1.3 DOD Backend (Dynamic Rendering + Pre-baked SPIR-V)
 * - Zero runtime shader compilation (SPIR-V baked at build time via glslc)
 * - Zero static libvulkan link dependency (loaded dynamically + SDL3 surface)
 * ============================================================================ */

int  vf_vk_init(uint64_t sdl_window_ptr, int fb_w, int fb_h);
int  vf_vk_is_active(void);
void vf_vk_resize(int fb_w, int fb_h);
void vf_vk_set_vsync(int enabled);
int  vf_vk_get_vsync(void);
void vf_vk_wait_idle(void);
void vf_vk_shutdown(void);

void vf_vk_upload_ui_tex(uint32_t layer, const void *rgba16);
int  vf_vk_render_ui(int fb_w, int fb_h, const float clear_rgb[3],
                     const void *quads, uint32_t quad_count,
                     const void *clips, uint32_t clip_count);

/* 3D World Vulkan 1.3 Pipeline */
int  vf_vk_world_init(uint32_t tex_size, uint32_t tex_layers);
int  vf_vk_upload_sprite_rgba(uint32_t layer, const void *rgba, uint32_t w, uint32_t h);
void vf_vk_upload_tex_meta(const uint32_t *meta, uint32_t count);
void vf_vk_upload_sky_textures(const void *sun_rgba32, const void *moon_rgba32);
void vf_vk_upload_section(uint32_t sec_idx, int32_t sx, int32_t sy, int32_t sz,
                          const void *faces, uint32_t face_offset, uint32_t face_count);
void vf_vk_upload_section_body(uint32_t sec_idx, int32_t sx, int32_t sy, int32_t sz,
                               const void *faces, uint32_t face_offset, uint32_t face_count,
                               uint16_t body_id);
void vf_vk_upload_bodies(const void *xforms32, uint32_t count);
void vf_vk_upload_occ(const int32_t origin[3], const uint32_t *occ_words, uint32_t occ_cnt,
                      const uint32_t *macro_words, uint32_t macro_cnt);
void vf_vk_set_lights(const void *lights, uint32_t count, const float ambient[3]);

void vf_vk_begin_world_frame(int fb_w, int fb_h, const float clear_rgb[3]);
void vf_vk_draw_sky(const float vp[16], const float sun_dir[3], const float sun_tint[3], float sun_alpha,
                    const float moon_dir[3], const float moon_tint[3], float moon_alpha);
void vf_vk_draw_solid(const void *cmds, uint32_t cmd_count, const float vp[16],
                      const float cam_pos[3], const float fog_color[3], float fog_end);
void vf_vk_draw_dynamic(const void *instances, uint32_t instance_count, const float vp[16],
                        const float cam_pos[3], const float fog_color[3], float fog_end);
void vf_vk_upload_footprints(const uint16_t *rgba16f_64x64);
void vf_vk_draw_flora(const void *flora_insts, uint32_t flora_count,
                      const float wind_time[4], const float benders16[64],
                      const float vp[16], const float cam_pos[3],
                      const float fog_color[3], float fog_end);
void vf_vk_draw_outline(const float vp[16], const float cam_pos[3], int32_t hx, int32_t hy, int32_t hz);
void vf_vk_draw_outline_boxes(const float vp[16], const float cam_pos[3],
                              const float *boxes_min_size_8f, uint32_t box_count);
void vf_vk_end_world_frame(void);

#ifdef __cplusplus
}
#endif

#endif /* VF_VK_BACKEND_H */
