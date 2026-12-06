#ifndef VF_VOXEL_ENGINE_H
#define VF_VOXEL_ENGINE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow 100% Native C11 DOD Voxel Engine (Zero Java Chunks / Zero GC)
 * - Flat 16,384-section pool (16x16x16 uint16_t blocks + 8KB RGB+Sky light)
 * - Multi-threaded C11 terrain generator (pthread worker pool)
 * - Cross-section 3D Flood-Fill lighting (seamless chunk borders)
 * - Native C11 player AABB physics + DDA block raycast (break / place)
 * - Single-call OpenGL 4.6 AZDO rendering via vf_gl46
 * ============================================================================ */

#define VF_VX_MAX_SECTIONS 16384u
#define VF_VX_HASH_CAP     32768u
#define VF_VX_MAX_FACES    4194304u

enum {
    VF_BLK_AIR   = 0,
    VF_BLK_GRASS = 1,
    VF_BLK_DIRT  = 2,
    VF_BLK_STONE = 3,
    VF_BLK_SAND  = 4,
    VF_BLK_GLOW  = 5,
    VF_BLK_WOOD  = 6,
    VF_BLK_COUNT = 7
};

typedef struct vf_vx_stats {
    uint32_t active_sections;
    uint32_t meshed_sections;
    uint32_t total_faces;
    uint32_t pending_gen;
    float    player_x, player_y, player_z;
    float    vel_x, vel_y, vel_z;
    int32_t  hit_valid;
    int32_t  hit_x, hit_y, hit_z;
    int32_t  hit_nx, hit_ny, hit_nz;
    uint8_t  fly_mode;
    uint8_t  on_ground;
    uint8_t  selected_block;
    uint8_t  _pad;
} vf_vx_stats_t;

int  vf_vx_init(void);
void vf_vx_shutdown(void);

/* Bind Minecraft BC1 texture layer IDs to VoxelFlow C11 block types */
void vf_vx_set_block_textures(uint16_t grass_top, uint16_t dirt, uint16_t stone,
                              uint16_t sand, uint16_t glow, uint16_t wood);

/* Step player physics, camera look, and enqueue nearby chunk generation */
void vf_vx_step(float dt, float fwd, float strafe, int jump, int crouch,
                int toggle_fly, float yaw_deg, float pitch_deg, int render_dist_chunks);

/* Break or place block at current DDA crosshair hit */
void vf_vx_break_block(void);
void vf_vx_place_block(void);
void vf_vx_select_block(uint8_t blk_id);

/* Render entire C11 world in 1x glMultiDrawArraysIndirect */
void vf_vx_draw(const float vp16[16], float dir_x, float dir_y, float dir_z, float time_of_day, float render_dist_blocks);

void vf_vx_get_stats(vf_vx_stats_t *out);

#ifdef __cplusplus
}
#endif

#endif /* VF_VOXEL_ENGINE_H */
