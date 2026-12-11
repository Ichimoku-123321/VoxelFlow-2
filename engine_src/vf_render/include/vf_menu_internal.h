#ifndef VF_MENU_INTERNAL_H
#define VF_MENU_INTERNAL_H

#define _POSIX_C_SOURCE 200809L
#include "vf_menu.h"
#include "vf_ui.h"
#include "vf_shape.h"
#include "vf_vk_backend.h"
#include "vf_stone_world.h"
#include "vf_render.h"
#include "vf_tool.h"
#include <stdio.h>
#include <string.h>

extern float g_scroll_y;
extern float g_inv_wheel_dy;
extern char  g_cfg_path[512];

static inline uint8_t ftou8(float v) {
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    return (uint8_t)(v * 255.0f + 0.5f);
}

static inline uint32_t th_col(float r, float g, float b, float a) {
    return vf_ui_rgba(ftou8(r), ftou8(g), ftou8(b), ftou8(a));
}

static inline int menu_utf8_len(const char *s) {
    int n = 0;
    if (!s) return 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        if ((*p & 0xC0u) != 0x80u) n++;
    }
    return n;
}

/* SSOT branchless lookup (Law #3): zero hardcoded texture IDs in UI */
static inline uint32_t ui_item_box_mode(const vf_block_def_t *def) {
    static const uint32_t LUT[4] = {
        VF_UI_BOX_ICON, VF_UI_BOX_BLOCK3D, VF_UI_BOX_SLAB3D, VF_UI_BOX_PLATE3D
    };
    return def ? LUT[VF_BLK_UI_BOX_MODE(def) & 3u] : VF_UI_BOX_ICON;
}

void vf_menu_draw_item_icon(vf_ui_layer_t layer, float x, float y, float sq, vf_inv_slot_t s, uint32_t tx_c);
int  vf_menu_draw_babbage_ui(int fb_w, int fb_h, float mouse_x, float mouse_y,
                             int lmb_edge, int rmb_edge, int shift_down);


int vf_menu_draw_container_ui(float mouse_x, float mouse_y, int lmb_down, int rmb_down, int lmb_edge, int rmb_edge, int shift_down, int ctrl_down, int q_edge, int key_1to9);

#endif /* VF_MENU_INTERNAL_H */
