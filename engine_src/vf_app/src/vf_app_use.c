#include "vf_app_internal.h"

uint8_t g_helm_rmb_ticks = 0u;

int vf_app_try_use_rmb(void) {
    if (g_seated_helm_nid != VF_RS_NONE) {
        int looking_at_helm = 0;
        if (g_hit_valid) {
            uint16_t bid_h = (g_seated_helm_nid < VF_RS_MAX_NODES) ? g_rs.body_id[g_seated_helm_nid] : 0u;
            if (vf_rs_find(&g_rs, bid_h, g_hit_x, g_hit_y, g_hit_z) == g_seated_helm_nid ||
                vf_rs_find(&g_rs, 0u, g_hit_x, g_hit_y, g_hit_z) == g_seated_helm_nid) {
                looking_at_helm = 1;
            }
        }
        if (looking_at_helm || g_last_pitch < -60.0f) {
            vf_rs_helm_release(&g_rs, g_seated_helm_nid);
            g_seated_helm_nid = VF_RS_NONE;
            g_helm_lmb = 0u;
            g_helm_rmb_ticks = 0u;
        } else {
            g_helm_rmb_ticks = 4u;
        }
        return 1;
    }
    if (!g_hit_valid) {
        if (g_selected >= 0 && g_selected < 9 && g_inv[g_selected].count > 0 &&
            g_bucket_milk_id > 0u && g_inv[g_selected].item_id == g_bucket_milk_id) {
            if (!g_creative_mode) { g_inv[g_selected].item_id = g_bucket_empty_id; g_inv[g_selected].count = 1u; }
        }
        return 1;
    }

    /* 0. RMB on any 4/20 CONTAINER opens its UI on world 0 or body_id > 0 */
    if (!g_player_sneaking) {
        uint16_t hcell = get_block_body(g_hit_body_id, g_hit_x, g_hit_y, g_hit_z);
        uint16_t hid   = VF_CELL_ID(hcell);
        uint8_t  hct   = get_block_cont_type(hid);
        if (hct != VF_CONT_INVALID) {
            g_cont.open_active  = 1;
            g_cont.open_type    = hct;
            g_cont.open_body_id = g_hit_body_id;
            g_cont.open_wx      = g_hit_x;
            g_cont.open_wy      = g_hit_y;
            g_cont.open_wz      = g_hit_z;
            g_cont.open_cont_id = vf_cont_find_body(&g_cont, g_hit_body_id, g_hit_x, g_hit_y, g_hit_z);
            if (g_cont.open_cont_id == VF_CONT_NONE && get_block_cont_slot_count(hid) > 0u) {
                g_cont.open_cont_id = vf_cont_alloc_body(&g_cont, g_hit_body_id, g_hit_x, g_hit_y, g_hit_z,
                                                         hct, get_block_cont_slot_count(hid), VF_CELL_META(hcell) & 7u);
            }
            if (g_hit_body_id == 0u && (hct == VF_CONT_CHEST || hct == VF_CONT_ENDER)) {
                uint8_t cf = VF_CELL_META(hcell) & 3u;
                uint8_t cc = get_shape_conn4(g_hit_x, g_hit_y, g_hit_z, VF_SHAPE_CHEST);
                uint16_t ltex = (hct == VF_CONT_ENDER) ? 1146u : 1143u;
                uint16_t ktex = (hct == VF_CONT_ENDER) ? 1180u : 1179u;
                uint16_t pid = (hct == VF_CONT_CHEST && g_cont.open_cont_id < VF_CONT_MAX)
                             ? g_cont.hdrs[g_cont.open_cont_id].partner_id : VF_CONT_NONE;
                if (pid < VF_CONT_MAX) {
                    int32_t pwx = g_cont.wx[pid], pwy = g_cont.wy[pid], pwz = g_cont.wz[pid];
                    uint8_t pcc = get_shape_conn4(pwx, pwy, pwz, VF_SHAPE_CHEST);
                    int8_t dx = (int8_t)(pwx - g_hit_x);
                    int8_t dz = (int8_t)(pwz - g_hit_z);
                    /* One unified seamless double-chest lid on master + static hide on slave */
                    chest_promote_lid(g_hit_x, g_hit_y, g_hit_z, cf, cc, ltex, ktex, -1.48f, 1u, dx, dz);
                    chest_promote_lid(pwx, pwy, pwz, cf, pcc, ltex, ktex, -1.48f, 2u, (int8_t)-dx, (int8_t)-dz);
                } else {
                    chest_promote_lid(g_hit_x, g_hit_y, g_hit_z, cf, cc, ltex, ktex, -1.48f, 0u, 0, 0);
                }
            }
            memset(g_cont.temp_slots, 0, sizeof(g_cont.temp_slots));
            return 1;
        }
    }

    /* 1. RMB on an existing Trapdoor toggles open/closed on world 0 or body_id > 0 */
    if (!g_player_sneaking) {
        uint16_t hcell = get_block_body(g_hit_body_id, g_hit_x, g_hit_y, g_hit_z);
        uint16_t hid   = VF_CELL_ID(hcell);
        if (hid < g_block_def_count && g_block_defs[hid].category == VF_CAT_SHAPE &&
            g_block_defs[hid].orient_mode == VF_SHAPE_TRAPDOOR) {
            uint8_t nmeta = (uint8_t)(VF_CELL_META(hcell) ^ 4u);
            set_block_body(g_hit_body_id, g_hit_x, g_hit_y, g_hit_z, VF_CELL_PACK(hid, nmeta));
            return 1;
        }
    }

    vf_inv_slot_t *act = &g_inv[g_selected];
    int has_held = (act->item_id != VF_ST_AIR && act->item_id < g_block_def_count && act->count > 0);

    /* 1r-shift. 8B Shift+RMB (works even with empty hand!): isolate bus face OR mirror MUX/REG/ALU */
    if (g_player_sneaking) {
        uint16_t rid = vf_rs_find(&g_rs, g_hit_body_id, g_hit_x, g_hit_y, g_hit_z);
        if (rid != VF_RS_NONE) {
            uint8_t rk = g_rs.kind[rid];
            if (rk == VF_RS_KIND_BUS) {
                int face = 0;
                if (g_hit_nz < 0) face = 0;
                else if (g_hit_nz > 0) face = 1;
                else if (g_hit_nx > 0) face = 2;
                else if (g_hit_nx < 0) face = 3;
                else if (g_hit_ny > 0) face = 4;
                else if (g_hit_ny < 0) face = 5;
                g_rs.conn_mask[rid] ^= (uint8_t)(1u << face);
                g_rs.dirty_graph = 1u;
                return 1;
            } else if (rk == VF_RS_KIND_MUX || rk == VF_RS_KIND_REG || rk == VF_RS_KIND_ALU) {
                g_rs.mirror[rid] ^= 1u;
                g_rs.dirty_graph = 1u;
                return 1;
            }
        }
    }

    /* 1r-card. Holding punch_card on babbage_drum swaps physical card; never places as block */
    if (has_held && g_rs_rt_start > 0u && is_punch_card_item(act->item_id)) {
        uint16_t rid = vf_rs_find(&g_rs, g_hit_body_id, g_hit_x, g_hit_y, g_hit_z);
        if (rid != VF_RS_NONE && g_rs.kind[rid] == VF_RS_KIND_DRUM) {
            uint8_t d = g_rs.drum_id[rid];
            if (d < VF_BB_MAX_DRUMS && g_bb_drums.used[d]) {
                uint8_t old_cid = g_bb_drums.card_id[d];
                uint8_t new_cid = act->flags;
                if (new_cid == 0u) {
                    new_cid = vf_bb_card_alloc(&g_bb_cards, "CUSTOM");
                    if (new_cid > 0u) vf_bb_card_load_preset(&g_bb_cards, new_cid, 0);
                }
                g_bb_drums.card_id[d] = new_cid;
                vf_bb_drum_reset(&g_bb_drums, d);
                act->flags = old_cid;
                if (old_cid == 0u && !g_creative_mode) { act->count = 0u; act->item_id = VF_ST_AIR; }
            }
        }
        return 1;
    }

    /* 1r. 8A/8B REDSTONE RMB interactions (works with EMPTY HAND too!) */
    if (!g_player_sneaking) {
        uint16_t rid = vf_rs_find(&g_rs, g_hit_body_id, g_hit_x, g_hit_y, g_hit_z);
        if (rid != VF_RS_NONE) {
            uint8_t rk = g_rs.kind[rid];
            if (rk == VF_RS_KIND_LEVER) {
                uint8_t nv = g_rs.net_val[rid] ? 0u : 15u;
                g_rs.net_val[rid] = nv;
                g_rs.state[rid]   = nv;
                vf_rs_wake_island(&g_rs, g_rs.island_id[rid]);
                return 1;
            } else if (rk == VF_RS_KIND_BUTTON) {
                uint16_t hbid = VF_CELL_ID(get_block_body(g_hit_body_id, g_hit_x, g_hit_y, g_hit_z));
                const char *bnm = vf_stone_get_block_name(hbid);
                uint32_t dur = (bnm && strstr(bnm, "oak") != NULL) ? 30u : 20u;
                g_rs.net_val[rid] = 15u;
                g_rs.state[rid]   = 15u;
                vf_rs_wake_island(&g_rs, g_rs.island_id[rid]);
                vf_rs_schedule(&g_rs, rid, g_rs.island_id[rid], 0u, 1u, dur);
                return 1;
            } else if (rk == VF_RS_KIND_REPEATER) {
                g_rs.param[rid] = (uint8_t)((g_rs.param[rid] & 3u) + 1u);
                g_rs.dirty_graph = 1u;
                return 1;
            } else if (rk == VF_RS_KIND_COMPARATOR) {
                g_rs.param[rid] ^= 1u;
                g_rs.dirty_graph = 1u;
                return 1;

            } else if (rk == VF_RS_KIND_ALU) {
                g_rs.param[rid] = (uint8_t)((g_rs.param[rid] + 1u) & 7u);
                g_rs.dirty_graph = 1u;
                vf_rs_wake_island(&g_rs, g_rs.island_id[rid]);
                return 1;
            } else if (rk == VF_RS_KIND_DRUM) {
                uint8_t d = g_rs.drum_id[rid];
                if (d < VF_BB_MAX_DRUMS && g_bb_drums.used[d]) {
                    g_open_drum = (int)d;
                    return 1;
                }
            } else if (rk == VF_RS_KIND_ANCHOR) {
                if (g_rs.body_id[rid] == 0u) {
                    (void)vf_body_detach_from_anchor(g_hit_x, g_hit_y, g_hit_z);
                } else {
                    (void)vf_body_toggle_drydock(g_rs.body_id[rid]);
                }
                return 1;
            } else if (rk == VF_RS_KIND_HINGE || rk == VF_RS_KIND_SLIDER) {
                (void)vf_body_toggle_hinge_mode(rid);
                return 1;
            } else if (rk == VF_RS_KIND_COUPLER) {
                g_rs.param[rid] ^= 1u;
                vf_rs_wake_island(&g_rs, g_rs.island_id[rid]);
                return 1;
            } else if (rk == VF_RS_KIND_HELM) {
                g_seated_helm_nid = rid;
                g_helm_lmb = 0u;
                return 1;
            } else if (rk == VF_RS_KIND_IMU) {
                g_rs.param[rid] = (uint8_t)((g_rs.param[rid] + 1u) % 6u);
                vf_rs_wake_island(&g_rs, g_rs.island_id[rid]);
                return 1;
            }
        }
    }

    if (!has_held) return 1;

    uint16_t place_blk = act->item_id;

    /* 1a. 9/20 TOOL_HARVEST RMB utility actions on world 0 or body_id > 0 */
    if (is_tool_item(place_blk)) {
        uint16_t tbid  = g_hit_body_id;
        uint16_t hcell = get_block_body(tbid, g_hit_x, g_hit_y, g_hit_z);
        uint16_t hid   = VF_CELL_ID(hcell);
        const char *hnm = (hid < g_block_def_count) ? vf_stone_get_block_name(hid) : "";
        int spent = 0;
        if (place_blk == g_tool_hoe_id) {
            if (hid == VF_ST_DIRT || (hnm && (strstr(hnm, "grass_block") != NULL || strstr(hnm, "dirt") != NULL))) {
                uint16_t farm = find_blk_by_name("farmland");
                if (farm > 0u) { set_block_body(tbid, g_hit_x, g_hit_y, g_hit_z, farm); spent = 1; }
            }
        } else if (place_blk == g_tool_shovel_id) {
            if (hid == VF_ST_DIRT || (hnm && strstr(hnm, "grass_block") != NULL)) {
                uint16_t path = find_blk_by_name("dirt_path");
                if (path == 0u) path = find_blk_by_name("coarse_dirt");
                if (path > 0u) { set_block_body(tbid, g_hit_x, g_hit_y, g_hit_z, path); spent = 1; }
            }
        } else if (place_blk == g_tool_axe_id) {
            if (hid < g_block_def_count && g_block_defs[hid].prev_state_id != 0u) {
                set_block_body(tbid, g_hit_x, g_hit_y, g_hit_z, g_block_defs[hid].prev_state_id);
                spent = 1;
            }
        } else if (place_blk == g_tool_flint_id) {
            int32_t px = g_hit_x + g_hit_nx, py = g_hit_y + g_hit_ny, pz = g_hit_z + g_hit_nz;
            if (VF_CELL_ID(get_block_body(tbid, px, py, pz)) == VF_ST_AIR) {
                uint16_t fire_blk = find_blk_by_name("campfire");
                if (fire_blk == 0u) fire_blk = VF_ST_TORCH;
                set_block_body(tbid, px, py, pz, fire_blk);
                if (tbid > 0u) vf_body_recompute_bounds_mass(tbid);
                spent = 1;
            }
        } else if (place_blk == g_tool_brush_id) {
            if (g_block_harvest[hid] & VF_HARV_BRUSH) {
                uint32_t rh = ((uint32_t)g_hit_x * 73856093u ^ (uint32_t)g_hit_z * 83492791u ^ (uint32_t)g_world_tick);
                static const char *const FINDS[4] = { "coal_ore", "iron_ore", "lapis_ore", "gold_ore" };
                uint16_t fid = find_blk_by_name(FINDS[rh & 3u]);
                if (fid == 0u) fid = VF_ST_COBBLE;
                uint16_t ftex = g_block_defs[fid].tex_faces[0];
                float dx = (float)g_hit_x + 0.5f, dy = (float)g_hit_y + 1.05f, dz = (float)g_hit_z + 0.5f;
                if (tbid > 0u && tbid < VF_BODY_MAX && g_bodies.used[tbid]) {
                    float loc[3] = { (float)g_hit_x + 0.5f, (float)g_hit_y + 0.5f, (float)g_hit_z + 0.5f }, rw[3];
                    vf_quat_rot_vec3(rw, g_bodies.quat[tbid], loc);
                    dx = g_bodies.pos[tbid][0] + rw[0]; dy = g_bodies.pos[tbid][1] + rw[1] + 0.55f; dz = g_bodies.pos[tbid][2] + rw[2];
                }
                uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, ftex, dx, dy, dz,
                                                0.0f, 2.8f, 0.0f,
                                                0.18f, 0.36f, 4.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
                if (bid != UINT32_MAX) {
                    g_phys.tiles[bid >> 3u].item_id[bid & 7u] = fid;
                    g_phys.tiles[bid >> 3u].item_count[bid & 7u] = 1u;
                    g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.25f;
                }
                spent = 1;
            }
        } else if (place_blk == g_tool_shears_id) {
            if (g_block_harvest[hid] & VF_HARV_SHEARS) {
                vf_stone_break();
                spent = 1;
            }
        }
        if (spent && !g_creative_mode && is_alloy_tool_item(place_blk) && act->flags > 0u && g_tool_pool.used[act->flags]) {
            uint8_t tid = act->flags;
            if (g_tool_pool.durability[tid] > 1u) g_tool_pool.durability[tid]--;
            else { tool_pool_free_id(tid); act->item_id = VF_ST_AIR; act->count = 0u; act->flags = 0u; }
        }
        return 1;
    }

    /* 1b. 7/20 FLUID_BUCKET interactions (milk, empty bucket scoop, water/lava/snow/mob buckets) */
    if (is_bucket_item(place_blk)) {
        /* Milk bucket: drink anywhere (hook for 15/20 POTION status clear) */
        if (place_blk == g_bucket_milk_id) {
            if (!g_creative_mode) { act->item_id = g_bucket_empty_id; act->count = 1u; }
            return 1;
        }
        /* Empty bucket (stack up to 16): scoop ONLY sources (lvl==0) or powder_snow, never overwrite stack! */
        if (place_blk == g_bucket_empty_id) {
            uint8_t fl = get_fluid_world(g_hit_x, g_hit_y, g_hit_z);
            uint16_t filled_id = 0u;
            if (fl != 0u && VF_FLUID_LVL(fl) == 0u && VF_FLUID_FALL(fl) == 0u) {
                uint32_t fty = VF_FLUID_TYPE(fl);
                filled_id = (fty == VF_FLUID_LAVA) ? g_bucket_lava_id : g_bucket_water_id;
                set_fluid_world(g_hit_x, g_hit_y, g_hit_z, 0u, 0);
            } else if (g_powder_snow_id > 0u && VF_CELL_ID(get_block_world(g_hit_x, g_hit_y, g_hit_z)) == g_powder_snow_id) {
                filled_id = g_bucket_snow_id;
                set_block_world(g_hit_x, g_hit_y, g_hit_z, VF_ST_AIR);
            } else {
                return 1;
            }
            if (!g_creative_mode) {
                if (act->count <= 1u) {
                    act->item_id = filled_id;
                    act->count   = 1u;
                } else {
                    act->count--;
                    if (inv_try_add_item(filled_id, 1u) > 0u) {
                        /* Inventory full -> drop filled bucket in front of player */
                        uint32_t db = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, g_block_defs[filled_id].tex_faces[0],
                                                       g_phys.tiles[0].px[0], g_phys.tiles[0].py[0] + 1.1f, g_phys.tiles[0].pz[0],
                                                       0.0f, 2.2f, 0.0f,
                                                       0.18f, 0.36f, 4.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
                        if (db != UINT32_MAX) {
                            g_phys.tiles[db >> 3u].item_id[db & 7u]    = filled_id;
                            g_phys.tiles[db >> 3u].item_count[db & 7u] = 1u;
                            g_phys.tiles[db >> 3u].rest_timer[db & 7u] = 0.50f;
                        }
                    }
                }
            }
            return 1;
        }
        int32_t tx = g_hit_x + g_hit_nx, ty = g_hit_y + g_hit_ny, tz = g_hit_z + g_hit_nz;
        /* Water bucket & Mob buckets: allow waterlogging waterloggable hit block (incl. Shift+RMB on chest!) */
        if (place_blk == g_bucket_water_id || is_mob_bucket_item(place_blk)) {
            uint16_t hit_bid = VF_CELL_ID(get_block_world(g_hit_x, g_hit_y, g_hit_z));
            if (is_waterloggable_block(hit_bid)) {
                uint8_t cur_f = get_fluid_world(g_hit_x, g_hit_y, g_hit_z);
                if (VF_FLUID_TYPE(cur_f) != VF_FLUID_WATER || VF_FLUID_LVL(cur_f) != 0u) {
                    tx = g_hit_x; ty = g_hit_y; tz = g_hit_z;
                }
            }
            set_fluid_world(tx, ty, tz, VF_FLUID_PACK(VF_FLUID_WATER, 0u, 0u), 0);
            if (is_mob_bucket_item(place_blk)) {
                /* Visual swimming mob stub until 19/20 SPAWN_EGG connects full AI mob registry */
                uint32_t mb = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, g_block_defs[place_blk].tex_faces[0],
                                               (float)tx + 0.5f, (float)ty + 0.35f, (float)tz + 0.5f,
                                               0.6f, 0.8f, -0.4f,
                                               0.22f, 0.28f, 3.0f, 0.30f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
                if (mb != UINT32_MAX) {
                    g_phys.tiles[mb >> 3u].item_id[mb & 7u]    = 0u; /* non-pickupable swimming critter stub */
                    g_phys.tiles[mb >> 3u].item_count[mb & 7u] = 0u;
                }
            }
            if (!g_creative_mode) { act->item_id = g_bucket_empty_id; act->count = 1u; }
            return 1;
        }
        /* Lava bucket: STRICTLY no waterlogging (only pours into adjacent non-solid, non-shape cell) */
        if (place_blk == g_bucket_lava_id) {
            if (!is_world_solid_1bit(tx, ty, tz) && !world_has_shape_bit(tx, ty, tz)) {
                set_fluid_world(tx, ty, tz, VF_FLUID_PACK(VF_FLUID_LAVA, 0u, 0u), 0);
                if (!g_creative_mode) { act->item_id = g_bucket_empty_id; act->count = 1u; }
            }
            return 1;
        }
        /* Powder snow bucket: places powder_snow block */
        if (place_blk == g_bucket_snow_id && g_powder_snow_id > 0u) {
            if (VF_CELL_ID(get_block_world(tx, ty, tz)) == VF_ST_AIR) {
                set_block_world(tx, ty, tz, g_powder_snow_id);
                if (!g_creative_mode) { act->item_id = g_bucket_empty_id; act->count = 1u; }
            }
            return 1;
        }
        return 1;
    }

    return 0;
}
