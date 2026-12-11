#ifndef VF_RENDER_H
#define VF_RENDER_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow Render Core — Pure C11 DOD Types (Vulkan 1.3 Only, Zero OpenGL)
 * - 8-byte solid cube faces (SSBO Programmable Vertex Pulling)
 * - 48-byte std430 GPU lights & dynamic instances
 * - Per-layer texture metadata SSBO bitfield (SSOT for shaders)
 * ============================================================================ */

#define VF_CHUNK_SIZE       16u
#define VF_CHUNK_VOXELS     4096u   /* 16 * 16 * 16 */
#define VF_WORLD_MAX_FACES  4194304u
#define VF_MAX_GPU_LIGHTS   4096u
#include "vf_ssot_ids.h"

/* Moved to vf_ssot_ids.h */

/* Moved to vf_ssot_ids.h */

enum {
    VF_LIGHT_SUN   = 0u,
    VF_LIGHT_POINT = 1u,
    VF_LIGHT_SPOT  = 2u
};

/* 8-byte packed solid cube face */
typedef uint64_t vf_solid_face_t;

static inline vf_solid_face_t vf_pack_solid_face(
    uint32_t x, uint32_t y, uint32_t z, uint32_t norm, uint32_t tex_layer,
    uint32_t w, uint32_t h, uint32_t ao, uint32_t rgb12, uint32_t sky4)
{
    uint32_t lo = (x & 31u)
                | ((y & 31u) << 5)
                | ((z & 31u) << 10)
                | ((norm & 7u) << 15)
                | ((tex_layer & 0x3FFFu) << 18);
    uint32_t hi = (w & 15u)
                | ((h & 15u) << 4)
                | ((ao & 0xFFu) << 8)
                | ((rgb12 & 0xFFFu) << 16)
                | ((sky4 & 15u) << 28);
    return ((uint64_t)hi << 32) | (uint64_t)lo;
}

/* 48-byte std430 GPU light descriptor (Sun / Point Lamp / Spotlight) */
typedef struct vf_gpu_light {
    float    pos[3];     /* World position (or direction toward sun for SUN) */
    float    radius;     /* Max range in blocks (ignored for SUN) */
    float    color[3];   /* Linear RGB intensity */
    uint32_t type;       /* VF_LIGHT_SUN / VF_LIGHT_POINT / VF_LIGHT_SPOT */
    float    dir[3];     /* Spot direction */
    float    cos_outer;  /* Outer cone cosine for SPOT */
} vf_gpu_light_t;

/* 16-byte VkDrawIndirectCommand */
typedef struct vf_draw_indirect_cmd {
    uint32_t count;         /* face_count * 6 vertices */
    uint32_t instanceCount; /* 1 */
    uint32_t first;         /* first_face * 6 */
    uint32_t baseInstance;  /* section_id -> gl_BaseInstance in GLSL 460 */
} vf_draw_indirect_cmd_t;

typedef struct vf_section_origin {
    int32_t x, y, z, _pad;  /* Section world origin (block coords) */
} vf_section_origin_t;

/* 48-byte std430 instance record for smooth continuous-float dynamic bodies */
typedef struct vf_dyn_instance {
    float    pos[3];        /* Continuous world pos (center X, bottom Y, center Z) */
    float    deform;        /* Volume-preserving vertical squash/stretch (or hinge child_z) */
    float    size[3];       /* Full width X, height Y, depth Z */
    float    rot_y;         /* Tumble/yaw angle in radians */
    float    bend[2];       /* Parabolic lateral bend (or hinge pitch, child_y) */
    uint32_t tex_layer;     /* Texture array layer */
    uint32_t segs;          /* Vertical segments (0x80000000u = hinged bone) */
} vf_dyn_instance_t;

typedef struct vf_frustum_planes {
    float p[6][4]; /* ax + by + cz + d >= 0 */
} vf_frustum_planes_t;

/* Fast branchless AABB vs 6-plane frustum test for 16x16x16 section (returns 1 if visible) */
static inline int vf_frustum_test_section(const vf_frustum_planes_t *f, float min_x, float min_y, float min_z) {
    float max_x = min_x + 16.0f;
    float max_y = min_y + 16.0f;
    float max_z = min_z + 16.0f;
    for (int i = 0; i < 6; ++i) {
        float px = (f->p[i][0] >= 0.0f) ? max_x : min_x;
        float py = (f->p[i][1] >= 0.0f) ? max_y : min_y;
        float pz = (f->p[i][2] >= 0.0f) ? max_z : min_z;
        if (f->p[i][0] * px + f->p[i][1] * py + f->p[i][2] * pz + f->p[i][3] < 0.0f) {
            return 0;
        }
    }
    return 1;
}

#ifdef __cplusplus
}
#endif

#endif /* VF_RENDER_H */
