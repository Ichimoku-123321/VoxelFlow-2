#include "vf_ui_internal.h"

_Static_assert(sizeof(vf_ui_quad_t) == 48, "vf_ui_quad_t must be 48 bytes for std430");

vf_ui_ctx_t g_ui;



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

ui_anim_slot_t *ui_get_anim(uint64_t id) {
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
