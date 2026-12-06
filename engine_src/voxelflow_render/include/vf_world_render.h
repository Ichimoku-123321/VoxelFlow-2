#ifndef VF_WORLD_RENDER_H
#define VF_WORLD_RENDER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow C11 DOD Solid World Chunk Pool & 1-Draw-Call AZDO Renderer
 * - Flat open-addressing hash map (no heap allocations per frame)
 * - 32,768 sections x 4,194,304 8-byte packed faces (32 MB SSBO)
 * - Pure C11 3D Flood-Fill RGB+Sky light + 1-bit GPU DDA sun shadows
 * - Renders entire visible solid world in 1x glMultiDrawArraysIndirect
 * ============================================================================ */

#define VF_WORLD_MAX_SECTIONS 32768u
#define VF_WORLD_HASH_CAP     65536u
#define VF_WORLD_MAX_FACES    4194304u

int  vf_world_gl_init(uint32_t tex_size, uint32_t tex_layers);
int  vf_world_gl_upload_sprite_bc1(uint32_t layer, const uint8_t *rgba, uint32_t w, uint32_t h);
void vf_world_gl_reset(void);

int  vf_world_has_section(int32_t sx, int32_t sy, int32_t sz);
void vf_world_invalidate_section(int32_t sx, int32_t sy, int32_t sz);

/* Packs 18x18x18 padded section -> C11 Flood-Fill light -> meshes -> uploads 8-byte faces + 1-bit occ */
int  vf_world_mesh_and_upload(int32_t sx, int32_t sy, int32_t sz, const uint8_t *packed_input_buf);

/* Executes 1x glMultiDrawArraysIndirect with dynamic sun/moon DDA shadows */
void vf_world_draw_solid(const float vp16[16], float cam_x, float cam_y, float cam_z,
                         float dir_x, float dir_y, float dir_z,
                         float fog_r, float fog_g, float fog_b,
                         float time_of_day, float render_dist_blocks);

uint32_t vf_world_get_section_count(void);
uint32_t vf_world_get_face_count(void);
struct vf_gl_state *vf_world_get_gl_state(void);

#ifdef __cplusplus
}
#endif

#endif /* VF_WORLD_RENDER_H */
