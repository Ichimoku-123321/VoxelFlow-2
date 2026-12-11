#include "vf_phys_pool.h"

#if defined(__AVX2__)
#  include <immintrin.h>
#endif

void vf_phys_integrate_avx2(vf_phys_world_t *pw, float dt) {
    if (!pw || pw->body_count == 0) return;
    uint32_t num_tiles = (pw->body_count + 7u) >> 3u; (void)num_tiles;

#if defined(__AVX2__)
    const __m256  v_dt       = _mm256_set1_ps(dt);
    const __m256  v_grav     = _mm256_set1_ps(-24.0f * dt);
    const __m256  v_drag     = _mm256_set1_ps(1.0f - 0.35f * dt);
    const __m256  v_stiff    = _mm256_set1_ps(-220.0f * dt);
    const __m256  v_damp     = _mm256_set1_ps(1.0f - 14.0f * dt);
    const __m256  v_min_def  = _mm256_set1_ps(-0.12f);
    const __m256  v_max_def  = _mm256_set1_ps(0.12f);
    const __m256  v_min_bend = _mm256_set1_ps(-0.25f);
    const __m256  v_max_bend = _mm256_set1_ps(0.25f);
    const __m256  v_zero     = _mm256_setzero_ps();
    const __m256  v_rd_gnd   = _mm256_set1_ps(1.0f - 10.0f * dt);
    const __m256  v_rd_air   = _mm256_set1_ps(1.0f - 0.5f * dt);

    const __m256i v_act_bit  = _mm256_set1_epi32((int)VF_PHYS_FLAG_ACTIVE);
    const __m256i v_grav_bit = _mm256_set1_epi32((int)VF_PHYS_FLAG_GRAVITY);
    const __m256i v_fly_bit  = _mm256_set1_epi32((int)VF_BODY_FLAG_FLY);
    const __m256i v_gnd_bit  = _mm256_set1_epi32((int)VF_PHYS_FLAG_ONGROUND);
    const __m256i v_zero_i   = _mm256_setzero_si256();

    for (uint32_t ti = 0; ti < num_tiles; ++ti) {
        vf_phys_tile8_t *t = &pw->tiles[ti];

        _mm256_store_ps(t->prev_px, _mm256_load_ps(t->px));
        _mm256_store_ps(t->prev_py, _mm256_load_ps(t->py));
        _mm256_store_ps(t->prev_pz, _mm256_load_ps(t->pz));

        /* Vectorized TTL countdown & expiration mask */
        __m256i fl    = _mm256_load_si256((const __m256i *)t->flags);
        __m256  ttl   = _mm256_load_ps(t->ttl);
        __m256  has_t = _mm256_cmp_ps(ttl, v_zero, _CMP_GE_OQ);
        __m256  nttl  = _mm256_sub_ps(ttl, _mm256_and_ps(v_dt, has_t));
        _mm256_store_ps(t->ttl, nttl);

        __m256  exp_f = _mm256_and_ps(has_t, _mm256_cmp_ps(nttl, v_zero, _CMP_LE_OQ));
        fl = _mm256_andnot_si256(_mm256_castps_si256(exp_f), fl);
        /* Keep only VF_PHYS_FLAG_ACTIVE cleared for expired lanes */
        __m256i orig_fl = _mm256_load_si256((const __m256i *)t->flags);
        __m256i clear_act = _mm256_and_si256(_mm256_castps_si256(exp_f), v_act_bit);
        fl = _mm256_andnot_si256(clear_act, orig_fl);
        _mm256_store_si256((__m256i *)t->flags, fl);

        /* Branchless AVX2 gravity mask: (ACTIVE && GRAVITY && !FLY) */
        __m256i m_act = _mm256_cmpeq_epi32(_mm256_and_si256(fl, v_act_bit), v_act_bit);
        __m256i m_grv = _mm256_cmpeq_epi32(_mm256_and_si256(fl, v_grav_bit), v_grav_bit);
        __m256i m_fly = _mm256_cmpeq_epi32(_mm256_and_si256(fl, v_fly_bit), v_zero_i);
        __m256  v_gm  = _mm256_castsi256_ps(_mm256_and_si256(m_act, _mm256_and_si256(m_grv, m_fly)));

        __m256 vx = _mm256_mul_ps(_mm256_load_ps(t->vx), v_drag);
        __m256 vy = _mm256_add_ps(_mm256_load_ps(t->vy), _mm256_and_ps(v_grav, v_gm));
        __m256 vz = _mm256_mul_ps(_mm256_load_ps(t->vz), v_drag);
        _mm256_store_ps(t->vx, vx);
        _mm256_store_ps(t->vy, vy);
        _mm256_store_ps(t->vz, vz);

        /* FMA3 damped spring harmonic oscillators */
        __m256 def  = _mm256_load_ps(t->deform);
        __m256 dvel = _mm256_load_ps(t->deform_vel);
        dvel = _mm256_mul_ps(_mm256_fmadd_ps(def, v_stiff, dvel), v_damp);
        def  = _mm256_fmadd_ps(dvel, v_dt, def);
        def  = _mm256_max_ps(v_min_def, _mm256_min_ps(v_max_def, def));
        _mm256_store_ps(t->deform_vel, dvel);
        _mm256_store_ps(t->deform, def);

        __m256 bx  = _mm256_load_ps(t->bend_x);
        __m256 bvx = _mm256_load_ps(t->bend_vx);
        bvx = _mm256_mul_ps(_mm256_fmadd_ps(bx, v_stiff, bvx), v_damp);
        bx  = _mm256_fmadd_ps(bvx, v_dt, bx);
        bx  = _mm256_max_ps(v_min_bend, _mm256_min_ps(v_max_bend, bx));
        _mm256_store_ps(t->bend_vx, bvx);
        _mm256_store_ps(t->bend_x, bx);

        __m256 bz  = _mm256_load_ps(t->bend_z);
        __m256 bvz = _mm256_load_ps(t->bend_vz);
        bvz = _mm256_mul_ps(_mm256_fmadd_ps(bz, v_stiff, bvz), v_damp);
        bz  = _mm256_fmadd_ps(bvz, v_dt, bz);
        bz  = _mm256_max_ps(v_min_bend, _mm256_min_ps(v_max_bend, bz));
        _mm256_store_ps(t->bend_vz, bvz);
        _mm256_store_ps(t->bend_z, bz);

        __m256  m_gnd = _mm256_castsi256_ps(_mm256_cmpeq_epi32(_mm256_and_si256(fl, v_gnd_bit), v_gnd_bit));
        __m256  rdamp = _mm256_blendv_ps(v_rd_air, v_rd_gnd, m_gnd);
        __m256  rvel  = _mm256_mul_ps(_mm256_load_ps(t->rot_vel), rdamp);
        __m256  rang  = _mm256_fmadd_ps(rvel, v_dt, _mm256_load_ps(t->rot_angle));
        _mm256_store_ps(t->rot_vel, rvel);
        _mm256_store_ps(t->rot_angle, rang);
    }
#else
    vf_phys_integrate_avx1(pw, dt);
#endif
}
