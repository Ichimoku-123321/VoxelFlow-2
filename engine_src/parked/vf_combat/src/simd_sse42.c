#include "vf_combat.h"
#include <smmintrin.h>

void vf_step_tile_sse42(vf_combat_tile_t *t,
                        const float *r_m_arr,
                        const float *c_m_arr,
                        const float *p_dmg_arr,
                        const float *alive_arr,
                        float dt)
{
    const __m128 v_dt   = _mm_set1_ps(dt);
    const __m128 v_zero = _mm_setzero_ps();

    for (uint32_t off = 0; off < VF_TILE_WIDTH; off += 4) {
        __m128 alive_v  = _mm_load_ps(&alive_arr[off]);
        __m128 stam     = _mm_load_ps(&t->stamina[off]);
        __m128 stam_max = _mm_load_ps(&t->stamina_max[off]);
        __m128 s_regen  = _mm_load_ps(&t->stamina_regen[off]);
        __m128 b_stam   = _mm_load_ps(&t->channels[VF_CH_STAMINA_DOT][off]);
        __m128 r_m      = _mm_load_ps(&r_m_arr[off]);
        __m128 c_m      = _mm_load_ps(&c_m_arr[off]);

        __m128 pos_mask = _mm_cmpge_ps(b_stam, v_zero);
        __m128 mult     = _mm_blendv_ps(c_m, r_m, pos_mask);

        __m128 d_stam   = _mm_mul_ps(_mm_add_ps(_mm_mul_ps(s_regen, r_m), _mm_mul_ps(b_stam, mult)), v_dt);
        stam            = _mm_add_ps(stam, _mm_mul_ps(d_stam, alive_v));
        stam            = _mm_min_ps(stam, stam_max);
        _mm_store_ps(&t->stamina[off], stam);

        __m128 mana     = _mm_load_ps(&t->mana[off]);
        __m128 mana_max = _mm_load_ps(&t->mana_max[off]);
        __m128 m_regen  = _mm_load_ps(&t->mana_regen[off]);
        __m128 b_mana   = _mm_load_ps(&t->channels[VF_CH_MANA_DOT][off]);
        __m128 p_dmg    = _mm_load_ps(&p_dmg_arr[off]);

        __m128 d_mana   = _mm_mul_ps(_mm_add_ps(_mm_add_ps(m_regen, b_mana), p_dmg), v_dt);
        mana            = _mm_add_ps(mana, _mm_mul_ps(d_mana, alive_v));
        mana            = _mm_min_ps(mana, mana_max);
        _mm_store_ps(&t->mana[off], mana);

        __m128 dead_mana = _mm_and_ps(_mm_cmple_ps(mana, v_zero), _mm_cmpgt_ps(alive_v, v_zero));
        int mask = _mm_movemask_ps(dead_mana);
        if (mask) {
            for (int k = 0; k < 4; ++k) {
                if (mask & (1 << k)) {
                    t->mana[off + k]   = 0.0f;
                    t->flags[off + k] &= ~VF_FLAG_ALIVE;
                    t->flags[off + k] |=  VF_FLAG_STAND;
                }
            }
        }
    }
}
