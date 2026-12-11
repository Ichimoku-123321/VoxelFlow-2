#include "vf_render_internal.h"

typedef struct vf_light_section {
    _Alignas(64) uint16_t cells[4096];
    _Alignas(64) uint16_t opaque_rows[16][16];
} vf_light_section_t;

static void vf_light_clear(vf_light_section_t *ls) {
    memset(ls->cells, 0, sizeof(ls->cells));
    memset(ls->opaque_rows, 0, sizeof(ls->opaque_rows));
}

static void vf_light_add_emitter(vf_light_section_t *ls, uint32_t x, uint32_t y, uint32_t z,
                                 uint8_t r4, uint8_t g4, uint8_t b4, uint8_t sky4) {
    uint32_t idx = (y << 8u) | (z << 4u) | x;
    uint16_t cur = ls->cells[idx];
    uint32_t cr = cur & 15u, cg = (cur >> 4u) & 15u, cb = (cur >> 8u) & 15u, cs = (cur >> 12u) & 15u;
    if (r4 > cr) cr = r4;
    if (g4 > cg) cg = g4;
    if (b4 > cb) cb = b4;
    if (sky4 > cs) cs = sky4;
    ls->cells[idx] = (uint16_t)(cr | (cg << 4u) | (cb << 8u) | (cs << 12u));
}

static void vf_light_solve_floodfill(vf_light_section_t *ls) {
    static const int8_t D[6][3] = { {1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1} };
    uint16_t q[8192];
    uint32_t head = 0u, tail = 0u;
    for (uint32_t i = 0u; i < 4096u; ++i) {
        if (ls->cells[i] != 0u) q[tail++ & 8191u] = (uint16_t)i;
    }
    while (head != tail) {
        uint32_t idx = q[head++ & 8191u];
        uint16_t cur = ls->cells[idx];
        uint32_t cr = cur & 15u, cg = (cur >> 4u) & 15u, cb = (cur >> 8u) & 15u, cs = (cur >> 12u) & 15u;
        uint32_t nr = cr ? cr - 1u : 0u, ng = cg ? cg - 1u : 0u, nb = cb ? cb - 1u : 0u, ns = cs ? cs - 1u : 0u;
        if ((nr | ng | nb | ns) == 0u) continue;
        int x = (int)(idx & 15u), z = (int)((idx >> 4u) & 15u), y = (int)(idx >> 8u);
        for (int d = 0; d < 6; ++d) {
            int nx = x + D[d][0], ny = y + D[d][1], nz = z + D[d][2];
            if ((uint32_t)nx >= 16u || (uint32_t)ny >= 16u || (uint32_t)nz >= 16u) continue;
            if ((ls->opaque_rows[ny][nz] >> nx) & 1u) continue;
            uint32_t nidx = ((uint32_t)ny << 8u) | ((uint32_t)nz << 4u) | (uint32_t)nx;
            uint16_t old = ls->cells[nidx];
            uint32_t or4 = old & 15u, og4 = (old >> 4u) & 15u, ob4 = (old >> 8u) & 15u, os4 = (old >> 12u) & 15u;
            uint32_t sr = (nr > or4) ? nr : or4;
            uint32_t sg = (ng > og4) ? ng : og4;
            uint32_t sb = (nb > ob4) ? nb : ob4;
            uint32_t ss = (ns > os4) ? ns : os4;
            uint16_t nv = (uint16_t)(sr | (sg << 4u) | (sb << 8u) | (ss << 12u));
            if (nv != old) {
                ls->cells[nidx] = nv;
                q[tail++ & 8191u] = (uint16_t)nidx;
            }
        }
    }
}

void solve_section_light_cross(int32_t slot_idx) {
    stone_sec_t *sec = &g_secs[slot_idx];
    if (!sec->light_data) {
        sec->light_data = (uint16_t *)calloc(VF_CHUNK_VOXELS, sizeof(uint16_t));
        if (!sec->light_data) return;
    }

    static _Alignas(64) vf_light_section_t ls;
    vf_light_clear(&ls);

    int32_t bx0 = sec->sx * 16, by0 = sec->sy * 16, bz0 = sec->sz * 16;
    for (uint32_t y = 0; y < 16u; ++y) {
        for (uint32_t z = 0; z < 16u; ++z) {
            uint64_t w = sec->occ_mask[(y << 2u) | (z >> 2u)];
            ls.opaque_rows[y][z] = (uint16_t)((w >> ((z & 3u) << 4u)) & 0xFFFFu);
        }
    }

    /* Seed sky light from above & cross-chunk boundaries */
    for (uint32_t z = 0; z < 16u; ++z) {
        for (uint32_t x = 0; x < 16u; ++x) {
            uint16_t above = get_light_world(bx0 + (int32_t)x, by0 + 16, bz0 + (int32_t)z);
            uint8_t sky = (uint8_t)((above >> 12) & 15u);
            for (int y = 15; y >= 0; --y) {
                if ((ls.opaque_rows[y][z] >> x) & 1u) { sky = 0u; break; }
                if (sky > 0u) {
                    vf_light_add_emitter(&ls, x, (uint32_t)y, z, 0u, 0u, 0u, sky);
                }
            }
        }
    }

    /* Cross-chunk horizontal & bottom boundary seeding */
    for (uint32_t y = 0; y < 16u; ++y) {
        for (uint32_t a = 0; a < 16u; ++a) {
            static const int8_t BDIR[4][2] = { {-1,0}, {1,0}, {0,-1}, {0,1} };
            uint32_t bx[4] = { 0u, 15u, a, a };
            uint32_t bz[4] = { a, a, 0u, 15u };
            for (int d = 0; d < 4; ++d) {
                if ((ls.opaque_rows[y][bz[d]] >> bx[d]) & 1u) continue;
                uint16_t nb = get_light_world(bx0 + (int32_t)bx[d] + BDIR[d][0],
                                              by0 + (int32_t)y,
                                              bz0 + (int32_t)bz[d] + BDIR[d][1]);
                uint8_t r = (uint8_t)(nb & 15u), g = (uint8_t)((nb >> 4) & 15u);
                uint8_t b = (uint8_t)((nb >> 8) & 15u), sk = (uint8_t)((nb >> 12) & 15u);
                r = (r > 1u) ? (r - 1u) : 0u;
                g = (g > 1u) ? (g - 1u) : 0u;
                b = (b > 1u) ? (b - 1u) : 0u;
                sk = (sk > 1u) ? (sk - 1u) : 0u;
                if (r | g | b | sk) vf_light_add_emitter(&ls, bx[d], y, bz[d], r, g, b, sk);
            }
        }
    }

    vf_light_solve_floodfill(&ls);
    memcpy(sec->light_data, ls.cells, sizeof(ls.cells));
    sec->dirty_light = 0;
    sec->dirty_mesh  = 1;
}

/* --- Binary Greedy Meshing (w x h up to 16x16 per face) for SEC_MIXED --- */

