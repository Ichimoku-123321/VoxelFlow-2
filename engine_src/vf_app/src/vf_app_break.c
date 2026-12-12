#include "vf_app_internal.h"

void vf_stone_mine_hold(int lmb_down, float dt) {
    static int     mining_active = 0;
    static int32_t m_x = 0, m_y = 0, m_z = 0;
    static float   m_prog = 0.0f;
    static float   m_cd   = 0.0f;

    if (g_seated_helm_nid != VF_RS_NONE) {
        g_helm_lmb = (uint8_t)(lmb_down != 0);
        g_mine_prog_ui = 0.0f;
        return;
    }
    g_helm_lmb = 0u;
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

    uint16_t blk = VF_CELL_ID(get_block_body(g_hit_body_id, g_hit_x, g_hit_y, g_hit_z));
    if (blk == VF_ST_AIR || blk >= g_block_def_count) { g_mine_prog_ui = 0.0f; return; }
    const vf_block_def_t *def = &g_block_defs[blk];
    int is_fly = (g_phys.tiles[0].flags[0] & VF_BODY_FLAG_FLY) != 0;
    if (g_creative_mode || is_fly) {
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
    uint16_t bid = (g_hit_body_id < VF_BODY_MAX && (g_hit_body_id == 0u || g_bodies.used[g_hit_body_id]))
                   ? g_hit_body_id : 0u;
    uint16_t blk = VF_CELL_ID(get_block_body(bid, g_hit_x, g_hit_y, g_hit_z));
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
        uint16_t cid = vf_cont_find_body(&g_cont, bid, g_hit_x, g_hit_y, g_hit_z);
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
    uint16_t bid = (g_hit_body_id < VF_BODY_MAX && (g_hit_body_id == 0u || g_bodies.used[g_hit_body_id]))
                   ? g_hit_body_id : 0u;
    uint16_t raw_cell = get_block_body(bid, g_hit_x, g_hit_y, g_hit_z);
    uint16_t blk = VF_CELL_ID(raw_cell);
    if (blk == VF_ST_AIR) return;
    if (bid > 0u && rs_kind_for_block(blk) == VF_RS_KIND_ANCHOR && g_bodies.block_count[bid] > 1u) {
        return; /* Protect ship anchor while hull blocks still exist */
    }

    /* World-space drop center (transformed by body pose when breaking on body_id > 0) */
    float drop_x = (float)g_hit_x + 0.5f;
    float drop_y = (float)g_hit_y + 0.35f;
    float drop_z = (float)g_hit_z + 0.5f;
    if (bid > 0u) {
        float loc[3] = { (float)g_hit_x + 0.5f, (float)g_hit_y + 0.5f, (float)g_hit_z + 0.5f };
        float rot[3];
        vf_quat_rot_vec3(rot, g_bodies.quat[bid], loc);
        drop_x = g_bodies.pos[bid][0] + rot[0];
        drop_y = g_bodies.pos[bid][1] + rot[1];
        drop_z = g_bodies.pos[bid][2] + rot[2];
    }

    if (blk != 0u && blk == g_flora_tallgrass_id) {
        int32_t py_other = (VF_CELL_META(raw_cell) & 1u) ? (g_hit_y - 1) : (g_hit_y + 1);
        if (VF_CELL_ID(get_block_body(bid, g_hit_x, py_other, g_hit_z)) == g_flora_tallgrass_id) {
            set_block_body(bid, g_hit_x, py_other, g_hit_z, VF_ST_AIR);
        }
    }
    uint8_t drop_shulker_bag = 0u;

    /* Clean up container pool entry before clearing voxel (world 0 and body_id > 0) */
    uint16_t cid = vf_cont_find_body(&g_cont, bid, g_hit_x, g_hit_y, g_hit_z);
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
            for (uint32_t i = 0u; i < c->slot_count; ++i) {
                if (sl[i].item_id == 0u || sl[i].count == 0u) continue;
                uint16_t dtex = g_block_defs[sl[i].item_id].tex_faces[0];
                uint32_t hh = ((uint32_t)g_hit_x * 73856093u ^ (uint32_t)i * 2654435761u ^ (uint32_t)g_world_tick);
                float sx = ((float)(hh & 255u) / 255.0f - 0.5f) * 3.0f;
                float sz = ((float)((hh >> 8) & 255u) / 255.0f - 0.5f) * 3.0f;
                uint32_t ib = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, dtex,
                                               drop_x, drop_y, drop_z,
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
            int32_t ps = find_slot_body(bid, pwx >> 4, pwy >> 4, pwz >> 4);
            if (ps >= 0) g_secs[ps].dirty_mesh = 1;
        }
        if (bid == 0u) cont_wake_nearby_hoppers(g_hit_x, g_hit_y, g_hit_z);
    }

    if (bid == 0u) chest_cancel_anim_at(g_hit_x, g_hit_y, g_hit_z);
    set_block_body(bid, g_hit_x, g_hit_y, g_hit_z, VF_ST_AIR);
    if (bid > 0u) {
        vf_body_recompute_bounds_mass(bid);
        if (g_bodies.block_count[bid] == 0u) {
            g_bodies.used[bid] = 0u;
            g_bodies.flags[bid] = 0u;
        }
    }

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
            uint32_t h = ((uint32_t)g_hit_x * 73856093u ^ (uint32_t)g_hit_y * 19349663u ^
                          (uint32_t)g_hit_z * 83492791u) ^ ((uint32_t)g_world_tick * 2654435761u);
            float rx = ((float)((h & 255u)) / 255.0f - 0.5f) * 2.2f;
            float rz = ((float)(((h >> 8) & 255u)) / 255.0f - 0.5f) * 2.2f;
            uint32_t pbid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex,
                                             drop_x, drop_y, drop_z,
                                             rx, 3.4f, rz,
                                             0.20f, 0.40f, 5.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
            if (pbid != UINT32_MAX) {
                g_phys.tiles[pbid >> 3u].item_id[pbid & 7u] = drop_id;
                g_phys.tiles[pbid >> 3u].item_count[pbid & 7u] = is_shulker_block(drop_id) ? drop_shulker_bag : 1u;
                g_phys.tiles[pbid >> 3u].rest_timer[pbid & 7u] = 0.20f;
            }
        }
    }
}
