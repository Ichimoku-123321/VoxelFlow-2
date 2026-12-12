#include "vf_menu_internal.h"
#include "vf_world_internal.h"
#include "vf_subspace.h"

void vf_menu_draw_hud(int fb_w, int fb_h, int fps, float x, float y, float z, int sections, int gl_ok, int sel_slot) {
    if (fb_w <= 0 || fb_h <= 0) return;
    vf_ui_theme_t *th = vf_ui_get_theme();
    float sc = th->hud_scale;
    float fw = (float)fb_w, fh = (float)fb_h;

    vf_ui_begin(fb_w, fb_h, -1.0f, -1.0f, 0, 0.0f, 1.0f / 60.0f);

    uint32_t bg_c  = th_col(th->bg_r, th->bg_g, th->bg_b, th->bg_a * 0.88f);
    uint32_t sl_c  = th_col(th->slot_r, th->slot_g, th->slot_b, th->slot_a);
    uint32_t acc_c = th_col(th->accent_r, th->accent_g, th->accent_b, 0.94f);
    uint32_t brd_c = th_col(th->border_r, th->border_g, th->border_b, 1.0f);
    uint32_t tx_c  = th_col(th->text_r, th->text_g, th->text_b, 1.0f);
    uint32_t ch_c  = th_col(th->crosshair_r, th->crosshair_g, th->crosshair_b, th->crosshair_a);

    /* Top-left telemetry card */
    vf_ui_rect(VF_UI_LAYER_HUD, 14.0f, 14.0f, 500.0f * sc, 82.0f * sc, bg_c, brd_c, th->radius, th->border_px);
    char l1[96], l2[96];
    (void)gl_ok;
    snprintf(l1, sizeof(l1), "FPS:%d  SEC:%d  [%s]", fps, sections, vf_stone_is_creative() ? "КРЕАТИВ" : "ВЫЖИВАНИЕ");
    snprintf(l2, sizeof(l2), "X:%.1f  Y:%.1f  Z:%.1f", x, y, z);
    vf_ui_text(VF_UI_LAYER_HUD, 26.0f, 24.0f, 2.8f * sc, brd_c, l1);
    vf_ui_text(VF_UI_LAYER_HUD, 26.0f, 24.0f + 34.0f * sc, 2.8f * sc, tx_c, l2);

    /* Pure Vulkan HUD crosshair */
    float cx = fw * 0.5f, cy = fh * 0.5f, cr = th->crosshair_px;
    vf_ui_rect_ex(VF_UI_LAYER_HUD, cx - cr, cy - 1.5f, cr * 2.0f, 3.0f, ch_c, 0u, 0.0f, 0.0f, VF_UI_BOX_CROSSHAIR);
    vf_ui_rect_ex(VF_UI_LAYER_HUD, cx - 1.5f, cy - cr, 3.0f, cr * 2.0f, ch_c, 0u, 0.0f, 0.0f, VF_UI_BOX_CROSSHAIR);
    float mprog = vf_stone_get_mine_progress();
    if (mprog > 0.005f) {
        float bw = 44.0f * sc, bh = 5.0f * sc;
        vf_ui_rect(VF_UI_LAYER_HUD, cx - bw * 0.5f, cy + cr + 8.0f, bw, bh, 0xC0181818u, brd_c, 2.0f, 1.0f);
        vf_ui_rect(VF_UI_LAYER_HUD, cx - bw * 0.5f + 1.0f, cy + cr + 9.0f, (bw - 2.0f) * mprog, bh - 2.0f, acc_c, 0u, 1.0f, 0.0f);
    }

    /* 9-slot Minecraft-style square 3D-bevel hotbar */
    (void)acc_c;
    vf_inv_slot_t inv36[36];
    vf_stone_inv_get_all(inv36, NULL);
    float sq = 46.0f * sc;
    float total_w = sq * 9.0f;
    float hx = cx - total_w * 0.5f, hy = fh - sq - 18.0f;
    static const float item_cols[4][3] = {
        { 0.0f, 0.0f, 0.0f },
        { 0.52f, 0.37f, 0.26f },
        { 0.45f, 0.45f, 0.48f },
        { 0.55f, 0.55f, 0.58f }
    };
    for (int i = 0; i < 9; ++i) {
        float sx = hx + (float)i * sq;
        int active = (sel_slot == i);
        vf_ui_rect_ex(VF_UI_LAYER_HUD, sx, hy, sq, sq, sl_c, brd_c, 0.0f, th->border_px,
                      active ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
        vf_inv_slot_t s = inv36[i];
        (void)item_cols;
        if (s.count > 0 && s.item_id > 0 && (int)s.item_id < vf_stone_get_block_count()) {
            const vf_block_def_t *def = vf_stone_get_block_def(s.item_id);
            uint32_t bmode = ui_item_box_mode(def);
            if (bmode == VF_UI_BOX_ICON) {
                float pad = sq * 0.16f;
                uint16_t icon_tex = (def->category == VF_CAT_CONTAINER && def->orient_mode == VF_SHAPE_HOPPER)
                                  ? 1197u : vf_stone_get_tool_tex(s.item_id, s.flags);
                vf_ui_rect_ex(VF_UI_LAYER_HUD, sx + pad, hy + pad, sq - pad * 2.0f, sq - pad * 2.0f,
                              vf_ui_rgba(255, 255, 255, 255), 0u, (float)icon_tex, 0.0f, VF_UI_BOX_ICON);
            } else {
                float pad = sq * 0.10f;
                vf_ui_rect_ex(VF_UI_LAYER_HUD, sx + pad, hy + pad, sq - pad * 2.0f, sq - pad * 2.0f,
                              vf_ui_rgba(255, 255, 255, 255), (uint32_t)def->tex_faces[2],
                              (float)def->tex_faces[4], (float)def->tex_faces[0], bmode);
            }
            if (s.count > 1) {
                char cbuf[8];
                snprintf(cbuf, sizeof(cbuf), "%u", (unsigned)s.count);
                vf_ui_text(VF_UI_LAYER_HUD, sx + sq - 20.0f * sc, hy + sq - 16.0f * sc, 1.4f * sc, tx_c, cbuf);
            }
            {
                uint32_t dcur = 0u, dmax = 0u;
                if (vf_stone_get_tool_dura(s.item_id, s.flags, &dcur, &dmax) && dmax > 0u) {
                    float frac = (float)dcur / (float)dmax;
                    if (frac < 0.0f) frac = 0.0f;
                    if (frac > 1.0f) frac = 1.0f;
                    float bw = sq - 10.0f * sc;
                    float bh = 4.0f * sc;
                    float bx = sx + 5.0f * sc;
                    float by = hy + sq - 7.0f * sc;
                    uint32_t col = (frac > 0.5f) ? vf_ui_rgba(80, 230, 90, 255)
                                 : ((frac > 0.2f) ? vf_ui_rgba(240, 200, 50, 255) : vf_ui_rgba(235, 65, 55, 255));
                    vf_ui_rect(VF_UI_LAYER_HUD, bx, by, bw, bh, vf_ui_rgba(20, 20, 24, 220), 0u, 0.0f, 0.0f);
                    vf_ui_rect(VF_UI_LAYER_HUD, bx, by, bw * frac, bh, col, 0u, 0.0f, 0.0f);
                }
            }
        }
    }
    if (sel_slot >= 0 && sel_slot < 9 && inv36[sel_slot].count > 0 && inv36[sel_slot].item_id > 0) {
        char tlbl[96];
        vf_stone_get_tool_label(inv36[sel_slot].item_id, inv36[sel_slot].flags, tlbl, (int)sizeof(tlbl));
        if (tlbl[0]) {
            char label[128];
            snprintf(label, sizeof(label), "%s  ([ / ])", tlbl);
            float tw = (float)menu_utf8_len(label) * 6.0f * 1.5f * sc;
            vf_ui_text(VF_UI_LAYER_HUD, cx - tw * 0.5f, hy - 22.0f * sc, 1.5f * sc, tx_c, label);
        }
    }

    {
        float badge_y = hy - 48.0f * sc;
        char rs_hud[160];
        if (vf_stone_get_look_rs_hud(rs_hud, (int)sizeof(rs_hud))) {
            float rw = (float)menu_utf8_len(rs_hud) * 6.0f * 1.45f * sc;
            float rx = cx - rw * 0.5f;
            vf_ui_rect(VF_UI_LAYER_HUD, rx - 10.0f * sc, badge_y - 4.0f * sc, rw + 20.0f * sc, 22.0f * sc,
                       vf_ui_rgba(16, 18, 24, 195), vf_ui_rgba(195, 72, 48, 220), 4.0f * sc, 1.0f);
            vf_ui_text(VF_UI_LAYER_HUD, rx, badge_y, 1.45f * sc, vf_ui_rgba(245, 220, 125, 255), rs_hud);
            badge_y -= 26.0f * sc;
        }
        if (g_hit_valid && g_hit_body_id > 0u && g_hit_body_id < VF_BODY_MAX &&
            (g_bodies.flags[g_hit_body_id] & VF_BODY_F_ACTIVE)) {
            uint8_t bf = g_bodies.flags[g_hit_body_id];
            const char *st = (bf & VF_BODY_F_DRYDOCK) ? "DRYDOCK"
                           : (bf & VF_BODY_F_LOCKED)  ? "LOCKED"
                           : (bf & VF_BODY_F_COUPLED) ? "COUPLED" : "FREE";
            char bhud[64];
            snprintf(bhud, sizeof(bhud), "BODY #%u [%s]", (unsigned)g_hit_body_id, st);
            float bw = (float)menu_utf8_len(bhud) * 6.0f * 1.45f * sc;
            float bx = cx - bw * 0.5f;
            vf_ui_rect(VF_UI_LAYER_HUD, bx - 10.0f * sc, badge_y - 4.0f * sc, bw + 20.0f * sc, 22.0f * sc,
                       vf_ui_rgba(18, 18, 20, 215), vf_ui_rgba(212, 175, 55, 235), 0.0f, 1.5f);
            vf_ui_text(VF_UI_LAYER_HUD, bx, badge_y, 1.45f * sc, vf_ui_rgba(212, 175, 55, 255), bhud);
        }
    }

    vf_ui_end();
}

void vf_menu_draw_dev_tilde(int fb_w, int fb_h, float mouse_x, float mouse_y, int mouse_down,
                            float *io_time_u, float *io_time_scale)
{
    if (fb_w <= 0 || fb_h <= 0 || !io_time_u || !io_time_scale) return;
    vf_ui_theme_t *th = vf_ui_get_theme();
    vf_ui_begin(fb_w, fb_h, mouse_x, mouse_y, mouse_down, 0.0f, 1.0f / 60.0f);

    float pw = 560.0f, ph = 410.0f;
    float px = ((float)fb_w - pw) * 0.5f, py = ((float)fb_h - ph) * 0.5f;
    uint32_t bg_c  = th_col(th->bg_r, th->bg_g, th->bg_b, th->bg_a);
    uint32_t brd_c = th_col(th->border_r, th->border_g, th->border_b, 1.0f);
    uint32_t tx_c  = th_col(th->text_r, th->text_g, th->text_b, 1.0f);

    vf_ui_rect(VF_UI_LAYER_MENU, px, py, pw, ph, bg_c, brd_c, th->radius, th->border_px);
    vf_ui_text(VF_UI_LAYER_MENU, px + 22.0f, py + 20.0f, 3.0f, brd_c, "VOXELFLOW DEV [~]");

    float u = *io_time_u;
    int total_min = (int)(u * 60.0f) % 60;
    int sec_rem   = (int)(u * 3600.0f) % 60;
    const char *phase_str = (u < 0.04f || u > 0.95f) ? "DAWN"
                          : (u < 0.62f) ? "DAY 40M"
                          : (u < 0.70f) ? "DUSK"
                          : "NIGHT 20M";

    char tbuf[64];
    snprintf(tbuf, sizeof(tbuf), "TIME %02d:%02d  [%s]  X%.0f", total_min, sec_rem, phase_str, *io_time_scale);
    vf_ui_text(VF_UI_LAYER_MENU, px + 22.0f, py + 60.0f, 2.5f, tx_c, tbuf);

    float sx = px + 24.0f, sw = pw - 48.0f;
    vf_ui_slider(VF_UI_LAYER_MENU, vf_ui_id("dev_time_sl"), sx, py + 100.0f, sw, 28.0f,
                 io_time_u, 0.0f, 0.999f, NULL);

    static const char *p_names[4] = { "DAWN", "NOON", "DUSK", "NIGHT" };
    static const float p_vals[4]  = { 0.005f, 0.3333f, 0.660f, 0.8333f };
    float bw = (sw - 30.0f) * 0.25f;
    for (int i = 0; i < 4; ++i) {
        char idb[16];
        snprintf(idb, sizeof(idb), "dev_p_%d", i);
        if (vf_ui_button(VF_UI_LAYER_MENU, vf_ui_id(idb), sx + (float)i * (bw + 10.0f), py + 144.0f, bw, 38.0f, p_names[i])) {
            *io_time_u = p_vals[i];
        }
    }

    static const char *s_names[3] = { "1X", "60X", "300X" };
    static const float s_vals[3]  = { 1.0f, 60.0f, 300.0f };
    float sbw = (sw - 20.0f) / 3.0f;
    for (int i = 0; i < 3; ++i) {
        char idb[16];
        snprintf(idb, sizeof(idb), "dev_s_%d", i);
        int active = (*io_time_scale > s_vals[i] - 0.5f && *io_time_scale < s_vals[i] + 0.5f);
        if (vf_ui_button_ex(VF_UI_LAYER_MENU, vf_ui_id(idb), sx + (float)i * (sbw + 10.0f), py + 194.0f, sbw, 38.0f, s_names[i], active, 0)) {
            *io_time_scale = s_vals[i];
        }
    }

    int is_cr = vf_stone_is_creative();
    if (vf_ui_button_ex(VF_UI_LAYER_MENU, vf_ui_id("dev_mode_btn"), sx, py + 250.0f, sw, 38.0f,
                        is_cr ? "РЕЖИМ: КРЕАТИВ  [КЛИК -> ВЫЖИВАНИЕ]" : "РЕЖИМ: ВЫЖИВАНИЕ  [КЛИК -> КРЕАТИВ]",
                        is_cr, 0)) {
        vf_stone_toggle_creative();
    }
    if (vf_ui_button_ex(VF_UI_LAYER_MENU, vf_ui_id("dev_burst_btn"), sx, py + 298.0f, sw, 38.0f,
                        "КРАШ-ТЕСТ: ВЫКИНУТЬ ВСЕ БЛОКИ (СТАКАМИ)", 0, 0)) {
        vf_stone_drop_all_blocks_burst();
    }
    vf_ui_button_ex(VF_UI_LAYER_MENU, vf_ui_id("dev_l_2"), sx, py + 346.0f, sw, 36.0f, "SPAWN MOB / COMBAT AI [LOCKED]", 0, 1);

    vf_ui_end();
}


