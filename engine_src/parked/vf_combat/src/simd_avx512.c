#include "vf_combat.h"
#include <immintrin.h>

void vf_step_tile_avx512(vf_combat_tile_t *t,
                         const float *r_m_arr,
                         const float *c_m_arr,
                         const float *p_dmg_arr,
                         const float *alive_arr,
                         float dt)
{
    const __m512 v_dt   = _mm512_set1_ps(dt);
    const __m512 v_zero = _mm512_setzero_ps();

    __m512 alive_v  = _mm512_load_ps(alive_arr);
    __m512 stam     = _mm512_load_ps(t->stamina);
    __m512 stam_max = _mm512_load_ps(t->stamina_max);
    __m512 s_regen  = _mm512_load_ps(t->stamina_regen);
    __m512 b_stam   = _mm512_load_ps(t->channels[VF_CH_STAMINA_DOT]);
    __m512 r_m      = _mm512_load_ps(r_m_arr);
    __m512 c_m      = _mm512_load_ps(c_m_arr);

    __mmask16 pos_mask = _mm512_cmp_ps_mask(b_stam, v_zero, _CMP_GE_OQ);
    __m512   mult      = _mm512_mask_blend_ps(pos_mask, c_m, r_m);

    __m512 d_stam = _mm512_mul_ps(_mm512_add_ps(_mm512_mul_ps(s_regen, r_m), _mm512_mul_ps(b_stam, mult)), v_dt);
    stam          = _mm512_add_ps(stam, _mm512_mul_ps(d_stam, alive_v));
    stam          = _mm512_min_ps(stam, stam_max);
    _mm512_store_ps(t->stamina, stam);

    __m512 mana     = _mm512_load_ps(t->mana);
    __m512 mana_max = _mm512_load_ps(t->mana_max);
    __m512 m_regen  = _mm512_load_ps(t->mana_regen);
    __m512 b_mana   = _mm512_load_ps(t->channels[VF_CH_MANA_DOT]);
    __m512 p_dmg    = _mm512_load_ps(p_dmg_arr);

    __m512 d_mana = _mm512_mul_ps(_mm512_add_ps(_mm512_add_ps(m_regen, b_mana), p_dmg), v_dt);
    mana          = _mm512_add_ps(mana, _mm512_mul_ps(d_mana, alive_v));
    mana          = _mm512_min_ps(mana, mana_max);

    __mmask16 dead_m = _mm512_kand(_mm512_cmp_ps_mask(mana, v_zero, _CMP_LE_OQ),
                                   _mm512_cmp_ps_mask(alive_v, v_zero, _CMP_GT_OQ));
    mana = _mm512_mask_blend_ps(dead_m, mana, v_zero);
    _mm512_store_ps(t->mana, mana);

    if (dead_m) {
        __m512i flg = _mm512_load_si512(t->flags);
        flg = _mm512_mask_and_epi32(flg, dead_m, flg, _mm512_set1_epi32((int)~VF_FLAG_ALIVE));
        flg = _mm512_mask_or_epi32 (flg, dead_m, flg, _mm512_set1_epi32((int)VF_FLAG_STAND));
        _mm512_store_si512(t->flags, flg);
    }
}
