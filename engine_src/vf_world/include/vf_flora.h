#ifndef VF_FLORA_H
#define VF_FLORA_H

#include <stdint.h>
#include <string.h>
#include <math.h>

/* ============================================================================
 * VoxelFlow 5/20 FLORA — Pure C11 DOD Flora Core
 *  - 8-byte GPU flora instance (vf_flora_inst_t)
 *  - Toroidal 64x64 RGBA16F footprint map (0.25m texels, B = footY, zero blur)
 *  - Binary min-heap sapling growth scheduler (O(1) peek, <= 1 tree/tick cap)
 * ============================================================================ */

enum {
    VF_FLORA_KIND_GRASS   = 0u, /* 5 Sub-UV sliced blades (short_grass, tall_grass, fern) */
    VF_FLORA_KIND_CROSS   = 1u, /* 2 crossed planes (flowers, saplings, mushrooms, cane, bamboo, firefly) */
    VF_FLORA_KIND_CROP    = 2u, /* 4 '#' grid planes (wheat, carrots, potatoes) */
    VF_FLORA_KIND_VINE    = 3u, /* up to 4 wall planes via 4-bit meta N/S/E/W */
    VF_FLORA_KIND_HANGING = 4u  /* ceiling-anchored 2 crossed planes (pale_hanging_moss) */
};

enum {
    VF_FLORA_TINT_NONE    = 0u,
    VF_FLORA_TINT_PLAINS  = 1u,
    VF_FLORA_TINT_FERN    = 2u,
    VF_FLORA_TINT_VINE    = 3u
};

/* Exactly 8 bytes matching vk_flora.vert FloraInst */
typedef struct vf_flora_inst {
    uint32_t lo; /* lx(4) | ly(4) | lz(4) | kind(4) | tex_layer(14) | tint_id(2) */
    uint32_t hi; /* sec_idx(16) | stage_meta(8) | flags(8) */
} vf_flora_inst_t;

_Static_assert(sizeof(vf_flora_inst_t) == 8, "vf_flora_inst_t must be 8 bytes");

static inline vf_flora_inst_t vf_pack_flora_inst(uint32_t lx, uint32_t ly, uint32_t lz,
                                                 uint32_t kind, uint32_t tex_layer, uint32_t tint_id,
                                                 uint32_t sec_idx, uint32_t stage_meta)
{
    vf_flora_inst_t out;
    out.lo = (lx & 15u) | ((ly & 15u) << 4u) | ((lz & 15u) << 8u)
           | ((kind & 15u) << 12u) | ((tex_layer & 0x3FFFu) << 16u) | ((tint_id & 3u) << 30u);
    out.hi = (sec_idx & 0xFFFFu) | ((stage_meta & 0xFFu) << 16u);
    return out;
}

/* ============================================================================
 * 1. Toroidal 64x64 RGBA16F Footprint Trail Map (16x16 world meters, 0.25m/texel)
 *    - R, G: bend vector (dx, dz)
 *    - B:    footY (blocks floor/cave bleed via |root.y - footY| < 1.5)
 *    - A:    trail weight [0..1]
 *    - Stepping to a new texel clears ONLY the 1 newly-entered ring row/col!
 * ============================================================================ */
#define VF_FP_DIM 64
#define VF_FP_MASK 63

typedef struct vf_footprint_map {
    float    dx[VF_FP_DIM * VF_FP_DIM];
    float    dz[VF_FP_DIM * VF_FP_DIM];
    float    fy[VF_FP_DIM * VF_FP_DIM];
    float    wt[VF_FP_DIM * VF_FP_DIM];
    uint16_t rgba16f[VF_FP_DIM * VF_FP_DIM * 4];
    int32_t  center_tx;
    int32_t  center_tz;
    uint8_t  inited;
} vf_footprint_map_t;

static inline uint16_t vf_f32_to_f16(float f) {
    union { float f; uint32_t u; } v;
    v.f = f;
    uint32_t sign = (v.u >> 16u) & 0x8000u;
    int32_t  exp  = (int32_t)((v.u >> 23u) & 0xFFu) - 127 + 15;
    uint32_t mant = v.u & 0x7FFFFFu;
    if (exp <= 0) {
        if (exp < -10) return (uint16_t)sign;
        mant = (mant | 0x800000u) >> (uint32_t)(1 - exp);
        return (uint16_t)(sign | (mant >> 13u));
    }
    if (exp >= 31) return (uint16_t)(sign | 0x7C00u);
    return (uint16_t)(sign | ((uint32_t)exp << 10u) | (mant >> 13u));
}

static inline void vf_fp_clear_row(vf_footprint_map_t *m, int32_t tz) {
    uint32_t row = (uint32_t)(tz & VF_FP_MASK);
    uint32_t base = row * VF_FP_DIM;
    memset(&m->dx[base], 0, VF_FP_DIM * sizeof(float));
    memset(&m->dz[base], 0, VF_FP_DIM * sizeof(float));
    memset(&m->fy[base], 0, VF_FP_DIM * sizeof(float));
    memset(&m->wt[base], 0, VF_FP_DIM * sizeof(float));
}

static inline void vf_fp_clear_col(vf_footprint_map_t *m, int32_t tx) {
    uint32_t col = (uint32_t)(tx & VF_FP_MASK);
    for (uint32_t r = 0u; r < VF_FP_DIM; ++r) {
        uint32_t idx = r * VF_FP_DIM + col;
        m->dx[idx] = 0.0f; m->dz[idx] = 0.0f; m->fy[idx] = 0.0f; m->wt[idx] = 0.0f;
    }
}

static inline void vf_fp_init(vf_footprint_map_t *m) {
    memset(m, 0, sizeof(*m));
}

static inline void vf_fp_step(vf_footprint_map_t *m, float px, float py, float pz, float vx, float vz) {
    int32_t ntx = (int32_t)floorf(px * 4.0f);
    int32_t ntz = (int32_t)floorf(pz * 4.0f);

    if (!m->inited) {
        memset(m, 0, sizeof(*m));
        m->center_tx = ntx;
        m->center_tz = ntz;
        m->inited = 1u;
    } else {
        int32_t dtx = ntx - m->center_tx;
        int32_t dtz = ntz - m->center_tz;
        if (dtx > 32 || dtx < -32 || dtz > 32 || dtz < -32) {
            memset(m->dx, 0, sizeof(m->dx));
            memset(m->dz, 0, sizeof(m->dz));
            memset(m->fy, 0, sizeof(m->fy));
            memset(m->wt, 0, sizeof(m->wt));
        } else {
            /* Clear only the exact ring edge that wrapped into the new window (zero bilinear blur!) */
            while (m->center_tx < ntx) { m->center_tx++; vf_fp_clear_col(m, m->center_tx + 31); }
            while (m->center_tx > ntx) { m->center_tx--; vf_fp_clear_col(m, m->center_tx - 32); }
            while (m->center_tz < ntz) { m->center_tz++; vf_fp_clear_row(m, m->center_tz + 31); }
            while (m->center_tz > ntz) { m->center_tz--; vf_fp_clear_row(m, m->center_tz - 32); }
        }
    }

    /* Elastic spring-back decay (~1.8s recovery at 20 TPS) */
    for (uint32_t i = 0u; i < VF_FP_DIM * VF_FP_DIM; ++i) {
        if (m->wt[i] > 0.005f) {
            m->dx[i] *= 0.93f;
            m->dz[i] *= 0.93f;
            m->wt[i] *= 0.93f;
        } else if (m->wt[i] > 0.0f) {
            m->dx[i] = 0.0f; m->dz[i] = 0.0f; m->wt[i] = 0.0f;
        }
    }

    /* Stamp player footprint radius (~0.85m = 3.4 texels) */
    float vlen = sqrtf(vx * vx + vz * vz);
    float vnx = (vlen > 0.15f) ? (vx / vlen) : 0.0f;
    float vnz = (vlen > 0.15f) ? (vz / vlen) : 0.0f;
    for (int32_t oz = -3; oz <= 3; ++oz) {
        for (int32_t ox = -3; ox <= 3; ++ox) {
            int32_t tx = ntx + ox;
            int32_t tz = ntz + oz;
            float wx = ((float)tx + 0.5f) * 0.25f;
            float wz = ((float)tz + 0.5f) * 0.25f;
            float rx = wx - px, rz = wz - pz;
            float r2 = rx * rx + rz * rz;
            if (r2 >= 0.85f * 0.85f) continue;
            float r = sqrtf(r2);
            float push = 1.0f - (r / 0.85f);
            float bx = (r > 0.02f) ? (rx / r) : vnx;
            float bz = (r > 0.02f) ? (rz / r) : vnz;
            bx = bx * 0.75f + vnx * 0.35f;
            bz = bz * 0.75f + vnz * 0.35f;
            uint32_t idx = ((uint32_t)(tz & VF_FP_MASK)) * VF_FP_DIM + (uint32_t)(tx & VF_FP_MASK);
            m->dx[idx] = bx * push;
            m->dz[idx] = bz * push;
            m->fy[idx] = py;
            if (push > m->wt[idx]) m->wt[idx] = push;
        }
    }

    /* Pack RGBA16F for GPU upload (32 KB) */
    for (uint32_t i = 0u; i < VF_FP_DIM * VF_FP_DIM; ++i) {
        m->rgba16f[i * 4u + 0u] = vf_f32_to_f16(m->dx[i]);
        m->rgba16f[i * 4u + 1u] = vf_f32_to_f16(m->dz[i]);
        m->rgba16f[i * 4u + 2u] = vf_f32_to_f16(m->fy[i]);
        m->rgba16f[i * 4u + 3u] = vf_f32_to_f16(m->wt[i]);
    }
}

/* ============================================================================
 * 2. Binary Min-Heap Sapling Scheduler (O(1) peek, O(log N) push/pop)
 *    - Lazy validation on pop (broken saplings cost 0 on break)
 *    - Deferred retry (+1200 ticks) when dark/blocked so root never stalls queue
 * ============================================================================ */
#define VF_SAPLING_HEAP_MAX 4096u

typedef struct vf_sapling_node {
    uint64_t grow_at_tick;
    int32_t  wx, wy, wz;
    uint16_t bid;
    uint16_t pad;
} vf_sapling_node_t;

typedef struct vf_sapling_heap {
    vf_sapling_node_t nodes[VF_SAPLING_HEAP_MAX];
    uint32_t          count;
} vf_sapling_heap_t;

static inline void vf_sapling_heap_init(vf_sapling_heap_t *h) {
    h->count = 0u;
}

static inline int vf_sapling_heap_push(vf_sapling_heap_t *h, uint64_t grow_at_tick,
                                       int32_t wx, int32_t wy, int32_t wz, uint16_t bid)
{
    if (h->count >= VF_SAPLING_HEAP_MAX) return 0;
    uint32_t i = h->count++;
    h->nodes[i] = (vf_sapling_node_t){ grow_at_tick, wx, wy, wz, bid, 0u };
    while (i > 0u) {
        uint32_t p = (i - 1u) >> 1u;
        if (h->nodes[p].grow_at_tick <= h->nodes[i].grow_at_tick) break;
        vf_sapling_node_t tmp = h->nodes[p];
        h->nodes[p] = h->nodes[i];
        h->nodes[i] = tmp;
        i = p;
    }
    return 1;
}

static inline int vf_sapling_heap_pop(vf_sapling_heap_t *h, vf_sapling_node_t *out) {
    if (h->count == 0u) return 0;
    if (out) *out = h->nodes[0];
    h->count--;
    if (h->count == 0u) return 1;
    h->nodes[0] = h->nodes[h->count];
    uint32_t i = 0u;
    for (;;) {
        uint32_t l = (i << 1u) + 1u;
        uint32_t r = l + 1u;
        uint32_t sm = i;
        if (l < h->count && h->nodes[l].grow_at_tick < h->nodes[sm].grow_at_tick) sm = l;
        if (r < h->count && h->nodes[r].grow_at_tick < h->nodes[sm].grow_at_tick) sm = r;
        if (sm == i) break;
        vf_sapling_node_t tmp = h->nodes[i];
        h->nodes[i] = h->nodes[sm];
        h->nodes[sm] = tmp;
        i = sm;
    }
    return 1;
}

#endif /* VF_FLORA_H */
