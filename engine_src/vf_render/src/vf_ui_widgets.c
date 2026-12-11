#include "vf_ui_internal.h"

static vf_ui_theme_t g_theme;
static int g_theme_inited = 0;

static uint8_t f2u8(float v) {
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    return (uint8_t)(v * 255.0f + 0.5f);
}

static uint32_t theme_col_rgb(float r, float g, float b, float a) {
    return vf_ui_rgba(f2u8(r), f2u8(g), f2u8(b), f2u8(a));
}

void vf_ui_apply_preset(int preset_id) {
    g_theme_inited = 1;
    if (preset_id == VF_UI_THEME_VANILLA) {
        g_theme = (vf_ui_theme_t){
            .bg_r = 0.776f, .bg_g = 0.776f, .bg_b = 0.776f, .bg_a = 0.94f,
            .slot_r = 0.545f, .slot_g = 0.545f, .slot_b = 0.545f, .slot_a = 0.92f,
            .accent_r = 0.35f, .accent_g = 0.45f, .accent_b = 0.65f,
            .border_r = 0.22f, .border_g = 0.22f, .border_b = 0.22f,
            .text_r = 0.14f, .text_g = 0.14f, .text_b = 0.14f,
            .crosshair_r = 1.0f, .crosshair_g = 1.0f, .crosshair_b = 1.0f, .crosshair_a = 0.90f,
            .radius = 0.0f, .border_px = 2.0f, .hud_scale = 1.0f, .crosshair_px = 10.0f,
            .blur_enabled = 0, .vsync = 1, .fps_limit = 0
        };
    } else {
        g_theme = (vf_ui_theme_t){
            .bg_r = 0.055f, .bg_g = 0.062f, .bg_b = 0.088f, .bg_a = 0.92f,
            .slot_r = 0.102f, .slot_g = 0.118f, .slot_b = 0.157f, .slot_a = 0.92f,
            .accent_r = 0.345f, .accent_g = 0.067f, .accent_b = 0.102f,
            .border_r = 0.831f, .border_g = 0.686f, .border_b = 0.216f,
            .text_r = 0.976f, .text_g = 0.976f, .text_b = 0.965f,
            .crosshair_r = 0.98f, .crosshair_g = 0.95f, .crosshair_b = 0.85f, .crosshair_a = 0.92f,
            .radius = 6.0f, .border_px = 1.5f, .hud_scale = 1.0f, .crosshair_px = 10.0f,
            .blur_enabled = 1, .vsync = 1, .fps_limit = 0
        };
    }
}

vf_ui_theme_t *vf_ui_get_theme(void) {
    if (!g_theme_inited) vf_ui_apply_preset(VF_UI_THEME_VOXELFLOW);
    return &g_theme;
}

int vf_ui_save_theme(const char *path) {
    if (!path || !path[0]) return -1;
    vf_ui_theme_t *t = vf_ui_get_theme();
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "bg=%.4f %.4f %.4f %.4f\n", t->bg_r, t->bg_g, t->bg_b, t->bg_a);
    fprintf(f, "slot=%.4f %.4f %.4f %.4f\n", t->slot_r, t->slot_g, t->slot_b, t->slot_a);
    fprintf(f, "accent=%.4f %.4f %.4f\n", t->accent_r, t->accent_g, t->accent_b);
    fprintf(f, "border=%.4f %.4f %.4f\n", t->border_r, t->border_g, t->border_b);
    fprintf(f, "text=%.4f %.4f %.4f\n", t->text_r, t->text_g, t->text_b);
    fprintf(f, "crosshair=%.4f %.4f %.4f %.4f %.2f\n", t->crosshair_r, t->crosshair_g, t->crosshair_b, t->crosshair_a, t->crosshair_px);
    fprintf(f, "style=%.2f %.2f %.2f %d\n", t->radius, t->border_px, t->hud_scale, t->blur_enabled);
    fprintf(f, "video=%d %d\n", t->vsync, t->fps_limit);
    fclose(f);
    return 0;
}

int vf_ui_load_theme(const char *path) {
    if (!path || !path[0]) return -1;
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    vf_ui_theme_t *t = vf_ui_get_theme();
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "bg=%f %f %f %f", &t->bg_r, &t->bg_g, &t->bg_b, &t->bg_a) == 4) continue;
        if (sscanf(line, "slot=%f %f %f %f", &t->slot_r, &t->slot_g, &t->slot_b, &t->slot_a) == 4) continue;
        if (sscanf(line, "accent=%f %f %f", &t->accent_r, &t->accent_g, &t->accent_b) == 3) continue;
        if (sscanf(line, "border=%f %f %f", &t->border_r, &t->border_g, &t->border_b) == 3) continue;
        if (sscanf(line, "text=%f %f %f", &t->text_r, &t->text_g, &t->text_b) == 3) continue;
        if (sscanf(line, "crosshair=%f %f %f %f %f", &t->crosshair_r, &t->crosshair_g, &t->crosshair_b, &t->crosshair_a, &t->crosshair_px) == 5) continue;
        if (sscanf(line, "style=%f %f %f %d", &t->radius, &t->border_px, &t->hud_scale, &t->blur_enabled) == 4) continue;
        if (sscanf(line, "video=%d %d", &t->vsync, &t->fps_limit) == 2) continue;
    }
    fclose(f);
    return 0;
}

float vf_ui_get_scroll_dy(void) { return g_ui.scroll_dy; }

static uint32_t lerp_rgba(uint32_t a, uint32_t b, float t) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    uint8_t ar = (uint8_t)(a & 255u), ag = (uint8_t)((a >> 8u) & 255u),
            ab = (uint8_t)((a >> 16u) & 255u), aa = (uint8_t)((a >> 24u) & 255u);
    uint8_t br = (uint8_t)(b & 255u), bg = (uint8_t)((b >> 8u) & 255u),
            bb = (uint8_t)((b >> 16u) & 255u), ba = (uint8_t)((b >> 24u) & 255u);
    return vf_ui_rgba(
        (uint8_t)((float)ar + ((float)br - (float)ar) * t),
        (uint8_t)((float)ag + ((float)bg - (float)ag) * t),
        (uint8_t)((float)ab + ((float)bb - (float)ab) * t),
        (uint8_t)((float)aa + ((float)ba - (float)aa) * t)
    );
}

int vf_ui_button_ex(vf_ui_layer_t layer, uint64_t id, float x, float y, float w, float h,
                    const char *utf8_label, int selected, int locked)
{
    vf_ui_theme_t *th = vf_ui_get_theme();
    ui_anim_slot_t *st = ui_get_anim(id);
    int hov = (!locked && g_ui.mx >= x && g_ui.mx <= x + w && g_ui.my >= y && g_ui.my <= y + h);
    float target = selected ? 1.0f : (hov ? 0.85f : 0.0f);
    float k = g_ui.dt * 14.0f;
    if (k > 1.0f) k = 1.0f;
    st->hover_t += (target - st->hover_t) * k;
    st->press_t += (((hov && g_ui.mouse_down) ? 1.0f : 0.0f) - st->press_t) * k;

    uint32_t slot_c = locked ? vf_ui_rgba(20, 22, 26, 220) : theme_col_rgb(th->slot_r, th->slot_g, th->slot_b, th->slot_a);
    uint32_t acc_c  = theme_col_rgb(th->accent_r, th->accent_g, th->accent_b, 0.98f);
    uint32_t brd_c  = locked ? vf_ui_rgba(64, 64, 72, 230) : theme_col_rgb(th->border_r, th->border_g, th->border_b, 1.0f);
    uint32_t brd_dim = lerp_rgba(slot_c, brd_c, 0.45f);
    uint32_t bg = locked ? slot_c : lerp_rgba(slot_c, acc_c, st->hover_t);
    uint32_t br = locked ? brd_c : lerp_rgba(brd_dim, brd_c, st->hover_t);
    uint32_t tx = locked ? vf_ui_rgba(120, 122, 130, 235) : theme_col_rgb(th->text_r, th->text_g, th->text_b, 1.0f);

    vf_ui_rect_ex(layer, x, y + st->press_t * 1.5f, w, h, bg, br, th->radius, th->border_px + st->hover_t * 0.5f, VF_UI_BOX_BEVEL_BTN);
    if (utf8_label) {
        int glyph_cnt = utf8_glyph_count(utf8_label);
        float tw = (float)glyph_cnt * 12.0f - 2.0f;
        float tx_x = x + (w - tw) * 0.5f;
        if (tx_x < x + 4.0f) tx_x = x + 4.0f;
        vf_ui_text(layer, tx_x, y + h * 0.5f - 7.0f + st->press_t * 1.5f, 2.0f, tx, utf8_label);
    }
    return (hov && g_ui.clicked) ? 1 : 0;
}

int vf_ui_button(vf_ui_layer_t layer, uint64_t id, float x, float y, float w, float h,
                 const char *utf8_label)
{
    return vf_ui_button_ex(layer, id, x, y, w, h, utf8_label, 0, 0);
}

int vf_ui_slider(vf_ui_layer_t layer, uint64_t id, float x, float y, float w, float h,
                 float *io_val, float min_v, float max_v, const char *utf8_label)
{
    if (!io_val || max_v <= min_v) return 0;
    ui_anim_slot_t *st = ui_get_anim(id);
    int hov = (g_ui.mx >= x && g_ui.mx <= x + w && g_ui.my >= y && g_ui.my <= y + h);
    if (hov && g_ui.clicked) g_ui.active_drag_id = id;

    int changed = 0;
    if (g_ui.active_drag_id == id && g_ui.mouse_down) {
        float t = (g_ui.mx - x) / w;
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
        *io_val = min_v + (max_v - min_v) * t;
        changed = 1;
    }

    float norm = (*io_val - min_v) / (max_v - min_v);
    if (norm < 0.0f) norm = 0.0f;
    if (norm > 1.0f) norm = 1.0f;
    float k = g_ui.dt * 14.0f;
    if (k > 1.0f) k = 1.0f;
    st->hover_t += ((hov ? 1.0f : 0.0f) - st->hover_t) * k;

    vf_ui_theme_t *th = vf_ui_get_theme();
    uint32_t slot_c = theme_col_rgb(th->slot_r, th->slot_g, th->slot_b, th->slot_a);
    uint32_t acc_c  = theme_col_rgb(th->accent_r, th->accent_g, th->accent_b, 0.94f);
    uint32_t brd_c  = theme_col_rgb(th->border_r, th->border_g, th->border_b, 1.0f);
    uint32_t tx_c   = theme_col_rgb(th->text_r, th->text_g, th->text_b, 1.0f);

    vf_ui_rect(layer, x, y, w, h, slot_c, lerp_rgba(slot_c, brd_c, 0.55f + 0.45f * st->hover_t),
               th->radius, th->border_px);
    vf_ui_rect(layer, x + 2.0f, y + 2.0f, (w - 4.0f) * norm, h - 4.0f, acc_c, 0u,
               th->radius * 0.6f, 0.0f);
    vf_ui_rect(layer, x + norm * (w - 10.0f), y - 2.0f, 10.0f, h + 4.0f, brd_c, 0u,
               th->radius * 0.5f, 0.0f);
    if (utf8_label) {
        vf_ui_text(layer, x + 10.0f, y + h * 0.5f - 7.0f, 2.0f, tx_c, utf8_label);
    }
    return changed;
}

static void rgb2hsv(float r, float g, float b, float *h, float *s, float *v) {
    float mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    float mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    float d = mx - mn;
    *v = mx;
    *s = (mx > 1e-5f) ? (d / mx) : 0.0f;
    if (d < 1e-5f) { *h = 0.0f; return; }
    float hh;
    if (mx == r)      hh = (g - b) / d + (g < b ? 6.0f : 0.0f);
    else if (mx == g) hh = (b - r) / d + 2.0f;
    else              hh = (r - g) / d + 4.0f;
    *h = hh / 6.0f;
}

static void hsv2rgb_cpu(float h, float s, float v, float *r, float *g, float *b) {
    h = h - floorf(h);
    float i = floorf(h * 6.0f);
    float f = h * 6.0f - i;
    float p = v * (1.0f - s);
    float q = v * (1.0f - f * s);
    float t = v * (1.0f - (1.0f - f) * s);
    switch ((int)i % 6) {
        case 0: *r = v; *g = t; *b = p; break;
        case 1: *r = q; *g = v; *b = p; break;
        case 2: *r = p; *g = v; *b = t; break;
        case 3: *r = p; *g = q; *b = v; break;
        case 4: *r = t; *g = p; *b = v; break;
        default:*r = v; *g = p; *b = q; break;
    }
}

int vf_ui_color_wheel(vf_ui_layer_t layer, uint64_t id, float x, float y, float size,
                      float *io_r, float *io_g, float *io_b)
{
    if (!io_r || !io_g || !io_b || size <= 10.0f) return 0;
    ui_anim_slot_t *st = ui_get_anim(id);
    float h, s, v;
    rgb2hsv(*io_r, *io_g, *io_b, &h, &s, &v);
    if (s < 1e-4f && st->value_t > 0.0f) h = st->value_t;
    st->value_t = h;

    float ux = ((g_ui.mx - x) / size) * 2.0f - 1.0f;
    float uy = -(((g_ui.my - y) / size) * 2.0f - 1.0f);
    float r_dist = sqrtf(ux * ux + uy * uy);
    float dm = fabsf(ux) + fabsf(uy);

    uint64_t id_ring = id ^ 0x1111ULL;
    uint64_t id_diam = id ^ 0x2222ULL;
    if (g_ui.clicked) {
        if (r_dist >= 0.62f && r_dist <= 1.02f) g_ui.active_drag_id = id_ring;
        else if (dm <= 0.60f)                   g_ui.active_drag_id = id_diam;
    }

    int changed = 0;
    if (g_ui.mouse_down && g_ui.active_drag_id == id_ring) {
        float ang = atan2f(uy, ux);
        h = ang / 6.28318530718f;
        if (h < 0.0f) h += 1.0f;
        st->value_t = h;
        changed = 1;
    } else if (g_ui.mouse_down && g_ui.active_drag_id == id_diam) {
        s = (ux + uy) / 1.12f + 0.5f;
        v = (uy - ux) / 1.12f + 0.5f;
        if (s < 0.0f) s = 0.0f;
        if (s > 1.0f) s = 1.0f;
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        changed = 1;
    }
    if (changed) {
        hsv2rgb_cpu(h, s, v, io_r, io_g, io_b);
    }

    if ((uint32_t)layer < VF_UI_LAYER_COUNT && g_ui.bucket_cnt[layer] < VF_UI_BUCKET_CAP) {
        uint32_t cnt = g_ui.bucket_cnt[layer];
        g_ui.buckets[layer][cnt] = (vf_ui_quad_t){
            .rect        = { x, y, size, size },
            .col_rgba    = vf_ui_rgba(f2u8(h), f2u8(s), f2u8(v), 255),
            .border_rgba = 0u,
            .radius      = 0.0f,
            .border_px   = 0.0f,
            .clip_id     = (uint32_t)g_ui.clip_stack[g_ui.clip_sp],
            .flags       = 2u
        };
        g_ui.bucket_cnt[layer] = cnt + 1u;
    }
    return changed;
}

void vf_ui_tooltip(float x, float y, const char *utf8_text) {
    if (!utf8_text) return;
    int len = utf8_glyph_count(utf8_text);
    float w = (float)len * 12.0f + 24.0f;
    float h = 30.0f;
    vf_ui_rect(VF_UI_LAYER_POPUP, x, y, w, h,
               vf_ui_rgba(14, 16, 24, 245), vf_ui_rgba(212, 175, 55, 255), 5.0f, 1.5f);
    vf_ui_text(VF_UI_LAYER_POPUP, x + 12.0f, y + 8.0f, 2.0f,
               vf_ui_rgba(248, 248, 245, 255), utf8_text);
}

