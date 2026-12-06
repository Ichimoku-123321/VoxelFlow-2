#include "vf_combat.h"
#include "vf_log.h"
#include "vf_dag.h"
#include "vf_net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <math.h>
#include <time.h>

static void setup_weapons(vf_combat_world_t *w) {
    w->weapons[0] = (vf_weapon_spec_t){
        .damage = -12.0f, .cost = -4.0f, .resistance = 8.0f,
        .range = 3.2f, .silver_mult = 1.0f, .block_sector_mask = 0x01, .flags = 0
    };
    w->weapons[1] = (vf_weapon_spec_t){
        .damage = -6.0f, .cost = -2.0f, .resistance = 16.0f,
        .range = 2.0f, .silver_mult = 1.0f, .block_sector_mask = 0x83, .flags = 0
    };
    w->weapons[2] = (vf_weapon_spec_t){
        .damage = -8.0f, .cost = -1.0f, .resistance = 0.0f,
        .range = 2.2f, .silver_mult = 1.0f, .block_sector_mask = 0x00, .flags = 0
    };
    w->weapons[3] = (vf_weapon_spec_t){
        .damage = -15.0f, .cost = -2.0f, .resistance = 0.0f,
        .range = 40.0f, .silver_mult = 1.0f, .block_sector_mask = 0x00,
        .flags = VF_WPN_RANGED | VF_WPN_POISON_ON_ARMOR
    };
    w->weapons[4] = (vf_weapon_spec_t){
        .damage = -10.0f, .cost = -3.0f, .resistance = 6.0f,
        .range = 3.0f, .silver_mult = 3.0f, .block_sector_mask = 0x01,
        .flags = VF_WPN_SILVER
    };
}

static void test_all_supported_simd_backends(void) {
    vf_simd_backend_t max_b = vf_simd_detect();
    printf("[INFO] Detected SIMD backend: %s\n", vf_simd_backend_name(max_b));

    for (int b = 0; b <= (int)max_b; ++b) {
        vf_combat_world_t *w = aligned_alloc(64, sizeof(*w));
        vf_world_init(w);
        w->simd_backend = (vf_simd_backend_t)b;
        setup_weapons(w);

        uint32_t e0 = vf_entity_spawn(w, 0, 0, 0, 100.0f, 100.0f, 0, VF_FLAG_BLOCKING);
        w->tiles[0].stamina[e0] = 50.0f;

        uint32_t e1 = vf_entity_spawn(w, 0, 0, 0, 100.0f, 100.0f, 0, VF_FLAG_SPRINTING);
        w->tiles[0].stamina[e1] = 80.0f;
        vf_apply_buff(w, e1, -10.0f, 0.0f);

        vf_step_resources(w, 1.0f);

        assert(fabsf(w->tiles[0].stamina[e0] - 74.0f) < 0.01f);
        assert(fabsf(w->tiles[0].stamina[e1] - 22.0f) < 0.01f);
        free(w);
        printf("[PASS] backend parity: %s\n", vf_simd_backend_name((vf_simd_backend_t)b));
    }
}

static void test_hit_pipeline_armor_and_backstab(void) {
    vf_combat_world_t *w = aligned_alloc(64, sizeof(*w));
    vf_world_init(w);
    setup_weapons(w);

    uint32_t atk = vf_entity_spawn(w, 0, 0, 2.0f, 100.0f, 100.0f, 0, 0);
    uint32_t def = vf_entity_spawn(w, 0, 0, 0.0f, 20.0f,  100.0f, 0, 0);
    w->tiles[0].armor_durability[VF_ZONE_TORSO][def] = 50.0f;

    vf_hit_result_t r1 = vf_resolve_hit(w, atk, def, 0, 1.18f, 2.0f, 0, 0, -1.0f, w->current_tick);
    assert(r1.outcome == VF_HIT_AUTOBLOCK_STAMINA);
    assert(fabsf(w->tiles[0].stamina[def] - 8.0f) < 0.01f);

    vf_hit_result_t r2 = vf_resolve_hit(w, atk, def, 0, 1.18f, 2.0f, 0, 0, -1.0f, w->current_tick);
    assert(r2.outcome == VF_HIT_ARMOR_ABSORBED);
    assert(fabsf(w->tiles[0].armor_durability[VF_ZONE_TORSO][def] - 38.0f) < 0.01f);

    vf_hit_result_t r3 = vf_resolve_hit(w, atk, def, 0.12f, 0.36f, 2.0f, 0, 0, -1.0f, w->current_tick);
    assert(r3.outcome == VF_HIT_LETHAL_STAND);
    assert(w->tiles[0].flags[def] & VF_FLAG_STAND);

    uint32_t def2 = vf_entity_spawn(w, 0, 0, 0.0f, 100.0f, 100.0f, 0, 0);
    w->tiles[0].pos_z[atk] = -2.0f;
    vf_hit_result_t r4 = vf_resolve_hit(w, atk, def2, 0, 1.42f, -2.0f, 0, 0, 1.0f, w->current_tick);
    assert(r4.outcome == VF_HIT_LETHAL_STAND);

    free(w);
    printf("[PASS] test_hit_pipeline_armor_and_backstab\n");
}

static void test_parry_and_emergent_clash(void) {
    vf_combat_world_t *w = aligned_alloc(64, sizeof(*w));
    vf_world_init(w);
    setup_weapons(w);

    uint32_t a = vf_entity_spawn(w, 0, 0, 2.0f, 100.0f, 100.0f, 0, VF_FLAG_INSURED_ATK);
    uint32_t b = vf_entity_spawn(w, 0, 0, 0.0f, 100.0f, 100.0f, 0, VF_FLAG_BLOCKING);

    w->tiles[0].move_dir[a]      = VF_DIR_W;
    w->tiles[0].attack_sector[a] = vf_move_to_attack_sector(VF_DIR_W);
    w->tiles[0].move_dir[b]      = VF_DIR_S;
    w->tiles[0].block_sector[b]  = vf_quantize_sector(0.0f, 1.0f);

    vf_hit_result_t r = vf_resolve_hit(w, a, b, 0, 1.18f, 2.0f, 0, 0, -1.0f, w->current_tick);
    assert(r.outcome == VF_HIT_CLASH);
    assert((w->tiles[0].flags[a] & VF_FLAG_CLASH) && (w->tiles[0].flags[b] & VF_FLAG_CLASH));

    uint32_t c = vf_entity_spawn(w, 0, 0, 0.0f, 100.0f, 100.0f, 1, VF_FLAG_BLOCKING);
    w->tiles[0].stamina[c]      = 50.0f;
    w->tiles[0].block_sector[c] = 4;
    w->tiles[0].flags[a]       &= ~(VF_FLAG_INSURED_ATK | VF_FLAG_CLASH);

    vf_hit_result_t r_imp = vf_resolve_hit(w, a, c, 0, 1.18f, 2.0f, 0, 0, -1.0f, w->current_tick);
    assert(r_imp.outcome == VF_HIT_IMPERFECT_BLOCK);
    assert(fabsf(w->tiles[0].stamina[c] - 54.0f) < 0.01f);

    free(w);
    printf("[PASS] test_parry_and_emergent_clash\n");
}

static void test_fall_qte_and_silver(void) {
    vf_combat_world_t *w = aligned_alloc(64, sizeof(*w));
    vf_world_init(w);
    setup_weapons(w);

    uint32_t e = vf_entity_spawn(w, 0, 0, 0.0f, 100.0f, 40.0f, 0, VF_FLAG_FALL_QTE);
    assert(vf_resolve_fall(w, e, 999.0f) == VF_HIT_PERFECT_BLOCK);
    assert(fabsf(w->tiles[0].mana[e] - 40.0f) < 0.01f);
    assert(vf_resolve_fall(w, e, 50.0f) == VF_HIT_LETHAL_STAND);
    assert(w->tiles[0].flags[e] & VF_FLAG_STAND);

    uint32_t sl = vf_entity_spawn(w, 0, 0, 2.0f, 100.0f, 100.0f, 4, 0);
    uint32_t dm = vf_entity_spawn(w, 0, 0, 0.0f, 25.0f,  100.0f, 2, VF_FLAG_DEMON);
    vf_hit_result_t rs = vf_resolve_hit(w, sl, dm, 0, 1.18f, 2.0f, 0, 0, -1.0f, w->current_tick);
    assert(rs.outcome == VF_HIT_LETHAL_STAND);

    free(w);
    printf("[PASS] test_fall_qte_and_silver\n");
}

static void test_dag_cycle_detection_and_logger(void) {
    vf_dag_t dag;
    vf_dag_init(&dag);

    /* Acyclic pipeline: 0 (NetIn) -> 1 (Combat) -> 2 (Resources) -> 3 (NetOut) */
    assert(vf_dag_add_edge(&dag, 0, 1) == 0);
    assert(vf_dag_add_edge(&dag, 1, 2) == 0);
    assert(vf_dag_add_edge(&dag, 2, 3) == 0);

    uint8_t order[64];
    uint32_t len = 0;
    uint64_t cycle_mask = 0;
    assert(vf_dag_sort(&dag, order, &len, &cycle_mask) == 0);
    assert(len == 4 && order[0] == 0 && order[1] == 1 && order[2] == 2 && order[3] == 3);

    /* Inject A -> B -> C -> A cycle (nodes 1 -> 2 -> 4 -> 1) */
    vf_dag_add_edge(&dag, 2, 4);
    vf_dag_add_edge(&dag, 4, 1);
    vf_log_clear_error();
    assert(vf_dag_sort(&dag, order, &len, &cycle_mask) == -1);
    assert(cycle_mask == ((1ULL << 1) | (1ULL << 2) | (1ULL << 4) | (1ULL << 3)));
    assert(strstr(vf_log_last_error(), "Cycle detected") != NULL);
    vf_log_clear_error();

    printf("[PASS] test_dag_cycle_detection_and_logger\n");
}

static void test_netcode_and_timeshift(void) {
    assert(sizeof(vf_net_input_packet_t) == 20);

    vf_combat_world_t *w = aligned_alloc(64, sizeof(*w));
    vf_world_init(w);
    uint32_t e = vf_entity_spawn(w, 0, 0, 0, 100.0f, 100.0f, 0, 0);
    w->tiles[0].stamina[e] = 50.0f;

    vf_net_clock_t clk;
    vf_net_clock_init(&clk, 20.0f, 500); /* 20 TPS, max 10 ticks rewind (500ms) */

    /* Client tries to spoof VF_FLAG_STAND (bit 1) -> server must strip it! */
    vf_net_input_packet_t pkt = {
        .entity_id   = e,
        .client_tick = 0,
        .flags_low   = (uint16_t)(VF_FLAG_BLOCKING | VF_FLAG_STAND),
        .move_dir    = VF_DIR_W,
        .block_sector = 2,
        .q_xyz       = { 0, 0, 0 },
        .action_bits = 0x02
    };
    assert(vf_net_apply_input(w, &pkt) == 0);
    assert((w->tiles[0].flags[e] & VF_FLAG_BLOCKING) != 0);
    assert((w->tiles[0].flags[e] & VF_FLAG_STAND) == 0);

    /* Time-shift test: 2.0x speed for 10 ticks -> 1.0s simulated in 10 MC ticks */
    vf_net_clock_set_timescale(&clk, 2.0f);
    for (int i = 0; i < 10; ++i) vf_net_tick(w, &clk);
    /* Idle + Blocking = 2x regen (24/s) * 1.0s = +24 stamina -> 74.0 */
    assert(fabsf(w->tiles[0].stamina[e] - 74.0f) < 0.05f);

    /* Rewind clamp check: current_tick=10, max_rewind=10 -> client_tick=0 allowed */
    assert(vf_net_safe_rewind_tick(w, &clk, 0) == 0);
    for (int i = 0; i < 5; ++i) vf_net_tick(w, &clk); /* current_tick=15 */
    assert(vf_net_safe_rewind_tick(w, &clk, 0) == 5);  /* clamped to 15 - 10 = 5 */

    /* Invalid entity_id triggers logger error cleanly */
    pkt.entity_id = 9999;
    assert(vf_net_apply_input(w, &pkt) == -1);
    assert(strstr(vf_log_last_error(), "Invalid entity_id") != NULL);
    vf_log_clear_error();

    free(w);
    printf("[PASS] test_netcode_and_timeshift\n");
}

static void bench_4096_entities(void) {
    vf_combat_world_t *w = aligned_alloc(64, sizeof(*w));
    vf_world_init(w);
    setup_weapons(w);

    for (uint32_t i = 0; i < VF_MAX_ENTITIES; ++i) {
        vf_entity_spawn(w, (float)(i & 63), 0.0f, (float)(i >> 6), 100.0f, 100.0f, 0, VF_FLAG_WALKING);
    }

    struct timespec t0, t1;
    timespec_get(&t0, TIME_UTC);
    for (int tick = 0; tick < 1000; ++tick) {
        vf_step_resources(w, 0.05f);
    }
    timespec_get(&t1, TIME_UTC);

    double ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("[BENCH] %s | 4096 entities x 1000 ticks: %.2f ms (%.2f us/tick)\n",
           vf_simd_backend_name(w->simd_backend), ms, ms);
    free(w);
}

int main(void) {
    vf_crash_handler_install("voxelflow_crash.log");
    test_all_supported_simd_backends();
    test_hit_pipeline_armor_and_backstab();
    test_parry_and_emergent_clash();
    test_fall_qte_and_silver();
    test_dag_cycle_detection_and_logger();
    test_netcode_and_timeshift();
    bench_4096_entities();
    printf("ALL MULTI-SIMD + DAG + NET + LOG TESTS PASSED.\n");
    return 0;
}
