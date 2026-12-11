#define _POSIX_C_SOURCE 200809L
#include "vf_ui.h"
#include "vf_vk_backend.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(vf_ui_quad_t) == 48, "vf_ui_quad_t must be 48 bytes for std430");

typedef struct ui_anim_slot {
    uint64_t id;
    float    hover_t;
    float    press_t;
    float    value_t;
    uint32_t last_frame;
    uint8_t  occupied;
} ui_anim_slot_t;

static struct {
    vf_ui_quad_t   buckets[VF_UI_LAYER_COUNT][VF_UI_BUCKET_CAP];
    uint32_t       bucket_cnt[VF_UI_LAYER_COUNT];
    float          clip_rects[VF_UI_MAX_CLIPS][4]; /* GL bottom-left: x0, y0, x1, y1 */
    uint16_t       clip_cnt;
    uint16_t       clip_stack[16];
    int            clip_sp;
    ui_anim_slot_t anims[VF_UI_STATE_CAP];
    uint64_t       active_drag_id;
    uint32_t       frame_id;
    int            fb_w, fb_h;
    float          mx, my;
    int            mouse_down;
    int            prev_down;
    int            clicked;
    float          scroll_dy;
    float          dt;

    int            inited;
} g_ui;


int vf_ui_init(void) {
    g_ui.inited = 1;
    return 0;
}

void vf_ui_upload_icon_tex(uint32_t layer, const uint8_t *rgba16) {
    if (vf_vk_is_active() && rgba16 && layer < 2048u) {
        vf_vk_upload_ui_tex(layer, rgba16);
    }
}

void vf_ui_set_scene_tex(uint32_t tex_id) { (void)tex_id; }

void vf_ui_upload_dirt_tex(const uint8_t *rgba16) {
    vf_ui_upload_icon_tex(1u, rgba16);
}

void vf_ui_destroy(void) {
    memset(&g_ui, 0, sizeof(g_ui));
}

uint64_t vf_ui_id(const char *label) {
    uint64_t h = 14695981039346656037ULL;
    if (!label) return h;
    for (const unsigned char *p = (const unsigned char *)label; *p; ++p) {
        h ^= (uint64_t)(*p);
        h *= 1099511628211ULL;
    }
    return h ? h : 1ULL;
}

static ui_anim_slot_t *ui_get_anim(uint64_t id) {
    uint32_t mask = VF_UI_STATE_CAP - 1u;
    uint32_t idx = (uint32_t)((id ^ (id >> 32)) & mask);
    int32_t stale_idx = -1;

    for (uint32_t probe = 0; probe < VF_UI_STATE_CAP; ++probe) {
        uint32_t s = (idx + probe) & mask;
        ui_anim_slot_t *slot = &g_ui.anims[s];
        if (!slot->occupied) {
            uint32_t target = (stale_idx >= 0) ? (uint32_t)stale_idx : s;
            ui_anim_slot_t *dst = &g_ui.anims[target];
            memset(dst, 0, sizeof(*dst));
            dst->id = id;
            dst->last_frame = g_ui.frame_id;
            dst->occupied = 1;
            return dst;
        }
        if (slot->id == id) {
            if ((g_ui.frame_id - slot->last_frame) > 1u) {
                slot->hover_t = 0.0f;
                slot->press_t = 0.0f;
                slot->value_t = 0.0f;
            }
            slot->last_frame = g_ui.frame_id;
            return slot;
        }
        if (stale_idx < 0 && (g_ui.frame_id - slot->last_frame) > 1u) {
            stale_idx = (int32_t)s;
        }
    }
    uint32_t fb = (stale_idx >= 0) ? (uint32_t)stale_idx : idx;
    ui_anim_slot_t *dst = &g_ui.anims[fb];
    memset(dst, 0, sizeof(*dst));
    dst->id = id;
    dst->last_frame = g_ui.frame_id;
    dst->occupied = 1;
    return dst;
}

void vf_ui_begin(int fb_w, int fb_h, float mx, float my, int mouse_down, float scroll_dy, float dt) {
    if (!g_ui.inited && vf_ui_init() != 0) return;
    g_ui.frame_id++;
    g_ui.fb_w = fb_w > 0 ? fb_w : 1;
    g_ui.fb_h = fb_h > 0 ? fb_h : 1;
    g_ui.mx = mx;
    g_ui.my = my;
    g_ui.clicked = (mouse_down && !g_ui.prev_down);
    g_ui.prev_down = mouse_down;
    g_ui.mouse_down = mouse_down;
    if (!mouse_down) g_ui.active_drag_id = 0;
    g_ui.scroll_dy = scroll_dy;
    g_ui.dt = (dt > 0.0f && dt < 0.1f) ? dt : (1.0f / 60.0f);

    for (int l = 0; l < VF_UI_LAYER_COUNT; ++l) g_ui.bucket_cnt[l] = 0;

    g_ui.clip_rects[0][0] = 0.0f;
    g_ui.clip_rects[0][1] = 0.0f;
    g_ui.clip_rects[0][2] = (float)g_ui.fb_w;
    g_ui.clip_rects[0][3] = (float)g_ui.fb_h;
    g_ui.clip_cnt = 1u;
    g_ui.clip_stack[0] = 0u;
    g_ui.clip_sp = 0;
}

vf_rect_t vf_ui_screen_rect(void) {
    return (vf_rect_t){ 0.0f, 0.0f, (float)g_ui.fb_w, (float)g_ui.fb_h };
}

float vf_ui_vw(float frac) { return (float)g_ui.fb_w * frac; }
float vf_ui_vh(float frac) { return (float)g_ui.fb_h * frac; }

vf_rect_t vf_ui_rect_center(float w, float h) {
    return (vf_rect_t){ ((float)g_ui.fb_w - w) * 0.5f, ((float)g_ui.fb_h - h) * 0.5f, w, h };
}

vf_rect_t vf_ui_rect_pad(vf_rect_t r, float pad_px) {
    float p2 = pad_px * 2.0f;
    r.x += pad_px; r.y += pad_px;
    r.w = (r.w > p2) ? (r.w - p2) : 0.0f;
    r.h = (r.h > p2) ? (r.h - p2) : 0.0f;
    return r;
}

vf_rect_t vf_ui_cut_left(vf_rect_t *r, float w) {
    float cut = (w < r->w) ? w : r->w;
    if (cut < 0.0f) cut = 0.0f;
    vf_rect_t out = { r->x, r->y, cut, r->h };
    r->x += cut; r->w -= cut;
    return out;
}

vf_rect_t vf_ui_cut_right(vf_rect_t *r, float w) {
    float cut = (w < r->w) ? w : r->w;
    if (cut < 0.0f) cut = 0.0f;
    vf_rect_t out = { r->x + r->w - cut, r->y, cut, r->h };
    r->w -= cut;
    return out;
}

vf_rect_t vf_ui_cut_top(vf_rect_t *r, float h) {
    float cut = (h < r->h) ? h : r->h;
    if (cut < 0.0f) cut = 0.0f;
    vf_rect_t out = { r->x, r->y, r->w, cut };
    r->y += cut; r->h -= cut;
    return out;
}

vf_rect_t vf_ui_cut_bottom(vf_rect_t *r, float h) {
    float cut = (h < r->h) ? h : r->h;
    if (cut < 0.0f) cut = 0.0f;
    vf_rect_t out = { r->x, r->y + r->h - cut, r->w, cut };
    r->h -= cut;
    return out;
}

uint16_t vf_ui_push_clip_rect(vf_rect_t r) {
    return vf_ui_push_clip(r.x, r.y, r.w, r.h);
}

uint16_t vf_ui_push_clip(float x, float y, float w, float h) {
    if (g_ui.clip_cnt >= VF_UI_MAX_CLIPS || g_ui.clip_sp >= 15) {
        return g_ui.clip_stack[g_ui.clip_sp];
    }
    float x0 = x, x1 = x + w;
    float y0 = (float)g_ui.fb_h - (y + h);
    float y1 = (float)g_ui.fb_h - y;
    uint16_t parent = g_ui.clip_stack[g_ui.clip_sp];
    if (parent > 0u) {
        if (x0 < g_ui.clip_rects[parent][0]) x0 = g_ui.clip_rects[parent][0];
        if (y0 < g_ui.clip_rects[parent][1]) y0 = g_ui.clip_rects[parent][1];
        if (x1 > g_ui.clip_rects[parent][2]) x1 = g_ui.clip_rects[parent][2];
        if (y1 > g_ui.clip_rects[parent][3]) y1 = g_ui.clip_rects[parent][3];
    }
    uint16_t id = g_ui.clip_cnt++;
    g_ui.clip_rects[id][0] = x0;
    g_ui.clip_rects[id][1] = y0;
    g_ui.clip_rects[id][2] = x1;
    g_ui.clip_rects[id][3] = y1;
    g_ui.clip_stack[++g_ui.clip_sp] = id;
    return id;
}

void vf_ui_pop_clip(void) {
    if (g_ui.clip_sp > 0) g_ui.clip_sp--;
}

void vf_ui_scroll_visible_range(float scroll_y, float view_h, float item_h,
                                uint32_t total_count, uint32_t *out_first, uint32_t *out_last)
{
    if (!out_first || !out_last) return;
    if (total_count == 0u || item_h <= 0.0f) {
        *out_first = 0u;
        *out_last  = 0u;
        return;
    }
    int32_t f = (int32_t)floorf(scroll_y / item_h);
    int32_t l = (int32_t)ceilf((scroll_y + view_h) / item_h) + 1;
    if (f < 0) f = 0;
    if (l < f) l = f;
    if ((uint32_t)f > total_count) f = (int32_t)total_count;
    if ((uint32_t)l > total_count) l = (int32_t)total_count;
    *out_first = (uint32_t)f;
    *out_last  = (uint32_t)l;
}

void vf_ui_rect_ex(vf_ui_layer_t layer, float x, float y, float w, float h,
                   uint32_t col_rgba, uint32_t border_rgba, float radius, float border_px, uint32_t flags)
{
    if ((uint32_t)layer >= VF_UI_LAYER_COUNT) return;
    uint32_t cnt = g_ui.bucket_cnt[layer];
    if (cnt >= VF_UI_BUCKET_CAP) return;
    g_ui.buckets[layer][cnt] = (vf_ui_quad_t){
        .rect        = { x, y, w, h },
        .col_rgba    = col_rgba,
        .border_rgba = border_rgba,
        .radius      = radius,
        .border_px   = border_px,
        .clip_id     = (uint32_t)g_ui.clip_stack[g_ui.clip_sp],
        .flags       = flags
    };
    g_ui.bucket_cnt[layer] = cnt + 1u;
}

void vf_ui_rect(vf_ui_layer_t layer, float x, float y, float w, float h,
                uint32_t col_rgba, uint32_t border_rgba, float radius, float border_px)
{
    vf_ui_rect_ex(layer, x, y, w, h, col_rgba, border_rgba, radius, border_px, VF_UI_BOX_FLAT);
}

/* ============================================================================
 * O(1) Direct 5x7 Glyph LUTs (Full ASCII 0x20..0x7E + Cyrillic А..Я + Ё)
 *  + 2D Greedy Rect Merging (~3.5-4x fewer UI quads & vertices, zero overdraw)
 * ============================================================================ */

static const uint8_t UI_ASCII_GLYPHS[95][7] = {
    [' ' - 0x20] = {0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    ['!' - 0x20] = {0x04,0x04,0x04,0x04,0x04,0x00,0x04},
    ['"' - 0x20] = {0x0A,0x0A,0x00,0x00,0x00,0x00,0x00},
    ['#' - 0x20] = {0x0A,0x0A,0x1F,0x0A,0x1F,0x0A,0x0A},
    ['$' - 0x20] = {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04},
    ['%' - 0x20] = {0x18,0x19,0x02,0x04,0x08,0x13,0x03},
    ['&' - 0x20] = {0x0C,0x12,0x14,0x08,0x15,0x12,0x0D},
    ['\''- 0x20] = {0x04,0x04,0x00,0x00,0x00,0x00,0x00},
    ['(' - 0x20] = {0x02,0x04,0x08,0x08,0x08,0x04,0x02},
    [')' - 0x20] = {0x08,0x04,0x02,0x02,0x02,0x04,0x08},
    ['*' - 0x20] = {0x00,0x04,0x15,0x0E,0x15,0x04,0x00},
    ['+' - 0x20] = {0x00,0x04,0x04,0x1F,0x04,0x04,0x00},
    [',' - 0x20] = {0x00,0x00,0x00,0x00,0x00,0x04,0x08},
    ['-' - 0x20] = {0x00,0x00,0x00,0x1F,0x00,0x00,0x00},
    ['.' - 0x20] = {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C},
    ['/' - 0x20] = {0x01,0x02,0x02,0x04,0x08,0x08,0x10},
    ['0' - 0x20] = {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E},
    ['1' - 0x20] = {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
    ['2' - 0x20] = {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F},
    ['3' - 0x20] = {0x1F,0x02,0x04,0x06,0x01,0x11,0x0E},
    ['4' - 0x20] = {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02},
    ['5' - 0x20] = {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
    ['6' - 0x20] = {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E},
    ['7' - 0x20] = {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
    ['8' - 0x20] = {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},
    ['9' - 0x20] = {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
    [':' - 0x20] = {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00},
    [';' - 0x20] = {0x00,0x04,0x04,0x00,0x04,0x04,0x08},
    ['<' - 0x20] = {0x02,0x04,0x08,0x10,0x08,0x04,0x02},
    ['=' - 0x20] = {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00},
    ['>' - 0x20] = {0x08,0x04,0x02,0x01,0x02,0x04,0x08},
    ['?' - 0x20] = {0x0E,0x11,0x01,0x06,0x04,0x00,0x04},
    ['@' - 0x20] = {0x0E,0x11,0x17,0x15,0x17,0x10,0x0E},
    ['A' - 0x20] = {0x04,0x0A,0x11,0x11,0x1F,0x11,0x11},
    ['B' - 0x20] = {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},
    ['C' - 0x20] = {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
    ['D' - 0x20] = {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E},
    ['E' - 0x20] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},
    ['F' - 0x20] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
    ['G' - 0x20] = {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F},
    ['H' - 0x20] = {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},
    ['I' - 0x20] = {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
    ['J' - 0x20] = {0x01,0x01,0x01,0x01,0x11,0x11,0x0E},
    ['K' - 0x20] = {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
    ['L' - 0x20] = {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},
    ['M' - 0x20] = {0x11,0x1B,0x15,0x15,0x11,0x11,0x11},
    ['N' - 0x20] = {0x11,0x19,0x15,0x13,0x11,0x11,0x11},
    ['O' - 0x20] = {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
    ['P' - 0x20] = {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},
    ['Q' - 0x20] = {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},
    ['R' - 0x20] = {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},
    ['S' - 0x20] = {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E},
    ['T' - 0x20] = {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},
    ['U' - 0x20] = {0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
    ['V' - 0x20] = {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},
    ['W' - 0x20] = {0x11,0x11,0x11,0x15,0x15,0x1B,0x11},
    ['X' - 0x20] = {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},
    ['Y' - 0x20] = {0x11,0x11,0x0A,0x04,0x04,0x04,0x04},
    ['Z' - 0x20] = {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},
    ['[' - 0x20] = {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E},
    ['\\'- 0x20] = {0x10,0x08,0x08,0x04,0x02,0x02,0x01},
    [']' - 0x20] = {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E},
    ['^' - 0x20] = {0x04,0x0A,0x11,0x00,0x00,0x00,0x00},
    ['_' - 0x20] = {0x00,0x00,0x00,0x00,0x00,0x00,0x1F},
    ['`' - 0x20] = {0x08,0x04,0x00,0x00,0x00,0x00,0x00},
    ['{' - 0x20] = {0x02,0x04,0x04,0x08,0x04,0x04,0x02},
    ['|' - 0x20] = {0x04,0x04,0x04,0x04,0x04,0x04,0x04},
    ['}' - 0x20] = {0x08,0x04,0x04,0x02,0x04,0x04,0x08},
    ['~' - 0x20] = {0x00,0x08,0x15,0x02,0x00,0x00,0x00}
};

static const uint8_t UI_CYR_GLYPHS[32][7] = {
    [0x0410 - 0x0410] = {0x04,0x0A,0x11,0x11,0x1F,0x11,0x11}, /* А */
    [0x0411 - 0x0410] = {0x1F,0x10,0x10,0x1E,0x11,0x11,0x1E}, /* Б */
    [0x0412 - 0x0410] = {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, /* В */
    [0x0413 - 0x0410] = {0x1F,0x10,0x10,0x10,0x10,0x10,0x10}, /* Г */
    [0x0414 - 0x0410] = {0x06,0x0A,0x0A,0x0A,0x0A,0x1F,0x11}, /* Д */
    [0x0415 - 0x0410] = {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, /* Е */
    [0x0416 - 0x0410] = {0x15,0x15,0x0E,0x04,0x0E,0x15,0x15}, /* Ж */
    [0x0417 - 0x0410] = {0x0E,0x11,0x01,0x06,0x01,0x11,0x0E}, /* З */
    [0x0418 - 0x0410] = {0x11,0x11,0x13,0x15,0x19,0x11,0x11}, /* И */
    [0x0419 - 0x0410] = {0x0A,0x04,0x11,0x13,0x15,0x19,0x11}, /* Й */
    [0x041A - 0x0410] = {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, /* К */
    [0x041B - 0x0410] = {0x07,0x09,0x09,0x09,0x09,0x09,0x11}, /* Л */
    [0x041C - 0x0410] = {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, /* М */
    [0x041D - 0x0410] = {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, /* Н */
    [0x041E - 0x0410] = {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, /* О */
    [0x041F - 0x0410] = {0x1F,0x11,0x11,0x11,0x11,0x11,0x11}, /* П */
    [0x0420 - 0x0410] = {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, /* Р */
    [0x0421 - 0x0410] = {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, /* С */
    [0x0422 - 0x0410] = {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, /* Т */
    [0x0423 - 0x0410] = {0x11,0x11,0x11,0x0F,0x01,0x11,0x0E}, /* У */
    [0x0424 - 0x0410] = {0x04,0x0E,0x15,0x15,0x15,0x0E,0x04}, /* Ф */
    [0x0425 - 0x0410] = {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, /* Х */
    [0x0426 - 0x0410] = {0x11,0x11,0x11,0x11,0x11,0x1F,0x01}, /* Ц */
    [0x0427 - 0x0410] = {0x11,0x11,0x11,0x0F,0x01,0x01,0x01}, /* Ч */
    [0x0428 - 0x0410] = {0x15,0x15,0x15,0x15,0x15,0x15,0x1F}, /* Ш */
    [0x0429 - 0x0410] = {0x15,0x15,0x15,0x15,0x15,0x1F,0x01}, /* Щ */
    [0x042A - 0x0410] = {0x18,0x08,0x08,0x0E,0x09,0x09,0x0E}, /* Ъ */
    [0x042B - 0x0410] = {0x11,0x11,0x11,0x19,0x15,0x15,0x19}, /* Ы */
    [0x042C - 0x0410] = {0x10,0x10,0x10,0x1E,0x11,0x11,0x1E}, /* Ь */
    [0x042D - 0x0410] = {0x0E,0x11,0x01,0x07,0x01,0x11,0x0E}, /* Э */
    [0x042E - 0x0410] = {0x12,0x15,0x15,0x1D,0x15,0x15,0x12}, /* Ю */
    [0x042F - 0x0410] = {0x0F,0x11,0x11,0x0F,0x05,0x09,0x11}  /* Я */
};

static const uint8_t UI_GLYPH_YO[7] = {0x0A,0x00,0x1F,0x10,0x1E,0x10,0x1F}; /* Ё */

static uint16_t utf8_next(const char **p) {
    const unsigned char *s = (const unsigned char *)(*p);
    if (!*s) return 0u;
    if (*s < 0x80u) {
        (*p)++;
        uint16_t c = *s;
        if (c >= 'a' && c <= 'z') c = (uint16_t)(c - 'a' + 'A');
        return c;
    }
    if ((s[0] & 0xE0u) == 0xC0u && (s[1] & 0xC0u) == 0x80u) {
        uint16_t cp = (uint16_t)(((s[0] & 0x1Fu) << 6u) | (s[1] & 0x3Fu));
        (*p) += 2;
        if (cp >= 0x0430u && cp <= 0x044Fu) cp -= 0x20u;
        else if (cp == 0x0451u) cp = 0x0401u; /* ё -> Ё */
        return cp;
    }
    (*p)++;
    while ((*(const unsigned char *)(*p) & 0xC0u) == 0x80u) (*p)++;
    return '?';
}

static int utf8_glyph_count(const char *utf8_text) {
    if (!utf8_text) return 0;
    const char *p = utf8_text;
    int cnt = 0;
    while (utf8_next(&p) != 0u) cnt++;
    return cnt;
}

static inline const uint8_t *ui_find_glyph(uint16_t code) {
    if ((uint32_t)code - 0x20u < 95u)   return UI_ASCII_GLYPHS[code - 0x20u];
    if ((uint32_t)code - 0x0410u < 32u) return UI_CYR_GLYPHS[code - 0x0410u];
    if (code == 0x0401u)                return UI_GLYPH_YO;
    return NULL;
}

/* 2D greedy rectangle merge over 5x7 glyph bitmap: ~3.5-4x fewer quads, zero overdraw */
static void ui_emit_glyph_greedy(vf_ui_layer_t layer, float cx, float y, float px_sz,
                                 uint32_t col_rgba, const uint8_t rows[7])
{
    uint8_t rem[7];
    memcpy(rem, rows, 7u);
    for (int r = 0; r < 7; ++r) {
        while (rem[r] != 0u) {
            int b0  = __builtin_ctz((unsigned int)rem[r]);
            int run = 1;
            while (b0 + run < 5 && ((rem[r] >> (b0 + run)) & 1u)) run++;
            uint8_t mask = (uint8_t)(((1u << run) - 1u) << b0);
            int h = 1;
            while (r + h < 7 && (rem[r + h] & mask) == mask) h++;
            for (int dy = 0; dy < h; ++dy) rem[r + dy] &= (uint8_t)~mask;
            int col_start = 5 - (b0 + run);
            vf_ui_rect(layer,
                       cx + (float)col_start * px_sz,
                       y  + (float)r * px_sz,
                       (float)run * px_sz,
                       (float)h * px_sz,
                       col_rgba, 0u, 0.0f, 0.0f);
        }
    }
}

void vf_ui_text(vf_ui_layer_t layer, float x, float y, float px_sz,
                uint32_t col_rgba, const char *utf8_text)
{
    if (!utf8_text) return;
    const char *p = utf8_text;
    float cx = x;
    uint16_t cp;
    while ((cp = utf8_next(&p)) != 0u) {
        const uint8_t *rows = ui_find_glyph(cp);
        if (rows) ui_emit_glyph_greedy(layer, cx, y, px_sz, col_rgba, rows);
        cx += 6.0f * px_sz;
    }
}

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

void vf_ui_end(void) {
    if (!g_ui.inited || !vf_vk_is_active()) return;
    uint32_t total = g_ui.bucket_cnt[0] + g_ui.bucket_cnt[1] + g_ui.bucket_cnt[2];
    static vf_ui_quad_t s_vk_packed[VF_UI_LAYER_COUNT * VF_UI_BUCKET_CAP];
    uint32_t off = 0u;
    for (int l = 0; l < VF_UI_LAYER_COUNT; ++l) {
        uint32_t cnt = g_ui.bucket_cnt[l];
        if (cnt > 0u) {
            memcpy(&s_vk_packed[off], g_ui.buckets[l], (size_t)cnt * sizeof(vf_ui_quad_t));
            off += cnt;
        }
    }
    const vf_ui_theme_t *th = vf_ui_get_theme();
    float clr[3] = { th->bg_r * 0.65f, th->bg_g * 0.65f, th->bg_b * 0.65f };
    vf_vk_render_ui(g_ui.fb_w, g_ui.fb_h, clr, s_vk_packed, total, g_ui.clip_rects, g_ui.clip_cnt);
}
