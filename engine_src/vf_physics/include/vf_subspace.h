#ifndef VF_SUBSPACE_H
#define VF_SUBSPACE_H

/* ============================================================================
 * VoxelFlow 8D-1 — 6-DOF Subspace Bodies (body_id > 0), Anchor & Hinge 360
 *  - Pure C11 DOD, SoA layout, zero OOP, zero heap alloc in tick
 *  - 64 body slots (0 = static world, 1..63 = dynamic/articulated bodies)
 *  - Max kinematic hierarchy depth = 2 (root -> child -> grandchild)
 *  - 32-byte std430 GPU transform packet (binding 14 in Vulkan 1.3)
 * ============================================================================ */

#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include <string.h>
#include "vf_shape.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VF_BODY_MAX             64u
#define VF_BODY_MAX_DEPTH       2u
#define VF_BODY_MAX_BFS_BLOCKS  4096u

#define VF_BODY_F_ACTIVE        (1u << 0u)
#define VF_BODY_F_DRYDOCK       (1u << 1u)
#define VF_BODY_F_LOCKED        (1u << 2u)
#define VF_BODY_F_CHILD         (1u << 3u)
#define VF_BODY_F_COUPLED       (1u << 4u)

#define VF_JOINT_HINGE          0u
#define VF_JOINT_SLIDER         1u

#define VF_HINGE_MODE_SERVO     0u
#define VF_HINGE_MODE_MOTOR     1u
#define VF_SLIDER_MODE_POS      0u
#define VF_SLIDER_MODE_VEL      1u

#define VF_PI_F                 3.14159265358979323846f
#define VF_TAU_F                6.28318530717958647692f

typedef struct vf_vk_body_xform {
    float pos_scale[4]; /* xyz = world origin of body local (0,0,0), w = scale (1.0) */
    float quat[4];      /* xyzw unit quaternion */
} vf_vk_body_xform_t;
_Static_assert(sizeof(vf_vk_body_xform_t) == 32u, "vf_vk_body_xform_t must be 32B");

typedef struct vf_body_pool {
    uint8_t  used[VF_BODY_MAX];
    uint8_t  flags[VF_BODY_MAX];
    uint8_t  parent_id[VF_BODY_MAX];
    uint8_t  depth[VF_BODY_MAX];
    uint32_t block_count[VF_BODY_MAX];

    /* Kinematics (current + previous for render alpha interpolation) */
    float    pos[VF_BODY_MAX][3];
    float    prev_pos[VF_BODY_MAX][3];
    float    quat[VF_BODY_MAX][4];      /* x, y, z, w */
    float    prev_quat[VF_BODY_MAX][4];
    float    vel[VF_BODY_MAX][3];
    float    ang_vel[VF_BODY_MAX][3];
    float    com[VF_BODY_MAX][3];
    float    mass[VF_BODY_MAX];
    float    inv_mass[VF_BODY_MAX];
    float    inv_inertia[VF_BODY_MAX][3];
    int32_t  min_b[VF_BODY_MAX][3];
    int32_t  max_b[VF_BODY_MAX][3];

    /* Per-tick world-space force & torque accumulators */
    float    force_acc[VF_BODY_MAX][3];
    float    torque_acc[VF_BODY_MAX][3];

    /* Child joint state (hinge_360 & linear_slider) */
    uint8_t  joint_type[VF_BODY_MAX];   /* 0=VF_JOINT_HINGE, 1=VF_JOINT_SLIDER */
    uint8_t  joint_axis[VF_BODY_MAX];   /* hinge: vf_axis_vec3; slider: g_rs.facing */
    uint8_t  joint_mode[VF_BODY_MAX];   /* hinge: 0=Servo,1=Motor; slider: 0=POS,1=VEL */
    float    pivot_parent[VF_BODY_MAX][3];
    float    pivot_child[VF_BODY_MAX][3];
    float    joint_angle[VF_BODY_MAX];
    float    joint_target[VF_BODY_MAX];
    float    joint_pos[VF_BODY_MAX];    /* slider stroke in blocks [0.0f, 16.0f] */
    uint16_t rs_node_id[VF_BODY_MAX];   /* linked anchor / hinge / slider redstone node */
} vf_body_pool_t;

/* ============================================================================
 * Pure C11 Quaternion Math (xyzw layout)
 * ============================================================================ */
static inline void vf_quat_identity(float q[4]) {
    q[0] = 0.0f; q[1] = 0.0f; q[2] = 0.0f; q[3] = 1.0f;
}

static inline void vf_quat_norm(float q[4]) {
    float len2 = q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3];
    if (len2 > 1e-12f) {
        float inv = 1.0f / sqrtf(len2);
        q[0] *= inv; q[1] *= inv; q[2] *= inv; q[3] *= inv;
    } else {
        vf_quat_identity(q);
    }
}

static inline void vf_quat_mul(float out[4], const float a[4], const float b[4]) {
    float x = a[3]*b[0] + a[0]*b[3] + a[1]*b[2] - a[2]*b[1];
    float y = a[3]*b[1] - a[0]*b[2] + a[1]*b[3] + a[2]*b[0];
    float z = a[3]*b[2] + a[0]*b[1] - a[1]*b[0] + a[2]*b[3];
    float w = a[3]*b[3] - a[0]*b[0] - a[1]*b[1] - a[2]*b[2];
    out[0] = x; out[1] = y; out[2] = z; out[3] = w;
}

static inline void vf_quat_from_axis_angle(float out[4], const float axis[3], float rad) {
    float half = rad * 0.5f;
    float s = sinf(half);
    float c = cosf(half);
    float al2 = axis[0]*axis[0] + axis[1]*axis[1] + axis[2]*axis[2];
    float inv = (al2 > 1e-12f) ? (1.0f / sqrtf(al2)) : 0.0f;
    out[0] = axis[0] * inv * s;
    out[1] = axis[1] * inv * s;
    out[2] = axis[2] * inv * s;
    out[3] = c;
    vf_quat_norm(out);
}

static inline void vf_quat_nlerp(float out[4], const float a[4], const float b[4], float t) {
    float dot = a[0]*b[0] + a[1]*b[1] + a[2]*b[2] + a[3]*b[3];
    float sgn = (dot < 0.0f) ? -1.0f : 1.0f;
    float it  = 1.0f - t;
    out[0] = a[0]*it + b[0]*sgn*t;
    out[1] = a[1]*it + b[1]*sgn*t;
    out[2] = a[2]*it + b[2]*sgn*t;
    out[3] = a[3]*it + b[3]*sgn*t;
    vf_quat_norm(out);
}

static inline void vf_quat_rot_vec3(float out[3], const float q[4], const float v[3]) {
    float tx = 2.0f * (q[1]*v[2] - q[2]*v[1]);
    float ty = 2.0f * (q[2]*v[0] - q[0]*v[2]);
    float tz = 2.0f * (q[0]*v[1] - q[1]*v[0]);
    float cx = q[1]*tz - q[2]*ty;
    float cy = q[2]*tx - q[0]*tz;
    float cz = q[0]*ty - q[1]*tx;
    out[0] = v[0] + q[3]*tx + cx;
    out[1] = v[1] + q[3]*ty + cy;
    out[2] = v[2] + q[3]*tz + cz;
}

static inline void vf_quat_inv_rot_vec3(float out[3], const float q[4], const float v[3]) {
    float qi[4] = { -q[0], -q[1], -q[2], q[3] };
    vf_quat_rot_vec3(out, qi, v);
}

/* Intrinsic YXZ (yaw around Y, pitch around X, roll around Z) in radians */
static inline void vf_quat_from_euler(float out[4], float yaw_rad, float pitch_rad, float roll_rad) {
    float qy[4], qp[4], qr[4], tmp[4];
    const float ay[3] = { 0.0f, 1.0f, 0.0f };
    const float ax[3] = { 1.0f, 0.0f, 0.0f };
    const float az[3] = { 0.0f, 0.0f, 1.0f };
    vf_quat_from_axis_angle(qy, ay, yaw_rad);
    vf_quat_from_axis_angle(qp, ax, pitch_rad);
    vf_quat_from_axis_angle(qr, az, roll_rad);
    vf_quat_mul(tmp, qy, qp);
    vf_quat_mul(out, tmp, qr);
    vf_quat_norm(out);
}

static inline void vf_axis_vec3(uint8_t axis, float out[3]) {
    static const float AX[6][3] = {
        {  0.0f,  0.0f,  1.0f }, /* 0: +Z */
        {  0.0f,  0.0f, -1.0f }, /* 1: -Z */
        {  1.0f,  0.0f,  0.0f }, /* 2: +X */
        { -1.0f,  0.0f,  0.0f }, /* 3: -X */
        {  0.0f,  1.0f,  0.0f }, /* 4: +Y */
        {  0.0f, -1.0f,  0.0f }  /* 5: -Y */
    };
    const float *a = AX[axis % 6u];
    out[0] = a[0]; out[1] = a[1]; out[2] = a[2];
}

/* Unified g_rs.facing[] axis helper: 0=-Z(N), 1=+Z(S), 2=+X(E), 3=-X(W), 4=+Y(U), 5=-Y(D) */
static inline void vf_rs_facing_vec3(uint8_t facing, float out[3]) {
    static const float RS_AX[6][3] = {
        {  0.0f,  0.0f, -1.0f }, /* 0: N (-Z) */
        {  0.0f,  0.0f,  1.0f }, /* 1: S (+Z) */
        {  1.0f,  0.0f,  0.0f }, /* 2: E (+X) */
        { -1.0f,  0.0f,  0.0f }, /* 3: W (-X) */
        {  0.0f,  1.0f,  0.0f }, /* 4: U (+Y) */
        {  0.0f, -1.0f,  0.0f }  /* 5: D (-Y) */
    };
    const float *a = RS_AX[facing % 6u];
    out[0] = a[0]; out[1] = a[1]; out[2] = a[2];
}

/* World-space body API (implemented in vf_world_body.c) */
extern vf_body_pool_t g_bodies;

void     vf_body_init(void);
uint16_t vf_body_alloc(void);
void     vf_body_free(uint16_t bid);
int      vf_body_is_natural_ground(uint16_t blk_id);
uint16_t vf_body_detach_from_anchor(int32_t ax, int32_t ay, int32_t az);
uint16_t vf_body_attach_hinge(uint16_t parent_bid, int32_t hx, int32_t hy, int32_t hz,
                              uint8_t axis, uint16_t rs_nid);
void     vf_body_detach_hinge_node(uint16_t rs_nid);
int      vf_body_toggle_drydock(uint16_t bid);
int      vf_body_set_drydock(uint16_t bid, int on);
int      vf_body_set_rot_euler(uint16_t bid, float yaw_deg, float pitch_deg, float roll_deg);
int      vf_body_toggle_hinge_mode(uint16_t rs_nid);
void     vf_body_recompute_bounds(uint16_t bid, int32_t lx, int32_t ly, int32_t lz, uint16_t old_blk, uint16_t new_blk);
void     vf_body_step_all(float dt);
void     vf_quat_to_euler_yxz(const float q[4], float *out_yaw, float *out_pitch, float *out_roll);
void     vf_body_carry_player(uint16_t bid, const float prev_p[3], const float prev_q[4]);
typedef struct vf_coupler_save_rec {
    uint16_t ba, bb;
    uint8_t  has_b, mode, _pad[2];
    int32_t  ax, ay, az;
    int32_t  bx, by, bz;
    float    rel_pos[3];
    float    rel_quat[4];
} vf_coupler_save_rec_t;
_Static_assert(sizeof(vf_coupler_save_rec_t) == 60u, "vf_coupler_save_rec_t must be 60B");

uint32_t vf_body_get_block_boxes(uint16_t bid, int32_t bx, int32_t by, int32_t bz,
                                 vf_subbox_t out_boxes[5], int for_collision);
int      vf_body_raycast_all(const float cam[3], const float dir[3], float max_dist,
                             uint16_t *out_bid, int32_t *out_x, int32_t *out_y, int32_t *out_z,
                             int32_t *out_nx, int32_t *out_ny, int32_t *out_nz, float *out_t,
                             float *out_fx, float *out_fy, float *out_fz);
void     vf_body_collide_and_carry_player(uint16_t bid, const float prev_p[3], const float prev_q[4]);
void     vf_body_collide_world(uint16_t bid);
void     vf_body_recompute_bounds_mass(uint16_t bid);
void     vf_subspace_step_joints(float dt);
void     vf_subspace_step_imu(void);
void     vf_subspace_aero_init(void);
void     vf_subspace_step_aero(float dt);
void     vf_subspace_aero_eval_propellers_scalar(uint32_t n,
             const float *rx, const float *ry, const float *rz,
             const float *dx, const float *dy, const float *dz, const float *thrust,
             float *fx, float *fy, float *fz, float *tx, float *ty, float *tz);
void     vf_subspace_aero_eval_propellers(uint32_t n,
             const float *rx, const float *ry, const float *rz,
             const float *dx, const float *dy, const float *dz, const float *thrust,
             float *fx, float *fy, float *fz, float *tx, float *ty, float *tz);
void     vf_subspace_coupler_init(void);
void     vf_subspace_step_couplers(void);
void     vf_subspace_apply_coupled_bodies(void);
uint32_t vf_coupler_export(vf_coupler_save_rec_t *out, uint32_t cap);
void     vf_coupler_import(const vf_coupler_save_rec_t *recs, uint32_t count);
void     vf_body_build_render_xforms(vf_vk_body_xform_t *out64, float alpha);

#ifdef __cplusplus
}
#endif

#endif /* VF_SUBSPACE_H */
