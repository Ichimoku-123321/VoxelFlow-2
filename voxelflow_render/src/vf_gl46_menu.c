#define _POSIX_C_SOURCE 200809L
#include "vf_gl46_menu.h"
#include "vf_ui.h"
#include "vf_stone_world.h"
#include "vf_gl46.h"
#include "vf_world_render.h"
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#  define VF_APIENTRY __stdcall
#else
#  include <dlfcn.h>
#  define VF_APIENTRY
#endif

typedef unsigned int GLenum;
typedef unsigned int GLbitfield;
#define GL_COLOR_BUFFER_BIT 0x00004000

typedef void (VF_APIENTRY *PFN_glClearColor)(float, float, float, float);
typedef void (VF_APIENTRY *PFN_glClear)(GLbitfield);

static PFN_glClearColor g_clear_color = NULL;
static PFN_glClear      g_clear       = NULL;

static void ensure_clear_procs(void) {
    if (g_clear_color && g_clear) return;
#if defined(_WIN32)
    g_clear_color = (PFN_glClearColor)(void *)wglGetProcAddress("glClearColor");
    g_clear       = (PFN_glClear)(void *)wglGetProcAddress("glClear");
#else
    void *lib = dlopen("libGL.so.1", RTLD_LAZY);
    if (lib) {
        void *p1 = dlsym(lib, "glClearColor");
        void *p2 = dlsym(lib, "glClear");
        memcpy(&g_clear_color, &p1, sizeof(p1));
        memcpy(&g_clear, &p2, sizeof(p2));
    }
#endif
}

static uint8_t ftou8(float v) {
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    return (uint8_t)(v * 255.0f + 0.5f);
}

static uint32_t th_col(float r, float g, float b, float a) {
    return vf_ui_rgba(ftou8(r), ftou8(g), ftou8(b), ftou8(a));
}

static int   g_menu_page = 0;   /* 0 = Main, 1 = Settings */
static int   g_set_tab   = 0;   /* 0 = HUD, 1 = Presets */
static int   g_col_target = 0;  /* 0=BG, 1=ACCENT, 2=BORDER, 3=TEXT, 4=CROSSHAIR */
static float g_scroll_y  = 0.0f;
static char  g_cfg_path[512] = "voxelflow_ui.cfg";
static int   g_cfg_loaded = 0;

void vf_gl46_add_scroll(float dy) { g_scroll_y -= dy * 28.0f; if (g_scroll_y < 0.0f) g_scroll_y = 0.0f; }

void vf_gl46_set_ui_cfg_path(const char *path) {
    if (!path || !path[0]) return;
    snprintf(g_cfg_path, sizeof(g_cfg_path), "%s", path);
    if (!g_cfg_loaded) {
        vf_ui_load_theme(g_cfg_path);
        g_cfg_loaded = 1;
    }
}

int vf_gl46_render_main_menu(int fb_w, int fb_h, float mouse_x, float mouse_y, int mouse_down) {
    if (fb_w <= 0 || fb_h <= 0) return 0;
    ensure_clear_procs();
    if (!g_cfg_loaded) {
        vf_ui_load_theme(g_cfg_path);
        g_cfg_loaded = 1;
    }

    vf_ui_theme_t *th = vf_ui_get_theme();
    if (g_clear_color && g_clear) {
        g_clear_color(th->bg_r * 0.65f, th->bg_g * 0.65f, th->bg_b * 0.65f, 1.0f);
        g_clear(GL_COLOR_BUFFER_BIT);
    }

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
        if (g_set_tab == 1) {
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

void vf_gl46_draw_hud(int fb_w, int fb_h, int fps, float x, float y, float z, int sections, int gl_ok, int sel_slot) {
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
    snprintf(l1, sizeof(l1), "FPS:%d  SEC:%d  GL:%d", fps, sections, gl_ok);
    snprintf(l2, sizeof(l2), "X:%.1f  Y:%.1f  Z:%.1f", x, y, z);
    vf_ui_text(VF_UI_LAYER_HUD, 26.0f, 24.0f, 2.8f * sc, brd_c, l1);
    vf_ui_text(VF_UI_LAYER_HUD, 26.0f, 24.0f + 34.0f * sc, 2.8f * sc, tx_c, l2);

    /* Contrast-adaptive Crosshair via Scene FBO */
    const vf_gl_state_t *gl = vf_world_get_gl_state();
    vf_ui_set_scene_tex((gl && gl->initialized) ? gl->scene_color_tex : 0u);
    float cx = fw * 0.5f, cy = fh * 0.5f, cr = th->crosshair_px;
    vf_ui_rect_ex(VF_UI_LAYER_HUD, cx - cr, cy - 1.5f, cr * 2.0f, 3.0f, ch_c, 0u, 0.0f, 0.0f, VF_UI_BOX_CROSSHAIR);
    vf_ui_rect_ex(VF_UI_LAYER_HUD, cx - 1.5f, cy - cr, 3.0f, cr * 2.0f, ch_c, 0u, 0.0f, 0.0f, VF_UI_BOX_CROSSHAIR);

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
        if (s.count > 0 && s.item_id > 0 && s.item_id < 4) {
            static const float icon_layer[4] = { 0.0f, 1.0f, 2.0f, 0.0f };
            float pad = sq * 0.20f;
            vf_ui_rect_ex(VF_UI_LAYER_HUD, sx + pad, hy + pad, sq - pad * 2.0f, sq - pad * 2.0f,
                          vf_ui_rgba(255, 255, 255, 255), 0u, icon_layer[s.item_id], 0.0f, VF_UI_BOX_ICON);
            if (s.count > 1) {
                char cbuf[8];
                snprintf(cbuf, sizeof(cbuf), "%u", (unsigned)s.count);
                vf_ui_text(VF_UI_LAYER_HUD, sx + sq - 20.0f * sc, hy + sq - 16.0f * sc, 1.4f * sc, tx_c, cbuf);
            }
        }
    }

    vf_ui_end();
}

void vf_gl46_draw_dev_tilde(int fb_w, int fb_h, float mouse_x, float mouse_y, int mouse_down,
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

    static const char *locked_names[3] = {
        "SPAWN SWORD [LOCKED]",
        "SPAWN MOB [LOCKED]",
        "COMBAT AI [LOCKED]"
    };
    for (int i = 0; i < 3; ++i) {
        char idb[16];
        snprintf(idb, sizeof(idb), "dev_l_%d", i);
        vf_ui_button_ex(VF_UI_LAYER_MENU, vf_ui_id(idb), sx, py + 252.0f + (float)i * 44.0f, sw, 36.0f, locked_names[i], 0, 1);
    }

    vf_ui_end();
}


static void draw_inv_item_icon(vf_ui_layer_t layer, float x, float y, float sq, vf_inv_slot_t s, uint32_t tx_c) {
    static const float item_cols[4][3] = {
        { 0.0f, 0.0f, 0.0f },
        { 0.52f, 0.37f, 0.26f },
        { 0.45f, 0.45f, 0.48f },
        { 0.55f, 0.55f, 0.58f }
    };
    if (s.count == 0 || s.item_id == 0 || s.item_id >= 4) return;
    (void)item_cols;
    static const float icon_layer[4] = { 0.0f, 1.0f, 2.0f, 0.0f };
    float pad = sq * 0.18f;
    vf_ui_rect_ex(layer, x + pad, y + pad, sq - pad * 2.0f, sq - pad * 2.0f,
                  vf_ui_rgba(255, 255, 255, 255), 0u, icon_layer[s.item_id], 0.0f, VF_UI_BOX_ICON);
    if (s.count > 1) {
        char cbuf[8];
        snprintf(cbuf, sizeof(cbuf), "%u", (unsigned)s.count);
        vf_ui_text(layer, x + sq - 22.0f, y + sq - 16.0f, 1.5f, tx_c, cbuf);
    }
}

void vf_gl46_draw_inventory(int fb_w, int fb_h, float mouse_x, float mouse_y,
                             int lmb_down, int rmb_down, int shift_down, int ctrl_down,
                             int q_edge, int key_1to9) {
    if (fb_w <= 0 || fb_h <= 0) return;
    vf_ui_theme_t *th = vf_ui_get_theme();
    vf_ui_begin(fb_w, fb_h, mouse_x, mouse_y, lmb_down, 0.0f, 1.0f / 60.0f);


    float sq = 50.0f * (0.85f + 0.15f * th->hud_scale);
    float pw = sq * 9.0f + 44.0f;
    float ph = sq * 4.0f + 110.0f;
    vf_rect_t win = vf_ui_rect_center(pw, ph);

    uint32_t bg_c  = th_col(th->bg_r, th->bg_g, th->bg_b, th->bg_a);
    uint32_t sl_c  = th_col(th->slot_r, th->slot_g, th->slot_b, th->slot_a);
    uint32_t brd_c = th_col(th->border_r, th->border_g, th->border_b, 1.0f);
    uint32_t tx_c  = th_col(th->text_r, th->text_g, th->text_b, 1.0f);

    vf_ui_rect(VF_UI_LAYER_MENU, win.x, win.y, win.w, win.h, bg_c, brd_c, th->radius, th->border_px);
    vf_rect_t body = vf_ui_rect_pad(win, 22.0f);
    vf_rect_t hdr  = vf_ui_cut_top(&body, 36.0f);
    vf_ui_text(VF_UI_LAYER_MENU, hdr.x, hdr.y + 4.0f, 2.5f, brd_c, "ИНВЕНТАРЬ [E]");

    vf_rect_t hotbar_area = vf_ui_cut_bottom(&body, sq);
    (void)vf_ui_cut_bottom(&body, 16.0f); /* gap between backpack and hotbar */

    vf_inv_slot_t inv36[36], cur;
    vf_stone_inv_get_all(inv36, &cur);

    static const char *names[4] = { "", "ЗЕМЛЯ", "БУЛЫЖНИК", "КАМЕНЬ" };
    int hovered_slot = -1;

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
            draw_inv_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, inv36[idx], tx_c);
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
        draw_inv_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, inv36[col], tx_c);
    }

    int inside_panel = (mouse_x >= win.x && mouse_x <= win.x + win.w &&
                        mouse_y >= win.y && mouse_y <= win.y + win.h);
    vf_stone_inv_handle_input(hovered_slot, inside_panel, lmb_down, rmb_down,
                              shift_down, ctrl_down, q_edge, key_1to9, 1.0f / 60.0f);
    vf_stone_inv_get_all(inv36, &cur);
    if (hovered_slot >= 0 && cur.count == 0 && inv36[hovered_slot].count > 0 && inv36[hovered_slot].item_id < 4) {
        vf_ui_tooltip(mouse_x + 14.0f, mouse_y - 26.0f, names[inv36[hovered_slot].item_id]);
    }

    /* Dragged item on cursor in POPUP layer */
    if (cur.count > 0) {
        draw_inv_item_icon(VF_UI_LAYER_POPUP, mouse_x - sq * 0.5f, mouse_y - sq * 0.5f, sq, cur, tx_c);
    }

    vf_ui_end();
}
