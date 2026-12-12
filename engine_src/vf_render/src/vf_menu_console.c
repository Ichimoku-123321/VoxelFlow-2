#include "vf_menu_internal.h"
#include <string.h>

static uint32_t console_line_color(const char *s) {
    if (!s || !s[0]) return vf_ui_rgba(220, 220, 224, 255);
    if (strncmp(s, "ERR", 3u) == 0 || strncmp(s, "[ERR]", 5u) == 0) {
        return vf_ui_rgba(235, 92, 82, 255);
    }
    if (s[0] == '>' || strncmp(s, "OK", 2u) == 0) {
        return vf_ui_rgba(212, 175, 55, 255);
    }
    if (strncmp(s, "[PY]", 4u) == 0) {
        return vf_ui_rgba(130, 210, 235, 255);
    }
    return vf_ui_rgba(230, 230, 234, 255);
}

static uint32_t console_byte_to_char(const char *s, uint32_t byte_off) {
    if (!s) return 0u;
    uint32_t ch = 0u;
    for (uint32_t i = 0u; i < byte_off && s[i]; ++i) {
        if (((unsigned char)s[i] & 0xC0u) != 0x80u) ch++;
    }
    return ch;
}

static void console_copy_slice(char *dst, size_t dst_cap, const char *src, uint32_t skip_chars, uint32_t max_chars) {
    if (!dst || dst_cap == 0u) return;
    if (!src) { dst[0] = '\0'; return; }
    const unsigned char *p = (const unsigned char *)src;
    uint32_t skipped = 0u;
    while (*p && skipped < skip_chars) {
        if ((*p & 0xC0u) != 0x80u) skipped++;
        p++;
    }
    size_t out = 0u;
    uint32_t emitted = 0u;
    while (*p && out + 1u < dst_cap) {
        if ((*p & 0xC0u) != 0x80u) {
            if (emitted >= max_chars) break;
            emitted++;
        }
        dst[out++] = (char)*p++;
    }
    dst[out] = '\0';
}

void vf_menu_render_console_view(int fb_w, int fb_h, const vf_console_view_t *v) {
    if (!v || !v->open || fb_w <= 0 || fb_h <= 0) return;

    static uint32_t s_blink_frames = 0u;
    s_blink_frames++;

    vf_ui_theme_t *th = vf_ui_get_theme();
    float sc = th ? th->hud_scale : 1.0f;
    if (sc < 0.75f) sc = 0.75f;
    if (sc > 1.75f) sc = 1.75f;

    float fw = (float)fb_w;
    float fh = (float)fb_h;

    vf_ui_begin(fb_w, fb_h, -1.0f, -1.0f, 0, 0.0f, 1.0f / 60.0f);

    /* Strict sharp-corner palette: #121214 background, #D4AF37 gold border, border-radius: 0 */
    uint32_t col_bg      = vf_ui_rgba(18, 18, 20, 234);
    uint32_t col_inp_bg  = vf_ui_rgba(12, 12, 14, 246);
    uint32_t col_hdr_bg  = vf_ui_rgba(24, 24, 28, 244);
    uint32_t col_gold    = vf_ui_rgba(212, 175, 55, 255);
    uint32_t col_gold_lo = vf_ui_rgba(212, 175, 55, 130);
    uint32_t col_text    = vf_ui_rgba(235, 235, 240, 255);
    uint32_t col_muted   = vf_ui_rgba(155, 155, 165, 255);

    float margin_x = 18.0f;
    float pw = fw - margin_x * 2.0f;
    if (pw > 1080.0f * sc) pw = 1080.0f * sc;
    if (pw < 320.0f) pw = fw - 8.0f;
    float ph = 330.0f * sc;
    if (ph > fh * 0.56f) ph = fh * 0.56f;
    if (ph < 180.0f) ph = 180.0f;

    float px = margin_x;
    float py = fh - ph - 18.0f;
    if (py < 12.0f) py = 12.0f;

    /* Main console container */
    vf_ui_rect(VF_UI_LAYER_MENU, px, py, pw, ph, col_bg, col_gold, 0.0f, 2.0f);

    /* Header bar */
    float hdr_h = 26.0f * sc;
    vf_ui_rect(VF_UI_LAYER_MENU, px + 2.0f, py + 2.0f, pw - 4.0f, hdr_h, col_hdr_bg, 0u, 0.0f, 0.0f);
    vf_ui_rect(VF_UI_LAYER_MENU, px + 2.0f, py + 2.0f + hdr_h, pw - 4.0f, 1.0f, col_gold_lo, 0u, 0.0f, 0.0f);
    vf_ui_text(VF_UI_LAYER_MENU, px + 10.0f, py + 6.0f * sc, 1.45f * sc, col_gold,
               "VOXELFLOW CONSOLE  [ENTER: RUN | TAB: COMPLETE | UP/DOWN: HIST | ESC: CLOSE]");

    /* Input bar at bottom */
    float inp_h = 30.0f * sc;
    float inp_x = px + 8.0f;
    float inp_w = pw - 16.0f;
    float inp_y = py + ph - inp_h - 8.0f;

    /* Optional Tab completion hint strip right above input bar */
    float hint_h = 0.0f;
    if (v->tab_hint && v->tab_hint[0]) {
        hint_h = 20.0f * sc;
        float hy = inp_y - hint_h - 4.0f;
        vf_ui_rect(VF_UI_LAYER_MENU, inp_x, hy, inp_w, hint_h, vf_ui_rgba(26, 24, 18, 232), col_gold_lo, 0.0f, 1.0f);
        char hbuf[160];
        uint32_t max_hc = (uint32_t)((inp_w - 16.0f) / (6.0f * 1.35f * sc));
        if (max_hc < 12u) max_hc = 12u;
        console_copy_slice(hbuf, sizeof(hbuf), v->tab_hint, 0u, max_hc);
        vf_ui_text(VF_UI_LAYER_MENU, inp_x + 8.0f, hy + 4.0f * sc, 1.35f * sc, col_muted, hbuf);
    }

    /* Log viewport */
    float log_top = py + hdr_h + 8.0f;
    float log_bot = inp_y - (hint_h > 0.0f ? (hint_h + 8.0f) : 6.0f);
    float line_h  = 18.0f * sc;
    float text_sc = 1.45f * sc;
    float char_w  = 6.0f * text_sc;
    uint32_t max_cols = (uint32_t)((inp_w - 12.0f) / char_w);
    if (max_cols < 16u) max_cols = 16u;

    int vis_lines = (int)((log_bot - log_top) / line_h);
    if (vis_lines < 1) vis_lines = 1;

    if (v->lines && v->log_count > 0u) {
        uint32_t total = (v->log_count > VF_CONSOLE_LOG_CAP) ? VF_CONSOLE_LOG_CAP : v->log_count;
        uint32_t show  = ((uint32_t)vis_lines < total) ? (uint32_t)vis_lines : total;
        uint32_t start = total - show;
        float cur_y = log_bot - (float)show * line_h;
        for (uint32_t i = 0u; i < show; ++i) {
            uint32_t idx = (v->log_head + VF_CONSOLE_LOG_CAP - total + start + i) % VF_CONSOLE_LOG_CAP;
            const char *ln = v->lines[idx];
            char cut[256];
            console_copy_slice(cut, sizeof(cut), ln, 0u, max_cols);
            vf_ui_text(VF_UI_LAYER_MENU, inp_x + 4.0f, cur_y, text_sc, console_line_color(ln), cut);
            cur_y += line_h;
        }
    }

    /* Input box */
    vf_ui_rect(VF_UI_LAYER_MENU, inp_x, inp_y, inp_w, inp_h, col_inp_bg, col_gold, 0.0f, 1.5f);

    float prompt_x = inp_x + 8.0f;
    float prompt_y = inp_y + 7.0f * sc;
    vf_ui_text(VF_UI_LAYER_MENU, prompt_x, prompt_y, text_sc, col_gold, ">");

    float text_x = prompt_x + char_w * 1.8f;
    uint32_t inp_max_cols = (uint32_t)((inp_w - (text_x - inp_x) - 12.0f) / char_w);
    if (inp_max_cols < 8u) inp_max_cols = 8u;

    const char *inp = v->input ? v->input : "";
    uint32_t cur_b = (v->cursor > v->len) ? v->len : v->cursor;
    uint32_t cur = console_byte_to_char(inp, cur_b);
    uint32_t scroll = 0u;
    if (cur > inp_max_cols - 2u) scroll = cur - (inp_max_cols - 2u);

    /* Gold selection highlight (#D4AF37, alpha=90, border-radius=0) drawn beneath text */
    if (v->sel_end > v->sel_start && v->sel_end <= v->len) {
        uint32_t s0 = console_byte_to_char(inp, v->sel_start);
        uint32_t s1 = console_byte_to_char(inp, v->sel_end);
        uint32_t v0 = (s0 > scroll) ? s0 : scroll;
        uint32_t v1 = (s1 < scroll + inp_max_cols) ? s1 : (scroll + inp_max_cols);
        if (v1 > v0) {
            float sx = text_x + (float)(v0 - scroll) * char_w;
            float sw = (float)(v1 - v0) * char_w;
            if (sx + sw > inp_x + inp_w - 6.0f) sw = (inp_x + inp_w - 6.0f) - sx;
            if (sw > 0.0f) {
                vf_ui_rect(VF_UI_LAYER_MENU, sx, inp_y + 4.0f * sc, sw, inp_h - 8.0f * sc,
                           vf_ui_rgba(212, 175, 55, 90), 0u, 0.0f, 0.0f);
            }
        }
    }

    char ibuf[256];
    console_copy_slice(ibuf, sizeof(ibuf), inp, scroll, inp_max_cols);
    vf_ui_text(VF_UI_LAYER_MENU, text_x, prompt_y, text_sc, col_text, ibuf);

    /* Blinking cursor (~2 Hz at 60 FPS) */
    if (((s_blink_frames / 22u) & 1u) == 0u) {
        uint32_t rel_cur = (cur >= scroll) ? (cur - scroll) : 0u;
        float cx = text_x + (float)rel_cur * char_w;
        if (cx < inp_x + inp_w - 6.0f) {
            vf_ui_rect(VF_UI_LAYER_MENU, cx, inp_y + 5.0f * sc, 2.0f * sc, inp_h - 10.0f * sc,
                       col_gold, 0u, 0.0f, 0.0f);
        }
    }

    vf_ui_end();
}
