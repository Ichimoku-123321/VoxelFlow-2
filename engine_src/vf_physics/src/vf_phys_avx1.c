#include "vf_phys_pool.h"
#include <math.h>
#include <string.h>

#if defined(__AVX__)
#  include <immintrin.h>
#endif

void vf_phys_init(vf_phys_world_t *pw) {
    if (!pw) return;
    memset(pw, 0, sizeof(*pw));
}

void vf_phys_set_box_collider(vf_phys_world_t *pw, vf_world_box_hits_fn fn) {
    if (pw) pw->box_hits = fn;
}

int vf_phys_has_avx2(void) {
#if (defined(__GNUC__) || defined(__clang__)) && (defined(__x86_64__) || defined(_M_X64))
    return __builtin_cpu_supports("avx2") ? 1 : 0;
#else
    return 0;
#endif
}

void vf_phys_integrate_auto(vf_phys_world_t *pw, float dt) {
    static int avx2_cached = -1;
    if (avx2_cached < 0) avx2_cached = vf_phys_has_avx2();
    if (avx2_cached) vf_phys_integrate_avx2(pw, dt);
    else             vf_phys_integrate_avx1(pw, dt);
}

uint32_t vf_phys_spawn_ex(vf_phys_world_t *pw, uint8_t kind, uint16_t tex_layer,
                          float x, float y, float z, float vx, float vy, float vz,
                          float half_w, float half_h, float mass, float restitution,
                          float friction, float durability, float ttl_sec, uint32_t flags)
{
    if (!pw) return UINT32_MAX;
    uint32_t id = UINT32_MAX;

    /* Slot 0 is reserved for player when body_count == 0; recycle inactive slots >= 1 */
    if (pw->body_count > 1u) {
        for (uint32_t s = 1u; s < pw->body_count; ++s) {
            if (!(pw->tiles[s >> 3u].flags[s & 7u] & VF_PHYS_FLAG_ACTIVE)) {
                id = s;
                break;
            }
        }
    }
    if (id == UINT32_MAX) {
        if (pw->body_count >= VF_PHYS_MAX_BODIES) return UINT32_MAX;
        id = pw->body_count++;
    }

    uint32_t ti = id >> 3u;
    uint32_t ln = id & 7u;
    vf_phys_tile8_t *t = &pw->tiles[ti];

    t->px[ln] = x; t->py[ln] = y; t->pz[ln] = z;
    t->prev_px[ln] = x; t->prev_py[ln] = y; t->prev_pz[ln] = z;
    t->vx[ln] = vx; t->vy[ln] = vy; t->vz[ln] = vz;
    t->half_w[ln] = half_w;
    t->half_h[ln] = half_h;
    t->inv_mass[ln] = (mass > 1e-4f) ? (1.0f / mass) : 0.0f;
    t->restitution[ln] = restitution;
    t->friction[ln] = friction;
    t->durability[ln] = durability;
    t->deform[ln] = 0.0f;
    t->deform_vel[ln] = 0.0f;
    t->bend_x[ln] = 0.0f;
    t->bend_z[ln] = 0.0f;
    t->bend_vx[ln] = 0.0f;
    t->bend_vz[ln] = 0.0f;
    t->rot_angle[ln] = 0.0f;
    t->rot_vel[ln] = (kind == VF_BODY_ITEM || kind == VF_BODY_WEAPON) ? 3.5f : 0.0f;
    t->ttl[ln] = ttl_sec;
    t->rest_timer[ln] = 0.0f;
    t->flags[ln] = flags | VF_PHYS_FLAG_ACTIVE;
    t->tex_layer[ln] = tex_layer;
    t->item_id[ln]   = 0u;
    t->kind[ln] = kind;
    t->item_count[ln] = 1u;
    return id;
}

uint32_t vf_phys_spawn(vf_phys_world_t *pw, uint8_t kind, uint16_t tex_layer,
                       float x, float y, float z, float vx, float vy, float vz,
                       float half_w, float half_h, float mass, float restitution,
                       float durability, uint32_t flags)
{
    float ttl = (kind == VF_BODY_ITEM) ? 45.0f : -1.0f;
    return vf_phys_spawn_ex(pw, kind, tex_layer, x, y, z, vx, vy, vz,
                            half_w, half_h, mass, restitution, 0.75f, durability, ttl, flags);
}

void vf_phys_integrate_avx1(vf_phys_world_t *pw, float dt) {
    if (!pw || pw->body_count == 0) return;
    uint32_t num_tiles = (pw->body_count + 7u) >> 3u;

#if defined(__AVX__)
    const __m256 v_dt       = _mm256_set1_ps(dt);
    const __m256 v_grav     = _mm256_set1_ps(-24.0f * dt);
    const __m256 v_drag     = _mm256_set1_ps(1.0f - 0.35f * dt);
    const __m256 v_stiff    = _mm256_set1_ps(-220.0f * dt);
    const __m256 v_damp     = _mm256_set1_ps(1.0f - 14.0f * dt);
    const __m256 v_min_def  = _mm256_set1_ps(-0.12f);
    const __m256 v_max_def  = _mm256_set1_ps(0.12f);
    const __m256 v_min_bend = _mm256_set1_ps(-0.25f);
    const __m256 v_max_bend = _mm256_set1_ps(0.25f);

    for (uint32_t ti = 0; ti < num_tiles; ++ti) {
        vf_phys_tile8_t *t = &pw->tiles[ti];

        _mm256_store_ps(t->prev_px, _mm256_load_ps(t->px));
        _mm256_store_ps(t->prev_py, _mm256_load_ps(t->py));
        _mm256_store_ps(t->prev_pz, _mm256_load_ps(t->pz));

        __m256 vx = _mm256_load_ps(t->vx);
        __m256 vy = _mm256_load_ps(t->vy);
        __m256 vz = _mm256_load_ps(t->vz);

        _Alignas(32) float gmask[8];
        _Alignas(32) float rdamp[8];
        for (uint32_t ln = 0; ln < 8u; ++ln) {
            uint32_t fl = t->flags[ln];
            if ((fl & VF_PHYS_FLAG_ACTIVE) && t->ttl[ln] >= 0.0f) {
                t->ttl[ln] -= dt;
                if (t->ttl[ln] <= 0.0f) {
                    t->flags[ln] &= ~VF_PHYS_FLAG_ACTIVE;
                    fl = 0u;
                }
            }
            gmask[ln] = ((fl & VF_PHYS_FLAG_ACTIVE) && (fl & VF_PHYS_FLAG_GRAVITY) && !(fl & VF_BODY_FLAG_FLY))
                      ? 1.0f : 0.0f;
            rdamp[ln] = (fl & VF_PHYS_FLAG_ONGROUND) ? (1.0f - 10.0f * dt) : (1.0f - 0.5f * dt);
        }
        __m256 v_gm = _mm256_load_ps(gmask);
        vy = _mm256_add_ps(vy, _mm256_mul_ps(v_grav, v_gm));

        vx = _mm256_mul_ps(vx, v_drag);
        vz = _mm256_mul_ps(vz, v_drag);
        _mm256_store_ps(t->vx, vx);
        _mm256_store_ps(t->vy, vy);
        _mm256_store_ps(t->vz, vz);

        __m256 def  = _mm256_load_ps(t->deform);
        __m256 dvel = _mm256_load_ps(t->deform_vel);
        dvel = _mm256_mul_ps(_mm256_add_ps(dvel, _mm256_mul_ps(def, v_stiff)), v_damp);
        def  = _mm256_add_ps(def, _mm256_mul_ps(dvel, v_dt));
        def  = _mm256_max_ps(v_min_def, _mm256_min_ps(v_max_def, def));
        _mm256_store_ps(t->deform_vel, dvel);
        _mm256_store_ps(t->deform, def);

        __m256 bx  = _mm256_load_ps(t->bend_x);
        __m256 bvx = _mm256_load_ps(t->bend_vx);
        bvx = _mm256_mul_ps(_mm256_add_ps(bvx, _mm256_mul_ps(bx, v_stiff)), v_damp);
        bx  = _mm256_add_ps(bx, _mm256_mul_ps(bvx, v_dt));
        bx  = _mm256_max_ps(v_min_bend, _mm256_min_ps(v_max_bend, bx));
        _mm256_store_ps(t->bend_vx, bvx);
        _mm256_store_ps(t->bend_x, bx);

        __m256 bz  = _mm256_load_ps(t->bend_z);
        __m256 bvz = _mm256_load_ps(t->bend_vz);
        bvz = _mm256_mul_ps(_mm256_add_ps(bvz, _mm256_mul_ps(bz, v_stiff)), v_damp);
        bz  = _mm256_add_ps(bz, _mm256_mul_ps(bvz, v_dt));
        bz  = _mm256_max_ps(v_min_bend, _mm256_min_ps(v_max_bend, bz));
        _mm256_store_ps(t->bend_vz, bvz);
        _mm256_store_ps(t->bend_z, bz);

        __m256 rvel = _mm256_mul_ps(_mm256_load_ps(t->rot_vel), _mm256_load_ps(rdamp));
        __m256 rang = _mm256_add_ps(_mm256_load_ps(t->rot_angle), _mm256_mul_ps(rvel, v_dt));
        _mm256_store_ps(t->rot_vel, rvel);
        _mm256_store_ps(t->rot_angle, rang);
    }
#else
    for (uint32_t ti = 0; ti < num_tiles; ++ti) {
        vf_phys_tile8_t *t = &pw->tiles[ti];
        for (uint32_t ln = 0; ln < 8u; ++ln) {
            uint32_t fl = t->flags[ln];
            if (!(fl & VF_PHYS_FLAG_ACTIVE) || (fl & VF_BODY_FLAG_PICKUP)) continue;
            if (t->ttl[ln] >= 0.0f) {
                t->ttl[ln] -= dt;
                if (t->ttl[ln] <= 0.0f) { t->flags[ln] &= ~VF_PHYS_FLAG_ACTIVE; continue; }
            }
            t->prev_px[ln] = t->px[ln];
            t->prev_py[ln] = t->py[ln];
            t->prev_pz[ln] = t->pz[ln];

            if ((fl & VF_PHYS_FLAG_GRAVITY) && !(fl & VF_BODY_FLAG_FLY)) t->vy[ln] -= 24.0f * dt;
            t->vx[ln] *= (1.0f - 0.35f * dt);
            t->vz[ln] *= (1.0f - 0.35f * dt);

            t->deform_vel[ln] = (t->deform_vel[ln] - 220.0f * t->deform[ln] * dt) * (1.0f - 14.0f * dt);
            t->deform[ln] += t->deform_vel[ln] * dt;
            if (t->deform[ln] < -0.12f) t->deform[ln] = -0.12f;
            if (t->deform[ln] >  0.12f) t->deform[ln] =  0.12f;

            t->bend_vx[ln] = (t->bend_vx[ln] - 220.0f * t->bend_x[ln] * dt) * (1.0f - 14.0f * dt);
            t->bend_x[ln] += t->bend_vx[ln] * dt;
            if (t->bend_x[ln] < -0.25f) t->bend_x[ln] = -0.25f;
            if (t->bend_x[ln] >  0.25f) t->bend_x[ln] =  0.25f;

            t->bend_vz[ln] = (t->bend_vz[ln] - 220.0f * t->bend_z[ln] * dt) * (1.0f - 14.0f * dt);
            t->bend_z[ln] += t->bend_vz[ln] * dt;
            if (t->bend_z[ln] < -0.25f) t->bend_z[ln] = -0.25f;
            if (t->bend_z[ln] >  0.25f) t->bend_z[ln] =  0.25f;

            float rdamp = (fl & VF_PHYS_FLAG_ONGROUND) ? (1.0f - 10.0f * dt) : (1.0f - 0.5f * dt);
            t->rot_vel[ln] *= rdamp;
            t->rot_angle[ln] += t->rot_vel[ln] * dt;
        }
    }
#endif
}

