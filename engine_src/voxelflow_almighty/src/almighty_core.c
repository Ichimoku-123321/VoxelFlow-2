#include "vf_almighty.h"
#include <string.h>
#include <math.h>

static inline uint32_t vf_xorshift32(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

void vf_almighty_init(vf_almighty_world_t *aw, uint32_t seed) {
    memset(aw, 0, sizeof(*aw));
    aw->rng_state = seed ? seed : 0xCAFEBABEu;
    /* Default all cells to walkable land (1.0f) */
    for (uint32_t ti = 0; ti < VF_MACRO_TILES; ++ti) {
        for (uint32_t l = 0; l < 8; ++l) {
            aw->tiles[ti].walkable[l]   = 1.0f;
            aw->scratch[ti].walkable[l] = 1.0f;
        }
    }
    aw->squad.ai_reaction_ticks = 8;
    aw->squad.loot_mult         = 1.0f;
    aw->squad.gear_break_chance = 0.01f;
}

void vf_almighty_set_cell(vf_almighty_world_t *aw, uint32_t cx, uint32_t cz,
                          uint8_t faction_id, float horde, float nest,
                          float noise, int is_land)
{
    if (cx >= VF_MACRO_W || cz >= VF_MACRO_H) return;
    uint32_t idx = cz * VF_MACRO_W + cx;
    uint32_t ti  = idx >> 3;
    uint32_t ln  = idx & 7u;
    vf_macro_tile_t *t = &aw->tiles[ti];
    t->faction_id[ln]  = faction_id;
    t->horde_count[ln] = is_land ? horde : 0.0f;
    t->nest_power[ln]  = is_land ? nest  : 0.0f;
    t->noise_heat[ln]  = noise;
    t->walkable[ln]    = is_land ? 1.0f : 0.0f;
}

void vf_almighty_get_cell(const vf_almighty_world_t *aw, uint32_t cx, uint32_t cz,
                          uint8_t *out_fac, float *out_horde)
{
    if (cx >= VF_MACRO_W || cz >= VF_MACRO_H) {
        if (out_fac) *out_fac = 0;
        if (out_horde) *out_horde = 0.0f;
        return;
    }
    uint32_t idx = cz * VF_MACRO_W + cx;
    const vf_macro_tile_t *t = &aw->tiles[idx >> 3];
    uint32_t ln = idx & 7u;
    if (out_fac)   *out_fac   = t->faction_id[ln];
    if (out_horde) *out_horde = t->horde_count[ln];
}

/* ============================================================================
 * O(N) Squad Center-of-Mass "Prime" (0..100%) + Dynamic Almighty Levers
 * ============================================================================ */

void vf_almighty_update_squad(vf_almighty_world_t *aw) {
    vf_squad_telemetry_t *sq = &aw->squad;
    uint32_t n = sq->count;
    if (n == 0) return;
    if (n > VF_MAX_SQUAD) n = VF_MAX_SQUAD;

    float sx = 0.0f, sz = 0.0f;
    for (uint32_t i = 0; i < n; ++i) {
        sx        += sq->pos_x[i];
        sz        += sq->pos_z[i];
    }
    sq->center_x = sx / (float)n;
    sq->center_z = sz / (float)n;

    /* Prime falls from 100% (<= 1 chunk / 16 blocks) to 0% at ~200 blocks */
    const float max_dist_sq = 200.0f * 200.0f;
    float effective_power = 0.0f;

    for (uint32_t i = 0; i < n; ++i) {
        float dx = sq->pos_x[i] - sq->center_x;
        float dz = sq->pos_z[i] - sq->center_z;
        float d2 = dx * dx + dz * dz;
        float p  = 1.0f - (d2 / max_dist_sq);
        if (p < 0.0f) p = 0.0f;
        if (p > 1.0f) p = 1.0f;
        sq->prime_pct[i] = p * 100.0f;
        effective_power += sq->player_kpi[i] * (0.3f + 0.7f * p);
    }

    sq->total_squad_power = effective_power;

    /* Tension scales 0..1 with squad efficiency (normalized around 1000 power) */
    float tension = effective_power / 1000.0f;
    if (tension < 0.0f) tension = 0.0f;
    if (tension > 1.0f) tension = 1.0f;
    sq->tension = tension;

    /* Dynamic AI reaction: 10 ticks (500ms) when weak -> 1 tick (50ms) when dominating! */
    int react = (int)(10.0f - tension * 9.0f + 0.5f);
    if (react < 1)  react = 1;
    if (react > 10) react = 10;
    sq->ai_reaction_ticks = (uint8_t)react;

    /* Stingier loot and higher gear wear as squad dominates */
    sq->loot_mult         = 1.4f - tension * 0.9f;
    sq->gear_break_chance = 0.005f + tension * 0.095f;
}

/* ============================================================================
 * Branchless 2D Cellular Automaton (Zero-multiply for empty/ocean cells)
 * ============================================================================ */

void vf_almighty_step_automaton(vf_almighty_world_t *aw) {
    /* Copy current tiles to scratch */
    memcpy(aw->scratch, aw->tiles, sizeof(aw->tiles));

    /* Squad center mapped into macro grid (centered at 32,32 for local 512x512 window) */
    uint32_t sq_cx = 32u, sq_cz = 32u;
    float tension = aw->squad.tension;

    float best_lightning_score = -1.0f;
    uint32_t best_lx = 32u, best_lz = 32u;

    for (uint32_t cz = 1; cz < VF_MACRO_H - 1u; ++cz) {
        for (uint32_t cx = 1; cx < VF_MACRO_W - 1u; ++cx) {
            uint32_t idx = cz * VF_MACRO_W + cx;
            uint32_t ti  = idx >> 3;
            uint32_t ln  = idx & 7u;

            float walk  = aw->tiles[ti].walkable[ln];
            float horde = aw->tiles[ti].horde_count[ln] * walk;
            float nest  = aw->tiles[ti].nest_power[ln] * walk;
            float noise = aw->tiles[ti].noise_heat[ln];
            uint8_t fac = aw->tiles[ti].faction_id[ln];

            /* Track highest noise_heat cell near squad for targeted lightning */
            float d_sq = (float)((int32_t)cx - (int32_t)sq_cx) * (float)((int32_t)cx - (int32_t)sq_cx)
                       + (float)((int32_t)cz - (int32_t)sq_cz) * (float)((int32_t)cz - (int32_t)sq_cz);
            if (d_sq <= 64.0f && noise > best_lightning_score) {
                best_lightning_score = noise;
                best_lx = cx; best_lz = cz;
            }

            /* Logistic fauna/horde growth capped at 120 per cell (branchless via walk) */
            float growth = nest * 0.15f * (1.0f - (horde / 120.0f));
            if (growth < 0.0f) growth = 0.0f;
            float cur_horde = (horde + growth) * walk;

            /* Migrate 20% of horde toward highest attractor (noise + squad center if high tension) */
            if (cur_horde > 1.0f && fac != VF_FAC_NONE) {
                static const int32_t DX[4] = { 1, -1, 0,  0 };
                static const int32_t DZ[4] = { 0,  0, 1, -1 };

                int best_d = -1;
                float best_attr = -1.0f;
                for (int d = 0; d < 4; ++d) {
                    uint32_t nx = (uint32_t)((int32_t)cx + DX[d]);
                    uint32_t nz = (uint32_t)((int32_t)cz + DZ[d]);
                    uint32_t nidx = nz * VF_MACRO_W + nx;
                    uint32_t nti  = nidx >> 3, nln = nidx & 7u;

                    float nwalk = aw->tiles[nti].walkable[nln];
                    float nd2   = (float)((int32_t)nx - (int32_t)sq_cx) * (float)((int32_t)nx - (int32_t)sq_cx)
                                + (float)((int32_t)nz - (int32_t)sq_cz) * (float)((int32_t)nz - (int32_t)sq_cz);
                    /* High tension pulls opposing factions directly toward squad windows! */
                    float pull  = aw->tiles[nti].noise_heat[nln] + (tension * 40.0f) / (1.0f + nd2);
                    float score = pull * nwalk; /* Ocean always scores 0.0f */
                    if (nwalk > 0.5f && score > best_attr) {
                        best_attr = score;
                        best_d    = d;
                    }
                }

                if (best_d >= 0) {
                    float move_amt = cur_horde * 0.25f;
                    cur_horde -= move_amt;

                    uint32_t nx = (uint32_t)((int32_t)cx + DX[best_d]);
                    uint32_t nz = (uint32_t)((int32_t)cz + DZ[best_d]);
                    uint32_t nidx = nz * VF_MACRO_W + nx;
                    uint32_t nti  = nidx >> 3, nln = nidx & 7u;

                    uint8_t nfac = aw->scratch[nti].faction_id[nln];
                    if (nfac == VF_FAC_NONE || nfac == fac) {
                        aw->scratch[nti].faction_id[nln]   = fac;
                        aw->scratch[nti].horde_count[nln] += move_amt;
                    } else {
                        /* Faction clash! Both sides take realistic attrition */
                        float nh = aw->scratch[nti].horde_count[nln];
                        if (move_amt > nh) {
                            aw->scratch[nti].horde_count[nln] = (move_amt - nh) * 0.8f;
                            aw->scratch[nti].faction_id[nln]  = fac;
                        } else {
                            aw->scratch[nti].horde_count[nln] = (nh - move_amt) * 0.8f;
                        }
                    }
                }
            }

            aw->scratch[ti].horde_count[ln] = cur_horde;
        }
    }

    memcpy(aw->tiles, aw->scratch, sizeof(aw->tiles));

    /* Trigger lightning on noisy Create/airship cell when tension is elevated */
    if (tension >= 0.5f && best_lightning_score > 10.0f) {
        aw->squad.lightning_pending = 1;
        aw->squad.lightning_cell_x  = best_lx;
        aw->squad.lightning_cell_z  = best_lz;
    } else {
        aw->squad.lightning_pending = 0;
    }

    aw->macro_tick++;
}
