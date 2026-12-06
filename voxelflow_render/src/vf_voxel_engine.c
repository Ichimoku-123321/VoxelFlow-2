#define _POSIX_C_SOURCE 200809L
#include "vf_voxel_engine.h"
#include "vf_world_render.h"
#include "vf_gl46.h"
#include "vf_render.h"

#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * 100% Native C11 DOD Voxel Engine (Multi-threaded Gen + Cross-Chunk Light)
 * ============================================================================ */

#define VX_GEN_QUEUE_CAP 4096u
#define VX_WORKERS       4u

typedef struct vx_section {
    uint64_t key;
    int32_t  sx, sy, sz;
    uint16_t blocks[4096]; /* [y*256 + z*16 + x] */
    uint16_t light[4096];  /* R4|G4|B4|Sky4 */
    uint32_t face_offset;
    uint32_t face_count;
    uint32_t face_cap;
    volatile uint8_t state; /* 0=uninit, 1=queued, 2=generated, 3=meshed */
    uint8_t  dirty;
} vx_section_t;

static vx_section_t           *g_secs = NULL;
static int32_t                *g_hash = NULL;
static vf_draw_indirect_cmd_t *g_cmds = NULL;
static uint32_t                g_sec_count  = 0;
static uint32_t                g_face_cursor = 0;

static uint16_t g_blk_tex[VF_BLK_COUNT] = { 0, 1, 2, 3, 4, 5, 6 };

/* Background worker thread pool for C11 terrain generation */
static pthread_t       g_workers[VX_WORKERS];
static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_cv  = PTHREAD_COND_INITIALIZER;
static int32_t         g_gen_q[VX_GEN_QUEUE_CAP];
static uint32_t        g_q_head = 0, g_q_tail = 0;
static volatile int    g_running = 0;
static int             g_inited  = 0;

/* Player physics & camera state */
static float   g_px = 8.0f, g_py = 68.0f, g_pz = 8.0f;
static float   g_vx = 0.0f, g_vy = 0.0f, g_vz = 0.0f;
static uint8_t g_fly = 1;
static uint8_t g_on_ground = 0;
static uint8_t g_sel_blk = VF_BLK_GLOW;
static int32_t g_hit_valid = 0;
static int32_t g_hit_x = 0, g_hit_y = 0, g_hit_z = 0;
static int32_t g_hit_nx = 0, g_hit_ny = 0, g_hit_nz = 0;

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
    return (uint32_t)(k & (VF_VX_HASH_CAP - 1u));
}

static int32_t find_sec_unlocked(int32_t sx, int32_t sy, int32_t sz) {
    uint64_t key = pack_key(sx, sy, sz);
    uint32_t idx = hash_u64(key);
    for (uint32_t p = 0; p < VF_VX_HASH_CAP; ++p) {
        int32_t s = g_hash[idx];
        if (s < 0) return -1;
        if (g_secs[s].key == key) return s;
        idx = (idx + 1u) & (VF_VX_HASH_CAP - 1u);
    }
    return -1;
}

/* Fast deterministic integer hash & 2D/3D value noise */
static inline float hash2f(int32_t x, int32_t z) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)z * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
}

static inline float hash3f(int32_t x, int32_t y, int32_t z) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)z * 2147483647u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xFFFFu) / 65535.0f;
}

static inline float smooth_f(float t) { return t * t * (3.0f - 2.0f * t); }
static inline float lerp_f(float a, float b, float t) { return a + (b - a) * t; }

static float noise2d(float x, float z) {
    int32_t ix = (int32_t)floorf(x), iz = (int32_t)floorf(z);
    float fx = smooth_f(x - (float)ix), fz = smooth_f(z - (float)iz);
    float v00 = hash2f(ix, iz),     v10 = hash2f(ix + 1, iz);
    float v01 = hash2f(ix, iz + 1), v11 = hash2f(ix + 1, iz + 1);
    return lerp_f(lerp_f(v00, v10, fx), lerp_f(v01, v11, fx), fz);
}

static float noise3d(float x, float y, float z) {
    int32_t ix = (int32_t)floorf(x), iy = (int32_t)floorf(y), iz = (int32_t)floorf(z);
    float fx = smooth_f(x - (float)ix), fy = smooth_f(y - (float)iy), fz = smooth_f(z - (float)iz);
    float c000 = hash3f(ix, iy, iz),     c100 = hash3f(ix + 1, iy, iz);
    float c010 = hash3f(ix, iy + 1, iz), c110 = hash3f(ix + 1, iy + 1, iz);
    float c001 = hash3f(ix, iy, iz + 1), c101 = hash3f(ix + 1, iy, iz + 1);
    float c011 = hash3f(ix, iy + 1, iz + 1), c111 = hash3f(ix + 1, iy + 1, iz + 1);
    float x00 = lerp_f(c000, c100, fx), x10 = lerp_f(c010, c110, fx);
    float x01 = lerp_f(c001, c101, fx), x11 = lerp_f(c011, c111, fx);
    return lerp_f(lerp_f(x00, x10, fy), lerp_f(x01, x11, fy), fz);
}

static int32_t terrain_height_at(int32_t wx, int32_t wz) {
    float n = 0.0f;
    n += noise2d((float)wx * 0.012f, (float)wz * 0.012f) * 24.0f;
    n += noise2d((float)wx * 0.035f, (float)wz * 0.035f) * 8.0f;
    n += noise2d((float)wx * 0.080f, (float)wz * 0.080f) * 3.0f;
    return 28 + (int32_t)n;
}

static void generate_section_terrain(vx_section_t *sec) {
    int32_t bx0 = sec->sx * 16;
    int32_t by0 = sec->sy * 16;
    int32_t bz0 = sec->sz * 16;

    memset(sec->blocks, 0, sizeof(sec->blocks));
    memset(sec->light, 0, sizeof(sec->light));

    for (int z = 0; z < 16; ++z) {
        int32_t wz = bz0 + z;
        for (int x = 0; x < 16; ++x) {
            int32_t wx = bx0 + x;
            int32_t h = terrain_height_at(wx, wz);
            int sandy = (h < 40);

            for (int y = 0; y < 16; ++y) {
                int32_t wy = by0 + y;
                uint32_t idx = ((uint32_t)y << 8) | ((uint32_t)z << 4) | (uint32_t)x;
                if (wy > h) {
                    sec->blocks[idx] = VF_BLK_AIR;
                    sec->light[idx]  = 0xF000u; /* Open sky */
                    continue;
                }
                if (wy < 1) {
                    sec->blocks[idx] = VF_BLK_STONE;
                    continue;
                }
                /* 3D caves below surface */
                if (wy < h - 3) {
                    float c = noise3d((float)wx * 0.06f, (float)wy * 0.07f, (float)wz * 0.06f);
                    if (c > 0.66f) {
                        sec->blocks[idx] = VF_BLK_AIR;
                        continue;
                    }
                    if (c > 0.648f && hash3f(wx, wy, wz) > 0.92f) {
                        sec->blocks[idx] = VF_BLK_GLOW;
                        sec->light[idx]  = (15u) | (10u << 4) | (4u << 8);
                        continue;
                    }
                }
                if (wy == h) {
                    sec->blocks[idx] = sandy ? VF_BLK_SAND : VF_BLK_GRASS;
                } else if (wy >= h - 3) {
                    sec->blocks[idx] = sandy ? VF_BLK_SAND : VF_BLK_DIRT;
                } else {
                    sec->blocks[idx] = VF_BLK_STONE;
                }
            }
        }
    }
    sec->dirty = 1;
    sec->state = 2; /* generated */
}

static void *worker_thread_fn(void *arg) {
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&g_mtx);
        while (g_running && g_q_head == g_q_tail) {
            pthread_cond_wait(&g_cv, &g_mtx);
        }
        if (!g_running) {
            pthread_mutex_unlock(&g_mtx);
            break;
        }
        int32_t slot = g_gen_q[g_q_head];
        g_q_head = (g_q_head + 1u) & (VX_GEN_QUEUE_CAP - 1u);
        pthread_mutex_unlock(&g_mtx);

        if (slot >= 0 && (uint32_t)slot < g_sec_count) {
            generate_section_terrain(&g_secs[slot]);
        }
    }
    return NULL;
}

int vf_vx_init(void) {
    if (g_inited) return 0;
    g_secs = (vx_section_t *)calloc(VF_VX_MAX_SECTIONS, sizeof(vx_section_t));
    g_hash = (int32_t *)malloc(VF_VX_HASH_CAP * sizeof(int32_t));
    g_cmds = (vf_draw_indirect_cmd_t *)malloc(VF_VX_MAX_SECTIONS * sizeof(vf_draw_indirect_cmd_t));
    if (!g_secs || !g_hash || !g_cmds) return -1;

    for (uint32_t i = 0; i < VF_VX_HASH_CAP; ++i) g_hash[i] = -1;
    g_sec_count = 0;
    g_face_cursor = 0;
    g_q_head = g_q_tail = 0;

    int32_t spawn_h = terrain_height_at(8, 8);
    g_px = 8.5f;
    g_py = (float)(spawn_h + 3);
    g_pz = 8.5f;
    g_vx = g_vy = g_vz = 0.0f;

    g_running = 1;
    for (uint32_t i = 0; i < VX_WORKERS; ++i) {
        pthread_create(&g_workers[i], NULL, worker_thread_fn, NULL);
    }
    g_inited = 1;
    return 0;
}

void vf_vx_shutdown(void) {
    if (!g_inited) return;
    pthread_mutex_lock(&g_mtx);
    g_running = 0;
    pthread_cond_broadcast(&g_cv);
    pthread_mutex_unlock(&g_mtx);
    for (uint32_t i = 0; i < VX_WORKERS; ++i) {
        pthread_join(g_workers[i], NULL);
    }
    free(g_secs); g_secs = NULL;
    free(g_hash); g_hash = NULL;
    free(g_cmds); g_cmds = NULL;
    g_inited = 0;
}

void vf_vx_set_block_textures(uint16_t grass_top, uint16_t dirt, uint16_t stone,
                              uint16_t sand, uint16_t glow, uint16_t wood)
{
    g_blk_tex[VF_BLK_GRASS] = grass_top;
    g_blk_tex[VF_BLK_DIRT]  = dirt;
    g_blk_tex[VF_BLK_STONE] = stone;
    g_blk_tex[VF_BLK_SAND]  = sand;
    g_blk_tex[VF_BLK_GLOW]  = glow;
    g_blk_tex[VF_BLK_WOOD]  = wood;
}

static uint16_t vx_get_block_world(int32_t wx, int32_t wy, int32_t wz) {
    if (wy < 0 || wy >= 128) return VF_BLK_AIR;
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t slot = find_sec_unlocked(sx, sy, sz);
    if (slot < 0 || g_secs[slot].state < 2) return VF_BLK_AIR;
    uint32_t lx = (uint32_t)(wx & 15), ly = (uint32_t)(wy & 15), lz = (uint32_t)(wz & 15);
    return g_secs[slot].blocks[(ly << 8) | (lz << 4) | lx];
}

static uint16_t vx_get_light_world(int32_t wx, int32_t wy, int32_t wz) {
    if (wy >= 128) return 0xF000u;
    if (wy < 0) return 0u;
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t slot = find_sec_unlocked(sx, sy, sz);
    if (slot < 0 || g_secs[slot].state < 2) return 0xF000u;
    uint32_t lx = (uint32_t)(wx & 15), ly = (uint32_t)(wy & 15), lz = (uint32_t)(wz & 15);
    return g_secs[slot].light[(ly << 8) | (lz << 4) | lx];
}

static void vx_mark_dirty(int32_t sx, int32_t sy, int32_t sz) {
    int32_t s = find_sec_unlocked(sx, sy, sz);
    if (s >= 0 && g_secs[s].state >= 2) {
        g_secs[s].dirty = 1;
    }
}

static void vx_set_block_world(int32_t wx, int32_t wy, int32_t wz, uint16_t blk) {
    if (wy < 0 || wy >= 128) return;
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t slot = find_sec_unlocked(sx, sy, sz);
    if (slot < 0 || g_secs[slot].state < 2) return;
    uint32_t lx = (uint32_t)(wx & 15), ly = (uint32_t)(wy & 15), lz = (uint32_t)(wz & 15);
    uint32_t idx = (ly << 8) | (lz << 4) | lx;
    g_secs[slot].blocks[idx] = blk;
    if (blk == VF_BLK_GLOW) {
        g_secs[slot].light[idx] = (15u) | (10u << 4) | (4u << 8);
    } else if (blk == VF_BLK_AIR) {
        /* Inherit max light from neighbors */
        uint16_t up = vx_get_light_world(wx, wy + 1, wz);
        if ((up >> 12) == 15u) g_secs[slot].light[idx] = 0xF000u;
    }
    vx_mark_dirty(sx, sy, sz);
    if (lx == 0)  vx_mark_dirty(sx - 1, sy, sz);
    if (lx == 15) vx_mark_dirty(sx + 1, sy, sz);
    if (ly == 0)  vx_mark_dirty(sx, sy - 1, sz);
    if (ly == 15) vx_mark_dirty(sx, sy + 1, sz);
    if (lz == 0)  vx_mark_dirty(sx, sy, sz - 1);
    if (lz == 15) vx_mark_dirty(sx, sy, sz + 1);
}

static void enqueue_section(int32_t sx, int32_t sy, int32_t sz) {
    if (sy < 0 || sy >= 8) return;
    pthread_mutex_lock(&g_mtx);
    int32_t s = find_sec_unlocked(sx, sy, sz);
    if (s < 0 && g_sec_count < VF_VX_MAX_SECTIONS) {
        s = (int32_t)(g_sec_count++);
        uint64_t key = pack_key(sx, sy, sz);
        uint32_t idx = hash_u64(key);
        while (g_hash[idx] >= 0) idx = (idx + 1u) & (VF_VX_HASH_CAP - 1u);
        g_hash[idx] = s;
        g_secs[s].key = key;
        g_secs[s].sx  = sx;
        g_secs[s].sy  = sy;
        g_secs[s].sz  = sz;
        g_secs[s].face_cap = 0;
        g_secs[s].face_count = 0;
        g_secs[s].state = 1;
        uint32_t nt = (g_q_tail + 1u) & (VX_GEN_QUEUE_CAP - 1u);
        if (nt != g_q_head) {
            g_gen_q[g_q_tail] = s;
            g_q_tail = nt;
            pthread_cond_signal(&g_cv);
        }
    }
    pthread_mutex_unlock(&g_mtx);
}

/* Cross-section 3D Flood-Fill lighting + 1-block neighbor padding -> GPU SSBO */
static void light_and_mesh_section(int32_t slot_idx) {
    vx_section_t *sec = &g_secs[slot_idx];
    vf_gl_state_t *gl = vf_world_get_gl_state();
    if (!gl || !gl->initialized) return;

    static _Alignas(64) vf_section_input_t in_sec;
    static _Alignas(64) vf_light_section_t ls;
    memset(&in_sec, 0, sizeof(in_sec));
    vf_light_clear(&ls);

    int32_t bx0 = sec->sx * 16, by0 = sec->sy * 16, bz0 = sec->sz * 16;

    /* 1. Pack 18x18x18 texture layers & opaque bitmasks + cross-section light seeds */
    for (int y = 0; y < 18; ++y) {
        int32_t wy = by0 + y - 1;
        for (int x = 0; x < 18; ++x) {
            int32_t wx = bx0 + x - 1;
            uint32_t op_mask = 0;
            int inner_yx = (y >= 1 && y <= 16 && x >= 1 && x <= 16);
            for (int z = 0; z < 18; ++z) {
                int32_t wz = bz0 + z - 1;
                uint16_t blk = (inner_yx && z >= 1 && z <= 16)
                    ? sec->blocks[((uint32_t)(y - 1) << 8) | ((uint32_t)(z - 1) << 4) | (uint32_t)(x - 1)]
                    : vx_get_block_world(wx, wy, wz);
                if (blk != VF_BLK_AIR) {
                    uint16_t tex = g_blk_tex[(blk < VF_BLK_COUNT) ? blk : VF_BLK_STONE];
                    in_sec.block_tex[y][x][z] = (uint16_t)(tex + 1u);
                    op_mask |= (1u << (uint32_t)z);
                }
                if (inner_yx && z >= 1 && z <= 16) {
                    uint32_t cidx = ((uint32_t)(y - 1) << 8) | ((uint32_t)(z - 1) << 4) | (uint32_t)(x - 1);
                    if (blk == VF_BLK_AIR) {
                        ls.opaque_rows[y - 1][z - 1] &= (uint16_t)~(1u << (x - 1));
                        uint16_t c = sec->light[cidx];
                        /* Pull border light from 6 neighbor sections for seamless chunk lighting */
                        if (x == 1 || x == 16 || y == 1 || y == 16 || z == 1 || z == 16) {
                            uint16_t nb = 0;
                            if (x == 1)  nb = vx_get_light_world(wx - 1, wy, wz);
                            if (x == 16) { uint16_t t = vx_get_light_world(wx + 1, wy, wz); if (t > nb) nb = t; }
                            if (y == 1)  { uint16_t t = vx_get_light_world(wx, wy - 1, wz); if (t > nb) nb = t; }
                            if (y == 16) { uint16_t t = vx_get_light_world(wx, wy + 1, wz); if (t > nb) nb = t; }
                            if (z == 1)  { uint16_t t = vx_get_light_world(wx, wy, wz - 1); if (t > nb) nb = t; }
                            if (z == 16) { uint16_t t = vx_get_light_world(wx, wy, wz + 1); if (t > nb) nb = t; }
                            uint32_t mr = (c & 15u), mg = (c >> 4) & 15u, mb = (c >> 8) & 15u, ms = (c >> 12) & 15u;
                            uint32_t nr = (nb & 15u), ng = (nb >> 4) & 15u, nb_b = (nb >> 8) & 15u, ns = (nb >> 12) & 15u;
                            if (nr > 1u) nr--; else nr = 0u;
                            if (ng > 1u) ng--; else ng = 0u;
                            if (nb_b > 1u) nb_b--; else nb_b = 0u;
                            if (ns > 1u && ns < 15u) ns--;
                            if (nr > mr) mr = nr;
                            if (ng > mg) mg = ng;
                            if (nb_b > mb) mb = nb_b;
                            if (ns > ms) ms = ns;
                            c = (uint16_t)(mr | (mg << 4) | (mb << 8) | (ms << 12));
                        }
                        ls.cells[cidx] = c;
                    } else {
                        ls.opaque_rows[y - 1][z - 1] |= (uint16_t)(1u << (x - 1));
                        ls.cells[cidx] = (blk == VF_BLK_GLOW) ? ((15u) | (10u << 4) | (4u << 8)) : 0u;
                    }
                }
            }
            in_sec.opaque_x[y][x] = op_mask;
        }
    }

    vf_light_solve_floodfill(&ls);
    memcpy(sec->light, ls.cells, sizeof(ls.cells));

    /* Copy solved air light onto opaque surface blocks for mesher */
    static const int8_t DX[6] = { 1, -1, 0, 0, 0, 0 };
    static const int8_t DY[6] = { 0, 0, 1, -1, 0, 0 };
    static const int8_t DZ[6] = { 0, 0, 0, 0, 1, -1 };

    for (int y = 0; y < 16; ++y) {
        for (int z = 0; z < 16; ++z) {
            uint16_t row = ls.opaque_rows[y][z];
            if (!row) continue;
            for (int x = 0; x < 16; ++x) {
                uint32_t cidx = ((uint32_t)y << 8) | ((uint32_t)z << 4) | (uint32_t)x;
                if (!((row >> x) & 1u)) {
                    in_sec.light_cells[cidx] = ls.cells[cidx];
                    continue;
                }
                uint16_t self_c = ls.cells[cidx];
                uint32_t mr = self_c & 15u, mg = (self_c >> 4) & 15u, mb = (self_c >> 8) & 15u, ms = (self_c >> 12) & 15u;
                for (int d = 0; d < 6; ++d) {
                    int nx = x + DX[d], ny = y + DY[d], nz = z + DZ[d];
                    uint16_t nc = ((uint32_t)nx < 16u && (uint32_t)ny < 16u && (uint32_t)nz < 16u)
                        ? ls.cells[((uint32_t)ny << 8) | ((uint32_t)nz << 4) | (uint32_t)nx]
                        : vx_get_light_world(bx0 + nx, by0 + ny, bz0 + nz);
                    uint32_t cr = nc & 15u, cg = (nc >> 4) & 15u, cb = (nc >> 8) & 15u, cs = (nc >> 12) & 15u;
                    if (cr > mr) mr = cr;
                    if (cg > mg) mg = cg;
                    if (cb > mb) mb = cb;
                    if (cs > ms) ms = cs;
                }
                in_sec.light_cells[cidx] = (uint16_t)(mr | (mg << 4) | (mb << 8) | (ms << 12));
            }
        }
    }

    static _Alignas(64) vf_solid_face_t faces[24576];
    uint64_t anim_mask = 0;
    uint32_t fcnt = vf_mesh_solid_section(&in_sec, faces, 24576u, &anim_mask);

    if (fcnt > 0) {
        if (fcnt <= sec->face_cap) {
            /* reuse SSBO slice */
        } else if (g_face_cursor + fcnt <= VF_VX_MAX_FACES) {
            sec->face_offset = g_face_cursor;
            sec->face_cap    = fcnt;
            g_face_cursor += fcnt;
        } else {
            fcnt = 0;
        }
        if (fcnt > 0) {
            vf_gl_upload_section(gl, (uint32_t)slot_idx, bx0, by0, bz0, faces, sec->face_offset, fcnt);
        }
    }
    sec->face_count = fcnt;
    sec->dirty = 0;
    sec->state = 3;
}

static int aabb_collides(float x, float y, float z) {
    float hw = 0.28f;
    int32_t x0 = (int32_t)floorf(x - hw), x1 = (int32_t)floorf(x + hw);
    int32_t y0 = (int32_t)floorf(y),      y1 = (int32_t)floorf(y + 1.78f);
    int32_t z0 = (int32_t)floorf(z - hw), z1 = (int32_t)floorf(z + hw);
    for (int32_t iy = y0; iy <= y1; ++iy) {
        for (int32_t iz = z0; iz <= z1; ++iz) {
            for (int32_t ix = x0; ix <= x1; ++ix) {
                if (vx_get_block_world(ix, iy, iz) != VF_BLK_AIR) return 1;
            }
        }
    }
    return 0;
}

static void update_raycast(float yaw_deg, float pitch_deg) {
    float yr = yaw_deg * 0.0174532925f;
    float pr = pitch_deg * 0.0174532925f;
    float cp = cosf(pr);
    float dx = -sinf(yr) * cp;
    float dy = -sinf(pr);
    float dz =  cosf(yr) * cp;

    float ox = g_px, oy = g_py + 1.62f, oz = g_pz;
    g_hit_valid = 0;
    int32_t prev_x = (int32_t)floorf(ox), prev_y = (int32_t)floorf(oy), prev_z = (int32_t)floorf(oz);
    for (int step = 1; step <= 160; ++step) {
        float t = (float)step * 0.05f;
        int32_t bx = (int32_t)floorf(ox + dx * t);
        int32_t by = (int32_t)floorf(oy + dy * t);
        int32_t bz = (int32_t)floorf(oz + dz * t);
        if (bx == prev_x && by == prev_y && bz == prev_z) continue;
        if (vx_get_block_world(bx, by, bz) != VF_BLK_AIR) {
            g_hit_valid = 1;
            g_hit_x = bx; g_hit_y = by; g_hit_z = bz;
            g_hit_nx = prev_x - bx; g_hit_ny = prev_y - by; g_hit_nz = prev_z - bz;
            return;
        }
        prev_x = bx; prev_y = by; prev_z = bz;
    }
}

void vf_vx_step(float dt, float fwd, float strafe, int jump, int crouch,
                int toggle_fly, float yaw_deg, float pitch_deg, int render_dist_chunks)
{
    if (!g_inited) vf_vx_init();
    if (toggle_fly) g_fly = (uint8_t)!g_fly;
    if (dt > 0.05f) dt = 0.05f;

    float yr = yaw_deg * 0.0174532925f;
    float fx = -sinf(yr), fz = cosf(yr);
    float rx =  cosf(yr), rz = sinf(yr);

    float move_x = fx * fwd + rx * strafe;
    float move_z = fz * fwd + rz * strafe;
    float mlen = sqrtf(move_x * move_x + move_z * move_z);
    if (mlen > 1.0f) { move_x /= mlen; move_z /= mlen; }

    float speed = g_fly ? 18.0f : 6.2f;
    g_vx = move_x * speed;
    g_vz = move_z * speed;

    if (g_fly) {
        g_vy = ((float)jump - (float)crouch) * 14.0f;
        g_px += g_vx * dt;
        g_py += g_vy * dt;
        g_pz += g_vz * dt;
        g_on_ground = 0;
    } else {
        g_vy -= 26.0f * dt;
        if (jump && g_on_ground) { g_vy = 8.6f; g_on_ground = 0; }

        float ny = g_py + g_vy * dt;
        if (!aabb_collides(g_px, ny, g_pz)) {
            g_py = ny;
            g_on_ground = 0;
        } else {
            if (g_vy < 0.0f) g_on_ground = 1;
            g_vy = 0.0f;
        }
        float nx = g_px + g_vx * dt;
        if (!aabb_collides(nx, g_py, g_pz)) g_px = nx;
        float nz = g_pz + g_vz * dt;
        if (!aabb_collides(g_px, g_py, nz)) g_pz = nz;
    }

    update_raycast(yaw_deg, pitch_deg);

    int32_t pcx = (int32_t)floorf(g_px / 16.0f);
    int32_t pcz = (int32_t)floorf(g_pz / 16.0f);
    if (render_dist_chunks < 2) render_dist_chunks = 2;
    if (render_dist_chunks > 10) render_dist_chunks = 10;

    for (int32_t dz = -render_dist_chunks; dz <= render_dist_chunks; ++dz) {
        for (int32_t dx = -render_dist_chunks; dx <= render_dist_chunks; ++dx) {
            if (dx * dx + dz * dz > render_dist_chunks * render_dist_chunks) continue;
            for (int32_t sy = 0; sy < 6; ++sy) {
                enqueue_section(pcx + dx, sy, pcz + dz);
            }
        }
    }

    /* Mesh up to 24 dirty/generated sections per frame on main GL thread */
    int meshed_now = 0;
    for (uint32_t s = 0; s < g_sec_count && meshed_now < 24; ++s) {
        if (g_secs[s].state >= 2 && g_secs[s].dirty) {
            light_and_mesh_section((int32_t)s);
            meshed_now++;
        }
    }
}

void vf_vx_break_block(void) {
    if (!g_hit_valid) return;
    vx_set_block_world(g_hit_x, g_hit_y, g_hit_z, VF_BLK_AIR);
}

void vf_vx_place_block(void) {
    if (!g_hit_valid) return;
    vx_set_block_world(g_hit_x + g_hit_nx, g_hit_y + g_hit_ny, g_hit_z + g_hit_nz, g_sel_blk);
}

void vf_vx_select_block(uint8_t blk_id) {
    if (blk_id > 0 && blk_id < VF_BLK_COUNT) g_sel_blk = blk_id;
}

void vf_vx_draw(const float vp16[16], float dir_x, float dir_y, float dir_z, float time_of_day, float render_dist_blocks) {
    vf_gl_state_t *gl = vf_world_get_gl_state();
    if (!gl || !gl->initialized || !vp16 || g_sec_count == 0) return;

    float angle = time_of_day * 6.2831853f;
    float sun_y = cosf(angle), sun_x = -sinf(angle), sun_z = 0.25f;
    float sun_dir[3], sun_col[3], sky_col[3];
    if (sun_y > 0.0f) {
        float inv_len = 1.0f / sqrtf(sun_x * sun_x + sun_y * sun_y + sun_z * sun_z);
        sun_dir[0] = sun_x * inv_len; sun_dir[1] = sun_y * inv_len; sun_dir[2] = sun_z * inv_len;
        float elev = fminf(1.0f, sun_y * 2.2f);
        sun_col[0] = 0.65f * elev; sun_col[1] = 0.60f * elev; sun_col[2] = 0.50f * elev;
        sky_col[0] = 0.25f + 0.35f * elev; sky_col[1] = 0.28f + 0.40f * elev; sky_col[2] = 0.35f + 0.42f * elev;
    } else {
        sun_dir[0] = 0.0f; sun_dir[1] = 1.0f; sun_dir[2] = 0.0f;
        sun_col[0] = 0.04f; sun_col[1] = 0.06f; sun_col[2] = 0.12f;
        sky_col[0] = 0.04f; sky_col[1] = 0.05f; sky_col[2] = 0.11f;
    }
    vf_gl_set_sun(gl, sun_dir, sun_col, sky_col);

    float max_d2 = (render_dist_blocks + 32.0f) * (render_dist_blocks + 32.0f);
    uint32_t cmd_cnt = 0;
    for (uint32_t s = 0; s < g_sec_count; ++s) {
        if (g_secs[s].state != 3 || g_secs[s].face_count == 0) continue;
        float dx = (float)(g_secs[s].sx * 16 + 8) - g_px;
        float dy = (float)(g_secs[s].sy * 16 + 8) - g_py;
        float dz = (float)(g_secs[s].sz * 16 + 8) - g_pz;
        if (dx * dx + dy * dy + dz * dz > max_d2) continue;

        g_cmds[cmd_cnt++] = (vf_draw_indirect_cmd_t){
            .count         = g_secs[s].face_count * 6u,
            .instanceCount = 1u,
            .first         = g_secs[s].face_offset * 6u,
            .baseInstance  = s
        };
    }

    if (cmd_cnt > 0) {
        float cam[3] = { g_px, g_py + 1.62f, g_pz };
        float dir[3] = { dir_x, dir_y, dir_z };
        float fog[3] = { sky_col[0] * 0.9f, sky_col[1] * 0.95f, sky_col[2] };
        vf_gl_draw_solid(gl, g_cmds, cmd_cnt, vp16, cam, cam, dir, fog, render_dist_blocks);
    }
}

void vf_vx_get_stats(vf_vx_stats_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    uint32_t meshed = 0, pending = 0;
    for (uint32_t s = 0; s < g_sec_count; ++s) {
        if (g_secs[s].state == 3) meshed++;
        else if (g_secs[s].state < 2) pending++;
    }
    out->active_sections = g_sec_count;
    out->meshed_sections = meshed;
    out->total_faces     = g_face_cursor;
    out->pending_gen     = pending;
    out->player_x        = g_px;
    out->player_y        = g_py;
    out->player_z        = g_pz;
    out->vel_x              = g_vx;
    out->vel_y              = g_vy;
    out->vel_z              = g_vz;
    out->hit_valid       = g_hit_valid;
    out->hit_x           = g_hit_x;
    out->hit_y           = g_hit_y;
    out->hit_z           = g_hit_z;
    out->hit_nx          = g_hit_nx;
    out->hit_ny          = g_hit_ny;
    out->hit_nz          = g_hit_nz;
    out->fly_mode        = g_fly;
    out->on_ground       = g_on_ground;
    out->selected_block  = g_sel_blk;
}
