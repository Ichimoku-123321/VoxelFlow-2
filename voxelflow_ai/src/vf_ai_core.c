#include "vf_ai.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static inline float vf_rand_norm(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *state = x;
    return ((float)(x & 0xFFFFu) / 32767.5f) - 1.0f;
}

static inline float vf_clamp01(float v) {
    return (v < 0.0f) ? 0.0f : (v > 1.0f ? 1.0f : v);
}

void vf_ai_init_random(vf_ai_brain_t *brain, uint32_t seed) {
    uint32_t rng = seed ? seed : 0x1337BEEFu;
    for (uint32_t i = 0; i < VF_AI_TOTAL_PARAMS; ++i) {
        brain->params[i] = vf_rand_norm(&rng) * 0.25f;
    }
}

void vf_ai_extract_inputs(const vf_combat_world_t *w,
                          uint32_t self_id, uint32_t target_id,
                          float skill, float role_flank, uint32_t *rng,
                          float out_in[VF_AI_IN])
{
    memset(out_in, 0, sizeof(float) * VF_AI_IN);
    if (self_id >= w->entity_count || target_id >= w->entity_count) return;

    uint32_t s_ti = self_id >> VF_TILE_SHIFT, s_ln = self_id & VF_TILE_MASK;
    uint32_t t_ti = target_id >> VF_TILE_SHIFT, t_ln = target_id & VF_TILE_MASK;
    const vf_combat_tile_t *st = &w->tiles[s_ti];
    const vf_combat_tile_t *tt = &w->tiles[t_ti];

    const vf_weapon_spec_t *swpn = &w->weapons[st->weapon_id[s_ln]];
    const vf_weapon_spec_t *twpn = &w->weapons[tt->weapon_id[t_ln]];

    /* 0..3: Self vital ratios */
    out_in[0] = vf_clamp01(st->stamina[s_ln] / fmaxf(st->stamina_max[s_ln], 1.0f));
    out_in[1] = vf_clamp01(st->mana[s_ln]    / fmaxf(st->mana_max[s_ln], 1.0f));
    out_in[2] = vf_clamp01(st->armor_durability[VF_ZONE_TORSO][s_ln] / 100.0f);
    out_in[3] = (st->flags[s_ln] & VF_FLAG_CLASH) ? 1.0f : 0.0f;

    /* 4..9: Self Arsenal capabilities (Melee / Ranged / Magic) */
    out_in[4] = vf_clamp01(swpn->range / 10.0f);
    out_in[5] = vf_clamp01(fabsf(swpn->damage) / fmaxf(tt->stamina_max[t_ln], 1.0f));
    out_in[6] = (swpn->block_sector_mask != 0) ? 1.0f : 0.0f;
    out_in[7] = (swpn->flags & VF_WPN_RANGED) ? 1.0f : 0.0f;
    out_in[8] = (st->mana[s_ln] >= 15.0f && st->channels[VF_CH_SILENCE_MASK][s_ln] <= 0.5f) ? 1.0f : 0.0f;
    out_in[9] = (float)st->atk_phase[s_ln] / 3.0f;

    /* 10..17: 8 Universal Status Channels */
    for (uint32_t ch = 0; ch < VF_CH_COUNT; ++ch) {
        out_in[10u + ch] = tanhf(st->channels[ch][s_ln] * 0.1f);
    }

    /* 18..20: Cure bitmask hints (can roll / water / antidote) */
    out_in[18] = (st->active_cure_mask[s_ln] & VF_CURE_ROLL)  ? 1.0f : 0.0f;
    out_in[19] = (st->active_cure_mask[s_ln] & VF_CURE_WATER) ? 1.0f : 0.0f;
    out_in[20] = cosf((float)tt->attack_sector[t_ln] * 0.78539816339f);

    /* 21..25: Target relative geometry & distance */
    float dx = tt->pos_x[t_ln] - st->pos_x[s_ln];
    float dy = tt->pos_y[t_ln] - st->pos_y[s_ln];
    float dz = tt->pos_z[t_ln] - st->pos_z[s_ln];
    float dist = sqrtf(dx * dx + dy * dy + dz * dz);
    out_in[21] = (dist > 1e-4f) ? (dx / dist) : 0.0f;
    out_in[22] = (dist > 1e-4f) ? (dy / dist) : 0.0f;
    out_in[23] = (dist > 1e-4f) ? (dz / dist) : 0.0f;
    out_in[24] = vf_clamp01(dist / 32.0f);
    out_in[25] = (dist <= swpn->range) ? 1.0f : 0.0f;

    /* 26..33: Target combat state + 9th Line (aim) + skill noise */
    float noise = (1.0f - vf_clamp01(skill)) * 0.65f;
    float n1 = noise * vf_rand_norm(rng);
    float n2 = noise * vf_rand_norm(rng);

    out_in[26] = vf_clamp01(tt->stamina[t_ln] / fmaxf(tt->stamina_max[t_ln], 1.0f));
    out_in[27] = vf_clamp01(tt->mana[t_ln]    / fmaxf(tt->mana_max[t_ln], 1.0f));
    out_in[28] = (tt->atk_phase[t_ln] == VF_ATK_WINDUP || tt->atk_phase[t_ln] == VF_ATK_ACTIVE) ? 1.0f : 0.0f;
    out_in[29] = sinf((float)tt->attack_sector[t_ln] * 0.78539816339f) + n1;
    out_in[30] = (tt->flags[t_ln] & VF_FLAG_INSURED_ATK) ? 1.0f : 0.0f;
    out_in[31] = (tt->flags[t_ln] & VF_FLAG_BLOCKING)    ? 1.0f : 0.0f;
    out_in[32] = vf_clamp01(fabsf(twpn->damage) / fmaxf(st->stamina_max[s_ln], 1.0f));

    /* 9th Line: Enemy look vector dot toward self + aim height hint */
    float fwd_x, fwd_y, fwd_z;
    vf_quat_rotate_vec3(tt->quat_x[t_ln], tt->quat_y[t_ln], tt->quat_z[t_ln], tt->quat_w[t_ln],
                        0.0f, 0.0f, 1.0f, 0, &fwd_x, &fwd_y, &fwd_z);
    out_in[33] = (dist > 1e-4f) ? ((-dx * fwd_x - dz * fwd_z) / dist + n2) : 0.0f;

    /* 34..35: Commander role & structure target flag */
    out_in[34] = role_flank;
    out_in[35] = (tt->flags[t_ln] & VF_FLAG_STRUCTURE) ? 1.0f : 0.0f;
}

void vf_ai_forward(const vf_ai_brain_t *brain,
                   const float in[VF_AI_IN],
                   vf_ai_decision_t *out_dec)
{
    const float *w1 = brain->params;
    const float *b1 = w1 + VF_AI_W1_SZ;
    const float *w2 = b1 + VF_AI_H1;
    const float *b2 = w2 + VF_AI_W2_SZ;
    const float *w3 = b2 + VF_AI_H2;
    const float *b3 = w3 + VF_AI_W3_SZ;

    float h1[VF_AI_H1];
    for (uint32_t j = 0; j < VF_AI_H1; ++j) {
        float acc = b1[j];
        for (uint32_t i = 0; i < VF_AI_IN; ++i) {
            acc += in[i] * w1[i * VF_AI_H1 + j];
        }
        h1[j] = (acc > 0.0f) ? acc : (0.1f * acc); /* LeakyReLU */
    }

    float h2[VF_AI_H2];
    for (uint32_t j = 0; j < VF_AI_H2; ++j) {
        float acc = b2[j];
        for (uint32_t i = 0; i < VF_AI_H1; ++i) {
            acc += h1[i] * w2[i * VF_AI_H2 + j];
        }
        h2[j] = (acc > 0.0f) ? acc : (0.1f * acc);
    }

    float out[VF_AI_OUT];
    for (uint32_t j = 0; j < VF_AI_OUT; ++j) {
        float acc = b3[j];
        for (uint32_t i = 0; i < VF_AI_H2; ++i) {
            acc += h2[i] * w3[i * VF_AI_OUT + j];
        }
        out[j] = acc;
    }

    out_dec->move_fwd    = (out[VF_OUT_MOVE_FWD] > 0.25f) ? 1 : (out[VF_OUT_MOVE_FWD] < -0.25f ? -1 : 0);
    out_dec->move_strafe = (out[VF_OUT_MOVE_STRAFE] > 0.25f) ? 1 : (out[VF_OUT_MOVE_STRAFE] < -0.25f ? -1 : 0);
    out_dec->jump_dodge  = (out[VF_OUT_JUMP_DODGE] > 0.0f) ? 1u : 0u;
    out_dec->sprint      = (out[VF_OUT_SPRINT] > 0.0f) ? 1u : 0u;
    out_dec->crouch_roll = (out[VF_OUT_CROUCH_ROLL] > 0.0f) ? 1u : 0u;

    uint8_t best_sec = 0;
    float best_val = out[VF_OUT_SEC0];
    for (uint8_t s = 1; s < 8; ++s) {
        if (out[VF_OUT_SEC0 + s] > best_val) {
            best_val = out[VF_OUT_SEC0 + s];
            best_sec = s;
        }
    }
    out_dec->sector = best_sec;

    uint8_t mask = 0;
    for (int k = 0; k < 8; ++k) {
        if (out[VF_OUT_MELEE_ATK + k] > 0.0f) mask |= (uint8_t)(1u << k);
    }
    out_dec->action_mask = mask;
}

int vf_ai_save_weights(const vf_ai_brain_t *brain, const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    uint32_t magic = 0x56464149u; /* 'VFAI' */
    uint32_t cnt   = VF_AI_TOTAL_PARAMS;
    fwrite(&magic, sizeof(magic), 1, f);
    fwrite(&cnt, sizeof(cnt), 1, f);
    fwrite(brain->params, sizeof(float), VF_AI_TOTAL_PARAMS, f);
    fclose(f);
    return 0;
}

int vf_ai_load_weights(vf_ai_brain_t *brain, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    uint32_t magic = 0, cnt = 0;
    if (fread(&magic, sizeof(magic), 1, f) != 1 || magic != 0x56464149u ||
        fread(&cnt, sizeof(cnt), 1, f) != 1 || cnt != VF_AI_TOTAL_PARAMS ||
        fread(brain->params, sizeof(float), VF_AI_TOTAL_PARAMS, f) != VF_AI_TOTAL_PARAMS)
    {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}
