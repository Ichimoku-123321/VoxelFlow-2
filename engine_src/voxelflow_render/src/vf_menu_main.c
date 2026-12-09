#include "vf_menu_internal.h"

static int g_menu_page  = 0;   /* 0 = Main, 1 = Settings */
static int g_set_tab    = 0;   /* 0 = HUD, 1 = Presets */
static int g_col_target = 0;   /* 0=BG, 1=ACCENT, 2=BORDER, 3=TEXT, 4=CROSSHAIR */
static int g_cfg_loaded = 0;

float g_scroll_y      = 0.0f;
float g_inv_wheel_dy  = 0.0f;
char  g_cfg_path[512] = "voxelflow_ui.cfg";

void vf_menu_add_scroll(float dy) {
    g_scroll_y -= dy * 28.0f;
    if (g_scroll_y < 0.0f) g_scroll_y = 0.0f;
    g_inv_wheel_dy += dy;
}

int vf_menu_get_fps_limit(void) {
    return vf_ui_get_theme()->fps_limit;
}

void vf_menu_set_ui_cfg_path(const char *path) {
    if (!path || !path[0]) return;
    snprintf(g_cfg_path, sizeof(g_cfg_path), "%s", path);
    if (!g_cfg_loaded) {
        vf_ui_load_theme(g_cfg_path);
        vf_vk_set_vsync(vf_ui_get_theme()->vsync);
        g_cfg_loaded = 1;
    }
}

int vf_menu_render_main_menu(int fb_w, int fb_h, float mouse_x, float mouse_y, int mouse_down) {
    if (fb_w <= 0 || fb_h <= 0) return 0;
    if (!g_cfg_loaded) {
        vf_ui_load_theme(g_cfg_path);
        g_cfg_loaded = 1;
    }

    vf_ui_theme_t *th = vf_ui_get_theme();

    vf_ui_begin(fb_w, fb_h, mouse_x, mouse_y, mouse_down, 0.0f, 1.0f / 60.0f);

    float fw = (float)fb_w, fh = (float)fb_h;
    /* Legendary Minecraft tiled dirt background */
    vf_ui_rect_ex(VF_UI_LAYER_HUD, 0.0f, 0.0f, fw, fh,
                  vf_ui_rgba(72, 72, 72, 255), 0u, 0.0f, 0.0f, VF_UI_BOX_TILED_BG);
    float cx = fw * 0.5f, cy = fh * 0.5f;
    uint32_t bg_c  = th_col(th->bg_r, th->bg_g, th->bg_b, th->bg_a);
    uint32_t brd_c = th_col(th->border_r, th->border_g, th->border_b, 1.0f);
    uint32_t tx_c  = th_col(th->text_r, th->text_g, th->text_b, 1.0f);

    int ret = 0;
    if (g_menu_page == 0) {
        float pw = 460.0f, ph = 340.0f;
        float px = cx - pw * 0.5f, py = cy - ph * 0.5f;
        vf_ui_rect(VF_UI_LAYER_MENU, px, py, pw, ph, bg_c, brd_c, th->radius, th->border_px);
        vf_ui_text(VF_UI_LAYER_MENU, cx - 135.0f, py + 34.0f, 5.0f, brd_c, "VOXELFLOW");

        float bw = 340.0f, bh = 52.0f, bx = cx - bw * 0.5f;
        if (vf_ui_button(VF_UI_LAYER_MENU, vf_ui_id("m_play"), bx, py + 112.0f, bw, bh, "ИГРАТЬ")) {
            ret = 2;
        }
        if (vf_ui_button(VF_UI_LAYER_MENU, vf_ui_id("m_set"), bx, py + 178.0f, bw, bh, "НАСТРОЙКИ")) {
            g_menu_page = 1;
        }
        if (vf_ui_button(VF_UI_LAYER_MENU, vf_ui_id("m_exit"), bx, py + 244.0f, bw, bh, "ВЫХОД")) {
            ret = 1;
        }
    } else {
        float pw = vf_ui_vw(0.82f), ph = vf_ui_vh(0.80f);
        if (pw < 640.0f) pw = 640.0f;
        if (pw > 960.0f) pw = 960.0f;
        if (pw > fw - 24.0f) pw = fw - 24.0f;
        if (ph < 480.0f) ph = 480.0f;
        if (ph > 560.0f) ph = 560.0f;
        if (ph > fh - 24.0f) ph = fh - 24.0f;
        vf_rect_t win_r = vf_ui_rect_center(pw, ph);
        float px = win_r.x, py = win_r.y;
        (void)vf_ui_cut_top(&win_r, 64.0f);
        vf_rect_t inner = vf_ui_rect_pad(win_r, 12.0f);
        (void)inner;
        vf_ui_rect(VF_UI_LAYER_MENU, px, py, pw, ph, bg_c, brd_c, th->radius, th->border_px);
        vf_ui_text(VF_UI_LAYER_MENU, px + 24.0f, py + 22.0f, 3.0f, brd_c, "НАСТРОЙКИ HUD");

        /* Left sidebar tabs */
        float lx = px + 20.0f, lw = 165.0f;
        if (vf_ui_button_ex(VF_UI_LAYER_MENU, vf_ui_id("t_hud"), lx, py + 72.0f, lw, 44.0f, "HUD", g_set_tab == 0, 0)) {
            g_set_tab = 0;
        }
        if (vf_ui_button_ex(VF_UI_LAYER_MENU, vf_ui_id("t_pre"), lx, py + 126.0f, lw, 44.0f, "ПРЕСЕТЫ", g_set_tab == 1, 0)) {
            g_set_tab = 1;
        }
        if (vf_ui_button_ex(VF_UI_LAYER_MENU, vf_ui_id("t_vid"), lx, py + 180.0f, lw, 44.0f, "ВИДЕО", g_set_tab == 2, 0)) {
            g_set_tab = 2;
        }
        if (vf_ui_button(VF_UI_LAYER_MENU, vf_ui_id("t_back"), lx, py + ph - 64.0f, lw, 44.0f, "НАЗАД")) {
            g_menu_page = 0;
        }

        /* Center content area + Right Live Preview column */
        float prev_w = 245.0f;
        float rx = lx + lw + 16.0f, ry = py + 72.0f;
        float rw = pw - (rx - px) - prev_w - 34.0f, rh = ph - 92.0f;
        vf_ui_rect(VF_UI_LAYER_MENU, rx, ry, rw, rh, th_col(th->slot_r, th->slot_g, th->slot_b, 0.35f),
                   brd_c, th->radius, 1.0f);

        vf_ui_push_clip(rx + 4.0f, ry + 4.0f, rw - 8.0f, rh - 8.0f);
        if (g_set_tab == 2) {
            float bx = rx + 18.0f, bw = rw - 36.0f;
            if (vf_ui_button_ex(VF_UI_LAYER_MENU, vf_ui_id("v_vsync"), bx, ry + 20.0f, bw, 46.0f,
                                th->vsync ? "V-SYNC: ВКЛ" : "V-SYNC: ВЫКЛ", th->vsync, 0)) {
                th->vsync = !th->vsync;
                vf_vk_set_vsync(th->vsync);
                vf_ui_save_theme(g_cfg_path);
            }

            float fps_f = (float)th->fps_limit;
            char fbuf[32];
            if (th->fps_limit <= 0) snprintf(fbuf, sizeof(fbuf), "БЕЗЛИМИТ");
            else snprintf(fbuf, sizeof(fbuf), "%d FPS", th->fps_limit);
            vf_ui_text(VF_UI_LAYER_MENU, bx, ry + 84.0f, 2.0f, tx_c, "ЛИМИТ FPS:");
            vf_ui_text(VF_UI_LAYER_MENU, bx + 150.0f, ry + 84.0f, 2.0f, brd_c, fbuf);
            if (vf_ui_slider(VF_UI_LAYER_MENU, vf_ui_id("v_fps"), bx, ry + 114.0f, bw, 28.0f, &fps_f, 0.0f, 240.0f, fbuf)) {
                int snapped = ((int)(fps_f + 5.0f) / 10) * 10;
                if (snapped > 0 && snapped < 30) snapped = 30;
                if (snapped > 240) snapped = 240;
                th->fps_limit = snapped;
                vf_ui_save_theme(g_cfg_path);
            }
            vf_ui_text(VF_UI_LAYER_MENU, bx, ry + 158.0f, 1.8f, tx_c, "0 = БЕЗЛИМИТ (ВЫКЛ V-SYNC)");
            vf_ui_text(VF_UI_LAYER_MENU, bx, ry + 184.0f, 1.8f, tx_c, "СИМУЛЯЦИЯ: 64 TPS (FIXED)");
            {
                int dsh = vf_stone_get_dyn_light_shift();
                char lbuf[48];
                snprintf(lbuf, sizeof(lbuf), "ДИН. ОГНИ (2^%d): %u", dsh, (unsigned)(1u << (uint32_t)dsh));
                vf_ui_text(VF_UI_LAYER_MENU, bx, ry + 224.0f, 1.9f, tx_c, lbuf);
                float btn_w = (bw - 12.0f) * 0.5f;
                if (vf_ui_button(VF_UI_LAYER_MENU, vf_ui_id("v_dl_dn"), bx, ry + 254.0f, btn_w, 40.0f, "- ( / 2 )")) {
                    vf_stone_set_dyn_light_shift(dsh - 1);
                }
                if (vf_ui_button(VF_UI_LAYER_MENU, vf_ui_id("v_dl_up"), bx + btn_w + 12.0f, ry + 254.0f, btn_w, 40.0f, "+ ( * 2 )")) {
                    vf_stone_set_dyn_light_shift(dsh + 1);
                }
            }
        } else if (g_set_tab == 1) {
            float bx = rx + 18.0f, bw = rw - 36.0f;
            if (vf_ui_button(VF_UI_LAYER_MENU, vf_ui_id("p_vf"), bx, ry + 20.0f, bw, 46.0f, "ПРЕСЕТ: VOXELFLOW")) {
                vf_ui_apply_preset(VF_UI_THEME_VOXELFLOW);
            }
            if (vf_ui_button(VF_UI_LAYER_MENU, vf_ui_id("p_van"), bx, ry + 78.0f, bw, 46.0f, "ПРЕСЕТ: VANILLA")) {
                vf_ui_apply_preset(VF_UI_THEME_VANILLA);
            }
            if (vf_ui_button(VF_UI_LAYER_MENU, vf_ui_id("p_save"), bx, ry + 148.0f, bw, 46.0f, "СОХРАНИТЬ В ФАЙЛ")) {
                vf_ui_save_theme(g_cfg_path);
            }
            if (vf_ui_button(VF_UI_LAYER_MENU, vf_ui_id("p_load"), bx, ry + 206.0f, bw, 46.0f, "ЗАГРУЗИТЬ ИЗ ФАЙЛА")) {
                vf_ui_load_theme(g_cfg_path);
                vf_vk_set_vsync(th->vsync);
            }
            vf_ui_text(VF_UI_LAYER_MENU, bx, ry + 276.0f, 2.0f, tx_c, "ФАЙЛ: VOXELFLOW_UI.CFG");
        } else {
            /* Top row: Kawase Blur + 5 Color Target tabs */
            if (vf_ui_button_ex(VF_UI_LAYER_MENU, vf_ui_id("h_blur"), rx + 12.0f, ry + 10.0f, rw - 24.0f, 34.0f,
                                th->blur_enabled ? "KAWASE BLUR: ВКЛ" : "KAWASE BLUR: ВЫКЛ", th->blur_enabled, 0)) {
                th->blur_enabled = !th->blur_enabled;
            }

            static const char *t_names[5] = { "ФОН", "АКЦЕНТ", "РАМКА", "ТЕКСТ", "ПРИЦЕЛ" };
            float tw = (rw - 24.0f - 24.0f) / 5.0f;
            for (int t = 0; t < 5; ++t) {
                char idb[16];
                snprintf(idb, sizeof(idb), "ct_%d", t);
                if (vf_ui_button_ex(VF_UI_LAYER_MENU, vf_ui_id(idb), rx + 12.0f + (float)t * (tw + 6.0f),
                                    ry + 50.0f, tw, 32.0f, t_names[t], g_col_target == t, 0)) {
                    g_col_target = t;
                }
            }

            float *cr_p = &th->bg_r, *cg_p = &th->bg_g, *cb_p = &th->bg_b, *ca_p = &th->bg_a;
            if (g_col_target == 1)      { cr_p = &th->accent_r;    cg_p = &th->accent_g;    cb_p = &th->accent_b;    ca_p = NULL; }
            else if (g_col_target == 2) { cr_p = &th->border_r;    cg_p = &th->border_g;    cb_p = &th->border_b;    ca_p = NULL; }
            else if (g_col_target == 3) { cr_p = &th->text_r;      cg_p = &th->text_g;      cb_p = &th->text_b;      ca_p = NULL; }
            else if (g_col_target == 4) { cr_p = &th->crosshair_r; cg_p = &th->crosshair_g; cb_p = &th->crosshair_b; ca_p = &th->crosshair_a; }

            /* HSV Color Wheel + SV Diamond */
            float wh_sz = 196.0f;
            vf_ui_color_wheel(VF_UI_LAYER_MENU, vf_ui_id("hsv_wheel"), rx + 16.0f, ry + 92.0f, wh_sz, cr_p, cg_p, cb_p);

            /* Swatch + RGB/Alpha next to wheel */
            float sx = rx + 26.0f + wh_sz, sw = rw - 38.0f - wh_sz;
            vf_ui_rect(VF_UI_LAYER_MENU, sx, ry + 98.0f, sw, 36.0f,
                       th_col(*cr_p, *cg_p, *cb_p, ca_p ? *ca_p : 1.0f), brd_c, th->radius * 0.5f, 1.5f);
            char rgb_txt[48];
            snprintf(rgb_txt, sizeof(rgb_txt), "R:%d G:%d B:%d", ftou8(*cr_p), ftou8(*cg_p), ftou8(*cb_p));
            vf_ui_text(VF_UI_LAYER_MENU, sx, ry + 146.0f, 1.8f, tx_c, rgb_txt);
            if (ca_p) {
                char abuf[16];
                snprintf(abuf, sizeof(abuf), "A: %.2f", *ca_p);
                vf_ui_text(VF_UI_LAYER_MENU, sx, ry + 178.0f, 2.0f, tx_c, abuf);
                vf_ui_slider(VF_UI_LAYER_MENU, vf_ui_id("sl_alpha"), sx, ry + 202.0f, sw, 26.0f, ca_p, 0.15f, 1.0f, NULL);
            }

            /* Scrollable geometry sliders below wheel */
            struct { const char *lbl; float *ptr; float lo; float hi; } items[] = {
                { "РАДИУС",  &th->radius,       0.0f, 14.0f },
                { "РАМКА",   &th->border_px,    0.0f, 4.0f  },
                { "МАСШТАБ", &th->hud_scale,    0.7f, 1.5f  },
                { "ПРИЦЕЛ",  &th->crosshair_px, 4.0f, 18.0f }
            };
            uint32_t total = 4u;
            float row_h = 34.0f;
            float list_y = ry + 296.0f, list_h = rh - 304.0f;
            float max_s = (float)total * row_h - list_h;
            if (max_s < 0.0f) max_s = 0.0f;
            if (g_scroll_y > max_s) g_scroll_y = max_s;

            vf_ui_push_clip(rx + 8.0f, list_y, rw - 16.0f, list_h);
            uint32_t first = 0, last = 0;
            vf_ui_scroll_visible_range(g_scroll_y, list_h, row_h, total, &first, &last);
            float lbl_w = 112.0f, val_w = 52.0f;
            float sl_x = rx + 14.0f + lbl_w, sl_w = rw - 32.0f - lbl_w - val_w;
            for (uint32_t i = first; i < last; ++i) {
                float iy = list_y + 2.0f + (float)i * row_h - g_scroll_y;
                char idbuf[32], vbuf[16];
                snprintf(idbuf, sizeof(idbuf), "geo_sl_%u", i);
                snprintf(vbuf, sizeof(vbuf), "%.2f", *items[i].ptr);
                vf_ui_text(VF_UI_LAYER_MENU, rx + 14.0f, iy + 6.0f, 2.0f, tx_c, items[i].lbl);
                vf_ui_slider(VF_UI_LAYER_MENU, vf_ui_id(idbuf), sl_x, iy + 2.0f, sl_w, 24.0f,
                             items[i].ptr, items[i].lo, items[i].hi, NULL);
                vf_ui_text(VF_UI_LAYER_MENU, sl_x + sl_w + 8.0f, iy + 6.0f, 2.0f, brd_c, vbuf);
            }
            vf_ui_pop_clip();
        }
        vf_ui_pop_clip();

        /* Right column: LIVE HUD PREVIEW */
        float vx = rx + rw + 14.0f, vy = ry, vh = rh;
        uint32_t sl_c  = th_col(th->slot_r, th->slot_g, th->slot_b, th->slot_a);
        uint32_t ch_c  = th_col(th->crosshair_r, th->crosshair_g, th->crosshair_b, th->crosshair_a);
        vf_ui_rect(VF_UI_LAYER_MENU, vx, vy, prev_w, vh, th_col(0.18f, 0.25f, 0.34f, 0.55f),
                   brd_c, th->radius, 1.0f);
        vf_ui_text(VF_UI_LAYER_MENU, vx + 14.0f, vy + 14.0f, 2.0f, brd_c, "ПРЕВЬЮ HUD");

        float sc = th->hud_scale;
        float p_sc = (sc > 1.22f) ? 1.22f : sc; /* keep preview card inside preview box */
        float p_rad = th->radius * 0.8f;
        float cw = prev_w - 20.0f, ch = 56.0f * (0.78f + 0.22f * p_sc);
        vf_ui_rect(VF_UI_LAYER_MENU, vx + 10.0f, vy + 46.0f, cw, ch, bg_c, brd_c, p_rad, th->border_px);
        vf_ui_text(VF_UI_LAYER_MENU, vx + 18.0f, vy + 54.0f, 1.65f * p_sc, brd_c, "FPS:60  GL:1");
        vf_ui_text(VF_UI_LAYER_MENU, vx + 18.0f, vy + 54.0f + 22.0f * p_sc, 1.65f * p_sc, tx_c, "X:0.5 Y:2.0");

        /* Mini live crosshair */
        float mcx = vx + prev_w * 0.5f, mcy = vy + vh * 0.56f, cr = th->crosshair_px;
        vf_ui_rect(VF_UI_LAYER_MENU, mcx - cr, mcy - 1.5f, cr * 2.0f, 3.0f, ch_c, 0u, 0.0f, 0.0f);
        vf_ui_rect(VF_UI_LAYER_MENU, mcx - 1.5f, mcy - cr, 3.0f, cr * 2.0f, ch_c, 0u, 0.0f, 0.0f);

        /* Mini 3-slot square bevel hotbar strip */
        float hsq = 38.0f * (0.82f + 0.18f * p_sc);
        float hx0 = vx + (prev_w - hsq * 3.0f) * 0.5f, hy0 = vy + vh - hsq - 18.0f;
        for (int k = 0; k < 3; ++k) {
            float sx0 = hx0 + (float)k * hsq;
            int act = (k == 2);
            vf_ui_rect_ex(VF_UI_LAYER_MENU, sx0, hy0, hsq, hsq, sl_c, brd_c, 0.0f, th->border_px,
                          act ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
            float pad = hsq * 0.24f;
            vf_ui_rect(VF_UI_LAYER_MENU, sx0 + pad, hy0 + pad, hsq - pad * 2.0f, hsq - pad * 2.0f,
                       th_col(k == 0 ? 0.52f : 0.5f, k == 0 ? 0.37f : 0.5f, k == 0 ? 0.26f : 0.55f, 1.0f),
                       0u, 0.0f, 0.0f);
        }
    }

    vf_ui_end();
    return ret;
}

