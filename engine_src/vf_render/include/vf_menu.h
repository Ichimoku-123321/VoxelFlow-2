#ifndef VF_MENU_H
#define VF_MENU_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VF_CONSOLE_LOG_CAP   64u
#define VF_CONSOLE_LINE_MAX 256u

typedef struct vf_console_view_s {
    const char (*lines)[VF_CONSOLE_LINE_MAX];
    uint32_t    log_head;
    uint32_t    log_count;
    const char *input;
    uint32_t    len;
    uint32_t    cursor;
    uint32_t    sel_start;
    uint32_t    sel_end;
    int         open;
    const char *tab_hint;
} vf_console_view_t;

/* Pure Vulkan 1.3 / DOD UI Menu, HUD, Inventory & Babbage Debugger API */
void vf_menu_set_ui_cfg_path(const char *path);
void vf_menu_add_scroll(float dy);
int  vf_menu_get_fps_limit(void);
void vf_menu_draw_hud(int fb_w, int fb_h, int fps, float x, float y, float z, int sections, int vk_ok, int sel_slot);
int  vf_menu_render_main_menu(int fb_w, int fb_h, float mouse_x, float mouse_y, int mouse_down);
void vf_menu_draw_inventory(int fb_w, int fb_h, float mouse_x, float mouse_y,
                            int lmb_down, int rmb_down, int shift_down, int ctrl_down,
                            int q_edge, int key_1to9);
void vf_menu_draw_dev_tilde(int fb_w, int fb_h, float mouse_x, float mouse_y, int mouse_down,
                            float *io_time_u, float *io_time_scale);
void vf_menu_render_console_view(int fb_w, int fb_h, const vf_console_view_t *v);

#ifdef __cplusplus
}
#endif

#endif /* VF_MENU_H */
