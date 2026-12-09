#include "vf_world_internal.h"

vf_dag_scheduler_t *g_dag = NULL;
vf_frame_arena_t    g_mesh_arena;
int                 g_mesh_arena_ready = 0;
vf_solid_face_t    *g_worker_mesh_scratch = NULL;
vf_mesh_job_t       g_mesh_jobs[VF_MAX_MESH_JOBS_PER_FRAME];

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

static uint16_t get_oriented_face_tex(uint16_t cell, uint32_t dir) {
    uint16_t bid = VF_CELL_ID(cell);
    const vf_block_def_t *def = &g_block_defs[(bid < VF_MAX_BLOCK_DEFS) ? bid : 0u];
    if (bid != 0u && bid == g_flora_farmland_id && dir == 4u) {
        return (VF_CELL_META(cell) & 1u) ? 1217u : 1216u;
    }
    if (def->category != VF_CAT_CONTAINER) return def->tex_faces[dir];
    uint8_t ctype = get_block_cont_type(bid);
    uint8_t meta  = VF_CELL_META(cell);
    if (ctype == VF_CONT_FURNACE || ctype == VF_CONT_BLAST || ctype == VF_CONT_SMOKER) {
        uint32_t facing = meta & 3u;
        int lit = (meta >> 2u) & 1;
        if (dir == facing) return (uint16_t)(def->tex_faces[0] + (lit ? 1u : 0u));
        if (dir < 4u) return def->tex_faces[2];
        return def->tex_faces[dir];
    }
    if (ctype == VF_CONT_CHEST || ctype == VF_CONT_ENDER) {
        uint32_t facing = meta & 3u;
        if (dir == facing) return def->tex_faces[0];
        if (dir < 4u) return def->tex_faces[2];
        return def->tex_faces[dir];
    }
    if (ctype == VF_CONT_BARREL) {
        uint32_t facing = meta & 7u;
        if (facing > 5u) facing = 4u;
        uint32_t opp = facing ^ 1u;
        if (dir == facing) return def->tex_faces[4];
        if (dir == opp)    return def->tex_faces[5];
        return def->tex_faces[2];
    }
    if (ctype == VF_CONT_DISPENSER) {
        uint32_t facing = meta & 7u;
        if (facing > 5u) facing = 0u;
        if (dir == facing) return def->tex_faces[0];
        return (dir >= 4u) ? def->tex_faces[4] : def->tex_faces[2];
    }
    return def->tex_faces[dir];
}

static uint32_t greedy_mesh_mixed(const stone_sec_t *sec, vf_solid_face_t *out, uint32_t max_faces) {
    uint32_t fcnt = 0;
    int32_t bx0 = sec->sx * 16, by0 = sec->sy * 16, bz0 = sec->sz * 16;

    /* 6 directions: 0:+Z, 1:-Z, 2:+X, 3:-X, 4:+Y, 5:-Y */
    static const int8_t DN[6][3] = {
        {0,0,1}, {0,0,-1}, {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}
    };

    for (uint32_t dir = 0; dir < 6u; ++dir) {
        for (int slice = 0; slice < 16; ++slice) {
            uint16_t tex_grid[16][16];
            uint16_t mat_grid[16][16];
            uint16_t mask[16];
            memset(mask, 0, sizeof(mask));

            for (int v = 0; v < 16; ++v) {
                for (int u = 0; u < 16; ++u) {
                    int x = 0, y = 0, z = 0;
                    if (dir < 2u)      { x = u; y = v; z = slice; } /* +Z/-Z: u=X, v=Y */
                    else if (dir < 4u) { z = u; y = v; x = slice; } /* +X/-X: u=Z, v=Y */
                    else               { x = u; z = v; y = slice; } /* +Y/-Y: u=X, v=Z */

                    uint16_t cell = sec_read_blk(sec, ((uint32_t)y << 8u) | ((uint32_t)z << 4u) | (uint32_t)x);
                    uint16_t blk = VF_CELL_ID(cell);
                    const vf_block_def_t *def = &g_block_defs[(blk < VF_MAX_BLOCK_DEFS) ? blk : 0u];
                    if ((def->flags & VF_BLK_F_OPAQUE) == 0u) continue;

                    int nx = x + DN[dir][0], ny = y + DN[dir][1], nz = z + DN[dir][2];
                    int occ = ((uint32_t)nx < 16u && (uint32_t)ny < 16u && (uint32_t)nz < 16u)
                        ? (int)((sec->occ_mask[((uint32_t)ny << 2u) | ((uint32_t)nz >> 2u)] >> (((uint32_t)nz & 3u) << 4u | (uint32_t)nx)) & 1ULL)
                        : is_world_solid_1bit(bx0 + nx, by0 + ny, bz0 + nz);
                    if (!occ) {
                        mask[v] |= (uint16_t)(1u << (uint32_t)u);
                        tex_grid[v][u] = get_oriented_face_tex(cell, dir);
                        uint16_t r8 = def->roughness_q8 ? (uint16_t)def->roughness_q8 : 216u;
                        uint16_t m1 = (def->flags & VF_BLK_F_METALLIC) ? 256u : 0u;
                        uint16_t cmeta = (def->category == VF_CAT_CONTAINER || (blk != 0u && blk == g_flora_farmland_id)) ? (uint16_t)((VF_CELL_META(cell) + 1u) << 9u) : 0u;
                        mat_grid[v][u] = (uint16_t)(r8 | m1 | cmeta);
                    }
                }
            }

            /* Greedy 2D merge using __builtin_ctz over row bitmasks */
            for (int v = 0; v < 16; ++v) {
                while (mask[v]) {
                    int u = __builtin_ctz((unsigned int)mask[v]);
                    uint16_t t = tex_grid[v][u];
                    uint16_t m = mat_grid[v][u];

                    int w = 1;
                    while (u + w < 16 && ((mask[v] >> (u + w)) & 1) && tex_grid[v][u + w] == t && mat_grid[v][u + w] == m) {
                        w++;
                    }
                    uint16_t row_bits = (uint16_t)(((1u << w) - 1u) << u);

                    int h = 1;
                    while (v + h < 16) {
                        if ((mask[v + h] & row_bits) != row_bits) break;
                        int ok = 1;
                        for (int k = 0; k < w; ++k) {
                            if (tex_grid[v + h][u + k] != t || mat_grid[v + h][u + k] != m) { ok = 0; break; }
                        }
                        if (!ok) break;
                        h++;
                    }

                    for (int dy = 0; dy < h; ++dy) {
                        mask[v + dy] &= (uint16_t)~row_bits;
                    }

                    if (fcnt < max_faces) {
                        uint32_t px = 0, py = 0, pz = 0;
                        if (dir < 2u)      { px = (uint32_t)u; py = (uint32_t)v; pz = (uint32_t)slice; }
                        else if (dir < 4u) { pz = (uint32_t)u; py = (uint32_t)v; px = (uint32_t)slice; }
                        else               { px = (uint32_t)u; pz = (uint32_t)v; py = (uint32_t)slice; }
                        out[fcnt++] = vf_pack_solid_face(
                            px, py, pz, dir, t,
                            (uint32_t)(w - 1), (uint32_t)(h - 1), 0xFFu,
                            (uint32_t)m, 1u
                        );
                    }
                }
            }
        }
    }
    return fcnt;
}

/* Pure CPU worker kernel (zero GL calls, lock-free arena staging) */

static inline vf_solid_face_t vf_pack_fluid_face(uint32_t x, uint32_t y, uint32_t z, uint32_t nrm,
                                                 uint32_t tex, uint32_t w, uint32_t h,
                                                 uint32_t rough8, uint32_t fl_fall, uint32_t fl_lvl) {
    uint32_t lo = (x & 31u) | ((y & 31u) << 5u) | ((z & 31u) << 10u) | ((nrm & 7u) << 15u) | ((tex & 0x3FFFu) << 18u);
    uint32_t hi = ((w - 1u) & 15u) | (((h - 1u) & 15u) << 4u) | (0xFFu << 8u)
                | ((rough8 & 0xFFu) << 16u) | ((fl_fall & 1u) << 24u) | ((fl_lvl & 7u) << 25u) | (2u << 28u);
    return (vf_solid_face_t)(((uint64_t)hi << 32u) | (uint64_t)lo);
}

static uint32_t mesh_section_fluids(const stone_sec_t *sec, vf_solid_face_t *out, uint32_t fcnt, uint32_t max_faces) {
    if (!sec->fluid_lvl) return fcnt;
    const uint8_t *fl = sec->fluid_lvl;
    int32_t bx0 = sec->sx * 16, by0 = sec->sy * 16, bz0 = sec->sz * 16;

    /* 1. Greedy-mesh +Y top faces of fluid voxels with identical (type, lvl, fall) */
    for (uint32_t y = 0; y < 16u && fcnt < max_faces; ++y) {
        uint8_t plane[256];
        for (uint32_t z = 0; z < 16u; ++z) {
            for (uint32_t x = 0; x < 16u; ++x) {
                uint8_t v = fl[(y << 8u) | (z << 4u) | x];
                if (v == 0u) { plane[(z << 4u) | x] = 0u; continue; }
                uint32_t ty = VF_FLUID_TYPE(v);
                uint8_t above = (y < 15u) ? fl[((y + 1u) << 8u) | (z << 4u) | x]
                                          : get_fluid_world(bx0 + (int32_t)x, by0 + 16, bz0 + (int32_t)z);
                plane[(z << 4u) | x] = (VF_FLUID_TYPE(above) == ty) ? 0u : v;
            }
        }
        for (uint32_t z = 0; z < 16u && fcnt < max_faces; ++z) {
            for (uint32_t x = 0; x < 16u && fcnt < max_faces; ) {
                uint8_t v = plane[(z << 4u) | x];
                if (v == 0u) { ++x; continue; }
                uint32_t w = 1u;
                while (x + w < 16u && plane[(z << 4u) | (x + w)] == v) ++w;
                uint32_t h = 1u;
                while (z + h < 16u) {
                    uint32_t k = 0u;
                    while (k < w && plane[((z + h) << 4u) | (x + k)] == v) ++k;
                    if (k < w) break;
                    ++h;
                }
                for (uint32_t dz = 0; dz < h; ++dz)
                    for (uint32_t dx = 0; dx < w; ++dx)
                        plane[((z + dz) << 4u) | (x + dx)] = 0u;
                uint32_t ty = VF_FLUID_TYPE(v);
                uint32_t tex = (ty == VF_FLUID_WATER) ? VF_FLUID_TEX_WATER_ANIM : VF_FLUID_TEX_LAVA_ANIM;
                uint32_t rgh = (ty == VF_FLUID_WATER) ? 20u : 140u;
                out[fcnt++] = vf_pack_fluid_face(x, y, z, 4u, tex, w, h, rgh, VF_FLUID_FALL(v), VF_FLUID_LVL(v));
                x += w;
            }
        }
    }

    /* 2. 1-bit culled side & bottom faces (only exposed to air/other fluid) */
    static const int8_t SD[5][3] = { {0,0,1}, {0,0,-1}, {1,0,0}, {-1,0,0}, {0,-1,0} };
    static const uint8_t SN[5]   = { 0u, 1u, 2u, 3u, 5u };
    for (uint32_t y = 0; y < 16u && fcnt < max_faces; ++y) {
        for (uint32_t z = 0; z < 16u && fcnt < max_faces; ++z) {
            for (uint32_t x = 0; x < 16u && fcnt < max_faces; ++x) {
                uint8_t v = fl[(y << 8u) | (z << 4u) | x];
                if (v == 0u) continue;
                uint32_t ty  = VF_FLUID_TYPE(v);
                uint32_t tex = (ty == VF_FLUID_WATER) ? VF_FLUID_TEX_WATER_ANIM : VF_FLUID_TEX_LAVA_ANIM;
                uint32_t rgh = (ty == VF_FLUID_WATER) ? 20u : 140u;
                uint32_t v_fall = VF_FLUID_FALL(v), v_lvl = VF_FLUID_LVL(v);
                for (int d = 0; d < 5 && fcnt < max_faces; ++d) {
                    int32_t nx = (int32_t)x + SD[d][0], ny = (int32_t)y + SD[d][1], nz = (int32_t)z + SD[d][2];
                    int32_t wx = bx0 + nx, wy = by0 + ny, wz = bz0 + nz;
                    if (is_world_solid_1bit(wx, wy, wz)) continue;
                    uint8_t nf = (nx >= 0 && nx < 16 && ny >= 0 && ny < 16 && nz >= 0 && nz < 16)
                                 ? fl[((uint32_t)ny << 8u) | ((uint32_t)nz << 4u) | (uint32_t)nx]
                                 : get_fluid_world(wx, wy, wz);
                    if (VF_FLUID_TYPE(nf) == ty) {
                        if (d == 4) continue; /* Bottom face hidden when same fluid is below */
                        uint32_t nf_fall = VF_FLUID_FALL(nf), nf_lvl = VF_FLUID_LVL(nf);
                        /* Only cull horizontal side face if neighbor is at least as tall (prevents step-down holes!) */
                        if (nf_fall || (!v_fall && nf_lvl <= v_lvl)) continue;
                    }
                    out[fcnt++] = vf_pack_fluid_face(x, y, z, SN[d], tex, 1u, 1u, rgh, v_fall, v_lvl);
                }
            }
        }
    }
    return fcnt;
}


static int shape_connects_to(uint8_t my_kind, int32_t wx, int32_t wy, int32_t wz) {
    if (is_world_solid_1bit(wx, wy, wz)) return 1;
    if (!world_has_shape_bit(wx, wy, wz)) return 0;
    uint16_t nb_id = VF_CELL_ID(get_block_world(wx, wy, wz));
    if (nb_id >= g_block_def_count) return 0;
    uint8_t nk = g_block_defs[nb_id].orient_mode;
    if (nk == my_kind) return 1;
    if ((my_kind == VF_SHAPE_WALL && nk == VF_SHAPE_PANE) ||
        (my_kind == VF_SHAPE_PANE && nk == VF_SHAPE_WALL)) return 1;
    return 0;
}

uint8_t get_shape_conn4(int32_t wx, int32_t wy, int32_t wz, uint8_t shape_kind) {
    if (shape_kind == VF_SHAPE_CHEST) {
        uint16_t cid = vf_cont_hash_find(&g_cont, pack_blk_key(wx, wy, wz));
        if (cid >= VF_CONT_MAX) return 0u;
        uint16_t pid = g_cont.hdrs[cid].partner_id;
        if (pid == VF_CONT_NONE || pid >= VF_CONT_MAX) return 0u;
        int32_t dx = g_cont.wx[pid] - wx, dz = g_cont.wz[pid] - wz;
        if (dz ==  1) return VF_CONN_S;
        if (dz == -1) return VF_CONN_N;
        if (dx ==  1) return VF_CONN_E;
        if (dx == -1) return VF_CONN_W;
        return 0u;
    }
    if (shape_kind != VF_SHAPE_FENCE && shape_kind != VF_SHAPE_WALL && shape_kind != VF_SHAPE_PANE) return 0u;
    uint8_t c = 0u;
    if (shape_connects_to(shape_kind, wx, wy, wz + 1)) c |= VF_CONN_S;
    if (shape_connects_to(shape_kind, wx, wy, wz - 1)) c |= VF_CONN_N;
    if (shape_connects_to(shape_kind, wx + 1, wy, wz)) c |= VF_CONN_E;
    if (shape_connects_to(shape_kind, wx - 1, wy, wz)) c |= VF_CONN_W;
    return c;
}

static int get_stair_at(int32_t wx, int32_t wy, int32_t wz, uint8_t *out_facing, uint8_t *out_top) {
    if (!world_has_shape_bit(wx, wy, wz)) return 0;
    uint16_t cell = get_block_world(wx, wy, wz);
    uint16_t bid = VF_CELL_ID(cell);
    if (bid >= g_block_def_count || g_block_defs[bid].orient_mode != VF_SHAPE_STAIRS) return 0;
    uint8_t m = VF_CELL_META(cell);
    *out_facing = m & 3u;
    *out_top    = (m >> 2u) & 1u;
    return 1;
}

/* On-the-fly inner/outer stair corners (0 bits stored in world memory) */
uint8_t get_stair_corner(int32_t wx, int32_t wy, int32_t wz, uint8_t meta) {
    static const int8_t  BACK_D[4][2] = { {0, 1}, {0, -1}, {1, 0}, {-1, 0} };
    static const uint8_t LEFT_F[4]    = { 3u, 2u, 0u, 1u };
    static const uint8_t RIGHT_F[4]   = { 2u, 3u, 1u, 0u };
    uint8_t f = meta & 3u;
    uint8_t top = (meta >> 2u) & 1u;
    uint8_t nf = 0u, nt = 0u;

    /* Check back neighbor -> outer corner */
    if (get_stair_at(wx + BACK_D[f][0], wy, wz + BACK_D[f][1], &nf, &nt) && nt == top) {
        if (nf == LEFT_F[f]) {
            uint8_t sf = 0u, st = 0u;
            if (!get_stair_at(wx + BACK_D[RIGHT_F[f]][0], wy, wz + BACK_D[RIGHT_F[f]][1], &sf, &st) || sf != f || st != top) {
                return VF_STAIR_OUTER_LEFT;
            }
        } else if (nf == RIGHT_F[f]) {
            uint8_t sf = 0u, st = 0u;
            if (!get_stair_at(wx + BACK_D[LEFT_F[f]][0], wy, wz + BACK_D[LEFT_F[f]][1], &sf, &st) || sf != f || st != top) {
                return VF_STAIR_OUTER_RIGHT;
            }
        }
    }
    /* Check front neighbor -> inner corner */
    if (get_stair_at(wx - BACK_D[f][0], wy, wz - BACK_D[f][1], &nf, &nt) && nt == top) {
        if (nf == LEFT_F[f]) {
            uint8_t sf = 0u, st = 0u;
            if (!get_stair_at(wx + BACK_D[LEFT_F[f]][0], wy, wz + BACK_D[LEFT_F[f]][1], &sf, &st) || sf != f || st != top) {
                return VF_STAIR_INNER_LEFT;
            }
        } else if (nf == RIGHT_F[f]) {
            uint8_t sf = 0u, st = 0u;
            if (!get_stair_at(wx + BACK_D[RIGHT_F[f]][0], wy, wz + BACK_D[RIGHT_F[f]][1], &sf, &st) || sf != f || st != top) {
                return VF_STAIR_INNER_RIGHT;
            }
        }
    }
    return VF_STAIR_STRAIGHT;
}

/* Exact sub-box world collider: checks full cubes (occ_mask) + 3/20 SHAPE sub-boxes (including y1=24 fences/walls) */
int world_box_collides_shape(float cx, float by, float cz, float hw, float h,
                                    int32_t out_hit[3], float *out_top_y) {
    float x0 = cx - hw, x1 = cx + hw;
    float y0 = by,      y1 = by + h;
    float z0 = cz - hw, z1 = cz + hw;
    int32_t min_x = (int32_t)floorf(x0);
    int32_t max_x = (int32_t)floorf(x1 - 1e-4f);
    int32_t min_y = (int32_t)floorf(y0) - 1; /* -1 catches y1=24 (1.5-block) fences/walls below */
    int32_t max_y = (int32_t)floorf(y1 - 1e-4f);
    int32_t min_z = (int32_t)floorf(z0);
    int32_t max_z = (int32_t)floorf(z1 - 1e-4f);

    int hit = 0;
    float best_top = -1e30f;
    int32_t hx = 0, hy = 0, hz = 0;

    for (int32_t wy = min_y; wy <= max_y; ++wy) {
        for (int32_t wz = min_z; wz <= max_z; ++wz) {
            for (int32_t wx = min_x; wx <= max_x; ++wx) {
                if (is_world_solid_1bit(wx, wy, wz)) {
                    float fy0 = (float)wy, fy1 = (float)wy + 1.0f;
                    if (fy1 > y0 + 1e-4f && fy0 < y1 - 1e-4f) {
                        if (!hit || fy1 > best_top) {
                            best_top = fy1; hx = wx; hy = wy; hz = wz;
                        }
                        hit = 1;
                    }
                } else if (world_has_shape_bit(wx, wy, wz)) {
                    uint16_t cell = get_block_world(wx, wy, wz);
                    uint16_t bid  = VF_CELL_ID(cell);
                    if (bid >= g_block_def_count) continue;
                    uint8_t sk   = g_block_defs[bid].orient_mode;
                    uint8_t meta = VF_CELL_META(cell);
                    uint8_t conn = get_shape_conn4(wx, wy, wz, sk);
                    uint8_t corn = (sk == VF_SHAPE_STAIRS) ? get_stair_corner(wx, wy, wz, meta) : 0u;
                    vf_subbox_t boxes[5];
                    uint32_t nb = vf_shape_get_boxes(sk, meta, conn, corn, 1, boxes);
                    for (uint32_t i = 0u; i < nb; ++i) {
                        float bx0 = (float)wx + (float)boxes[i].x0 * 0.0625f;
                        float bx1 = (float)wx + (float)boxes[i].x1 * 0.0625f;
                        float by0 = (float)wy + (float)boxes[i].y0 * 0.0625f;
                        float by1 = (float)wy + (float)boxes[i].y1 * 0.0625f;
                        float bz0 = (float)wz + (float)boxes[i].z0 * 0.0625f;
                        float bz1 = (float)wz + (float)boxes[i].z1 * 0.0625f;
                        if (bx1 > x0 + 1e-4f && bx0 < x1 - 1e-4f &&
                            by1 > y0 + 1e-4f && by0 < y1 - 1e-4f &&
                            bz1 > z0 + 1e-4f && bz0 < z1 - 1e-4f) {
                            if (!hit || by1 > best_top) {
                                best_top = by1; hx = wx; hy = wy; hz = wz;
                            }
                            hit = 1;
                        }
                    }
                }
            }
        }
    }
    if (hit) {
        if (out_hit) { out_hit[0] = hx; out_hit[1] = hy; out_hit[2] = hz; }
        if (out_top_y) *out_top_y = best_top;
    }
    return hit;
}

static void emit_subbox_faces(const stone_sec_t *sec, int32_t bx0, int32_t by0, int32_t bz0,
                              uint32_t lx, uint32_t ly, uint32_t lz,
                              vf_subbox_t b, uint16_t cell, uint32_t skip_dir_mask,
                              vf_solid_face_t *out, uint32_t *fcnt, uint32_t max_faces)
{
    static const int8_t DN[6][3] = {
        {0,0,1}, {0,0,-1}, {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}
    };
    for (uint32_t dir = 0u; dir < 6u && *fcnt < max_faces; ++dir) {
        if (skip_dir_mask & (1u << dir)) continue;
        uint32_t u0 = 0u, v0 = 0u, du = 0u, dv = 0u, d16 = 0u;
        if (dir == 0u)      { u0 = b.x0; v0 = b.y0; du = b.x1 - b.x0; dv = b.y1 - b.y0; d16 = b.z1; }
        else if (dir == 1u) { u0 = b.x0; v0 = b.y0; du = b.x1 - b.x0; dv = b.y1 - b.y0; d16 = b.z0; }
        else if (dir == 2u) { u0 = b.z0; v0 = b.y0; du = b.z1 - b.z0; dv = b.y1 - b.y0; d16 = b.x1; }
        else if (dir == 3u) { u0 = b.z0; v0 = b.y0; du = b.z1 - b.z0; dv = b.y1 - b.y0; d16 = b.x0; }
        else if (dir == 4u) { u0 = b.x0; v0 = b.z0; du = b.x1 - b.x0; dv = b.z1 - b.z0; d16 = b.y1; }
        else                { u0 = b.x0; v0 = b.z0; du = b.x1 - b.x0; dv = b.z1 - b.z0; d16 = b.y0; }
        if (du == 0u || dv == 0u) continue;
        /* Cull flush boundary faces (depth == 16 on +N or depth == 0 on -N) against solid occ_mask */
        int on_boundary = (((dir & 1u) == 0u) && d16 == 16u) || (((dir & 1u) == 1u) && d16 == 0u);
        if (on_boundary) {
            int nx = (int)lx + DN[dir][0], ny = (int)ly + DN[dir][1], nz = (int)lz + DN[dir][2];
            int occ = ((uint32_t)nx < 16u && (uint32_t)ny < 16u && (uint32_t)nz < 16u)
                ? (int)((sec->occ_mask[((uint32_t)ny << 2u) | ((uint32_t)nz >> 2u)] >> ((((uint32_t)nz & 3u) << 4u) | (uint32_t)nx)) & 1ULL)
                : is_world_solid_1bit(bx0 + nx, by0 + ny, bz0 + nz);
            if (occ) continue;
        }
        out[(*fcnt)++] = vf_pack_shape_face(lx, ly, lz, dir, get_oriented_face_tex(cell, dir), u0, v0, du, dv, d16, 0xFFu);
    }
}

/* Tail pass for 3/20 SHAPE sub-voxels (pbr_tag == 3u) — appended after cubes & fluids for warp coherence */
static uint32_t mesh_section_shapes(const stone_sec_t *sec, vf_solid_face_t *out, uint32_t fcnt, uint32_t max_faces) {
    if (!sec->shape_mask) return fcnt;
    int32_t bx0 = sec->sx * 16, by0 = sec->sy * 16, bz0 = sec->sz * 16;

    for (uint32_t w = 0u; w < 64u && fcnt < max_faces; ++w) {
        uint64_t bits = sec->shape_mask[w];
        if (!bits) continue;
        uint32_t ly = w >> 2u;
        uint32_t z_base = (w & 3u) << 2u;
        while (bits && fcnt < max_faces) {
            uint32_t bit = (uint32_t)__builtin_ctzll(bits);
            bits &= bits - 1ULL;
            uint32_t lx = bit & 15u;
            uint32_t lz = z_base + (bit >> 4u);
            uint16_t cell = sec_read_blk(sec, (ly << 8u) | (lz << 4u) | lx);
            uint16_t bid  = VF_CELL_ID(cell);
            if (bid >= g_block_def_count) continue;
            const vf_block_def_t *def = &g_block_defs[bid];
            if (def->category != VF_CAT_SHAPE && !((def->category == VF_CAT_CONTAINER || def->category == VF_CAT_LIGHT) && (def->flags & VF_BLK_F_CUSTOM_MODEL) != 0u) && !(def->category == VF_CAT_REDSTONE && def->orient_mode == VF_SHAPE_TORCH)) continue;

            uint8_t sk   = def->orient_mode;
            uint8_t meta = VF_CELL_META(cell);
            int32_t wx = bx0 + (int32_t)lx, wy = by0 + (int32_t)ly, wz = bz0 + (int32_t)lz;
            uint8_t conn = get_shape_conn4(wx, wy, wz, sk);
            uint8_t corn = (sk == VF_SHAPE_STAIRS) ? get_stair_corner(wx, wy, wz, meta)
                         : ((sk == VF_SHAPE_CHEST) ? chest_is_lid_promoted(wx, wy, wz) : 0u);

            vf_subbox_t boxes[5];
            uint32_t nb = vf_shape_get_boxes(sk, meta, conn, corn, 0, boxes);

            if (sk == VF_SHAPE_STAIRS) {
                /* Zero-overdraw stair export: omit hidden y=8 seam on base & upper boxes, emit only exposed step deck */
                uint32_t facing = meta & 3u;
                int top = (meta >> 2u) & 1;
                uint32_t seam_dir_base = top ? (1u << 5u) : (1u << 4u);
                uint32_t seam_dir_step = top ? (1u << 4u) : (1u << 5u);
                uint32_t deck_dir      = top ? 5u : 4u;
                emit_subbox_faces(sec, bx0, by0, bz0, lx, ly, lz, boxes[0], cell, seam_dir_base, out, &fcnt, max_faces);
                for (uint32_t i = 1u; i < nb; ++i) {
                    emit_subbox_faces(sec, bx0, by0, bz0, lx, ly, lz, boxes[i], cell, seam_dir_step, out, &fcnt, max_faces);
                }
                /* Emit exposed half/quarters of the y=8 deck */
                vf_subbox_t decks[2];
                uint32_t nd = 0u;
                if (corn == VF_STAIR_STRAIGHT) {
                    decks[nd++] = vf_rot_box_horiz((vf_subbox_t){ 0, 8, 0, 16, 8, 8 }, facing);
                } else if (corn == VF_STAIR_OUTER_LEFT) {
                    decks[nd++] = vf_rot_box_horiz((vf_subbox_t){ 0, 8, 0, 16, 8, 8 }, facing);
                    decks[nd++] = vf_rot_box_horiz((vf_subbox_t){ 8, 8, 8, 16, 8, 16 }, facing);
                } else if (corn == VF_STAIR_OUTER_RIGHT) {
                    decks[nd++] = vf_rot_box_horiz((vf_subbox_t){ 0, 8, 0, 16, 8, 8 }, facing);
                    decks[nd++] = vf_rot_box_horiz((vf_subbox_t){ 0, 8, 8,  8, 8, 16 }, facing);
                } else if (corn == VF_STAIR_INNER_LEFT) {
                    decks[nd++] = vf_rot_box_horiz((vf_subbox_t){ 8, 8, 0, 16, 8, 8 }, facing);
                } else { /* VF_STAIR_INNER_RIGHT */
                    decks[nd++] = vf_rot_box_horiz((vf_subbox_t){ 0, 8, 0,  8, 8, 8 }, facing);
                }
                for (uint32_t i = 0u; i < nd && fcnt < max_faces; ++i) {
                    uint32_t du = (uint32_t)(decks[i].x1 - decks[i].x0);
                    uint32_t dv = (uint32_t)(decks[i].z1 - decks[i].z0);
                    out[fcnt++] = vf_pack_shape_face(lx, ly, lz, deck_dir, def->tex_faces[deck_dir],
                                                     decks[i].x0, decks[i].z0, du, dv, 8u, 0xFFu);
                }
            } else if (sk == VF_SHAPE_CHEST) {
                uint32_t seam_skip = ((conn & VF_CONN_S) ? (1u << 0u) : 0u)
                                   | ((conn & VF_CONN_N) ? (1u << 1u) : 0u)
                                   | ((conn & VF_CONN_E) ? (1u << 2u) : 0u)
                                   | ((conn & VF_CONN_W) ? (1u << 3u) : 0u);
                uint32_t base_skip = seam_skip | ((corn != 0u) ? (1u << 4u) : 0u);
                emit_subbox_faces(sec, bx0, by0, bz0, lx, ly, lz, boxes[0], cell, base_skip, out, &fcnt, max_faces);
                if (corn != 0u && fcnt < max_faces) {
                    /* Open chest base top: dark interior cavity texture (1198 normal, 1199 ender) */
                    uint16_t in_tex = (get_block_cont_type(bid) == VF_CONT_ENDER) ? 1199u : 1198u;
                    vf_subbox_t bb = boxes[0];
                    out[fcnt++] = vf_pack_shape_face(lx, ly, lz, 4u, in_tex,
                                                     bb.x0, bb.z0, (uint32_t)(bb.x1 - bb.x0), (uint32_t)(bb.z1 - bb.z0),
                                                     bb.y1, 0xFFu);
                }
                if (nb > 1u) {
                    /* Emit 3D protruding metallic latch (boxes[1]) using dedicated latch layer 1179/1180 */
                    uint16_t latch_tex = (get_block_cont_type(bid) == VF_CONT_ENDER) ? 1180u : 1179u;
                    vf_subbox_t lb = boxes[1];
                    for (uint32_t dir = 0u; dir < 6u && fcnt < max_faces; ++dir) {
                        if (seam_skip & (1u << dir)) continue;
                        uint32_t u0 = 0u, v0 = 0u, du = 0u, dv = 0u, d16 = 0u;
                        if (dir == 0u)      { u0 = lb.x0; v0 = lb.y0; du = lb.x1 - lb.x0; dv = lb.y1 - lb.y0; d16 = lb.z1; }
                        else if (dir == 1u) { u0 = lb.x0; v0 = lb.y0; du = lb.x1 - lb.x0; dv = lb.y1 - lb.y0; d16 = lb.z0; }
                        else if (dir == 2u) { u0 = lb.z0; v0 = lb.y0; du = lb.z1 - lb.z0; dv = lb.y1 - lb.y0; d16 = lb.x1; }
                        else if (dir == 3u) { u0 = lb.z0; v0 = lb.y0; du = lb.z1 - lb.z0; dv = lb.y1 - lb.y0; d16 = lb.x0; }
                        else if (dir == 4u) { u0 = lb.x0; v0 = lb.z0; du = lb.x1 - lb.x0; dv = lb.z1 - lb.z0; d16 = lb.y1; }
                        else                { u0 = lb.x0; v0 = lb.z0; du = lb.x1 - lb.x0; dv = lb.z1 - lb.z0; d16 = lb.y0; }
                        if (du == 0u || dv == 0u) continue;
                        out[fcnt++] = vf_pack_shape_face(lx, ly, lz, dir, latch_tex, u0, v0, du, dv, d16, 0xFFu);
                    }
                }
            } else {
                if (sk == VF_SHAPE_CAMPFIRE && nb == 5u) {
                    /* Logs (boxes 0..3) use campfire_log_lit; flame core (box 4) uses campfire_fire/soul_campfire_fire */
                    for (uint32_t i = 0u; i < 4u; ++i) {
                        emit_subbox_faces(sec, bx0, by0, bz0, lx, ly, lz, boxes[i], cell, 0u, out, &fcnt, max_faces);
                    }
                    vf_subbox_t fb = boxes[4];
                    uint16_t ftex = def->tex_faces[4];
                    for (uint32_t dir = 0u; dir < 6u && fcnt < max_faces; ++dir) {
                        uint32_t u0, v0, du, dv, d16;
                        if (dir < 2u)      { u0 = fb.x0; v0 = fb.y0; du = fb.x1 - fb.x0; dv = fb.y1 - fb.y0; d16 = (dir == 0u) ? fb.z1 : fb.z0; }
                        else if (dir < 4u) { u0 = fb.z0; v0 = fb.y0; du = fb.z1 - fb.z0; dv = fb.y1 - fb.y0; d16 = (dir == 2u) ? fb.x1 : fb.x0; }
                        else               { u0 = fb.x0; v0 = fb.z0; du = fb.x1 - fb.x0; dv = fb.z1 - fb.z0; d16 = (dir == 4u) ? fb.y1 : fb.y0; }
                        out[fcnt++] = vf_pack_shape_face(lx, ly, lz, dir, ftex, u0, v0, du, dv, d16, 0xFFu);
                    }
                } else {
                    for (uint32_t i = 0u; i < nb; ++i) {
                        emit_subbox_faces(sec, bx0, by0, bz0, lx, ly, lz, boxes[i], cell, 0u, out, &fcnt, max_faces);
                    }
                }
            }
        }
    }
    return fcnt;
}

void mesh_job_kernel(uint32_t worker_id, uint32_t slice_start,
                            uint32_t slice_count, void *user_data) {
    (void)user_data;
    if (!g_worker_mesh_scratch) return;
    uint32_t wid = (worker_id < VF_DAG_MAX_WORKERS) ? worker_id : 0u;
    vf_solid_face_t *scratch = g_worker_mesh_scratch + (size_t)wid * 24576u;

    for (uint32_t i = 0; i < slice_count; ++i) {
        vf_mesh_job_t *job = &g_mesh_jobs[slice_start + i];
        const stone_sec_t *sec = &g_secs[job->slot_idx];
        uint32_t fcnt = 0;

        if (!sec->blk_data) {
            if (sec->sy == -1 && !sec->modified) {
                scratch[fcnt++] = vf_pack_solid_face(
                    0u, 15u, 0u, 4u, g_block_defs[VF_ST_STONE].tex_faces[4],
                    15u, 15u, 0xFFu, 0xFFFu, 15u
                );
            } else if (sec->sy < 0) {
                fcnt = greedy_mesh_mixed(sec, scratch, 24576u);
            }
        } else {
            fcnt = greedy_mesh_mixed(sec, scratch, 24576u);
        }
        if (sec->fluid_lvl) {
            fcnt = mesh_section_fluids(sec, scratch, fcnt, 24576u);
        }
        if (sec->shape_mask) {
            fcnt = mesh_section_shapes(sec, scratch, fcnt, 24576u);
        }

        job->face_count = 0;
        job->faces      = NULL;
        if (fcnt > 0 && g_mesh_arena_ready) {
            vf_solid_face_t *dst = (vf_solid_face_t *)vf_arena_alloc(
                &g_mesh_arena, (size_t)fcnt * sizeof(vf_solid_face_t), 64u);
            if (dst) {
                memcpy(dst, scratch, (size_t)fcnt * sizeof(vf_solid_face_t));
                job->face_count = fcnt;
                job->faces      = dst;
            }
        }
    }
}

void upload_meshed_jobs_gl(uint32_t job_count) {
    if (!vf_vk_is_active()) return;

    for (uint32_t i = 0; i < job_count; ++i) {
        vf_mesh_job_t *job = &g_mesh_jobs[i];
        stone_sec_t *sec = &g_secs[job->slot_idx];
        uint32_t fcnt = job->face_count;

        if (fcnt > 0 && job->faces) {
            if (fcnt <= sec->face_cap) {
                /* reuse GPU slice */
            } else if (g_face_cursor + fcnt <= STATIC_FACE_LIMIT) {
                sec->face_offset = g_face_cursor;
                sec->face_cap    = fcnt;
                g_face_cursor   += fcnt;
            } else {
                fcnt = 0;
            }
            if (fcnt > 0) {
                vf_vk_upload_section_body((uint32_t)job->slot_idx,
                                          sec->sx * 16, sec->sy * 16, sec->sz * 16,
                                          job->faces, sec->face_offset, fcnt, sec->body_id);
            }
        }
        sec->face_count = fcnt;
        sec->dirty_mesh = 0;
        sec->meshed     = 1;
    }
}


