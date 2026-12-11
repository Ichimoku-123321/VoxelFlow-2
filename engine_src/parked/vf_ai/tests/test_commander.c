#include "vf_ai.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static const char *role_name(uint8_t r) {
    switch (r) {
    case VF_ROLE_COMMANDER:      return "COMMANDER";
    case VF_ROLE_PRESS_FRONT:    return "PRESS_FRONT";
    case VF_ROLE_FLANK_BACK:     return "FLANK_BACK";
    case VF_ROLE_RANGED_SUPPORT: return "RANGED_SUPPORT";
    case VF_ROLE_DRAG_BODY:      return "DRAG_BODY";
    case VF_ROLE_CALL_HELP:      return "CALL_HELP";
    default:                     return "NONE";
    }
}

static const char *outcome_name(uint32_t o) {
    switch (o) {
    case VF_HIT_PERFECT_BLOCK:    return "PERFECT_BLOCK";
    case VF_HIT_IMPERFECT_BLOCK:  return "IMPERFECT_BLOCK";
    case VF_HIT_AUTOBLOCK_STAMINA:return "AUTOBLOCK_STAM";
    case VF_HIT_PARRIED:          return "PARRIED";
    case VF_HIT_CLASH:            return "CLASH";
    case VF_HIT_ARMOR_ABSORBED:   return "ARMOR_ABSORBED";
    case VF_HIT_MANA_DRAINED:     return "MANA_DRAINED";
    case VF_HIT_LETHAL_STAND:     return "LETHAL_STAND";
    default:                      return "MISS";
    }
}

static void run_unit_tests(void) {
    vf_combat_world_t *w = aligned_alloc(64, (sizeof(*w) + 63u) & ~63u);
    vf_world_init(w);

    w->weapons[0] = (vf_weapon_spec_t){ .damage = -14.0f, .range = 3.0f, .block_sector_mask = 0x01 };
    w->weapons[1] = (vf_weapon_spec_t){ .damage = -22.0f, .range = 45.0f, .flags = VF_WPN_RANGED };

    uint32_t player = vf_entity_spawn(w, 0.0f, 1.0f, 10.0f, 200.0f, 100.0f, 0, 0);
    w->tiles[0].quat_y[player] = 1.0f;
    w->tiles[0].quat_w[player] = 0.0f;

    uint32_t m0 = vf_entity_spawn(w,  0.0f, 1.0f,  0.0f, 300.0f, 100.0f, 0, 0);
    uint32_t m1 = vf_entity_spawn(w,  2.0f, 1.0f,  0.0f, 220.0f,  50.0f, 0, 0);
    uint32_t m2 = vf_entity_spawn(w, -2.0f, 1.0f,  0.0f, 150.0f,  20.0f, 0, 0);
    uint32_t m3 = vf_entity_spawn(w,  0.0f, 1.0f, -4.0f, 100.0f,  40.0f, 1, 0);
    uint32_t m4 = vf_entity_spawn(w,  1.0f, 1.0f, -1.0f,  90.0f,  10.0f, 0, 0);

    vf_squad_t sq;
    vf_squad_init(&sq, player, 0.0f, 1.0f, -30.0f);
    vf_squad_add_member(&sq, m0);
    vf_squad_add_member(&sq, m1);
    vf_squad_add_member(&sq, m2);
    vf_squad_add_member(&sq, m3);
    vf_squad_add_member(&sq, m4);

    float flank[VF_SQUAD_MAX_MEMBERS], wpx[VF_SQUAD_MAX_MEMBERS], wpz[VF_SQUAD_MAX_MEMBERS];

    vf_squad_step(w, &sq, flank, wpx, wpz);
    assert(sq.commander_slot == 0);
    assert(sq.roles[0] == VF_ROLE_COMMANDER);
    assert(sq.roles[3] == VF_ROLE_RANGED_SUPPORT);
    assert(sq.roles[1] == VF_ROLE_PRESS_FRONT);
    assert(sq.roles[2] == VF_ROLE_FLANK_BACK);
    assert(flank[2] > 0.9f);
    assert(wpz[2] > 10.0f);

    w->tiles[0].flags[m0] &= ~VF_FLAG_ALIVE;
    w->tiles[0].flags[m0] |=  VF_FLAG_STAND;

    vf_squad_step(w, &sq, flank, wpx, wpz);
    assert(sq.commander_slot == 1);
    assert(sq.leader_transfers == 1);
    assert(sq.coordination < 0.7f);
    assert(sq.disorg_ticks == 19);
    assert(sq.roles[2] == VF_ROLE_CALL_HELP);

    for (int t = 0; t < 20; ++t) vf_squad_step(w, &sq, flank, wpx, wpz);
    assert(sq.disorg_ticks == 0);
    int drag_cnt = 0;
    for (int i = 0; i < 5; ++i) if (sq.roles[i] == VF_ROLE_DRAG_BODY) drag_cnt++;
    (void)drag_cnt;
    assert(drag_cnt == 2);

    free(w);
    printf("[PASS] VoxelFlow Squad Commander (Glavny Razum): roles, flank, leader transfer & Stand drag verified!\n");
}

static void run_4v1_boss_skirmish(void) {
    vf_combat_world_t *w = aligned_alloc(64, (sizeof(*w) + 63u) & ~63u);
    vf_world_init(w);

    /* 0: Sword, 1: Tower Shield (8-dir block), 2: Musket (Ranged), 3: Boss Halberd */
    w->weapons[0] = (vf_weapon_spec_t){ .damage=-14.0f, .cost=-3.0f, .range=3.0f, .windup_ticks=2, .active_ticks=2, .recovery_ticks=3, .block_sector_mask=0x01 };
    w->weapons[1] = (vf_weapon_spec_t){ .damage=-10.0f, .cost=-2.0f, .range=2.6f, .windup_ticks=3, .active_ticks=2, .recovery_ticks=3, .block_sector_mask=0xFF };
    w->weapons[2] = (vf_weapon_spec_t){ .damage=-20.0f, .cost=-3.0f, .range=45.0f, .proj_speed=45.0f, .flags=VF_WPN_RANGED };
    w->weapons[3] = (vf_weapon_spec_t){ .damage=-45.0f, .cost=-4.0f, .range=3.5f, .windup_ticks=4, .active_ticks=2, .recovery_ticks=4, .block_sector_mask=0xFF };

    vf_ai_brain_t *brain = aligned_alloc(64, sizeof(*brain));
    if (vf_ai_load_weights(brain, "vf_ai_weights.bin") == 0) {
        printf("\n[SKIRMISH] Loaded trained vf_ai_weights.bin — running 4v1 Boss Tank Skirmish (200 ticks)\n");
    } else {
        vf_ai_init_random(brain, 2026);
        printf("\n[SKIRMISH] Running 4v1 Boss Tank Skirmish (200 ticks, fallback seed)\n");
    }

    /* Boss Tank at (0, 1, 8) facing -Z, full Tower Shield block */
    uint32_t boss = vf_entity_spawn(w, 0.0f, 1.0f, 8.0f, 260.0f, 120.0f, 3, VF_FLAG_BLOCKING);
    w->tiles[0].quat_y[boss] = 1.0f;
    w->tiles[0].quat_w[boss] = 0.0f;
    for (uint32_t z = 0; z < VF_MAX_ZONES; ++z) w->tiles[0].armor_durability[z][boss] = 40.0f;

    /* 4-unit squad at z = 0..2: Commander (Sword), Vanguard (Shield), Flanker (Sword), Marksman (Musket) */
    uint32_t sq_ids[4];
    sq_ids[0] = vf_entity_spawn(w,  0.0f, 1.0f, 2.0f, 180.0f, 80.0f, 0, 0); /* Commander */
    sq_ids[1] = vf_entity_spawn(w,  1.2f, 1.0f, 2.5f, 160.0f, 60.0f, 1, 0); /* Front tank */
    sq_ids[2] = vf_entity_spawn(w, -2.5f, 1.0f, 2.0f, 140.0f, 50.0f, 0, 0); /* Flanker */
    sq_ids[3] = vf_entity_spawn(w,  0.0f, 1.0f,-2.0f, 100.0f, 40.0f, 2, 0); /* Ranged */

    vf_squad_t sq;
    vf_squad_init(&sq, boss, 0.0f, 1.0f, -15.0f);
    for (int i = 0; i < 4; ++i) vf_squad_add_member(&sq, sq_ids[i]);

    float flank[VF_SQUAD_MAX_MEMBERS], wpx[VF_SQUAD_MAX_MEMBERS], wpz[VF_SQUAD_MAX_MEMBERS];
    uint32_t rng = 777u;
    const float dt = 0.05f;
    uint8_t prev_leader = 0xFFu;
    uint32_t total_flank_hits = 0, total_front_hits = 0, total_ranged_hits = 0, boss_blocks = 0;

    for (uint32_t t = 0; t < 200; ++t) {
        if (w->tiles[0].flags[boss] & VF_FLAG_STAND) {
            printf("  [tick %3u] BOSS DEFEATED! Squad wins (flank_hits=%u, front_hits=%u, ranged=%u, boss_blocked=%u)\n",
                   t, total_flank_hits, total_front_hits, total_ranged_hits, boss_blocks);
            break;
        }

        vf_squad_step(w, &sq, flank, wpx, wpz);
        if (t == 0) {
            printf("  [tick %3u] Initial Roles -> #0:%s, #1:%s, #2:%s, #3:%s\n",
                   t, role_name(sq.roles[0]), role_name(sq.roles[1]), role_name(sq.roles[2]), role_name(sq.roles[3]));
            prev_leader = sq.commander_slot;
        } else if (sq.commander_slot != prev_leader && sq.commander_slot != 0xFFu) {
            printf("  [tick %3u] COMMANDER FELL! Leadership -> #%u (%s) | disorg=%u ticks | coord=%.2f\n",
                   t, sq.commander_slot, role_name(sq.roles[sq.commander_slot]), sq.disorg_ticks, sq.coordination);
            prev_leader = sq.commander_slot;
        }

        /* Boss always locks onto front-most threat & swings hard every 25 ticks */
        float bx = w->tiles[0].pos_x[boss], bz = w->tiles[0].pos_z[boss];
        uint32_t boss_tgt = (w->tiles[0].flags[sq_ids[0]] & VF_FLAG_ALIVE) ? sq_ids[0] : sq_ids[1];
        if (w->tiles[0].flags[boss_tgt] & VF_FLAG_ALIVE) {
            float tdx = w->tiles[0].pos_x[boss_tgt] - bx;
            float tdz = w->tiles[0].pos_z[boss_tgt] - bz;
            float byaw = atan2f(tdx, tdz);
            w->tiles[0].quat_y[boss] = sinf(byaw * 0.5f);
            w->tiles[0].quat_w[boss] = cosf(byaw * 0.5f);
            float bd = sqrtf(tdx * tdx + tdz * tdz);
            if ((t % 25u == 20u) && bd <= 3.6f) {
                vf_hit_result_t bhr = vf_resolve_hit(w, boss, boss_tgt, bx, 2.1f, bz, tdx / bd, 0.0f, tdz / bd, w->current_tick);
                if (bhr.outcome == VF_HIT_LETHAL_STAND) {
                    printf("  [tick %3u] Boss crushes unit #%u -> STAND!\n", t, boss_tgt - 1u);
                }
            }
        }

        /* Step each living squad member with Commander Waypoint + Micro-AI reflex */
        for (uint32_t i = 0; i < 4; ++i) {
            uint32_t id = sq_ids[i];
            if (!(w->tiles[0].flags[id] & VF_FLAG_ALIVE) || (w->tiles[0].flags[id] & VF_FLAG_STAND)) continue;

            float in[VF_AI_IN];
            vf_ai_decision_t dec;
            vf_ai_extract_inputs(w, id, boss, sq.coordination, flank[i], &rng, in);
            vf_ai_forward(brain, in, &dec);

            float ux = w->tiles[0].pos_x[id], uz = w->tiles[0].pos_z[id];
            float wx_d = wpx[i] - ux, wz_d = wpz[i] - uz;
            float wd = sqrtf(wx_d * wx_d + wz_d * wz_d);
            if (wd > 0.35f) {
                float spd = (sq.roles[i] == VF_ROLE_FLANK_BACK) ? 0.28f : 0.20f;
                w->tiles[0].pos_x[id] += (wx_d / wd) * spd;
                w->tiles[0].pos_z[id] += (wz_d / wd) * spd;
            }

            float dx = bx - w->tiles[0].pos_x[id], dz = bz - w->tiles[0].pos_z[id];
            float d  = sqrtf(dx * dx + dz * dz);
            float yaw = atan2f(dx, dz);
            w->tiles[0].quat_y[id] = sinf(yaw * 0.5f);
            w->tiles[0].quat_w[id] = cosf(yaw * 0.5f);

            if (sq.roles[i] == VF_ROLE_RANGED_SUPPORT && (t % 20u == 10u) && d > 5.0f) {
                vf_hit_result_t rh = vf_resolve_hit(w, id, boss, w->tiles[0].pos_x[id], 2.2f, w->tiles[0].pos_z[id],
                                                    dx / d, 0.0f, dz / d, w->current_tick);
                if (rh.outcome != VF_HIT_MISS) {
                    total_ranged_hits++;
                    if (total_ranged_hits <= 2) {
                        printf("  [tick %3u] #%u (%s) fires musket at d=%.1f -> %s (boss stam=%.1f)\n",
                               t, i, role_name(sq.roles[i]), d, outcome_name(rh.outcome), w->tiles[0].stamina[boss]);
                    }
                }
            } else if (sq.roles[i] != VF_ROLE_DRAG_BODY && d <= 3.1f && (t % 8u == (i * 2u))) {
                vf_hit_result_t mh = vf_resolve_hit(w, id, boss, w->tiles[0].pos_x[id], 2.1f, w->tiles[0].pos_z[id],
                                                    dx / d, 0.0f, dz / d, w->current_tick);
                if (mh.outcome == VF_HIT_PERFECT_BLOCK || mh.outcome == VF_HIT_IMPERFECT_BLOCK) {
                    boss_blocks++;
                } else if (mh.outcome != VF_HIT_MISS) {
                    if (sq.roles[i] == VF_ROLE_FLANK_BACK) {
                        total_flank_hits++;
                        if (total_flank_hits <= 3) {
                            printf("  [tick %3u] #%u (%s) BACKSTAB bypasses Boss shield! -> %s (boss stam=%.1f, mana=%.1f)\n",
                                   t, i, role_name(sq.roles[i]), outcome_name(mh.outcome),
                                   w->tiles[0].stamina[boss], w->tiles[0].mana[boss]);
                        }
                    } else {
                        total_front_hits++;
                    }
                }
            }
        }

        vf_step_combat_phases(w, dt);
        vf_wheel_step(w);
        vf_step_resources(w, dt);
    }

    free(brain);
    free(w);
}

int main(void) {
    run_unit_tests();
    run_4v1_boss_skirmish();
    return 0;
}
