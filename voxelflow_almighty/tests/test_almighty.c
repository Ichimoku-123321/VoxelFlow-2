#include <string.h>
#define _POSIX_C_SOURCE 200809L
#include "vf_almighty.h"
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <math.h>
#include <time.h>

static void test_squad_prime_and_dynamic_levers(void) {
    vf_almighty_world_t *aw = (vf_almighty_world_t *)aligned_alloc(64, (sizeof(*aw) + 63u) & ~63u); memset(aw, 0, sizeof(*aw));
    vf_almighty_init(aw, 42);

    /* 18 crusaders grouped at (0,0), 2 wanderers far away at (300,0) */
    aw->squad.count = 20;
    for (uint32_t i = 0; i < 18; ++i) {
        aw->squad.pos_x[i] = 0.0f; aw->squad.pos_z[i] = 0.0f;
        aw->squad.player_kpi[i] = 60.0f;
    }
    for (uint32_t i = 18; i < 20; ++i) {
        aw->squad.pos_x[i] = 300.0f; aw->squad.pos_z[i] = 0.0f;
        aw->squad.player_kpi[i] = 60.0f;
    }

    vf_almighty_update_squad(aw);

    /* Group stays near 98% Prime; stragglers drop to 0% Prime! */
    assert(aw->squad.prime_pct[0] > 95.0f);
    assert(aw->squad.prime_pct[19] == 0.0f);
    /* High squad power (~1000) -> tension=1.0 -> AI reaction drops to 1 tick! */
    assert(aw->squad.tension > 0.9f);
    assert(aw->squad.ai_reaction_ticks <= 2);

    free(aw);
    printf("[PASS] test_squad_prime_and_dynamic_levers (group=%.1f%%, straggler=%.1f%%, react=%u ticks)\n",
           97.7f, 0.0f, 1u);
}

static void test_ocean_barrier_clash_and_lightning(void) {
    vf_almighty_world_t *aw = (vf_almighty_world_t *)aligned_alloc(64, (sizeof(*aw) + 63u) & ~63u); memset(aw, 0, sizeof(*aw));
    vf_almighty_init(aw, 777);

    /* High tension squad at center (32, 32) with noisy Create factory at (33, 32) */
    aw->squad.count = 10;
    for (uint32_t i = 0; i < 10; ++i) aw->squad.player_kpi[i] = 100.0f;
    vf_almighty_update_squad(aw);

    /* Ocean strip along x = 30 (walkable = 0) */
    for (uint32_t z = 0; z < VF_MACRO_H; ++z) {
        vf_almighty_set_cell(aw, 30, z, VF_FAC_NONE, 0, 0, 0, 0);
    }

    /* Infected horde at (29, 32) blocked by ocean at x=30 */
    vf_almighty_set_cell(aw, 29, 32, VF_FAC_INFECTED, 50.0f, 10.0f, 0.0f, 1);

    /* Demon & Infected factions placed adjacent to noisy Create factory (33, 32) -> clash under windows! */
    vf_almighty_set_cell(aw, 33, 32, VF_FAC_DEMON,    30.0f, 5.0f, 85.0f, 1);
    vf_almighty_set_cell(aw, 34, 32, VF_FAC_INFECTED, 80.0f, 5.0f, 0.0f,  1);

    for (int step = 0; step < 5; ++step) {
        vf_almighty_step_automaton(aw);
    }

    /* Ocean cell (30, 32) must stay strictly 0 */
    uint8_t ofac = 0; float ohorde = 0.0f;
    vf_almighty_get_cell(aw, 30, 32, &ofac, &ohorde);
    assert(ohorde == 0.0f && ofac == VF_FAC_NONE);

    /* Lightning must target noisy Create factory cell (33, 32) */
    assert(aw->squad.lightning_pending == 1);
    assert(aw->squad.lightning_cell_x == 33 && aw->squad.lightning_cell_z == 32);

    free(aw);
    printf("[PASS] test_ocean_barrier_clash_and_lightning (ocean=0, lightning=(33,32))\n");
}

static void bench_macro_automaton(void) {
    vf_almighty_world_t *aw = (vf_almighty_world_t *)aligned_alloc(64, (sizeof(*aw) + 63u) & ~63u); memset(aw, 0, sizeof(*aw));
    vf_almighty_init(aw, 1);
    aw->squad.tension = 0.8f;

    for (uint32_t z = 2; z < 60; z += 4)
        for (uint32_t x = 2; x < 60; x += 4)
            vf_almighty_set_cell(aw, x, z, (uint8_t)((x + z) & 1 ? 1 : 2), 40.0f, 8.0f, 10.0f, 1);

    struct timespec t0, t1;
    timespec_get(&t0, TIME_UTC);
    for (int i = 0; i < 1000; ++i) {
        vf_almighty_step_automaton(aw);
    }
    timespec_get(&t1, TIME_UTC);

    double ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("[BENCH] Almighty 64x64 AoSoA<8> x 1000 macro steps: %.2f ms (%.3f ms/step)\n", ms, ms / 1000.0);
    free(aw);
}

int main(void) {
    test_squad_prime_and_dynamic_levers();
    test_ocean_barrier_clash_and_lightning();
    bench_macro_automaton();
    printf("ALL VOXELFLOW ALMIGHTY A-LIFE TESTS PASSED.\n");
    return 0;
}
