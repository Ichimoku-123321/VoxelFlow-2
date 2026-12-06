#ifndef VF_GL46_ITEMS_H
#define VF_GL46_ITEMS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow Pure OpenGL 4.6 DSA 3D Weapon & Combat Inventory Renderer (C11)
 * - Direct State Access (glCreateBuffers, glNamedBufferStorage, glCreateVertexArrays)
 * - Renders ground items & full Combat Inventory UI (3D slots + 40% reserve + 3D character)
 * ============================================================================ */

int  vf_gl46_items_init(void);
void vf_gl46_items_shutdown(void);

/* Renders all active C11 ground weapons using GL 4.6 DSA + GLSL 460 shader */
void vf_gl46_render_ground_items(const float *view_proj_16, float cam_x, float cam_y, float cam_z);

/* Renders the full Combat Inventory screen in OpenGL 4.6 DSA:
 * - Left: 3 3D weapon slots (Melee, Ranged, Universal)
 * - Center/Bottom: 40% architectural reserve zone
 * - Right: Large 3D character slightly turned left-side, cycling procedural animations */
void vf_gl46_render_duelists(const float *view_proj_16, float cam_x, float cam_y, float cam_z);

void vf_gl46_render_combat_inventory(int fb_w, int fb_h, float norm_mx, float norm_my,
                                     float time_sec, int hovered_slot);

#ifdef __cplusplus
}
#endif

#endif /* VF_GL46_ITEMS_H */
