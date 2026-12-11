#include "vf_combat.h"
#include <immintrin.h>

void vf_step_tile_avx2(vf_combat_tile_t *t,
                       const float *r_m_arr,
                       const float *c_m_arr,
                       const float *p_dmg_arr,
                       const float *alive_arr,
                       float dt)
{
    const __m256 v_dt   = _mm256_set1_ps(dt);
    const __m256 v_zero = _mm256_setzero_ps();
    const __m256i v_alive_bit = _mm256_set1_epi32((int)VF_FLAG_ALIVE);
    const __m256i v_stand_bit = _mm256_set1_epi32((int)VF_FLAG_STAND);

    for (uint32_t off = 0; off < VF_TILE_WIDTH; off += 8) {
        __m256 alive_v  = _mm256_load_ps(&alive_arr[off]);
        __m256 stam     = _mm256_load_ps(&t->stamina[off]);
        __m256 stam_max = _mm256_load_ps(&t->stamina_max[off]);
        __m256 s_regen  = _mm256_load_ps(&t->stamina_regen[off]);
        __m256 b_stam   = _mm256_load_ps(&t->channels[VF_CH_STAMINA_DOT][off]);
        __m256 r_m      = _mm256_load_ps(&r_m_arr[off]);
        __m256 c_m      = _mm256_load_ps(&c_m_arr[off]);

        __m256 pos_mask = _mm256_cmp_ps(b_stam, v_zero, _CMP_GE_OQ);
        __m256 mult     = _mm256_blendv_ps(c_m, r_m, pos_mask);

        __m256 d_stam   = _mm256_mul_ps(_mm256_add_ps(_mm256_mul_ps(s_regen, r_m), _mm256_mul_ps(b_stam, mult)), v_dt);
        stam            = _mm256_add_ps(stam, _mm256_mul_ps(d_stam, alive_v));
        stam            = _mm256_min_ps(stam, stam_max);
        _mm256_store_ps(&t->stamina[off], stam);

        __m256 mana     = _mm256_load_ps(&t->mana[off]);
        __m256 mana_max = _mm256_load_ps(&t->mana_max[off]);
        __m256 m_regen  = _mm256_load_ps(&t->mana_regen[off]);
        __m256 b_mana   = _mm256_load_ps(&t->channels[VF_CH_MANA_DOT][off]);
        __m256 p_dmg    = _mm256_load_ps(&p_dmg_arr[off]);

        __m256 d_mana   = _mm256_mul_ps(_mm256_add_ps(_mm256_add_ps(m_regen, b_mana), p_dmg), v_dt);
        mana            = _mm256_add_ps(mana, _mm256_mul_ps(d_mana, alive_v));
        mana            = _mm256_min_ps(mana, mana_max);

        __m256 dead_f   = _mm256_and_ps(_mm256_cmp_ps(mana, v_zero, _CMP_LE_OQ),
                                        _mm256_cmp_ps(alive_v, v_zero, _CMP_GT_OQ));
        __m256i dead_i  = _mm256_castps_si256(dead_f);

        mana = _mm256_andnot_ps(dead_f, mana);
        _mm256_store_ps(&t->mana[off], mana);

        __m256i flg     = _mm256_load_si256((const __m256i *)&t->flags[off]);
        __m256i clr_al  = _mm256_andnot_si256(_mm256_and_si256(dead_i, v_alive_bit), flg);
        __m256i set_st  = _mm256_or_si256(clr_al, _mm256_and_si256(dead_i, v_stand_bit));
        _mm256_store_si256((__m256i *)&t->flags[off], set_st);
    }
}
