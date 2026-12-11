#include "vf_world_internal.h"

grav_q_entry_t     g_grav_q[VF_GRAV_Q_CAP];
uint32_t           g_grav_head = 0;
uint32_t           g_grav_tail = 0;


void enqueue_grav_check(int32_t wx, int32_t wy, int32_t wz, uint8_t delay) {
    uint32_t next = (g_grav_tail + 1u) & VF_GRAV_Q_MASK;
    if (next == g_grav_head) return;
    g_grav_q[g_grav_tail].x = wx;
    g_grav_q[g_grav_tail].y = wy;
    g_grav_q[g_grav_tail].z = wz;
    g_grav_q[g_grav_tail].delay = delay;
    g_grav_tail = next;
}

/* ============================================================================
 * 5/20 FLORA Simulation & GPU Instance Builder
 *  - Single light hook vf_get_flora_light() (fast sky+day/night stub -> 6/20 LIGHT)
 *  - Cached farmland moisture with honest 9x9 alternative-water-source recheck
 *  - Binary min-heap sapling scheduler (strict <= 1 tree/tick cap, lazy pop)
 *  - Time-sliced section growth (<= 2 sections/tick, 600-tick pulse, organic %)
 * ============================================================================ */

void step_gravity_queue(void) {
    uint32_t count = (g_grav_tail - g_grav_head) & VF_GRAV_Q_MASK;
    for (uint32_t k = 0; k < count; ++k) {
        grav_q_entry_t e = g_grav_q[g_grav_head];
        g_grav_head = (g_grav_head + 1u) & VF_GRAV_Q_MASK;
        if (e.delay > 1u) {
            enqueue_grav_check(e.x, e.y, e.z, (uint8_t)(e.delay - 1u));
            continue;
        }
        if (!world_has_grav_bit(e.x, e.y, e.z)) continue;
        if (is_world_solid_1bit(e.x, e.y - 1, e.z)) continue;
        uint16_t gblk = get_block_world(e.x, e.y, e.z);
        if (gblk == VF_ST_AIR || gblk >= g_block_def_count) continue;
        set_block_world(e.x, e.y, e.z, VF_ST_AIR);
        uint16_t gtex = g_block_defs[gblk].tex_faces[0];
        if (g_vf_hooks.spawn_dropped_item) {
            g_vf_hooks.spawn_dropped_item(gblk, gtex, 1u, 1u, 1u,
                                          (float)e.x + 0.5f, (float)e.y, (float)e.z + 0.5f,
                                          0.0f, -0.5f, 0.0f,
                                          0.48f, 0.96f, 20.0f, 0.05f, 0.9f, 0.85f,
                                          VF_DROP_F_GRAVITY | VF_DROP_F_BAKE_ON_REST);
        }
    }
}

void step_fluids(uint32_t target_type) {
    /* Bitmask-driven DOD fluid step: skips dry & calm sections in 1 check, hard budget 4096/tick */
    static const int8_t HD[4][2] = { {1,0}, {-1,0}, {0,1}, {0,-1} };
    uint32_t step_drop = (target_type == VF_FLUID_WATER) ? 1u : 2u;
    uint32_t budget = 4096u;

    for (uint32_t s = 0; s < g_sec_cnt && budget > 0u; ++s) {
        stone_sec_t *sec = &g_secs[s];
        if (!sec->active_fluid || !sec->fluid_lvl) continue;
        int32_t bx0 = sec->sx * 16, by0 = sec->sy * 16, bz0 = sec->sz * 16;

        for (int w = 0; w < 64 && budget > 0u; ++w) {
            uint64_t mask = sec->active_fluid[w];
            if (!mask) continue;
            uint64_t keep_other = 0ULL;
            while (mask && budget > 0u) {
                int bit = __builtin_ctzll(mask);
                mask &= mask - 1ULL;
                int y = w >> 2, z = ((w & 3) << 2) | (bit >> 4), x = bit & 15;
                uint32_t idx = ((uint32_t)y << 8u) | ((uint32_t)z << 4u) | (uint32_t)x;
                uint8_t cur = sec->fluid_lvl[idx];
                uint32_t cty = VF_FLUID_TYPE(cur);
                if (cty == VF_FLUID_NONE) continue;
                if (cty != target_type) { keep_other |= (1ULL << bit); continue; }
                budget--;

                int32_t wx = bx0 + x, wy = by0 + y, wz = bz0 + z;
                uint32_t clvl  = VF_FLUID_LVL(cur);
                uint32_t cfall = VF_FLUID_FALL(cur);

                /* 1. Recompute non-source level from neighbors (decay or infinite water source) */
                if (clvl > 0u || cfall == 1u) {
                    uint8_t up = get_fluid_world(wx, wy + 1, wz);
                    if (VF_FLUID_TYPE(up) == target_type) {
                        uint8_t nv = VF_FLUID_PACK(target_type, 0u, 1u);
                        if (nv != cur) set_fluid_world(wx, wy, wz, nv, 1);
                        clvl = 0u; cfall = 1u;
                    } else {
                        uint32_t best = 99u;
                        uint32_t src_cnt = 0u;
                        for (int d = 0; d < 4; ++d) {
                            uint8_t nf = get_fluid_world(wx + HD[d][0], wy, wz + HD[d][1]);
                            if (VF_FLUID_TYPE(nf) == target_type) {
                                uint32_t nl = VF_FLUID_LVL(nf);
                                if (nl == 0u && VF_FLUID_FALL(nf) == 0u) src_cnt++;
                                if (nl < best) best = nl;
                            }
                        }
                        if (target_type == VF_FLUID_WATER && src_cnt >= 2u &&
                            (is_world_solid_1bit(wx, wy - 1, wz) ||
                             (VF_FLUID_TYPE(get_fluid_world(wx, wy - 1, wz)) == VF_FLUID_WATER &&
                              VF_FLUID_LVL(get_fluid_world(wx, wy - 1, wz)) == 0u))) {
                            /* Vanilla infinite water source */
                            set_fluid_world(wx, wy, wz, VF_FLUID_PACK(VF_FLUID_WATER, 0u, 0u), 1);
                            clvl = 0u; cfall = 0u;
                        } else if (best + step_drop > 7u) {
                            set_fluid_world(wx, wy, wz, 0u, 1);
                            continue;
                        } else {
                            uint32_t nl = best + step_drop;
                            uint8_t nv = VF_FLUID_PACK(target_type, nl, 0u);
                            if (nv != cur) set_fluid_world(wx, wy, wz, nv, 1);
                            clvl = nl; cfall = 0u;
                        }
                    }
                }

                /* 2. Flow downward first (gravity; lava strictly blocked by shapes/chests!) */
                int below_solid = is_world_solid_1bit(wx, wy - 1, wz) || (target_type == VF_FLUID_LAVA && world_has_shape_bit(wx, wy - 1, wz));
                if (!below_solid && wy > -64) {
                    uint8_t bf = get_fluid_world(wx, wy - 1, wz);
                    uint32_t bty = VF_FLUID_TYPE(bf);
                    if (bty == VF_FLUID_NONE) {
                        set_fluid_world(wx, wy - 1, wz, VF_FLUID_PACK(target_type, 0u, 1u), 1);
                    } else if (bty != target_type) {
                        /* Lava flowing down onto water -> Stone; Water flowing down onto lava -> Obsidian/Cobble */
                        if (target_type == VF_FLUID_LAVA && bty == VF_FLUID_WATER) {
                            set_block_world(wx, wy - 1, wz, VF_ST_STONE);
                        } else if (target_type == VF_FLUID_WATER && bty == VF_FLUID_LAVA) {
                            set_block_world(wx, wy - 1, wz, (VF_FLUID_LVL(bf) == 0u && VF_FLUID_FALL(bf) == 0u) ? g_obsidian_blk_id : VF_ST_COBBLE);
                        }
                    }
                }

                /* 3. Spread horizontally if source or resting on solid ground */
                if ((below_solid || (clvl == 0u && cfall == 0u)) && clvl + step_drop <= 7u) {
                    uint32_t next_lvl = clvl + step_drop;
                    for (int d = 0; d < 4; ++d) {
                        int32_t nx = wx + HD[d][0], nz = wz + HD[d][1];
                        if (is_world_solid_1bit(nx, wy, nz) || (target_type == VF_FLUID_LAVA && world_has_shape_bit(nx, wy, nz))) continue;
                        uint8_t nf = get_fluid_world(nx, wy, nz);
                        uint32_t nty = VF_FLUID_TYPE(nf);
                        if (nty == VF_FLUID_NONE) {
                            set_fluid_world(nx, wy, nz, VF_FLUID_PACK(target_type, next_lvl, 0u), 1);
                        } else if (nty == target_type) {
                            if (VF_FLUID_FALL(nf) == 0u && VF_FLUID_LVL(nf) > next_lvl) {
                                set_fluid_world(nx, wy, nz, VF_FLUID_PACK(target_type, next_lvl, 0u), 1);
                            }
                        } else {
                            /* Horizontal Water + Lava interaction */
                            if (target_type == VF_FLUID_WATER && nty == VF_FLUID_LAVA) {
                                set_block_world(nx, wy, nz, (VF_FLUID_LVL(nf) == 0u && VF_FLUID_FALL(nf) == 0u) ? g_obsidian_blk_id : VF_ST_COBBLE);
                            } else if (target_type == VF_FLUID_LAVA && nty == VF_FLUID_WATER) {
                                set_block_world(nx, wy, nz, VF_ST_COBBLE);
                            }
                        }
                    }
                }
            }
            sec->active_fluid[w] = mask | keep_other;
        }
    }

    /* Merge double-buffered next_fluid -> active_fluid */
    for (uint32_t s = 0; s < g_sec_cnt; ++s) {
        stone_sec_t *sec = &g_secs[s];
        if (!sec->next_fluid || !sec->active_fluid) continue;
        for (int w = 0; w < 64; ++w) {
            if (sec->next_fluid[w]) {
                sec->active_fluid[w] |= sec->next_fluid[w];
                sec->next_fluid[w] = 0ULL;
            }
        }
    }
}


