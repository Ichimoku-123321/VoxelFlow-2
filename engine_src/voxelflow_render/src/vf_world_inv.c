#include "vf_world_internal.h"

uint8_t inv_try_add_item(uint16_t item_id, uint8_t amount) {
    if (item_id == VF_ST_AIR || amount == 0) return 0u;
    uint8_t max_stk = (item_id < g_block_def_count) ? (uint8_t)(1u << g_block_defs[item_id].max_stack_shift) : 64u;
    if (max_stk == 0u) max_stk = 1u;
    for (int i = 0; i < 36 && amount > 0; ++i) {
        if (g_inv[i].item_id == item_id && g_inv[i].count < max_stk) {
            uint8_t space = (uint8_t)(max_stk - g_inv[i].count);
            uint8_t add = (amount < space) ? amount : space;
            g_inv[i].count += add;
            amount -= add;
        }
    }
    for (int i = 0; i < 36 && amount > 0; ++i) {
        if (g_inv[i].item_id == VF_ST_AIR || g_inv[i].count == 0) {
            uint8_t add = (amount < max_stk) ? amount : max_stk;
            g_inv[i].item_id = item_id;
            g_inv[i].count   = add;
            g_inv[i].flags   = 0u;
            amount -= add;
        }
    }
    return amount;
}

void inv_add_item(uint16_t item_id, uint8_t amount) {
    (void)inv_try_add_item(item_id, amount);
}

void vf_stone_inv_get_all(vf_inv_slot_t out36[36], vf_inv_slot_t *out_cursor) {
    if (out36) memcpy(out36, g_inv, sizeof(g_inv));
    if (out_cursor) *out_cursor = g_inv_cursor;
}


void drop_items_world(uint16_t item_id, uint8_t count) {
    if (item_id == VF_ST_AIR || item_id >= g_block_def_count || count == 0) return;
    float cam[3];
    get_cam_eye(cam);
    float yr = g_last_yaw * 0.0174532925f, pr = g_last_pitch * 0.0174532925f;
    float cp = cosf(pr);
    float dx = -sinf(yr) * cp, dy = -sinf(pr), dz = cosf(yr) * cp;
    uint16_t tex = g_block_defs[item_id].tex_faces[0];
    for (uint8_t k = 0; k < count; ++k) {
        float jx = ((float)((k * 73u) & 31u) / 31.0f - 0.5f) * 0.6f;
        float jz = ((float)((k * 137u) & 31u) / 31.0f - 0.5f) * 0.6f;
        uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex,
                                        cam[0] + dx * 0.7f, cam[1] - 0.2f + dy * 0.7f, cam[2] + dz * 0.7f,
                                        dx * 12.0f + jx, dy * 12.0f + 2.2f, dz * 12.0f + jz,
                                        0.22f, 0.44f, 5.0f, 0.45f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
        if (bid != UINT32_MAX) {
            g_phys.tiles[bid >> 3u].item_id[bid & 7u] = item_id;
            g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.50f;
        }
    }
}

void vf_stone_inv_clear_all(void) {
    for (int i = 0; i < 36; ++i) free_slot_aux(g_inv[i].item_id, g_inv[i].flags);
    free_slot_aux(g_inv_cursor.item_id, g_inv_cursor.flags);
    memset(g_inv, 0, sizeof(g_inv));
    g_inv_cursor = (vf_inv_slot_t){ 0, 0, 0 };
    g_dirty_disk = 1;
}

void vf_stone_inv_clear_cursor(void) {
    free_slot_aux(g_inv_cursor.item_id, g_inv_cursor.flags);
    g_inv_cursor = (vf_inv_slot_t){ 0, 0, 0 };
    g_dirty_disk = 1;
}

void vf_stone_inv_creative_click(uint16_t item_id, int shift_down, int rmb_click) {
    if (item_id == VF_ST_AIR || item_id >= g_block_def_count) return;
    uint8_t ccap = (is_aux_flagged_item(item_id) || is_tool_item(item_id) || is_single_stack_bucket(item_id))
                 ? 1u : (uint8_t)(1u << get_item_stack_shift(item_id));
    if (shift_down) {
        if (ccap > 1u) {
            for (int i = 0; i < 36; ++i) {
                if (g_inv[i].item_id == item_id && g_inv[i].flags == 0u && g_inv[i].count < ccap) {
                    g_inv[i].count = ccap;
                    g_dirty_disk = 1;
                    return;
                }
            }
        }
        for (int i = 0; i < 36; ++i) {
            if (g_inv[i].count == 0u) {
                g_inv[i].item_id = item_id;
                g_inv[i].count   = ccap;
                g_inv[i].flags   = 0u;
                g_dirty_disk = 1;
                return;
            }
        }
        return;
    }
    if (g_inv_cursor.count == 0u) {
        g_inv_cursor.item_id = item_id;
        g_inv_cursor.count   = rmb_click ? 1u : ccap;
        g_inv_cursor.flags   = 0u;
    } else if (g_inv_cursor.item_id == item_id && g_inv_cursor.flags == 0u && ccap > 1u) {
        uint16_t next = (uint16_t)(g_inv_cursor.count + (rmb_click ? 1u : ccap));
        g_inv_cursor.count = (uint8_t)((next > ccap) ? ccap : next);
    } else {
        free_slot_aux(g_inv_cursor.item_id, g_inv_cursor.flags);
        g_inv_cursor = (vf_inv_slot_t){ 0u, 0u, 0u };
    }
    g_dirty_disk = 1;
}

void vf_stone_inv_handle_input(int hovered_slot, int inside_panel,
                               int lmb_down, int rmb_down,
                               int shift_down, int ctrl_down,
                               int q_edge, int key_1to9, float dt)
{
    static int prev_lmb = 0, prev_rmb = 0;
    static int drag_mode = 0; /* 0 = none, 1 = LMB distribute, 2 = RMB paint 1 */
    static uint8_t drag_visited[36];
    static int drag_slots[36];
    static int drag_cnt = 0;
    static vf_inv_slot_t drag_start_cur = {0,0,0};
    static uint8_t drag_orig_cnt[36];
    static float dbl_timer = 1.0f;
    static int dbl_last_slot = -1;

    dbl_timer += dt;
    int lmb_click = (lmb_down && !prev_lmb);
    int rmb_click = (rmb_down && !prev_rmb);
    prev_lmb = lmb_down;
    prev_rmb = rmb_down;

    /* 1. Click outside inventory drops held cursor stack */
    if (!inside_panel && (lmb_click || rmb_click) && g_inv_cursor.count > 0) {
        if (lmb_click) {
            drop_items_world(g_inv_cursor.item_id, g_inv_cursor.count);
            g_inv_cursor = (vf_inv_slot_t){0,0,0};
        } else {
            drop_items_world(g_inv_cursor.item_id, 1);
            g_inv_cursor.count--;
            if (g_inv_cursor.count == 0) g_inv_cursor.item_id = 0;
        }
        g_dirty_disk = 1;
        return;
    }

    /* 2. Keys 1..9 over hovered slot -> swap with hotbar[key_1to9] */
    if (key_1to9 >= 0 && key_1to9 < 9 && hovered_slot >= 0 && hovered_slot < 36 && hovered_slot != key_1to9) {
        vf_inv_slot_t tmp = g_inv[hovered_slot];
        g_inv[hovered_slot] = g_inv[key_1to9];
        g_inv[key_1to9] = tmp;
        g_dirty_disk = 1;
    }

    /* 3. Q / Ctrl+Q over hovered slot -> drop 1 or full stack */
    if (q_edge && hovered_slot >= 0 && hovered_slot < 36 && g_inv[hovered_slot].count > 0) {
        uint8_t n = ctrl_down ? g_inv[hovered_slot].count : 1;
        drop_items_world(g_inv[hovered_slot].item_id, n);
        g_inv[hovered_slot].count -= n;
        if (g_inv[hovered_slot].count == 0) g_inv[hovered_slot].item_id = 0;
        g_dirty_disk = 1;
    }

    /* 4. Shift + LMB -> move 1 stack, or Shift + Double-LMB -> move ALL stacks of same item */
    if (lmb_click && shift_down && hovered_slot >= 0 && hovered_slot < 36) {
        static float    shift_dbl_timer = 1.0f;
        static uint16_t shift_dbl_item  = 0u;
        static int      shift_dbl_half  = -1;
        int src_half = (hovered_slot < 9) ? 0 : 1;
        int dst_start = (src_half == 0) ? 9 : 0;
        int dst_end   = (src_half == 0) ? 36 : 9;
        uint16_t target_id = g_inv[hovered_slot].count > 0 ? g_inv[hovered_slot].item_id : g_inv_cursor.item_id;
        int is_mass = (dbl_timer < 0.35f && shift_dbl_half == src_half && shift_dbl_item != 0u &&
                       (target_id == 0u || target_id == shift_dbl_item));
        (void)shift_dbl_timer;
        if (is_mass) {
            uint16_t move_id = shift_dbl_item;
            int s_start = (src_half == 0) ? 0 : 9;
            int s_end   = (src_half == 0) ? 9 : 36;
            for (int si = s_start; si < s_end; ++si) {
                vf_inv_slot_t *src = &g_inv[si];
                if (src->count == 0 || src->item_id != move_id) continue;
                for (int pass = 0; pass < 2 && src->count > 0; ++pass) {
                    for (int di = dst_start; di < dst_end && src->count > 0; ++di) {
                        vf_inv_slot_t *dst = &g_inv[di];
                        if (pass == 0 && dst->item_id == src->item_id && dst->count < 64) {
                            uint8_t add = (src->count < (uint8_t)(64 - dst->count)) ? src->count : (uint8_t)(64 - dst->count);
                            dst->count += add;
                            src->count -= add;
                        } else if (pass == 1 && dst->count == 0) {
                            *dst = *src;
                            *src = (vf_inv_slot_t){0,0,0};
                        }
                    }
                }
                if (src->count == 0) src->item_id = 0;
            }
            dbl_timer = 1.0f;
            shift_dbl_item = 0u;
            g_dirty_disk = 1;
            return;
        }
        if (g_inv[hovered_slot].count > 0) {
            vf_inv_slot_t *src = &g_inv[hovered_slot];
            uint16_t moved_id = src->item_id;
            for (int pass = 0; pass < 2 && src->count > 0; ++pass) {
                for (int i = dst_start; i < dst_end && src->count > 0; ++i) {
                    vf_inv_slot_t *dst = &g_inv[i];
                    if (pass == 0 && dst->item_id == src->item_id && dst->count < 64) {
                        uint8_t add = (src->count < (uint8_t)(64 - dst->count)) ? src->count : (uint8_t)(64 - dst->count);
                        dst->count += add;
                        src->count -= add;
                    } else if (pass == 1 && dst->count == 0) {
                        *dst = *src;
                        *src = (vf_inv_slot_t){0,0,0};
                    }
                }
            }
            if (src->count == 0) src->item_id = 0;
            dbl_timer = 0.0f;
            shift_dbl_item = moved_id;
            shift_dbl_half = src_half;
            g_dirty_disk = 1;
            return;
        }
    }

    /* 5. Double-click LMB -> gather matching items into cursor up to 64 */
    if (lmb_click && hovered_slot >= 0 && hovered_slot < 36) {
        if (dbl_timer < 0.32f && dbl_last_slot == hovered_slot && g_inv_cursor.count > 0 && g_inv_cursor.count < 64) {
            for (int i = 0; i < 36 && g_inv_cursor.count < 64; ++i) {
                if (g_inv[i].item_id == g_inv_cursor.item_id && g_inv[i].count > 0) {
                    uint8_t need = (uint8_t)(64 - g_inv_cursor.count);
                    uint8_t take = (g_inv[i].count < need) ? g_inv[i].count : need;
                    g_inv_cursor.count += take;
                    g_inv[i].count -= take;
                    if (g_inv[i].count == 0) g_inv[i].item_id = 0;
                }
            }
            dbl_timer = 1.0f;
            g_dirty_disk = 1;
            return;
        }
        dbl_timer = 0.0f;
        dbl_last_slot = hovered_slot;
    }

    /* 6. Drag-distribute (LMB) & Drag-place-1 (RMB) */
    if (lmb_click && g_inv_cursor.count > 0 && hovered_slot >= 0) {
        drag_mode = 1;
        memset(drag_visited, 0, sizeof(drag_visited));
        drag_cnt = 0;
        drag_start_cur = g_inv_cursor;
        for (int i = 0; i < 36; ++i) drag_orig_cnt[i] = g_inv[i].count;
    } else if (rmb_click && g_inv_cursor.count > 0 && hovered_slot >= 0) {
        drag_mode = 2;
        memset(drag_visited, 0, sizeof(drag_visited));
    }

    if (drag_mode == 1 && lmb_down) {
        if (hovered_slot >= 0 && hovered_slot < 36 && !drag_visited[hovered_slot]) {
            vf_inv_slot_t *s = &g_inv[hovered_slot];
            if (s->count == 0 || s->item_id == drag_start_cur.item_id) {
                drag_visited[hovered_slot] = 1;
                drag_slots[drag_cnt++] = hovered_slot;
                if (drag_cnt > 1) {
                    uint8_t per = (uint8_t)(drag_start_cur.count / (uint8_t)drag_cnt);
                    if (per == 0) per = 1;
                    uint8_t left = drag_start_cur.count;
                    for (int k = 0; k < drag_cnt; ++k) {
                        int idx = drag_slots[k];
                        uint8_t space = (uint8_t)(64 - drag_orig_cnt[idx]);
                        uint8_t add = (per < space) ? per : space;
                        if (add > left) add = left;
                        g_inv[idx].item_id = drag_start_cur.item_id;
                        g_inv[idx].count = (uint8_t)(drag_orig_cnt[idx] + add);
                        left -= add;
                    }
                    g_inv_cursor.count = left;
                    if (left == 0) g_inv_cursor.item_id = 0;
                    g_dirty_disk = 1;
                }
            }
        }
        return;
    }

    if (drag_mode == 2 && rmb_down) {
        if (hovered_slot >= 0 && hovered_slot < 36 && !drag_visited[hovered_slot] && g_inv_cursor.count > 0) {
            vf_inv_slot_t *s = &g_inv[hovered_slot];
            if (s->count == 0 || (s->item_id == g_inv_cursor.item_id && s->count < 64)) {
                drag_visited[hovered_slot] = 1;
                s->item_id = g_inv_cursor.item_id;
                s->count++;
                g_inv_cursor.count--;
                if (g_inv_cursor.count == 0) g_inv_cursor.item_id = 0;
                g_dirty_disk = 1;
            }
        }
        return;
    }

    /* End of LMB drag with only 1 slot -> normal LMB click */
    if (drag_mode == 1 && !lmb_down) {
        if (drag_cnt == 1) vf_stone_inv_click(drag_slots[0], 0);
        drag_mode = 0;
        return;
    }
    if (drag_mode == 2 && !rmb_down) {
        drag_mode = 0;
        return;
    }

    /* Standard single clicks when cursor was empty */
    if (hovered_slot >= 0 && hovered_slot < 36) {
        if (lmb_click) vf_stone_inv_click(hovered_slot, 0);
        if (rmb_click) vf_stone_inv_click(hovered_slot, 1);
    }
}

void vf_stone_inv_click(int slot_idx, int right_click) {
    if (slot_idx < 0 || slot_idx >= 36) return;
    g_dirty_disk = 1;
    vf_inv_slot_t *s = &g_inv[slot_idx];
    uint8_t cap = (g_inv_cursor.count > 0u)
                ? ((is_aux_flagged_item(g_inv_cursor.item_id) || g_inv_cursor.flags != 0u || is_single_stack_bucket(g_inv_cursor.item_id))
                   ? 1u : (uint8_t)(1u << get_item_stack_shift(g_inv_cursor.item_id)))
                : 64u;
    if (!right_click) {
        if (g_inv_cursor.count == 0u) {
            if (s->count > 0u) { g_inv_cursor = *s; *s = (vf_inv_slot_t){0,0,0}; }
        } else if (s->count == 0u) {
            *s = g_inv_cursor; g_inv_cursor = (vf_inv_slot_t){0,0,0};
        } else if (s->item_id == g_inv_cursor.item_id && s->flags == g_inv_cursor.flags && cap > 1u && s->count < cap) {
            uint8_t space = (uint8_t)(cap - s->count);
            uint8_t move = (g_inv_cursor.count < space) ? g_inv_cursor.count : space;
            s->count += move;
            g_inv_cursor.count -= move;
            if (g_inv_cursor.count == 0u) g_inv_cursor = (vf_inv_slot_t){0,0,0};
        } else {
            vf_inv_slot_t tmp = *s; *s = g_inv_cursor; g_inv_cursor = tmp;
        }
    } else {
        if (g_inv_cursor.count == 0u) {
            if (s->count > 0u) {
                uint8_t half = (uint8_t)((s->count + 1u) >> 1u);
                g_inv_cursor = (vf_inv_slot_t){ s->item_id, half, s->flags };
                s->count -= half;
                if (s->count == 0u) *s = (vf_inv_slot_t){0,0,0};
            }
        } else if (s->count == 0u) {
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

void vf_stone_scroll_slot(int delta) {
    g_dirty_disk = 1;
    g_selected = (g_selected + delta) % 9;
    if (g_selected < 0) g_selected += 9;
}

void vf_stone_cycle_slot_block(int delta) {
    if (!g_inited || g_block_def_count <= 1u) return;
    int step = (delta >= 0) ? 1 : -1;
    int cur = (int)g_inv[g_selected].item_id;
    int max_id = (int)g_block_def_count - 1;
    for (int tries = 0; tries < (int)g_block_def_count; ++tries) {
        cur += step;
        if (cur > max_id) cur = 1;
        if (cur < 1) cur = max_id;
        const vf_block_def_t *def = &g_block_defs[cur];
        if (def->base_block_id != 0u && def->base_block_id != (uint16_t)cur) continue;
        g_inv[g_selected].item_id = (uint16_t)cur;
        g_inv[g_selected].count   = 64u;
        g_dirty_disk = 1;
        fprintf(stdout, "[VoxelFlow][Cube] Slot %d -> #%d %s (tex=%u, rough=%u, metal=%u)\n",
                g_selected + 1, cur, vf_stone_get_block_name((uint16_t)cur),
                (unsigned)def->tex_faces[0], (unsigned)def->roughness_q8,
                (unsigned)((def->flags & VF_BLK_F_METALLIC) != 0u));
        fflush(stdout);
        return;
    }
}


/* Pure DOD AoSoA fluid & powder-snow physics pass (buoyancy + 4-neighbor flow current) */



void vf_stone_throw_item(float yaw_deg, float pitch_deg) {
    if (!g_inited) return;
    vf_inv_slot_t *act = &g_inv[g_selected];
    if (act->item_id == VF_ST_AIR || act->item_id >= g_block_def_count || act->count == 0) return;
    float cam[3];
    get_cam_eye(cam);
    float yr = yaw_deg * 0.0174532925f, pr = pitch_deg * 0.0174532925f;
    float cp = cosf(pr);
    float dx = -sinf(yr) * cp, dy = -sinf(pr), dz = cosf(yr) * cp;
    uint16_t tex = vf_stone_get_tool_tex(act->item_id, act->flags);
    uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex,
                                    cam[0] + dx * 0.7f, cam[1] - 0.2f + dy * 0.7f, cam[2] + dz * 0.7f,
                                    dx * 16.0f, dy * 16.0f + 2.5f, dz * 16.0f,
                                    0.22f, 0.44f, 5.0f, 0.45f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
    if (bid != UINT32_MAX) {
        g_phys.tiles[bid >> 3u].item_id[bid & 7u] = act->item_id;
        g_phys.tiles[bid >> 3u].item_count[bid & 7u] = is_aux_flagged_item(act->item_id) ? act->flags : 1u;
        g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.40f; /* Q-throw pickup cooldown */
    }
    act->count--;
    if (act->count == 0) { act->item_id = VF_ST_AIR; act->flags = 0u; }
}

void vf_stone_select(int slot_1_to_9) {
    if (slot_1_to_9 >= 1 && slot_1_to_9 <= 9) { g_selected = slot_1_to_9 - 1; g_dirty_disk = 1; }
}

int vf_stone_get_selected(void) { return g_selected; }

uint8_t get_item_stack_shift(uint16_t item_id) {
    if (item_id == VF_ST_AIR || item_id >= g_block_def_count) return 6u;
    uint8_t sh = (uint8_t)g_block_defs[item_id].max_stack_shift;
    return (sh <= 6u) ? sh : 6u;
}


