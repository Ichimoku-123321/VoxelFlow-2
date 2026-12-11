#ifndef VF_UI_INTERNAL_H
#define VF_UI_INTERNAL_H

#define _POSIX_C_SOURCE 200809L
#include "vf_ui.h"
#include "vf_vk_backend.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct ui_anim_slot {
    uint64_t id;
    float    hover_t;
    float    press_t;
    float    value_t;
    uint32_t last_frame;
    uint8_t  occupied;
} ui_anim_slot_t;

typedef struct vf_ui_ctx {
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
} vf_ui_ctx_t;

extern vf_ui_ctx_t g_ui;


ui_anim_slot_t *ui_get_anim(uint64_t id);
int utf8_glyph_count(const char *utf8_text);

#endif /* VF_UI_INTERNAL_H */
