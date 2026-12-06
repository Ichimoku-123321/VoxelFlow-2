#ifndef VF_GL46_MENU_H
#define VF_GL46_MENU_H

#ifdef __cplusplus
extern "C" {
#endif

/* Renders standalone OpenGL 4.6 DSA main menu (2 buttons: PLAY [stub] & EXIT).
 * Returns 1 if EXIT was clicked, 0 otherwise. */
void vf_gl46_set_ui_cfg_path(const char *path);
void vf_gl46_add_scroll(float dy);
int  vf_gl46_get_fps_limit(void);
void vf_gl46_draw_hud(int fb_w, int fb_h, int fps, float x, float y, float z, int sections, int gl_ok, int sel_slot);
int vf_gl46_render_main_menu(int fb_w, int fb_h, float mouse_x, float mouse_y, int mouse_down);
void vf_gl46_draw_inventory(int fb_w, int fb_h, float mouse_x, float mouse_y,
                             int lmb_down, int rmb_down, int shift_down, int ctrl_down,
                             int q_edge, int key_1to9);
void vf_gl46_draw_dev_tilde(int fb_w, int fb_h, float mouse_x, float mouse_y, int mouse_down,
                            float *io_time_u, float *io_time_scale);

#ifdef __cplusplus
}
#endif

#endif /* VF_GL46_MENU_H */
