#ifndef VF_SHAPE_H
#define VF_SHAPE_H

#include <stdint.h>
#include <math.h>
#include "vf_stone_world.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow 3/20 SHAPE — Pure C11 DOD Sub-Voxel Geometry, Corner/Connection
 * Derivation, Non-Overlapping Stair Meshing & Exact Slab Raycast
 *
 * Cell encoding (16-bit palette entry):
 *   bits  0..11 : block_id (0..4095, matches VF_MAX_BLOCK_DEFS)
 *   bits 12..15 : shape_meta (0..15):
 *     - SLAB     : bit0 (0=bottom, 1=top)
 *     - STAIRS   : bits0..1 (facing 0:+Z, 1:-Z, 2:+X, 3:-X), bit2 (1=upside-down)
 *     - TRAPDOOR : bits0..1 (hinge 0:+Z, 1:-Z, 2:+X, 3:-X), bit2 (open), bit3 (top)
 *     - FENCE/WALL/PANE/CARPET : 0 (4-bit N/S/E/W connections computed on-the-fly)
 * ============================================================================ */

#define VF_CELL_ID(v)         ((uint16_t)((v) & 0x0FFFu))
#define VF_CELL_META(v)       ((uint8_t)(((v) >> 12u) & 0x0Fu))
#define VF_CELL_PACK(id, m)   ((uint16_t)(((uint32_t)(id) & 0x0FFFu) | (((uint32_t)(m) & 0x0Fu) << 12u)))

enum {
    VF_SHAPE_NONE     = 0u,
    VF_SHAPE_SLAB     = 1u,
    VF_SHAPE_STAIRS   = 2u,
    VF_SHAPE_FENCE    = 3u,
    VF_SHAPE_WALL     = 4u,
    VF_SHAPE_CARPET   = 5u,
    VF_SHAPE_TRAPDOOR    = 6u,
    VF_SHAPE_PANE        = 7u,
    VF_SHAPE_CHEST       = 8u,
    VF_SHAPE_HOPPER      = 9u,
    VF_SHAPE_STONECUTTER = 10u,
    VF_SHAPE_BREWING     = 11u,
    VF_SHAPE_BEACON      = 12u,
    VF_SHAPE_TORCH       = 13u,
    VF_SHAPE_LANTERN     = 14u,
    VF_SHAPE_CANDLE      = 15u,
    VF_SHAPE_CAMPFIRE    = 16u
};

/* 6-byte fixed-point sub-box in 1/16 block units (0..16; collision fence/wall uses y1=24) */
typedef struct vf_subbox {
    uint8_t x0, y0, z0;
    uint8_t x1, y1, z1;
} vf_subbox_t;

/* Connection bitmask for Fence / Wall / Pane: bit0=+Z(S), bit1=-Z(N), bit2=+X(E), bit3=-X(W) */
enum {
    VF_CONN_S = 1u << 0,
    VF_CONN_N = 1u << 1,
    VF_CONN_E = 1u << 2,
    VF_CONN_W = 1u << 3
};

/* Stair corner mode derived on-the-fly from adjacent stair neighbors (0 bits stored) */
enum {
    VF_STAIR_STRAIGHT    = 0u,
    VF_STAIR_INNER_LEFT  = 1u,
    VF_STAIR_INNER_RIGHT = 2u,
    VF_STAIR_OUTER_LEFT  = 3u,
    VF_STAIR_OUTER_RIGHT = 4u
};

/* Pack a pbr_tag == 3u sub-voxel face into the exact 8-byte vf_solid_face_t:
 *   lo: x(5) | y(5) | z(5) | nrm(3) | tex(14)
 *   hi: u0(4) | v0(4) | du_m1(4) | dv_m1(4) | depth4(4) | ao(8) | (3u << 28)
 *   depth4: for +N (nrm even: 0:+Z, 2:+X, 4:+Y) -> depth_16 - 1 (1..16 -> 0..15)
 *           for -N (nrm odd:  1:-Z, 3:-X, 5:-Y) -> depth_16     (0..15 -> 0..15)
 */
static inline uint64_t vf_pack_shape_face(uint32_t x, uint32_t y, uint32_t z, uint32_t nrm,
                                          uint32_t tex, uint32_t u0, uint32_t v0,
                                          uint32_t du, uint32_t dv, uint32_t depth16, uint32_t ao8)
{
    uint32_t du_m1 = (du > 0u) ? ((du - 1u) & 15u) : 0u;
    uint32_t dv_m1 = (dv > 0u) ? ((dv - 1u) & 15u) : 0u;
    uint32_t d4    = ((nrm & 1u) == 0u) ? ((depth16 > 0u ? depth16 - 1u : 0u) & 15u)
                                        : (depth16 & 15u);
    uint32_t lo = (x & 31u) | ((y & 31u) << 5u) | ((z & 31u) << 10u)
                | ((nrm & 7u) << 15u) | ((tex & 0x3FFFu) << 18u);
    uint32_t hi = (u0 & 15u) | ((v0 & 15u) << 4u) | (du_m1 << 8u) | (dv_m1 << 12u)
                | (d4 << 16u) | ((ao8 & 0xFFu) << 20u) | (3u << 28u);
    return ((uint64_t)hi << 32u) | (uint64_t)lo;
}

/* Rotate an [x0,z0..x1,z1] 2D box from canonical facing=0 (+Z) to facing f (0:+Z, 1:-Z, 2:+X, 3:-X) */
static inline vf_subbox_t vf_rot_box_horiz(vf_subbox_t b, uint32_t facing) {
    vf_subbox_t r = b;
    if (facing == 1u) { /* 180 deg: -Z */
        r.x0 = (uint8_t)(16u - b.x1); r.x1 = (uint8_t)(16u - b.x0);
        r.z0 = (uint8_t)(16u - b.z1); r.z1 = (uint8_t)(16u - b.z0);
    } else if (facing == 2u) { /* +X (front = +X) */
        r.x0 = b.z0; r.x1 = b.z1;
        r.z0 = (uint8_t)(16u - b.x1); r.z1 = (uint8_t)(16u - b.x0);
    } else if (facing == 3u) { /* -X (front = -X) */
        r.x0 = (uint8_t)(16u - b.z1); r.x1 = (uint8_t)(16u - b.z0);
        r.z0 = b.x0; r.z1 = b.x1;
    }
    return r;
}

/* Generate 1..5 sub-boxes for any shape (for collision or rendering).
 * If for_collision != 0, fences & walls use y1 = 24 (1.5 blocks) so player cannot jump over them. */
static inline uint32_t vf_shape_get_boxes(uint8_t shape_kind, uint8_t meta,
                                          uint8_t conn4, uint8_t stair_corner,
                                          int for_collision, vf_subbox_t out[5])
{
    uint32_t n = 0u;
    switch (shape_kind) {
    case VF_SHAPE_SLAB:
        if (meta & 1u) out[n++] = (vf_subbox_t){ 0, 8, 0, 16, 16, 16 };
        else           out[n++] = (vf_subbox_t){ 0, 0, 0, 16,  8, 16 };
        break;

    case VF_SHAPE_CARPET:
        out[n++] = (vf_subbox_t){ 0, 0, 0, 16, 1, 16 };
        break;

    case VF_SHAPE_STAIRS: {
        uint32_t facing = meta & 3u;
        int top = (meta >> 2u) & 1;
        uint8_t by0 = top ? 8u : 0u, by1 = top ? 16u : 8u;
        uint8_t sy0 = top ? 0u : 8u, sy1 = top ?  8u : 16u;
        /* Base slab (full 16x8x16) */
        out[n++] = (vf_subbox_t){ 0, by0, 0, 16, by1, 16 };
        /* Upper step in canonical facing=0 (+Z means high back at z=8..16) */
        if (stair_corner == VF_STAIR_STRAIGHT) {
            out[n++] = vf_rot_box_horiz((vf_subbox_t){ 0, sy0, 8, 16, sy1, 16 }, facing);
        } else if (stair_corner == VF_STAIR_OUTER_LEFT) {
            out[n++] = vf_rot_box_horiz((vf_subbox_t){ 0, sy0, 8, 8, sy1, 16 }, facing);
        } else if (stair_corner == VF_STAIR_OUTER_RIGHT) {
            out[n++] = vf_rot_box_horiz((vf_subbox_t){ 8, sy0, 8, 16, sy1, 16 }, facing);
        } else if (stair_corner == VF_STAIR_INNER_LEFT) {
            out[n++] = vf_rot_box_horiz((vf_subbox_t){ 0, sy0, 8, 16, sy1, 16 }, facing);
            out[n++] = vf_rot_box_horiz((vf_subbox_t){ 0, sy0, 0,  8, sy1,  8 }, facing);
        } else { /* VF_STAIR_INNER_RIGHT */
            out[n++] = vf_rot_box_horiz((vf_subbox_t){ 0, sy0, 8, 16, sy1, 16 }, facing);
            out[n++] = vf_rot_box_horiz((vf_subbox_t){ 8, sy0, 0, 16, sy1,  8 }, facing);
        }
        break;
    }

    case VF_SHAPE_FENCE: {
        uint8_t h = for_collision ? 24u : 16u;
        out[n++] = (vf_subbox_t){ 6, 0, 6, 10, h, 10 };
        uint8_t ry0 = for_collision ? 0u : 6u;
        uint8_t ry1 = for_collision ? 24u : 15u;
        if (conn4 & VF_CONN_S) out[n++] = (vf_subbox_t){ 7, ry0, 10,  9, ry1, 16 };
        if (conn4 & VF_CONN_N) out[n++] = (vf_subbox_t){ 7, ry0,  0,  9, ry1,  6 };
        if (conn4 & VF_CONN_E) out[n++] = (vf_subbox_t){ 10, ry0, 7, 16, ry1,  9 };
        if (conn4 & VF_CONN_W) out[n++] = (vf_subbox_t){  0, ry0, 7,  6, ry1,  9 };
        break;
    }

    case VF_SHAPE_WALL: {
        uint8_t h = for_collision ? 24u : 16u;
        uint8_t ah = for_collision ? 24u : 14u;
        int straight_z = (conn4 == (VF_CONN_N | VF_CONN_S));
        int straight_x = (conn4 == (VF_CONN_E | VF_CONN_W));
        if (straight_z) {
            out[n++] = (vf_subbox_t){ 5, 0, 0, 11, ah, 16 };
        } else if (straight_x) {
            out[n++] = (vf_subbox_t){ 0, 0, 5, 16, ah, 11 };
        } else {
            out[n++] = (vf_subbox_t){ 4, 0, 4, 12, h, 12 };
            if (conn4 & VF_CONN_S) out[n++] = (vf_subbox_t){ 5, 0, 12, 11, ah, 16 };
            if (conn4 & VF_CONN_N) out[n++] = (vf_subbox_t){ 5, 0,  0, 11, ah,  4 };
            if (conn4 & VF_CONN_E) out[n++] = (vf_subbox_t){ 12, 0, 5, 16, ah, 11 };
            if (conn4 & VF_CONN_W) out[n++] = (vf_subbox_t){  0, 0, 5,  4, ah, 11 };
        }
        break;
    }

    case VF_SHAPE_TRAPDOOR: {
        uint32_t facing = meta & 3u;
        int open = (meta >> 2u) & 1;
        int top  = (meta >> 3u) & 1;
        if (!open) {
            out[n++] = top ? (vf_subbox_t){ 0, 13, 0, 16, 16, 16 }
                           : (vf_subbox_t){ 0,  0, 0, 16,  3, 16 };
        } else {
            out[n++] = vf_rot_box_horiz((vf_subbox_t){ 0, 0, 13, 16, 16, 16 }, facing);
        }
        break;
    }

    case VF_SHAPE_PANE: {
        out[n++] = (vf_subbox_t){ 7, 0, 7, 9, 16, 9 };
        if (conn4 & VF_CONN_S) out[n++] = (vf_subbox_t){ 7, 0, 9,  9, 16, 16 };
        if (conn4 & VF_CONN_N) out[n++] = (vf_subbox_t){ 7, 0, 0,  9, 16,  7 };
        if (conn4 & VF_CONN_E) out[n++] = (vf_subbox_t){ 9, 0, 7, 16, 16,  9 };
        if (conn4 & VF_CONN_W) out[n++] = (vf_subbox_t){ 0, 0, 7,  7, 16,  9 };
        break;
    }

    case VF_SHAPE_CHEST: {
        uint8_t x0 = (conn4 & VF_CONN_W) ? 0u : 1u;
        uint8_t x1 = (conn4 & VF_CONN_E) ? 16u : 15u;
        uint8_t z0 = (conn4 & VF_CONN_N) ? 0u : 1u;
        uint8_t z1 = (conn4 & VF_CONN_S) ? 16u : 15u;
        /* stair_corner == 1 means lid is promoted to active animated bone -> emit base only (y=0..10)! */
        uint8_t top_y = (stair_corner != 0u && !for_collision) ? 10u : 14u;
        out[n++] = (vf_subbox_t){ x0, 0, z0, x1, top_y, z1 };
        if (!for_collision && stair_corner == 0u) {
            /* 3D protruding metallic latch on front face (2x4x1), centered on single or double chest seam */
            uint32_t f = meta & 3u;
            vf_subbox_t latch = { 7, 7, 15, 9, 11, 16 };
            if (f == 0u && (conn4 & VF_CONN_E))      latch = (vf_subbox_t){ 15, 7, 15, 16, 11, 16 };
            else if (f == 0u && (conn4 & VF_CONN_W)) latch = (vf_subbox_t){  0, 7, 15,  1, 11, 16 };
            else if (f == 1u && (conn4 & VF_CONN_E)) latch = (vf_subbox_t){ 15, 7,  0, 16, 11,  1 };
            else if (f == 1u && (conn4 & VF_CONN_W)) latch = (vf_subbox_t){  0, 7,  0,  1, 11,  1 };
            else if (f == 2u && (conn4 & VF_CONN_S)) latch = (vf_subbox_t){ 15, 7, 15, 16, 11, 16 };
            else if (f == 2u && (conn4 & VF_CONN_N)) latch = (vf_subbox_t){ 15, 7,  0, 16, 11,  1 };
            else if (f == 3u && (conn4 & VF_CONN_S)) latch = (vf_subbox_t){  0, 7, 15,  1, 11, 16 };
            else if (f == 3u && (conn4 & VF_CONN_N)) latch = (vf_subbox_t){  0, 7,  0,  1, 11,  1 };
            else latch = vf_rot_box_horiz(latch, f);
            out[n++] = latch;
        }
        break;
    }

    case VF_SHAPE_HOPPER: {
        out[n++] = (vf_subbox_t){ 0, 10, 0, 16, 16, 16 };
        out[n++] = (vf_subbox_t){ 4,  4, 4, 12, 10, 12 };
        uint32_t f = meta & 7u;
        if (f == 0u)      out[n++] = (vf_subbox_t){ 6, 0,  6, 10, 4, 10 }; /* down */
        else if (f == 1u) out[n++] = (vf_subbox_t){ 6, 4, 12, 10, 8, 16 }; /* +Z */
        else if (f == 2u) out[n++] = (vf_subbox_t){ 6, 4,  0, 10, 8,  4 }; /* -Z */
        else if (f == 3u) out[n++] = (vf_subbox_t){ 12, 4, 6, 16, 8, 10 }; /* +X */
        else              out[n++] = (vf_subbox_t){ 0, 4,  6,  4, 8, 10 }; /* -X */
        break;
    }

    case VF_SHAPE_STONECUTTER:
        out[n++] = (vf_subbox_t){ 0, 0, 0, 16, 9, 16 };
        if (!for_collision) out[n++] = (vf_subbox_t){ 2, 9, 7, 14, 15, 9 };
        break;

    case VF_SHAPE_BREWING:
        out[n++] = (vf_subbox_t){ 1, 0, 1, 15, 2, 15 };
        out[n++] = (vf_subbox_t){ 7, 2, 7,  9, 14, 9 };
        break;

    case VF_SHAPE_BEACON:
        out[n++] = (vf_subbox_t){ 0, 0, 0, 16,  3, 16 };
        out[n++] = (vf_subbox_t){ 2, 3, 2, 14, 15, 14 };
        break;

    case VF_SHAPE_TORCH:
        /* Non-colliding 3D torch: meta 0=floor, 1=-Z wall, 2=+Z wall, 3=-X wall, 4=+X wall */
        if (for_collision) break;
        if (meta == 1u)      { out[n++] = (vf_subbox_t){  7, 3,  1,  9, 13,  3 }; out[n++] = (vf_subbox_t){ 7, 3, 0, 9, 6, 2 }; }
        else if (meta == 2u) { out[n++] = (vf_subbox_t){  7, 3, 13,  9, 13, 15 }; out[n++] = (vf_subbox_t){ 7, 3, 14, 9, 6, 16 }; }
        else if (meta == 3u) { out[n++] = (vf_subbox_t){  1, 3,  7,  3, 13,  9 }; out[n++] = (vf_subbox_t){ 0, 3, 7, 2, 6, 9 }; }
        else if (meta == 4u) { out[n++] = (vf_subbox_t){ 13, 3,  7, 15, 13,  9 }; out[n++] = (vf_subbox_t){ 14, 3, 7, 16, 6, 9 }; }
        else                 { out[n++] = (vf_subbox_t){  7, 0,  7,  9, 10,  9 }; }
        break;

    case VF_SHAPE_LANTERN:
        /* Floor (meta=0) or ceiling-hanging (meta=1) lantern */
        if (meta & 1u) {
            out[n++] = (vf_subbox_t){ 5, 1, 5, 11,  8, 11 }; /* glass & cage body */
            out[n++] = (vf_subbox_t){ 6, 8, 6, 10, 10, 10 }; /* cap */
            out[n++] = (vf_subbox_t){ 7, 10, 7, 9, 16,  9 }; /* hanging chain */
        } else {
            out[n++] = (vf_subbox_t){ 5, 0, 5, 11,  7, 11 }; /* glass & cage body */
            out[n++] = (vf_subbox_t){ 6, 7, 6, 10,  9, 10 }; /* cap */
        }
        break;

    case VF_SHAPE_CANDLE: {
        /* 1..4 stacked candles in one block (meta = 0..3) */
        if (for_collision) break;
        uint32_t cnt = (meta & 3u) + 1u;
        if (cnt == 1u) {
            out[n++] = (vf_subbox_t){ 7, 0, 7, 9, 6, 9 };
        } else if (cnt == 2u) {
            out[n++] = (vf_subbox_t){ 5, 0, 7, 7, 6, 9 };
            out[n++] = (vf_subbox_t){ 9, 0, 6, 11, 5, 8 };
        } else if (cnt == 3u) {
            out[n++] = (vf_subbox_t){ 5, 0, 6, 7, 6, 8 };
            out[n++] = (vf_subbox_t){ 9, 0, 5, 11, 5, 7 };
            out[n++] = (vf_subbox_t){ 7, 0, 9, 9, 4, 11 };
        } else {
            out[n++] = (vf_subbox_t){ 5, 0, 5, 7, 6, 7 };
            out[n++] = (vf_subbox_t){ 9, 0, 5, 11, 5, 7 };
            out[n++] = (vf_subbox_t){ 5, 0, 9, 7, 4, 11 };
            out[n++] = (vf_subbox_t){ 9, 0, 9, 11, 3, 11 };
        }
        break;
    }

    case VF_SHAPE_CAMPFIRE:
        /* 4 crossed logs + glowing ember/flame core (box[4] gets fire tex in mesher) */
        out[n++] = (vf_subbox_t){  0, 0,  1, 16, 4,  5 };
        out[n++] = (vf_subbox_t){  0, 0, 11, 16, 4, 15 };
        out[n++] = (vf_subbox_t){  1, 0,  0,  5, 4, 16 };
        out[n++] = (vf_subbox_t){ 11, 0,  0, 15, 4, 16 };
        if (!for_collision) {
            out[n++] = (vf_subbox_t){ 4, 1, 4, 12, 8, 12 }; /* glowing flame/ember core */
        }
        break;

    default:
        out[n++] = (vf_subbox_t){ 0, 0, 0, 16, 16, 16 };
        break;
    }
    return n;
}

/* Kay-Kajiya exact ray vs sub-box slab intersection inside cell (bx, by, bz).
 * Returns 1 on hit with closest t in [t_min, t_max], face normal (nx,ny,nz), and fractional hit point. */
static inline int vf_ray_hit_subboxes(float ox, float oy, float oz,
                                      float dx, float dy, float dz,
                                      int32_t bx, int32_t by, int32_t bz,
                                      const vf_subbox_t *boxes, uint32_t count,
                                      float t_max, float *out_t,
                                      int32_t *out_nx, int32_t *out_ny, int32_t *out_nz,
                                      float *out_fx, float *out_fy, float *out_fz)
{
    int hit = 0;
    float best_t = t_max;
    int32_t bnx = 0, bny = 0, bnz = 0;
    float inv_x = (fabsf(dx) > 1e-7f) ? (1.0f / dx) : 1e30f;
    float inv_y = (fabsf(dy) > 1e-7f) ? (1.0f / dy) : 1e30f;
    float inv_z = (fabsf(dz) > 1e-7f) ? (1.0f / dz) : 1e30f;

    for (uint32_t i = 0u; i < count; ++i) {
        float x0 = (float)bx + (float)boxes[i].x0 * 0.0625f;
        float x1 = (float)bx + (float)boxes[i].x1 * 0.0625f;
        float y0 = (float)by + (float)boxes[i].y0 * 0.0625f;
        float y1 = (float)by + (float)boxes[i].y1 * 0.0625f;
        float z0 = (float)bz + (float)boxes[i].z0 * 0.0625f;
        float z1 = (float)bz + (float)boxes[i].z1 * 0.0625f;

        float tx0 = (x0 - ox) * inv_x, tx1 = (x1 - ox) * inv_x;
        int32_t nx = (dx >= 0.0f) ? -1 : 1;
        if (tx0 > tx1) { float tmp = tx0; tx0 = tx1; tx1 = tmp; }

        float ty0 = (y0 - oy) * inv_y, ty1 = (y1 - oy) * inv_y;
        int32_t ny = (dy >= 0.0f) ? -1 : 1;
        if (ty0 > ty1) { float tmp = ty0; ty0 = ty1; ty1 = tmp; }

        float tz0 = (z0 - oz) * inv_z, tz1 = (z1 - oz) * inv_z;
        int32_t nz = (dz >= 0.0f) ? -1 : 1;
        if (tz0 > tz1) { float tmp = tz0; tz0 = tz1; tz1 = tmp; }

        float tmin = tx0;
        int32_t hnx = nx, hny = 0, hnz = 0;
        if (ty0 > tmin) { tmin = ty0; hnx = 0; hny = ny; hnz = 0; }
        if (tz0 > tmin) { tmin = tz0; hnx = 0; hny = 0; hnz = nz; }
        float tmax = tx1 < ty1 ? tx1 : ty1;
        if (tz1 < tmax) tmax = tz1;

        if (tmax >= tmin && tmax >= 0.0f && tmin < best_t) {
            float ht = (tmin >= 0.0f) ? tmin : 0.0f;
            best_t = ht;
            bnx = hnx; bny = hny; bnz = hnz;
            hit = 1;
        }
    }
    if (hit) {
        if (out_t)  *out_t  = best_t;
        if (out_nx) *out_nx = bnx;
        if (out_ny) *out_ny = bny;
        if (out_nz) *out_nz = bnz;
        if (out_fx) *out_fx = (ox + dx * best_t) - (float)bx;
        if (out_fy) *out_fy = (oy + dy * best_t) - (float)by;
        if (out_fz) *out_fz = (oz + dz * best_t) - (float)bz;
    }
    return hit;
}

#ifdef __cplusplus
}
#endif

#endif /* VF_SHAPE_H */
