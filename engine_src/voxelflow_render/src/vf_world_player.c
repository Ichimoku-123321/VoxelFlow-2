#include "vf_world_internal.h"

dmg_slot_t    g_dmg_hp[SP_DMG_CAP];
int32_t       g_destroy_tex[10] = { -1,-1,-1,-1,-1,-1,-1,-1,-1,-1 };

float         g_accum = 0.0f;
int           g_prev_jump_tick = 0;
uint32_t      g_space_tap_ticks = 0;
uint64_t      g_world_tick = 0;
float         g_time_u = 0.0f;
float         g_time_scale = 1.0f;
double        g_moon_sec = 0.0;
float         g_sky_clear[3] = { 0.48f, 0.70f, 0.96f };
float         g_blur_amount = 0.0f;
int           g_selected = 0;
int           g_creative_mode = 0;
float         g_mine_prog_ui = 0.0f;
vf_inv_slot_t g_inv[36];
vf_inv_slot_t g_inv_cursor;
int           g_hit_valid = 0;
int32_t       g_hit_x = 0, g_hit_y = 0, g_hit_z = 0;
int32_t       g_hit_nx = 0, g_hit_ny = 0, g_hit_nz = 0;
float         g_hit_fx = 0.0f, g_hit_fy = 0.0f, g_hit_fz = 0.0f;
float         g_cam_step_offset = 0.0f;
int           g_player_sneaking = 0;
float         g_last_yaw = 0.0f, g_last_pitch = 0.0f;

void vf_stone_set_destroy_stages(const int32_t stages10[10]) {
    if (!stages10) return;
    for (int i = 0; i < 10; ++i) g_destroy_tex[i] = stages10[i];
}


void get_cam_eye_interp(float out[3], float alpha) {
    const vf_phys_tile8_t *t = &g_phys.tiles[0];
    float px = t->prev_px[0] + (t->px[0] - t->prev_px[0]) * alpha;
    float py = t->prev_py[0] + (t->py[0] - t->prev_py[0]) * alpha;
    float pz = t->prev_pz[0] + (t->pz[0] - t->prev_pz[0]) * alpha;
    float def = t->deform[0];
    float eye_y = py + (g_player_sneaking ? 1.40f : 1.62f) * (1.0f + def) + g_cam_step_offset;

    /* Camera hitbox clamp (0.22m margin from solid walls/ceiling) */
    int32_t bx = (int32_t)floorf(px), by = (int32_t)floorf(eye_y), bz = (int32_t)floorf(pz);
    if (is_world_solid_1bit(bx, by, bz)) {
        eye_y = py + 1.40f;
    }
    out[0] = px; out[1] = eye_y; out[2] = pz;
}

void get_cam_eye(float out[3]) {
    get_cam_eye_interp(out, 1.0f);
}

static void update_raycast(float yaw_deg, float pitch_deg) {
    float cam[3];
    get_cam_eye(cam);
    float yr = yaw_deg * 0.0174532925f, pr = pitch_deg * 0.0174532925f;
    float cp = cosf(pr);
    float dx = -sinf(yr) * cp, dy = -sinf(pr), dz = cosf(yr) * cp;

    g_hit_valid = 0;
    int holding_empty_bucket = (g_selected >= 0 && g_selected < 9 && g_inv[g_selected].count > 0 &&
                                g_bucket_empty_id > 0u && g_inv[g_selected].item_id == g_bucket_empty_id);
    int32_t prev_x = INT32_MIN, prev_y = INT32_MIN, prev_z = INT32_MIN;
    const float MAX_DIST = 8.0f;
    for (int step = 0; step <= 320; ++step) {
        float t = (float)step * 0.025f;
        int32_t bx = (int32_t)floorf(cam[0] + dx * t);
        int32_t by = (int32_t)floorf(cam[1] + dy * t);
        int32_t bz = (int32_t)floorf(cam[2] + dz * t);
        if (bx == prev_x && by == prev_y && bz == prev_z) continue;

        if (holding_empty_bucket && step > 0) {
            uint8_t fl = get_fluid_world(bx, by, bz);
            int is_src = (fl != 0u && VF_FLUID_LVL(fl) == 0u && VF_FLUID_FALL(fl) == 0u);
            int is_ps  = (g_powder_snow_id > 0u && VF_CELL_ID(get_block_world(bx, by, bz)) == g_powder_snow_id);
            if (is_src || is_ps) {
                g_hit_valid = 1;
                g_hit_x = bx; g_hit_y = by; g_hit_z = bz;
                g_hit_nx = prev_x - bx; g_hit_ny = prev_y - by; g_hit_nz = prev_z - bz;
                g_hit_fx = 0.5f; g_hit_fy = 0.5f; g_hit_fz = 0.5f;
                return;
            }
        }

        {
            uint16_t rcell = get_block_world(bx, by, bz);
            uint16_t rbid  = VF_CELL_ID(rcell);
            int hit_door_top = 0;
            if (rbid == VF_ST_AIR && by > 0) {
                uint16_t bbelow = VF_CELL_ID(get_block_world(bx, by - 1, bz));
                if (is_rs_block(bbelow) && VF_RS_RT_SPECS[bbelow - g_rs_rt_start].rs_kind == VF_RS_KIND_DOOR) {
                    rbid = bbelow;
                    hit_door_top = 1;
                }
            }
            if (step > 0 && is_rs_block(rbid) && !VF_RS_RT_SPECS[rbid - g_rs_rt_start].is_cube &&
                VF_RS_RT_SPECS[rbid - g_rs_rt_start].rs_kind != VF_RS_KIND_TORCH) {
                uint8_t rk = VF_RS_RT_SPECS[rbid - g_rs_rt_start].rs_kind;
                vf_subbox_t rbox = { 0, 0, 0, 16, 16, 16 };
                if (rk == VF_RS_KIND_WIRE)            rbox = (vf_subbox_t){ 0, 0, 0, 16, 2, 16 };
                else if (rk == VF_RS_KIND_PLATE)      rbox = (vf_subbox_t){ 1, 0, 1, 15, 2, 15 };
                else if (rk == VF_RS_KIND_BUTTON)     rbox = (vf_subbox_t){ 5, 0, 5, 11, 3, 11 };
                else if (rk == VF_RS_KIND_REPEATER || rk == VF_RS_KIND_COMPARATOR)
                                                      rbox = (vf_subbox_t){ 0, 0, 0, 16, 3, 16 };
                else if (rk == VF_RS_KIND_TORCH)      rbox = (vf_subbox_t){ 6, 0, 6, 10, 10, 10 };
                else if (rk == VF_RS_KIND_LEVER)      rbox = (vf_subbox_t){ 5, 0, 5, 11, 10, 11 };
                else if (rk == VF_RS_KIND_TRIPWIRE)   rbox = (vf_subbox_t){ 5, 1, 5, 11, 8, 11 };
                else if (rk == VF_RS_KIND_BUS) {
                    int has_up = (vf_rs_find(&g_rs, 0u, bx, by + 1, bz) != VF_RS_NONE);
                    rbox = has_up ? (vf_subbox_t){ 2, 0, 2, 14, 16, 14 }
                                  : (vf_subbox_t){ 2, 0, 2, 14, 5, 14 };
                }
                else if (rk == VF_RS_KIND_MUX || rk == VF_RS_KIND_REG || rk == VF_RS_KIND_ALU)
                                                      rbox = (vf_subbox_t){ 0, 0, 0, 16, 3, 16 };
                else if (rk == VF_RS_KIND_DOOR)       rbox = (vf_subbox_t){ 0, 0, 0, 16, 16, 16 };
                float ht = 0.0f;
                int32_t hnx = prev_x - bx, hny = prev_y - by, hnz = prev_z - bz;
                float hfx = 0.5f, hfy = 0.5f, hfz = 0.5f;
                if (vf_ray_hit_subboxes(cam[0], cam[1], cam[2], dx, dy, dz, bx, by, bz,
                                        &rbox, 1u, MAX_DIST, &ht, &hnx, &hny, &hnz, &hfx, &hfy, &hfz)) {
                    g_hit_valid = 1;
                    g_hit_x = bx; g_hit_y = hit_door_top ? (by - 1) : by; g_hit_z = bz;
                    g_hit_nx = hnx; g_hit_ny = hny; g_hit_nz = hnz;
                    g_hit_fx = hfx; g_hit_fy = hfy; g_hit_fz = hfz;
                    return;
                }
            }
        }
        if (world_has_shape_bit(bx, by, bz)) {
            uint16_t cell = get_block_world(bx, by, bz);
            uint16_t bid  = VF_CELL_ID(cell);
            if (bid < g_block_def_count) {
                uint8_t sk   = g_block_defs[bid].orient_mode;
                uint8_t meta = VF_CELL_META(cell);
                uint8_t conn = get_shape_conn4(bx, by, bz, sk);
                uint8_t corn = (sk == VF_SHAPE_STAIRS) ? get_stair_corner(bx, by, bz, meta) : 0u;
                vf_subbox_t boxes[5];
                uint32_t nb = vf_shape_get_boxes(sk, meta, conn, corn, 0, boxes);
                float ht = 0.0f;
                int32_t hnx = 0, hny = 0, hnz = 0;
                float hfx = 0.5f, hfy = 0.5f, hfz = 0.5f;
                if (vf_ray_hit_subboxes(cam[0], cam[1], cam[2], dx, dy, dz, bx, by, bz,
                                        boxes, nb, MAX_DIST, &ht, &hnx, &hny, &hnz, &hfx, &hfy, &hfz)) {
                    g_hit_valid = 1;
                    g_hit_x = bx; g_hit_y = by; g_hit_z = bz;
                    g_hit_nx = hnx; g_hit_ny = hny; g_hit_nz = hnz;
                    g_hit_fx = hfx; g_hit_fy = hfy; g_hit_fz = hfz;
                    return;
                }
            }
        } else if (step > 0 && (is_world_solid_1bit(bx, by, bz) || world_has_support_bit(bx, by, bz) || world_has_flora_bit(bx, by, bz) || (g_powder_snow_id > 0u && VF_CELL_ID(get_block_world(bx, by, bz)) == g_powder_snow_id))) {
            vf_subbox_t full = { 0, 0, 0, 16, 16, 16 };
            float ht = 0.0f;
            int32_t hnx = prev_x - bx, hny = prev_y - by, hnz = prev_z - bz;
            float hfx = 0.5f, hfy = 0.5f, hfz = 0.5f;
            (void)vf_ray_hit_subboxes(cam[0], cam[1], cam[2], dx, dy, dz, bx, by, bz,
                                      &full, 1u, MAX_DIST, &ht, &hnx, &hny, &hnz, &hfx, &hfy, &hfz);
            g_hit_valid = 1;
            g_hit_x = bx; g_hit_y = by; g_hit_z = bz;
            g_hit_nx = hnx; g_hit_ny = hny; g_hit_nz = hnz;
            g_hit_fx = hfx; g_hit_fy = hfy; g_hit_fz = hfz;
            return;
        }
        prev_x = bx; prev_y = by; prev_z = bz;
    }
}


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


void vf_stone_step(float frame_dt, float fwd, float strafe, int jump_up, int down, int fast,
                   int toggle_fly, float yaw_deg, float pitch_deg, int render_dist_chunks)
{
    if (!g_inited) return;
    if (frame_dt > 0.05f) frame_dt = 0.05f;



    if (toggle_fly) {
        g_phys.tiles[0].flags[0] ^= VF_BODY_FLAG_FLY;
        g_phys.tiles[0].vy[0] = 0.0f;
    }

    const float TICK_DT = 1.0f / 64.0f; /* Exact IEEE-754 2^-6 = 0.015625f */
    g_accum += frame_dt;

    float yr = yaw_deg * 0.0174532925f;
    float fx = -sinf(yr), fz = cosf(yr);
    float rx = -cosf(yr), rz = -sinf(yr);
    float mx = fx * fwd + rx * strafe;
    float mz = fz * fwd + rz * strafe;
    float mlen = sqrtf(mx * mx + mz * mz);
    if (mlen > 1.0f) { mx /= mlen; mz /= mlen; }

    while (g_accum >= TICK_DT) {
        g_world_tick++;
        float sim_dt = TICK_DT * g_time_scale;
        g_time_u += sim_dt / 3600.0f;
        g_time_u -= floorf(g_time_u);
        g_moon_sec += (double)sim_dt;
        if (g_moon_sec >= 3780.0) g_moon_sec -= 3780.0 * floor(g_moon_sec / 3780.0);

        if (g_space_tap_ticks > 0u) g_space_tap_ticks--;
        if (jump_up && !g_prev_jump_tick) {
            if (g_space_tap_ticks > 0u) {
                g_phys.tiles[0].flags[0] ^= VF_BODY_FLAG_FLY;
                g_phys.tiles[0].vy[0] = 0.0f;
                g_space_tap_ticks = 0u;
            } else {
                g_space_tap_ticks = 21u; /* 7 MC ticks * 3 = 21 ticks at 60 TPS (0.35s) */
            }
        }
        g_prev_jump_tick = jump_up;
        uint32_t fl = g_phys.tiles[0].flags[0];
        int is_fly = (fl & VF_BODY_FLAG_FLY) != 0;
        int sneaking = (!is_fly && down);
        g_player_sneaking = sneaking;
        int was_grounded = ((fl & VF_PHYS_FLAG_ONGROUND) != 0);
        float pre_px = g_phys.tiles[0].px[0], pre_py = g_phys.tiles[0].py[0], pre_pz = g_phys.tiles[0].pz[0];
        float spd = is_fly ? (fast ? 52.0f : 20.0f) : (sneaking ? 2.6f : (fast ? 12.0f : 7.0f));

        g_phys.tiles[0].vx[0] = mx * spd;
        g_phys.tiles[0].vz[0] = mz * spd;
        if (is_fly) {
            g_phys.tiles[0].vy[0] = ((float)jump_up - (float)down) * spd;
        } else if (jump_up && was_grounded) {
            g_phys.tiles[0].vy[0] = 8.4f;
            g_phys.tiles[0].flags[0] &= ~VF_PHYS_FLAG_ONGROUND;
        }

        vf_phys_integrate_auto(&g_phys, TICK_DT);
        vf_phys_collide_world_ex(&g_phys, TICK_DT, is_world_solid_1bit,
                                 get_world_friction, on_world_impact, on_body_bake);
        step_fluid_physics(jump_up, is_fly);
        rs_step_world();

        /* Shift-sneak edge clamp checked against real sub-boxes (not occ_mask!) */
        if (sneaking && was_grounded && !jump_up) {
            float cur_px = g_phys.tiles[0].px[0], cur_py = g_phys.tiles[0].py[0], cur_pz = g_phys.tiles[0].pz[0];
            float phw = g_phys.tiles[0].half_w[0];
            if (!world_box_collides_shape(cur_px, pre_py - 0.35f, pre_pz, phw, 0.36f, NULL, NULL)) {
                g_phys.tiles[0].px[0] = pre_px;
                g_phys.tiles[0].vx[0] = 0.0f;
            }
            if (!world_box_collides_shape(g_phys.tiles[0].px[0], pre_py - 0.35f, cur_pz, phw, 0.36f, NULL, NULL)) {
                g_phys.tiles[0].pz[0] = pre_pz;
                g_phys.tiles[0].vz[0] = 0.0f;
            }
            if (cur_py < pre_py - 0.01f &&
                world_box_collides_shape(g_phys.tiles[0].px[0], pre_py - 0.08f, g_phys.tiles[0].pz[0], phw, 0.10f, NULL, NULL)) {
                g_phys.tiles[0].py[0] = pre_py;
                g_phys.tiles[0].vy[0] = 0.0f;
                g_phys.tiles[0].flags[0] |= VF_PHYS_FLAG_ONGROUND;
            }
        }

        /* Smooth camera step-up offset decay (instant physics lift, silky camera) */
        if (g_phys.player_step_delta != 0.0f) {
            g_cam_step_offset -= g_phys.player_step_delta;
            g_phys.player_step_delta = 0.0f;
        }
        g_cam_step_offset *= 0.72f;
        if (fabsf(g_cam_step_offset) < 0.002f) g_cam_step_offset = 0.0f;
        step_gravity_queue();
        step_containers();
        step_chest_anims(TICK_DT);
        if ((g_world_tick & 15u) == 0u) step_fluids(VF_FLUID_WATER);
        if ((g_world_tick & 63u) == 0u) step_fluids(VF_FLUID_LAVA);
        step_flora_simulation();
        if ((g_world_tick % 3u) == 0u) {
            vf_fp_step(&g_footprints,
                       g_phys.tiles[0].px[0], g_phys.tiles[0].py[0], g_phys.tiles[0].pz[0],
                       g_phys.tiles[0].vx[0], g_phys.tiles[0].vz[0]);
            vf_gl_upload_footprints(g_footprints.rgba16f);
        }
        vf_phys_collide_bodies_ex(&g_phys, is_world_solid_1bit, get_item_stack_shift);
        /* Item pickup magnet + shrink (Minecraft-style, deletes even if inv full) */
        float plx = g_phys.tiles[0].px[0];
        float ply = g_phys.tiles[0].py[0] + 0.90f;
        float plz = g_phys.tiles[0].pz[0];
        for (uint32_t id = 1u; id < g_phys.body_count; ++id) {
            vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
            uint32_t ln = id & 7u;
            if (!(t->flags[ln] & VF_PHYS_FLAG_ACTIVE) || t->kind[ln] != VF_BODY_ITEM) continue;
            /* Push-model Hopper suction: item checks block at (ix, iy, iz) & (ix, iy-1, iz) */
            if (!(t->flags[ln] & VF_BODY_FLAG_PICKUP)) {
                int32_t ix = (int32_t)floorf(t->px[ln]);
                int32_t iy = (int32_t)floorf(t->py[ln]);
                int32_t iz = (int32_t)floorf(t->pz[ln]);
                uint16_t iid = t->item_id[ln];
                if (iid > 0u && iid < g_block_def_count) {
                    int is_sh = is_aux_flagged_item(iid);
                    uint8_t cnt = is_sh ? 1u : (t->item_count[ln] ? t->item_count[ln] : 1u);
                    uint8_t flg = is_sh ? t->item_count[ln] : 0u;
                    uint8_t left = cnt;
                    if (cont_try_hopper_pickup_item(ix, iy, iz, iid, cnt, flg, &left) ||
                        cont_try_hopper_pickup_item(ix, iy - 1, iz, iid, cnt, flg, &left)) {
                        if (left == 0u) {
                            t->flags[ln] &= ~VF_PHYS_FLAG_ACTIVE;
                            continue;
                        } else if (!is_sh) {
                            t->item_count[ln] = left;
                        }
                    }
                }
            }
            if (t->rest_timer[ln] > 0.0f) {
                t->rest_timer[ln] -= TICK_DT;
                continue;
            }
            float dx = plx - t->px[ln], dy = ply - t->py[ln], dz = plz - t->pz[ln];
            float d2 = dx * dx + dy * dy + dz * dz;
            if (!(t->flags[ln] & VF_BODY_FLAG_PICKUP)) {
                if (d2 < 2.2f * 2.2f) {
                    t->flags[ln] |= VF_BODY_FLAG_PICKUP | VF_BODY_FLAG_FLY;
                }
            }
            if (t->flags[ln] & VF_BODY_FLAG_PICKUP) {
                float k = 18.0f * TICK_DT;
                if (k > 1.0f) k = 1.0f;
                t->px[ln] += dx * k;
                t->py[ln] += dy * k;
                t->pz[ln] += dz * k;
                t->half_w[ln] *= 0.86f;
                t->half_h[ln] *= 0.86f;
                if (d2 < 0.45f * 0.45f) {
                    uint16_t item_id = t->item_id[ln];
                    if (item_id == VF_ST_AIR || item_id >= g_block_def_count) {
                        item_id = VF_ST_STONE;
                        if (t->tex_layer[ln] == g_tex[VF_ST_DIRT])        item_id = VF_ST_DIRT;
                        else if (t->tex_layer[ln] == g_tex[VF_ST_COBBLE]) item_id = VF_ST_COBBLE;
                        else if (t->tex_layer[ln] == g_tex[VF_ST_SAND])   item_id = VF_ST_SAND;
                        else if (t->tex_layer[ln] == g_tex[VF_ST_TORCH])  item_id = VF_ST_TORCH;
                    }
                    if (is_aux_flagged_item(item_id)) {
                        for (int k = 0; k < 36; ++k) {
                            if (g_inv[k].count == 0u) {
                                g_inv[k].item_id = item_id;
                                g_inv[k].count   = 1u;
                                g_inv[k].flags   = t->item_count[ln]; /* restore shulker bag_id */
                                break;
                            }
                        }
                    } else {
                        uint8_t pcnt = t->item_count[ln] ? t->item_count[ln] : 1u;
                        inv_add_item(item_id, pcnt);
                    }
                    g_dirty_disk = 1;
                    t->flags[ln] &= ~VF_PHYS_FLAG_ACTIVE;
                }
            }
        }
        for (uint32_t i = 0; i < SP_DMG_CAP; ++i) {
            if (g_dmg_hp[i].used) {
                g_dmg_hp[i].cool_timer -= TICK_DT;
                if (g_dmg_hp[i].cool_timer <= 0.0f) g_dmg_hp[i].used = 0;
            }
        }
        g_accum -= TICK_DT;
    }

    g_last_yaw = yaw_deg;
    g_last_pitch = pitch_deg;
    update_raycast(yaw_deg, pitch_deg);

    int32_t pcx = (int32_t)floorf(g_phys.tiles[0].px[0] / 16.0f);
    int32_t pcz = (int32_t)floorf(g_phys.tiles[0].pz[0] / 16.0f);
    if (render_dist_chunks < 4) render_dist_chunks = 4;
    if (render_dist_chunks > 32) render_dist_chunks = 32;

    for (int32_t dz = -render_dist_chunks; dz <= render_dist_chunks; ++dz) {
        for (int32_t dx = -render_dist_chunks; dx <= render_dist_chunks; ++dx) {
            if (dx * dx + dz * dz <= render_dist_chunks * render_dist_chunks) {
                int32_t s = get_or_alloc_slot(pcx + dx, -1, pcz + dz);
                if (s >= 0 && !g_secs[s].meshed) g_secs[s].dirty_mesh = 1;
            }
        }
    }

    (void)solve_section_light_cross;
    uint32_t job_cnt = 0;
    for (uint32_t s = 0; s < g_sec_cnt && job_cnt < VF_MAX_MESH_JOBS_PER_FRAME; ++s) {
        if (g_secs[s].dirty_mesh) {
            g_mesh_jobs[job_cnt].slot_idx   = (int32_t)s;
            g_mesh_jobs[job_cnt].face_count = 0;
            g_mesh_jobs[job_cnt].faces      = NULL;
            job_cnt++;
        }
    }
    if (job_cnt > 0 && g_mesh_arena_ready) {
        vf_arena_reset(&g_mesh_arena);
        if (job_cnt == 1u || !g_dag) {
            mesh_job_kernel(0u, 0u, job_cnt, NULL);
        } else {
            vf_dag_reset_tasks(g_dag);
            vf_dag_task_desc_t tdesc;
            memset(&tdesc, 0, sizeof(tdesc));
            tdesc.name       = "greedy_mesh_sections";
            tdesc.kernel     = mesh_job_kernel;
            tdesc.user_data  = NULL;
            tdesc.item_count = job_cnt;
            tdesc.grain_size = 4u;
            vf_mask256_set(&tdesc.write_mask, 0u);
            if (vf_dag_add_task(g_dag, &tdesc) >= 0 && vf_dag_compile(g_dag) == 0) {
                vf_dag_execute(g_dag);
            } else {
                mesh_job_kernel(0u, 0u, job_cnt, NULL);
            }
        }
        vf_vk_wait_idle();
        upload_meshed_jobs_gl(job_cnt);
    }
}


void vf_stone_get_pos(float out3[3]) {
    if (out3) {
        out3[0] = g_phys.tiles[0].px[0];
        out3[1] = g_phys.tiles[0].py[0];
        out3[2] = g_phys.tiles[0].pz[0];
    }
}
int   vf_stone_get_sec_count(void)  { return (int)g_sec_cnt; }
int   vf_stone_is_gl_ok(void)       { vf_gl_state_t *gl = vf_world_get_gl_state(); return (gl && gl->initialized) ? 1 : 0; }
int   vf_stone_is_flying(void)      { return (g_phys.tiles[0].flags[0] & VF_BODY_FLAG_FLY) ? 1 : 0; }
void  vf_stone_toggle_creative(void){ g_creative_mode = !g_creative_mode; }
int   vf_stone_is_creative(void)    { return g_creative_mode; }
int   vf_stone_get_dyn_light_shift(void) { return g_dyn_light_shift; }
void  vf_stone_set_dyn_light_shift(int shift) { g_dyn_light_shift = (shift < 2) ? 2 : ((shift > 7) ? 7 : shift); }
float vf_stone_get_mine_progress(void) { return g_mine_prog_ui; }

void vf_stone_drop_all_blocks_burst(void) {
    if (!g_inited) return;
    float cam[3];
    get_cam_eye(cam);
    uint32_t spawned = 0u;
    for (uint32_t bid = 1u; bid < g_block_def_count; ++bid) {
        const vf_block_def_t *def = &g_block_defs[bid];
        if (def->base_block_id != 0u && def->base_block_id != (uint16_t)bid) continue;
        float ang = (float)spawned * 2.39996323f; /* Golden angle 360-deg spiral */
        float spd = 5.0f + (float)((spawned * 37u) & 63u) * (10.0f / 63.0f);
        float vy  = 3.5f + (float)((spawned * 19u) & 31u) * (8.5f / 31.0f);
        float vx  = cosf(ang) * spd;
        float vz  = sinf(ang) * spd;
        uint16_t tex = def->tex_faces[0];
        uint32_t id = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex,
                                       cam[0] + cosf(ang) * 0.45f, cam[1] - 0.15f, cam[2] + sinf(ang) * 0.45f,
                                       vx, vy, vz,
                                       0.20f, 0.40f, 5.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
        if (id == UINT32_MAX) break;
        uint32_t sh = def->max_stack_shift ? (uint32_t)def->max_stack_shift : 6u;
        uint32_t cap = (sh > 6u) ? 64u : (1u << sh);
        g_phys.tiles[id >> 3u].item_id[id & 7u]    = (uint16_t)bid;
        g_phys.tiles[id >> 3u].item_count[id & 7u] = (uint8_t)cap;
        g_phys.tiles[id >> 3u].rest_timer[id & 7u] = 2.0f; /* Let fountain explode before magnet pickup */
        spawned++;
    }
    fprintf(stdout, "[VoxelFlow][CrashTest] Burst spawned %u full stacks (active bodies=%u/%u)\n",
            spawned, g_phys.body_count, (unsigned)VF_PHYS_MAX_BODIES);
    fflush(stdout);
}
int   vf_stone_get_body_count(void) { return (int)g_phys.body_count; }
float vf_stone_get_durability(void) { return g_phys.tiles[0].durability[0]; }

void vf_stone_upload_sky_textures(const uint8_t *sun_rgba32, const uint8_t *moon_rgba32) {
    vf_gl_state_t *gl = vf_world_get_gl_state();
    if (gl && gl->initialized) {
        vf_gl_upload_sky_textures(gl, sun_rgba32, moon_rgba32);
    }
}

void vf_stone_set_time_u(float u) {
    u -= floorf(u);
    if (u < 0.0f) u += 1.0f;
    g_time_u = u;
}

float vf_stone_get_time_u(void) { return g_time_u; }

void vf_stone_set_time_scale(float scale) {
    if (scale < 0.0f) scale = 0.0f;
    if (scale > 2000.0f) scale = 2000.0f;
    g_time_scale = scale;
}

float vf_stone_get_time_scale(void) { return g_time_scale; }

void vf_stone_get_sky_clear(float out3[3]) {
    if (!out3) return;
    float sun_dir[3], moon_dir[3], sky_col[3], sun_col[3], moon_col[3], ambient[3];
    float sa, ma;
    compute_celestials(sun_dir, moon_dir, sky_col, sun_col, moon_col, ambient, &sa, &ma);
    out3[0] = g_sky_clear[0];
    out3[1] = g_sky_clear[1];
    out3[2] = g_sky_clear[2];
}

void vf_stone_set_blur(float amount) {
    if (amount < 0.0f) amount = 0.0f;
    if (amount > 1.0f) amount = 1.0f;
    g_blur_amount = amount;
}


