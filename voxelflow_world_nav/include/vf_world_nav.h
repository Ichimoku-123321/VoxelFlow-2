#ifndef VF_WORLD_NAV_H
#define VF_WORLD_NAV_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow Shadow Bit-World & DOD Navigation Core (Pure C11)
 * - 512-byte 1-bit collision sections (16x16x16 = 64 x uint64_t)
 * - O(1) EMPTY / FULL / MIXED section skipping (replaces SVO pointer chasing)
 * - Amanatides-Woo 3D DDA raycast for projectiles & line-of-sight
 * - Flat 16x16 Spatial Hash Grid (zero-alloc linked indices)
 * - Flow Fields (hordes), A* (smart hunters), 1-bit wander (passive mobs)
 * ============================================================================ */

#define VF_MAX_SECTIONS      16384u  /* Power of 2: ~8.4 MB for 16K sections */
#define VF_SEC_HASH_CAP      32768u  /* 2x load factor open addressing */
#define VF_SEC_HASH_MASK     (VF_SEC_HASH_CAP - 1u)

#define VF_SPATIAL_BUCKETS   4096u   /* Flat 16x16 chunk hash buckets */
#define VF_SPATIAL_MASK      (VF_SPATIAL_BUCKETS - 1u)
#define VF_NAV_MAX_ENTITIES  16384u

#define VF_FLOW_SIZE         64u     /* 64x64 block Flow Field around target */
#define VF_FLOW_CELLS        (VF_FLOW_SIZE * VF_FLOW_SIZE)

enum {
    VF_SEC_EMPTY = 0,
    VF_SEC_MIXED = 1,
    VF_SEC_FULL  = 2
};

typedef struct vf_bit_section {
    _Alignas(64) uint64_t solid[64]; /* 4096 bits = 512 bytes exact */
    int32_t  sx, sy, sz;             /* Section coordinates (block >> 4) */
    uint16_t solid_count;            /* 0..4096 -> O(1) EMPTY/FULL tracking */
    uint8_t  state;                  /* VF_SEC_* */
    uint8_t  occupied;               /* Hash slot in use */
} vf_bit_section_t;

typedef struct vf_bit_world {
    vf_bit_section_t sections[VF_SEC_HASH_CAP];
    uint32_t         active_sections;
} vf_bit_world_t;

typedef struct vf_ray_hit {
    int     hit;
    int32_t bx, by, bz;
    int32_t nx, ny, nz;
    float   distance;
} vf_ray_hit_t;

/* Flat 16x16 Chunk Spatial Hash (zero allocations per tick) */
typedef struct vf_spatial_grid {
    int32_t head[VF_SPATIAL_BUCKETS];
    int32_t next[VF_NAV_MAX_ENTITIES];
} vf_spatial_grid_t;

/* 2D Flow Field around a goal (e.g. player group or noisy Create factory) */
typedef struct vf_flow_field {
    int32_t  origin_x;               /* Min world X of 64x64 grid */
    int32_t  origin_z;               /* Min world Z of 64x64 grid */
    int16_t  floor_y[VF_FLOW_CELLS]; /* Walkable surface Y (-32768 = impassable) */
    uint16_t dist[VF_FLOW_CELLS];    /* Distance to goal (0xFFFF = unreachable) */
    int8_t   dir_x[VF_FLOW_CELLS];   /* -1, 0, +1 */
    int8_t   dir_z[VF_FLOW_CELLS];   /* -1, 0, +1 */
} vf_flow_field_t;

typedef struct vf_nav_point {
    int32_t x, y, z;
} vf_nav_point_t;

/* World bitmask API */
void vf_bitworld_init(vf_bit_world_t *w);
void vf_bitworld_set_block(vf_bit_world_t *w, int32_t x, int32_t y, int32_t z, int is_solid);
int  vf_bitworld_get_block(const vf_bit_world_t *w, int32_t x, int32_t y, int32_t z);
int  vf_bitworld_is_walkable(const vf_bit_world_t *w, int32_t x, int32_t y, int32_t z);

/* Amanatides-Woo 3D DDA with EMPTY-section skipping */
vf_ray_hit_t vf_bitworld_raycast(const vf_bit_world_t *w,
                                 float ox, float oy, float oz,
                                 float dx, float dy, float dz,
                                 float max_dist);

/* Flat 16x16 Spatial Hash API */
void     vf_spatial_rebuild(vf_spatial_grid_t *grid,
                            const float *pos_x, const float *pos_z,
                            uint32_t entity_count);
uint32_t vf_spatial_query_segment(const vf_spatial_grid_t *grid,
                                  const float *pos_x, const float *pos_z,
                                  float x0, float z0, float x1, float z1,
                                  uint32_t *out_ids, uint32_t max_out);

/* Navigation API: Flow Fields (hordes), A* (hunters), 1-bit wander (sheep/passive) */
void vf_flow_build(const vf_bit_world_t *w, vf_flow_field_t *ff,
                   int32_t goal_x, int32_t goal_y, int32_t goal_z);
void vf_flow_sample(const vf_flow_field_t *ff, int32_t x, int32_t z,
                    int8_t *out_dx, int8_t *out_dz);

int  vf_nav_astar_2d(const vf_bit_world_t *w,
                     int32_t sx, int32_t sy, int32_t sz,
                     int32_t gx, int32_t gy, int32_t gz,
                     vf_nav_point_t *out_path, uint32_t max_steps);

int  vf_mob_wander_step(const vf_bit_world_t *w,
                        int32_t x, int32_t y, int32_t z,
                        uint32_t *rng_state,
                        int32_t *out_nx, int32_t *out_ny, int32_t *out_nz);

#ifdef __cplusplus
}
#endif

#endif /* VF_WORLD_NAV_H */
