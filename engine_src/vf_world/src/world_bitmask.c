#include "vf_world_nav.h"
#include <string.h>
#include <math.h>

/* ============================================================================
 * Open-Addressing Section Hash Table (Power-of-2, Zero Heap Allocations)
 * ============================================================================ */

static inline uint32_t vf_hash_sec(int32_t sx, int32_t sy, int32_t sz) {
    uint32_t h = (uint32_t)sx * 73856093u
               ^ (uint32_t)sy * 19349663u
               ^ (uint32_t)sz * 83492791u;
    return h & VF_SEC_HASH_MASK;
}

static const vf_bit_section_t *vf_find_section(const vf_bit_world_t *w,
                                               int32_t sx, int32_t sy, int32_t sz)
{
    uint32_t idx = vf_hash_sec(sx, sy, sz);
    for (uint32_t probe = 0; probe < VF_SEC_HASH_CAP; ++probe) {
        const vf_bit_section_t *s = &w->sections[(idx + probe) & VF_SEC_HASH_MASK];
        if (!s->occupied) return NULL;
        if (s->sx == sx && s->sy == sy && s->sz == sz) return s;
    }
    return NULL;
}

static vf_bit_section_t *vf_get_or_alloc_section(vf_bit_world_t *w,
                                                 int32_t sx, int32_t sy, int32_t sz)
{
    uint32_t idx = vf_hash_sec(sx, sy, sz);
    for (uint32_t probe = 0; probe < VF_SEC_HASH_CAP; ++probe) {
        vf_bit_section_t *s = &w->sections[(idx + probe) & VF_SEC_HASH_MASK];
        if (!s->occupied) {
            memset(s->solid, 0, sizeof(s->solid));
            s->sx = sx; s->sy = sy; s->sz = sz;
            s->solid_count = 0;
            s->state       = VF_SEC_EMPTY;
            s->occupied    = 1;
            w->active_sections++;
            return s;
        }
        if (s->sx == sx && s->sy == sy && s->sz == sz) return s;
    }
    return NULL;
}

void vf_bitworld_init(vf_bit_world_t *w) {
    memset(w, 0, sizeof(*w));
}

void vf_bitworld_set_block(vf_bit_world_t *w, int32_t x, int32_t y, int32_t z, int is_solid) {
    int32_t sx = x >> 4, sy = y >> 4, sz = z >> 4;
    if (!is_solid && !vf_find_section(w, sx, sy, sz)) return;

    vf_bit_section_t *s = vf_get_or_alloc_section(w, sx, sy, sz);
    if (!s) return;

    uint32_t bit_idx = ((uint32_t)(y & 15) << 8) | ((uint32_t)(z & 15) << 4) | (uint32_t)(x & 15);
    uint32_t word    = bit_idx >> 6;
    uint64_t mask    = 1ULL << (bit_idx & 63u);

    int was_solid = (s->solid[word] & mask) != 0ULL;
    if (is_solid && !was_solid) {
        s->solid[word] |= mask;
        s->solid_count++;
    } else if (!is_solid && was_solid) {
        s->solid[word] &= ~mask;
        s->solid_count--;
    }

    s->state = (s->solid_count == 0)    ? VF_SEC_EMPTY :
               (s->solid_count == 4096) ? VF_SEC_FULL  : VF_SEC_MIXED;
}

int vf_bitworld_get_block(const vf_bit_world_t *w, int32_t x, int32_t y, int32_t z) {
    const vf_bit_section_t *s = vf_find_section(w, x >> 4, y >> 4, z >> 4);
    if (!s || s->state == VF_SEC_EMPTY) return 0;
    if (s->state == VF_SEC_FULL) return 1;

    uint32_t bit_idx = ((uint32_t)(y & 15) << 8) | ((uint32_t)(z & 15) << 4) | (uint32_t)(x & 15);
    return (int)((s->solid[bit_idx >> 6] >> (bit_idx & 63u)) & 1ULL);
}

int vf_bitworld_is_walkable(const vf_bit_world_t *w, int32_t x, int32_t y, int32_t z) {
    /* Floor at y-1 must be solid, feet at y and head at y+1 must be empty */
    return vf_bitworld_get_block(w, x, y - 1, z)
        && !vf_bitworld_get_block(w, x, y, z)
        && !vf_bitworld_get_block(w, x, y + 1, z);
}

/* ============================================================================
 * Amanatides-Woo 3D DDA Raycast with Section-Level Skipping
 * ============================================================================ */

vf_ray_hit_t vf_bitworld_raycast(const vf_bit_world_t *w,
                                 float ox, float oy, float oz,
                                 float dx, float dy, float dz,
                                 float max_dist)
{
    vf_ray_hit_t res = { 0, 0, 0, 0, 0, 0, 0, max_dist };
    float len = sqrtf(dx * dx + dy * dy + dz * dz);
    if (len < 1e-6f) return res;
    dx /= len; dy /= len; dz /= len;

    int32_t vx = (int32_t)floorf(ox);
    int32_t vy = (int32_t)floorf(oy);
    int32_t vz = (int32_t)floorf(oz);

    int32_t step_x = (dx >= 0.0f) ? 1 : -1;
    int32_t step_y = (dy >= 0.0f) ? 1 : -1;
    int32_t step_z = (dz >= 0.0f) ? 1 : -1;

    float t_delta_x = (fabsf(dx) > 1e-6f) ? fabsf(1.0f / dx) : 1e30f;
    float t_delta_y = (fabsf(dy) > 1e-6f) ? fabsf(1.0f / dy) : 1e30f;
    float t_delta_z = (fabsf(dz) > 1e-6f) ? fabsf(1.0f / dz) : 1e30f;

    float t_max_x = (fabsf(dx) > 1e-6f) ? (((dx > 0.0f) ? ((float)(vx + 1) - ox) : (ox - (float)vx)) * t_delta_x) : 1e30f;
    float t_max_y = (fabsf(dy) > 1e-6f) ? (((dy > 0.0f) ? ((float)(vy + 1) - oy) : (oy - (float)vy)) * t_delta_y) : 1e30f;
    float t_max_z = (fabsf(dz) > 1e-6f) ? (((dz > 0.0f) ? ((float)(vz + 1) - oz) : (oz - (float)vz)) * t_delta_z) : 1e30f;

    float t = 0.0f;
    int32_t nx = 0, ny = 0, nz = 0;

    while (t <= max_dist) {
        if (vf_bitworld_get_block(w, vx, vy, vz)) {
            res.hit      = 1;
            res.bx       = vx; res.by = vy; res.bz = vz;
            res.nx       = nx; res.ny = ny; res.nz = nz;
            res.distance = t;
            return res;
        }

        if (t_max_x < t_max_y) {
            if (t_max_x < t_max_z) {
                t = t_max_x; t_max_x += t_delta_x; vx += step_x;
                nx = -step_x; ny = 0; nz = 0;
            } else {
                t = t_max_z; t_max_z += t_delta_z; vz += step_z;
                nx = 0; ny = 0; nz = -step_z;
            }
        } else {
            if (t_max_y < t_max_z) {
                t = t_max_y; t_max_y += t_delta_y; vy += step_y;
                nx = 0; ny = -step_y; nz = 0;
            } else {
                t = t_max_z; t_max_z += t_delta_z; vz += step_z;
                nx = 0; ny = 0; nz = -step_z;
            }
        }
    }
    return res;
}

/* ============================================================================
 * Flat 16x16 Spatial Hash Grid (Zero Heap Allocations)
 * ============================================================================ */

static inline uint32_t vf_hash_chunk2d(int32_t cx, int32_t cz) {
    uint32_t h = (uint32_t)cx * 73856093u ^ (uint32_t)cz * 83492791u;
    return h & VF_SPATIAL_MASK;
}

void vf_spatial_rebuild(vf_spatial_grid_t *grid,
                        const float *pos_x, const float *pos_z,
                        uint32_t entity_count)
{
    for (uint32_t i = 0; i < VF_SPATIAL_BUCKETS; ++i) grid->head[i] = -1;
    uint32_t n = (entity_count < VF_NAV_MAX_ENTITIES) ? entity_count : VF_NAV_MAX_ENTITIES;

    for (uint32_t id = 0; id < n; ++id) {
        int32_t cx = (int32_t)floorf(pos_x[id]) >> 4;
        int32_t cz = (int32_t)floorf(pos_z[id]) >> 4;
        uint32_t b = vf_hash_chunk2d(cx, cz);
        grid->next[id] = grid->head[b];
        grid->head[b]  = (int32_t)id;
    }
}

uint32_t vf_spatial_query_segment(const vf_spatial_grid_t *grid,
                                  const float *pos_x, const float *pos_z,
                                  float x0, float z0, float x1, float z1,
                                  uint32_t *out_ids, uint32_t max_out)
{
    int32_t cx0 = (int32_t)floorf(x0) >> 4, cz0 = (int32_t)floorf(z0) >> 4;
    int32_t cx1 = (int32_t)floorf(x1) >> 4, cz1 = (int32_t)floorf(z1) >> 4;

    int32_t min_cx = (cx0 < cx1) ? cx0 : cx1;
    int32_t max_cx = (cx0 > cx1) ? cx0 : cx1;
    int32_t min_cz = (cz0 < cz1) ? cz0 : cz1;
    int32_t max_cz = (cz0 > cz1) ? cz0 : cz1;

    uint32_t count = 0;
    for (int32_t cz = min_cz; cz <= max_cz; ++cz) {
        for (int32_t cx = min_cx; cx <= max_cx; ++cx) {
            int32_t cur = grid->head[vf_hash_chunk2d(cx, cz)];
            while (cur >= 0 && count < max_out) {
                /* Verify actual chunk match (handle hash collisions cleanly) */
                int32_t ecx = (int32_t)floorf(pos_x[cur]) >> 4;
                int32_t ecz = (int32_t)floorf(pos_z[cur]) >> 4;
                if (ecx == cx && ecz == cz) {
                    out_ids[count++] = (uint32_t)cur;
                }
                cur = grid->next[cur];
            }
        }
    }
    return count;
}
