#ifndef VF_ANIM_H
#define VF_ANIM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow Procedural Animation Core v2 (Pure C11 DOD)
 * - 6 straight cuboid limbs (no elbow/knee bending)
 * - Volume-preserving Squash & Stretch: sx = sz = 1 / sqrt(sy)
 * - Golden-ratio minor segment slide limit: +/- 38.1966% along torso faces
 * - Exact OBB Support Function clamping: zero detachment, zero torso clipping
 * - Continuous Gait Phase (Holden PFNN-style) + 3D-LIPM Lean + 2nd-Order Springs
 * - Incommensurate Harmonics (1, sqrt(2), pi/2) + Stamina (0..40) Breathing
 * ============================================================================ */

#define VF_GOLDEN_MINOR 0.38196601f
#define VF_ANIM_STAMINA_MAX 40.0f

enum {
    VF_BONE_TORSO = 0,
    VF_BONE_HEAD,
    VF_BONE_ARM_R,
    VF_BONE_ARM_L,
    VF_BONE_LEG_R,
    VF_BONE_LEG_L,
    VF_BONE_COUNT = 6
};

enum {
    VF_POSE_A      = 0,
    VF_POSE_T      = 1,
    VF_POSE_CUSTOM = 2
};

enum {
    VF_ANIM_MODE_LIVE          = 0,
    VF_ANIM_MODE_STATIC_EDITOR = 1
};

typedef struct vf_bone_ctrl {
    float rot_x_deg;
    float rot_y_deg;
    float rot_z_deg;
    float slide_u;   /* Normalized [-1 .. +1], clamped to +/- VF_GOLDEN_MINOR */
    float slide_v;   /* Normalized [-1 .. +1], clamped to +/- VF_GOLDEN_MINOR */
    float stretch_y; /* Length multiplier [0.55 .. 1.60]; sx = sz = 1/sqrt(sy) */
} vf_bone_ctrl_t;

typedef struct vf_bone_xform {
    float pos_x, pos_y, pos_z;       /* Center of cuboid in body-local space (meters) */
    float qx, qy, qz, qw;            /* Unit orientation quaternion */
    float scale_x, scale_y, scale_z; /* Volume-preserving scale (sx*sy*sz == 1.0) */
} vf_bone_xform_t;

typedef struct vf_anim_pose_out {
    vf_bone_xform_t bones[VF_BONE_COUNT];
} vf_anim_pose_out_t;

typedef struct vf_anim_8rays {
    float torso_center[3];
    float ray_dirs[8][3];
} vf_anim_8rays_t;

typedef struct vf_anim_live_input {
    float dt;
    float vel_x, vel_y, vel_z;
    float yaw_deg;
    float pitch_deg;
    int   on_ground;
    int   sprinting;
    int   crouching;         /* Mapped to player's crouch key (C) */
    int   swinging;          /* Digging / interacting */
    int   has_target_block;
    float target_rel_x;      /* Block center relative to player feet */
    float target_rel_y;
    float target_rel_z;
} vf_anim_live_input_t;

void vf_anim_init(void);
void vf_anim_set_mode(int mode);
int  vf_anim_get_mode(void);
void vf_anim_apply_preset(int preset_id);
void vf_anim_set_bone_ctrl(int bone_idx, const vf_bone_ctrl_t *ctrl);
void vf_anim_get_bone_ctrl(int bone_idx, vf_bone_ctrl_t *out_ctrl);

/* Steps live procedural locomotion, stamina (0..40), LIPM lean, breathing & 2nd-order springs */
void  vf_anim_step_live(const vf_anim_live_input_t *in);
float vf_anim_get_stamina(void);

/* Evaluates 6 straight limbs with 38.2% slide limit, V=1 squash/stretch & OBB support clamping */
void vf_anim_eval_pose(vf_anim_pose_out_t *out_pose);

/* Computes torso-centered 8-ray frame */
void vf_anim_get_torso_8rays(const vf_anim_pose_out_t *pose, vf_anim_8rays_t *out_rays);

#ifdef __cplusplus
}
#endif

#endif /* VF_ANIM_H */
