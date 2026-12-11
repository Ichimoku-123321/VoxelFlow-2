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

static int box_hits_world_ex(const vf_phys_world_t *pw, float cx, float by, float cz, float hw, float h,
                             vf_world_solid_fn is_solid, int32_t out_hit[3], float *out_top_y) {
    if (pw && pw->box_hits) {
        return pw->box_hits(cx, by, cz, hw, h, out_hit, out_top_y);
    }
    int32_t x0 = (int32_t)floorf(cx - hw + 0.001f);
    int32_t x1 = (int32_t)floorf(cx + hw - 0.001f);
    int32_t y0 = (int32_t)floorf(by + 0.001f);
    int32_t y1 = (int32_t)floorf(by + h - 0.001f);
    int32_t z0 = (int32_t)floorf(cz - hw + 0.001f);
    int32_t z1 = (int32_t)floorf(cz + hw - 0.001f);
    for (int32_t iy = y0; iy <= y1; ++iy) {
        for (int32_t iz = z0; iz <= z1; ++iz) {
            for (int32_t ix = x0; ix <= x1; ++ix) {
                if (is_solid(ix, iy, iz)) {
                    if (out_hit) { out_hit[0] = ix; out_hit[1] = iy; out_hit[2] = iz; }
                    if (out_top_y) *out_top_y = (float)(iy + 1);
                    return 1;
                }
            }
        }
    }
    return 0;
}

static void apply_impact_response(vf_phys_tile8_t *t, uint32_t ln, float *vel_axis,
                                  float rest, int axis, const int32_t hit_blk[3],
                                  vf_world_impact_fn on_impact)
{
    float v_signed = *vel_axis;
    float v_imp = fabsf(v_signed);
    float mass = (t->inv_mass[ln] > 1e-4f) ? (1.0f / t->inv_mass[ln]) : 1.0f;
    float ke = 0.5f * mass * v_imp * v_imp;

    if (on_impact && ke > 25.0f && t->kind[ln] != VF_BODY_PLAYER && t->kind[ln] != VF_BODY_ITEM) {
        on_impact(hit_blk[0], hit_blk[1], hit_blk[2], ke);
    }

    if (v_imp > 3.0f) {
        t->deform_vel[ln] -= v_imp * 0.42f;
        float ke_dmg = 0.5f * mass * (v_imp - 3.0f) * (v_imp - 3.0f);
        t->durability[ln] -= ke_dmg * 0.02f;
        if (t->durability[ln] < 0.0f) t->durability[ln] = 0.0f;
    }
    if (v_imp > 1.8f) {
        float dir = (v_signed > 0.0f) ? -1.0f : 1.0f;
        if (axis == 0) t->bend_vx[ln] += dir * v_imp * 0.28f;
        if (axis == 2) t->bend_vz[ln] += dir * v_imp * 0.28f;
        if (axis != 1 && (t->kind[ln] == VF_BODY_ITEM || t->kind[ln] == VF_BODY_WEAPON)) {
            t->rot_vel[ln] += dir * v_imp * 0.6f;
        }
    }
    if (v_imp > 1.2f && rest > 0.01f) {
        *vel_axis = -v_signed * rest;
    } else {
        *vel_axis = 0.0f;
    }
}

void vf_phys_collide_world_ex(vf_phys_world_t *pw, float dt,
                              vf_world_solid_fn is_solid,
                              vf_world_friction_fn get_friction,
                              vf_world_impact_fn on_impact,
                              vf_body_bake_fn on_bake)
{
    if (!pw || !is_solid) return;
    pw->tick++;
    uint32_t cur_tick = pw->tick;
    uint32_t num_tiles = (pw->body_count + 7u) >> 3u;

    for (uint32_t ti = 0; ti < num_tiles; ++ti) {
        vf_phys_tile8_t *t = &pw->tiles[ti];
        for (uint32_t ln = 0; ln < 8u; ++ln) {
            uint32_t fl = t->flags[ln];
            if (!(fl & VF_PHYS_FLAG_ACTIVE) || (fl & VF_BODY_FLAG_PICKUP)) continue;
            uint32_t body_id = (ti << 3u) | ln;

            /* Fast idle path for stationary resting items/mobs: 1-bit floor probe every 4 ticks via & 3u */
            if (t->kind[ln] != VF_BODY_PLAYER &&
                (fl & VF_PHYS_FLAG_ONGROUND) &&
                !(fl & VF_PHYS_FLAG_BAKE_ON_REST)) {
                float v2 = t->vx[ln] * t->vx[ln] + t->vy[ln] * t->vy[ln] + t->vz[ln] * t->vz[ln];
                if (v2 < 1e-4f) {
                    if (((cur_tick ^ body_id) & 3u) == 0u) {
                        if (!box_hits_world_ex(pw, t->px[ln], t->py[ln] - 0.06f, t->pz[ln], t->half_w[ln], 0.05f, is_solid, NULL, NULL)) {
                            t->flags[ln] &= ~VF_PHYS_FLAG_ONGROUND;
                        }
                    }
                    if (t->flags[ln] & VF_PHYS_FLAG_ONGROUND) {
                        t->vx[ln] = 0.0f; t->vy[ln] = 0.0f; t->vz[ln] = 0.0f;
                        continue;
                    }
                }
            }

            float hw = t->half_w[ln], hh = t->half_h[ln];
            float rest = t->restitution[ln];
            float step_max = 0.25f;

            float dist = sqrtf(t->vx[ln] * t->vx[ln] + t->vy[ln] * t->vy[ln] + t->vz[ln] * t->vz[ln]) * dt;
            int steps = (int)ceilf(dist / step_max);
            if (steps < 1) steps = 1;
            if (steps > 16) steps = 16;
            float sdt = dt / (float)steps;

            uint8_t grounded = 0;
            uint8_t was_grounded = (fl & VF_PHYS_FLAG_ONGROUND) ? 1u : 0u;
            int32_t hit_blk[3] = { 0, 0, 0 };
            for (int st = 0; st < steps; ++st) {
                float ny = t->py[ln] + t->vy[ln] * sdt;
                float top_y = 0.0f;
                if (!box_hits_world_ex(pw, t->px[ln], ny, t->pz[ln], hw, hh, is_solid, hit_blk, &top_y)) {
                    t->py[ln] = ny;
                } else {
                    if (t->vy[ln] < 0.0f) {
                        if (top_y <= t->py[ln] + 0.08f && top_y >= ny - 0.08f) t->py[ln] = top_y;
                        else t->py[ln] = floorf(t->py[ln] + 0.001f);
                        grounded = 1;
                    }
                    apply_impact_response(t, ln, &t->vy[ln], rest, 1, hit_blk, on_impact);
                }

                /* Horizontal X with on-ground Auto Step-Up (<= 0.55) + full ceiling check */
                float nx = t->px[ln] + t->vx[ln] * sdt;
                float step_top = 0.0f;
                if (!box_hits_world_ex(pw, nx, t->py[ln], t->pz[ln], hw, hh, is_solid, hit_blk, &step_top)) {
                    t->px[ln] = nx;
                } else {
                    int stepped = 0;
                    if (t->kind[ln] == VF_BODY_PLAYER && (was_grounded || grounded) && !(fl & VF_BODY_FLAG_FLY)) {
                        float dy = step_top - t->py[ln];
                        if (dy > 0.001f && dy <= 0.55f) {
                            float cand_y = step_top + 0.001f;
                            if (!box_hits_world_ex(pw, t->px[ln], cand_y, t->pz[ln], hw, hh, is_solid, NULL, NULL) &&
                                !box_hits_world_ex(pw, nx,        cand_y, t->pz[ln], hw, hh, is_solid, NULL, NULL)) {
                                pw->player_step_delta += (step_top - t->py[ln]);
                                t->py[ln] = step_top;
                                t->px[ln] = nx;
                                grounded = 1;
                                stepped = 1;
                            }
                        }
                    }
                    if (!stepped) apply_impact_response(t, ln, &t->vx[ln], rest, 0, hit_blk, on_impact);
                }

                /* Horizontal Z with on-ground Auto Step-Up (<= 0.55) + full ceiling check */
                float nz = t->pz[ln] + t->vz[ln] * sdt;
                step_top = 0.0f;
                if (!box_hits_world_ex(pw, t->px[ln], t->py[ln], nz, hw, hh, is_solid, hit_blk, &step_top)) {
                    t->pz[ln] = nz;
                } else {
                    int stepped = 0;
                    if (t->kind[ln] == VF_BODY_PLAYER && (was_grounded || grounded) && !(fl & VF_BODY_FLAG_FLY)) {
                        float dy = step_top - t->py[ln];
                        if (dy > 0.001f && dy <= 0.55f) {
                            float cand_y = step_top + 0.001f;
                            if (!box_hits_world_ex(pw, t->px[ln], cand_y, t->pz[ln], hw, hh, is_solid, NULL, NULL) &&
                                !box_hits_world_ex(pw, t->px[ln], cand_y, nz,        hw, hh, is_solid, NULL, NULL)) {
                                pw->player_step_delta += (step_top - t->py[ln]);
                                t->py[ln] = step_top;
                                t->pz[ln] = nz;
                                grounded = 1;
                                stepped = 1;
                            }
                        }
                    }
                    if (!stepped) apply_impact_response(t, ln, &t->vz[ln], rest, 2, hit_blk, on_impact);
                }
            }

            if (grounded) {
                t->flags[ln] |= VF_PHYS_FLAG_ONGROUND;
                if (t->kind[ln] != VF_BODY_PLAYER) {
                    /* True Coulomb friction: dv = mu * g * dt */
                    float mu_blk = get_friction
                        ? get_friction((int32_t)floorf(t->px[ln]), (int32_t)floorf(t->py[ln] - 0.05f), (int32_t)floorf(t->pz[ln]))
                        : 0.65f;
                    float mu = sqrtf(mu_blk * t->friction[ln]);
                    float vh = sqrtf(t->vx[ln] * t->vx[ln] + t->vz[ln] * t->vz[ln]);
                    float dv = mu * 24.0f * dt;
                    if (vh <= dv) {
                        t->vx[ln] = 0.0f;
                        t->vz[ln] = 0.0f;
                    } else if (vh > 1e-6f) {
                        float scale = (vh - dv) / vh;
                        t->vx[ln] *= scale;
                        t->vz[ln] *= scale;
                    }
                }
            } else {
                t->flags[ln] &= ~VF_PHYS_FLAG_ONGROUND;
            }

            /* Weapon / important item resting detection -> bake into static world */
            if ((fl & VF_PHYS_FLAG_BAKE_ON_REST) && grounded) {
                float v2 = t->vx[ln] * t->vx[ln] + t->vy[ln] * t->vy[ln] + t->vz[ln] * t->vz[ln];
                if (v2 < 0.04f) {
                    t->rest_timer[ln] += dt;
                    if (t->rest_timer[ln] >= 1.0f && on_bake) {
                        uint32_t body_id = (ti << 3u) | ln;
                        on_bake(body_id, t->kind[ln], t->tex_layer[ln],
                                t->px[ln], t->py[ln], t->pz[ln], t->rot_angle[ln]);
                        t->flags[ln] &= ~VF_PHYS_FLAG_ACTIVE;
                    }
                } else {
                    t->rest_timer[ln] = 0.0f;
                }
            }
        }
    }
}

void vf_phys_collide_world(vf_phys_world_t *pw, float dt, vf_world_solid_fn is_solid) {
    vf_phys_collide_world_ex(pw, dt, is_solid, NULL, NULL, NULL);
}

#define VF_PHYS_HASH_BUCKETS 4096u
#define VF_PHYS_HASH_MASK    (VF_PHYS_HASH_BUCKETS - 1u)

static inline uint32_t phys_cell_hash(int32_t cx, int32_t cy, int32_t cz) {
    return (((uint32_t)cx * 73856093u) ^ ((uint32_t)cy * 19349663u) ^ ((uint32_t)cz * 83492791u)) & VF_PHYS_HASH_MASK;
}

void vf_phys_collide_bodies_ex(vf_phys_world_t *pw, vf_world_solid_fn is_solid,
                               vf_item_stack_shift_fn get_stack_shift) {
    if (!pw || pw->body_count < 2u || !is_solid) return;
    uint32_t n = pw->body_count;
    if (n > VF_PHYS_MAX_BODIES) n = VF_PHYS_MAX_BODIES;

    static int32_t s_head[VF_PHYS_HASH_BUCKETS];
    static int32_t s_next[VF_PHYS_MAX_BODIES];
    memset(s_head, -1, sizeof(s_head));

    for (uint32_t i = 0; i < n; ++i) {
        vf_phys_tile8_t *ti = &pw->tiles[i >> 3u];
        uint32_t li = i & 7u;
        if (!(ti->flags[li] & VF_PHYS_FLAG_ACTIVE)) {
            s_next[i] = -1;
            continue;
        }
        int32_t cx = (int32_t)floorf(ti->px[li]);
        int32_t cy = (int32_t)floorf(ti->py[li]);
        int32_t cz = (int32_t)floorf(ti->pz[li]);
        uint32_t h = phys_cell_hash(cx, cy, cz);
        s_next[i] = s_head[h];
        s_head[h] = (int32_t)i;
    }

    for (uint32_t i = 0; i < n; ++i) {
        vf_phys_tile8_t *ti = &pw->tiles[i >> 3u];
        uint32_t li = i & 7u;
        uint32_t fl_i = ti->flags[li];
        if (!(fl_i & VF_PHYS_FLAG_ACTIVE) || (fl_i & VF_BODY_FLAG_PICKUP)) continue;

        int32_t cx = (int32_t)floorf(ti->px[li]);
        int32_t cy = (int32_t)floorf(ti->py[li]);
        int32_t cz = (int32_t)floorf(ti->pz[li]);

        for (int32_t dyc = -1; dyc <= 1; ++dyc) {
            for (int32_t dzc = -1; dzc <= 1; ++dzc) {
                for (int32_t dxc = -1; dxc <= 1; ++dxc) {
                    uint32_t h = phys_cell_hash(cx + dxc, cy + dyc, cz + dzc);
                    for (int32_t j_s = s_head[h]; j_s >= 0; j_s = s_next[j_s]) {
                        uint32_t j = (uint32_t)j_s;
                        if (j <= i) continue;
                        vf_phys_tile8_t *tj = &pw->tiles[j >> 3u];
                        uint32_t lj = j & 7u;
                        uint32_t fl_j = tj->flags[lj];
                        if (!(fl_j & VF_PHYS_FLAG_ACTIVE) || (fl_j & VF_BODY_FLAG_PICKUP)) continue;

                        if (ti->kind[li] == VF_BODY_ITEM && tj->kind[lj] == VF_BODY_ITEM &&
                            !(fl_i & VF_PHYS_FLAG_BAKE_ON_REST) && !(fl_j & VF_PHYS_FLAG_BAKE_ON_REST) &&
                            ti->item_id[li] != 0u && ti->item_id[li] == tj->item_id[lj]) {
                            float mdx = ti->px[li] - tj->px[lj];
                            float mdy = ti->py[li] - tj->py[lj];
                            float mdz = ti->pz[li] - tj->pz[lj];
                            if (mdx * mdx + mdy * mdy + mdz * mdz < 1.96f) {
                                uint8_t sh = get_stack_shift ? get_stack_shift(ti->item_id[li]) : 6u;
                                uint32_t max_stk = 1u << (sh & 7u);
                                uint32_t ci = ti->item_count[li] ? ti->item_count[li] : 1u;
                                uint32_t cj = tj->item_count[lj] ? tj->item_count[lj] : 1u;
                                if (ci < max_stk && cj < max_stk) {
                                    uint32_t room = max_stk - ci;
                                    uint32_t move = (cj < room) ? cj : room;
                                    ti->item_count[li] = (uint8_t)(ci + move);
                                    tj->item_count[lj] = (uint8_t)(cj - move);
                                    if (tj->item_count[lj] == 0u) {
                                        tj->flags[lj] &= ~VF_PHYS_FLAG_ACTIVE;
                                        continue;
                                    }
                                }
                            }
                        }

                        float dx = ti->px[li] - tj->px[lj];
                        float sum_hw = ti->half_w[li] + tj->half_w[lj];
                        float ox = sum_hw - fabsf(dx);
                        if (ox <= 0.0f) continue;

                        float dz = ti->pz[li] - tj->pz[lj];
                        float oz = sum_hw - fabsf(dz);
                        if (oz <= 0.0f) continue;

                        float cy_i = ti->py[li] + ti->half_h[li] * 0.5f;
                        float cy_j = tj->py[lj] + tj->half_h[lj] * 0.5f;
                        float sum_hh = (ti->half_h[li] + tj->half_h[lj]) * 0.5f;
                        float dy = cy_i - cy_j;
                        float oy = sum_hh - fabsf(dy);
                        if (oy <= 0.0f) continue;

                        float im_i = ti->inv_mass[li];
                        float im_j = tj->inv_mass[lj];
                        float im_sum = im_i + im_j;
                        if (im_sum < 1e-6f) continue;
                        float wi = im_i / im_sum;
                        float wj = im_j / im_sum;
                        float e = (ti->restitution[li] > tj->restitution[lj]) ? ti->restitution[li] : tj->restitution[lj];

                        if (oy <= ox && oy <= oz) {
                            float s = (dy >= 0.0f) ? 1.0f : -1.0f;
                            float ny_i = ti->py[li] + s * oy * wi;
                            float ny_j = tj->py[lj] - s * oy * wj;
                            if (!box_hits_world_ex(pw, tj->px[lj], ny_j, tj->pz[lj], tj->half_w[lj], tj->half_h[lj], is_solid, NULL, NULL)) {
                                tj->py[lj] = ny_j;
                            } else {
                                ny_i = ti->py[li] + s * oy;
                            }
                            if (!box_hits_world_ex(pw, ti->px[li], ny_i, ti->pz[li], ti->half_w[li], ti->half_h[li], is_solid, NULL, NULL)) {
                                ti->py[li] = ny_i;
                            }
                            float v_rel = (ti->vy[li] - tj->vy[lj]) * s;
                            if (v_rel < 0.0f) {
                                float imp = -(1.0f + e) * v_rel / im_sum;
                                ti->vy[li] += s * imp * im_i;
                                tj->vy[lj] -= s * imp * im_j;
                            }
                            if (s > 0.0f && ti->vy[li] <= 0.0f) ti->flags[li] |= VF_PHYS_FLAG_ONGROUND;
                        } else if (ox <= oz) {
                            float s = (dx >= 0.0f) ? 1.0f : -1.0f;
                            float nx_i = ti->px[li] + s * ox * wi;
                            float nx_j = tj->px[lj] - s * ox * wj;
                            int j_blocked = box_hits_world_ex(pw, nx_j, tj->py[lj], tj->pz[lj], tj->half_w[lj], tj->half_h[lj], is_solid, NULL, NULL);
                            if (!j_blocked) {
                                tj->px[lj] = nx_j;
                                float v_rel = (ti->vx[li] - tj->vx[lj]) * s;
                                float imp = (v_rel < 0.0f) ? (-(1.0f + e) * v_rel / im_sum) : (ox * 4.0f / im_sum);
                                ti->vx[li] += s * imp * im_i;
                                tj->vx[lj] -= s * imp * im_j;
                                tj->bend_vx[lj] -= s * imp * im_j * 0.35f;
                                tj->deform_vel[lj] -= imp * im_j * 0.25f;
                            } else {
                                nx_i = ti->px[li] + s * ox;
                            }
                            if (!box_hits_world_ex(pw, nx_i, ti->py[li], ti->pz[li], ti->half_w[li], ti->half_h[li], is_solid, NULL, NULL)) {
                                ti->px[li] = nx_i;
                            }
                        } else {
                            float s = (dz >= 0.0f) ? 1.0f : -1.0f;
                            float nz_i = ti->pz[li] + s * oz * wi;
                            float nz_j = tj->pz[lj] - s * oz * wj;
                            int j_blocked = box_hits_world_ex(pw, tj->px[lj], tj->py[lj], nz_j, tj->half_w[lj], tj->half_h[lj], is_solid, NULL, NULL);
                            if (!j_blocked) {
                                tj->pz[lj] = nz_j;
                                float v_rel = (ti->vz[li] - tj->vz[lj]) * s;
                                float imp = (v_rel < 0.0f) ? (-(1.0f + e) * v_rel / im_sum) : (oz * 4.0f / im_sum);
                                ti->vz[li] += s * imp * im_i;
                                tj->vz[lj] -= s * imp * im_j;
                                tj->bend_vz[lj] -= s * imp * im_j * 0.35f;
                                tj->deform_vel[lj] -= imp * im_j * 0.25f;
                            } else {
                                nz_i = ti->pz[li] + s * oz;
                            }
                            if (!box_hits_world_ex(pw, ti->px[li], ti->py[li], nz_i, ti->half_w[li], ti->half_h[li], is_solid, NULL, NULL)) {
                                ti->pz[li] = nz_i;
                            }
                        }
                    }
                }
            }
        }
    }
}

void vf_phys_collide_bodies(vf_phys_world_t *pw, vf_world_solid_fn is_solid) {
    vf_phys_collide_bodies_ex(pw, is_solid, NULL);
}
