#ifndef VF_SDF_SVO_H
#define VF_SDF_SVO_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow Surface-Only SDF -> Baked Quads (0 bytes of octree in RAM!)
 * - 64 x 128 x 16 grid (1 voxel = 1/64 block, 2 blocks tall)
 * - Hierarchical pruning of BOTH air (d > +half_diag) and core (d < -half_diag)
 * - Direct boundary quad emission + 64x64 2D inventory icon slice
 * ============================================================================ */

#define VF_SVO_GRID_X 64u
#define VF_SVO_GRID_Y 256u
#define VF_SVO_GRID_Z 32u

typedef struct vf_svo_quad {
    uint8_t x, y, z;
    uint8_t w, h;
    uint8_t face;     /* 0:+X, 1:-X, 2:+Y, 3:-Y, 4:+Z, 5:-Z */
    uint8_t material; /* 1..8 pure ore ID */
    uint8_t shade;    /* 0..255 baked shade */
} vf_svo_quad_t;

typedef struct vf_sdf_sword_params {
    uint16_t ores[7];      /* Iron, Diamond, Netherite, Stone, Silver, Gold, Lapis */
    float    length_scale; /* 0.6 .. 1.3 (1.0 = ~2 blocks) */
    float    width_scale;  /* 0.7 .. 1.5 */
    float    guard_scale;  /* 0.6 .. 1.6 */
    float    curve;        /* 0.0 .. 0.35 */
    float    fuller_depth; /* 0.0 .. 1.0 */
    uint32_t seed;
} vf_sdf_sword_params_t;

/* Surface-only octree traversal: emits boundary quads + 64x64 RGBA icon with ZERO tree retained in RAM */
uint32_t vf_sdf_bake_weapon_surface(uint8_t weapon_class, const vf_sdf_sword_params_t *p,
                                    vf_svo_quad_t *out_quads, uint32_t max_quads,
                                    uint32_t *out_icon_64x64);

uint32_t vf_sdf_bake_sword_surface(const vf_sdf_sword_params_t *p,
                                   vf_svo_quad_t *out_quads, uint32_t max_quads,
                                   uint32_t *out_icon_64x64);

/* Pure ore RGBA8888 palette (1..8) */
uint32_t vf_ore_palette_rgba(uint8_t material, uint8_t shade);

#ifdef __cplusplus
}
#endif

#endif /* VF_SDF_SVO_H */
