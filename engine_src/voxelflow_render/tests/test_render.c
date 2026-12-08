#define _POSIX_C_SOURCE 200809L
#include "vf_render.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <time.h>

static void test_bitmask_solid_mesher(void) {
    assert(sizeof(vf_solid_face_t) == 8);
    assert(sizeof(vf_generic_vertex_t) == 14);

    vf_section_input_t *sec = (vf_section_input_t *)aligned_alloc(64, (sizeof(*sec) + 63u) & ~63u); memset(sec, 0, sizeof(*sec));
    /* Build a solid 2x2x2 cube at [1..2][1..2][1..2] -> 2*2*6 = 24 outer faces! */
    for (uint32_t y = 1; y <= 2; ++y) {
        for (uint32_t x = 1; x <= 2; ++x) {
            for (uint32_t z = 1; z <= 2; ++z) {
                sec->block_tex[y][x][z] = 10; /* layer 9 */
                sec->opaque_x[y][x] |= (1u << z);
            }
        }
    }

    vf_solid_face_t faces[64];
    uint64_t anim_mask = 0;
    uint32_t count = vf_mesh_solid_section(sec, faces, 64, &anim_mask);
    assert(count == 24);
    assert(anim_mask != 0);

    free(sec);
    printf("[PASS] test_bitmask_solid_mesher (2x2x2 cube -> %u 8-byte faces)\n", count);
}

static void test_generic_pack_and_frustum(void) {
    float pos[12] = { 0,0,0, 1,0,0, 1,1,0, 0,1,0 };
    float uv[8]   = { 0,0, 1,0, 1,1, 0,1 };
    vf_generic_vertex_t out[4];
    vf_pack_generic_quad(pos, uv, 42, 0xF123, out);
    assert(out[2].x == 1024 && out[2].y == 1024 && out[2].tex_layer == 42);

    vf_frustum_planes_t f;
    /* Simple z >= 0 plane on plane 0, others always pass */
    memset(&f, 0, sizeof(f));
    f.p[0][2] = 1.0f; f.p[0][3] = 0.0f;
    assert(vf_frustum_test_section(&f, 0, 0, -20.0f) == 0);
    assert(vf_frustum_test_section(&f, 0, 0,  -5.0f) == 1);

    printf("[PASS] test_generic_pack_and_frustum\n");
}

static void test_colored_3d_floodfill_light(void) {
    vf_light_section_t *ls = (vf_light_section_t *)aligned_alloc(64, (sizeof(*ls) + 63u) & ~63u); memset(ls, 0, sizeof(*ls));
    vf_light_clear(ls);

    /* Put an opaque wall at x = 4 (except hole at y=2, z=2) */
    for (uint32_t y = 0; y < 16; ++y) {
        for (uint32_t z = 0; z < 16; ++z) {
            if (!(y == 2 && z == 2)) {
                ls->opaque_rows[y][z] |= (1u << 4);
            }
        }
    }

    /* Red torch at (2, 2, 2) and Blue lantern at (6, 2, 2) */
    vf_light_add_emitter(ls, 2, 2, 2, 15, 0, 0, 0);
    vf_light_add_emitter(ls, 6, 2, 2, 0, 0, 15, 0);
    vf_light_solve_floodfill(ls);

    /* At the doorway (4, 2, 2): both Red and Blue meet -> R=13, B=13! */
    uint16_t door = ls->cells[(2u << 8) | (2u << 4) | 4u];
    uint32_t r = door & 15u, b = (door >> 8) & 15u;
    assert(r == 13 && b == 13);

    free(ls);
    printf("[PASS] test_colored_3d_floodfill_light (doorway R=%u, B=%u)\n", r, b);
}

static void bench_bc1_and_mesher(void) {
    /* 1. Compress 1024 textures of 32x32 RGBA8 -> BC1 */
    uint8_t *rgba = malloc(32 * 32 * 4);
    uint8_t *bc1  = malloc(512);
    for (int i = 0; i < 32 * 32 * 4; ++i) rgba[i] = (uint8_t)(i * 17);

    struct timespec t0, t1;
    timespec_get(&t0, TIME_UTC);
    size_t total_out = 0;
    for (int i = 0; i < 1024; ++i) {
        total_out += vf_compress_rgba_to_bc1(rgba, 32, 32, bc1);
    }
    timespec_get(&t1, TIME_UTC);
    double ms_bc1 = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    assert(total_out == 1024u * 512u); /* 4 MB RGBA8 -> 512 KB BC1 (8:1) */
    (void)total_out;

    /* 2. Mesh 1000 checkerboard 16x16x16 sections */
    vf_section_input_t *sec = (vf_section_input_t *)aligned_alloc(64, (sizeof(*sec) + 63u) & ~63u); memset(sec, 0, sizeof(*sec));
    for (uint32_t y = 1; y <= 16; ++y)
        for (uint32_t x = 1; x <= 16; ++x)
            for (uint32_t z = 1; z <= 16; ++z)
                if (((x + y + z) & 1u) == 0u) {
                    sec->block_tex[y][x][z] = 1;
                    sec->opaque_x[y][x] |= (1u << z);
                }

    vf_solid_face_t *faces = malloc(24576 * sizeof(vf_solid_face_t));
    uint64_t anim = 0;
    uint32_t fcount = 0;

    timespec_get(&t0, TIME_UTC);
    for (int i = 0; i < 1000; ++i) {
        fcount = vf_mesh_solid_section(sec, faces, 24576, &anim);
    }
    timespec_get(&t1, TIME_UTC);
    double ms_mesh = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;

    printf("[BENCH] BC1 1024x(32x32) 8:1 compression: %.2f ms (4096 KB -> 512 KB)\n", ms_bc1);
    printf("[BENCH] Bitmask Mesher 1000x(16^3 checkerboard, %u faces): %.2f ms (%.2f us/section)\n",
           fcount, ms_mesh, ms_mesh);

    free(faces); free(sec); free(rgba); free(bc1);
}

int main(void) {
    test_bitmask_solid_mesher();
    test_generic_pack_and_frustum();
    test_colored_3d_floodfill_light();
    bench_bc1_and_mesher();
    printf("ALL VOXELFLOW RENDER DOD TESTS PASSED.\n");
    return 0;
}
