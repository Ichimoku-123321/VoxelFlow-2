#define _POSIX_C_SOURCE 200809L
#include "vf_combat.h"
#include "vf_world_nav.h"
#include "vf_log.h"
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <math.h>
#include <time.h>
#include <string.h>

static void test_v2_mechanics(void) {
    vf_combat_world_t *cw = aligned_alloc(64, sizeof(*cw));
    vf_world_init(cw);

    /* Weapon 0: Sword with windup=4, knockback=6.0, damage=-12 */
    cw->weapons[0] = (vf_weapon_spec_t){
        .damage = -12.0f, .cost = -4.0f, .resistance = 8.0f, .range = 3.2f,
        .silver_mult = 1.0f, .knockback = 6.0f, .poise_damage = 60.0f,
        .windup_ticks = 4, .active_ticks = 2, .recovery_ticks = 4,
        .block_sector_mask = 0x01, .flags = 0
    };

    /* 1. Attack phase windup & insured RMB doubling */
    uint32_t atk = vf_entity_spawn(cw, 0, 0, 2.0f, 100.0f, 100.0f, 0, 0);
    assert(vf_start_attack(cw, atk, VF_DIR_W, 1) == 1); /* Insured -> windup = 8 ticks */
    assert(cw->tiles[0].atk_phase[atk] == VF_ATK_WINDUP && cw->tiles[0].atk_timer[atk] == 8);
    for (int i = 0; i < 9; ++i) vf_step_combat_phases(cw, 0.05f);
    assert(cw->tiles[0].atk_phase[atk] == VF_ATK_ACTIVE);

    /* 2. Backstab Mana x4 survival: defender has 100 Mana, 0 armor -> -12 * 4 = -48 Mana -> SURVIVES! */
    uint32_t def = vf_entity_spawn(cw, 0, 0, 0.0f, 100.0f, 100.0f, 0, 0);
    cw->tiles[0].pos_z[atk] = -2.0f; /* Behind defender */
    vf_hit_result_t hb = vf_resolve_hit(cw, atk, def, 0, 1.42f, -2.0f, 0, 0, 1.0f, cw->current_tick);
    (void)hb; assert(hb.outcome == VF_HIT_MANA_SURVIVED);
    assert(fabsf(cw->tiles[0].mana[def] - 76.0f) < 0.01f);
    assert(cw->tiles[0].flags[def] & VF_FLAG_ALIVE);
    /* Knockback impulse applied on broken poise */
    assert(cw->tiles[0].vel_z[def] > 5.0f);

    /* 3. Fire debuff on CH_MANA_DOT + Extinguish by Water/Roll (cure_mask) */
    vf_apply_channel_effect(cw, def, VF_CH_MANA_DOT, -10.0f, 100, VF_CURE_WATER | VF_CURE_ROLL);
    assert(fabsf(cw->tiles[0].channels[VF_CH_MANA_DOT][def] - (-10.0f)) < 0.01f);
    vf_cure_status(cw, def, VF_CURE_WATER);
    assert(fabsf(cw->tiles[0].channels[VF_CH_MANA_DOT][def]) < 0.01f);

    /* 4. Destructible Create Structure (VF_FLAG_STRUCTURE) in same AoSoA */
    uint32_t press = vf_entity_spawn(cw, 0, 0, 0.0f, 0.0f, 0.0f, 0, VF_FLAG_STRUCTURE);
    cw->tiles[0].armor_durability[VF_ZONE_TORSO][press] = 50.0f;
    vf_hit_result_t hs = vf_resolve_hit(cw, atk, press, 0, 1.18f, -2.0f, 0, 0, 1.0f, cw->current_tick);
    (void)hs; assert(hs.outcome == VF_HIT_ARMOR_ABSORBED);
    assert(fabsf(cw->tiles[0].armor_durability[VF_ZONE_TORSO][press] - 44.0f) < 0.01f); /* -12 * 0.5 insured = -6 */

    free(cw);
    printf("[PASS] test_v2_mechanics (windup x2, backstab Mana x4 survival, fire cure, structure hit)\n");
}

int main(void) {
    vf_crash_handler_install("voxelflow_horde_crash.log");
    test_v2_mechanics();

    vf_combat_world_t *cw = aligned_alloc(64, sizeof(*cw));
    vf_bit_world_t *bw = (vf_bit_world_t *)aligned_alloc(64, (sizeof(*bw) + 63u) & ~63u); memset(bw, 0, sizeof(*bw));
    vf_spatial_grid_t *sg = malloc(sizeof(*sg));
    vf_flow_field_t   *ff = malloc(sizeof(*ff));
    assert(cw && bw && sg && ff);

    vf_world_init(cw);
    vf_bitworld_init(bw);
    assert(vf_load_presets_json(cw, "presets.json") == 7);

    for (int32_t x = 0; x < 128; ++x)
        for (int32_t z = 0; z < 128; ++z)
            vf_bitworld_set_block(bw, x, 0, z, 1);

    float *flat_x = malloc(10001 * sizeof(float));
    float *flat_z = malloc(10001 * sizeof(float));

    uint32_t hero = vf_entity_spawn(cw, 64.0f, 1.0f, 64.0f, 200.0f, 500.0f, 0, VF_FLAG_BLOCKING);
    vf_entity_equip_armor(cw, hero, 0);
    flat_x[hero] = 64.0f; flat_z[hero] = 64.0f;

    for (uint32_t i = 1; i <= 10000; ++i) {
        float mx = (float)((i * 13u) & 127u) + 0.5f;
        float mz = (float)((i * 29u) & 127u) + 0.5f;
        uint32_t id = vf_entity_spawn(cw, mx, 1.0f, mz, 30.0f, 30.0f, 0, VF_FLAG_WALKING | VF_FLAG_DEMON);
        flat_x[id] = mx; flat_z[id] = mz;
    }

    for (uint32_t i = 1; i <= 5000; ++i) {
        assert(vf_cast_artifact(cw, hero, i, 0, 0, 0, 1) == 1);
        cw->tiles[0].mana[0] = 500.0f;
    }
    for (uint32_t i = 0; i < 1000; ++i) {
        float ang = (float)i * 0.00628318f;
        vf_spawn_projectile(cw, hero, 3, 64.0f, 2.2f, 64.0f, cosf(ang), 0.0f, sinf(ang));
    }

    struct timespec t0, t1;
    timespec_get(&t0, TIME_UTC);
    uint32_t total_proj_hits = 0;
    for (int tick = 0; tick < 100; ++tick) {
        vf_spatial_rebuild(sg, flat_x, flat_z, cw->entity_count);
        if ((tick & 15) == 0) vf_flow_build(bw, ff, 64, 1, 64);
        vf_step_combat_phases(cw, 0.05f);
        total_proj_hits += vf_step_projectiles(cw, bw, sg, 0.05f);
        vf_wheel_step(cw);
        vf_step_resources(cw, 0.05f);
    }
    timespec_get(&t1, TIME_UTC);

    double ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    assert(cw->wheel.active_count == 0);

    printf("[PASS] 10,000-Horde Combat v2 (%s) | 100 ticks: %.2f ms (%.3f ms/tick) | Proj hits: %u\n",
           vf_simd_backend_name(cw->simd_backend), ms, ms / 100.0, total_proj_hits);

    free(flat_x); free(flat_z);
    free(ff); free(sg); free(bw); free(cw);
    return 0;
}
