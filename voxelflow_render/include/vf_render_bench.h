#ifndef VF_RENDER_BENCH_H
#define VF_RENDER_BENCH_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow OpenGL 4.6 AZDO Stress Benchmark (1024 Chunk Sections, 1 Draw Call)
 * - Measures pure C11 meshing time (ms), 8-byte SSBO VRAM (MB), and live GPU draw
 * ============================================================================ */

typedef struct vf_render_bench_stats {
    int      enabled;
    uint32_t section_count;
    uint32_t total_faces;
    float    mesh_time_ms;
    float    vram_ssbo_mb;
    float    last_draw_ms;
} vf_render_bench_stats_t;

int  vf_render_bench_toggle(float origin_x, float origin_y, float origin_z);
int  vf_render_bench_is_enabled(void);
void vf_render_bench_draw(const float vp16[16], float cam_x, float cam_y, float cam_z,
                          float dir_x, float dir_y, float dir_z);
void vf_render_bench_get_stats(vf_render_bench_stats_t *out);

#ifdef __cplusplus
}
#endif

#endif /* VF_RENDER_BENCH_H */
