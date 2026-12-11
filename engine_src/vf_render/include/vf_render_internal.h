#ifndef VF_RENDER_INTERNAL_H
#define VF_RENDER_INTERNAL_H

#include "vf_physics_internal.h"
#include "vf_task_dag.h"
#include "vf_ui.h"
#include "vf_vk_backend.h"
#include "vf_render.h"

/* L4 owned render / mesher state */
#define STATIC_FACE_LIMIT          VF_WORLD_MAX_FACES
#define VF_MAX_MESH_JOBS_PER_FRAME 2048u

typedef struct vf_mesh_job {
    int32_t          slot_idx;
    uint32_t         face_count;
    vf_solid_face_t *faces;
} vf_mesh_job_t;

extern vf_draw_indirect_cmd_t *g_cmds;
extern vf_dag_scheduler_t     *g_dag;
extern vf_frame_arena_t        g_mesh_arena;
extern int                     g_mesh_arena_ready;
extern vf_solid_face_t        *g_worker_mesh_scratch;
extern vf_mesh_job_t           g_mesh_jobs[VF_MAX_MESH_JOBS_PER_FRAME];

void solve_section_light_cross(int32_t slot_idx);
void mesh_job_kernel(uint32_t worker_id, uint32_t slice_start,
                     uint32_t slice_count, void *user_data);
void upload_meshed_jobs_gl(uint32_t job_count);
void compute_celestials(float sun_dir[3], float moon_dir[3],
                        float sky_col[3], float sun_col[3], float moon_col[3],
                        float ambient[3], float *out_sun_alpha, float *out_moon_alpha);


uint32_t build_dynamic_instances(vf_dyn_instance_t *out, uint32_t max_cnt, float alpha);
void sync_occ_hierarchy_gpu(const float cam[3]);

#endif /* VF_RENDER_INTERNAL_H */
