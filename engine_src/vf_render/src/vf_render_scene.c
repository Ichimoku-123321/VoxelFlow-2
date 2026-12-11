#include "vf_render_internal.h"

uint32_t build_dynamic_instances(vf_dyn_instance_t *out, uint32_t max_cnt, float alpha) {
    uint32_t cnt = 0;
    for (uint32_t id = 1u; id < g_phys.body_count && cnt < max_cnt; ++id) {
        const vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
        uint32_t ln = id & 7u;
        if (!(t->flags[ln] & VF_PHYS_FLAG_ACTIVE)) continue;

        vf_dyn_instance_t *d = &out[cnt++];
        d->pos[0]    = t->prev_px[ln] + (t->px[ln] - t->prev_px[ln]) * alpha;
        d->pos[1]    = t->prev_py[ln] + (t->py[ln] - t->prev_py[ln]) * alpha;
        d->pos[2]    = t->prev_pz[ln] + (t->pz[ln] - t->prev_pz[ln]) * alpha;
        d->deform    = (t->kind[ln] == VF_BODY_ITEM) ? 0.0f : t->deform[ln];
        d->size[0]   = t->half_w[ln] * 2.0f;
        d->size[1]   = t->half_h[ln];
        d->size[2]   = t->half_w[ln] * 2.0f;
        d->rot_y     = t->rot_angle[ln];
        d->bend[0]   = t->bend_x[ln];
        d->bend[1]   = t->bend_z[ln];
        d->tex_layer = (uint32_t)t->tex_layer[ln];
        d->segs      = (t->kind[ln] == VF_BODY_ITEM) ? 1u : 4u;
    }
    for (uint32_t i = 0; i < SP_DMG_CAP && cnt < max_cnt; ++i) {
        if (!g_dmg_hp[i].used) continue;
        float ratio = 1.0f - (g_dmg_hp[i].hp / g_dmg_hp[i].max_hp);
        int stage = (int)(ratio * 10.0f);
        if (stage < 0) stage = 0;
        if (stage > 9) stage = 9;
        int32_t tex = g_destroy_tex[stage];
        if (tex < 0) continue;

        vf_dyn_instance_t *d = &out[cnt++];
        d->pos[0]    = (float)g_dmg_hp[i].wx + 0.5f;
        d->pos[1]    = (float)g_dmg_hp[i].wy - 0.002f;
        d->pos[2]    = (float)g_dmg_hp[i].wz + 0.5f;
        d->deform    = 0.0f;
        d->size[0]   = 1.004f;
        d->size[1]   = 1.004f;
        d->size[2]   = 1.004f;
        d->rot_y     = 0.0f;
        d->bend[0]   = 0.0f;
        d->bend[1]   = 0.0f;
        d->tex_layer = (uint32_t)tex;
        d->segs      = 1u;
    }
    /* Placed torches from sections with non-NULL support_mask (thin 0.14 x 0.65 x 0.14 sticks) */
    for (uint32_t s = 0; s < g_sec_cnt && cnt < max_cnt; ++s) {
        if (!g_secs[s].support_mask) continue;
        int32_t bx0 = g_secs[s].sx * 16, by0 = g_secs[s].sy * 16, bz0 = g_secs[s].sz * 16;
        for (int w = 0; w < 64 && cnt < max_cnt; ++w) {
            uint64_t mask = g_secs[s].support_mask[w];
            while (mask && cnt < max_cnt) {
                int bit = __builtin_ctzll(mask);
                mask &= mask - 1ULL;
                int y = w >> 2, z = ((w & 3) << 2) | (bit >> 4), x = bit & 15;
                vf_dyn_instance_t *d = &out[cnt++];
                d->pos[0] = (float)(bx0 + x) + 0.5f;
                d->pos[1] = (float)(by0 + y);
                d->pos[2] = (float)(bz0 + z) + 0.5f;
                d->deform = 0.0f;
                d->size[0] = 0.14f; d->size[1] = 0.65f; d->size[2] = 0.14f;
                d->rot_y = 0.0f; d->bend[0] = 0.0f; d->bend[1] = 0.0f;
                d->tex_layer = g_tex[VF_ST_TORCH];
                d->segs = 1u;
            }
        }
    }
    /* Promoted articulated chest lids + child metallic latches (segs == 0x80000000u hinged-bone mode) */
    for (uint32_t i = 0u; i < VF_CHEST_ANIM_MAX && cnt + 1u < max_cnt; ++i) {
        const vf_chest_anim_t *a = &g_chest_anims[i];
        if (!a->active || a->render_mode == 2u) continue;
        float pitch = a->prev_angle + (a->angle - a->prev_angle) * alpha;
        float yaw = 0.0f;
        float cx = (float)a->wx + 0.5f + ((a->render_mode == 1u) ? (float)a->partner_dx * 0.5f : 0.0f);
        float cz = (float)a->wz + 0.5f + ((a->render_mode == 1u) ? (float)a->partner_dz * 0.5f : 0.0f);
        float px = cx, py = (float)a->wy + 0.625f, pz = cz;
        float lid_w = (a->render_mode == 1u) ? 1.875f : 0.875f;

        static const float CHEST_YAW[4] = { 0.0f, 3.14159265f, -1.57079633f, 1.57079633f };
        uint32_t cf = a->facing & 3u;
        yaw = CHEST_YAW[cf];
        if (cf < 2u) pz = (float)a->wz + ((cf == 0u) ? 0.0625f : 0.9375f);
        else         px = (float)a->wx + ((cf == 2u) ? 0.0625f : 0.9375f);

        /* Parent bone: unified lid (14/16 single or 30/16 double, h=4/16, depth=14/16) */
        vf_dyn_instance_t *lid = &out[cnt++];
        lid->pos[0]    = px; lid->pos[1] = py; lid->pos[2] = pz;
        lid->deform    = 0.0f;
        lid->size[0]   = lid_w; lid->size[1] = 0.25f; lid->size[2] = 0.875f;
        lid->rot_y     = yaw;
        lid->bend[0]   = pitch;
        lid->bend[1]   = 0.0f;
        lid->tex_layer = (uint32_t)a->lid_tex;
        lid->segs      = 0x80000000u;

        /* Child bone: single centered 3D metallic latch (2x4x1) at front edge z=+14/16 */
        vf_dyn_instance_t *lt = &out[cnt++];
        lt->pos[0]    = px; lt->pos[1] = py; lt->pos[2] = pz;
        lt->deform    = 0.875f;
        lt->size[0]   = 0.125f; lt->size[1] = 0.25f; lt->size[2] = 0.0625f;
        lt->rot_y     = yaw;
        lt->bend[0]   = pitch;
        lt->bend[1]   = -0.1875f;
        lt->tex_layer = (uint32_t)a->latch_tex;
        lt->segs      = 0x80000000u;
    }
    /* 8A/20 REDSTONE — zero dirty_mesh GPU instanced rendering driven by g_rs.visual_power[] */
    for (uint16_t ui = 0u; ui < g_rs.used_node_count && cnt < max_cnt; ++ui) {
        uint16_t id = g_rs.used_nodes[ui];
        if (!g_rs.used[id]) continue;
        uint8_t k = g_rs.kind[id];
        if (k == VF_RS_KIND_BLOCK || k == VF_RS_KIND_TORCH || k == VF_RS_KIND_OBSERVER ||
            k == VF_RS_KIND_DAYLIGHT || k == VF_RS_KIND_TARGET || k == VF_RS_KIND_DRUM) {
            continue;
        }
        uint8_t pwr = g_rs.visual_power[id];
        int32_t rwx = g_rs.wx[id], rwy = g_rs.wy[id], rwz = g_rs.wz[id];
        uint16_t wbid = VF_CELL_ID(get_block_world(rwx, rwy, rwz));
        uint16_t btex = is_rs_block(wbid) ? VF_RS_RT_SPECS[wbid - g_rs_rt_start].tex_off : 1305u;
        float cx = (float)rwx + 0.5f;
        float cy = (float)rwy;
        float cz = (float)rwz + 0.5f;
        uint16_t rbid = g_rs.body_id[id];
        uint32_t bid_bits = ((uint32_t)(rbid & 63u) << 24u);
        if (k == VF_RS_KIND_WIRE) {
            uint32_t wsegs = bid_bits | (pwr > 0u ? (0x10000u | ((uint32_t)(g_rs.wire_dist[id] & 15u) << 8u)) : 0u) | 1u;
            int conn_z = (vf_rs_find(&g_rs, rbid, rwx, rwy, rwz - 1) != VF_RS_NONE ||
                          vf_rs_find(&g_rs, rbid, rwx, rwy, rwz + 1) != VF_RS_NONE);
            int conn_x = (vf_rs_find(&g_rs, rbid, rwx - 1, rwy, rwz) != VF_RS_NONE ||
                          vf_rs_find(&g_rs, rbid, rwx + 1, rwy, rwz) != VF_RS_NONE);
            if (!conn_x && !conn_z) {
                vf_dyn_instance_t *d = &out[cnt++];
                memset(d, 0, sizeof(*d));
                d->segs = wsegs;
                d->pos[0] = cx; d->pos[1] = cy + 0.008f; d->pos[2] = cz;
                d->size[0] = 0.96f; d->size[1] = 0.012f; d->size[2] = 0.96f;
                d->tex_layer = pwr > 0u ? 1322u : 1321u;
            } else {
                if (conn_z) {
                    vf_dyn_instance_t *d = &out[cnt++];
                    memset(d, 0, sizeof(*d));
                    d->segs = wsegs;
                    d->pos[0] = cx; d->pos[1] = cy + 0.008f; d->pos[2] = cz;
                    d->size[0] = 0.98f; d->size[1] = 0.012f; d->size[2] = 0.98f;
                    d->tex_layer = pwr > 0u ? 1324u : 1323u;
                }
                if (conn_x && cnt < max_cnt) {
                    vf_dyn_instance_t *d = &out[cnt++];
                    memset(d, 0, sizeof(*d));
                    d->segs = wsegs;
                    d->pos[0] = cx; d->pos[1] = cy + 0.011f; d->pos[2] = cz;
                    d->size[0] = 0.98f; d->size[1] = 0.012f; d->size[2] = 0.98f;
                    d->rot_y = 1.5707963f;
                    d->tex_layer = pwr > 0u ? 1324u : 1323u;
                }
            }
            continue;
        }
        vf_dyn_instance_t *d = &out[cnt++];
        memset(d, 0, sizeof(*d));
        d->segs = bid_bits | 1u;
        if (k == VF_RS_KIND_REPEATER) {
            d->pos[0] = cx; d->pos[1] = cy + 0.07f; d->pos[2] = cz;
            d->size[0] = 0.98f; d->size[1] = 0.14f; d->size[2] = 0.98f;
            d->tex_layer = pwr > 0u ? 1301u : 1330u;
        } else if (k == VF_RS_KIND_COMPARATOR) {
            d->pos[0] = cx; d->pos[1] = cy + 0.07f; d->pos[2] = cz;
            d->size[0] = 0.98f; d->size[1] = 0.14f; d->size[2] = 0.98f;
            d->tex_layer = pwr > 0u ? 1303u : 1331u;
        } else if (k == VF_RS_KIND_LEVER) {
            d->pos[0] = cx; d->pos[1] = cy + 0.24f; d->pos[2] = cz;
            d->size[0] = 0.20f; d->size[1] = 0.48f; d->size[2] = 0.20f;
            d->rot_y   = pwr > 0u ? 0.65f : -0.65f;
            d->tex_layer = 1304u;
        } else if (k == VF_RS_KIND_BUTTON) {
            d->pos[0] = cx; d->pos[1] = cy + (pwr > 0u ? 0.03f : 0.06f); d->pos[2] = cz;
            d->size[0] = 0.38f; d->size[1] = pwr > 0u ? 0.06f : 0.12f; d->size[2] = 0.26f;
            d->tex_layer = btex;
        } else if (k == VF_RS_KIND_PLATE) {
            d->pos[0] = cx; d->pos[1] = cy + (pwr > 0u ? 0.015f : 0.035f); d->pos[2] = cz;
            d->size[0] = 0.88f; d->size[1] = pwr > 0u ? 0.03f : 0.07f; d->size[2] = 0.88f;
            d->tex_layer = btex;

        } else if (k == VF_RS_KIND_BUS) {
            uint16_t btl = pwr > 0u ? VF_RS8B_TEX_BUS_ON : VF_RS8B_TEX_BUS_OFF;
            /* Grounded armored conduit core (y=0.01..0.31, flush on floor — never floats!) */
            d->pos[0] = cx; d->pos[1] = cy + 0.16f; d->pos[2] = cz;
            d->size[0] = 0.30f; d->size[1] = 0.30f; d->size[2] = 0.30f;
            d->tex_layer = btl;
            uint8_t cm = g_rs.conn_mask[id];
            for (int dir = 0; dir < 6 && cnt < max_cnt; ++dir) {
                if ((cm & (1u << dir)) == 0u) continue;
                uint16_t nb = vf_rs_find(&g_rs, rbid, rwx + VF_RS_DX[dir], rwy + VF_RS_DY[dir], rwz + VF_RS_DZ[dir]);
                if (nb == VF_RS_NONE) continue;
                if (g_rs.kind[nb] == VF_RS_KIND_BUS && ((g_rs.conn_mask[nb] & (1u << VF_RS_OPP[dir])) == 0u)) continue;
                vf_dyn_instance_t *arm = &out[cnt++];
                memset(arm, 0, sizeof(*arm));
                arm->segs = bid_bits | 1u;
                if (dir == 4) { /* UP riser: seamless 0.16..1.00 */
                    arm->pos[0] = cx; arm->pos[1] = cy + 0.58f; arm->pos[2] = cz;
                    arm->size[0] = 0.22f; arm->size[1] = 0.84f; arm->size[2] = 0.22f;
                } else if (dir == 5) { /* DOWN riser: seamless 0.00..0.16 */
                    arm->pos[0] = cx; arm->pos[1] = cy + 0.08f; arm->pos[2] = cz;
                    arm->size[0] = 0.22f; arm->size[1] = 0.16f; arm->size[2] = 0.22f;
                } else {
                    arm->pos[0] = cx + (float)VF_RS_DX[dir] * 0.32f;
                    arm->pos[1] = cy + 0.16f;
                    arm->pos[2] = cz + (float)VF_RS_DZ[dir] * 0.32f;
                    arm->size[0] = VF_RS_DX[dir] ? 0.38f : 0.22f;
                    arm->size[1] = 0.22f;
                    arm->size[2] = VF_RS_DZ[dir] ? 0.38f : 0.22f;
                }
                arm->tex_layer = btl;
            }
        } else if (k == VF_RS_KIND_MUX || k == VF_RS_KIND_REG || k == VF_RS_KIND_ALU) {
            static const float F_YAW[4] = { 0.0f, 3.1415926f, -1.5707963f, 1.5707963f };
            d->pos[0] = cx; d->pos[1] = cy + 0.08f; d->pos[2] = cz;
            d->size[0] = 0.96f; d->size[1] = 0.16f; d->size[2] = 0.96f;
            d->rot_y   = F_YAW[g_rs.facing[id] & 3u];
            if (k == VF_RS_KIND_MUX)      d->tex_layer = VF_RS8B_TEX_MUX;
            else if (k == VF_RS_KIND_REG) d->tex_layer = VF_RS8B_TEX_REG;
            else                          d->tex_layer = (uint16_t)(VF_RS8B_TEX_ALU_BASE + (g_rs.param[id] & 7u));
        } else if (k == VF_RS_KIND_TRIPWIRE) {
            d->pos[0] = cx; d->pos[1] = cy + 0.22f; d->pos[2] = cz;
            d->size[0] = 0.24f; d->size[1] = 0.24f; d->size[2] = 0.24f;
            d->tex_layer = 1318u;
        }
    }
    return cnt;
}



static int32_t g_occ_last_sx = 0x7FFFFFFF, g_occ_last_sy = 0x7FFFFFFF, g_occ_last_sz = 0x7FFFFFFF;

void sync_occ_hierarchy_gpu(const float cam[3]) {
    int32_t csx = ((int32_t)floorf(cam[0]) >> 4) - 8;
    int32_t csy = ((int32_t)floorf(cam[1]) >> 4) - 4;
    int32_t csz = ((int32_t)floorf(cam[2]) >> 4) - 8;
    if (!g_occ_dirty && csx == g_occ_last_sx && csy == g_occ_last_sy && csz == g_occ_last_sz) return;

    static uint32_t occ_words[262144];
    static uint32_t macro_words[64];
    memset(occ_words, 0, sizeof(occ_words));
    memset(macro_words, 0, sizeof(macro_words));

    for (int32_t sy = 0; sy < 8; ++sy) {
        int32_t wsy = csy + sy;
        for (int32_t sz = 0; sz < 16; ++sz) {
            int32_t wsz = csz + sz;
            for (int32_t sx = 0; sx < 16; ++sx) {
                int32_t wsx = csx + sx;
                int32_t slot = find_slot(wsx, wsy, wsz);
                int has_solid = 0;
                if (slot >= 0) {
                    const stone_sec_t *sec = &g_secs[slot];
                    for (int i = 0; i < 64; ++i) {
                        if (sec->occ_mask[i] != 0ULL) { has_solid = 1; break; }
                    }
                    if (has_solid) {
                        for (uint32_t y = 0; y < 16u; ++y) {
                            uint32_t wy = (uint32_t)sy * 16u + y;
                            for (uint32_t z = 0; z < 16u; ++z) {
                                uint32_t wz = (uint32_t)sz * 16u + z;
                                uint64_t lrow64 = sec->light_mask ? sec->light_mask[(y << 2u) | (z >> 2u)] : 0ULL;
                                uint64_t row64 = sec->occ_mask[(y << 2u) | (z >> 2u)] & ~lrow64;
                                uint32_t row16 = (uint32_t)((row64 >> ((z & 3u) << 4u)) & 0xFFFFu);
                                if (row16) {
                                    uint32_t wx0 = (uint32_t)sx * 16u;
                                    uint32_t word_idx = ((wy * 256u + wz) * 256u + wx0) >> 5u;
                                    uint32_t shift = (wx0 & 16u);
                                    occ_words[word_idx] |= (row16 << shift);
                                }
                            }
                        }
                    }
                } else if (wsy < 0) {
                    has_solid = 1;
                    for (uint32_t y = 0; y < 16u; ++y) {
                        uint32_t wy = (uint32_t)sy * 16u + y;
                        for (uint32_t z = 0; z < 16u; ++z) {
                            uint32_t wz = (uint32_t)sz * 16u + z;
                            uint32_t wx0 = (uint32_t)sx * 16u;
                            uint32_t word_idx = ((wy * 256u + wz) * 256u + wx0) >> 5u;
                            occ_words[word_idx] |= (0xFFFFu << (wx0 & 16u));
                        }
                    }
                }
                if (has_solid) {
                    uint32_t mbit = (uint32_t)((sy * 16 + sz) * 16 + sx);
                    macro_words[mbit >> 5u] |= (1u << (mbit & 31u));
                }
            }
        }
    }
    int32_t origin[3] = { csx * 16, csy * 16, csz * 16 };
    vf_vk_upload_occ(origin, occ_words, 262144u, macro_words, 64u);
    g_occ_last_sx = csx; g_occ_last_sy = csy; g_occ_last_sz = csz;
    g_occ_dirty = 0;
}

