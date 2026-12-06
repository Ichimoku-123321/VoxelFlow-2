#define _POSIX_C_SOURCE 200809L
#include "vf_render_bench.h"
#include "vf_gl46.h"
#include "vf_render.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BENCH_SECTIONS_X 16
#define BENCH_SECTIONS_Y 4
#define BENCH_SECTIONS_Z 16
#define BENCH_SECTIONS   (BENCH_SECTIONS_X * BENCH_SECTIONS_Y * BENCH_SECTIONS_Z) /* 1024 sections */
#define BENCH_MAX_FACES  2097152u /* 16 MB SSBO */

static vf_gl_state_t           g_gl;
static vf_draw_indirect_cmd_t *g_cmds    = NULL;
static uint32_t                g_cmd_cnt = 0;
static vf_render_bench_stats_t g_stats;
static float                   g_origin_x = 0, g_origin_y = 64, g_origin_z = 0;

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec * 1e-6;
}

static void build_bench_world(void) {
    if (!g_gl.initialized) {
        if (vf_gl_init(&g_gl, BENCH_MAX_FACES, BENCH_SECTIONS, 16, 4) != 0) {
            return;
        }
        /* Upload 4 procedural 16x16 BC1 sprites into GL_TEXTURE_2D_ARRAY */
        uint8_t rgba[16 * 16 * 4];
        for (uint32_t layer = 0; layer < 4; ++layer) {
            for (int y = 0; y < 16; ++y) {
                for (int x = 0; x < 16; ++x) {
                    int idx = (y * 16 + x) * 4;
                    int checker = ((x >> 2) ^ (y >> 2)) & 1;
                    if (layer == 0) {
                        rgba[idx+0] = checker ? 95 : 120; rgba[idx+1] = checker ? 100 : 128; rgba[idx+2] = checker ? 110 : 138;
                    } else if (layer == 1) {
                        rgba[idx+0] = checker ? 88 : 68;  rgba[idx+1] = checker ? 17 : 12;   rgba[idx+2] = checker ? 26 : 18;
                    } else if (layer == 2) {
                        rgba[idx+0] = checker ? 212 : 175; rgba[idx+1] = checker ? 175 : 140; rgba[idx+2] = checker ? 55 : 40;
                    } else {
                        rgba[idx+0] = checker ? 60 : 48;  rgba[idx+1] = checker ? 120 : 95;  rgba[idx+2] = checker ? 90 : 75;
                    }
                    rgba[idx+3] = 255;
                }
            }
            vf_gl_upload_sprite_bc1(&g_gl, layer, rgba, 16, 16);
        }
    }

    if (!g_cmds) {
        g_cmds = (vf_draw_indirect_cmd_t *)malloc(sizeof(vf_draw_indirect_cmd_t) * BENCH_SECTIONS);
    }

    vf_section_input_t *sec = (vf_section_input_t *)aligned_alloc(64, sizeof(vf_section_input_t));
    vf_solid_face_t *faces = (vf_solid_face_t *)malloc(sizeof(vf_solid_face_t) * 24576u);
    if (!sec || !faces) { free(sec); free(faces); return; }

    double t0 = now_ms();
    uint32_t face_cursor = 0;
    uint32_t sec_id = 0;
    int ox0 = ((int)g_origin_x / 16) * 16 - (BENCH_SECTIONS_X * 16) / 2;
    int oy0 = (int)g_origin_y + 6;
    int oz0 = ((int)g_origin_z / 16) * 16 - (BENCH_SECTIONS_Z * 16) / 2;

    for (int sy = 0; sy < BENCH_SECTIONS_Y; ++sy) {
        for (int sz = 0; sz < BENCH_SECTIONS_Z; ++sz) {
            for (int sx = 0; sx < BENCH_SECTIONS_X; ++sx) {
                /* Checkerboard / pillar stress-test pattern inside 16x16x16 padded section */
                memset(sec, 0, sizeof(vf_section_input_t));
                for (int y = 0; y < 16; ++y) {
                    for (int x = 0; x < 16; ++x) {
                        uint32_t mask = 0u;
                        for (int z = 0; z < 16; ++z) {
                            int solid = ((x & 3) == 0 && (z & 3) == 0) || (y == 0 && ((x + z) & 1) == 0);
                            if (solid) {
                                uint16_t tex = (uint16_t)(((sx + sz + sy + (y >> 2)) & 3) + 1);
                                sec->block_tex[y + 1][x + 1][z + 1] = tex;
                                mask |= (1u << (z + 1));
                            }
                            sec->light_cells[(y << 8) | (z << 4) | x] = 0xEEEFu;
                        }
                        sec->opaque_x[y + 1][x + 1] = mask;
                    }
                }

                uint64_t anim_mask = 0u;
                uint32_t fcnt = vf_mesh_solid_section(sec, faces, 24576u, &anim_mask);
                if (face_cursor + fcnt <= BENCH_MAX_FACES) {
                    vf_gl_upload_section(&g_gl, sec_id,
                                         ox0 + sx * 16, oy0 + sy * 16, oz0 + sz * 16,
                                         faces, face_cursor, fcnt);
                    g_cmds[sec_id] = (vf_draw_indirect_cmd_t){
                        .count         = fcnt * 6u,
                        .instanceCount = 1u,
                        .first         = face_cursor * 6u,
                        .baseInstance  = sec_id
                    };
                    face_cursor += fcnt;
                    sec_id++;
                }
            }
        }
    }
    double t1 = now_ms();

    free(sec);
    free(faces);

    g_cmd_cnt = sec_id;
    g_stats.section_count = sec_id;
    g_stats.total_faces   = face_cursor;
    g_stats.mesh_time_ms  = (float)(t1 - t0);
    g_stats.vram_ssbo_mb  = (float)((double)face_cursor * sizeof(vf_solid_face_t)) / (1024.0f * 1024.0f);
}

int vf_render_bench_toggle(float origin_x, float origin_y, float origin_z) {
    g_stats.enabled = !g_stats.enabled;
    if (g_stats.enabled) {
        g_origin_x = origin_x;
        g_origin_y = origin_y;
        g_origin_z = origin_z;
        g_cmd_cnt  = 0; /* Rebuild on next render thread frame */
    }
    return g_stats.enabled;
}

int vf_render_bench_is_enabled(void) {
    return g_stats.enabled;
}

void vf_render_bench_draw(const float vp16[16], float cam_x, float cam_y, float cam_z,
                          float dir_x, float dir_y, float dir_z)
{
    if (!g_stats.enabled || !vp16) return;
    if (g_cmd_cnt == 0) build_bench_world();
    if (g_cmd_cnt == 0) return;

    double t0 = now_ms();
    float cam[3]   = { cam_x, cam_y, cam_z };
    float dir[3]   = { dir_x, dir_y, dir_z };
    float fog[3]   = { 0.08f, 0.09f, 0.12f };
    vf_gl_draw_solid(&g_gl, g_cmds, g_cmd_cnt, vp16, cam, cam, dir, fog, 192.0f);
    double t1 = now_ms();
    g_stats.last_draw_ms = (float)(t1 - t0);
}

void vf_render_bench_get_stats(vf_render_bench_stats_t *out) {
    if (out) *out = g_stats;
}
