#ifndef VF_STONE_WORLD_H
#define VF_STONE_WORLD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow Pure C11 DOD Engine (Stage 2 — Bitmask + Palette + AVX1 Physics)
 * - 1-bit world occupancy grid (512B/section) + 2/4/16-bit block palette
 * - Binary Greedy Meshing (w x h up to 16x16) for ALL mixed/built sections
 * - 6-plane Frustum Culling before glMultiDrawArraysIndirect
 * - Universal AoSoA<8> AVX1 Physics Pool (Swept AABB 60 TPS, bounce, squash)
 * ============================================================================ */

enum {
    VF_ST_AIR    = 0,
    VF_ST_DIRT   = 1,
    VF_ST_COBBLE = 2,
    VF_ST_STONE  = 3,
    VF_ST_COUNT  = 4
};

void vf_stone_init(uint16_t dirt_tex, uint16_t cobble_tex, uint16_t stone_tex, const char *save_path);
void vf_stone_set_destroy_stages(const int32_t stages10[10]);
void vf_stone_save(void);
void vf_stone_step(float frame_dt, float fwd, float strafe, int jump_up, int down, int fast,
                   int toggle_fly, float yaw_deg, float pitch_deg, int render_dist_chunks);
void vf_stone_break(void);
void vf_stone_place(void);
void vf_stone_throw_item(float yaw_deg, float pitch_deg);
void vf_stone_select(int slot_1_to_9);

typedef struct vf_inv_slot {
    uint16_t item_id; /* 0 = empty, 1 = DIRT, 2 = COBBLE, 3 = STONE */
    uint8_t  count;   /* 0..64 */
    uint8_t  flags;
} vf_inv_slot_t;

void vf_stone_inv_get_all(vf_inv_slot_t out36[36], vf_inv_slot_t *out_cursor);
void vf_stone_inv_click(int slot_idx, int right_click);
void vf_stone_inv_handle_input(int hovered_slot, int inside_panel,
                               int lmb_down, int rmb_down,
                               int shift_down, int ctrl_down,
                               int q_edge, int key_1to9, float dt);
void vf_stone_scroll_slot(int delta);

int  vf_stone_get_selected(void);
void vf_stone_draw(int fb_w, int fb_h, float yaw_deg, float pitch_deg, int render_dist_chunks);
void vf_stone_get_pos(float out3[3]);
int  vf_stone_get_sec_count(void);
int  vf_stone_is_gl_ok(void);
int  vf_stone_is_flying(void);
int  vf_stone_get_body_count(void);
float vf_stone_get_durability(void);

/* Real Sun (40m day / 20m night C^inf smooth) & Decoupled Moon controls */
void  vf_stone_upload_sky_textures(const uint8_t *sun_rgba32, const uint8_t *moon_rgba32);
void  vf_stone_set_time_u(float u);
float vf_stone_get_time_u(void);
void  vf_stone_set_time_scale(float scale);
float vf_stone_get_time_scale(void);
void  vf_stone_get_sky_clear(float out3[3]);
void  vf_stone_set_blur(float amount);

#ifdef __cplusplus
}
#endif

#endif /* VF_STONE_WORLD_H */
