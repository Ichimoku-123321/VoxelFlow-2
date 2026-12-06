#define _POSIX_C_SOURCE 200809L
#include "vf_stone_world.h"
#include "vf_phys_pool.h"
#include "vf_task_dag.h"
#include "vf_world_render.h"
#include "vf_gl46.h"
#include "vf_render.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STONE_MAX_SECTIONS 16384u
#define STONE_HASH_CAP     32768u
#define STONE_SAVE_MAGIC_V1 0x56465331u /* 'VFS1' */
#define STONE_SAVE_MAGIC    0x56465332u /* 'VFS2' */

#define STATIC_FACE_LIMIT  VF_WORLD_MAX_FACES

typedef struct stone_sec {
    uint64_t  key;
    int32_t   sx, sy, sz;
    uint64_t  occ_mask[64]; /* 512B 1-bit occupancy grid: [y*4 + (z>>2)] bit ((z&3)*16 + x) */
    uint16_t  palette[256];
    uint16_t  pal_len;
    uint8_t   bits_per_blk; /* 0 = pure, 2 = 1KB, 4 = 2KB, 8 = 4KB, 16 = 8KB */
    void     *blk_data;
    uint32_t  face_offset;
    uint32_t  face_count;
    uint32_t  face_cap;
    uint16_t *light_data;   /* 8 KB R4G4B4+Sky4 (allocated only for modified sections) */
    uint8_t   modified;
    uint8_t   dirty_light;
    uint8_t   dirty_mesh;
    uint8_t   meshed;
} stone_sec_t;

static stone_sec_t            *g_secs = NULL;
static int32_t                *g_hash = NULL;
static vf_draw_indirect_cmd_t *g_cmds = NULL;
static uint32_t                g_sec_cnt = 0;
static uint32_t                g_face_cursor = 0;
static uint16_t                g_tex[VF_ST_COUNT] = { 0, 1, 2, 0 };
static int                     g_inited = 0;
static int                     g_dirty_disk = 0;
static int                     g_occ_dirty = 1;
static char                    g_save_path[512] = "voxelflow_stone_world.bin";

/* Universal AoSoA<8> AVX1 Physics Pool (body 0 = player) */
static vf_phys_world_t g_phys;
static vf_dag_scheduler_t *g_dag = NULL;

/* Sparse HP table ONLY for damaged world blocks (0 bytes for intact blocks) */
#define SP_DMG_CAP 4096u
typedef struct dmg_slot {
    uint64_t key;
    int32_t  wx, wy, wz;
    float    hp;
    float    max_hp;
    float    cool_timer; /* 20s without damage -> cools down & restores full HP */
    uint8_t  used;
} dmg_slot_t;
static dmg_slot_t g_dmg_hp[SP_DMG_CAP];
static int32_t    g_destroy_tex[10] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };

void vf_stone_set_destroy_stages(const int32_t stages10[10]) {
    if (!stages10) return;
    for (int i = 0; i < 10; ++i) g_destroy_tex[i] = stages10[i];
}

static uint64_t pack_blk_key(int32_t x, int32_t y, int32_t z) {
    uint64_t ux = (uint64_t)(x & 0x1FFFFF);
    uint64_t uy = (uint64_t)(y & 0x3FF);
    uint64_t uz = (uint64_t)(z & 0x1FFFFF);
    return (ux << 31) | (uy << 21) | uz | (1ULL << 63);
}
static float g_accum = 0.0f;
static int   g_prev_jump_tick = 0;
static uint32_t g_space_tap_ticks = 0u;
static uint64_t g_world_tick = 0ULL;
static float g_time_u = 0.08f;      /* [0,1): 0=sunrise, 1/3=noon(20m), 2/3=sunset(40m), 5/6=midnight(50m) */
static float g_time_scale = 1.0f;   /* 1.0 = real 40m day + 20m night (3600s cycle) */
static double g_moon_sec = 2100.0;  /* Decoupled moon orbit timer (3780s period) */
static float g_sky_clear[3] = { 0.35f, 0.56f, 0.85f };
static float g_blur_amount = 0.0f;
static int   g_selected = 0; /* active hotbar slot 0..8 */
static vf_inv_slot_t g_inv[36];
static vf_inv_slot_t g_inv_cursor = { 0, 0, 0 };
static int   g_hit_valid = 0;
static int32_t g_hit_x = 0, g_hit_y = 0, g_hit_z = 0;
static int32_t g_hit_nx = 0, g_hit_ny = 0, g_hit_nz = 0;
static float g_last_yaw = 0.0f, g_last_pitch = 0.0f;

static uint64_t pack_key(int32_t sx, int32_t sy, int32_t sz) {
    uint64_t ux = (uint64_t)(sx & 0x1FFFFF);
    uint64_t uy = (uint64_t)(sy & 0x3FF);
    uint64_t uz = (uint64_t)(sz & 0x1FFFFF);
    return (ux << 31) | (uy << 21) | uz | (1ULL << 63);
}

static uint32_t hash_u64(uint64_t k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    return (uint32_t)(k & (STONE_HASH_CAP - 1u));
}

static int32_t find_slot(int32_t sx, int32_t sy, int32_t sz) {
    uint64_t key = pack_key(sx, sy, sz);
    uint32_t idx = hash_u64(key);
    for (uint32_t p = 0; p < STONE_HASH_CAP; ++p) {
        int32_t s = g_hash[idx];
        if (s < 0) return -1;
        if (g_secs[s].key == key) return s;
        idx = (idx + 1u) & (STONE_HASH_CAP - 1u);
    }
    return -1;
}

static void init_untouched_occ(stone_sec_t *sec) {
    uint64_t val = (sec->sy < 0) ? ~0ULL : 0ULL;
    for (int i = 0; i < 64; ++i) sec->occ_mask[i] = val;
}

static int32_t get_or_alloc_slot(int32_t sx, int32_t sy, int32_t sz) {
    int32_t s = find_slot(sx, sy, sz);
    if (s >= 0) return s;
    if (g_sec_cnt >= STONE_MAX_SECTIONS) return -1;
    s = (int32_t)(g_sec_cnt++);
    uint64_t key = pack_key(sx, sy, sz);
    uint32_t idx = hash_u64(key);
    while (g_hash[idx] >= 0) idx = (idx + 1u) & (STONE_HASH_CAP - 1u);
    g_hash[idx] = s;
    memset(&g_secs[s], 0, sizeof(stone_sec_t));
    g_secs[s].key = key;
    g_secs[s].sx  = sx;
    g_secs[s].sy  = sy;
    g_secs[s].sz  = sz;
    init_untouched_occ(&g_secs[s]);
    return s;
}

/* --- 2-bit / 4-bit / 16-bit Palette Block Storage --- */
static uint16_t sec_read_blk(const stone_sec_t *sec, uint32_t idx) {
    if (sec->bits_per_blk == 0 || !sec->blk_data) {
        return (sec->sy < 0) ? (uint16_t)VF_ST_STONE : (uint16_t)VF_ST_AIR;
    }
    if (sec->bits_per_blk == 2) {
        const uint32_t *w = (const uint32_t *)sec->blk_data;
        uint32_t pal_id = (w[idx >> 4u] >> ((idx & 15u) << 1u)) & 3u;
        return sec->palette[pal_id];
    }
    if (sec->bits_per_blk == 4) {
        const uint32_t *w = (const uint32_t *)sec->blk_data;
        uint32_t pal_id = (w[idx >> 3u] >> ((idx & 7u) << 2u)) & 15u;
        return sec->palette[pal_id];
    }
    if (sec->bits_per_blk == 8) {
        uint8_t pal_id = ((const uint8_t *)sec->blk_data)[idx];
        return sec->palette[pal_id];
    }
    return ((const uint16_t *)sec->blk_data)[idx];
}

static void sec_write_raw_idx(stone_sec_t *sec, uint32_t idx, uint32_t pal_id) {
    if (sec->bits_per_blk == 2) {
        uint32_t *w = (uint32_t *)sec->blk_data;
        uint32_t sh = (idx & 15u) << 1u;
        w[idx >> 4u] = (w[idx >> 4u] & ~(3u << sh)) | ((pal_id & 3u) << sh);
    } else if (sec->bits_per_blk == 4) {
        uint32_t *w = (uint32_t *)sec->blk_data;
        uint32_t sh = (idx & 7u) << 2u;
        w[idx >> 3u] = (w[idx >> 3u] & ~(15u << sh)) | ((pal_id & 15u) << sh);
    } else if (sec->bits_per_blk == 8) {
        ((uint8_t *)sec->blk_data)[idx] = (uint8_t)pal_id;
    } else if (sec->bits_per_blk == 16) {
        ((uint16_t *)sec->blk_data)[idx] = (uint16_t)pal_id;
    }
}

static void sec_upgrade_storage(stone_sec_t *sec, uint8_t new_bits) {
    uint16_t tmp[4096];
    for (uint32_t i = 0; i < 4096u; ++i) tmp[i] = sec_read_blk(sec, i);
    free(sec->blk_data);

    sec->bits_per_blk = new_bits;
    if (new_bits == 2) {
        sec->blk_data = calloc(256u, sizeof(uint32_t)); /* 1 KB */
    } else if (new_bits == 4) {
        sec->blk_data = calloc(512u, sizeof(uint32_t)); /* 2 KB */
    } else if (new_bits == 8) {
        sec->blk_data = calloc(4096u, sizeof(uint8_t));  /* 4 KB */
    } else {
        sec->blk_data = calloc(4096u, sizeof(uint16_t)); /* 8 KB */
    }

    for (uint32_t i = 0; i < 4096u; ++i) {
        uint16_t blk = tmp[i];
        if (new_bits == 16) {
            sec_write_raw_idx(sec, i, blk);
        } else {
            uint32_t pid = 0;
            for (uint32_t p = 0; p < sec->pal_len; ++p) {
                if (sec->palette[p] == blk) { pid = p; break; }
            }
            sec_write_raw_idx(sec, i, pid);
        }
    }
}

static void sec_write_blk(stone_sec_t *sec, uint32_t x, uint32_t y, uint32_t z, uint16_t blk) {
    uint32_t idx = (y << 8u) | (z << 4u) | x;
    if (sec->bits_per_blk == 0) {
        sec->palette[0] = (sec->sy < 0) ? (uint16_t)VF_ST_STONE : (uint16_t)VF_ST_AIR;
        sec->pal_len = 1;
        sec_upgrade_storage(sec, 2); /* Start compact at 2 bits/block (1 KB) */
    }

    /* Update 512-byte 1-bit world occupancy mask */
    uint32_t occ_word = (y << 2u) | (z >> 2u);
    uint32_t occ_bit  = ((z & 3u) << 4u) | x;
    if (blk != VF_ST_AIR) sec->occ_mask[occ_word] |= (1ULL << occ_bit);
    else                  sec->occ_mask[occ_word] &= ~(1ULL << occ_bit);

    if (sec->bits_per_blk == 16) {
        sec_write_raw_idx(sec, idx, blk);
        return;
    }

    uint32_t pid = UINT32_MAX;
    for (uint32_t p = 0; p < sec->pal_len; ++p) {
        if (sec->palette[p] == blk) { pid = p; break; }
    }
    if (pid == UINT32_MAX) {
        if (sec->pal_len < 4 && sec->bits_per_blk == 2) {
            pid = sec->pal_len++;
            sec->palette[pid] = blk;
        } else if (sec->pal_len < 16) {
            pid = sec->pal_len++;
            sec->palette[pid] = blk;
            if (sec->bits_per_blk < 4) sec_upgrade_storage(sec, 4);
        } else if (sec->pal_len < 256) {
            pid = sec->pal_len++;
            sec->palette[pid] = blk;
            if (sec->bits_per_blk < 8) sec_upgrade_storage(sec, 8);
        } else {
            sec_upgrade_storage(sec, 16);
            sec_write_raw_idx(sec, idx, blk);
            return;
        }
    }
    sec_write_raw_idx(sec, idx, pid);
}

/* 1-bit O(1) world solidity query for Swept AABB physics */
static int is_world_solid_1bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = find_slot(sx, sy, sz);
    if (s >= 0) {
        uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
        uint64_t w = g_secs[s].occ_mask[(y << 2u) | (z >> 2u)];
        return (int)((w >> (((z & 3u) << 4u) | x)) & 1ULL);
    }
    return (wy < 0) ? 1 : 0;
}

static uint16_t get_block_world(int32_t wx, int32_t wy, int32_t wz) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = find_slot(sx, sy, sz);
    if (s >= 0 && g_secs[s].blk_data) {
        uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
        return sec_read_blk(&g_secs[s], (y << 8u) | (z << 4u) | x);
    }
    return (wy < 0) ? (uint16_t)VF_ST_STONE : (uint16_t)VF_ST_AIR;
}

static uint16_t get_light_world(int32_t wx, int32_t wy, int32_t wz) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = find_slot(sx, sy, sz);
    if (s >= 0 && g_secs[s].light_data) {
        uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
        return g_secs[s].light_data[(y << 8u) | (z << 4u) | x];
    }
    return (wy >= 0) ? 0xF000u : 0x0000u;
}

static void solve_section_light_cross(int32_t slot_idx) {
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
            uint16_t mask[16];
            memset(mask, 0, sizeof(mask));

            for (int v = 0; v < 16; ++v) {
                for (int u = 0; u < 16; ++u) {
                    int x = 0, y = 0, z = 0;
                    if (dir < 2u)      { x = u; y = v; z = slice; } /* +Z/-Z: u=X, v=Y */
                    else if (dir < 4u) { z = u; y = v; x = slice; } /* +X/-X: u=Z, v=Y */
                    else               { x = u; z = v; y = slice; } /* +Y/-Y: u=X, v=Z */

                    uint16_t blk = sec_read_blk(sec, ((uint32_t)y << 8u) | ((uint32_t)z << 4u) | (uint32_t)x);
                    if (blk == VF_ST_AIR) continue;

                    int nx = x + DN[dir][0], ny = y + DN[dir][1], nz = z + DN[dir][2];
                    int occ = ((uint32_t)nx < 16u && (uint32_t)ny < 16u && (uint32_t)nz < 16u)
                        ? (int)((sec->occ_mask[((uint32_t)ny << 2u) | ((uint32_t)nz >> 2u)] >> (((uint32_t)nz & 3u) << 4u | (uint32_t)nx)) & 1ULL)
                        : is_world_solid_1bit(bx0 + nx, by0 + ny, bz0 + nz);
                    if (!occ) {
                        mask[v] |= (uint16_t)(1u << (uint32_t)u);
                        tex_grid[v][u] = g_tex[(blk < VF_ST_COUNT) ? blk : VF_ST_STONE];
                    }
                }
            }

            /* Greedy 2D merge using __builtin_ctz over row bitmasks */
            for (int v = 0; v < 16; ++v) {
                while (mask[v]) {
                    int u = __builtin_ctz((unsigned int)mask[v]);
                    uint16_t t = tex_grid[v][u];

                    int w = 1;
                    while (u + w < 16 && ((mask[v] >> (u + w)) & 1) && tex_grid[v][u + w] == t) {
                        w++;
                    }
                    uint16_t row_bits = (uint16_t)(((1u << w) - 1u) << u);

                    int h = 1;
                    while (v + h < 16) {
                        if ((mask[v + h] & row_bits) != row_bits) break;
                        int ok = 1;
                        for (int k = 0; k < w; ++k) {
                            if (tex_grid[v + h][u + k] != t) { ok = 0; break; }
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
                            0xFFFu, 15u
                        );
                    }
                }
            }
        }
    }
    return fcnt;
}

static void mesh_section(int32_t slot_idx) {
    stone_sec_t *sec = &g_secs[slot_idx];
    vf_gl_state_t *gl = vf_world_get_gl_state();
    if (!gl || !gl->initialized) return;

    static _Alignas(64) vf_solid_face_t faces[24576];
    uint32_t fcnt = 0;

    if (!sec->blk_data) {
        if (sec->sy == -1 && !sec->modified) {
            faces[fcnt++] = vf_pack_solid_face(
                0u, 15u, 0u, 4u, g_tex[VF_ST_STONE],
                15u, 15u, 0xFFu, 0xFFFu, 15u
            );
        } else if (sec->sy < 0) {
            fcnt = greedy_mesh_mixed(sec, faces, 24576u);
        }
    } else {
        fcnt = greedy_mesh_mixed(sec, faces, 24576u);
    }

    if (fcnt > 0) {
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
            vf_gl_upload_section(gl, (uint32_t)slot_idx, sec->sx * 16, sec->sy * 16, sec->sz * 16,
                                 faces, sec->face_offset, fcnt);
        }
    }
    sec->face_count = fcnt;
    sec->dirty_mesh = 0;
    sec->meshed     = 1;
}

static void mark_dirty_neighbor(int32_t sx, int32_t sy, int32_t sz) {
    int32_t s = get_or_alloc_slot(sx, sy, sz);
    if (s >= 0) {
        g_secs[s].modified    = 1;
        g_secs[s].dirty_light = 1;
        g_secs[s].dirty_mesh  = 1;
    }
}

static void set_block_world(int32_t wx, int32_t wy, int32_t wz, uint16_t blk) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = get_or_alloc_slot(sx, sy, sz);
    if (s < 0) return;

    uint32_t lx = (uint32_t)(wx & 15), ly = (uint32_t)(wy & 15), lz = (uint32_t)(wz & 15);
    sec_write_blk(&g_secs[s], lx, ly, lz, blk);
    if (blk == VF_ST_AIR) {
        uint64_t bkey = pack_blk_key(wx, wy, wz);
        uint32_t didx = hash_u64(bkey) & (SP_DMG_CAP - 1u);
        for (uint32_t p = 0; p < 32u; ++p) {
            uint32_t dslot = (didx + p) & (SP_DMG_CAP - 1u);
            if (g_dmg_hp[dslot].used && g_dmg_hp[dslot].key == bkey) {
                g_dmg_hp[dslot].used = 0;
                break;
            }
        }
    }
    g_secs[s].modified    = 1;
    g_secs[s].dirty_light = 1;
    g_secs[s].dirty_mesh  = 1;
    g_dirty_disk = 1;
    g_occ_dirty = 1;

    if (lx == 0)  mark_dirty_neighbor(sx - 1, sy, sz);
    if (lx == 15) mark_dirty_neighbor(sx + 1, sy, sz);
    if (ly == 0)  mark_dirty_neighbor(sx, sy - 1, sz);
    if (ly == 15) mark_dirty_neighbor(sx, sy + 1, sz);
    if (lz == 0)  mark_dirty_neighbor(sx, sy, sz - 1);
    if (lz == 15) mark_dirty_neighbor(sx, sy, sz + 1);
}

static float get_world_friction(int32_t wx, int32_t wy, int32_t wz) {
    uint16_t blk = get_block_world(wx, wy, wz);
    if (blk == VF_ST_DIRT)   return 0.85f;
    if (blk == VF_ST_COBBLE) return 0.68f;
    if (blk == VF_ST_STONE)  return 0.60f;
    return 0.65f;
}

static float get_block_max_hp(uint16_t blk) {
    /* Minecraft hardness (0.5 / 1.5 / 2.0) * 60 TPS ticks (equiv. hardness * 20 * 3) */
    if (blk == VF_ST_DIRT)   return 30.0f;
    if (blk == VF_ST_STONE)  return 90.0f;
    if (blk == VF_ST_COBBLE) return 120.0f;
    return 60.0f;
}

static void on_world_impact(int32_t wx, int32_t wy, int32_t wz, float kinetic_energy) {
    uint16_t blk = get_block_world(wx, wy, wz);
    if (blk == VF_ST_AIR) return;
    float dmg = (kinetic_energy - 25.0f) * 0.15f;
    if (dmg <= 0.0f) return;

    uint64_t key = pack_blk_key(wx, wy, wz);
    uint32_t idx = hash_u64(key) & (SP_DMG_CAP - 1u);
    int32_t free_idx = -1;
    for (uint32_t p = 0; p < 32u; ++p) {
        uint32_t slot = (idx + p) & (SP_DMG_CAP - 1u);
        if (g_dmg_hp[slot].used && g_dmg_hp[slot].key == key) {
            g_dmg_hp[slot].hp -= dmg;
            g_dmg_hp[slot].cool_timer = 20.0f;
            if (g_dmg_hp[slot].hp <= 0.0f) {
                g_dmg_hp[slot].used = 0;
                set_block_world(wx, wy, wz, VF_ST_AIR);
            }
            return;
        }
        if (!g_dmg_hp[slot].used && free_idx < 0) free_idx = (int32_t)slot;
    }
    float mhp = get_block_max_hp(blk);
    float hp  = mhp - dmg;
    if (hp <= 0.0f) {
        set_block_world(wx, wy, wz, VF_ST_AIR);
    } else if (free_idx >= 0) {
        g_dmg_hp[free_idx].key        = key;
        g_dmg_hp[free_idx].wx         = wx;
        g_dmg_hp[free_idx].wy         = wy;
        g_dmg_hp[free_idx].wz         = wz;
        g_dmg_hp[free_idx].hp         = hp;
        g_dmg_hp[free_idx].max_hp     = mhp;
        g_dmg_hp[free_idx].cool_timer = 20.0f;
        g_dmg_hp[free_idx].used       = 1;
    }
}

static void on_body_bake(uint32_t body_id, uint8_t kind, uint16_t tex_layer,
                         float px, float py, float pz, float rot_y) {
    (void)body_id; (void)kind; (void)rot_y;
    int32_t wx = (int32_t)floorf(px);
    int32_t wy = (int32_t)floorf(py + 0.1f);
    int32_t wz = (int32_t)floorf(pz);
    uint16_t blk = VF_ST_STONE;
    if (tex_layer == g_tex[VF_ST_DIRT])   blk = VF_ST_DIRT;
    if (tex_layer == g_tex[VF_ST_COBBLE]) blk = VF_ST_COBBLE;
    if (get_block_world(wx, wy, wz) == VF_ST_AIR) {
        set_block_world(wx, wy, wz, blk);
    }
}

/* SSD-friendly RLE save: writes ONLY modified 16x16x16 sections */
void vf_stone_save(void) {
    if (!g_inited || !g_dirty_disk) return;
    char tmp_path[528];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", g_save_path);
    FILE *f = fopen(tmp_path, "wb");
    if (!f) return;

    uint32_t mod_cnt = 0;
    for (uint32_t i = 0; i < g_sec_cnt; ++i) {
        if (g_secs[i].modified && g_secs[i].blk_data) mod_cnt++;
    }

    uint32_t hdr[2] = { STONE_SAVE_MAGIC, mod_cnt };
    fwrite(hdr, sizeof(uint32_t), 2, f);
    fwrite(&g_phys.tiles[0].px[0], sizeof(float), 1, f);
    fwrite(&g_phys.tiles[0].py[0], sizeof(float), 1, f);
    fwrite(&g_phys.tiles[0].pz[0], sizeof(float), 1, f);
    int32_t sel32 = (int32_t)g_selected;
    fwrite(&sel32, sizeof(int32_t), 1, f);
    fwrite(g_inv, sizeof(g_inv), 1, f);

    uint16_t rle[8192];
    for (uint32_t i = 0; i < g_sec_cnt; ++i) {
        if (!g_secs[i].modified || !g_secs[i].blk_data) continue;
        int32_t coords[3] = { g_secs[i].sx, g_secs[i].sy, g_secs[i].sz };
        fwrite(coords, sizeof(int32_t), 3, f);

        uint32_t rle_pairs = 0, pos = 0;
        while (pos < 4096u) {
            uint16_t val = sec_read_blk(&g_secs[i], pos);
            uint16_t run = 1;
            while (pos + run < 4096u && sec_read_blk(&g_secs[i], pos + run) == val && run < 4096u) run++;
            rle[rle_pairs * 2u + 0u] = run;
            rle[rle_pairs * 2u + 1u] = val;
            rle_pairs++;
            pos += run;
        }
        fwrite(&rle_pairs, sizeof(uint32_t), 1, f);
        fwrite(rle, sizeof(uint16_t), rle_pairs * 2u, f);
    }

    fclose(f);
    rename(tmp_path, g_save_path);
    g_dirty_disk = 0;
    printf("[VoxelFlow][Save] Saved %u modified sections (RLE) -> %s\n", mod_cnt, g_save_path);
    fflush(stdout);
}

static void load_world_file(void) {
    FILE *f = fopen(g_save_path, "rb");
    if (!f) return;
    uint32_t hdr[2] = { 0, 0 };
    if (fread(hdr, sizeof(uint32_t), 2, f) != 2 || (hdr[0] != STONE_SAVE_MAGIC && hdr[0] != STONE_SAVE_MAGIC_V1)) {
        fclose(f);
        return;
    }
    float px = 0, py = 2, pz = 0;
    if (fread(&px, sizeof(float), 1, f) == 1 &&
        fread(&py, sizeof(float), 1, f) == 1 &&
        fread(&pz, sizeof(float), 1, f) == 1) {
        g_phys.tiles[0].px[0] = px;
        g_phys.tiles[0].py[0] = py;
        g_phys.tiles[0].pz[0] = pz;
    }
    if (hdr[0] == STONE_SAVE_MAGIC) {
        int32_t sel32 = 0;
        if (fread(&sel32, sizeof(int32_t), 1, f) == 1 && sel32 >= 0 && sel32 < 9) g_selected = sel32;
        if (fread(g_inv, sizeof(g_inv), 1, f) != 1) { /* keep defaults on short read */ }
    }

    uint16_t rle[8192];
    uint32_t mod_cnt = hdr[1];
    for (uint32_t i = 0; i < mod_cnt; ++i) {
        int32_t coords[3];
        uint32_t rle_pairs = 0;
        if (fread(coords, sizeof(int32_t), 3, f) != 3) break;
        if (fread(&rle_pairs, sizeof(uint32_t), 1, f) != 1 || rle_pairs > 4096u) break;
        if (fread(rle, sizeof(uint16_t), rle_pairs * 2u, f) != rle_pairs * 2u) break;

        int32_t s = get_or_alloc_slot(coords[0], coords[1], coords[2]);
        if (s < 0) continue;
        uint32_t pos = 0;
        for (uint32_t p = 0; p < rle_pairs && pos < 4096u; ++p) {
            uint16_t run = rle[p * 2u + 0u];
            uint16_t val = rle[p * 2u + 1u];
            for (uint16_t k = 0; k < run && pos < 4096u; ++k) {
                uint32_t x = pos & 15u, z = (pos >> 4u) & 15u, y = (pos >> 8u) & 15u;
                sec_write_blk(&g_secs[s], x, y, z, val);
                pos++;
            }
        }
        g_secs[s].modified   = 1;
        g_secs[s].dirty_mesh = 1;
    }
    fclose(f);
}

static void upload_procedural_block(uint32_t layer, uint8_t r0, uint8_t g0, uint8_t b0, int var) {
    uint8_t rgba[16 * 16 * 4];
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + layer * 1442695041u;
            h = (h ^ (h >> 13)) * 1274126177u;
            int d = (int)((h >> 16) % (uint32_t)(var * 2 + 1)) - var;
            int r = (int)r0 + d, g = (int)g0 + d, b = (int)b0 + d;
            if (layer == 2 && ((y % 4 == 0) || ((x + (y / 4) * 3) % 6 == 0))) { r -= 26; g -= 26; b -= 26; }
            int i = (y * 16 + x) * 4;
            rgba[i + 0] = (uint8_t)(r < 0 ? 0 : (r > 255 ? 255 : r));
            rgba[i + 1] = (uint8_t)(g < 0 ? 0 : (g > 255 ? 255 : g));
            rgba[i + 2] = (uint8_t)(b < 0 ? 0 : (b > 255 ? 255 : b));
            rgba[i + 3] = 255;
        }
    }
    vf_world_gl_upload_sprite_bc1(layer, rgba, 16u, 16u);
}

void vf_stone_init(uint16_t dirt_tex, uint16_t cobble_tex, uint16_t stone_tex, const char *save_path) {
    if (save_path && save_path[0]) {
        snprintf(g_save_path, sizeof(g_save_path), "%s", save_path);
    }
    vf_gl_state_t *gl = vf_world_get_gl_state();
    if (!gl || !gl->initialized) {
        if (vf_world_gl_init(16u, 16u) == 0) {
            upload_procedural_block(0u, 128, 128, 132, 16);
            upload_procedural_block(1u, 134, 96, 67, 16);
            upload_procedural_block(2u, 114, 114, 118, 22);
            g_tex[VF_ST_STONE]  = 0;
            g_tex[VF_ST_DIRT]   = 1;
            g_tex[VF_ST_COBBLE] = 2;
        }
    } else {
        g_tex[VF_ST_DIRT]   = dirt_tex;
        g_tex[VF_ST_COBBLE] = cobble_tex;
        g_tex[VF_ST_STONE]  = stone_tex;
    }

    if (g_inited) return;
    g_secs = (stone_sec_t *)calloc(STONE_MAX_SECTIONS, sizeof(stone_sec_t));
    g_hash = (int32_t *)malloc(STONE_HASH_CAP * sizeof(int32_t));
    g_cmds = (vf_draw_indirect_cmd_t *)malloc(STONE_MAX_SECTIONS * sizeof(vf_draw_indirect_cmd_t));
    for (uint32_t i = 0; i < STONE_HASH_CAP; ++i) g_hash[i] = -1;
    g_sec_cnt = 0;
    g_face_cursor = 0;
    g_accum = 0.0f;

    memset(g_dmg_hp, 0, sizeof(g_dmg_hp));
    if (!g_dag) g_dag = vf_dag_create(0u);
    vf_phys_init(&g_phys);
    /* Body 0 = Player (walk mode with gravity by default, V toggles fly) */
    vf_phys_spawn(&g_phys, VF_BODY_PLAYER, 0u,
                  0.5f, 2.0f, 0.5f, 0.0f, 0.0f, 0.0f,
                  0.28f, 1.80f, 70.0f, 0.22f, 100.0f, VF_PHYS_FLAG_GRAVITY);

    memset(g_inv, 0, sizeof(g_inv));
    g_inv[0] = (vf_inv_slot_t){ VF_ST_DIRT,   64, 0 };
    g_inv[1] = (vf_inv_slot_t){ VF_ST_COBBLE, 64, 0 };
    g_inv[2] = (vf_inv_slot_t){ VF_ST_STONE,  64, 0 };
    g_inv_cursor = (vf_inv_slot_t){ 0, 0, 0 };
    g_inited = 1;
    load_world_file();
}

static void get_cam_eye_interp(float out[3], float alpha) {
    const vf_phys_tile8_t *t = &g_phys.tiles[0];
    float px = t->prev_px[0] + (t->px[0] - t->prev_px[0]) * alpha;
    float py = t->prev_py[0] + (t->py[0] - t->prev_py[0]) * alpha;
    float pz = t->prev_pz[0] + (t->pz[0] - t->prev_pz[0]) * alpha;
    float def = t->deform[0];
    float eye_y = py + 1.62f * (1.0f + def);

    /* Camera hitbox clamp (0.22m margin from solid walls/ceiling) */
    int32_t bx = (int32_t)floorf(px), by = (int32_t)floorf(eye_y), bz = (int32_t)floorf(pz);
    if (is_world_solid_1bit(bx, by, bz)) {
        eye_y = py + 1.40f;
    }
    out[0] = px; out[1] = eye_y; out[2] = pz;
}

static void get_cam_eye(float out[3]) {
    get_cam_eye_interp(out, 1.0f);
}

static void update_raycast(float yaw_deg, float pitch_deg) {
    float cam[3];
    get_cam_eye(cam);
    float yr = yaw_deg * 0.0174532925f, pr = pitch_deg * 0.0174532925f;
    float cp = cosf(pr);
    float dx = -sinf(yr) * cp, dy = -sinf(pr), dz = cosf(yr) * cp;

    g_hit_valid = 0;
    int32_t prev_x = (int32_t)floorf(cam[0]), prev_y = (int32_t)floorf(cam[1]), prev_z = (int32_t)floorf(cam[2]);
    for (int step = 1; step <= 160; ++step) {
        float t = (float)step * 0.05f;
        int32_t bx = (int32_t)floorf(cam[0] + dx * t);
        int32_t by = (int32_t)floorf(cam[1] + dy * t);
        int32_t bz = (int32_t)floorf(cam[2] + dz * t);
        if (bx == prev_x && by == prev_y && bz == prev_z) continue;
        if (is_world_solid_1bit(bx, by, bz)) {
            g_hit_valid = 1;
            g_hit_x = bx; g_hit_y = by; g_hit_z = bz;
            g_hit_nx = prev_x - bx; g_hit_ny = prev_y - by; g_hit_nz = prev_z - bz;
            return;
        }
        prev_x = bx; prev_y = by; prev_z = bz;
    }
}


static void inv_add_item(uint16_t item_id, uint8_t amount) {
    if (item_id == VF_ST_AIR || amount == 0) return;
    for (int i = 0; i < 36 && amount > 0; ++i) {
        if (g_inv[i].item_id == item_id && g_inv[i].count < 64) {
            uint8_t space = (uint8_t)(64 - g_inv[i].count);
            uint8_t add = (amount < space) ? amount : space;
            g_inv[i].count += add;
            amount -= add;
        }
    }
    for (int i = 0; i < 36 && amount > 0; ++i) {
        if (g_inv[i].item_id == VF_ST_AIR || g_inv[i].count == 0) {
            uint8_t add = (amount < 64) ? amount : 64;
            g_inv[i].item_id = item_id;
            g_inv[i].count   = add;
            amount -= add;
        }
    }
}

void vf_stone_inv_get_all(vf_inv_slot_t out36[36], vf_inv_slot_t *out_cursor) {
    if (out36) memcpy(out36, g_inv, sizeof(g_inv));
    if (out_cursor) *out_cursor = g_inv_cursor;
}


static void drop_items_world(uint16_t item_id, uint8_t count) {
    if (item_id == VF_ST_AIR || item_id >= VF_ST_COUNT || count == 0) return;
    float cam[3];
    get_cam_eye(cam);
    float yr = g_last_yaw * 0.0174532925f, pr = g_last_pitch * 0.0174532925f;
    float cp = cosf(pr);
    float dx = -sinf(yr) * cp, dy = -sinf(pr), dz = cosf(yr) * cp;
    uint16_t tex = g_tex[item_id];
    for (uint8_t k = 0; k < count; ++k) {
        float jx = ((float)((k * 73u) & 31u) / 31.0f - 0.5f) * 0.6f;
        float jz = ((float)((k * 137u) & 31u) / 31.0f - 0.5f) * 0.6f;
        uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex,
                                        cam[0] + dx * 0.7f, cam[1] - 0.2f + dy * 0.7f, cam[2] + dz * 0.7f,
                                        dx * 12.0f + jx, dy * 12.0f + 2.2f, dz * 12.0f + jz,
                                        0.22f, 0.44f, 5.0f, 0.45f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
        if (bid != UINT32_MAX) {
            g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.50f;
        }
    }
}

void vf_stone_inv_handle_input(int hovered_slot, int inside_panel,
                               int lmb_down, int rmb_down,
                               int shift_down, int ctrl_down,
                               int q_edge, int key_1to9, float dt)
{
    static int prev_lmb = 0, prev_rmb = 0;
    static int drag_mode = 0; /* 0 = none, 1 = LMB distribute, 2 = RMB paint 1 */
    static uint8_t drag_visited[36];
    static int drag_slots[36];
    static int drag_cnt = 0;
    static vf_inv_slot_t drag_start_cur = {0,0,0};
    static uint8_t drag_orig_cnt[36];
    static float dbl_timer = 1.0f;
    static int dbl_last_slot = -1;

    dbl_timer += dt;
    int lmb_click = (lmb_down && !prev_lmb);
    int rmb_click = (rmb_down && !prev_rmb);
    prev_lmb = lmb_down;
    prev_rmb = rmb_down;

    /* 1. Click outside inventory drops held cursor stack */
    if (!inside_panel && (lmb_click || rmb_click) && g_inv_cursor.count > 0) {
        if (lmb_click) {
            drop_items_world(g_inv_cursor.item_id, g_inv_cursor.count);
            g_inv_cursor = (vf_inv_slot_t){0,0,0};
        } else {
            drop_items_world(g_inv_cursor.item_id, 1);
            g_inv_cursor.count--;
            if (g_inv_cursor.count == 0) g_inv_cursor.item_id = 0;
        }
        g_dirty_disk = 1;
        return;
    }

    /* 2. Keys 1..9 over hovered slot -> swap with hotbar[key_1to9] */
    if (key_1to9 >= 0 && key_1to9 < 9 && hovered_slot >= 0 && hovered_slot < 36 && hovered_slot != key_1to9) {
        vf_inv_slot_t tmp = g_inv[hovered_slot];
        g_inv[hovered_slot] = g_inv[key_1to9];
        g_inv[key_1to9] = tmp;
        g_dirty_disk = 1;
    }

    /* 3. Q / Ctrl+Q over hovered slot -> drop 1 or full stack */
    if (q_edge && hovered_slot >= 0 && hovered_slot < 36 && g_inv[hovered_slot].count > 0) {
        uint8_t n = ctrl_down ? g_inv[hovered_slot].count : 1;
        drop_items_world(g_inv[hovered_slot].item_id, n);
        g_inv[hovered_slot].count -= n;
        if (g_inv[hovered_slot].count == 0) g_inv[hovered_slot].item_id = 0;
        g_dirty_disk = 1;
    }

    /* 4. Shift + LMB -> instant move between Hotbar (0..8) and Backpack (9..35) */
    if (lmb_click && shift_down && hovered_slot >= 0 && hovered_slot < 36 && g_inv[hovered_slot].count > 0) {
        int start = (hovered_slot < 9) ? 9 : 0;
        int end   = (hovered_slot < 9) ? 36 : 9;
        vf_inv_slot_t *src = &g_inv[hovered_slot];
        for (int pass = 0; pass < 2 && src->count > 0; ++pass) {
            for (int i = start; i < end && src->count > 0; ++i) {
                vf_inv_slot_t *dst = &g_inv[i];
                if (pass == 0 && dst->item_id == src->item_id && dst->count < 64) {
                    uint8_t add = (src->count < (uint8_t)(64 - dst->count)) ? src->count : (uint8_t)(64 - dst->count);
                    dst->count += add;
                    src->count -= add;
                } else if (pass == 1 && dst->count == 0) {
                    *dst = *src;
                    *src = (vf_inv_slot_t){0,0,0};
                }
            }
        }
        if (src->count == 0) src->item_id = 0;
        g_dirty_disk = 1;
        return;
    }

    /* 5. Double-click LMB -> gather matching items into cursor up to 64 */
    if (lmb_click && hovered_slot >= 0 && hovered_slot < 36) {
        if (dbl_timer < 0.32f && dbl_last_slot == hovered_slot && g_inv_cursor.count > 0 && g_inv_cursor.count < 64) {
            for (int i = 0; i < 36 && g_inv_cursor.count < 64; ++i) {
                if (g_inv[i].item_id == g_inv_cursor.item_id && g_inv[i].count > 0) {
                    uint8_t need = (uint8_t)(64 - g_inv_cursor.count);
                    uint8_t take = (g_inv[i].count < need) ? g_inv[i].count : need;
                    g_inv_cursor.count += take;
                    g_inv[i].count -= take;
                    if (g_inv[i].count == 0) g_inv[i].item_id = 0;
                }
            }
            dbl_timer = 1.0f;
            g_dirty_disk = 1;
            return;
        }
        dbl_timer = 0.0f;
        dbl_last_slot = hovered_slot;
    }

    /* 6. Drag-distribute (LMB) & Drag-place-1 (RMB) */
    if (lmb_click && g_inv_cursor.count > 0 && hovered_slot >= 0) {
        drag_mode = 1;
        memset(drag_visited, 0, sizeof(drag_visited));
        drag_cnt = 0;
        drag_start_cur = g_inv_cursor;
        for (int i = 0; i < 36; ++i) drag_orig_cnt[i] = g_inv[i].count;
    } else if (rmb_click && g_inv_cursor.count > 0 && hovered_slot >= 0) {
        drag_mode = 2;
        memset(drag_visited, 0, sizeof(drag_visited));
    }

    if (drag_mode == 1 && lmb_down) {
        if (hovered_slot >= 0 && hovered_slot < 36 && !drag_visited[hovered_slot]) {
            vf_inv_slot_t *s = &g_inv[hovered_slot];
            if (s->count == 0 || s->item_id == drag_start_cur.item_id) {
                drag_visited[hovered_slot] = 1;
                drag_slots[drag_cnt++] = hovered_slot;
                if (drag_cnt > 1) {
                    uint8_t per = (uint8_t)(drag_start_cur.count / (uint8_t)drag_cnt);
                    if (per == 0) per = 1;
                    uint8_t left = drag_start_cur.count;
                    for (int k = 0; k < drag_cnt; ++k) {
                        int idx = drag_slots[k];
                        uint8_t space = (uint8_t)(64 - drag_orig_cnt[idx]);
                        uint8_t add = (per < space) ? per : space;
                        if (add > left) add = left;
                        g_inv[idx].item_id = drag_start_cur.item_id;
                        g_inv[idx].count = (uint8_t)(drag_orig_cnt[idx] + add);
                        left -= add;
                    }
                    g_inv_cursor.count = left;
                    if (left == 0) g_inv_cursor.item_id = 0;
                    g_dirty_disk = 1;
                }
            }
        }
        return;
    }

    if (drag_mode == 2 && rmb_down) {
        if (hovered_slot >= 0 && hovered_slot < 36 && !drag_visited[hovered_slot] && g_inv_cursor.count > 0) {
            vf_inv_slot_t *s = &g_inv[hovered_slot];
            if (s->count == 0 || (s->item_id == g_inv_cursor.item_id && s->count < 64)) {
                drag_visited[hovered_slot] = 1;
                s->item_id = g_inv_cursor.item_id;
                s->count++;
                g_inv_cursor.count--;
                if (g_inv_cursor.count == 0) g_inv_cursor.item_id = 0;
                g_dirty_disk = 1;
            }
        }
        return;
    }

    /* End of LMB drag with only 1 slot -> normal LMB click */
    if (drag_mode == 1 && !lmb_down) {
        if (drag_cnt == 1) vf_stone_inv_click(drag_slots[0], 0);
        drag_mode = 0;
        return;
    }
    if (drag_mode == 2 && !rmb_down) {
        drag_mode = 0;
        return;
    }

    /* Standard single clicks when cursor was empty */
    if (hovered_slot >= 0 && hovered_slot < 36) {
        if (lmb_click) vf_stone_inv_click(hovered_slot, 0);
        if (rmb_click) vf_stone_inv_click(hovered_slot, 1);
    }
}

void vf_stone_inv_click(int slot_idx, int right_click) {
    if (slot_idx < 0 || slot_idx >= 36) return;
    g_dirty_disk = 1;
    vf_inv_slot_t *s = &g_inv[slot_idx];
    if (!right_click) {
        if (g_inv_cursor.count == 0) {
            if (s->count > 0) { g_inv_cursor = *s; *s = (vf_inv_slot_t){0,0,0}; }
        } else if (s->count == 0) {
            *s = g_inv_cursor; g_inv_cursor = (vf_inv_slot_t){0,0,0};
        } else if (s->item_id == g_inv_cursor.item_id) {
            uint8_t space = (uint8_t)(64 - s->count);
            uint8_t move = (g_inv_cursor.count < space) ? g_inv_cursor.count : space;
            s->count += move;
            g_inv_cursor.count -= move;
            if (g_inv_cursor.count == 0) g_inv_cursor.item_id = 0;
        } else {
            vf_inv_slot_t tmp = *s; *s = g_inv_cursor; g_inv_cursor = tmp;
        }
    } else {
        if (g_inv_cursor.count == 0) {
            if (s->count > 0) {
                uint8_t half = (uint8_t)((s->count + 1) / 2);
                g_inv_cursor = (vf_inv_slot_t){ s->item_id, half, 0 };
                s->count -= half;
                if (s->count == 0) s->item_id = 0;
            }
        } else if (s->count == 0 || (s->item_id == g_inv_cursor.item_id && s->count < 64)) {
            s->item_id = g_inv_cursor.item_id;
            s->count++;
            g_inv_cursor.count--;
            if (g_inv_cursor.count == 0) g_inv_cursor.item_id = 0;
        }
    }
}

void vf_stone_scroll_slot(int delta) {
    g_dirty_disk = 1;
    g_selected = (g_selected + delta) % 9;
    if (g_selected < 0) g_selected += 9;
}

void vf_stone_break(void) {
    if (!g_hit_valid) return;
    uint16_t blk = get_block_world(g_hit_x, g_hit_y, g_hit_z);
    set_block_world(g_hit_x, g_hit_y, g_hit_z, VF_ST_AIR);
    if (blk != VF_ST_AIR && blk < VF_ST_COUNT) {
        uint32_t h = (uint32_t)(g_hit_x * 73856093 ^ g_hit_y * 19349663 ^ g_hit_z * 83492791) ^ (uint32_t)(g_world_tick * 2654435761u);
        float rx = ((float)((h & 255u)) / 255.0f - 0.5f) * 2.2f;
        float rz = ((float)(((h >> 8) & 255u)) / 255.0f - 0.5f) * 2.2f;
        uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, g_tex[blk],
                                        (float)g_hit_x + 0.5f, (float)g_hit_y + 0.25f, (float)g_hit_z + 0.5f,
                                        rx, 3.4f, rz,
                                        0.20f, 0.40f, 5.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
        if (bid != UINT32_MAX) {
            g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.20f; /* brief drop delay before pickup */
        }
    }
}

void vf_stone_place(void) {
    if (!g_hit_valid) return;
    vf_inv_slot_t *act = &g_inv[g_selected];
    if (act->item_id == VF_ST_AIR || act->count == 0) return;
    int32_t px = g_hit_x + g_hit_nx, py = g_hit_y + g_hit_ny, pz = g_hit_z + g_hit_nz;
    /* Do not place block inside player AABB */
    float p_x = g_phys.tiles[0].px[0], p_y = g_phys.tiles[0].py[0], p_z = g_phys.tiles[0].pz[0];
    if (px >= (int32_t)floorf(p_x - 0.28f) && px <= (int32_t)floorf(p_x + 0.28f) &&
        py >= (int32_t)floorf(p_y)         && py <= (int32_t)floorf(p_y + 1.78f) &&
        pz >= (int32_t)floorf(p_z - 0.28f) && pz <= (int32_t)floorf(p_z + 0.28f)) {
        return;
    }
    set_block_world(px, py, pz, act->item_id);
    act->count--;
    if (act->count == 0) act->item_id = VF_ST_AIR;
}

void vf_stone_throw_item(float yaw_deg, float pitch_deg) {
    if (!g_inited) return;
    vf_inv_slot_t *act = &g_inv[g_selected];
    if (act->item_id == VF_ST_AIR || act->count == 0) return;
    float cam[3];
    get_cam_eye(cam);
    float yr = yaw_deg * 0.0174532925f, pr = pitch_deg * 0.0174532925f;
    float cp = cosf(pr);
    float dx = -sinf(yr) * cp, dy = -sinf(pr), dz = cosf(yr) * cp;
    uint16_t tex = g_tex[(act->item_id < VF_ST_COUNT) ? act->item_id : VF_ST_STONE];
    uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex,
                                    cam[0] + dx * 0.7f, cam[1] - 0.2f + dy * 0.7f, cam[2] + dz * 0.7f,
                                    dx * 16.0f, dy * 16.0f + 2.5f, dz * 16.0f,
                                    0.22f, 0.44f, 5.0f, 0.45f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
    if (bid != UINT32_MAX) {
        g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.40f; /* Q-throw pickup cooldown */
    }
    act->count--;
    if (act->count == 0) act->item_id = VF_ST_AIR;
}

void vf_stone_select(int slot_1_to_9) {
    if (slot_1_to_9 >= 1 && slot_1_to_9 <= 9) { g_selected = slot_1_to_9 - 1; g_dirty_disk = 1; }
}

int vf_stone_get_selected(void) { return g_selected; }

void vf_stone_step(float frame_dt, float fwd, float strafe, int jump_up, int down, int fast,
                   int toggle_fly, float yaw_deg, float pitch_deg, int render_dist_chunks)
{
    if (!g_inited) return;
    if (frame_dt > 0.05f) frame_dt = 0.05f;



    if (toggle_fly) {
        g_phys.tiles[0].flags[0] ^= VF_BODY_FLAG_FLY;
        g_phys.tiles[0].vy[0] = 0.0f;
    }

    const float TICK_DT = 1.0f / 60.0f;
    g_accum += frame_dt;

    float yr = yaw_deg * 0.0174532925f;
    float fx = -sinf(yr), fz = cosf(yr);
    float rx = -cosf(yr), rz = -sinf(yr);
    float mx = fx * fwd + rx * strafe;
    float mz = fz * fwd + rz * strafe;
    float mlen = sqrtf(mx * mx + mz * mz);
    if (mlen > 1.0f) { mx /= mlen; mz /= mlen; }

    while (g_accum >= TICK_DT) {
        g_world_tick++;
        float sim_dt = TICK_DT * g_time_scale;
        g_time_u += sim_dt / 3600.0f;
        g_time_u -= floorf(g_time_u);
        g_moon_sec += (double)sim_dt;
        if (g_moon_sec >= 3780.0) g_moon_sec -= 3780.0 * floor(g_moon_sec / 3780.0);

        if (g_space_tap_ticks > 0u) g_space_tap_ticks--;
        if (jump_up && !g_prev_jump_tick) {
            if (g_space_tap_ticks > 0u) {
                g_phys.tiles[0].flags[0] ^= VF_BODY_FLAG_FLY;
                g_phys.tiles[0].vy[0] = 0.0f;
                g_space_tap_ticks = 0u;
            } else {
                g_space_tap_ticks = 21u; /* 7 MC ticks * 3 = 21 ticks at 60 TPS (0.35s) */
            }
        }
        g_prev_jump_tick = jump_up;
        uint32_t fl = g_phys.tiles[0].flags[0];
        int is_fly = (fl & VF_BODY_FLAG_FLY) != 0;
        float spd = is_fly ? (fast ? 52.0f : 20.0f) : (fast ? 12.0f : 7.0f);

        g_phys.tiles[0].vx[0] = mx * spd;
        g_phys.tiles[0].vz[0] = mz * spd;
        if (is_fly) {
            g_phys.tiles[0].vy[0] = ((float)jump_up - (float)down) * spd;
        } else if (jump_up && (fl & VF_PHYS_FLAG_ONGROUND)) {
            g_phys.tiles[0].vy[0] = 8.4f;
            g_phys.tiles[0].flags[0] &= ~VF_PHYS_FLAG_ONGROUND;
        }

        vf_phys_integrate_auto(&g_phys, TICK_DT);
        vf_phys_collide_world_ex(&g_phys, TICK_DT, is_world_solid_1bit,
                                 get_world_friction, on_world_impact, on_body_bake);
        vf_phys_collide_bodies(&g_phys, is_world_solid_1bit);
        /* Item pickup magnet + shrink (Minecraft-style, deletes even if inv full) */
        float plx = g_phys.tiles[0].px[0];
        float ply = g_phys.tiles[0].py[0] + 0.90f;
        float plz = g_phys.tiles[0].pz[0];
        for (uint32_t id = 1u; id < g_phys.body_count; ++id) {
            vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
            uint32_t ln = id & 7u;
            if (!(t->flags[ln] & VF_PHYS_FLAG_ACTIVE) || t->kind[ln] != VF_BODY_ITEM) continue;
            if (t->rest_timer[ln] > 0.0f) {
                t->rest_timer[ln] -= TICK_DT;
                continue;
            }
            float dx = plx - t->px[ln], dy = ply - t->py[ln], dz = plz - t->pz[ln];
            float d2 = dx * dx + dy * dy + dz * dz;
            if (!(t->flags[ln] & VF_BODY_FLAG_PICKUP)) {
                if (d2 < 2.2f * 2.2f) {
                    t->flags[ln] |= VF_BODY_FLAG_PICKUP | VF_BODY_FLAG_FLY;
                }
            }
            if (t->flags[ln] & VF_BODY_FLAG_PICKUP) {
                float k = 18.0f * TICK_DT;
                if (k > 1.0f) k = 1.0f;
                t->px[ln] += dx * k;
                t->py[ln] += dy * k;
                t->pz[ln] += dz * k;
                t->half_w[ln] *= 0.86f;
                t->half_h[ln] *= 0.86f;
                if (d2 < 0.45f * 0.45f) {
                    uint16_t item_id = VF_ST_STONE;
                    if (t->tex_layer[ln] == g_tex[VF_ST_DIRT])        item_id = VF_ST_DIRT;
                    else if (t->tex_layer[ln] == g_tex[VF_ST_COBBLE]) item_id = VF_ST_COBBLE;
                    inv_add_item(item_id, 1); g_dirty_disk = 1;
                    t->flags[ln] &= ~VF_PHYS_FLAG_ACTIVE;
                }
            }
        }
        for (uint32_t i = 0; i < SP_DMG_CAP; ++i) {
            if (g_dmg_hp[i].used) {
                g_dmg_hp[i].cool_timer -= TICK_DT;
                if (g_dmg_hp[i].cool_timer <= 0.0f) g_dmg_hp[i].used = 0;
            }
        }
        g_accum -= TICK_DT;
    }

    g_last_yaw = yaw_deg;
    g_last_pitch = pitch_deg;
    update_raycast(yaw_deg, pitch_deg);

    int32_t pcx = (int32_t)floorf(g_phys.tiles[0].px[0] / 16.0f);
    int32_t pcz = (int32_t)floorf(g_phys.tiles[0].pz[0] / 16.0f);
    if (render_dist_chunks < 4) render_dist_chunks = 4;
    if (render_dist_chunks > 32) render_dist_chunks = 32;

    for (int32_t dz = -render_dist_chunks; dz <= render_dist_chunks; ++dz) {
        for (int32_t dx = -render_dist_chunks; dx <= render_dist_chunks; ++dx) {
            if (dx * dx + dz * dz <= render_dist_chunks * render_dist_chunks) {
                int32_t s = get_or_alloc_slot(pcx + dx, -1, pcz + dz);
                if (s >= 0 && !g_secs[s].meshed) g_secs[s].dirty_mesh = 1;
            }
        }
    }

    (void)solve_section_light_cross;
    for (uint32_t s = 0; s < g_sec_cnt; ++s) {
        if (g_secs[s].dirty_mesh) mesh_section((int32_t)s);
    }
}

static void mat4_mul(float out[16], const float a[16], const float b[16]) {
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 4; ++r) {
            out[c * 4 + r] = a[0 * 4 + r] * b[c * 4 + 0]
                           + a[1 * 4 + r] * b[c * 4 + 1]
                           + a[2 * 4 + r] * b[c * 4 + 2]
                           + a[3 * 4 + r] * b[c * 4 + 3];
        }
    }
}

static void mat4_perspective(float out[16], float fovy_rad, float aspect, float zn, float zf) {
    float f = 1.0f / tanf(fovy_rad * 0.5f);
    memset(out, 0, 64);
    out[0]  = f / aspect;
    out[5]  = f;
    out[10] = (zf + zn) / (zn - zf);
    out[11] = -1.0f;
    out[14] = (2.0f * zf * zn) / (zn - zf);
}

static void mat4_look_dir(float out[16], float ex, float ey, float ez, float dx, float dy, float dz) {
    float fx = dx, fy = dy, fz = dz;
    float fl = sqrtf(fx * fx + fy * fy + fz * fz);
    fx /= fl; fy /= fl; fz /= fl;
    float rx = -fz, ry = 0.0f, rz = fx;
    float rl = sqrtf(rx * rx + rz * rz);
    if (rl > 1e-6f) { rx /= rl; rz /= rl; } else { rx = 1.0f; rz = 0.0f; }
    float ux = ry * fz - rz * fy, uy = rz * fx - rx * fz, uz = rx * fy - ry * fx;

    out[0] = rx;  out[4] = ry;  out[8]  = rz;  out[12] = -(rx * ex + ry * ey + rz * ez);
    out[1] = ux;  out[5] = uy;  out[9]  = uz;  out[13] = -(ux * ex + uy * ey + uz * ez);
    out[2] = -fx; out[6] = -fy; out[10] = -fz; out[14] = (fx * ex + fy * ey + fz * ez);
    out[3] = 0.0f;out[7] = 0.0f;out[11] = 0.0f;out[15] = 1.0f;
}

/* Extract 6 normalized frustum planes from column-major ViewProj matrix */
static void extract_frustum(vf_frustum_planes_t *f, const float m[16]) {
    /* Left, Right, Bottom, Top, Near, Far */
    float raw[6][4] = {
        { m[3] + m[0], m[7] + m[4], m[11] + m[8],  m[15] + m[12] },
        { m[3] - m[0], m[7] - m[4], m[11] - m[8],  m[15] - m[12] },
        { m[3] + m[1], m[7] + m[5], m[11] + m[9],  m[15] + m[13] },
        { m[3] - m[1], m[7] - m[5], m[11] - m[9],  m[15] - m[13] },
        { m[3] + m[2], m[7] + m[6], m[11] + m[10], m[15] + m[14] },
        { m[3] - m[2], m[7] - m[6], m[11] - m[10], m[15] - m[14] }
    };
    for (int i = 0; i < 6; ++i) {
        float len = sqrtf(raw[i][0]*raw[i][0] + raw[i][1]*raw[i][1] + raw[i][2]*raw[i][2]);
        float inv = (len > 1e-6f) ? (1.0f / len) : 1.0f;
        for (int k = 0; k < 4; ++k) f->p[i][k] = raw[i][k] * inv;
    }
}

static uint32_t build_dynamic_instances(vf_dyn_instance_t *out, uint32_t max_cnt, float alpha) {
    if (g_phys.body_count <= 1u) return 0u;
    uint32_t cnt = 0;
    for (uint32_t id = 1u; id < g_phys.body_count && cnt < max_cnt; ++id) {
        const vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
        uint32_t ln = id & 7u;
        if (!(t->flags[ln] & VF_PHYS_FLAG_ACTIVE)) continue;

        vf_dyn_instance_t *d = &out[cnt++];
        d->pos[0]    = t->prev_px[ln] + (t->px[ln] - t->prev_px[ln]) * alpha;
        d->pos[1]    = t->prev_py[ln] + (t->py[ln] - t->prev_py[ln]) * alpha;
        d->pos[2]    = t->prev_pz[ln] + (t->pz[ln] - t->prev_pz[ln]) * alpha;
        d->deform    = t->deform[ln];
        d->size[0]   = t->half_w[ln] * 2.0f;
        d->size[1]   = t->half_h[ln];
        d->size[2]   = t->half_w[ln] * 2.0f;
        d->rot_y     = t->rot_angle[ln];
        d->bend[0]   = t->bend_x[ln];
        d->bend[1]   = t->bend_z[ln];
        d->tex_layer = (uint32_t)t->tex_layer[ln];
        d->segs      = 4u;
    }
    for (uint32_t i = 0; i < SP_DMG_CAP && cnt < max_cnt; ++i) {
        if (!g_dmg_hp[i].used) continue;
        float ratio = 1.0f - (g_dmg_hp[i].hp / g_dmg_hp[i].max_hp);
        int stage = (int)(ratio * 10.0f);
        if (stage < 0) stage = 0;
        if (stage > 9) stage = 9;
        int32_t tex = g_destroy_tex[stage];
        if (tex < 0) continue;

        vf_dyn_instance_t *d = &out[cnt++];
        d->pos[0]    = (float)g_dmg_hp[i].wx + 0.5f;
        d->pos[1]    = (float)g_dmg_hp[i].wy - 0.002f;
        d->pos[2]    = (float)g_dmg_hp[i].wz + 0.5f;
        d->deform    = 0.0f;
        d->size[0]   = 1.004f;
        d->size[1]   = 1.004f;
        d->size[2]   = 1.004f;
        d->rot_y     = 0.0f;
        d->bend[0]   = 0.0f;
        d->bend[1]   = 0.0f;
        d->tex_layer = (uint32_t)tex;
        d->segs      = 1u;
    }
    return cnt;
}


static float smoothstepf(float e0, float e1, float x) {
    float t = (x - e0) / (e1 - e0);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

static void lerpf3(float out[3], const float a[3], const float b[3], float t) {
    out[0] = a[0] + (b[0] - a[0]) * t;
    out[1] = a[1] + (b[1] - a[1]) * t;
    out[2] = a[2] + (b[2] - a[2]) * t;
}

static void norm3(float v[3]) {
    float l = sqrtf(v[0]*v[0] + v[1]*v[1] + v[2]*v[2]);
    if (l > 1e-6f) { v[0] /= l; v[1] /= l; v[2] /= l; }
}

static void compute_celestials(float sun_dir[3], float moon_dir[3],
                               float sky_col[3], float sun_col[3], float moon_col[3],
                               float ambient[3], float *out_sun_alpha, float *out_moon_alpha)
{
    const float PI = 3.14159265358979323846f;
    /* C^inf Mobius circle map: u=0 sunrise, u=1/3 noon(20m), u=2/3 sunset(40m), u=1 sunrise(60m) */
    float phase = PI * (g_time_u - (1.0f / 3.0f));
    float theta = 0.5f * PI + 2.0f * atan2f(sinf(phase), 1.73205081f * cosf(phase));
    sun_dir[0] = cosf(theta);
    sun_dir[1] = sinf(theta);
    sun_dir[2] = 0.18f;
    norm3(sun_dir);

    /* Decoupled Moon orbit: 3780s period, ~24 deg inclination */
    float phi = (float)(2.0 * (double)PI * (g_moon_sec / 3780.0));
    moon_dir[0] = cosf(phi) * 0.92f - 0.18f * sinf(phi);
    moon_dir[1] = sinf(phi) * 0.91f;
    moon_dir[2] = 0.41f * sinf(phi) + 0.35f * cosf(phi);
    norm3(moon_dir);

    float sy = sun_dir[1];
    const float NIGHT_SKY[3]  = { 0.008f, 0.012f, 0.028f };
    const float BLUE_SKY[3]   = { 0.045f, 0.105f, 0.250f };
    const float GOLD_SKY[3]   = { 0.550f, 0.330f, 0.210f };
    const float DAY_SKY[3]    = { 0.380f, 0.620f, 0.940f };

    const float BLUE_SUN[3]   = { 0.120f, 0.220f, 0.460f };
    const float GOLD_SUN[3]   = { 1.150f, 0.620f, 0.280f };
    const float DAY_SUN[3]    = { 1.100f, 1.060f, 0.980f };

    const float NIGHT_AMB[3]  = { 0.012f, 0.016f, 0.030f };
    const float BLUE_AMB[3]   = { 0.045f, 0.075f, 0.150f };
    const float GOLD_AMB[3]   = { 0.160f, 0.120f, 0.100f };
    const float DAY_AMB[3]    = { 0.140f, 0.180f, 0.240f };

    if (sy < -0.18f) {
        memcpy(sky_col, NIGHT_SKY, 12);
        memset(sun_col, 0, 12);
        memcpy(ambient, NIGHT_AMB, 12);
    } else if (sy < 0.02f) {
        float t = smoothstepf(-0.18f, 0.02f, sy);
        lerpf3(sky_col, NIGHT_SKY, BLUE_SKY, t);
        lerpf3(sun_col, (const float[3]){0,0,0}, BLUE_SUN, t);
        lerpf3(ambient, NIGHT_AMB, BLUE_AMB, t);
    } else if (sy < 0.16f) {
        float t = smoothstepf(0.02f, 0.16f, sy);
        lerpf3(sky_col, BLUE_SKY, GOLD_SKY, t);
        lerpf3(sun_col, BLUE_SUN, GOLD_SUN, t);
        lerpf3(ambient, BLUE_AMB, GOLD_AMB, t);
    } else if (sy < 0.32f) {
        float t = smoothstepf(0.16f, 0.32f, sy);
        lerpf3(sky_col, GOLD_SKY, DAY_SKY, t);
        lerpf3(sun_col, GOLD_SUN, DAY_SUN, t);
        lerpf3(ambient, GOLD_AMB, DAY_AMB, t);
    } else {
        memcpy(sky_col, DAY_SKY, 12);
        memcpy(sun_col, DAY_SUN, 12);
        memcpy(ambient, DAY_AMB, 12);
    }

    *out_sun_alpha = smoothstepf(-0.12f, 0.05f, sy);

    float my = moon_dir[1];
    float moon_vis = smoothstepf(-0.08f, 0.10f, my);
    float night_boost = 1.0f - 0.55f * smoothstepf(0.0f, 0.35f, sy);
    float m_strength = moon_vis * night_boost;
    moon_col[0] = 0.14f * m_strength;
    moon_col[1] = 0.18f * m_strength;
    moon_col[2] = 0.26f * m_strength;
    *out_moon_alpha = moon_vis * (1.0f - 0.65f * smoothstepf(0.05f, 0.40f, sy));

    memcpy(g_sky_clear, sky_col, 12);
}

static int32_t g_occ_last_sx = 0x7FFFFFFF, g_occ_last_sy = 0x7FFFFFFF, g_occ_last_sz = 0x7FFFFFFF;

static void sync_occ_hierarchy_gpu(vf_gl_state_t *gl, const float cam[3]) {
    int32_t csx = ((int32_t)floorf(cam[0]) >> 4) - 8;
    int32_t csy = ((int32_t)floorf(cam[1]) >> 4) - 4;
    int32_t csz = ((int32_t)floorf(cam[2]) >> 4) - 8;
    if (!g_occ_dirty && csx == g_occ_last_sx && csy == g_occ_last_sy && csz == g_occ_last_sz) return;

    static uint32_t occ_words[262144];
    static uint32_t macro_words[64];
    memset(occ_words, 0, sizeof(occ_words));
    memset(macro_words, 0, sizeof(macro_words));

    for (int32_t sy = 0; sy < 8; ++sy) {
        int32_t wsy = csy + sy;
        for (int32_t sz = 0; sz < 16; ++sz) {
            int32_t wsz = csz + sz;
            for (int32_t sx = 0; sx < 16; ++sx) {
                int32_t wsx = csx + sx;
                int32_t slot = find_slot(wsx, wsy, wsz);
                int has_solid = 0;
                if (slot >= 0) {
                    const stone_sec_t *sec = &g_secs[slot];
                    for (int i = 0; i < 64; ++i) {
                        if (sec->occ_mask[i] != 0ULL) { has_solid = 1; break; }
                    }
                    if (has_solid) {
                        for (uint32_t y = 0; y < 16u; ++y) {
                            uint32_t wy = (uint32_t)sy * 16u + y;
                            for (uint32_t z = 0; z < 16u; ++z) {
                                uint32_t wz = (uint32_t)sz * 16u + z;
                                uint64_t row64 = sec->occ_mask[(y << 2u) | (z >> 2u)];
                                uint32_t row16 = (uint32_t)((row64 >> ((z & 3u) << 4u)) & 0xFFFFu);
                                if (row16) {
                                    uint32_t wx0 = (uint32_t)sx * 16u;
                                    uint32_t word_idx = ((wy * 256u + wz) * 256u + wx0) >> 5u;
                                    uint32_t shift = (wx0 & 16u);
                                    occ_words[word_idx] |= (row16 << shift);
                                }
                            }
                        }
                    }
                } else if (wsy < 0) {
                    has_solid = 1;
                    for (uint32_t y = 0; y < 16u; ++y) {
                        uint32_t wy = (uint32_t)sy * 16u + y;
                        for (uint32_t z = 0; z < 16u; ++z) {
                            uint32_t wz = (uint32_t)sz * 16u + z;
                            uint32_t wx0 = (uint32_t)sx * 16u;
                            uint32_t word_idx = ((wy * 256u + wz) * 256u + wx0) >> 5u;
                            occ_words[word_idx] |= (0xFFFFu << (wx0 & 16u));
                        }
                    }
                }
                if (has_solid) {
                    uint32_t mbit = (uint32_t)((sy * 16 + sz) * 16 + sx);
                    macro_words[mbit >> 5u] |= (1u << (mbit & 31u));
                }
            }
        }
    }
    int32_t origin[3] = { csx * 16, csy * 16, csz * 16 };
    vf_gl_upload_occ_hierarchy(gl, origin, occ_words, 262144u, macro_words, 64u);
    g_occ_last_sx = csx; g_occ_last_sy = csy; g_occ_last_sz = csz;
    g_occ_dirty = 0;
}

void vf_stone_draw(int fb_w, int fb_h, float yaw_deg, float pitch_deg, int render_dist_chunks) {
    vf_gl_state_t *gl = vf_world_get_gl_state();
    if (!gl || !gl->initialized || g_sec_cnt == 0 || fb_w <= 0 || fb_h <= 0) return;

    float alpha = g_accum * 60.0f;
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;

    float cam[3];
    get_cam_eye_interp(cam, alpha);
    float yr = yaw_deg * 0.0174532925f, pr = pitch_deg * 0.0174532925f;
    float cp = cosf(pr);
    float dx = -sinf(yr) * cp, dy = -sinf(pr), dz = cosf(yr) * cp;

    float proj[16], view[16], vp[16];
    mat4_perspective(proj, 1.3089969f, (float)fb_w / (float)fb_h, 0.1f, 1024.0f);
    mat4_look_dir(view, 0.0f, 0.0f, 0.0f, dx, dy, dz);
    mat4_mul(vp, proj, view);

    vf_frustum_planes_t frustum;
    extract_frustum(&frustum, vp);

    float dist_blk = (float)render_dist_chunks * 16.0f;
    float max_d2 = (dist_blk + 32.0f) * (dist_blk + 32.0f);
    uint32_t cmd_cnt = 0;

    for (uint32_t s = 0; s < g_sec_cnt; ++s) {
        if (!g_secs[s].meshed || g_secs[s].face_count == 0) continue;
        float rel_x = (float)(g_secs[s].sx * 16) - cam[0];
        float rel_y = (float)(g_secs[s].sy * 16) - cam[1];
        float rel_z = (float)(g_secs[s].sz * 16) - cam[2];
        float cx = rel_x + 8.0f, cy = rel_y + 8.0f, cz = rel_z + 8.0f;
        if (cx * cx + cy * cy + cz * cz > max_d2) continue;
        if (!vf_frustum_test_section(&frustum, rel_x, rel_y, rel_z)) continue;

        g_cmds[cmd_cnt++] = (vf_draw_indirect_cmd_t){
            .count         = g_secs[s].face_count * 6u,
            .instanceCount = 1u,
            .first         = g_secs[s].face_offset * 6u,
            .baseInstance  = s
        };
    }

    float sun_dir[3], moon_dir[3], sky_col[3], sun_col[3], moon_col[3], ambient[3];
    float sun_alpha = 0.0f, moon_alpha = 0.0f;
    compute_celestials(sun_dir, moon_dir, sky_col, sun_col, moon_col, ambient, &sun_alpha, &moon_alpha);
    vf_gl_begin_scene(gl, fb_w, fb_h, sky_col);

    float sun_tint[3] = {
        (sun_col[0] > 0.01f) ? (sun_col[0] > 1.0f ? 1.0f : sun_col[0]) : 1.0f,
        (sun_col[1] > 0.01f) ? (sun_col[1] > 1.0f ? 1.0f : sun_col[1]) : 0.7f,
        (sun_col[2] > 0.01f) ? (sun_col[2] > 1.0f ? 1.0f : sun_col[2]) : 0.4f
    };
    float moon_tint[3] = { 0.85f, 0.90f, 1.00f };
    vf_gl_draw_sky(gl, vp, sun_dir, sun_tint, sun_alpha, moon_dir, moon_tint, moon_alpha);

    sync_occ_hierarchy_gpu(gl, cam);
    vf_gpu_light_t lights[2];
    uint32_t lcnt = 0u;
    if (sun_dir[1] > -0.18f && (sun_col[0] + sun_col[1] + sun_col[2]) > 0.005f) {
        memset(&lights[lcnt], 0, sizeof(vf_gpu_light_t));
        memcpy(lights[lcnt].pos, sun_dir, 12);
        memcpy(lights[lcnt].color, sun_col, 12);
        lights[lcnt].type = VF_LIGHT_SUN;
        lcnt++;
    }
    if (moon_dir[1] > -0.05f && (moon_col[0] + moon_col[1] + moon_col[2]) > 0.005f) {
        memset(&lights[lcnt], 0, sizeof(vf_gpu_light_t));
        memcpy(lights[lcnt].pos, moon_dir, 12);
        memcpy(lights[lcnt].color, moon_col, 12);
        lights[lcnt].type = VF_LIGHT_SUN;
        lcnt++;
    }
    vf_gl_set_lights(gl, lights, lcnt, ambient);
    gl->frame_index++;

    float fog[3] = { sky_col[0], sky_col[1], sky_col[2] };
    if (cmd_cnt > 0) {
        float dir[3] = { dx, dy, dz };
        vf_gl_draw_solid(gl, g_cmds, cmd_cnt, vp, cam, cam, dir, fog, dist_blk);
    }

    static vf_dyn_instance_t dyn_instances[4096];
    uint32_t dyn_cnt = build_dynamic_instances(dyn_instances, 4096u, alpha);
    if (dyn_cnt > 0) {
        vf_gl_draw_dynamic(gl, dyn_instances, dyn_cnt, vp, cam, fog, dist_blk);
    }
    if (g_hit_valid) {
        vf_gl_draw_block_outline(gl, vp, cam, g_hit_x, g_hit_y, g_hit_z);
    }
    vf_gl_end_scene_and_present(gl, fb_w, fb_h, g_blur_amount);
}

void vf_stone_get_pos(float out3[3]) {
    if (out3) {
        out3[0] = g_phys.tiles[0].px[0];
        out3[1] = g_phys.tiles[0].py[0];
        out3[2] = g_phys.tiles[0].pz[0];
    }
}
int   vf_stone_get_sec_count(void)  { return (int)g_sec_cnt; }
int   vf_stone_is_gl_ok(void)       { vf_gl_state_t *gl = vf_world_get_gl_state(); return (gl && gl->initialized) ? 1 : 0; }
int   vf_stone_is_flying(void)      { return (g_phys.tiles[0].flags[0] & VF_BODY_FLAG_FLY) ? 1 : 0; }
int   vf_stone_get_body_count(void) { return (int)g_phys.body_count; }
float vf_stone_get_durability(void) { return g_phys.tiles[0].durability[0]; }

void vf_stone_upload_sky_textures(const uint8_t *sun_rgba32, const uint8_t *moon_rgba32) {
    vf_gl_state_t *gl = vf_world_get_gl_state();
    if (gl && gl->initialized) {
        vf_gl_upload_sky_textures(gl, sun_rgba32, moon_rgba32);
    }
}

void vf_stone_set_time_u(float u) {
    u -= floorf(u);
    if (u < 0.0f) u += 1.0f;
    g_time_u = u;
}

float vf_stone_get_time_u(void) { return g_time_u; }

void vf_stone_set_time_scale(float scale) {
    if (scale < 0.0f) scale = 0.0f;
    if (scale > 2000.0f) scale = 2000.0f;
    g_time_scale = scale;
}

float vf_stone_get_time_scale(void) { return g_time_scale; }

void vf_stone_get_sky_clear(float out3[3]) {
    if (!out3) return;
    float sun_dir[3], moon_dir[3], sky_col[3], sun_col[3], moon_col[3], ambient[3];
    float sa, ma;
    compute_celestials(sun_dir, moon_dir, sky_col, sun_col, moon_col, ambient, &sa, &ma);
    out3[0] = g_sky_clear[0];
    out3[1] = g_sky_clear[1];
    out3[2] = g_sky_clear[2];
}

void vf_stone_set_blur(float amount) {
    if (amount < 0.0f) amount = 0.0f;
    if (amount > 1.0f) amount = 1.0f;
    g_blur_amount = amount;
}
