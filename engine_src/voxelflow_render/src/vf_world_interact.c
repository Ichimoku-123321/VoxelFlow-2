#include "vf_world_internal.h"

void vf_stone_mine_hold(int lmb_down, float dt) {
    static int     mining_active = 0;
    static int32_t m_x = 0, m_y = 0, m_z = 0;
    static float   m_prog = 0.0f;
    static float   m_cd   = 0.0f;

    if (m_cd > 0.0f) m_cd -= dt;
    if (!lmb_down || !g_hit_valid) {
        if (mining_active) {
            uint64_t key = pack_blk_key(m_x, m_y, m_z);
            for (uint32_t i = 0; i < SP_DMG_CAP; ++i) {
                if (g_dmg_hp[i].used && g_dmg_hp[i].key == key) { g_dmg_hp[i].used = 0; break; }
            }
            mining_active = 0;
            m_prog = 0.0f;
        }
        g_mine_prog_ui = 0.0f;
        return;
    }
    if (m_cd > 0.0f) return;

    uint16_t blk = VF_CELL_ID(get_block_world(g_hit_x, g_hit_y, g_hit_z));
    if (blk == VF_ST_AIR || blk >= g_block_def_count) { g_mine_prog_ui = 0.0f; return; }
    const vf_block_def_t *def = &g_block_defs[blk];
    int is_fly = (g_phys.tiles[0].flags[0] & VF_BODY_FLAG_FLY) != 0;
    if (g_creative_mode || is_fly) {
        /* Creative (~) or Fly (V): instant break on click + 0.18s hold repeat */
        mining_active = 0;
        m_prog = 0.0f;
        g_mine_prog_ui = 0.0f;
        m_cd = 0.18f;
        vf_stone_break();
        return;
    }
    if (def->hardness_ticks == 0xFFFFu) { g_mine_prog_ui = 0.0f; return; }

    if (!mining_active || g_hit_x != m_x || g_hit_y != m_y || g_hit_z != m_z) {
        if (mining_active) {
            uint64_t old_k = pack_blk_key(m_x, m_y, m_z);
            for (uint32_t i = 0; i < SP_DMG_CAP; ++i) {
                if (g_dmg_hp[i].used && g_dmg_hp[i].key == old_k) { g_dmg_hp[i].used = 0; break; }
            }
        }
        mining_active = 1;
        m_x = g_hit_x; m_y = g_hit_y; m_z = g_hit_z;
        m_prog = 0.0f;
    }

    /* 9/20 TOOL_HARVEST — branchless 1-byte block harvest check & alloy DPS */
    uint8_t hmask = g_block_harvest[blk];
    uint8_t req_ore = (uint8_t)(hmask & (VF_HARV_REQ_IRON | VF_HARV_REQ_SILVER));
    vf_inv_slot_t *held = &g_inv[g_selected];
    uint8_t h_bit = (held->count > 0u) ? tool_harv_bit_from_item(held->item_id) : 0u;
    uint8_t t_ore_mask = 0u;
    float t_iron_pwr = VF_WOOD_BASE_POWER;
    float t_silv_pwr = VF_WOOD_BASE_POWER;
    float t_speed    = VF_WOOD_BASE_SPEED;
    if (held->count > 0u && is_alloy_tool_item(held->item_id) && held->flags > 0u && g_tool_pool.used[held->flags]) {
        uint8_t tid = held->flags;
        t_ore_mask = g_tool_pool.ore_mask[tid];
        t_iron_pwr = g_tool_pool.iron_power[tid];
        t_silv_pwr = g_tool_pool.silver_power[tid];
        t_speed    = g_tool_pool.speed_mult[tid];
    } else if (held->count > 0u && held->item_id == g_tool_shears_id && (hmask & VF_HARV_SHEARS)) {
        t_speed = 6.0f;
    }
    uint32_t can_harv   = ((t_ore_mask & req_ore) == req_ore);
    uint32_t cls_match  = ((hmask & h_bit) != 0u);
    uint32_t need_silv  = ((req_ore & VF_HARV_REQ_SILVER) != 0u);
    uint32_t need_iron  = ((req_ore & VF_HARV_REQ_IRON) != 0u);
    float eff_pwr = need_silv
                  ? (need_iron ? (t_iron_pwr < t_silv_pwr ? t_iron_pwr : t_silv_pwr) : t_silv_pwr)
                  : t_iron_pwr;
    float dps = (cls_match ? (eff_pwr * t_speed) : (0.5f * t_speed));
    if (!can_harv) dps *= 0.20f;
    if (dps < 0.10f) dps = 0.10f;
    float base_sec = (def->hardness_ticks > 0u) ? ((float)def->hardness_ticks * (1.0f / 64.0f)) : 0.05f;
    float break_sec = base_sec / dps;
    if (break_sec < 0.04f) break_sec = 0.04f;
    if (break_sec > 8.0f)  break_sec = 8.0f;
    m_prog += dt / break_sec;
    g_mine_prog_ui = (m_prog < 1.0f) ? m_prog : 1.0f;

    uint64_t key = pack_blk_key(m_x, m_y, m_z);
    int slot = -1;
    for (uint32_t i = 0; i < SP_DMG_CAP; ++i) {
        if (g_dmg_hp[i].used && g_dmg_hp[i].key == key) { slot = (int)i; break; }
        if (!g_dmg_hp[i].used && slot < 0) slot = (int)i;
    }

    if (m_prog >= 1.0f) {
        if (slot >= 0) g_dmg_hp[slot].used = 0;
        mining_active = 0;
        m_prog = 0.0f;
        g_mine_prog_ui = 0.0f;
        m_cd = 0.14f;
        vf_stone_break();
    } else if (slot >= 0) {
        g_dmg_hp[slot].key        = key;
        g_dmg_hp[slot].wx         = m_x;
        g_dmg_hp[slot].wy         = m_y;
        g_dmg_hp[slot].wz         = m_z;
        g_dmg_hp[slot].max_hp     = 1.0f;
        g_dmg_hp[slot].hp         = 1.0f - m_prog;
        g_dmg_hp[slot].cool_timer = 0.5f;
        g_dmg_hp[slot].used       = 1;
    }
}

void vf_stone_pick_block(void) {
    if (!g_hit_valid) return;
    uint16_t blk = VF_CELL_ID(get_block_world(g_hit_x, g_hit_y, g_hit_z));
    if (blk == VF_ST_AIR || blk >= g_block_def_count) return;
    const vf_block_def_t *def = &g_block_defs[blk];
    uint16_t base = (def->base_block_id != 0u && def->base_block_id < g_block_def_count) ? def->base_block_id : blk;
    for (int i = 0; i < 9; ++i) {
        if (g_inv[i].count > 0 && g_inv[i].item_id == base) {
            g_selected = i;
            g_dirty_disk = 1;
            return;
        }
    }
    free_slot_aux(g_inv[g_selected].item_id, g_inv[g_selected].flags);
    g_inv[g_selected].item_id = base;
    g_inv[g_selected].count   = is_shulker_block(base) ? 1u : 64u;
    g_inv[g_selected].flags   = 0u;
    if (is_shulker_block(base)) {
        uint16_t cid = vf_cont_hash_find(&g_cont, pack_blk_key(g_hit_x, g_hit_y, g_hit_z));
        if (cid < VF_CONT_MAX && g_cont.hdrs[cid].non_empty_mask != 0u) {
            uint8_t bag = vf_shulker_bag_alloc(&g_cont);
            vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
            if (bag && sl) {
                memcpy(g_cont.shulker_bags[bag].slots, sl, 27u * sizeof(vf_inv_slot_t));
                g_inv[g_selected].flags = bag;
            }
        }
    }
    g_dirty_disk = 1;
}

void vf_stone_break(void) {
    if (!g_hit_valid) return;
    uint16_t raw_cell = get_block_world(g_hit_x, g_hit_y, g_hit_z);
    uint16_t blk = VF_CELL_ID(raw_cell);
    if (blk != 0u && blk == g_flora_tallgrass_id) {
        int32_t py_other = (VF_CELL_META(raw_cell) & 1u) ? (g_hit_y - 1) : (g_hit_y + 1);
        if (VF_CELL_ID(get_block_world(g_hit_x, py_other, g_hit_z)) == g_flora_tallgrass_id) {
            set_block_world(g_hit_x, py_other, g_hit_z, VF_ST_AIR);
        }
    }
    uint8_t drop_shulker_bag = 0u;

    /* Clean up container pool entry before clearing voxel */
    uint16_t cid = vf_cont_hash_find(&g_cont, pack_blk_key(g_hit_x, g_hit_y, g_hit_z));
    if (cid < VF_CONT_MAX) {
        vf_container_t *c = &g_cont.hdrs[cid];
        uint16_t pid = c->partner_id;
        vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
        if (c->type == VF_CONT_SHULKER) {
            if (sl && c->non_empty_mask != 0u) {
                drop_shulker_bag = vf_shulker_bag_alloc(&g_cont);
                if (drop_shulker_bag != 0u) {
                    memcpy(g_cont.shulker_bags[drop_shulker_bag].slots, sl, 27u * sizeof(vf_inv_slot_t));
                }
            }
        } else if (sl) {
            /* Spill container contents as physics items */
            for (uint32_t i = 0u; i < c->slot_count; ++i) {
                if (sl[i].item_id == 0u || sl[i].count == 0u) continue;
                uint16_t dtex = g_block_defs[sl[i].item_id].tex_faces[0];
                uint32_t hh = ((uint32_t)g_hit_x * 73856093u ^ (uint32_t)i * 2654435761u ^ (uint32_t)g_world_tick);
                float sx = ((float)(hh & 255u) / 255.0f - 0.5f) * 3.0f;
                float sz = ((float)((hh >> 8) & 255u) / 255.0f - 0.5f) * 3.0f;
                uint32_t ib = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, dtex,
                                               (float)g_hit_x + 0.5f, (float)g_hit_y + 0.35f, (float)g_hit_z + 0.5f,
                                               sx, 3.2f, sz,
                                               0.18f, 0.36f, 4.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
                if (ib != UINT32_MAX) {
                    g_phys.tiles[ib >> 3u].item_id[ib & 7u]    = sl[i].item_id;
                    g_phys.tiles[ib >> 3u].item_count[ib & 7u] = is_aux_flagged_item(sl[i].item_id) ? sl[i].flags : sl[i].count;
                    g_phys.tiles[ib >> 3u].rest_timer[ib & 7u] = 0.25f;
                }
            }
        }
        int32_t pwx = 0, pwy = 0, pwz = 0;
        if (pid != VF_CONT_NONE && pid < VF_CONT_MAX) {
            pwx = g_cont.wx[pid]; pwy = g_cont.wy[pid]; pwz = g_cont.wz[pid];
        }
        vf_cont_free(&g_cont, cid);
        if (pid != VF_CONT_NONE) {
            int32_t ps = find_slot(pwx >> 4, pwy >> 4, pwz >> 4);
            if (ps >= 0) g_secs[ps].dirty_mesh = 1;
        }
        cont_wake_nearby_hoppers(g_hit_x, g_hit_y, g_hit_z);
    }

    chest_cancel_anim_at(g_hit_x, g_hit_y, g_hit_z);
    set_block_world(g_hit_x, g_hit_y, g_hit_z, VF_ST_AIR);
    if (blk != VF_ST_AIR && blk < g_block_def_count) {
        vf_inv_slot_t *held = &g_inv[g_selected];
        uint8_t req_ore = (uint8_t)(g_block_harvest[blk] & (VF_HARV_REQ_IRON | VF_HARV_REQ_SILVER));
        uint8_t t_ore_mask = 0u;
        if (held->count > 0u && is_alloy_tool_item(held->item_id) && held->flags > 0u && g_tool_pool.used[held->flags]) {
            t_ore_mask = g_tool_pool.ore_mask[held->flags];
            if (!g_creative_mode) {
                uint8_t tid = held->flags;
                if (g_tool_pool.durability[tid] > 1u) {
                    g_tool_pool.durability[tid]--;
                } else {
                    tool_pool_free_id(tid);
                    held->item_id = VF_ST_AIR;
                    held->count   = 0u;
                    held->flags   = 0u;
                }
            }
        }
        int allow_drop = g_creative_mode || ((t_ore_mask & req_ore) == req_ore);
        if (allow_drop) {
            const vf_block_def_t *def = &g_block_defs[blk];
            uint16_t drop_id = def->drop_item_id;
            if (held->count > 0u && held->item_id == g_tool_shears_id && (g_block_harvest[blk] & VF_HARV_SHEARS)) {
                drop_id = (def->base_block_id != 0u && def->base_block_id < g_block_def_count) ? def->base_block_id : blk;
            }
            if (drop_id == 0u || drop_id >= g_block_def_count) {
                drop_id = (def->base_block_id != 0u && def->base_block_id < g_block_def_count) ? def->base_block_id : blk;
            }
            uint16_t tex = g_block_defs[drop_id].tex_faces[0];
            uint32_t h = ((uint32_t)g_hit_x * 73856093u ^ (uint32_t)g_hit_y * 19349663u ^ (uint32_t)g_hit_z * 83492791u) ^ ((uint32_t)g_world_tick * 2654435761u);
            float rx = ((float)((h & 255u)) / 255.0f - 0.5f) * 2.2f;
            float rz = ((float)(((h >> 8) & 255u)) / 255.0f - 0.5f) * 2.2f;
            uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex,
                                            (float)g_hit_x + 0.5f, (float)g_hit_y + 0.25f, (float)g_hit_z + 0.5f,
                                            rx, 3.4f, rz,
                                            0.20f, 0.40f, 5.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
            if (bid != UINT32_MAX) {
                g_phys.tiles[bid >> 3u].item_id[bid & 7u] = drop_id;
                g_phys.tiles[bid >> 3u].item_count[bid & 7u] = is_shulker_block(drop_id) ? drop_shulker_bag : 1u;
                g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.20f;
            }
        }
    }
}

void vf_stone_place(void) {
    if (!g_hit_valid) {
        if (g_selected >= 0 && g_selected < 9 && g_inv[g_selected].count > 0 &&
            g_bucket_milk_id > 0u && g_inv[g_selected].item_id == g_bucket_milk_id) {
            if (!g_creative_mode) { g_inv[g_selected].item_id = g_bucket_empty_id; g_inv[g_selected].count = 1u; }
        }
        return;
    }

    /* 0. RMB on any 4/20 CONTAINER opens its UI (unless Shift-sneaking to place against it) */
    if (!g_player_sneaking) {
        uint16_t hcell = get_block_world(g_hit_x, g_hit_y, g_hit_z);
        uint16_t hid   = VF_CELL_ID(hcell);
        uint8_t  hct   = get_block_cont_type(hid);
        if (hct != VF_CONT_INVALID) {
            g_cont.open_active = 1;
            g_cont.open_type   = hct;
            g_cont.open_wx     = g_hit_x;
            g_cont.open_wy     = g_hit_y;
            g_cont.open_wz     = g_hit_z;
            g_cont.open_cont_id = vf_cont_hash_find(&g_cont, pack_blk_key(g_hit_x, g_hit_y, g_hit_z));
            if (g_cont.open_cont_id == VF_CONT_NONE && get_block_cont_slot_count(hid) > 0u) {
                g_cont.open_cont_id = vf_cont_alloc(&g_cont, pack_blk_key(g_hit_x, g_hit_y, g_hit_z),
                                                    g_hit_x, g_hit_y, g_hit_z, hct,
                                                    get_block_cont_slot_count(hid), VF_CELL_META(hcell) & 7u);
            }
            if (hct == VF_CONT_CHEST || hct == VF_CONT_ENDER) {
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
            return;
        }
    }

    /* 1. RMB on an existing Trapdoor toggles open/closed without consuming held item */
    if (!g_player_sneaking && world_has_shape_bit(g_hit_x, g_hit_y, g_hit_z)) {
        uint16_t hcell = get_block_world(g_hit_x, g_hit_y, g_hit_z);
        uint16_t hid   = VF_CELL_ID(hcell);
        if (hid < g_block_def_count && g_block_defs[hid].category == VF_CAT_SHAPE &&
            g_block_defs[hid].orient_mode == VF_SHAPE_TRAPDOOR) {
            uint8_t nmeta = (uint8_t)(VF_CELL_META(hcell) ^ 4u);
            set_block_world(g_hit_x, g_hit_y, g_hit_z, VF_CELL_PACK(hid, nmeta));
            return;
        }
    }

    vf_inv_slot_t *act = &g_inv[g_selected];
    int has_held = (act->item_id != VF_ST_AIR && act->item_id < g_block_def_count && act->count > 0);

    /* 1r-shift. 8B Shift+RMB (works even with empty hand!): isolate bus face OR mirror MUX/REG/ALU */
    if (g_player_sneaking) {
        uint16_t rid = vf_rs_find(&g_rs, 0u, g_hit_x, g_hit_y, g_hit_z);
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
                return;
            } else if (rk == VF_RS_KIND_MUX || rk == VF_RS_KIND_REG || rk == VF_RS_KIND_ALU) {
                g_rs.mirror[rid] ^= 1u;
                g_rs.dirty_graph = 1u;
                return;
            }
        }
    }

    /* 1r-card. Holding punch_card on babbage_drum swaps physical card; never places as block */
    if (has_held && g_rs_rt_start > 0u && act->item_id == (uint16_t)(g_rs_rt_start + 25u)) {
        uint16_t rid = vf_rs_find(&g_rs, 0u, g_hit_x, g_hit_y, g_hit_z);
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
        return;
    }

    /* 1r. 8A/8B REDSTONE RMB interactions (works with EMPTY HAND too!) */
    if (!g_player_sneaking) {
        uint16_t rid = vf_rs_find(&g_rs, 0u, g_hit_x, g_hit_y, g_hit_z);
        if (rid != VF_RS_NONE) {
            uint8_t rk = g_rs.kind[rid];
            if (rk == VF_RS_KIND_LEVER) {
                uint8_t nv = g_rs.net_val[rid] ? 0u : 15u;
                g_rs.net_val[rid] = nv;
                g_rs.state[rid]   = nv;
                vf_rs_wake_island(&g_rs, g_rs.island_id[rid]);
                return;
            } else if (rk == VF_RS_KIND_BUTTON) {
                uint16_t hbid = VF_CELL_ID(get_block_world(g_hit_x, g_hit_y, g_hit_z));
                const char *bnm = vf_stone_get_block_name(hbid);
                uint32_t dur = (bnm && strstr(bnm, "oak") != NULL) ? 30u : 20u;
                g_rs.net_val[rid] = 15u;
                g_rs.state[rid]   = 15u;
                vf_rs_wake_island(&g_rs, g_rs.island_id[rid]);
                vf_rs_schedule(&g_rs, rid, g_rs.island_id[rid], 0u, 1u, dur);
                return;
            } else if (rk == VF_RS_KIND_REPEATER) {
                g_rs.param[rid] = (uint8_t)((g_rs.param[rid] & 3u) + 1u);
                g_rs.dirty_graph = 1u;
                return;
            } else if (rk == VF_RS_KIND_COMPARATOR) {
                g_rs.param[rid] ^= 1u;
                g_rs.dirty_graph = 1u;
                return;
            } else if (rk == VF_RS_KIND_DOOR) {
                uint16_t hbid = VF_CELL_ID(get_block_world(g_hit_x, g_hit_y, g_hit_z));
                const char *dnm = vf_stone_get_block_name(hbid);
                if (dnm && strstr(dnm, "iron_door") == NULL) {
                    g_rs.param[rid] ^= 1u;
                    return;
                }
            } else if (rk == VF_RS_KIND_ALU) {
                g_rs.param[rid] = (uint8_t)((g_rs.param[rid] + 1u) & 7u);
                g_rs.dirty_graph = 1u;
                vf_rs_wake_island(&g_rs, g_rs.island_id[rid]);
                return;
            } else if (rk == VF_RS_KIND_DRUM) {
                uint8_t d = g_rs.drum_id[rid];
                if (d < VF_BB_MAX_DRUMS && g_bb_drums.used[d]) {
                    g_open_drum = (int)d;
                    return;
                }
            } else if (rk == VF_RS_KIND_NOTEBLOCK) {
                g_rs.param[rid] = (uint8_t)((g_rs.param[rid] + 1u) % 25u);
                return;
            }
        }
    }

    if (!has_held) return;

    uint16_t place_blk = act->item_id;
    const vf_block_def_t *pdef = &g_block_defs[place_blk];

    /* 1a. 9/20 TOOL_HARVEST RMB utility actions (never place tools as blocks!) */
    if (is_tool_item(place_blk)) {
        uint16_t hcell = get_block_world(g_hit_x, g_hit_y, g_hit_z);
        uint16_t hid   = VF_CELL_ID(hcell);
        const char *hnm = (hid < g_block_def_count) ? vf_stone_get_block_name(hid) : "";
        int spent = 0;
        if (place_blk == g_tool_hoe_id) {
            if (hid == VF_ST_DIRT || (hnm && (strstr(hnm, "grass_block") != NULL || strstr(hnm, "dirt") != NULL))) {
                uint16_t farm = find_blk_by_name("farmland");
                if (farm > 0u) { set_block_world(g_hit_x, g_hit_y, g_hit_z, farm); spent = 1; }
            }
        } else if (place_blk == g_tool_shovel_id) {
            if (hid == VF_ST_DIRT || (hnm && strstr(hnm, "grass_block") != NULL)) {
                uint16_t path = find_blk_by_name("dirt_path");
                if (path == 0u) path = find_blk_by_name("coarse_dirt");
                if (path > 0u) { set_block_world(g_hit_x, g_hit_y, g_hit_z, path); spent = 1; }
            }
        } else if (place_blk == g_tool_axe_id) {
            if (hid < g_block_def_count && g_block_defs[hid].prev_state_id != 0u) {
                set_block_world(g_hit_x, g_hit_y, g_hit_z, g_block_defs[hid].prev_state_id);
                spent = 1;
            }
        } else if (place_blk == g_tool_flint_id) {
            int32_t px = g_hit_x + g_hit_nx, py = g_hit_y + g_hit_ny, pz = g_hit_z + g_hit_nz;
            if (VF_CELL_ID(get_block_world(px, py, pz)) == VF_ST_AIR) {
                uint16_t fire_blk = find_blk_by_name("campfire");
                if (fire_blk == 0u) fire_blk = VF_ST_TORCH;
                set_block_world(px, py, pz, fire_blk);
                spent = 1;
            }
        } else if (place_blk == g_tool_brush_id) {
            if (g_block_harvest[hid] & VF_HARV_BRUSH) {
                uint32_t rh = ((uint32_t)g_hit_x * 73856093u ^ (uint32_t)g_hit_z * 83492791u ^ (uint32_t)g_world_tick);
                static const char *const FINDS[4] = { "coal_ore", "iron_ore", "lapis_ore", "gold_ore" };
                uint16_t fid = find_blk_by_name(FINDS[rh & 3u]);
                if (fid == 0u) fid = VF_ST_COBBLE;
                uint16_t ftex = g_block_defs[fid].tex_faces[0];
                uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, ftex,
                                                (float)g_hit_x + 0.5f, (float)g_hit_y + 1.05f, (float)g_hit_z + 0.5f,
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
        return;
    }

    /* 1b. 7/20 FLUID_BUCKET interactions (milk, empty bucket scoop, water/lava/snow/mob buckets) */
    if (is_bucket_item(place_blk)) {
        /* Milk bucket: drink anywhere (hook for 15/20 POTION status clear) */
        if (place_blk == g_bucket_milk_id) {
            if (!g_creative_mode) { act->item_id = g_bucket_empty_id; act->count = 1u; }
            return;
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
                return;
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
            return;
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
            return;
        }
        /* Lava bucket: STRICTLY no waterlogging (only pours into adjacent non-solid, non-shape cell) */
        if (place_blk == g_bucket_lava_id) {
            if (!is_world_solid_1bit(tx, ty, tz) && !world_has_shape_bit(tx, ty, tz)) {
                set_fluid_world(tx, ty, tz, VF_FLUID_PACK(VF_FLUID_LAVA, 0u, 0u), 0);
                if (!g_creative_mode) { act->item_id = g_bucket_empty_id; act->count = 1u; }
            }
            return;
        }
        /* Powder snow bucket: places powder_snow block */
        if (place_blk == g_bucket_snow_id && g_powder_snow_id > 0u) {
            if (VF_CELL_ID(get_block_world(tx, ty, tz)) == VF_ST_AIR) {
                set_block_world(tx, ty, tz, g_powder_snow_id);
                if (!g_creative_mode) { act->item_id = g_bucket_empty_id; act->count = 1u; }
            }
            return;
        }
        return;
    }

    /* 2. Slab-on-slab merge into full cube */
    if (pdef->category == VF_CAT_SHAPE && pdef->orient_mode == VF_SHAPE_SLAB && pdef->next_state_id != 0u) {
        uint16_t hcell = get_block_world(g_hit_x, g_hit_y, g_hit_z);
        if (VF_CELL_ID(hcell) == place_blk) {
            uint8_t htop = VF_CELL_META(hcell) & 1u;
            if ((g_hit_ny == 1 && !htop) || (g_hit_ny == -1 && htop)) {
                set_block_world(g_hit_x, g_hit_y, g_hit_z, pdef->next_state_id);
                if (!g_creative_mode) {
                    act->count--;
                    if (act->count == 0) act->item_id = VF_ST_AIR;
                }
                return;
            }
        }
    }

    int32_t px = g_hit_x + g_hit_nx, py = g_hit_y + g_hit_ny, pz = g_hit_z + g_hit_nz;
    float p_x = g_phys.tiles[0].px[0], p_y = g_phys.tiles[0].py[0], p_z = g_phys.tiles[0].pz[0];

    /* 3. Compute 4-bit shape metadata for 3/20 SHAPE blocks */
    uint8_t shape_meta = 0u;
    if (pdef->category == VF_CAT_SHAPE) {
        float yr = g_last_yaw * 0.0174532925f;
        float lx = -sinf(yr), lz = cosf(yr);
        uint8_t facing = (fabsf(lz) >= fabsf(lx)) ? ((lz >= 0.0f) ? 0u : 1u) : ((lx >= 0.0f) ? 2u : 3u);
        int top = (g_hit_ny == -1) || (g_hit_ny == 0 && g_hit_fy >= 0.5f);
        uint8_t sk = pdef->orient_mode;
        if (sk == VF_SHAPE_SLAB)          shape_meta = top ? 1u : 0u;
        else if (sk == VF_SHAPE_STAIRS)   shape_meta = (uint8_t)(facing | (top ? 4u : 0u));
        else if (sk == VF_SHAPE_TRAPDOOR) shape_meta = (uint8_t)(facing | (top ? 8u : 0u));

        /* Exact sub-box player AABB overlap test (allows placing carpets/slabs safely near feet) */
        vf_subbox_t boxes[5];
        uint32_t nb = vf_shape_get_boxes(sk, shape_meta, 0u, 0u, 1, boxes);
        for (uint32_t i = 0u; i < nb; ++i) {
            float bx0 = (float)px + (float)boxes[i].x0 * 0.0625f;
            float bx1 = (float)px + (float)boxes[i].x1 * 0.0625f;
            float by0 = (float)py + (float)boxes[i].y0 * 0.0625f;
            float by1 = (float)py + (float)boxes[i].y1 * 0.0625f;
            float bz0 = (float)pz + (float)boxes[i].z0 * 0.0625f;
            float bz1 = (float)pz + (float)boxes[i].z1 * 0.0625f;
            if (bx1 > p_x - 0.28f && bx0 < p_x + 0.28f &&
                by1 > p_y + 0.05f && by0 < p_y + 1.78f &&
                bz1 > p_z - 0.28f && bz0 < p_z + 0.28f) {
                return;
            }
        }
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, shape_meta));
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) act->item_id = VF_ST_AIR;
        }
        return;
    }

    /* 3b. 5/20 FLORA placement (non-solid flora skips player AABB block) */
    if (pdef->category == VF_CAT_FLORA && (pdef->flags & VF_BLK_F_CUSTOM_MODEL)) {
        uint8_t fmeta = 0u;
        if (place_blk == g_flora_vine_id) {
            if (g_hit_nz ==  1)      fmeta = 1u; /* attached to -Z wall */
            else if (g_hit_nz == -1) fmeta = 2u; /* attached to +Z wall */
            else if (g_hit_nx ==  1) fmeta = 4u; /* attached to -X wall */
            else if (g_hit_nx == -1) fmeta = 8u; /* attached to +X wall */
            else                     fmeta = 1u;
        }
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, fmeta));
        if (place_blk == g_flora_tallgrass_id && VF_CELL_ID(get_block_world(px, py + 1, pz)) == VF_ST_AIR) {
            set_block_world(px, py + 1, pz, VF_CELL_PACK(place_blk, 1u));
        }
        if (place_blk == g_flora_oak_sap_id || place_blk == g_flora_birch_sap_id || place_blk == g_flora_spruce_sap_id) {
            uint32_t sh = ((uint32_t)px * 73856093u) ^ ((uint32_t)py * 19349663u) ^ ((uint32_t)pz * 83492791u) ^ (uint32_t)g_world_tick;
            uint64_t delay = 1800ULL + (uint64_t)(sh % 2400u); /* 30..70s staggered organic growth */
            vf_sapling_heap_push(&g_sapling_heap, g_world_tick + delay, px, py, pz, place_blk);
        }
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) act->item_id = VF_ST_AIR;
        }
        return;
    }

    /* 3c. 6/20 LIGHT custom-model placement (torches wall/floor, lanterns hanging/floor, 1..4 candles, campfires) */
    if (pdef->category == VF_CAT_LIGHT && (pdef->flags & VF_BLK_F_CUSTOM_MODEL)) {
        uint8_t sk = pdef->orient_mode;
        if (sk == VF_SHAPE_CANDLE && place_blk == g_light_candle_id) {
            uint16_t hcell = get_block_world(g_hit_x, g_hit_y, g_hit_z);
            if (VF_CELL_ID(hcell) == g_light_candle_id) {
                uint8_t cur_m = VF_CELL_META(hcell) & 3u;
                if (cur_m < 3u) {
                    set_block_world(g_hit_x, g_hit_y, g_hit_z, VF_CELL_PACK(g_light_candle_id, (uint8_t)(cur_m + 1u)));
                    if (!g_creative_mode) {
                        act->count--;
                        if (act->count == 0) act->item_id = VF_ST_AIR;
                    }
                    return;
                }
            }
        }
        uint8_t lmeta = 0u;
        if (sk == VF_SHAPE_TORCH) {
            if (g_hit_ny == -1) return; /* Torches cannot hang from ceiling */
            if (g_hit_nz ==  1)      lmeta = 1u; /* mounted on -Z wall */
            else if (g_hit_nz == -1) lmeta = 2u; /* mounted on +Z wall */
            else if (g_hit_nx ==  1) lmeta = 3u; /* mounted on -X wall */
            else if (g_hit_nx == -1) lmeta = 4u; /* mounted on +X wall */
            else                     lmeta = 0u; /* floor */
        } else if (sk == VF_SHAPE_LANTERN) {
            lmeta = (g_hit_ny == -1) ? 1u : 0u; /* hanging from ceiling or standing on floor */
        }
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, lmeta));
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) act->item_id = VF_ST_AIR;
        }
        return;
    }

    /* 3d. 8A/8B REDSTONE directional placement (facing away from player; non-cube skips player AABB) */
    if (pdef->category == VF_CAT_REDSTONE) {
        float yr = g_last_yaw * 0.0174532925f;
        float lx = -sinf(yr), lz = cosf(yr);
        /* Facing LUT: 0:N(-Z), 1:S(+Z), 2:E(+X), 3:W(-X), 4:U(+Y), 5:D(-Y) */
        uint8_t rfacing = (fabsf(lz) >= fabsf(lx)) ? ((lz < 0.0f) ? 0u : 1u) : ((lx >= 0.0f) ? 2u : 3u);
        uint8_t rk = rs_kind_for_block(place_blk);
        if (rk == VF_RS_KIND_PISTON || rk == VF_RS_KIND_STICKY_PISTON || rk == VF_RS_KIND_OBSERVER) {
            if (g_last_pitch > 55.0f)       rfacing = 5u;
            else if (g_last_pitch < -55.0f) rfacing = 4u;
        } else if (rk == VF_RS_KIND_TORCH) {
            if (g_hit_ny == -1) return;
            if (g_hit_nz ==  1)      rfacing = 1u;
            else if (g_hit_nz == -1) rfacing = 2u;
            else if (g_hit_nx ==  1) rfacing = 3u;
            else if (g_hit_nx == -1) rfacing = 4u;
            else                     rfacing = 0u;
        }
        int is_cube = (pdef->flags & VF_BLK_F_SOLID) != 0u;
        if (is_cube) {
            if (px >= (int32_t)floorf(p_x - 0.28f) && px <= (int32_t)floorf(p_x + 0.28f) &&
                py >= (int32_t)floorf(p_y)         && py <= (int32_t)floorf(p_y + 1.78f) &&
                pz >= (int32_t)floorf(p_z - 0.28f) && pz <= (int32_t)floorf(p_z + 0.28f)) {
                return;
            }
        }
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, rfacing));
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) act->item_id = VF_ST_AIR;
        }
        return;
    }

    /* Full-cube player AABB overlap check */
    if (px >= (int32_t)floorf(p_x - 0.28f) && px <= (int32_t)floorf(p_x + 0.28f) &&
        py >= (int32_t)floorf(p_y)         && py <= (int32_t)floorf(p_y + 1.78f) &&
        pz >= (int32_t)floorf(p_z - 0.28f) && pz <= (int32_t)floorf(p_z + 0.28f)) {
        return;
    }
    if (pdef->orient_mode == VF_ORIENT_AXIS) {
        uint16_t base = pdef->base_block_id ? pdef->base_block_id : place_blk;
        uint16_t off = (g_hit_nx != 0) ? 1u : ((g_hit_nz != 0) ? 2u : 0u);
        if ((uint32_t)base + off < g_block_def_count) place_blk = (uint16_t)(base + off);
        pdef = &g_block_defs[place_blk];
    }
    if (pdef->flags & VF_BLK_F_FLUID) {
        uint32_t fty = (place_blk == g_lava_blk_id) ? VF_FLUID_LAVA : VF_FLUID_WATER;
        set_fluid_world(px, py, pz, VF_FLUID_PACK(fty, 0u, 0u), 0);
        return;
    }
    if (place_blk != 0u && place_blk == g_flora_farmland_id) {
        uint8_t moist = is_farmland_hydrated(px, py, pz) ? 1u : 0u;
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, moist));
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) act->item_id = VF_ST_AIR;
        }
        return;
    }
    /* 4/20 CONTAINER placement (facing + slab allocation + double chest pairing + shulker unpack) */
    if (pdef->category == VF_CAT_CONTAINER) {
        uint8_t ctype = get_block_cont_type(place_blk);
        uint8_t scnt  = get_block_cont_slot_count(place_blk);
        float yr = g_last_yaw * 0.0174532925f;
        float lx = -sinf(yr), lz = cosf(yr);
        /* Facing towards player (opposite of look vector) */
        uint8_t facing = (fabsf(lz) >= fabsf(lx)) ? ((lz >= 0.0f) ? 1u : 0u) : ((lx >= 0.0f) ? 3u : 2u);
        if (ctype == VF_CONT_BARREL || ctype == VF_CONT_DISPENSER || ctype == VF_CONT_SHULKER) {
            if (g_last_pitch > 55.0f)       facing = 4u; /* +Y */
            else if (g_last_pitch < -55.0f) facing = 5u; /* -Y */
        } else if (ctype == VF_CONT_HOPPER) {
            /* Hopper points into clicked face: 0:down, 1:+Z, 2:-Z, 3:+X, 4:-X */
            if (g_hit_ny != 0)      facing = 0u;
            else if (g_hit_nz == -1) facing = 1u;
            else if (g_hit_nz ==  1) facing = 2u;
            else if (g_hit_nx == -1) facing = 3u;
            else if (g_hit_nx ==  1) facing = 4u;
            else                     facing = 0u;
        }
        uint16_t cid = VF_CONT_NONE;
        if (scnt > 0u) {
            cid = vf_cont_alloc(&g_cont, pack_blk_key(px, py, pz), px, py, pz, ctype, scnt, facing);
            if (cid < VF_CONT_MAX) {
                /* Unpack Shulker Bag contents into placed Shulker Box */
                if (ctype == VF_CONT_SHULKER && act->flags != 0u && g_cont.shulker_bags[act->flags].used) {
                    vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
                    if (sl) {
                        memcpy(sl, g_cont.shulker_bags[act->flags].slots, 27u * sizeof(vf_inv_slot_t));
                        vf_cont_rebuild_masks(&g_cont, cid);
                    }
                    if (!g_creative_mode) {
                        vf_shulker_bag_free(&g_cont, act->flags);
                        act->flags = 0u;
                    }
                }
                /* Double Chest pairing (only if neighbor is same-facing unpaired chest) */
                if (ctype == VF_CONT_CHEST && !g_player_sneaking) {
                    int32_t sx1 = (facing < 2u) ? 1 : 0, sz1 = (facing < 2u) ? 0 : 1;
                    int32_t offs[2][2] = { {sx1, sz1}, {-sx1, -sz1} };
                    for (int k = 0; k < 2; ++k) {
                        int32_t nx = px + offs[k][0], nz = pz + offs[k][1];
                        uint16_t nid = vf_cont_hash_find(&g_cont, pack_blk_key(nx, py, nz));
                        if (nid < VF_CONT_MAX && g_cont.hdrs[nid].type == VF_CONT_CHEST &&
                            g_cont.hdrs[nid].partner_id == VF_CONT_NONE &&
                            (g_cont.hdrs[nid].flags & 3u) == (facing & 3u)) {
                            g_cont.hdrs[cid].partner_id = nid;
                            g_cont.hdrs[nid].partner_id = cid;
                            int32_t ns = find_slot(nx >> 4, py >> 4, nz >> 4);
                            if (ns >= 0) g_secs[ns].dirty_mesh = 1;
                            break;
                        }
                    }
                }
                if (ctype == VF_CONT_HOPPER) vf_cont_wake(&g_cont, cid);
                cont_wake_nearby_hoppers(px, py, pz);
            }
        }
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, facing));
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) { act->item_id = VF_ST_AIR; act->flags = 0u; }
        }
        return;
    }
    if ((pdef->flags & VF_BLK_F_GRAVITY) && !is_world_solid_1bit(px, py - 1, pz)) {
        uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, pdef->tex_faces[0],
                         (float)px + 0.5f, (float)py, (float)pz + 0.5f,
                         0.0f, -0.2f, 0.0f,
                         0.48f, 0.96f, 20.0f, 0.05f, 0.9f, 50.0f, -1.0f,
                         VF_PHYS_FLAG_GRAVITY | VF_PHYS_FLAG_BAKE_ON_REST);
        if (bid != UINT32_MAX) g_phys.tiles[bid >> 3u].item_id[bid & 7u] = place_blk;
    } else {
        set_block_world(px, py, pz, place_blk);
    }
    if (!g_creative_mode) {
        act->count--;
        if (act->count == 0) act->item_id = VF_ST_AIR;
    }
}

