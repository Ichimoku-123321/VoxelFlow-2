#ifndef VF_GL46_H
#define VF_GL46_H

#include "vf_render.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * OpenGL 4.6 AZDO / DSA Backend + 2-Level 1-Bit Voxel Light Engine
 * Zero external loader dependencies (loads GL 4.6 procs directly from active ctx).
 * ============================================================================ */

#define VF_MAX_GPU_LIGHTS 4096u

enum {
    VF_LIGHT_SUN   = 0u,
    VF_LIGHT_POINT = 1u,
    VF_LIGHT_SPOT  = 2u
};

/* 48-byte std430 GPU light descriptor (Sun / Point Lamp / Spotlight) */
typedef struct vf_gpu_light {
    float    pos[3];     /* World position (or direction toward sun for SUN) */
    float    radius;     /* Max range in blocks (ignored for SUN) */
    float    color[3];   /* Linear RGB intensity */
    uint32_t type;       /* VF_LIGHT_SUN / VF_LIGHT_POINT / VF_LIGHT_SPOT */
    float    dir[3];     /* Spot direction */
    float    cos_outer;  /* Outer cone cosine for SPOT */
} vf_gpu_light_t;

/* Standard OpenGL DrawArraysIndirectCommand (16 bytes) */
typedef struct vf_draw_indirect_cmd {
    uint32_t count;         /* face_count * 6 vertices */
    uint32_t instanceCount; /* 1 */
    uint32_t first;         /* first_face * 6 */
    uint32_t baseInstance;  /* section_id -> gl_BaseInstance in GLSL 460 */
} vf_draw_indirect_cmd_t;

typedef struct vf_section_origin {
    int32_t x, y, z, _pad;  /* Section world origin (block coords) */
} vf_section_origin_t;

/* 48-byte std430 instance record for smooth continuous-float dynamic bodies */
typedef struct vf_dyn_instance {
    float    pos[3];        /* Continuous world pos (center X, bottom Y, center Z) */
    float    deform;        /* Volume-preserving vertical squash/stretch */
    float    size[3];       /* Full width X, height Y, depth Z */
    float    rot_y;         /* Tumble/yaw angle in radians */
    float    bend[2];       /* Parabolic lateral bend (bend_x, bend_z) */
    uint32_t tex_layer;     /* BC1 texture array layer */
    uint32_t segs;          /* Vertical segments (e.g., 4 for smooth parabolic bend) */
} vf_dyn_instance_t;

typedef struct vf_gl_state {
    uint32_t vao;
    uint32_t ssbo_faces;       /* binding 0: packed 8-byte vf_solid_face_t[] */
    uint32_t ssbo_origins;     /* binding 1: vf_section_origin_t[] */
    uint32_t indirect_buf;     /* GL_DRAW_INDIRECT_BUFFER */
    uint32_t ssbo_occ;         /* binding 2: 1-bit 256x128x256 GPU DDA occupancy grid (1 MB) */
    uint32_t ssbo_dyn;         /* binding 3: vf_dyn_instance_t[] for instanced dynamic pass */
    uint32_t ssbo_macro_occ;   /* binding 4: 1-bit 16x8x16 macro section skip grid (256 B) */
    uint32_t ssbo_lights;      /* binding 5: vf_gpu_light_t[VF_MAX_GPU_LIGHTS] */
    uint32_t tex_array;        /* GL_TEXTURE_2D_ARRAY (BC1 / DXT1 8:1) */
    uint32_t sun_tex;          /* GL_TEXTURE_2D (32x32 GL_RGBA8, GL_NEAREST) */
    uint32_t moon_tex;         /* GL_TEXTURE_2D (32x32 GL_RGBA8, GL_NEAREST) */
    uint32_t program;          /* GLSL 460 static world shader program */
    uint32_t dyn_program;      /* GLSL 460 instanced dynamic shader program */
    uint32_t sky_program;      /* GLSL 460 Sun & Moon billboard shader */
    uint32_t post_program;     /* GLSL 460 Dual Kawase Blur + Composite shader */
    uint32_t outline_program;  /* GLSL 460 2px targeted block wireframe */

    uint32_t scene_fbo;
    uint32_t scene_color_tex;  /* GL_R11F_G11F_B10F HDR color buffer */
    uint32_t scene_depth_rbo;  /* GL_DEPTH24_STENCIL8 */
    uint32_t kawase_fbo[4];    /* 1/2, 1/4, 1/8, 1/16 downsample/upsample chain */
    uint32_t kawase_tex[4];
    int32_t  scene_w;
    int32_t  scene_h;
    int32_t  post_u_tex;
    int32_t  post_u_blur_tex;
    int32_t  post_u_texel;
    int32_t  post_u_mode;
    int32_t  post_u_blur_mix;
    int32_t  out_u_view_proj;
    int32_t  out_u_cam_pos;
    int32_t  out_u_blk_pos;

    int32_t  u_view_proj;
    int32_t  u_cam_pos;
    int32_t  u_fog_color;
    int32_t  u_fog_end;
    int32_t  u_occ_origin;
    int32_t  u_light_count;
    int32_t  u_ambient;
    int32_t  u_frame_index;
    int32_t  u_tex_array;

    int32_t  dyn_u_view_proj;
    int32_t  dyn_u_cam_pos;
    int32_t  dyn_u_fog_color;
    int32_t  dyn_u_fog_end;
    int32_t  dyn_u_occ_origin;
    int32_t  dyn_u_light_count;
    int32_t  dyn_u_ambient;
    int32_t  dyn_u_frame_index;
    int32_t  dyn_u_tex_array;

    int32_t  sky_u_view_proj;
    int32_t  sky_u_dir;
    int32_t  sky_u_size;
    int32_t  sky_u_tint;
    int32_t  sky_u_tex;

    float    sun_dir[3];
    float    sun_color[3];
    float    sky_color[3];
    float    ambient_color[3];
    int32_t  occ_origin[3];
    uint32_t light_count;
    uint32_t frame_index;

    uint32_t max_faces;
    uint32_t max_sections;
    uint32_t tex_layers;
    int      initialized;
} vf_gl_state_t;

int vf_gl_init(vf_gl_state_t *gl,
               uint32_t max_faces,
               uint32_t max_sections,
               uint32_t tex_size,
               uint32_t tex_layers);

void vf_gl_destroy(vf_gl_state_t *gl);

int vf_gl_upload_sprite_bc1(vf_gl_state_t *gl, uint32_t layer,
                            const uint8_t *rgba, uint32_t width, uint32_t height);

void vf_gl_upload_section(vf_gl_state_t *gl,
                          uint32_t section_id,
                          int32_t world_x, int32_t world_y, int32_t world_z,
                          const vf_solid_face_t *faces,
                          uint32_t face_offset,
                          uint32_t face_count);

void vf_gl_set_sun(vf_gl_state_t *gl, const float sun_dir[3], const float sun_color[3], const float sky_color[3]);
void vf_gl_upload_occ(vf_gl_state_t *gl, const int32_t occ_origin[3], const uint32_t *occ_words, uint32_t word_count);
void vf_gl_upload_occ_hierarchy(vf_gl_state_t *gl,
                                  const int32_t occ_origin[3],
                                  const uint32_t *occ_words, uint32_t occ_word_count,
                                  const uint32_t *macro_words, uint32_t macro_word_count);
void vf_gl_set_lights(vf_gl_state_t *gl, const vf_gpu_light_t *lights, uint32_t light_count, const float ambient_rgb[3]);
void vf_gl_upload_sky_textures(vf_gl_state_t *gl, const uint8_t *sun_rgba32, const uint8_t *moon_rgba32);
void vf_gl_draw_block_outline(const vf_gl_state_t *gl, const float vp[16], const float cam[3], int32_t bx, int32_t by, int32_t bz);
void vf_gl_begin_scene(vf_gl_state_t *gl, int fb_w, int fb_h, const float clear_rgb[3]);
void vf_gl_end_scene_and_present(vf_gl_state_t *gl, int fb_w, int fb_h, float blur_amount);

void vf_gl_draw_sky(const vf_gl_state_t *gl,
                    const float view_proj_no_trans[16],
                    const float sun_dir[3], const float sun_tint[3], float sun_alpha,
                    const float moon_dir[3], const float moon_tint[3], float moon_alpha);

void vf_gl_draw_solid(const vf_gl_state_t *gl,
                      const vf_draw_indirect_cmd_t *cmds,
                      uint32_t cmd_count,
                      const float view_proj_4x4[16],
                      const float cam_pos[3],
                      const float flash_pos[3],
                      const float flash_dir[3],
                      const float fog_color[3],
                      float fog_end);

void vf_gl_draw_dynamic(const vf_gl_state_t *gl,
                        const vf_dyn_instance_t *instances,
                        uint32_t instance_count,
                        const float view_proj_4x4[16],
                        const float cam_pos[3],
                        const float fog_color[3],
                        float fog_end);

void vf_gl_upload_footprints(const uint16_t *rgba16f_64x64);
void vf_gl_draw_flora(const vf_gl_state_t *gl,
                      const void *flora_insts,
                      uint32_t flora_count,
                      const float wind_time[4],
                      const float benders16[64],
                      const float view_proj_4x4[16],
                      const float cam_pos[3],
                      const float fog_color[3],
                      float fog_end);

#ifdef __cplusplus
}
#endif

#endif /* VF_GL46_H */
