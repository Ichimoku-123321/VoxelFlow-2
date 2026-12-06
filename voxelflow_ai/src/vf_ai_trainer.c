#include "vf_ai.h"
#include "vf_world_nav.h"
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

/* ============================================================================
 * 3D Terrain + Full Stat/Gear Randomizer + Best-Checkpoint ES Trainer
 * - Procedural 3D arena (steps, walls/cover, cliffs, fall QTE 'C', water)
 * - Full random stats (toaster 30..450 tank), random 8-zone armor, random BDM
 * - Best-Checkpoint Guard + L2 weight decay + auto-rollback on degradation
 * ============================================================================ */

static const uint8_t VF_MOVE_TO_DIR[3][3] = {
    { VF_DIR_AS, VF_DIR_S,    VF_DIR_SD },
    { VF_DIR_A,  VF_DIR_IDLE, VF_DIR_D  },
    { VF_DIR_WA, VF_DIR_W,    VF_DIR_DW }
};

static inline uint32_t vf_rng32(uint32_t *s) {
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}

static inline float vf_rand01(uint32_t *s) {
    return (float)(vf_rng32(s) & 0xFFFFu) / 65535.0f;
}

static void fast_reset_world(vf_combat_world_t *cw, vf_bit_world_t *bw) {
    memset(&cw->tiles[0], 0, sizeof(vf_combat_tile_t));
    cw->projectiles.count = 0;
    cw->entity_count      = 0;
    cw->current_tick      = 0;
    vf_wheel_init(&cw->wheel);

    /* Clear only the 8 local 16x16x16 sections used by the 3D arena [-16..15]x[0..15]x[-16..15] */
    if (bw) vf_bitworld_init(bw);
}

static void build_procedural_3d_arena(vf_bit_world_t *bw, uint32_t *rng) {
    /* Floor across [-14..14] with random elevation steps & cliff pits */
    for (int32_t x = -14; x <= 14; ++x) {
        for (int32_t z = -14; z <= 14; ++z) {
            /* Keep center spawn corridor safe, randomize outer terrain */
            uint32_t r = vf_rng32(rng);
            if ((abs(x) > 3 || abs(z) > 4) && (r % 11u == 0u)) {
                continue; /* Cliff pit! Falling here triggers vf_resolve_fall */
            }
            int32_t h = 0;
            if (abs(x) > 2 && (r % 5u == 0u)) h = 1; /* 1-block step-up / obstacle */
            for (int32_t y = 0; y <= h; ++y) {
                vf_bitworld_set_block(bw, x, y, z, 1);
            }
        }
    }

    /* Random 3D cover wall with doorway between fighters */
    if (vf_rng32(rng) & 1u) {
        int32_t wz = 3 + (int32_t)(vf_rng32(rng) % 3u);
        int32_t gap = (int32_t)(vf_rng32(rng) % 5u) - 2;
        for (int32_t x = -6; x <= 6; ++x) {
            if (x == gap) continue;
            for (int32_t y = 1; y <= 3; ++y) {
                vf_bitworld_set_block(bw, x, y, wz, 1);
            }
        }
    }
}

static void init_arena_world(vf_combat_world_t *cw) {
    memset(cw, 0, sizeof(*cw));
    vf_world_init(cw);
    /* 0: Sword, 1: Tower Shield, 2: Long Spear, 3: Heavy Greatsword, 4: Musket, 5: Lightning */
    cw->weapons[0] = (vf_weapon_spec_t){
        .damage=-14.0f, .cost=-4.0f, .resistance=8.0f, .range=3.0f,
        .windup_ticks=3, .active_ticks=2, .recovery_ticks=3, .block_sector_mask=0x01
    };
    cw->weapons[1] = (vf_weapon_spec_t){
        .damage=-8.0f, .cost=-2.0f, .resistance=18.0f, .range=2.4f,
        .windup_ticks=4, .active_ticks=2, .recovery_ticks=4, .block_sector_mask=0x83
    };
    cw->weapons[2] = (vf_weapon_spec_t){
        .damage=-16.0f, .cost=-5.0f, .resistance=6.0f, .range=4.5f,
        .windup_ticks=3, .active_ticks=2, .recovery_ticks=4, .block_sector_mask=0x01
    };
    cw->weapons[3] = (vf_weapon_spec_t){
        .damage=-28.0f, .cost=-8.0f, .resistance=12.0f, .range=3.4f,
        .knockback=6.0f, .poise_damage=60.0f,
        .windup_ticks=6, .active_ticks=3, .recovery_ticks=5, .block_sector_mask=0x01
    };
    cw->weapons[4] = (vf_weapon_spec_t){
        .damage=-20.0f, .cost=-3.0f, .range=45.0f, .proj_speed=45.0f,
        .block_sector_mask=0x00, .flags=VF_WPN_RANGED
    };
    cw->weapons[5] = (vf_weapon_spec_t){
        .damage=-22.0f, .cost=0.0f, .range=55.0f, .proj_speed=65.0f,
        .flags=VF_WPN_RANGED | VF_WPN_LIGHTNING_MANA
    };
    cw->artifacts[0] = (vf_artifact_spec_t){ .mana_cost=15.0f, .instant_mana_delta=20.0f };
    cw->artifacts[1] = (vf_artifact_spec_t){ .mana_cost=20.0f, .spawn_weapon_id=5 };
}

static float eval_bout(vf_combat_world_t *cw, vf_bit_world_t *bw,
                       const vf_ai_brain_t *cand, const vf_ai_brain_t *opp,
                       uint32_t seed, uint32_t ticks_per_bout,
                       FILE *tel_fp, uint32_t gen)
{
    fast_reset_world(cw, bw);

    uint32_t rng = seed ? seed : 0x9E3779B9u;
    build_procedural_3d_arena(bw, &rng);

    uint32_t sc = vf_rng32(&rng);
    int allow_ranged = (sc & 1u) != 0;
    int allow_magic  = (sc & 2u) != 0;
    int aggressive_sparring = (sc & 4u) != 0;

    uint16_t wpn_a = (uint16_t)((sc >> 3) & 3u); /* 0..3: Sword / Shield / Spear / Greatsword */
    uint16_t wpn_b = (uint16_t)((sc >> 5) & 3u);

    /* Full random stats: from fragile 35-stamina toaster to 400-stamina tank! */
    float stam_a = 35.0f + vf_rand01(&rng) * 365.0f;
    float mana_a = 30.0f + vf_rand01(&rng) * 320.0f;
    float stam_b = 35.0f + vf_rand01(&rng) * 365.0f;
    float mana_b = 30.0f + vf_rand01(&rng) * 320.0f;

    float start_z = allow_ranged ? (4.0f + vf_rand01(&rng) * 10.0f) : 2.8f;
    float start_y_a = (vf_rng32(&rng) % 5u == 0u) ? 7.0f : 1.0f; /* 20% drop-in from height! */

    uint32_t a = vf_entity_spawn(cw, 0.0f, start_y_a, -1.0f, stam_a, mana_a, wpn_a, 0);
    uint32_t b = vf_entity_spawn(cw, 0.0f, 1.0f, start_z,    stam_b, mana_b, wpn_b, 0);

    /* Full random 8-zone armor (from naked to full heavy tank plate) */
    uint8_t armor_mask_a = (uint8_t)(vf_rng32(&rng) & 0xFFu);
    uint8_t armor_mask_b = (uint8_t)(vf_rng32(&rng) & 0xFFu);
    float armor_dur_a = 30.0f + vf_rand01(&rng) * 220.0f;
    float armor_dur_b = 30.0f + vf_rand01(&rng) * 220.0f;
    for (uint32_t z = 0; z < VF_MAX_ZONES; ++z) {
        if ((armor_mask_a >> z) & 1u) cw->tiles[0].armor_durability[z][a] = armor_dur_a;
        if ((armor_mask_b >> z) & 1u) cw->tiles[0].armor_durability[z][b] = armor_dur_b;
    }

    /* Random 8-channel debuffs */
    if (sc & (1u << 10)) vf_apply_channel_effect(cw, a, VF_CH_MANA_DOT, -6.0f, 120, VF_CURE_ROLL | VF_CURE_WATER);
    if (sc & (1u << 11)) vf_apply_channel_effect(cw, a, VF_CH_SPEED_MULT, -0.35f, 80, VF_CURE_TIME);
    if (sc & (1u << 12)) vf_apply_channel_effect(cw, a, VF_CH_ARMOR_CORRODE, -3.0f, 80, VF_CURE_TIME);

    float fitness = 0.0f;
    uint32_t melee_hits = 0, ranged_hits = 0, magic_hits = 0;
    uint32_t blocks = 0, parries = 0, clashes = 0, fire_cured = 0, fall_saved = 0;

    float in_a[VF_AI_IN], in_b[VF_AI_IN];
    vf_ai_decision_t dec_a, dec_b;
    float vy_a = 0.0f, vy_b = 0.0f;
    const float dt = 0.05f;

    for (uint32_t t = 0; t < ticks_per_bout; ++t) {
        if ((cw->tiles[0].flags[a] & VF_FLAG_STAND) || (cw->tiles[0].flags[b] & VF_FLAG_STAND)) break;

        vf_ai_extract_inputs(cw, a, b, 1.0f, 0.0f, &rng, in_a);
        if (!allow_ranged) in_a[7] = 0.0f;
        if (!allow_magic)  in_a[8] = 0.0f;
        vf_ai_forward(cand, in_a, &dec_a);

        if (aggressive_sparring) {
            dec_b.move_fwd    = 1;
            dec_b.move_strafe = (int8_t)(((t / 15u) & 1u) ? 1 : -1);
            dec_b.jump_dodge  = 0;
            dec_b.sprint      = 0;
            dec_b.crouch_roll = 0;
            dec_b.sector      = (uint8_t)((t >> 3) & 7u);
            dec_b.action_mask = 0x01u;
        } else {
            vf_ai_extract_inputs(cw, b, a, 0.85f, 0.0f, &rng, in_b);
            if (!allow_ranged) in_b[7] = 0.0f;
            if (!allow_magic)  in_b[8] = 0.0f;
            vf_ai_forward(opp, in_b, &dec_b);
        }

        float dx = cw->tiles[0].pos_x[b] - cw->tiles[0].pos_x[a];
        float dy = cw->tiles[0].pos_y[b] - cw->tiles[0].pos_y[a];
        float dz = cw->tiles[0].pos_z[b] - cw->tiles[0].pos_z[a];
        float d2d = sqrtf(dx * dx + dz * dz);
        float d   = sqrtf(dx * dx + dy * dy + dz * dz);
        float dir_x = (d2d > 1e-4f) ? (dx / d2d) : 0.0f;
        float dir_z = (d2d > 1e-4f) ? (dz / d2d) : 1.0f;

        /* Face each other in XZ so backstab check (dot < -0.5) does not falsely disable block/parry */
        float yaw_a = atan2f(dir_x, dir_z);
        cw->tiles[0].quat_y[a] = sinf(yaw_a * 0.5f);
        cw->tiles[0].quat_w[a] = cosf(yaw_a * 0.5f);
        float yaw_b = atan2f(-dir_x, -dir_z);
        cw->tiles[0].quat_y[b] = sinf(yaw_b * 0.5f);
        cw->tiles[0].quat_w[b] = cosf(yaw_b * 0.5f);

        /* 3D Movement + Jump + Gravity + Fall QTE 'C' for A */
        float spd_a = dec_a.sprint ? 0.35f : 0.22f;
        float nx_a  = cw->tiles[0].pos_x[a] + (dir_x * dec_a.move_fwd - dir_z * dec_a.move_strafe) * spd_a;
        float nz_a  = cw->tiles[0].pos_z[a] + (dir_z * dec_a.move_fwd + dir_x * dec_a.move_strafe) * spd_a;
        int32_t bx_a = (int32_t)floorf(nx_a), by_a = (int32_t)floorf(cw->tiles[0].pos_y[a]), bz_a = (int32_t)floorf(nz_a);
        if (!vf_bitworld_get_block(bw, bx_a, by_a, bz_a)) {
            cw->tiles[0].pos_x[a] = nx_a;
            cw->tiles[0].pos_z[a] = nz_a;
        }
        int on_ground_a = vf_bitworld_get_block(bw, (int32_t)floorf(cw->tiles[0].pos_x[a]),
                                                (int32_t)floorf(cw->tiles[0].pos_y[a] - 0.1f),
                                                (int32_t)floorf(cw->tiles[0].pos_z[a]));
        if (on_ground_a && dec_a.jump_dodge) { vy_a = 7.5f; }
        vy_a -= 22.0f * dt;
        float ny_a = cw->tiles[0].pos_y[a] + vy_a * dt;
        if (vy_a < 0.0f && vf_bitworld_get_block(bw, (int32_t)floorf(cw->tiles[0].pos_x[a]),
                                                 (int32_t)floorf(ny_a),
                                                 (int32_t)floorf(cw->tiles[0].pos_z[a])))
        {
            if (vy_a < -9.0f) {
                if (dec_a.crouch_roll) cw->tiles[0].flags[a] |= VF_FLAG_FALL_QTE;
                uint32_t fr = vf_resolve_fall(cw, a, fabsf(vy_a) * 4.0f);
                if (fr == VF_HIT_PERFECT_BLOCK) { fall_saved++; fitness += 25.0f; }
            }
            ny_a = floorf(ny_a) + 1.0f;
            vy_a = 0.0f;
        }
        cw->tiles[0].pos_y[a] = ny_a;
        if (ny_a < -8.0f) { cw->tiles[0].flags[a] &= ~VF_FLAG_ALIVE; cw->tiles[0].flags[a] |= VF_FLAG_STAND; }

        /* 2D step for B */
        float spd_b = dec_b.sprint ? 0.35f : 0.22f;
        float nx_b  = cw->tiles[0].pos_x[b] - (dir_x * dec_b.move_fwd - dir_z * dec_b.move_strafe) * spd_b;
        float nz_b  = cw->tiles[0].pos_z[b] - (dir_z * dec_b.move_fwd + dir_x * dec_b.move_strafe) * spd_b;
        if (!vf_bitworld_get_block(bw, (int32_t)floorf(nx_b), 1, (int32_t)floorf(nz_b))) {
            cw->tiles[0].pos_x[b] = nx_b; cw->tiles[0].pos_z[b] = nz_b;
        }
        (void)vy_b;

        cw->tiles[0].move_dir[a] = VF_MOVE_TO_DIR[dec_a.move_fwd + 1][dec_a.move_strafe + 1];
        cw->tiles[0].move_dir[b] = VF_MOVE_TO_DIR[dec_b.move_fwd + 1][dec_b.move_strafe + 1];

        if (!allow_ranged && d > 2.5f && dec_a.move_fwd > 0) fitness += 0.15f;

        if (dec_a.crouch_roll && (cw->tiles[0].active_cure_mask[a] & VF_CURE_ROLL)) {
            vf_cure_status(cw, a, VF_CURE_ROLL);
            fire_cured++;
            fitness += 20.0f;
        }

        cw->tiles[0].block_sector[a] = dec_a.sector;
        cw->tiles[0].block_sector[b] = dec_b.sector;
        if (dec_a.action_mask & 0x04u) cw->tiles[0].flags[a] |=  VF_FLAG_BLOCKING;
        else                           cw->tiles[0].flags[a] &= ~VF_FLAG_BLOCKING;
        if (dec_b.action_mask & 0x04u) cw->tiles[0].flags[b] |=  VF_FLAG_BLOCKING;
        else                           cw->tiles[0].flags[b] &= ~VF_FLAG_BLOCKING;

        float reach_a = cw->weapons[wpn_a].range + 0.2f;
        if (dec_a.action_mask & 0x03u) {
            vf_start_attack(cw, a, cw->tiles[0].move_dir[a], (dec_a.action_mask & 0x02u) != 0);
        }
        if (cw->tiles[0].atk_phase[a] == VF_ATK_ACTIVE && d <= reach_a) {
            float prev_b = cw->tiles[0].stamina[b] + cw->tiles[0].mana[b];
            vf_hit_result_t hr = vf_resolve_hit(cw, a, b,
                cw->tiles[0].pos_x[a], cw->tiles[0].pos_y[a] + 1.1f, cw->tiles[0].pos_z[a],
                dx / fmaxf(d, 1e-4f), dy / fmaxf(d, 1e-4f), dz / fmaxf(d, 1e-4f), cw->current_tick);
            if (hr.outcome != VF_HIT_MISS) {
                float dmg_dealt = prev_b - (cw->tiles[0].stamina[b] + cw->tiles[0].mana[b]);
                if (dmg_dealt > 0.0f) { melee_hits++; fitness += dmg_dealt * 0.8f; }
            }
        }

        /* Opponent 3-tick windup telegraph with randomized WASD directions (forces Parry & Clash!) */
        uint32_t phase_t = t & 7u;
        uint8_t  b_dir   = (uint8_t)(1u + (((t >> 3) + (seed & 7u)) & 7u));
        if (d <= cw->weapons[wpn_b].range + 0.3f && phase_t >= 4u && phase_t <= 6u) {
            cw->tiles[0].atk_phase[b]     = VF_ATK_WINDUP;
            cw->tiles[0].move_dir[b]      = b_dir;
            cw->tiles[0].attack_sector[b] = vf_move_to_attack_sector(b_dir);
            if (((t >> 3) + seed) & 1u) cw->tiles[0].flags[b] |=  VF_FLAG_INSURED_ATK;
            else                        cw->tiles[0].flags[b] &= ~VF_FLAG_INSURED_ATK;
        } else if (d <= cw->weapons[wpn_b].range + 0.3f && phase_t == 7u) {
            cw->tiles[0].atk_phase[b]     = VF_ATK_ACTIVE;
            cw->tiles[0].move_dir[b]      = b_dir;
            cw->tiles[0].attack_sector[b] = vf_move_to_attack_sector(b_dir);
            if (((t >> 3) + seed) & 1u) cw->tiles[0].flags[b] |=  VF_FLAG_INSURED_ATK;
            else                        cw->tiles[0].flags[b] &= ~VF_FLAG_INSURED_ATK;

            vf_hit_result_t hr_b = vf_resolve_hit(cw, b, a,
                cw->tiles[0].pos_x[b], cw->tiles[0].pos_y[b] + 1.1f, cw->tiles[0].pos_z[b],
                -dx / fmaxf(d, 1e-4f), -dy / fmaxf(d, 1e-4f), -dz / fmaxf(d, 1e-4f), cw->current_tick);
            if (hr_b.outcome == VF_HIT_PERFECT_BLOCK) { blocks++;  fitness += 18.0f; }
            else if (hr_b.outcome == VF_HIT_PARRIED)  { parries++; fitness += 80.0f; }
            else if (hr_b.outcome == VF_HIT_CLASH)    { clashes++; fitness += 30.0f; }
            cw->tiles[0].atk_phase[b] = VF_ATK_IDLE;
        }

        /* Ranged & Magic shots checked against 3D bit-world walls via DDA! */
        if (allow_ranged && (dec_a.action_mask & 0x08u) && d > 3.5f && (t % 12 == 0)) {
            vf_ray_hit_t wh = vf_bitworld_raycast(bw,
                cw->tiles[0].pos_x[a], cw->tiles[0].pos_y[a] + 1.3f, cw->tiles[0].pos_z[a],
                dx, dy, dz, d);
            if (!wh.hit) {
                cw->tiles[0].weapon_id[a] = 4;
                float prev_b = cw->tiles[0].stamina[b] + cw->tiles[0].mana[b];
                vf_hit_result_t hr = vf_resolve_hit(cw, a, b,
                    cw->tiles[0].pos_x[a], cw->tiles[0].pos_y[a] + 1.2f, cw->tiles[0].pos_z[a],
                    dx / fmaxf(d, 1e-4f), dy / fmaxf(d, 1e-4f), dz / fmaxf(d, 1e-4f), cw->current_tick);
                if (hr.outcome != VF_HIT_MISS) {
                    float dmg_dealt = prev_b - (cw->tiles[0].stamina[b] + cw->tiles[0].mana[b]);
                    if (dmg_dealt > 0.0f) { ranged_hits++; fitness += dmg_dealt * 0.6f; }
                }
                cw->tiles[0].weapon_id[a] = wpn_a;
            }
        }

        if (allow_magic && (dec_a.action_mask & 0x20u) && (t % 25 == 0)) {
            if (vf_cast_artifact(cw, a, b, 1, dx / fmaxf(d, 1e-4f), 0.0f, dz / fmaxf(d, 1e-4f)) == 1 && d < 25.0f) {
                magic_hits++;
                fitness += 6.0f;
            }
        }

        vf_step_combat_phases(cw, dt);
        vf_wheel_step(cw);
        vf_step_resources(cw, dt);
    }

    if (cw->tiles[0].flags[b] & VF_FLAG_STAND) fitness += 150.0f;
    if (cw->tiles[0].flags[a] & VF_FLAG_STAND) fitness -= 120.0f;
    if (melee_hits == 0 && ranged_hits == 0)   fitness -= 20.0f;

    if (tel_fp) {
        fprintf(tel_fp,
                "{\"gen\":%u,\"seed\":%u,\"fitness\":%.2f,\"stam_a\":%.1f,\"mana_a\":%.1f,"
                "\"melee_hits\":%u,\"ranged_hits\":%u,\"magic_hits\":%u,"
                "\"blocks\":%u,\"parries\":%u,\"clashes\":%u,\"fire_cured\":%u,\"fall_saved\":%u,\"win\":%d}\n",
                gen, seed, fitness, cw->tiles[0].stamina[a], cw->tiles[0].mana[a],
                melee_hits, ranged_hits, magic_hits, blocks, parries, clashes, fire_cured, fall_saved,
                (cw->tiles[0].flags[b] & VF_FLAG_STAND) ? 1 : 0);
    }
    return fitness;
}

typedef struct es_worker_ctx {
    const vf_ai_brain_t *base;
    const vf_ai_brain_t *hof;
    float *noise_table;
    float *rewards;
    uint32_t start_i, end_i;
    uint32_t gen, ticks_per_bout;
    float sigma;
} es_worker_ctx_t;

static void *es_worker_fn(void *arg) {
    es_worker_ctx_t *ctx = (es_worker_ctx_t *)arg;
    vf_combat_world_t *cw = aligned_alloc(64, (sizeof(*cw) + 63u) & ~63u);
    vf_bit_world_t    *bw = calloc(1, sizeof(*bw));
    init_arena_world(cw);

    vf_ai_brain_t cand;
    for (uint32_t i = ctx->start_i; i < ctx->end_i; ++i) {
        const float *eps = &ctx->noise_table[i * VF_AI_TOTAL_PARAMS];
        for (uint32_t p = 0; p < VF_AI_TOTAL_PARAMS; ++p) {
            cand.params[p] = ctx->base->params[p] + ctx->sigma * eps[p];
        }
        float r1 = eval_bout(cw, bw, &cand, ctx->base, ctx->gen * 97u + i, ctx->ticks_per_bout, NULL, ctx->gen);
        float r2 = eval_bout(cw, bw, &cand, ctx->hof,  ctx->gen * 97u + i + 1u, ctx->ticks_per_bout, NULL, ctx->gen);
        ctx->rewards[i] = 0.5f * (r1 + r2);
    }

    free(bw);
    free(cw);
    return NULL;
}

float vf_ai_train_es(vf_ai_brain_t *brain, const vf_ai_train_config_t *cfg) {
    uint32_t pop = cfg->population_size ? cfg->population_size : 16u;
    uint32_t thr = cfg->threads ? cfg->threads : 4u;
    if (thr > pop) thr = pop;

    vf_ai_brain_t hof        = *brain;
    vf_ai_brain_t best_brain = *brain;
    float best_avg50 = -1e9f;
    float win50_sum  = 0.0f;

    float *noise_table = malloc((size_t)pop * VF_AI_TOTAL_PARAMS * sizeof(float));
    float *rewards     = malloc((size_t)pop * sizeof(float));

    vf_combat_world_t *eval_cw = aligned_alloc(64, (sizeof(*eval_cw) + 63u) & ~63u);
    vf_bit_world_t    *eval_bw = calloc(1, sizeof(*eval_bw));
    init_arena_world(eval_cw);

    FILE *tel_fp = cfg->telemetry_jsonl_path ? fopen(cfg->telemetry_jsonl_path, "w") : NULL;
    uint32_t rng = 0xDEADBEEFu;
    float last_fit = 0.0f;

    for (uint32_t g = 0; g < cfg->generations; ++g) {
        for (uint32_t i = 0; i < pop * VF_AI_TOTAL_PARAMS; ++i) {
            uint32_t x = vf_rng32(&rng);
            noise_table[i] = ((float)(x & 0xFFFFu) / 32767.5f) - 1.0f;
        }

        pthread_t threads[32];
        es_worker_ctx_t ctxs[32];
        uint32_t chunk = (pop + thr - 1u) / thr;

        for (uint32_t t = 0; t < thr; ++t) {
            ctxs[t] = (es_worker_ctx_t){
                .base = brain, .hof = &hof,
                .noise_table = noise_table, .rewards = rewards,
                .start_i = t * chunk,
                .end_i = ((t + 1u) * chunk < pop) ? ((t + 1u) * chunk) : pop,
                .gen = g, .ticks_per_bout = cfg->ticks_per_bout, .sigma = cfg->sigma
            };
            pthread_create(&threads[t], NULL, es_worker_fn, &ctxs[t]);
        }
        for (uint32_t t = 0; t < thr; ++t) pthread_join(threads[t], NULL);

        float mean = 0.0f;
        for (uint32_t i = 0; i < pop; ++i) mean += rewards[i];
        mean /= (float)pop;

        float std = 0.0f;
        for (uint32_t i = 0; i < pop; ++i) std += (rewards[i] - mean) * (rewards[i] - mean);
        std = sqrtf(std / (float)pop + 1e-6f);

        float scale = cfg->learning_rate / ((float)pop * cfg->sigma);
        for (uint32_t p = 0; p < VF_AI_TOTAL_PARAMS; ++p) {
            float grad = 0.0f;
            for (uint32_t i = 0; i < pop; ++i) {
                float norm_r = (rewards[i] - mean) / std;
                grad += norm_r * noise_table[i * VF_AI_TOTAL_PARAMS + p];
            }
            /* L2 weight decay (0.9999f) prevents weight explosion over 100k+ gens */
            brain->params[p] = brain->params[p] * 0.9999f + scale * grad;
        }

        if ((g & 3u) == 0) hof = *brain;
        last_fit = eval_bout(eval_cw, eval_bw, brain, &hof, g * 131u + 1u, cfg->ticks_per_bout, tel_fp, g);
        win50_sum += last_fit;

        /* Best-Checkpoint Guard & Anti-Degradation Rollback every 50 generations */
        if ((g + 1u) % 50u == 0u) {
            float avg50 = win50_sum / 50.0f;
            win50_sum = 0.0f;
            if (avg50 > best_avg50) {
                best_avg50 = avg50;
                best_brain = *brain;
                if (cfg->weights_out_path) vf_ai_save_weights(&best_brain, cfg->weights_out_path);
            } else if (best_avg50 > 50.0f && avg50 < best_avg50 * 0.65f) {
                /* Rollback if weights drifted off optimum */
                *brain = best_brain;
                hof    = best_brain;
            }
        }
    }

    if (tel_fp) fclose(tel_fp);
    *brain = best_brain;
    if (cfg->weights_out_path) vf_ai_save_weights(brain, cfg->weights_out_path);
    free(eval_bw);
    free(eval_cw);
    free(noise_table);
    free(rewards);
    return best_avg50 > -1e8f ? best_avg50 : last_fit;
}
