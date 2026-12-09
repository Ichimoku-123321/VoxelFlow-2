#include "vf_menu_internal.h"

void vf_menu_draw_item_icon(vf_ui_layer_t layer, float x, float y, float sq, vf_inv_slot_t s, uint32_t tx_c) {
    static const float item_cols[4][3] = {
        { 0.0f, 0.0f, 0.0f },
        { 0.52f, 0.37f, 0.26f },
        { 0.45f, 0.45f, 0.48f },
        { 0.55f, 0.55f, 0.58f }
    };
    if (s.count == 0 || s.item_id == 0 || (int)s.item_id >= vf_stone_get_block_count()) return;
    (void)item_cols;
    const vf_block_def_t *def = vf_stone_get_block_def(s.item_id);
    uint32_t bmode = ui_item_box_mode(def);
    if (bmode == VF_UI_BOX_ICON) {
        float pad = sq * 0.14f;
        uint16_t icon_tex = (def->category == VF_CAT_CONTAINER && def->orient_mode == VF_SHAPE_HOPPER)
                          ? 1197u : vf_stone_get_tool_tex(s.item_id, s.flags);
        vf_ui_rect_ex(layer, x + pad, y + pad, sq - pad * 2.0f, sq - pad * 2.0f,
                      vf_ui_rgba(255, 255, 255, 255), 0u, (float)icon_tex, 0.0f, VF_UI_BOX_ICON);
    } else {
        float pad = sq * 0.10f;
        vf_ui_rect_ex(layer, x + pad, y + pad, sq - pad * 2.0f, sq - pad * 2.0f,
                      vf_ui_rgba(255, 255, 255, 255), (uint32_t)def->tex_faces[2],
                      (float)def->tex_faces[4], (float)def->tex_faces[0], bmode);
    }
    if (s.count > 1) {
        char cbuf[8];
        snprintf(cbuf, sizeof(cbuf), "%u", (unsigned)s.count);
        vf_ui_text(layer, x + sq - 22.0f, y + sq - 16.0f, 1.5f, tx_c, cbuf);
    }
    {
        uint32_t dcur = 0u, dmax = 0u;
        if (vf_stone_get_tool_dura(s.item_id, s.flags, &dcur, &dmax) && dmax > 0u) {
            float frac = (float)dcur / (float)dmax;
            if (frac < 0.0f) frac = 0.0f;
            if (frac > 1.0f) frac = 1.0f;
            float bw = sq - 10.0f;
            float bh = 4.0f;
            uint32_t col = (frac > 0.5f) ? vf_ui_rgba(80, 230, 90, 255)
                         : ((frac > 0.2f) ? vf_ui_rgba(240, 200, 50, 255) : vf_ui_rgba(235, 65, 55, 255));
            vf_ui_rect(layer, x + 5.0f, y + sq - 7.0f, bw, bh, vf_ui_rgba(20, 20, 24, 220), 0u, 0.0f, 0.0f);
            vf_ui_rect(layer, x + 5.0f, y + sq - 7.0f, bw * frac, bh, col, 0u, 0.0f, 0.0f);
        }
    }
}

void vf_menu_draw_inventory(int fb_w, int fb_h, float mouse_x, float mouse_y,
                             int lmb_down, int rmb_down, int shift_down, int ctrl_down,
                             int q_edge, int key_1to9) {
    if (fb_w <= 0 || fb_h <= 0) return;
    vf_ui_theme_t *th = vf_ui_get_theme();
    vf_ui_begin(fb_w, fb_h, mouse_x, mouse_y, lmb_down, 0.0f, 1.0f / 60.0f);

    static int s_inv_tab = 0;       /* 0 = ИНВЕНТАРЬ, 1 = КРЕАТИВ */
    static int s_cat_tab = 0;       /* 0=ТВЁРДЫЕ, 1=ФИЗИКА, 2=ФОРМЫ, 3=ЖИДКОСТИ, 4=СВЕТ */
    static int s_cat_row = 0;       /* top visible row in Creative 9x5 grid */
    static int s_prev_lmb = 0;
    static int s_prev_rmb = 0;
    int lmb_edge = (lmb_down && !s_prev_lmb);
    int rmb_edge = (rmb_down && !s_prev_rmb);
    s_prev_lmb = lmb_down;
    s_prev_rmb = rmb_down;

    if (vf_menu_draw_babbage_ui(fb_w, fb_h, mouse_x, mouse_y, lmb_edge, rmb_edge, shift_down)) return;

    if (vf_stone_has_open_container()) {
        vf_open_cont_info_t cinfo;
        vf_inv_slot_t cslots[54];
        memset(cslots, 0, sizeof(cslots));
        vf_stone_get_open_cont_info(&cinfo, cslots, 54);
        if (cinfo.active) {
            float sq = 48.0f * (0.85f + 0.15f * th->hud_scale);
            int top_rows = (cinfo.slot_count == 54u) ? 6
                         : ((cinfo.slot_count == 27u || cinfo.type == 5u || cinfo.type == 14u) ? 3 : 2);
            float pw = sq * 9.0f + 44.0f;
            float ph = sq * (float)(top_rows + 4) + 124.0f;
            vf_rect_t win = vf_ui_rect_center(pw, ph);

            uint32_t bg_c  = th_col(th->bg_r, th->bg_g, th->bg_b, th->bg_a);
            uint32_t sl_c  = th_col(th->slot_r, th->slot_g, th->slot_b, th->slot_a);
            uint32_t brd_c = th_col(th->border_r, th->border_g, th->border_b, 1.0f);
            uint32_t tx_c  = th_col(th->text_r, th->text_g, th->text_b, 1.0f);
            uint32_t acc_c = th_col(th->accent_r, th->accent_g, th->accent_b, 0.92f);

            vf_ui_rect(VF_UI_LAYER_MENU, win.x, win.y, win.w, win.h, bg_c, brd_c, th->radius, th->border_px);
            vf_rect_t body = vf_ui_rect_pad(win, 22.0f);
            vf_rect_t hdr  = vf_ui_cut_top(&body, 32.0f);
            (void)vf_ui_cut_top(&body, 6.0f);
            vf_ui_text(VF_UI_LAYER_MENU, hdr.x, hdr.y + 6.0f, 2.0f, tx_c, cinfo.title);
            vf_ui_text(VF_UI_LAYER_MENU, hdr.x + hdr.w - 64.0f, hdr.y + 6.0f, 1.8f, brd_c, "[ESC]");

            vf_inv_slot_t inv36[36], cur;
            vf_stone_inv_get_all(inv36, &cur);
            int hovered_player_slot = -1;
            int hovered_cont_slot   = -1;
            uint16_t hovered_tip_id = 0u;
            int clicked_cont_ctrl   = 0;

            vf_rect_t top_area = vf_ui_cut_top(&body, sq * (float)top_rows);
            (void)vf_ui_cut_top(&body, 14.0f);

            /* Helper-free inline layouts by container type */
            if (cinfo.slot_count == 27u || cinfo.slot_count == 54u) {
                int rows = (cinfo.slot_count == 54u) ? 6 : 3;
                for (int r = 0; r < rows; ++r) {
                    vf_rect_t rr = vf_ui_cut_top(&top_area, sq);
                    for (int c = 0; c < 9; ++c) {
                        int idx = r * 9 + c;
                        vf_rect_t cell = vf_ui_cut_left(&rr, sq);
                        int hov = (mouse_x >= cell.x && mouse_x <= cell.x + cell.w && mouse_y >= cell.y && mouse_y <= cell.y + cell.h);
                        if (hov) { hovered_cont_slot = idx; hovered_tip_id = cslots[idx].item_id; }
                        vf_ui_rect_ex(VF_UI_LAYER_MENU, cell.x, cell.y, cell.w, cell.h,
                                      sl_c, brd_c, 0.0f, th->border_px, hov ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
                        vf_menu_draw_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, cslots[idx], tx_c);
                    }
                }
            } else if (cinfo.type == 6u || cinfo.type == 7u || cinfo.type == 8u) {
                /* Furnace / Blast Furnace / Smoker: [0:in] -> [2:out], [1:fuel] below */
                float cx = top_area.x + sq * 2.0f;
                float cy = top_area.y;
                vf_rect_t r0 = { cx, cy, sq, sq };
                vf_rect_t r1 = { cx, cy + sq + 4.0f, sq, sq };
                vf_rect_t r2 = { cx + sq * 3.2f, cy + sq * 0.45f, sq, sq };
                vf_rect_t rs[3] = { r0, r1, r2 };
                for (int s = 0; s < 3; ++s) {
                    int hov = (mouse_x >= rs[s].x && mouse_x <= rs[s].x + rs[s].w && mouse_y >= rs[s].y && mouse_y <= rs[s].y + rs[s].h);
                    if (hov) { hovered_cont_slot = s; hovered_tip_id = cslots[s].item_id; }
                    vf_ui_rect_ex(VF_UI_LAYER_MENU, rs[s].x, rs[s].y, rs[s].w, rs[s].h,
                                  sl_c, brd_c, 0.0f, th->border_px, hov ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
                    vf_menu_draw_item_icon(VF_UI_LAYER_MENU, rs[s].x, rs[s].y, sq, cslots[s], tx_c);
                }
                /* Cook progress bar & Burn flame bar */
                float cook_u = (cinfo.furn_cook_max > 0u) ? ((float)cinfo.furn_cook / (float)cinfo.furn_cook_max) : 0.0f;
                float burn_u = (cinfo.furn_burn_max > 0u) ? ((float)cinfo.furn_burn / (float)cinfo.furn_burn_max) : 0.0f;
                float bx = cx + sq * 1.25f, by = cy + sq * 0.72f, bw = sq * 1.7f;
                vf_ui_rect(VF_UI_LAYER_MENU, bx, by, bw, 12.0f, sl_c, brd_c, 2.0f, 1.0f);
                if (cook_u > 0.01f) vf_ui_rect(VF_UI_LAYER_MENU, bx + 1.0f, by + 1.0f, (bw - 2.0f) * cook_u, 10.0f, acc_c, 0u, 2.0f, 0.0f);
                vf_ui_rect(VF_UI_LAYER_MENU, bx, by + 22.0f, bw, 10.0f, sl_c, brd_c, 2.0f, 1.0f);
                if (burn_u > 0.01f) vf_ui_rect(VF_UI_LAYER_MENU, bx + 1.0f, by + 23.0f, (bw - 2.0f) * burn_u, 8.0f, 0xFF2088FFu, 0u, 2.0f, 0.0f);
            } else if (cinfo.type == 5u) {
                /* Crafting Table: 3x3 grid + -> + output slot 9 */
                float gx = top_area.x + sq * 1.2f;
                for (int r = 0; r < 3; ++r) {
                    for (int c = 0; c < 3; ++c) {
                        int idx = r * 3 + c;
                        vf_rect_t cell = { gx + (float)c * sq, top_area.y + (float)r * sq, sq, sq };
                        int hov = (mouse_x >= cell.x && mouse_x <= cell.x + cell.w && mouse_y >= cell.y && mouse_y <= cell.y + cell.h);
                        if (hov) { hovered_cont_slot = idx; hovered_tip_id = cslots[idx].item_id; }
                        vf_ui_rect_ex(VF_UI_LAYER_MENU, cell.x, cell.y, cell.w, cell.h,
                                      sl_c, brd_c, 0.0f, th->border_px, hov ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
                        vf_menu_draw_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, cslots[idx], tx_c);
                    }
                }
                vf_ui_text(VF_UI_LAYER_MENU, gx + sq * 3.35f, top_area.y + sq * 1.25f, 2.4f, tx_c, "->");
                vf_rect_t rout = { gx + sq * 4.5f, top_area.y + sq, sq, sq };
                int hovo = (mouse_x >= rout.x && mouse_x <= rout.x + rout.w && mouse_y >= rout.y && mouse_y <= rout.y + rout.h);
                if (hovo) { hovered_cont_slot = 9; hovered_tip_id = cslots[9].item_id; }
                vf_ui_rect_ex(VF_UI_LAYER_MENU, rout.x, rout.y, rout.w, rout.h,
                              sl_c, acc_c, 0.0f, th->border_px, hovo ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
                vf_menu_draw_item_icon(VF_UI_LAYER_MENU, rout.x, rout.y, sq, cslots[9], tx_c);
            } else if (cinfo.type == 9u) {
                /* Stonecutter: input slot 0 + instant cut variant buttons */
                vf_rect_t rin = { top_area.x + sq * 0.5f, top_area.y + sq * 0.45f, sq, sq };
                int hov0 = (mouse_x >= rin.x && mouse_x <= rin.x + rin.w && mouse_y >= rin.y && mouse_y <= rin.y + rin.h);
                if (hov0) { hovered_cont_slot = 0; hovered_tip_id = cslots[0].item_id; }
                vf_ui_rect_ex(VF_UI_LAYER_MENU, rin.x, rin.y, rin.w, rin.h,
                              sl_c, brd_c, 0.0f, th->border_px, hov0 ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
                vf_menu_draw_item_icon(VF_UI_LAYER_MENU, rin.x, rin.y, sq, cslots[0], tx_c);
                for (int v = 0; v < (int)cinfo.cut_count; ++v) {
                    vf_rect_t vr = { top_area.x + sq * (2.2f + (float)(v % 6)), top_area.y + sq * (float)(v / 6), sq, sq };
                    int hovv = (mouse_x >= vr.x && mouse_x <= vr.x + vr.w && mouse_y >= vr.y && mouse_y <= vr.y + vr.h);
                    if (hovv) {
                        hovered_tip_id = cinfo.cut_outputs[v];
                        clicked_cont_ctrl = 1;
                        if (lmb_edge) vf_stone_cont_cut_click(v);
                    }
                    vf_ui_rect_ex(VF_UI_LAYER_MENU, vr.x, vr.y, vr.w, vr.h,
                                  hovv ? acc_c : sl_c, brd_c, 2.0f, 1.5f, VF_UI_BOX_SLOT);
                    vf_inv_slot_t vs = { cinfo.cut_outputs[v], 1u, 0u };
                    vf_menu_draw_item_icon(VF_UI_LAYER_MENU, vr.x, vr.y, sq, vs, tx_c);
                }
            } else if (cinfo.type == 14u) {
                /* Dispenser: 3x3 grid + Fire button */
                float gx = top_area.x + sq * 1.5f;
                for (int r = 0; r < 3; ++r) {
                    for (int c = 0; c < 3; ++c) {
                        int idx = r * 3 + c;
                        vf_rect_t cell = { gx + (float)c * sq, top_area.y + (float)r * sq, sq, sq };
                        int hov = (mouse_x >= cell.x && mouse_x <= cell.x + cell.w && mouse_y >= cell.y && mouse_y <= cell.y + cell.h);
                        if (hov) { hovered_cont_slot = idx; hovered_tip_id = cslots[idx].item_id; }
                        vf_ui_rect_ex(VF_UI_LAYER_MENU, cell.x, cell.y, cell.w, cell.h,
                                      sl_c, brd_c, 0.0f, th->border_px, hov ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
                        vf_menu_draw_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, cslots[idx], tx_c);
                    }
                }
                vf_rect_t fbtn = { gx + sq * 3.5f, top_area.y + sq, 138.0f, 36.0f };
                int hovf = (mouse_x >= fbtn.x && mouse_x <= fbtn.x + fbtn.w && mouse_y >= fbtn.y && mouse_y <= fbtn.y + fbtn.h);
                if (hovf) {
                    clicked_cont_ctrl = 1;
                    if (lmb_edge) vf_stone_cont_fire_dispenser();
                }
                vf_ui_rect(VF_UI_LAYER_MENU, fbtn.x, fbtn.y, fbtn.w, fbtn.h, hovf ? acc_c : sl_c, brd_c, 4.0f, 1.5f);
                vf_ui_text(VF_UI_LAYER_MENU, fbtn.x + 12.0f, fbtn.y + 10.0f, 1.75f, tx_c, "ВЫСТРЕЛИТЬ");
            } else {
                /* Hopper (5), Brewing Stand (5), Smithing (3), Beacon (1) */
                int sc = (int)cinfo.slot_count;
                float start_x = top_area.x + (top_area.w - sq * (float)sc) * 0.5f;
                for (int s = 0; s < sc; ++s) {
                    vf_rect_t cell = { start_x + (float)s * sq, top_area.y + sq * 0.45f, sq, sq };
                    int hov = (mouse_x >= cell.x && mouse_x <= cell.x + cell.w && mouse_y >= cell.y && mouse_y <= cell.y + cell.h);
                    if (hov) { hovered_cont_slot = s; hovered_tip_id = cslots[s].item_id; }
                    vf_ui_rect_ex(VF_UI_LAYER_MENU, cell.x, cell.y, cell.w, cell.h,
                                  sl_c, brd_c, 0.0f, th->border_px, hov ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
                    vf_menu_draw_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, cslots[s], tx_c);
                }
            }

            if (hovered_cont_slot >= 0) {
                clicked_cont_ctrl = 1;
                if (lmb_edge)      vf_stone_cont_click(hovered_cont_slot, 0, shift_down);
                else if (rmb_edge) vf_stone_cont_click(hovered_cont_slot, 1, shift_down);
            }

            /* Player 3x9 Backpack + 1x9 Hotbar */
            vf_rect_t hotbar_area = vf_ui_cut_bottom(&body, sq);
            (void)vf_ui_cut_bottom(&body, 10.0f);
            for (int row = 0; row < 3; ++row) {
                vf_rect_t rr = vf_ui_cut_top(&body, sq);
                for (int col = 0; col < 9; ++col) {
                    int idx = 9 + row * 9 + col;
                    vf_rect_t cell = vf_ui_cut_left(&rr, sq);
                    int hov = (mouse_x >= cell.x && mouse_x <= cell.x + cell.w && mouse_y >= cell.y && mouse_y <= cell.y + cell.h);
                    if (hov) { hovered_player_slot = idx; hovered_tip_id = inv36[idx].item_id; }
                    vf_ui_rect_ex(VF_UI_LAYER_MENU, cell.x, cell.y, cell.w, cell.h,
                                  sl_c, brd_c, 0.0f, th->border_px, hov ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
                    vf_menu_draw_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, inv36[idx], tx_c);
                }
            }
            for (int col = 0; col < 9; ++col) {
                vf_rect_t cell = vf_ui_cut_left(&hotbar_area, sq);
                int hov = (mouse_x >= cell.x && mouse_x <= cell.x + cell.w && mouse_y >= cell.y && mouse_y <= cell.y + cell.h);
                if (hov) { hovered_player_slot = col; hovered_tip_id = inv36[col].item_id; }
                vf_ui_rect_ex(VF_UI_LAYER_MENU, cell.x, cell.y, cell.w, cell.h,
                              sl_c, brd_c, 0.0f, th->border_px, hov ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
                vf_menu_draw_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, inv36[col], tx_c);
            }

            int inside_panel = (mouse_x >= win.x && mouse_x <= win.x + win.w && mouse_y >= win.y && mouse_y <= win.y + win.h);
            if (!clicked_cont_ctrl) {
                vf_stone_inv_handle_input(hovered_player_slot, inside_panel, lmb_down, rmb_down,
                                          shift_down, ctrl_down, q_edge, key_1to9, 1.0f / 60.0f);
            }
            vf_stone_inv_get_all(inv36, &cur);
            if (hovered_tip_id > 0u && cur.count == 0u) {
                vf_ui_tooltip(mouse_x + 14.0f, mouse_y - 26.0f, vf_stone_get_block_name(hovered_tip_id));
            }
            if (cur.count > 0u) {
                vf_menu_draw_item_icon(VF_UI_LAYER_POPUP, mouse_x - sq * 0.5f, mouse_y - sq * 0.5f, sq, cur, tx_c);
            }
            vf_ui_end();
            return;
        }
    }

    float sq = 50.0f * (0.85f + 0.15f * th->hud_scale);
    float sb_w = 34.0f;
    float pw = sq * 9.0f + 44.0f + sb_w;
    float ph = (s_inv_tab == 1) ? (sq * 6.0f + 158.0f) : (sq * 4.0f + 114.0f);
    vf_rect_t win = vf_ui_rect_center(pw, ph);

    uint32_t bg_c  = th_col(th->bg_r, th->bg_g, th->bg_b, th->bg_a);
    uint32_t sl_c  = th_col(th->slot_r, th->slot_g, th->slot_b, th->slot_a);
    uint32_t brd_c = th_col(th->border_r, th->border_g, th->border_b, 1.0f);
    uint32_t tx_c  = th_col(th->text_r, th->text_g, th->text_b, 1.0f);
    uint32_t acc_c = th_col(th->accent_r, th->accent_g, th->accent_b, 0.92f);

    vf_ui_rect(VF_UI_LAYER_MENU, win.x, win.y, win.w, win.h, bg_c, brd_c, th->radius, th->border_px);
    vf_rect_t body = vf_ui_rect_pad(win, 22.0f);
    vf_rect_t hdr  = vf_ui_cut_top(&body, 38.0f);
    (void)vf_ui_cut_top(&body, 6.0f);

    /* Two clean tabs: [ИНВЕНТАРЬ] | [КРЕАТИВ] */
    float tab_w = 165.0f;
    vf_rect_t t0 = { hdr.x, hdr.y, tab_w, 32.0f };
    vf_rect_t t1 = { hdr.x + tab_w + 8.0f, hdr.y, tab_w, 32.0f };
    int hov_t0 = (mouse_x >= t0.x && mouse_x <= t0.x + t0.w && mouse_y >= t0.y && mouse_y <= t0.y + t0.h);
    int hov_t1 = (mouse_x >= t1.x && mouse_x <= t1.x + t1.w && mouse_y >= t1.y && mouse_y <= t1.y + t1.h);
    if (lmb_edge && hov_t0) s_inv_tab = 0;
    if (lmb_edge && hov_t1) s_inv_tab = 1;

    vf_ui_rect(VF_UI_LAYER_MENU, t0.x, t0.y, t0.w, t0.h,
               (s_inv_tab == 0) ? acc_c : sl_c, brd_c, th->radius * 0.5f, th->border_px);
    vf_ui_text(VF_UI_LAYER_MENU, t0.x + 14.0f, t0.y + 8.0f, 2.0f, tx_c, "ИНВЕНТАРЬ");

    vf_ui_rect(VF_UI_LAYER_MENU, t1.x, t1.y, t1.w, t1.h,
               (s_inv_tab == 1) ? acc_c : sl_c, brd_c, th->radius * 0.5f, th->border_px);
    vf_ui_text(VF_UI_LAYER_MENU, t1.x + 22.0f, t1.y + 8.0f, 2.0f, tx_c, "КРЕАТИВ");
    int hov_bst = 0;
    if (s_inv_tab == 1) {
        vf_rect_t tb = { t1.x + tab_w + 10.0f, hdr.y, 122.0f, 32.0f };
        hov_bst = (mouse_x >= tb.x && mouse_x <= tb.x + tb.w && mouse_y >= tb.y && mouse_y <= tb.y + tb.h);
        if (lmb_edge && hov_bst) vf_stone_drop_all_blocks_burst();
        vf_ui_rect(VF_UI_LAYER_MENU, tb.x, tb.y, tb.w, tb.h,
                   hov_bst ? 0xE0CC3020u : 0xC08A2218u, brd_c, th->radius * 0.5f, th->border_px);
        vf_ui_text(VF_UI_LAYER_MENU, tb.x + 10.0f, tb.y + 9.0f, 1.75f, tx_c, "ВСЕ БЛОКИ!");
    }
    vf_ui_text(VF_UI_LAYER_MENU, hdr.x + hdr.w - 42.0f, hdr.y + 8.0f, 2.0f, brd_c, "[E]");

    vf_rect_t hotbar_area = vf_ui_cut_bottom(&body, sq);
    (void)vf_ui_cut_bottom(&body, 14.0f);

    vf_inv_slot_t inv36[36], cur;
    vf_stone_inv_get_all(inv36, &cur);

    static const char *names[6] = { "", "ЗЕМЛЯ", "БУЛЫЖНИК", "КАМЕНЬ", "ПЕСОК", "СВЕТОКАМЕНЬ" };
    int hovered_slot = -1;
    uint16_t hovered_cat_id = 0u;
    int clicked_ui_control = (hov_t0 || hov_t1 || hov_bst);

    if (s_inv_tab == 0) {
        /* 3x9 Backpack (slots 9..35) */
        for (int row = 0; row < 3; ++row) {
            vf_rect_t row_r = vf_ui_cut_top(&body, sq);
            for (int col = 0; col < 9; ++col) {
                int idx = 9 + row * 9 + col;
                vf_rect_t cell = vf_ui_cut_left(&row_r, sq);
                int hov = (mouse_x >= cell.x && mouse_x <= cell.x + cell.w &&
                           mouse_y >= cell.y && mouse_y <= cell.y + cell.h);
                if (hov) hovered_slot = idx;
                vf_ui_rect_ex(VF_UI_LAYER_MENU, cell.x, cell.y, cell.w, cell.h,
                              sl_c, brd_c, 0.0f, th->border_px, hov ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
                vf_menu_draw_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, inv36[idx], tx_c);
            }
        }
        g_inv_wheel_dy = 0.0f;
    } else {
        /* Scrollable Category Sub-Tabs (< [4 wide tabs] >) so labels stay crisp even with 10+ categories */
        static int s_cat_scroll = 0;
        const int TOTAL_CATS = 9;
        const int VIS_CATS   = 4;
        const int MAX_SCROLL = TOTAL_CATS - VIS_CATS;
        vf_rect_t cat_bar = vf_ui_cut_top(&body, 32.0f);
        (void)vf_ui_cut_top(&body, 6.0f);
        static const char *cat_labels[9] = { "ТВЁРДЫЕ", "ФИЗИКА", "ФОРМЫ", "СТАНКИ", "ФЛОРА", "ЖИДКОСТИ", "СВЕТ", "ИНСТРУМ.", "РЕДСТОУН" };

        int hov_bar = (mouse_x >= cat_bar.x && mouse_x <= cat_bar.x + cat_bar.w &&
                       mouse_y >= cat_bar.y && mouse_y <= cat_bar.y + cat_bar.h);
        if (hov_bar && g_inv_wheel_dy != 0.0f) {
            s_cat_scroll += (g_inv_wheel_dy > 0.0f) ? -1 : 1;
            g_inv_wheel_dy = 0.0f;
        }
        float arr_w = 28.0f;
        vf_rect_t btn_l = { cat_bar.x, cat_bar.y, arr_w, 30.0f };
        vf_rect_t btn_r = { cat_bar.x + cat_bar.w - arr_w, cat_bar.y, arr_w, 30.0f };
        int hov_l = (mouse_x >= btn_l.x && mouse_x <= btn_l.x + btn_l.w && mouse_y >= btn_l.y && mouse_y <= btn_l.y + btn_l.h);
        int hov_r = (mouse_x >= btn_r.x && mouse_x <= btn_r.x + btn_r.w && mouse_y >= btn_r.y && mouse_y <= btn_r.y + btn_r.h);
        if (hov_l || hov_r) clicked_ui_control = 1;
        if (lmb_edge && hov_l && s_cat_scroll > 0)          s_cat_scroll--;
        if (lmb_edge && hov_r && s_cat_scroll < MAX_SCROLL) s_cat_scroll++;
        if (s_cat_scroll < 0) s_cat_scroll = 0;
        if (s_cat_scroll > MAX_SCROLL) s_cat_scroll = MAX_SCROLL;

        vf_ui_rect(VF_UI_LAYER_MENU, btn_l.x, btn_l.y, btn_l.w, btn_l.h,
                   (s_cat_scroll > 0 && hov_l) ? acc_c : sl_c, brd_c, 3.0f, 1.5f);
        vf_ui_text(VF_UI_LAYER_MENU, btn_l.x + 9.0f, btn_l.y + 8.0f, 1.55f,
                   (s_cat_scroll > 0) ? tx_c : vf_ui_rgba(130, 130, 130, 200), "<");

        vf_ui_rect(VF_UI_LAYER_MENU, btn_r.x, btn_r.y, btn_r.w, btn_r.h,
                   (s_cat_scroll < MAX_SCROLL && hov_r) ? acc_c : sl_c, brd_c, 3.0f, 1.5f);
        vf_ui_text(VF_UI_LAYER_MENU, btn_r.x + 9.0f, btn_r.y + 8.0f, 1.55f,
                   (s_cat_scroll < MAX_SCROLL) ? tx_c : vf_ui_rgba(130, 130, 130, 200), ">");

        float inner_x = cat_bar.x + arr_w + 5.0f;
        float inner_w = cat_bar.w - (arr_w + 5.0f) * 2.0f;
        float cw = (inner_w - (float)(VIS_CATS - 1) * 5.0f) / (float)VIS_CATS;
        for (int vi = 0; vi < VIS_CATS; ++vi) {
            int ct = s_cat_scroll + vi;
            vf_rect_t cr = { inner_x + (float)vi * (cw + 5.0f), cat_bar.y, cw, 30.0f };
            int hov_c = (mouse_x >= cr.x && mouse_x <= cr.x + cr.w && mouse_y >= cr.y && mouse_y <= cr.y + cr.h);
            if (hov_c) clicked_ui_control = 1;
            if (lmb_edge && hov_c && s_cat_tab != ct) { s_cat_tab = ct; s_cat_row = 0; }
            vf_ui_rect(VF_UI_LAYER_MENU, cr.x, cr.y, cr.w, cr.h,
                       (s_cat_tab == ct) ? acc_c : sl_c, brd_c, 3.0f, 1.5f);
            vf_ui_text(VF_UI_LAYER_MENU, cr.x + 8.0f, cr.y + 8.0f, 1.45f, tx_c, cat_labels[ct]);
        }

        static uint16_t s_cat_ids[VF_MAX_BLOCK_DEFS];
        int total_blks = 0;
        int reg_cnt = vf_stone_get_block_count();
        for (int bid = 1; bid < reg_cnt && total_blks < (int)VF_MAX_BLOCK_DEFS; ++bid) {
            const vf_block_def_t *bd = vf_stone_get_block_def((uint16_t)bid);
            if (bd->base_block_id != 0u && bd->base_block_id != (uint16_t)bid) continue;
            uint32_t fl = bd->flags;
            int match = 0;
            if (s_cat_tab == 0)      match = (bd->category != VF_CAT_SHAPE && bd->category != VF_CAT_CONTAINER && bd->category != VF_CAT_FLORA && bd->category != VF_CAT_FLUID && bd->category != VF_CAT_TOOL && bd->category != VF_CAT_REDSTONE) && !(fl & (VF_BLK_F_GRAVITY | VF_BLK_F_FLUID | VF_BLK_F_CUSTOM_MODEL));
            else if (s_cat_tab == 1) match = ((fl & VF_BLK_F_GRAVITY) != 0u);
            else if (s_cat_tab == 2) match = (bd->category == VF_CAT_SHAPE);
            else if (s_cat_tab == 3) match = (bd->category == VF_CAT_CONTAINER);
            else if (s_cat_tab == 4) match = (bd->category == VF_CAT_FLORA);
            else if (s_cat_tab == 5) match = (bd->category == VF_CAT_FLUID || (fl & VF_BLK_F_FLUID) != 0u);
            else if (s_cat_tab == 6) match = ((fl & VF_BLK_F_EMITS_LIGHT) != 0u && !(fl & VF_BLK_F_FLUID));
            else if (s_cat_tab == 7) match = (bd->category == VF_CAT_TOOL);
            else                     match = (bd->category == VF_CAT_REDSTONE);
            if (match) s_cat_ids[total_blks++] = (uint16_t)bid;
        }
        if (total_blks < 1) { s_cat_ids[0] = 1u; total_blks = 1; }
        int total_rows = (total_blks + 8) / 9;
        int max_row = (total_rows > 5) ? (total_rows - 5) : 0;

        if (g_inv_wheel_dy != 0.0f) {
            int step = (g_inv_wheel_dy > 0.0f) ? -1 : 1;
            s_cat_row += step;
            g_inv_wheel_dy = 0.0f;
        }
        if (s_cat_row < 0) s_cat_row = 0;
        if (s_cat_row > max_row) s_cat_row = max_row;

        vf_rect_t sb_col = vf_ui_cut_right(&body, sb_w);
        (void)vf_ui_cut_right(&sb_col, 2.0f);
        vf_rect_t btn_up = { sb_col.x + 4.0f, sb_col.y, 26.0f, 34.0f };
        vf_rect_t btn_dn = { sb_col.x + 4.0f, sb_col.y + sq * 5.0f - 34.0f, 26.0f, 34.0f };
        int hov_up = (mouse_x >= btn_up.x && mouse_x <= btn_up.x + btn_up.w &&
                      mouse_y >= btn_up.y && mouse_y <= btn_up.y + btn_up.h);
        int hov_dn = (mouse_x >= btn_dn.x && mouse_x <= btn_dn.x + btn_dn.w &&
                      mouse_y >= btn_dn.y && mouse_y <= btn_dn.y + btn_dn.h);
        if (hov_up || hov_dn) clicked_ui_control = 1;
        if (lmb_edge && hov_up && s_cat_row > 0) s_cat_row -= (shift_down ? 5 : 1);
        if (lmb_edge && hov_dn && s_cat_row < max_row) s_cat_row += (shift_down ? 5 : 1);
        if (s_cat_row < 0) s_cat_row = 0;
        if (s_cat_row > max_row) s_cat_row = max_row;

        vf_ui_rect(VF_UI_LAYER_MENU, btn_up.x, btn_up.y, btn_up.w, btn_up.h, hov_up ? acc_c : sl_c, brd_c, 2.0f, 1.5f);
        vf_ui_text(VF_UI_LAYER_MENU, btn_up.x + 7.0f, btn_up.y + 8.0f, 2.0f, tx_c, "+");
        vf_ui_rect(VF_UI_LAYER_MENU, btn_dn.x, btn_dn.y, btn_dn.w, btn_dn.h, hov_dn ? acc_c : sl_c, brd_c, 2.0f, 1.5f);
        vf_ui_text(VF_UI_LAYER_MENU, btn_dn.x + 7.0f, btn_dn.y + 8.0f, 2.0f, tx_c, "-");

        float track_y = btn_up.y + btn_up.h + 4.0f;
        float track_h = (btn_dn.y - 4.0f) - track_y;
        vf_ui_rect(VF_UI_LAYER_MENU, btn_up.x + 4.0f, track_y, 18.0f, track_h, sl_c, brd_c, 2.0f, 1.0f);
        if (max_row > 0 && track_h > 24.0f) {
            float thumb_h = 26.0f;
            float frac = (float)s_cat_row / (float)max_row;
            float thumb_y = track_y + frac * (track_h - thumb_h);
            vf_ui_rect(VF_UI_LAYER_MENU, btn_up.x + 6.0f, thumb_y, 14.0f, thumb_h, acc_c, brd_c, 2.0f, 1.0f);
        }

        if (s_cat_tab == 7) {
            /* Row 0: Base wooden frames + 3 utilities */
            vf_rect_t row0 = vf_ui_cut_top(&body, sq);
            for (int col = 0; col < 9; ++col) {
                vf_rect_t cell = vf_ui_cut_left(&row0, sq);
                int hov = (mouse_x >= cell.x && mouse_x <= cell.x + cell.w &&
                           mouse_y >= cell.y && mouse_y <= cell.y + cell.h);
                vf_ui_rect_ex(VF_UI_LAYER_MENU, cell.x, cell.y, cell.w, cell.h,
                              sl_c, brd_c, 0.0f, th->border_px, hov ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
                if (col < total_blks) {
                    uint16_t bid = s_cat_ids[col];
                    vf_inv_slot_t fake = { bid, 1u, 0u };
                    vf_menu_draw_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, fake, tx_c);
                    if (hov) {
                        hovered_cat_id = bid;
                        clicked_ui_control = 1;
                        if (lmb_edge) vf_stone_inv_creative_click(bid, shift_down, 0);
                        else if (rmb_edge) vf_stone_inv_creative_click(bid, shift_down, 1);
                    }
                }
            }
            /* Compact Alloy Forge Constructor (4 classes x 8 ores, budget 256) */
            static int s_f_cls = 0;
            static uint16_t s_f_ores[8] = { 128u, 128u, 0u, 0u, 0u, 0u, 0u, 0u };
            (void)vf_ui_cut_top(&body, 4.0f);

            /* Class selector + quick presets */
            vf_rect_t cls_bar = vf_ui_cut_top(&body, 26.0f);
            static const char *cls_nm[4] = { "КИРКА", "ТОПОР", "ЛОПАТА", "МОТЫГА" };
            float cbw = (cls_bar.w - 15.0f) * 0.25f;
            for (int c = 0; c < 4; ++c) {
                vf_rect_t br = { cls_bar.x + (float)c * (cbw + 5.0f), cls_bar.y, cbw, 24.0f };
                int hov = (mouse_x >= br.x && mouse_x <= br.x + br.w && mouse_y >= br.y && mouse_y <= br.y + br.h);
                if (hov) clicked_ui_control = 1;
                if (lmb_edge && hov) s_f_cls = c;
                vf_ui_rect(VF_UI_LAYER_MENU, br.x, br.y, br.w, br.h, (s_f_cls == c) ? acc_c : sl_c, brd_c, 2.0f, 1.0f);
                vf_ui_text(VF_UI_LAYER_MENU, br.x + 8.0f, br.y + 6.0f, 1.3f, tx_c, cls_nm[c]);
            }
            (void)vf_ui_cut_top(&body, 4.0f);

            /* 8 Ores in 2 columns x 4 rows */
            static const char *ore_nm[8] = { "ЖЕЛ", "АЛМ", "НЕЗ", "КАМ", "СЕР", "ЗОЛ", "ЛАЗ", "ИНД" };
            uint32_t sum_o = 0u;
            for (int o = 0; o < 8; ++o) sum_o += s_f_ores[o];
            float col_w = (body.w - 8.0f) * 0.5f;
            for (int r = 0; r < 4; ++r) {
                vf_rect_t orow = vf_ui_cut_top(&body, 26.0f);
                for (int c = 0; c < 2; ++c) {
                    int oi = c * 4 + r;
                    float ox = orow.x + (float)c * (col_w + 8.0f);
                    float oy = orow.y;
                    vf_rect_t bm = { ox + col_w - 50.0f, oy + 1.0f, 22.0f, 22.0f };
                    vf_rect_t bp = { ox + col_w - 24.0f, oy + 1.0f, 22.0f, 22.0f };
                    int hm = (mouse_x >= bm.x && mouse_x <= bm.x + bm.w && mouse_y >= bm.y && mouse_y <= bm.y + bm.h);
                    int hp = (mouse_x >= bp.x && mouse_x <= bp.x + bp.w && mouse_y >= bp.y && mouse_y <= bp.y + bp.h);
                    if (hm || hp) clicked_ui_control = 1;
                    uint16_t step = shift_down ? 64u : 16u;
                    if (lmb_edge && hm && s_f_ores[oi] > 0u) {
                        uint16_t d = (s_f_ores[oi] > step) ? step : s_f_ores[oi];
                        s_f_ores[oi] = (uint16_t)(s_f_ores[oi] - d);
                        sum_o -= d;
                    }
                    if (lmb_edge && hp && sum_o < VF_TOOL_BUDGET) {
                        uint32_t room = VF_TOOL_BUDGET - sum_o;
                        uint16_t d = (step > room) ? (uint16_t)room : step;
                        s_f_ores[oi] = (uint16_t)(s_f_ores[oi] + d);
                        sum_o += d;
                    }
                    char obuf[32];
                    snprintf(obuf, sizeof(obuf), "%s:%3u", ore_nm[oi], (unsigned)s_f_ores[oi]);
                    vf_ui_text(VF_UI_LAYER_MENU, ox + 4.0f, oy + 5.0f, 1.35f, tx_c, obuf);
                    vf_ui_rect(VF_UI_LAYER_MENU, bm.x, bm.y, bm.w, bm.h, hm ? acc_c : sl_c, brd_c, 2.0f, 1.0f);
                    vf_ui_text(VF_UI_LAYER_MENU, bm.x + 6.0f, bm.y + 4.0f, 1.5f, tx_c, "-");
                    vf_ui_rect(VF_UI_LAYER_MENU, bp.x, bp.y, bp.w, bp.h, hp ? acc_c : sl_c, brd_c, 2.0f, 1.0f);
                    vf_ui_text(VF_UI_LAYER_MENU, bp.x + 6.0f, bp.y + 4.0f, 1.5f, tx_c, "+");
                }
            }
            (void)vf_ui_cut_top(&body, 4.0f);

            /* Live stat readout + Presets + СКОВАТЬ button */
            vf_tool_stats_t st;
            vf_tool_compute_stats(s_f_ores, &st);
            vf_rect_t st_row = vf_ui_cut_top(&body, 22.0f);
            char sbuf[128];
            snprintf(sbuf, sizeof(sbuf), "ПР:%u (x%.1f) Ж:%.1f С:%.1f СК:%.1f М:%.1f И:%u [%u/256]",
                     (unsigned)st.max_durability, (double)st.stone_mult,
                     (double)st.iron_power, (double)st.silver_power,
                     (double)st.speed_mult, (double)st.artifact_power,
                     (unsigned)st.indigo_val, (unsigned)sum_o);
            vf_ui_text(VF_UI_LAYER_MENU, st_row.x + 4.0f, st_row.y + 3.0f, 1.25f, tx_c, sbuf);

            vf_rect_t act_row = vf_ui_cut_top(&body, 30.0f);
            static const char *p_nm[3] = { "НЕЗ+КАМ", "ЖЕЛ+АЛМ", "СЕР+АЛМ" };
            static const uint16_t p_ore[3][8] = {
                {   0u,   0u,  96u, 160u,   0u,   0u,   0u, 0u },
                { 128u, 128u,   0u,   0u,   0u,   0u,   0u, 0u },
                {   0u, 128u,   0u,   0u, 128u,   0u,   0u, 0u }
            };
            float pbw = 88.0f;
            for (int pi = 0; pi < 3; ++pi) {
                vf_rect_t pr = { act_row.x + (float)pi * (pbw + 4.0f), act_row.y + 2.0f, pbw, 26.0f };
                int hp = (mouse_x >= pr.x && mouse_x <= pr.x + pr.w && mouse_y >= pr.y && mouse_y <= pr.y + pr.h);
                if (hp) clicked_ui_control = 1;
                if (lmb_edge && hp) memcpy(s_f_ores, p_ore[pi], sizeof(s_f_ores));
                vf_ui_rect(VF_UI_LAYER_MENU, pr.x, pr.y, pr.w, pr.h, hp ? acc_c : sl_c, brd_c, 2.0f, 1.0f);
                vf_ui_text(VF_UI_LAYER_MENU, pr.x + 6.0f, pr.y + 7.0f, 1.25f, tx_c, p_nm[pi]);
            }
            vf_rect_t fbtn = { act_row.x + act_row.w - 118.0f, act_row.y + 2.0f, 118.0f, 26.0f };
            int hf = (mouse_x >= fbtn.x && mouse_x <= fbtn.x + fbtn.w && mouse_y >= fbtn.y && mouse_y <= fbtn.y + fbtn.h);
            if (hf) clicked_ui_control = 1;
            if (lmb_edge && hf) vf_stone_forge_tool_to_inv(s_f_cls, s_f_ores);
            vf_ui_rect(VF_UI_LAYER_MENU, fbtn.x, fbtn.y, fbtn.w, fbtn.h, hf ? vf_ui_rgba(95, 195, 105, 255) : acc_c, brd_c, 3.0f, 1.5f);
            vf_ui_text(VF_UI_LAYER_MENU, fbtn.x + 20.0f, fbtn.y + 7.0f, 1.4f, tx_c, "СКОВАТЬ");
        } else for (int row = 0; row < 5; ++row) {
            vf_rect_t row_r = vf_ui_cut_top(&body, sq);
            for (int col = 0; col < 9; ++col) {
                int list_idx = (s_cat_row + row) * 9 + col;
                vf_rect_t cell = vf_ui_cut_left(&row_r, sq);
                int hov = (mouse_x >= cell.x && mouse_x <= cell.x + cell.w &&
                           mouse_y >= cell.y && mouse_y <= cell.y + cell.h);
                vf_ui_rect_ex(VF_UI_LAYER_MENU, cell.x, cell.y, cell.w, cell.h,
                              sl_c, brd_c, 0.0f, th->border_px, hov ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
                if (list_idx < total_blks) {
                    uint16_t bid = s_cat_ids[list_idx];
                    vf_inv_slot_t fake = { bid, 1u, 0u };
                    vf_menu_draw_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, fake, tx_c);
                    if (hov) {
                        hovered_cat_id = bid;
                        clicked_ui_control = 1;
                        if (lmb_edge) vf_stone_inv_creative_click(bid, shift_down, 0);
                        else if (rmb_edge) vf_stone_inv_creative_click(bid, shift_down, 1);
                    }
                }
            }
        }
    }

    /* 1x9 Hotbar (slots 0..8) */
    for (int col = 0; col < 9; ++col) {
        vf_rect_t cell = vf_ui_cut_left(&hotbar_area, sq);
        int hov = (mouse_x >= cell.x && mouse_x <= cell.x + cell.w &&
                   mouse_y >= cell.y && mouse_y <= cell.y + cell.h);
        if (hov) hovered_slot = col;
        vf_ui_rect_ex(VF_UI_LAYER_MENU, cell.x, cell.y, cell.w, cell.h,
                      sl_c, brd_c, 0.0f, th->border_px, hov ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
        vf_menu_draw_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, inv36[col], tx_c);
    }

    /* Trash [X] button next to hotbar in BOTH Inventory & Creative tabs (Shift+LMB clears all) */
    {
        vf_rect_t trash = { hotbar_area.x + 6.0f, hotbar_area.y + 6.0f, 26.0f, sq - 12.0f };
        int hov_tr = (mouse_x >= trash.x && mouse_x <= trash.x + trash.w &&
                      mouse_y >= trash.y && mouse_y <= trash.y + trash.h);
        if (hov_tr) clicked_ui_control = 1;
        if (lmb_edge && hov_tr) {
            if (shift_down) vf_stone_inv_clear_all();
            else            vf_stone_inv_clear_cursor();
        }
        uint32_t tr_bg = hov_tr ? 0xD0B02020u : 0xB0601818u;
        vf_ui_rect(VF_UI_LAYER_MENU, trash.x, trash.y, trash.w, trash.h, tr_bg, brd_c, 3.0f, 1.5f);
        vf_ui_text(VF_UI_LAYER_MENU, trash.x + 7.0f, trash.y + (trash.h - 14.0f) * 0.5f, 2.0f, tx_c, "X");
    }

    int inside_panel = (mouse_x >= win.x && mouse_x <= win.x + win.w &&
                        mouse_y >= win.y && mouse_y <= win.y + win.h);
    if (!clicked_ui_control) {
        vf_stone_inv_handle_input(hovered_slot, inside_panel, lmb_down, rmb_down,
                                  shift_down, ctrl_down, q_edge, key_1to9, 1.0f / 60.0f);
    }
    vf_stone_inv_get_all(inv36, &cur);

    if (hovered_cat_id > 0u && cur.count == 0u) {
        const char *tip = (hovered_cat_id < 6u) ? names[hovered_cat_id] : vf_stone_get_block_name(hovered_cat_id);
        vf_ui_tooltip(mouse_x + 14.0f, mouse_y - 26.0f, tip);
    } else if (hovered_slot >= 0 && cur.count == 0 && inv36[hovered_slot].count > 0 && inv36[hovered_slot].item_id > 0) {
        uint16_t hid = inv36[hovered_slot].item_id;
        const char *tip = (hid < 6u) ? names[hid] : vf_stone_get_block_name(hid);
        vf_ui_tooltip(mouse_x + 14.0f, mouse_y - 26.0f, tip);
    }

    /* Dragged item on cursor in POPUP layer */
    if (cur.count > 0) {
        vf_menu_draw_item_icon(VF_UI_LAYER_POPUP, mouse_x - sq * 0.5f, mouse_y - sq * 0.5f, sq, cur, tx_c);
    }

    vf_ui_end();
}
