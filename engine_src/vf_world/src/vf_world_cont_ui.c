#include "vf_world_internal.h"

/* Crafting Table 3x3 basic recipes (evaluated on temp_slots[0..8] -> temp_slots[9]) */
static void cont_eval_crafting(void) {
    vf_inv_slot_t *g = g_cont.temp_slots;
    g[9] = (vf_inv_slot_t){ 0, 0, 0 };
    int non_empty = 0;
    uint16_t first_id = 0u;
    int all_same = 1;
    for (int i = 0; i < 9; ++i) {
        if (g[i].item_id != 0u && g[i].count > 0u) {
            if (first_id == 0u) first_id = g[i].item_id;
            else if (g[i].item_id != first_id) all_same = 0;
            non_empty++;
        }
    }
    if (non_empty == 0 || !all_same) return;
    const char *nm = vf_stone_get_block_name(first_id);
    if (!nm) return;

    /* 1 Log -> 4 Planks */
    if (non_empty == 1 && strstr(nm, "log") != NULL) {
        uint16_t pl = find_blk_by_name(strstr(nm, "spruce") ? "spruce_planks" : "oak_planks");
        if (pl) { g[9] = (vf_inv_slot_t){ pl, 4u, 0u }; return; }
    }
    /* 4 Planks (2x2) -> Crafting Table; 4 Stone (2x2) -> 4 Stone Bricks */
    if (non_empty == 4) {
        int is2x2 = 0;
        for (int r = 0; r < 2; ++r) for (int c = 0; c < 2; ++c) {
            if (g[r*3+c].count && g[r*3+c+1].count && g[(r+1)*3+c].count && g[(r+1)*3+c+1].count) is2x2 = 1;
        }
        if (is2x2) {
            if (strstr(nm, "planks") != NULL) { g[9] = (vf_inv_slot_t){ find_blk_by_name("crafting_table"), 1u, 0u }; return; }
            if (first_id == VF_ST_STONE)      { g[9] = (vf_inv_slot_t){ find_blk_by_name("stone_bricks"), 4u, 0u }; return; }
        }
    }
    /* 3 in a horizontal row -> 6 Slabs */
    if (non_empty == 3) {
        int row3 = (g[0].count && g[1].count && g[2].count) ||
                   (g[3].count && g[4].count && g[5].count) ||
                   (g[6].count && g[7].count && g[8].count);
        if (row3) {
            uint16_t sl = 0u;
            if (strcmp(nm, "oak_planks") == 0)   sl = find_blk_by_name("oak_slab");
            else if (strcmp(nm, "spruce_planks") == 0) sl = find_blk_by_name("spruce_slab");
            else if (first_id == VF_ST_STONE)    sl = find_blk_by_name("stone_slab");
            else if (first_id == VF_ST_COBBLE)   sl = find_blk_by_name("cobblestone_slab");
            else if (strcmp(nm, "stone_bricks") == 0) sl = find_blk_by_name("stone_brick_slab");
            else if (strcmp(nm, "bricks") == 0)  sl = find_blk_by_name("brick_slab");
            if (sl) { g[9] = (vf_inv_slot_t){ sl, 6u, 0u }; return; }
        }
    }
    /* 6 in stair shape -> 4 Stairs; 6 planks in 2x3 -> 2 Trapdoors */
    if (non_empty == 6) {
        int stair_l = (g[0].count && g[3].count && g[4].count && g[6].count && g[7].count && g[8].count) ||
                      (g[2].count && g[4].count && g[5].count && g[6].count && g[7].count && g[8].count);
        if (stair_l) {
            uint16_t st = 0u;
            if (strcmp(nm, "oak_planks") == 0)   st = find_blk_by_name("oak_stairs");
            else if (strcmp(nm, "spruce_planks") == 0) st = find_blk_by_name("spruce_stairs");
            else if (first_id == VF_ST_STONE)    st = find_blk_by_name("stone_stairs");
            else if (first_id == VF_ST_COBBLE)   st = find_blk_by_name("cobblestone_stairs");
            else if (strcmp(nm, "stone_bricks") == 0) st = find_blk_by_name("stone_brick_stairs");
            else if (strcmp(nm, "bricks") == 0)  st = find_blk_by_name("brick_stairs");
            if (st) { g[9] = (vf_inv_slot_t){ st, 4u, 0u }; return; }
        }
        int rect2x3 = (g[0].count && g[1].count && g[2].count && g[3].count && g[4].count && g[5].count) ||
                      (g[3].count && g[4].count && g[5].count && g[6].count && g[7].count && g[8].count);
        if (rect2x3 && strstr(nm, "planks") != NULL) {
            uint16_t td = find_blk_by_name(strstr(nm, "spruce") ? "spruce_trapdoor" : "oak_trapdoor");
            if (td) { g[9] = (vf_inv_slot_t){ td, 2u, 0u }; return; }
        }
    }
    /* 8 ring (center empty) -> Chest (planks) or Furnace (cobble) */
    if (non_empty == 8 && g[4].count == 0u) {
        if (strstr(nm, "planks") != NULL) { g[9] = (vf_inv_slot_t){ find_blk_by_name("chest"), 1u, 0u }; return; }
        if (first_id == VF_ST_COBBLE)     { g[9] = (vf_inv_slot_t){ find_blk_by_name("furnace"), 1u, 0u }; return; }
    }
}

static void cont_eval_stonecutter(uint16_t in_id, uint16_t out[8], uint8_t *out_cnt) {
    *out_cnt = 0u;
    if (in_id == 0u || in_id >= g_block_def_count) return;
    const char *nm = vf_stone_get_block_name(in_id);
    if (!nm) return;
    uint16_t cands[6] = {0};
    int nc = 0;
    if (in_id == VF_ST_STONE) {
        cands[nc++] = find_blk_by_name("stone_slab");
        cands[nc++] = find_blk_by_name("stone_stairs");
        cands[nc++] = find_blk_by_name("stone_bricks");
        cands[nc++] = find_blk_by_name("stone_brick_slab");
        cands[nc++] = find_blk_by_name("stone_brick_stairs");
        cands[nc++] = find_blk_by_name("stone_brick_wall");
    } else if (in_id == VF_ST_COBBLE) {
        cands[nc++] = find_blk_by_name("cobblestone_slab");
        cands[nc++] = find_blk_by_name("cobblestone_stairs");
        cands[nc++] = find_blk_by_name("cobblestone_wall");
    } else if (strcmp(nm, "stone_bricks") == 0) {
        cands[nc++] = find_blk_by_name("stone_brick_slab");
        cands[nc++] = find_blk_by_name("stone_brick_stairs");
        cands[nc++] = find_blk_by_name("stone_brick_wall");
    } else if (strcmp(nm, "bricks") == 0) {
        cands[nc++] = find_blk_by_name("brick_slab");
        cands[nc++] = find_blk_by_name("brick_stairs");
    } else if (strcmp(nm, "oak_planks") == 0) {
        cands[nc++] = find_blk_by_name("oak_slab");
        cands[nc++] = find_blk_by_name("oak_stairs");
        cands[nc++] = find_blk_by_name("oak_fence");
    } else if (strcmp(nm, "spruce_planks") == 0) {
        cands[nc++] = find_blk_by_name("spruce_slab");
        cands[nc++] = find_blk_by_name("spruce_stairs");
        cands[nc++] = find_blk_by_name("spruce_fence");
    }
    for (int i = 0; i < nc && *out_cnt < 8u; ++i) {
        if (cands[i] != 0u) out[(*out_cnt)++] = cands[i];
    }
}

int vf_stone_has_open_container(void) {
    return (g_cont.open_active || g_open_drum >= 0) ? 1 : 0;
}

void vf_stone_close_container(void) {
    g_open_drum = -1;
    if (!g_cont.open_active) return;
    /* Return leftover stateless station slots (Crafting, Stonecutter, Smithing, Beacon) to player inv or drop */
    if (g_cont.open_type == VF_CONT_CRAFTING || g_cont.open_type == VF_CONT_STONECUTTER ||
        g_cont.open_type == VF_CONT_SMITHING || g_cont.open_type == VF_CONT_BEACON) {
        int lim = (g_cont.open_type == VF_CONT_CRAFTING) ? 9
                : ((g_cont.open_type == VF_CONT_SMITHING) ? 3 : 1);
        for (int i = 0; i < lim; ++i) {
            vf_inv_slot_t *s = &g_cont.temp_slots[i];
            if (s->item_id != 0u && s->count > 0u) {
                if (is_shulker_block(s->item_id) || s->flags != 0u) {
                    int placed = 0;
                    for (int k = 0; k < 36; ++k) {
                        if (g_inv[k].count == 0u) { g_inv[k] = *s; placed = 1; break; }
                    }
                    if (!placed) {
                        uint16_t tex = g_block_defs[s->item_id].tex_faces[0];
                        if (g_vf_hooks.spawn_dropped_item) {
                            float pp[3] = { 0.0f, 2.0f, 0.0f };
                            if (g_vf_hooks.get_player_pos) g_vf_hooks.get_player_pos(pp);
                            g_vf_hooks.spawn_dropped_item(s->item_id, tex, 1u, 1u, s->flags,
                                                          pp[0], pp[1] + 1.0f, pp[2],
                                                          0.0f, 2.0f, 0.0f,
                                                          0.20f, 0.40f, 5.0f, 0.35f, 0.7f, 0.40f, VF_DROP_F_GRAVITY);
                        }
                    }
                } else {
                    inv_add_item(s->item_id, s->count);
                }
                *s = (vf_inv_slot_t){ 0, 0, 0 };
            }
        }
        g_cont.temp_slots[9] = (vf_inv_slot_t){ 0, 0, 0 };
    }
    for (uint32_t i = 0u; i < VF_CHEST_ANIM_MAX; ++i) {
        if (g_chest_anims[i].active) g_chest_anims[i].target = 0.0f;
    }
    g_cont.open_active  = 0;
    g_cont.open_cont_id = VF_CONT_NONE;
    g_dirty_disk = 1;
}

void vf_stone_get_open_cont_info(vf_open_cont_info_t *out_info, vf_inv_slot_t *out_slots, int max_slots) {
    if (!out_info) return;
    memset(out_info, 0, sizeof(*out_info));
    if (!g_cont.open_active) return;
    out_info->active = 1;
    out_info->type   = g_cont.open_type;
    static const char *const TITLES[15] = {
        "", "СУНДУК", "ЭНДЕР-СУНДУК", "БОЧКА", "ШАЛКЕР-БОКС",
        "ВЕРСТАК", "ПЕЧЬ", "ПЛАВИЛЬНЯ", "КОПТИЛЬНЯ", "КАМНЕРЕЗ",
        "СТОЛ КУЗНЕЦА", "ЗЕЛЬЕВАРКА", "МАЯК", "ВОРОНКА", "РАЗДАТЧИК"
    };
    const char *ttl = (g_cont.open_type < 15u) ? TITLES[g_cont.open_type] : "КОНТЕЙНЕР";

    if (g_cont.open_type == VF_CONT_ENDER) {
        out_info->slot_count = 27u;
        snprintf(out_info->title, sizeof(out_info->title), "%s", ttl);
        if (out_slots) {
            int n = (max_slots < 27) ? max_slots : 27;
            memcpy(out_slots, g_cont.ender_inv, (size_t)n * sizeof(vf_inv_slot_t));
        }
        return;
    }
    if (g_cont.open_type == VF_CONT_CRAFTING) {
        cont_eval_crafting();
        out_info->slot_count = 10u;
        snprintf(out_info->title, sizeof(out_info->title), "%s", ttl);
        if (out_slots) {
            int n = (max_slots < 10) ? max_slots : 10;
            memcpy(out_slots, g_cont.temp_slots, (size_t)n * sizeof(vf_inv_slot_t));
        }
        return;
    }
    if (g_cont.open_type == VF_CONT_STONECUTTER) {
        out_info->slot_count = 1u;
        snprintf(out_info->title, sizeof(out_info->title), "%s", ttl);
        cont_eval_stonecutter(g_cont.temp_slots[0].item_id, out_info->cut_outputs, &out_info->cut_count);
        if (out_slots && max_slots >= 1) out_slots[0] = g_cont.temp_slots[0];
        return;
    }
    if (g_cont.open_type == VF_CONT_SMITHING || g_cont.open_type == VF_CONT_BEACON) {
        uint8_t sc = (g_cont.open_type == VF_CONT_SMITHING) ? 3u : 1u;
        out_info->slot_count = sc;
        snprintf(out_info->title, sizeof(out_info->title), "%s", ttl);
        if (out_slots) {
            int n = (max_slots < (int)sc) ? max_slots : (int)sc;
            memcpy(out_slots, g_cont.temp_slots, (size_t)n * sizeof(vf_inv_slot_t));
        }
        return;
    }

    uint16_t cid = g_cont.open_cont_id;
    if (cid >= VF_CONT_MAX || !(g_cont.hdrs[cid].flags & VF_CONT_F_USED)) {
        g_cont.open_active = 0;
        out_info->active = 0;
        return;
    }
    const vf_container_t *c = &g_cont.hdrs[cid];
    vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
    uint16_t pid = c->partner_id;
    if (c->type == VF_CONT_CHEST && pid != VF_CONT_NONE && pid < VF_CONT_MAX && (g_cont.hdrs[pid].flags & VF_CONT_F_USED)) {
        out_info->slot_count = 54u;
        snprintf(out_info->title, sizeof(out_info->title), "ДВОЙНОЙ СУНДУК");
        vf_inv_slot_t *psl = vf_cont_slots_ptr(&g_cont, pid);
        if (out_slots && sl && psl) {
            int n1 = (max_slots < 27) ? max_slots : 27;
            memcpy(out_slots, sl, (size_t)n1 * sizeof(vf_inv_slot_t));
            if (max_slots > 27) {
                int n2 = (max_slots - 27 < 27) ? (max_slots - 27) : 27;
                memcpy(out_slots + 27, psl, (size_t)n2 * sizeof(vf_inv_slot_t));
            }
        }
    } else {
        out_info->slot_count = c->slot_count;
        snprintf(out_info->title, sizeof(out_info->title), "%s", ttl);
        if (c->type == VF_CONT_FURNACE || c->type == VF_CONT_BLAST || c->type == VF_CONT_SMOKER) {
            out_info->furn_burn     = c->u.furn.burn;
            out_info->furn_burn_max = c->u.furn.burn_max ? c->u.furn.burn_max : 1u;
            out_info->furn_cook     = c->u.furn.cook;
            out_info->furn_cook_max = (c->type == VF_CONT_FURNACE) ? 160u : 80u;
        }
        if (out_slots && sl) {
            int n = (max_slots < (int)c->slot_count) ? max_slots : (int)c->slot_count;
            memcpy(out_slots, sl, (size_t)n * sizeof(vf_inv_slot_t));
        }
    }
}

static vf_inv_slot_t *cont_resolve_open_slot(int idx, uint16_t *out_mut_cid) {
    if (out_mut_cid) *out_mut_cid = VF_CONT_NONE;
    if (!g_cont.open_active || idx < 0) return NULL;
    if (g_cont.open_type == VF_CONT_ENDER) return (idx < 27) ? &g_cont.ender_inv[idx] : NULL;
    if (g_cont.open_type == VF_CONT_CRAFTING) return (idx < 10) ? &g_cont.temp_slots[idx] : NULL;
    if (g_cont.open_type == VF_CONT_STONECUTTER) return (idx == 0) ? &g_cont.temp_slots[0] : NULL;
    if (g_cont.open_type == VF_CONT_SMITHING) return (idx < 3) ? &g_cont.temp_slots[idx] : NULL;
    if (g_cont.open_type == VF_CONT_BEACON) return (idx == 0) ? &g_cont.temp_slots[0] : NULL;
    uint16_t cid = g_cont.open_cont_id;
    if (cid >= VF_CONT_MAX || !(g_cont.hdrs[cid].flags & VF_CONT_F_USED)) return NULL;
    if (idx < (int)g_cont.hdrs[cid].slot_count) {
        if (out_mut_cid) *out_mut_cid = cid;
        vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
        return sl ? &sl[idx] : NULL;
    }
    uint16_t pid = g_cont.hdrs[cid].partner_id;
    if (g_cont.hdrs[cid].type == VF_CONT_CHEST && pid != VF_CONT_NONE && idx >= 27 && idx < 54) {
        if (out_mut_cid) *out_mut_cid = pid;
        vf_inv_slot_t *psl = vf_cont_slots_ptr(&g_cont, pid);
        return psl ? &psl[idx - 27] : NULL;
    }
    return NULL;
}

void vf_stone_cont_click(int cont_slot_idx, int right_click, int shift_down) {
    if (!g_cont.open_active) return;

    /* Special case: Crafting Table output slot 9 */
    if (g_cont.open_type == VF_CONT_CRAFTING && cont_slot_idx == 9) {
        cont_eval_crafting();
        vf_inv_slot_t out = g_cont.temp_slots[9];
        if (out.item_id == 0u || out.count == 0u) return;
        int loops = shift_down ? 64 : 1;
        while (loops-- > 0) {
            cont_eval_crafting();
            out = g_cont.temp_slots[9];
            if (out.item_id == 0u || out.count == 0u) break;
            if (shift_down) {
                inv_add_item(out.item_id, out.count);
            } else {
                if (g_inv_cursor.count == 0u) {
                    g_inv_cursor = out;
                } else if (g_inv_cursor.item_id == out.item_id && g_inv_cursor.flags == 0u &&
                           (uint16_t)g_inv_cursor.count + out.count <= 64u) {
                    g_inv_cursor.count = (uint8_t)(g_inv_cursor.count + out.count);
                } else {
                    break;
                }
            }
            for (int i = 0; i < 9; ++i) {
                if (g_cont.temp_slots[i].count > 0u) {
                    g_cont.temp_slots[i].count--;
                    if (g_cont.temp_slots[i].count == 0u) g_cont.temp_slots[i].item_id = 0u;
                }
            }
        }
        g_dirty_disk = 1;
        return;
    }

    uint16_t mut_cid = VF_CONT_NONE;
    vf_inv_slot_t *s = cont_resolve_open_slot(cont_slot_idx, &mut_cid);
    if (!s) return;

    /* Shift+LMB quick-move from container slot -> player inventory */
    if (shift_down && !right_click && s->item_id != 0u && s->count > 0u) {
        if (is_shulker_block(s->item_id) || s->flags != 0u) {
            for (int i = 0; i < 36; ++i) {
                if (g_inv[i].count == 0u) { g_inv[i] = *s; *s = (vf_inv_slot_t){0,0,0}; break; }
            }
        } else {
            inv_add_item(s->item_id, s->count);
            *s = (vf_inv_slot_t){0,0,0};
        }
        if (mut_cid != VF_CONT_NONE) cont_on_mutated(mut_cid);
        g_dirty_disk = 1;
        return;
    }

    /* Enforce shulker-in-shulker ban on cursor placement */
    if (g_inv_cursor.count > 0u && g_cont.open_type == VF_CONT_SHULKER && is_shulker_block(g_inv_cursor.item_id)) {
        return;
    }
    /* Furnace output slot 2 is take-only */
    int is_furn_out = ((g_cont.open_type == VF_CONT_FURNACE || g_cont.open_type == VF_CONT_BLAST ||
                        g_cont.open_type == VF_CONT_SMOKER) && cont_slot_idx == 2);
    if (is_furn_out && g_inv_cursor.count > 0u) {
        if (s->count > 0u && g_inv_cursor.item_id == s->item_id && g_inv_cursor.flags == 0u &&
            (uint16_t)g_inv_cursor.count + s->count <= 64u) {
            g_inv_cursor.count = (uint8_t)(g_inv_cursor.count + s->count);
            *s = (vf_inv_slot_t){0,0,0};
            if (mut_cid != VF_CONT_NONE) cont_on_mutated(mut_cid);
        }
        return;
    }

    uint8_t cap = (g_inv_cursor.count > 0u && (is_shulker_block(g_inv_cursor.item_id) || g_inv_cursor.flags != 0u)) ? 1u : 64u;
    if (!right_click) {
        if (g_inv_cursor.count == 0u) {
            g_inv_cursor = *s;
            *s = (vf_inv_slot_t){0,0,0};
        } else if (s->count == 0u) {
            *s = g_inv_cursor;
            g_inv_cursor = (vf_inv_slot_t){0,0,0};
        } else if (s->item_id == g_inv_cursor.item_id && s->flags == g_inv_cursor.flags && cap > 1u && s->count < cap) {
            uint8_t space = (uint8_t)(cap - s->count);
            uint8_t mv = (g_inv_cursor.count < space) ? g_inv_cursor.count : space;
            s->count += mv;
            g_inv_cursor.count -= mv;
            if (g_inv_cursor.count == 0u) g_inv_cursor = (vf_inv_slot_t){0,0,0};
        } else {
            vf_inv_slot_t tmp = *s;
            *s = g_inv_cursor;
            g_inv_cursor = tmp;
        }
    } else {
        if (g_inv_cursor.count == 0u && s->count > 0u) {
            uint8_t half = (uint8_t)((s->count + 1u) >> 1u);
            g_inv_cursor.item_id = s->item_id;
            g_inv_cursor.count   = half;
            g_inv_cursor.flags   = s->flags;
            s->count = (uint8_t)(s->count - half);
            if (s->count == 0u) *s = (vf_inv_slot_t){0,0,0};
        } else if (g_inv_cursor.count > 0u) {
            if (s->count == 0u) {
                s->item_id = g_inv_cursor.item_id;
                s->count   = 1u;
                s->flags   = g_inv_cursor.flags;
                g_inv_cursor.count--;
                if (g_inv_cursor.count == 0u) g_inv_cursor = (vf_inv_slot_t){0,0,0};
            } else if (s->item_id == g_inv_cursor.item_id && s->flags == g_inv_cursor.flags && cap > 1u && s->count < cap) {
                s->count++;
                g_inv_cursor.count--;
                if (g_inv_cursor.count == 0u) g_inv_cursor = (vf_inv_slot_t){0,0,0};
            }
        }
    }
    if (mut_cid != VF_CONT_NONE) cont_on_mutated(mut_cid);
    g_dirty_disk = 1;
}

void vf_stone_cont_cut_click(int variant_idx) {
    if (!g_cont.open_active || g_cont.open_type != VF_CONT_STONECUTTER) return;
    vf_inv_slot_t *in = &g_cont.temp_slots[0];
    if (in->item_id == 0u || in->count == 0u) return;
    uint16_t outs[8]; uint8_t oc = 0u;
    cont_eval_stonecutter(in->item_id, outs, &oc);
    if (variant_idx < 0 || variant_idx >= (int)oc) return;
    uint16_t res = outs[variant_idx];
    const vf_block_def_t *rd = &g_block_defs[res];
    uint8_t qty = (rd->category == VF_CAT_SHAPE && rd->orient_mode == VF_SHAPE_SLAB) ? 2u : 1u;
    in->count--;
    if (in->count == 0u) in->item_id = 0u;
    inv_add_item(res, qty);
    g_dirty_disk = 1;
}

void vf_stone_cont_fire_dispenser(void) {
    if (!g_cont.open_active || g_cont.open_type != VF_CONT_DISPENSER) return;
    uint16_t cid = g_cont.open_cont_id;
    if (cid >= VF_CONT_MAX || !(g_cont.hdrs[cid].flags & VF_CONT_F_USED)) return;
    uint32_t m = g_cont.hdrs[cid].non_empty_mask;
    if (!m) return;
    int s = __builtin_ctz(m);
    vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
    if (!sl || sl[s].count == 0u) return;
    uint16_t iid = sl[s].item_id;
    uint8_t  flg = sl[s].flags;
    sl[s].count--;
    if (sl[s].count == 0u) { sl[s].item_id = 0u; sl[s].flags = 0u; }
    cont_on_mutated(cid);

    static const float FD[6][3] = { {0,0,1}, {0,0,-1}, {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0} };
    uint32_t f = g_cont.hdrs[cid].flags & VF_CONT_F_FACING_MASK;
    if (f > 5u) f = 0u;
    float ox = (float)g_cont.wx[cid] + 0.5f + FD[f][0] * 0.72f;
    float oy = (float)g_cont.wy[cid] + 0.5f + FD[f][1] * 0.72f;
    float oz = (float)g_cont.wz[cid] + 0.5f + FD[f][2] * 0.72f;
    uint16_t tex = g_block_defs[iid].tex_faces[0];
    if (g_vf_hooks.spawn_dropped_item) {
        g_vf_hooks.spawn_dropped_item(iid, tex, 1u, 1u, (uint8_t)(is_aux_flagged_item(iid) ? flg : 1u),
                                      ox, oy, oz,
                                      FD[f][0] * 8.5f, FD[f][1] * 8.5f + 1.8f, FD[f][2] * 8.5f,
                                      0.20f, 0.40f, 5.0f, 0.35f, 0.7f, 0.25f, VF_DROP_F_GRAVITY);
    }
}


