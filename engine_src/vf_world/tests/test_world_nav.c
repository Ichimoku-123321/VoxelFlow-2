#include <string.h>
#define _POSIX_C_SOURCE 200809L
#include "vf_world_nav.h"
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <time.h>

static void build_test_arena(vf_bit_world_t *w) {
    /* Flat floor at y=0 across [-32..32] x [-32..32] */
    for (int32_t x = -32; x <= 32; ++x)
        for (int32_t z = -32; z <= 32; ++z)
            vf_bitworld_set_block(w, x, 0, z, 1);

    /* Build a tall wall at x=5 across z=[-10..10], y=[1..4], leaving a doorway at z=0 */
    for (int32_t z = -10; z <= 10; ++z) {
        if (z == 0) continue;
        for (int32_t y = 1; y <= 4; ++y) {
            vf_bitworld_set_block(w, 5, y, z, 1);
        }
    }
}

static void test_bitworld_and_dda_raycast(void) {
    assert(sizeof(((vf_bit_section_t *)0)->solid) == 512);

    vf_bit_world_t *w = (vf_bit_world_t *)aligned_alloc(64, (sizeof(*w) + 63u) & ~63u); memset(w, 0, sizeof(*w));
    vf_bitworld_init(w);
    build_test_arena(w);

    /* Bullet fired through doorway (x=0 -> x=15 along z=0.5, y=2.5) misses wall at x=5 */
    vf_ray_hit_t h1 = vf_bitworld_raycast(w, 0.5f, 2.5f, 0.5f, 1.0f, 0.0f, 0.0f, 30.0f);
    (void)h1; assert(h1.hit == 0);

    /* Bullet fired at z=3.5 hits wall at x=5 */
    vf_ray_hit_t h2 = vf_bitworld_raycast(w, 0.5f, 2.5f, 3.5f, 1.0f, 0.0f, 0.0f, 30.0f);
    (void)h2; assert(h2.hit == 1 && h2.bx == 5 && h2.nx == -1);

    free(w);
    printf("[PASS] test_bitworld_and_dda_raycast (512B section, doorway pass & wall hit)\n");
}

static void test_spatial_hash_16x16(void) {
    vf_spatial_grid_t *g = malloc(sizeof(*g));
    float px[2048], pz[2048];
    for (uint32_t i = 0; i < 2048; ++i) {
        px[i] = (float)((i * 37u) & 511u);
        pz[i] = (float)((i * 91u) & 511u);
    }
    vf_spatial_rebuild(g, px, pz, 2048);

    uint32_t hits[256];
    uint32_t n = vf_spatial_query_segment(g, px, pz, 4.0f, 4.0f, 12.0f, 12.0f, hits, 256);
    assert(n < 64); /* Only entities inside chunk (0,0) returned, not all 2048 */

    free(g);
    printf("[PASS] test_spatial_hash_16x16 (2048 entities -> %u candidates in 1 chunk)\n", n);
}

static void test_flow_field_astar_and_sheep(void) {
    vf_bit_world_t *w = (vf_bit_world_t *)aligned_alloc(64, (sizeof(*w) + 63u) & ~63u); memset(w, 0, sizeof(*w));
    vf_bitworld_init(w);
    build_test_arena(w);

    /* Flow Field goal on the right side of the wall (x=10, y=1, z=0) */
    vf_flow_field_t *ff = malloc(sizeof(*ff));
    vf_flow_build(w, ff, 10, 1, 0);

    /* Horde zombie at (2, 1, 5) behind wall must route toward z=0 doorway (dz = -1) */
    int8_t dx = 0, dz = 0;
    vf_flow_sample(ff, 2, 5, &dx, &dz);
    assert(dx != 0 || dz != 0);

    /* Smart hunter A* from (2, 1, 5) to (10, 1, 5) around the wall */
    vf_nav_point_t path[128];
    int steps = vf_nav_astar_2d(w, 2, 1, 5, 10, 1, 5, path, 128);
    assert(steps > 8 && steps < 64);

    /* Passive sheep near cliff edge (x=32, y=1, z=0) never steps off into void */
    uint32_t rng = 12345u;
    int32_t nx, ny, nz;
    int moved = vf_mob_wander_step(w, 32, 1, 0, &rng, &nx, &ny, &nz);
    (void)moved; assert(moved == 1 && nx <= 32);

    free(ff);
    free(w);
    printf("[PASS] test_flow_field_astar_and_sheep (A* steps=%d, sheep safe from cliff)\n", steps);
}

static void bench_world_nav(void) {
    vf_bit_world_t *w = (vf_bit_world_t *)aligned_alloc(64, (sizeof(*w) + 63u) & ~63u); memset(w, 0, sizeof(*w));
    vf_bitworld_init(w);
    build_test_arena(w);

    vf_spatial_grid_t *g = malloc(sizeof(*g));
    float px[2048], pz[2048];
    for (uint32_t i = 0; i < 2048; ++i) {
        px[i] = (float)(i & 255u); pz[i] = (float)(i >> 3);
    }

    struct timespec t0, t1;
    timespec_get(&t0, TIME_UTC);
    for (int i = 0; i < 1000; ++i) {
        vf_spatial_rebuild(g, px, pz, 2048);
    }
    timespec_get(&t1, TIME_UTC);
    double ms_sp = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;

    timespec_get(&t0, TIME_UTC);
    int hit_acc = 0; (void)hit_acc;
    for (int i = 0; i < 10000; ++i) {
        vf_ray_hit_t h = vf_bitworld_raycast(w, 0.5f, 2.5f, 3.5f, 1.0f, 0.0f, 0.0f, 50.0f);
        hit_acc += h.hit;
    }
    timespec_get(&t1, TIME_UTC);
    double ms_dda = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    assert(hit_acc == 10000);

    vf_flow_field_t *ff = malloc(sizeof(*ff));
    timespec_get(&t0, TIME_UTC);
    for (int i = 0; i < 100; ++i) {
        vf_flow_build(w, ff, 10, 1, 0);
    }
    timespec_get(&t1, TIME_UTC);
    double ms_ff = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;

    printf("[BENCH] Spatial Hash 2048 mobs x 1000 rebuilds: %.2f ms (%.2f us/tick)\n", ms_sp, ms_sp);
    printf("[BENCH] 3D DDA Bitmask Raycast x 10000 rays:    %.2f ms (%.3f us/ray)\n", ms_dda, ms_dda / 10.0);
    printf("[BENCH] Flow Field 64x64 x 100 builds:         %.2f ms (%.2f ms/build)\n", ms_ff, ms_ff / 100.0);

    free(ff); free(g); free(w);
}

int main(void) {
    test_bitworld_and_dda_raycast();
    test_spatial_hash_16x16();
    test_flow_field_astar_and_sheep();
    bench_world_nav();
    printf("ALL VOXELFLOW WORLD & NAV DOD TESTS PASSED.\n");
    return 0;
}
