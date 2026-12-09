#include "vf_world_render.h"
#include "vf_gl46.h"
#include "vf_vk_backend.h"
#include "vf_render.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

_Static_assert(offsetof(vf_section_input_t, block_tex) == 0, "block_tex offset");
_Static_assert(offsetof(vf_section_input_t, opaque_x) == 11712, "opaque_x offset");
_Static_assert(offsetof(vf_section_input_t, light_cells) == 13056, "light_cells offset");
_Static_assert(sizeof(vf_section_input_t) == 21248, "vf_section_input_t size");

typedef struct world_sec_slot {
    uint64_t key;
    int32_t  sx, sy, wz_sec;
    int32_t  wx, wy, wz;
    uint32_t face_offset;
    uint32_t face_count;
    uint32_t face_cap;
    uint16_t occ_rows[16][16]; /* [y][z], bit x = 1 if opaque (512 bytes/section) */
    uint8_t  valid;
    uint8_t  dirty;
} world_sec_slot_t;

static vf_gl_state_t           g_wgl;
static world_sec_slot_t        g_slots[VF_WORLD_MAX_SECTIONS];
static int32_t                 g_hash_table[VF_WORLD_HASH_CAP];
static vf_draw_indirect_cmd_t  g_cmds[VF_WORLD_MAX_SECTIONS];
static uint32_t                g_occ_grid[262144]; /* 256 x 128 x 256 bits = 1 MB */
static int32_t                 g_occ_sec_ox = 0x7FFFFFFF;
static int32_t                 g_occ_sec_oy = 0x7FFFFFFF;
static int32_t                 g_occ_sec_oz = 0x7FFFFFFF;
static int                     g_occ_dirty  = 1;
static uint32_t                g_sec_count  = 0;
static uint32_t                g_face_cursor = 0;
static int                     g_map_inited = 0;

static uint64_t pack_sec_key(int32_t sx, int32_t sy, int32_t sz) {
    uint64_t ux = (uint64_t)(sx & 0x1FFFFF);
    uint64_t uy = (uint64_t)(sy & 0x3FF);
    uint64_t uz = (uint64_t)(sz & 0x1FFFFF);
    return (ux << 31) | (uy << 21) | uz | (1ULL << 63);
}

static uint32_t hash_key(uint64_t k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    return (uint32_t)(k & (VF_WORLD_HASH_CAP - 1u));
}

static void ensure_map_init(void) {
    if (!g_map_inited) {
        memset(g_slots, 0, sizeof(g_slots));
        for (uint32_t i = 0; i < VF_WORLD_HASH_CAP; ++i) g_hash_table[i] = -1;
        g_sec_count = 0;
        g_face_cursor = 0;
        g_occ_sec_ox = 0x7FFFFFFF;
        g_occ_dirty = 1;
        g_map_inited = 1;
    }
}

static int32_t find_slot(int32_t sx, int32_t sy, int32_t sz) {
    ensure_map_init();
    uint64_t key = pack_sec_key(sx, sy, sz);
    uint32_t idx = hash_key(key);
    for (uint32_t probe = 0; probe < VF_WORLD_HASH_CAP; ++probe) {
        int32_t s = g_hash_table[idx];
        if (s < 0) return -1;
        if (g_slots[s].key == key) return s;
        idx = (idx + 1u) & (VF_WORLD_HASH_CAP - 1u);
    }
    return -1;
}

int vf_world_gl_init(uint32_t tex_size, uint32_t tex_layers) {
    ensure_map_init();
    if (g_wgl.initialized) return 0;
    return vf_gl_init(&g_wgl, VF_WORLD_MAX_FACES, VF_WORLD_MAX_SECTIONS, tex_size, tex_layers);
}

int vf_world_gl_upload_sprite_bc1(uint32_t layer, const uint8_t *rgba, uint32_t w, uint32_t h) {
    if (!rgba) return -1;
    if (vf_vk_is_active()) return vf_vk_upload_sprite_rgba(layer, rgba, w, h);
    if (!g_wgl.initialized) return -1;
    return vf_gl_upload_sprite_bc1(&g_wgl, layer, rgba, w, h);
}

void vf_world_gl_reset(void) {
    memset(g_slots, 0, sizeof(g_slots));
    for (uint32_t i = 0; i < VF_WORLD_HASH_CAP; ++i) g_hash_table[i] = -1;
    g_sec_count = 0;
    g_face_cursor = 0;
    g_occ_sec_ox = 0x7FFFFFFF;
    g_occ_dirty = 1;
    g_map_inited = 1;
}

int vf_world_has_section(int32_t sx, int32_t sy, int32_t sz) {
    int32_t s = find_slot(sx, sy, sz);
    return (s >= 0 && g_slots[s].valid && !g_slots[s].dirty) ? 1 : 0;
}

void vf_world_invalidate_section(int32_t sx, int32_t sy, int32_t sz) {
    int32_t s = find_slot(sx, sy, sz);
    if (s >= 0) {
        g_slots[s].dirty = 1;
    }
}

static void solve_section_light_c11(const vf_section_input_t *in_sec, vf_section_input_t *out_sec,
                                    uint16_t out_occ_rows[16][16])
{
    static _Alignas(64) vf_light_section_t ls;
    vf_light_clear(&ls);
    memset(out_occ_rows, 0, 16 * 16 * sizeof(uint16_t));

    for (uint32_t y = 0; y < 16; ++y) {
        for (uint32_t x = 0; x < 16; ++x) {
            uint32_t col = in_sec->opaque_x[y + 1u][x + 1u];
            for (uint32_t z = 0; z < 16; ++z) {
                if ((col >> (z + 1u)) & 1u) {
                    out_occ_rows[y][z] |= (uint16_t)(1u << x);
                }
            }
        }
        for (uint32_t z = 0; z < 16; ++z) {
            ls.opaque_rows[y][z] = out_occ_rows[y][z];
        }
    }

    /* Seed emitters & open sky cells from packed light_cells, then run C11 3D Flood-Fill */
    memcpy(ls.cells, in_sec->light_cells, sizeof(ls.cells));
    vf_light_solve_floodfill(&ls);

    /* Copy solved air/border light onto opaque surface voxels (max of 6 transparent neighbors) */
    memcpy(out_sec->block_tex, in_sec->block_tex, sizeof(out_sec->block_tex));
    memcpy(out_sec->opaque_x, in_sec->opaque_x, sizeof(out_sec->opaque_x));

    static const int8_t DX[6] = { 1, -1, 0, 0, 0, 0 };
    static const int8_t DY[6] = { 0, 0, 1, -1, 0, 0 };
    static const int8_t DZ[6] = { 0, 0, 0, 0, 1, -1 };

    for (uint32_t y = 0; y < 16; ++y) {
        for (uint32_t z = 0; z < 16; ++z) {
            uint16_t row = out_occ_rows[y][z];
            if (row == 0) continue;
            for (uint32_t x = 0; x < 16; ++x) {
                uint32_t cidx = (y << 8) | (z << 4) | x;
                if (!((row >> x) & 1u)) {
                    out_sec->light_cells[cidx] = ls.cells[cidx];
                    continue;
                }
                uint32_t mr = 0, mg = 0, mb = 0, ms = 0;
                uint16_t self_c = in_sec->light_cells[cidx];
                mr = self_c & 15u; mg = (self_c >> 4) & 15u;
                mb = (self_c >> 8) & 15u; ms = (self_c >> 12) & 15u;

                for (int d = 0; d < 6; ++d) {
                    int nx = (int)x + DX[d];
                    int ny = (int)y + DY[d];
                    int nz = (int)z + DZ[d];
                    if ((uint32_t)nx < 16u && (uint32_t)ny < 16u && (uint32_t)nz < 16u) {
                        if (!((out_occ_rows[ny][nz] >> nx) & 1u)) {
                            uint16_t nc = ls.cells[((uint32_t)ny << 8) | ((uint32_t)nz << 4) | (uint32_t)nx];
                            uint32_t cr = nc & 15u, cg = (nc >> 4) & 15u, cb = (nc >> 8) & 15u, cs = (nc >> 12) & 15u;
                            if (cr > mr) mr = cr;
                            if (cg > mg) mg = cg;
                            if (cb > mb) mb = cb;
                            if (cs > ms) ms = cs;
                        }
                    } else {
                        /* Section border open to neighbor section: inherit neighbor-side sky if transparent */
                        if (!((in_sec->opaque_x[(uint32_t)(ny + 1)][(uint32_t)(nx + 1)] >> (uint32_t)(nz + 1)) & 1u)) {
                            uint32_t cs = (ls.cells[cidx] >> 12) & 15u;
                            if (d == 4 && ms < 15u) cs = 15u; /* Open top face */
                            if (cs > ms) ms = cs;
                        }
                    }
                }
                out_sec->light_cells[cidx] = (uint16_t)(mr | (mg << 4) | (mb << 8) | (ms << 12));
            }
        }
    }
}

int vf_world_mesh_and_upload(int32_t sx, int32_t sy, int32_t sz, const uint8_t *packed_input_buf) {
    if (!g_wgl.initialized || !packed_input_buf) return -1;
    ensure_map_init();

    const vf_section_input_t *in_sec = (const vf_section_input_t *)packed_input_buf;
    static _Alignas(64) vf_section_input_t lit_sec;
    uint16_t occ_rows[16][16];
    solve_section_light_c11(in_sec, &lit_sec, occ_rows);

    static _Alignas(64) vf_solid_face_t faces[24576];
    uint64_t anim_mask = 0;
    uint32_t fcnt = vf_mesh_solid_section(&lit_sec, faces, 24576u, &anim_mask);

    int32_t slot = find_slot(sx, sy, sz);
    if (slot < 0) {
        if (g_sec_count >= VF_WORLD_MAX_SECTIONS) return -2;
        slot = (int32_t)(g_sec_count++);
        uint64_t key = pack_sec_key(sx, sy, sz);
        uint32_t idx = hash_key(key);
        while (g_hash_table[idx] >= 0) {
            idx = (idx + 1u) & (VF_WORLD_HASH_CAP - 1u);
        }
        g_hash_table[idx] = slot;
        g_slots[slot].key      = key;
        g_slots[slot].sx       = sx;
        g_slots[slot].sy       = sy;
        g_slots[slot].wz_sec   = sz;
        g_slots[slot].wx       = sx * 16;
        g_slots[slot].wy       = sy * 16;
        g_slots[slot].wz       = sz * 16;
        g_slots[slot].face_cap = 0;
    }

    memcpy(g_slots[slot].occ_rows, occ_rows, sizeof(occ_rows));
    g_occ_dirty = 1;

    if (fcnt > 0) {
        if (fcnt <= g_slots[slot].face_cap) {
            /* Reuse existing GPU SSBO slice */
        } else if (g_face_cursor + fcnt <= VF_WORLD_MAX_FACES) {
            g_slots[slot].face_offset = g_face_cursor;
            g_slots[slot].face_cap    = fcnt;
            g_face_cursor += fcnt;
        } else {
            return -3;
        }
        vf_gl_upload_section(&g_wgl, (uint32_t)slot,
                             g_slots[slot].wx, g_slots[slot].wy, g_slots[slot].wz,
                             faces, g_slots[slot].face_offset, fcnt);
    }

    g_slots[slot].face_count = fcnt;
    g_slots[slot].valid      = 1;
    g_slots[slot].dirty      = 0;
    return (int)fcnt;
}

static void rebuild_and_upload_occ_grid(int32_t ox_sec, int32_t oy_sec, int32_t oz_sec) {
    memset(g_occ_grid, 0, sizeof(g_occ_grid));
    for (uint32_t sy = 0; sy < 8u; ++sy) {
        for (uint32_t sz = 0; sz < 16u; ++sz) {
            for (uint32_t sx = 0; sx < 16u; ++sx) {
                int32_t slot = find_slot(ox_sec + (int32_t)sx, oy_sec + (int32_t)sy, oz_sec + (int32_t)sz);
                if (slot < 0 || !g_slots[slot].valid) continue;

                uint32_t word_x_idx = sx >> 1u;
                uint32_t shift_x    = (sx & 1u) * 16u;
                for (uint32_t ly = 0; ly < 16u; ++ly) {
                    uint32_t gy = sy * 16u + ly;
                    for (uint32_t lz = 0; lz < 16u; ++lz) {
                        uint16_t r = g_slots[slot].occ_rows[ly][lz];
                        if (r != 0) {
                            uint32_t gz = sz * 16u + lz;
                            g_occ_grid[(gy * 256u + gz) * 8u + word_x_idx] |= ((uint32_t)r << shift_x);
                        }
                    }
                }
            }
        }
    }
    int32_t occ_org[3] = { ox_sec * 16, oy_sec * 16, oz_sec * 16 };
    vf_gl_upload_occ(&g_wgl, occ_org, g_occ_grid, 262144u);
    g_occ_sec_ox = ox_sec;
    g_occ_sec_oy = oy_sec;
    g_occ_sec_oz = oz_sec;
    g_occ_dirty  = 0;
}

void vf_world_draw_solid(const float vp16[16], float cam_x, float cam_y, float cam_z,
                         float dir_x, float dir_y, float dir_z,
                         float fog_r, float fog_g, float fog_b,
                         float time_of_day, float render_dist_blocks)
{
    if (!g_wgl.initialized || !vp16 || g_sec_count == 0) return;

    int32_t cur_ox = ((int32_t)floorf(cam_x / 16.0f)) - 8;
    int32_t cur_oy = ((int32_t)floorf(cam_y / 16.0f)) - 4;
    int32_t cur_oz = ((int32_t)floorf(cam_z / 16.0f)) - 8;
    (void)cur_ox; (void)cur_oy; (void)cur_oz; (void)rebuild_and_upload_occ_grid;

    /* Compute sun/moon direction & sky color from MC time_of_day (0.0 = noon, 0.5 = midnight) */
    float angle = time_of_day * 6.2831853f;
    float sun_y = cosf(angle);
    float sun_x = -sinf(angle);
    float sun_z = 0.25f;

    float sun_dir[3], sun_col[3], sky_col[3];
    if (sun_y > 0.0f) {
        float inv_len = 1.0f / sqrtf(sun_x * sun_x + sun_y * sun_y + sun_z * sun_z);
        sun_dir[0] = sun_x * inv_len;
        sun_dir[1] = sun_y * inv_len;
        sun_dir[2] = sun_z * inv_len;
        float elev = fminf(1.0f, sun_y * 2.2f);
        float sunset = 1.0f - elev;
        sun_col[0] = (0.65f + 0.20f * sunset) * elev;
        sun_col[1] = (0.60f - 0.15f * sunset) * elev;
        sun_col[2] = (0.50f - 0.25f * sunset) * elev;
        sky_col[0] = 0.20f + 0.35f * elev;
        sky_col[1] = 0.22f + 0.40f * elev;
        sky_col[2] = 0.28f + 0.44f * elev;
    } else {
        float moon_y = -sun_y;
        float moon_x = -sun_x;
        float inv_len = 1.0f / sqrtf(moon_x * moon_x + moon_y * moon_y + sun_z * sun_z);
        sun_dir[0] = moon_x * inv_len;
        sun_dir[1] = moon_y * inv_len;
        sun_dir[2] = sun_z * inv_len;
        float elev = fminf(1.0f, moon_y * 2.0f);
        sun_col[0] = 0.05f * elev;
        sun_col[1] = 0.07f * elev;
        sun_col[2] = 0.14f * elev;
        sky_col[0] = 0.03f;
        sky_col[1] = 0.04f;
        sky_col[2] = 0.09f;
    }
    vf_gl_set_sun(&g_wgl, sun_dir, sun_col, sky_col);

    float max_d2 = (render_dist_blocks + 32.0f) * (render_dist_blocks + 32.0f);
    uint32_t cmd_cnt = 0;

    for (uint32_t s = 0; s < g_sec_count; ++s) {
        if (!g_slots[s].valid || g_slots[s].face_count == 0) continue;
        float dx = (float)g_slots[s].wx + 8.0f - cam_x;
        float dy = (float)g_slots[s].wy + 8.0f - cam_y;
        float dz = (float)g_slots[s].wz + 8.0f - cam_z;
        if (dx * dx + dy * dy + dz * dz > max_d2) continue;

        g_cmds[cmd_cnt++] = (vf_draw_indirect_cmd_t){
            .count         = g_slots[s].face_count * 6u,
            .instanceCount = 1u,
            .first         = g_slots[s].face_offset * 6u,
            .baseInstance  = s
        };
    }

    if (cmd_cnt > 0) {
        float cam[3] = { cam_x, cam_y, cam_z };
        float dir[3] = { dir_x, dir_y, dir_z };
        float fog[3] = { fog_r, fog_g, fog_b };
        vf_gl_draw_solid(&g_wgl, g_cmds, cmd_cnt, vp16, cam, cam, dir, fog, render_dist_blocks);
    }
}

uint32_t vf_world_get_section_count(void) { return g_sec_count; }
uint32_t vf_world_get_face_count(void)    { return g_face_cursor; }

struct vf_gl_state *vf_world_get_gl_state(void) { return &g_wgl; }
