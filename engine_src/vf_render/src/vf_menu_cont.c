#include "vf_menu_internal.h"

int vf_menu_draw_container_ui(float mouse_x, float mouse_y, int lmb_down, int rmb_down, int lmb_edge, int rmb_edge, int shift_down, int ctrl_down, int q_edge, int key_1to9) {
    vf_ui_theme_t *th = vf_ui_get_theme();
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
            return 1;
        }
    }
    return 0;
}
