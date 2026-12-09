#define _POSIX_C_SOURCE 200809L
#include "vf_gl46_menu.h"
#include "vf_ui.h"
#include "vf_shape.h"
#include "vf_vk_backend.h"
#include "vf_stone_world.h"
#include "vf_tool.h"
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

static float g_inv_wheel_dy = 0.0f;
void vf_gl46_add_scroll(float dy) {
    g_scroll_y -= dy * 28.0f;
    if (g_scroll_y < 0.0f) g_scroll_y = 0.0f;
    g_inv_wheel_dy += dy;
}

int vf_gl46_get_fps_limit(void) {
    return vf_ui_get_theme()->fps_limit;
}

void vf_gl46_set_ui_cfg_path(const char *path) {
    if (!path || !path[0]) return;
    snprintf(g_cfg_path, sizeof(g_cfg_path), "%s", path);
    if (!g_cfg_loaded) {
        vf_ui_load_theme(g_cfg_path);
        vf_vk_set_vsync(vf_ui_get_theme()->vsync);
        g_cfg_loaded = 1;
    }
}

static int menu_utf8_len(const char *s) {
    int n = 0;
    if (!s) return 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        if ((*p & 0xC0u) != 0x80u) n++;
    }
    return n;
}

int vf_gl46_render_main_menu(int fb_w, int fb_h, float mouse_x, float mouse_y, int mouse_down) {
    if (fb_w <= 0 || fb_h <= 0) return 0;
    if (!vf_vk_is_active()) ensure_clear_procs();
    if (!g_cfg_loaded) {
        vf_ui_load_theme(g_cfg_path);
        g_cfg_loaded = 1;
    }

    vf_ui_theme_t *th = vf_ui_get_theme();
    if (!vf_vk_is_active() && g_clear_color && g_clear) {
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

static uint32_t ui_item_box_mode(const vf_block_def_t *def) {
    if (!def) return VF_UI_BOX_ICON;
    if (def->category == VF_CAT_SHAPE) {
        uint8_t sk = def->orient_mode;
        if (sk == VF_SHAPE_SLAB)                             return VF_UI_BOX_SLAB3D;
        if (sk == VF_SHAPE_CARPET || sk == VF_SHAPE_TRAPDOOR) return VF_UI_BOX_PLATE3D;
        if (sk == VF_SHAPE_STAIRS || sk == VF_SHAPE_FENCE || sk == VF_SHAPE_WALL) return VF_UI_BOX_BLOCK3D;
        return VF_UI_BOX_ICON;
    }
    if (def->category == VF_CAT_REDSTONE) {
        uint16_t t0 = def->tex_faces[0];
        if (t0 == 1336u) return VF_UI_BOX_SLAB3D;  /* 8B armored BUS */
        if (t0 == 1338u || t0 == 1339u || (t0 >= 1344u && t0 <= 1351u) ||
            t0 == 1305u || t0 == 1306u) return VF_UI_BOX_PLATE3D; /* MUX/REG/ALU/plates/buttons */
        return ((def->flags & VF_BLK_F_CUSTOM_MODEL) != 0u) ? VF_UI_BOX_ICON : VF_UI_BOX_BLOCK3D;
    }
    if (def->category == VF_CAT_CONTAINER) {
        uint8_t sk = def->orient_mode;
        if (sk == VF_SHAPE_CHEST || sk == VF_SHAPE_STONECUTTER || sk == VF_SHAPE_BEACON) return VF_UI_BOX_BLOCK3D;
    }
    return ((def->flags & VF_BLK_F_CUSTOM_MODEL) != 0u) ? VF_UI_BOX_ICON : VF_UI_BOX_BLOCK3D;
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
    (void)gl_ok;
    snprintf(l1, sizeof(l1), "FPS:%d  SEC:%d  [%s]", fps, sections, vf_stone_is_creative() ? "КРЕАТИВ" : "ВЫЖИВАНИЕ");
    snprintf(l2, sizeof(l2), "X:%.1f  Y:%.1f  Z:%.1f", x, y, z);
    vf_ui_text(VF_UI_LAYER_HUD, 26.0f, 24.0f, 2.8f * sc, brd_c, l1);
    vf_ui_text(VF_UI_LAYER_HUD, 26.0f, 24.0f + 34.0f * sc, 2.8f * sc, tx_c, l2);

    /* Contrast-adaptive Crosshair via Scene FBO (GL fallback only) */
    if (!vf_vk_is_active()) {
        const vf_gl_state_t *gl = vf_world_get_gl_state();
        vf_ui_set_scene_tex((gl && gl->initialized) ? gl->scene_color_tex : 0u);
    }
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
        char rs_hud[160];
        if (vf_stone_get_look_rs_hud(rs_hud, (int)sizeof(rs_hud))) {
            float rw = (float)menu_utf8_len(rs_hud) * 6.0f * 1.45f * sc;
            float rx = cx - rw * 0.5f;
            float ry = hy - 48.0f * sc;
            vf_ui_rect(VF_UI_LAYER_HUD, rx - 10.0f * sc, ry - 4.0f * sc, rw + 20.0f * sc, 22.0f * sc,
                       vf_ui_rgba(16, 18, 24, 195), vf_ui_rgba(195, 72, 48, 220), 4.0f * sc, 1.0f);
            vf_ui_text(VF_UI_LAYER_HUD, rx, ry, 1.45f * sc, vf_ui_rgba(245, 220, 125, 255), rs_hud);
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


static void draw_inv_item_icon(vf_ui_layer_t layer, float x, float y, float sq, vf_inv_slot_t s, uint32_t tx_c) {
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

void vf_gl46_draw_inventory(int fb_w, int fb_h, float mouse_x, float mouse_y,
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

    /* 8B/20 REDSTONE: Babbage Analytical Drum Hybrid Punch-Card Editor + Live Debugger */
    {
        int od = vf_stone_get_open_drum();
        if (od >= 0) {
            static int s_bb_scroll = 0;
            static const char *OP_NAMES[16] = {
                "NOP","LDI","IN ","OUT","ADD","SUB","AND","OR ",
                "XOR","SHL","SHR","JMP","JZ ","JNZ","JLT","WAT"
            };
            static const char *PRESET_NAMES[5] = {
                "СЧЁТЧИК", "МИГАЛКА", "WFE-ДВЕРЬ", "N+E->S", "ПОРОГ 200"
            };
            uint8_t pc = 0, wt = 0, wfe = 0, paused = 0, cid = 0;
            uint8_t regs[8] = {0}, pin[6] = {0}, pout[6] = {0};
            uint16_t code[64];
            char clab[16];
            vf_stone_drum_get_state(od, &pc, &wt, &wfe, &paused, &cid, regs, pin, pout);
            vf_stone_drum_get_code(od, code, clab);

            if (g_inv_wheel_dy != 0.0f) {
                s_bb_scroll += (g_inv_wheel_dy > 0.0f) ? -2 : 2;
                if (s_bb_scroll < 0) s_bb_scroll = 0;
                if (s_bb_scroll > 54) s_bb_scroll = 54;
                g_inv_wheel_dy = 0.0f;
            }

            uint32_t bg_c  = vf_ui_rgba(32, 34, 42, 245);
            uint32_t sl_c  = vf_ui_rgba(48, 52, 62, 240);
            uint32_t brd_c = vf_ui_rgba(92, 98, 112, 255);
            uint32_t acc_c = vf_ui_rgba(195, 72, 48, 255);
            uint32_t tx_c  = vf_ui_rgba(242, 244, 248, 255);
            #define BB_HIT(R) ((mouse_x) >= (R).x && (mouse_x) <= (R).x + (R).w && (mouse_y) >= (R).y && (mouse_y) <= (R).y + (R).h)

            static const char PORT_CH[8] = { 'N','S','E','W','U','D','?','?' };
            float pw = 708.0f, ph = 520.0f;
            vf_rect_t win = vf_ui_rect_center(pw, ph);
            vf_ui_rect(VF_UI_LAYER_MENU, 0.0f, 0.0f, (float)fb_w, (float)fb_h,
                       vf_ui_rgba(0, 0, 0, 155), 0u, 0.0f, 0.0f);
            vf_ui_rect(VF_UI_LAYER_MENU, win.x, win.y, win.w, win.h, bg_c, brd_c, 6.0f, 2.0f);

            char hdr[96];
            snprintf(hdr, sizeof(hdr), "БАРАБАН БЭББИДЖА #%d  |  КАРТА #%u [%s]", od, (unsigned)cid, clab);
            vf_ui_text(VF_UI_LAYER_MENU, win.x + 16.0f, win.y + 12.0f, 1.8f, tx_c, hdr);

            /* Top controls: PAUSE, STEP, RESET, EJECT/NEW, CLOSE */
            const char *top_lbl[5] = { paused ? "ПУСК" : "ПАУЗА", "ШАГ", "СБРОС", cid ? "ВЫНУТЬ" : "НОВАЯ", "Х" };
            for (int bi = 0; bi < 5; ++bi) {
                float bw = (bi == 4) ? 34.0f : 86.0f;
                float bx = win.x + 16.0f + (float)bi * 94.0f;
                if (bi == 4) bx = win.x + win.w - 48.0f;
                vf_rect_t br = { bx, win.y + 42.0f, bw, 28.0f };
                int hov = BB_HIT(br);
                vf_ui_rect(VF_UI_LAYER_MENU, br.x, br.y, br.w, br.h, hov ? acc_c : sl_c, brd_c, 3.0f, 1.5f);
                vf_ui_text(VF_UI_LAYER_MENU, br.x + 8.0f, br.y + 7.0f, 1.35f, tx_c, top_lbl[bi]);
                if (lmb_edge && hov) {
                    if (bi == 0) vf_stone_drum_ui_action(od, 0, 0, 0);
                    else if (bi == 1) vf_stone_drum_ui_action(od, 1, 0, 0);
                    else if (bi == 2) vf_stone_drum_ui_action(od, 2, 0, 0);
                    else if (bi == 3) vf_stone_drum_ui_action(od, cid ? 4 : 5, 0, 0);
                    else vf_stone_close_drum();
                }
            }

            /* 1-line Live Debugger: PC, status, R0..R7, 6 ports */
            char dbg1[160], dbg2[160];
            const char *st_str = paused ? "PAUSE" : (wfe ? "WFE(0%)" : (wt ? "WAIT" : "RUN"));
            snprintf(dbg1, sizeof(dbg1), "PC:%02u [%s]  R0:%u R1:%u R2:%u R3:%u R4:%u R5:%u R6:%u R7:%u",
                     (unsigned)pc, st_str, regs[0], regs[1], regs[2], regs[3], regs[4], regs[5], regs[6], regs[7]);
            snprintf(dbg2, sizeof(dbg2), "IN  N:%u S:%u E:%u W:%u U:%u D:%u  |  OUT N:%u S:%u E:%u W:%u U:%u D:%u",
                     pin[0], pin[1], pin[2], pin[3], pin[4], pin[5],
                     pout[0], pout[1], pout[2], pout[3], pout[4], pout[5]);
            vf_ui_rect(VF_UI_LAYER_MENU, win.x + 14.0f, win.y + 78.0f, win.w - 28.0f, 44.0f,
                       vf_ui_rgba(18, 20, 26, 235), brd_c, 3.0f, 1.0f);
            vf_ui_text(VF_UI_LAYER_MENU, win.x + 22.0f, win.y + 84.0f, 1.25f, vf_ui_rgba(120, 245, 165, 255), dbg1);
            vf_ui_text(VF_UI_LAYER_MENU, win.x + 22.0f, win.y + 102.0f, 1.20f, vf_ui_rgba(245, 210, 120, 255), dbg2);

            /* 5 Presets row */
            for (int pi = 0; pi < 5; ++pi) {
                vf_rect_t pr = { win.x + 16.0f + (float)pi * 136.0f, win.y + 130.0f, 130.0f, 26.0f };
                int hov = BB_HIT(pr);
                vf_ui_rect(VF_UI_LAYER_MENU, pr.x, pr.y, pr.w, pr.h, hov ? acc_c : sl_c, brd_c, 3.0f, 1.0f);
                vf_ui_text(VF_UI_LAYER_MENU, pr.x + 8.0f, pr.y + 6.0f, 1.25f, tx_c, PRESET_NAMES[pi]);
                if (lmb_edge && hov) vf_stone_drum_ui_action(od, 3, pi, 0);
            }

            /* 10 visible Punch-Card rows + decoded ISA + 4|3|3|6 grouped punch holes */
            for (int r = 0; r < 10; ++r) {
                int row = s_bb_scroll + r;
                if (row >= 64) break;
                uint16_t ins  = code[row];
                uint8_t  op   = (uint8_t)(ins >> 12u);
                uint8_t  rd   = (uint8_t)((ins >> 9u) & 7u);
                uint8_t  ra   = (uint8_t)((ins >> 6u) & 7u);
                uint8_t  imm  = (uint8_t)((ins >> 5u) & 1u);
                uint8_t  v5   = (uint8_t)(ins & 31u);
                uint8_t  a6   = (uint8_t)(ins & 63u);
                uint8_t  lo   = (uint8_t)(ins & 0xFFu);
                uint8_t  wmod = (uint8_t)((ins >> 11u) & 1u);
                float ry = win.y + 166.0f + (float)r * 32.0f;
                int is_pc = (row == (int)pc);
                vf_ui_rect(VF_UI_LAYER_MENU, win.x + 16.0f, ry, win.w - 32.0f, 28.0f,
                           is_pc ? vf_ui_rgba(72, 42, 32, 235) : vf_ui_rgba(28, 30, 36, 220),
                           is_pc ? acc_c : brd_c, 2.0f, 1.0f);

                char rbuf[24];
                snprintf(rbuf, sizeof(rbuf), "%02d:", row);
                vf_ui_text(VF_UI_LAYER_MENU, win.x + 20.0f, ry + 7.0f, 1.25f, tx_c, rbuf);

                /* OP button */
                const char *op_txt = (op == 15u && wmod) ? "WFE" : OP_NAMES[op];
                vf_rect_t rop = { win.x + 50.0f, ry + 3.0f, 52.0f, 22.0f };
                int hop = BB_HIT(rop);
                vf_ui_rect(VF_UI_LAYER_MENU, rop.x, rop.y, rop.w, rop.h, hop ? acc_c : sl_c, brd_c, 2.0f, 1.0f);
                vf_ui_text(VF_UI_LAYER_MENU, rop.x + 8.0f, rop.y + 5.0f, 1.25f, tx_c, op_txt);
                if (lmb_edge && hop) vf_stone_drum_ui_action(od, 6, row, 0);

                /* RD / Port / Wait-Mode button */
                vf_rect_t rrd = { win.x + 106.0f, ry + 3.0f, 48.0f, 22.0f };
                int hrd = BB_HIT(rrd);
                vf_ui_rect(VF_UI_LAYER_MENU, rrd.x, rrd.y, rrd.w, rrd.h, hrd ? acc_c : sl_c, brd_c, 2.0f, 1.0f);
                if (op == 0u || op == 11u)      snprintf(rbuf, sizeof(rbuf), "---");
                else if (op == 3u)              snprintf(rbuf, sizeof(rbuf), "P:%c", PORT_CH[rd]);
                else if (op == 15u)             snprintf(rbuf, sizeof(rbuf), "%s", wmod ? "EVT" : "TKS");
                else                            snprintf(rbuf, sizeof(rbuf), "R%u", (unsigned)rd);
                vf_ui_text(VF_UI_LAYER_MENU, rrd.x + 8.0f, rrd.y + 5.0f, 1.25f, tx_c, rbuf);
                if (lmb_edge && hrd) vf_stone_drum_ui_action(od, 7, row, 0);

                /* Decoded operand - / arg / + */
                vf_rect_t rm = { win.x + 158.0f, ry + 3.0f, 22.0f, 22.0f };
                vf_rect_t rp = { win.x + 286.0f, ry + 3.0f, 22.0f, 22.0f };
                int hm = BB_HIT(rm);
                int hp = BB_HIT(rp);
                vf_ui_rect(VF_UI_LAYER_MENU, rm.x, rm.y, rm.w, rm.h, hm ? acc_c : sl_c, brd_c, 2.0f, 1.0f);
                vf_ui_text(VF_UI_LAYER_MENU, rm.x + 6.0f, rm.y + 5.0f, 1.25f, tx_c, "-");

                if (op == 0u) {
                    snprintf(rbuf, sizeof(rbuf), "---");
                } else if (op == 1u) {
                    snprintf(rbuf, sizeof(rbuf), "#%03u", (unsigned)lo);
                } else if (op == 2u) {
                    snprintf(rbuf, sizeof(rbuf), "P:%c", PORT_CH[ins & 7u]);
                } else if (op == 3u) {
                    if (imm) snprintf(rbuf, sizeof(rbuf), "#%02u", (unsigned)v5);
                    else     snprintf(rbuf, sizeof(rbuf), "R%u", (unsigned)ra);
                } else if (op >= 4u && op <= 10u) {
                    if (imm) snprintf(rbuf, sizeof(rbuf), "R%u,#%02u", (unsigned)ra, (unsigned)v5);
                    else     snprintf(rbuf, sizeof(rbuf), "R%u,R%u", (unsigned)ra, (unsigned)(v5 & 7u));
                } else if (op >= 11u && op <= 13u) {
                    snprintf(rbuf, sizeof(rbuf), "@%02u", (unsigned)a6);
                } else if (op == 14u) {
                    snprintf(rbuf, sizeof(rbuf), "R%u,@%02u", (unsigned)ra, (unsigned)a6);
                } else if (wmod == 0u) {
                    snprintf(rbuf, sizeof(rbuf), "%03uT", (unsigned)(lo ? lo : 1u));
                } else {
                    char mstr[8]; int mn = 0;
                    for (int pb = 0; pb < 6; ++pb) if ((lo >> pb) & 1u) mstr[mn++] = PORT_CH[pb];
                    mstr[mn] = '\0';
                    snprintf(rbuf, sizeof(rbuf), "M:%s", mn ? mstr : "-");
                }
                vf_ui_text(VF_UI_LAYER_MENU, win.x + 185.0f, ry + 7.0f, 1.25f, tx_c, rbuf);
                vf_ui_rect(VF_UI_LAYER_MENU, rp.x, rp.y, rp.w, rp.h, hp ? acc_c : sl_c, brd_c, 2.0f, 1.0f);
                vf_ui_text(VF_UI_LAYER_MENU, rp.x + 6.0f, rp.y + 5.0f, 1.25f, tx_c, "+");
                if (hm && (lmb_edge || rmb_edge)) vf_stone_drum_ui_action(od, 8, row, rmb_edge ? -16 : -1);
                if (hp && (lmb_edge || rmb_edge)) vf_stone_drum_ui_action(od, 8, row, rmb_edge ? 16 : 1);

                /* 16-bit visual punch-card holes grouped by ISA fields [4 | 3 | 3 | 6] */
                float hx0 = win.x + 318.0f;
                for (int bit = 15; bit >= 0; --bit) {
                    int idx = 15 - bit;
                    float gap = (idx >= 4 ? 5.0f : 0.0f) + (idx >= 7 ? 5.0f : 0.0f) + (idx >= 10 ? 5.0f : 0.0f);
                    int set = (ins >> bit) & 1u;
                    float bx = hx0 + (float)idx * 21.0f + gap;
                    vf_ui_rect(VF_UI_LAYER_MENU, bx, ry + 7.0f, 14.0f, 14.0f,
                               set ? vf_ui_rgba(245, 195, 70, 255) : vf_ui_rgba(45, 48, 56, 255),
                               brd_c, 2.0f, 1.0f);
                }
            }

            #undef BB_HIT
            vf_ui_end();
            return;
        }
    }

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
                        draw_inv_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, cslots[idx], tx_c);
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
                    draw_inv_item_icon(VF_UI_LAYER_MENU, rs[s].x, rs[s].y, sq, cslots[s], tx_c);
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
                        draw_inv_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, cslots[idx], tx_c);
                    }
                }
                vf_ui_text(VF_UI_LAYER_MENU, gx + sq * 3.35f, top_area.y + sq * 1.25f, 2.4f, tx_c, "->");
                vf_rect_t rout = { gx + sq * 4.5f, top_area.y + sq, sq, sq };
                int hovo = (mouse_x >= rout.x && mouse_x <= rout.x + rout.w && mouse_y >= rout.y && mouse_y <= rout.y + rout.h);
                if (hovo) { hovered_cont_slot = 9; hovered_tip_id = cslots[9].item_id; }
                vf_ui_rect_ex(VF_UI_LAYER_MENU, rout.x, rout.y, rout.w, rout.h,
                              sl_c, acc_c, 0.0f, th->border_px, hovo ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
                draw_inv_item_icon(VF_UI_LAYER_MENU, rout.x, rout.y, sq, cslots[9], tx_c);
            } else if (cinfo.type == 9u) {
                /* Stonecutter: input slot 0 + instant cut variant buttons */
                vf_rect_t rin = { top_area.x + sq * 0.5f, top_area.y + sq * 0.45f, sq, sq };
                int hov0 = (mouse_x >= rin.x && mouse_x <= rin.x + rin.w && mouse_y >= rin.y && mouse_y <= rin.y + rin.h);
                if (hov0) { hovered_cont_slot = 0; hovered_tip_id = cslots[0].item_id; }
                vf_ui_rect_ex(VF_UI_LAYER_MENU, rin.x, rin.y, rin.w, rin.h,
                              sl_c, brd_c, 0.0f, th->border_px, hov0 ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
                draw_inv_item_icon(VF_UI_LAYER_MENU, rin.x, rin.y, sq, cslots[0], tx_c);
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
                    draw_inv_item_icon(VF_UI_LAYER_MENU, vr.x, vr.y, sq, vs, tx_c);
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
                        draw_inv_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, cslots[idx], tx_c);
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
                    draw_inv_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, cslots[s], tx_c);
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
                    draw_inv_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, inv36[idx], tx_c);
                }
            }
            for (int col = 0; col < 9; ++col) {
                vf_rect_t cell = vf_ui_cut_left(&hotbar_area, sq);
                int hov = (mouse_x >= cell.x && mouse_x <= cell.x + cell.w && mouse_y >= cell.y && mouse_y <= cell.y + cell.h);
                if (hov) { hovered_player_slot = col; hovered_tip_id = inv36[col].item_id; }
                vf_ui_rect_ex(VF_UI_LAYER_MENU, cell.x, cell.y, cell.w, cell.h,
                              sl_c, brd_c, 0.0f, th->border_px, hov ? VF_UI_BOX_SLOT_ACT : VF_UI_BOX_SLOT);
                draw_inv_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, inv36[col], tx_c);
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
                draw_inv_item_icon(VF_UI_LAYER_POPUP, mouse_x - sq * 0.5f, mouse_y - sq * 0.5f, sq, cur, tx_c);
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
                draw_inv_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, inv36[idx], tx_c);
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
                    draw_inv_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, fake, tx_c);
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
                    draw_inv_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, fake, tx_c);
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
        draw_inv_item_icon(VF_UI_LAYER_MENU, cell.x, cell.y, sq, inv36[col], tx_c);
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
        draw_inv_item_icon(VF_UI_LAYER_POPUP, mouse_x - sq * 0.5f, mouse_y - sq * 0.5f, sq, cur, tx_c);
    }

    vf_ui_end();
}
