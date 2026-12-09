#ifndef VF_UI_H
#define VF_UI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow C11 DOD Immediate-Mode 2D UI Engine (Step 3 Foundation)
 * - 3 fixed layer buckets (HUD, MENU, POPUP) merged into 1 SSBO + 1 Draw Call
 * - clip_rects[64] UBO with gl_FragCoord discard (zero-cost infinite scroll)
 * - 512-slot open-addressing animation hash table with last_frame staleness reset
 * - SDF rounded rect + crisp border + UTF-8 Latin/Cyrillic 5x7 text in 1 shader
 * ============================================================================ */

typedef enum vf_ui_layer {
    VF_UI_LAYER_HUD   = 0,
    VF_UI_LAYER_MENU  = 1,
    VF_UI_LAYER_POPUP = 2,
    VF_UI_LAYER_COUNT = 3
} vf_ui_layer_t;

#define VF_UI_MAX_CLIPS        64u
#define VF_UI_BUCKET_CAP       4096u
#define VF_UI_STATE_CAP        512u

/* 48-byte std430 GPU quad record */
typedef struct vf_ui_quad {
    float    rect[4];        /* x, y, w, h in pixels (top-left origin) */
    uint32_t col_rgba;       /* packed RGBA8 */
    uint32_t border_rgba;    /* packed RGBA8 */
    float    radius;         /* corner radius in px */
    float    border_px;      /* border thickness in px */
    uint32_t clip_id;        /* index into clip_rects[64], 0 = full screen */
    uint32_t flags;          /* bit 0: solid/SDF box */
    uint32_t _pad[2];        /* pad to 48B for GLSL std430 vec4 alignment */
} vf_ui_quad_t;


typedef struct vf_ui_theme {
    float bg_r, bg_g, bg_b, bg_a;
    float slot_r, slot_g, slot_b, slot_a;
    float accent_r, accent_g, accent_b;
    float border_r, border_g, border_b;
    float text_r, text_g, text_b;
    float crosshair_r, crosshair_g, crosshair_b, crosshair_a;
    float radius;
    float border_px;
    float hud_scale;
    float crosshair_px;
    int   blur_enabled;
    int   vsync;
    int   fps_limit; /* 0 = unlimited, 30..240 */
} vf_ui_theme_t;

enum {
    VF_UI_THEME_VOXELFLOW = 0,
    VF_UI_THEME_VANILLA   = 1
};

vf_ui_theme_t *vf_ui_get_theme(void);
void vf_ui_apply_preset(int preset_id);
int  vf_ui_save_theme(const char *path);
int  vf_ui_load_theme(const char *path);

int  vf_ui_init(void);
void vf_ui_upload_dirt_tex(const uint8_t *rgba16);
void vf_ui_upload_icon_tex(uint32_t layer, const uint8_t *rgba16);
void vf_ui_set_scene_tex(uint32_t tex_id);
void vf_ui_destroy(void);

void vf_ui_begin(int fb_w, int fb_h, float mx, float my, int mouse_down, float scroll_dy, float dt);
void vf_ui_end(void);


typedef struct vf_rect {
    float x, y, w, h;
} vf_rect_t;

vf_rect_t vf_ui_screen_rect(void);
float     vf_ui_vw(float frac);
float     vf_ui_vh(float frac);
vf_rect_t vf_ui_rect_center(float w, float h);
vf_rect_t vf_ui_rect_pad(vf_rect_t r, float pad_px);
vf_rect_t vf_ui_cut_left(vf_rect_t *r, float w);
vf_rect_t vf_ui_cut_right(vf_rect_t *r, float w);
vf_rect_t vf_ui_cut_top(vf_rect_t *r, float h);
vf_rect_t vf_ui_cut_bottom(vf_rect_t *r, float h);
uint16_t  vf_ui_push_clip_rect(vf_rect_t r);

/* Clipping / Scissor without breaking 1-draw-call batch */
uint16_t vf_ui_push_clip(float x, float y, float w, float h);
void     vf_ui_pop_clip(void);

/* O(1) helper for infinite virtualized scroll lists */
void vf_ui_scroll_visible_range(float scroll_y, float view_h, float item_h,
                                uint32_t total_count, uint32_t *out_first, uint32_t *out_last);

/* Deterministic 64-bit widget ID hash */
uint64_t vf_ui_id(const char *label);

/* Primitives & Widgets */
enum {
    VF_UI_BOX_FLAT      = 1u,
    VF_UI_BOX_WHEEL     = 2u,
    VF_UI_BOX_BEVEL_BTN = 3u,
    VF_UI_BOX_SLOT      = 4u,
    VF_UI_BOX_SLOT_ACT  = 5u,
    VF_UI_BOX_TILED_BG  = 6u,
    VF_UI_BOX_ICON      = 7u,
    VF_UI_BOX_BLOCK3D   = 9u,
    VF_UI_BOX_SLAB3D    = 10u,
    VF_UI_BOX_PLATE3D   = 11u,
    VF_UI_BOX_CROSSHAIR = 8u
};

void vf_ui_rect_ex(vf_ui_layer_t layer, float x, float y, float w, float h,
                   uint32_t col_rgba, uint32_t border_rgba, float radius, float border_px, uint32_t flags);
void vf_ui_rect(vf_ui_layer_t layer, float x, float y, float w, float h,
                uint32_t col_rgba, uint32_t border_rgba, float radius, float border_px);

void vf_ui_text(vf_ui_layer_t layer, float x, float y, float px_sz,
                uint32_t col_rgba, const char *utf8_text);

int  vf_ui_button(vf_ui_layer_t layer, uint64_t id, float x, float y, float w, float h,
                  const char *utf8_label);
int  vf_ui_button_ex(vf_ui_layer_t layer, uint64_t id, float x, float y, float w, float h,
                     const char *utf8_label, int selected, int locked);

int  vf_ui_slider(vf_ui_layer_t layer, uint64_t id, float x, float y, float w, float h,
                  float *io_val, float min_v, float max_v, const char *utf8_label);

void vf_ui_tooltip(float x, float y, const char *utf8_text);
int  vf_ui_color_wheel(vf_ui_layer_t layer, uint64_t id, float x, float y, float size,
                       float *io_r, float *io_g, float *io_b);
float vf_ui_get_scroll_dy(void);

static inline uint32_t vf_ui_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return (uint32_t)r | ((uint32_t)g << 8u) | ((uint32_t)b << 16u) | ((uint32_t)a << 24u);
}

#ifdef __cplusplus
}
#endif

#endif /* VF_UI_H */
