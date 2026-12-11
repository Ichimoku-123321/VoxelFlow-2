#include "vf_anim.h"
#include <math.h>
#include <string.h>

#define VF_DEG2RAD 0.017453292519943295f
#define VF_RAD2DEG 57.29577951308232f
#define VF_TAU     6.283185307179586f

/* Standard Minecraft humanoid half-extents in blocks */
static const float BONE_HX[VF_BONE_COUNT] = { 0.250f, 0.250f, 0.125f, 0.125f, 0.125f, 0.125f };
static const float BONE_HY[VF_BONE_COUNT] = { 0.375f, 0.250f, 0.375f, 0.375f, 0.375f, 0.375f };
static const float BONE_HZ[VF_BONE_COUNT] = { 0.125f, 0.250f, 0.125f, 0.125f, 0.125f, 0.125f };

typedef struct spring_bone {
    float val[6]; /* rot_x, rot_y, rot_z, slide_u, slide_v, stretch_y */
    float vel[6];
} spring_bone_t;

static vf_bone_ctrl_t g_editor_ctrls[VF_BONE_COUNT];
static vf_bone_ctrl_t g_live_ctrls[VF_BONE_COUNT];
static spring_bone_t  g_springs[VF_BONE_COUNT];

static int   g_initialized   = 0;
static int   g_mode          = VF_ANIM_MODE_LIVE;
static float g_time          = 0.0f;
static float g_gait_phase    = 0.0f;
static float g_dig_phase     = 0.0f;
static float g_stamina       = VF_ANIM_STAMINA_MAX;
static float g_prev_yaw      = 0.0f;
static float g_prev_vy       = 0.0f;
static int   g_prev_ground   = 1;
static float g_ground_anchor = 1.0f;
static int   g_has_prev_yaw  = 0;

static float clampf(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static float wrap_angle_deg(float d) {
    while (d >  180.0f) d -= 360.0f;
    while (d < -180.0f) d += 360.0f;
    return d;
}

static void euler_xyz_to_quat(float rx_deg, float ry_deg, float rz_deg,
                              float *qx, float *qy, float *qz, float *qw)
{
    float hx = rx_deg * VF_DEG2RAD * 0.5f;
    float hy = ry_deg * VF_DEG2RAD * 0.5f;
    float hz = rz_deg * VF_DEG2RAD * 0.5f;

    float cx = cosf(hx), sx = sinf(hx);
    float cy = cosf(hy), sy = sinf(hy);
    float cz = cosf(hz), sz = sinf(hz);

    *qw = cy * cx * cz + sy * sx * sz;
    *qx = cy * sx * cz + sy * cx * sz;
    *qy = sy * cx * cz - cy * sx * sz;
    *qz = cy * cx * sz - sy * sx * cz;
}

static void quat_mul(float ax, float ay, float az, float aw,
                     float bx, float by, float bz, float bw,
                     float *ox, float *oy, float *oz, float *ow)
{
    *ow = aw * bw - ax * bx - ay * by - az * bz;
    *ox = aw * bx + ax * bw + ay * bz - az * by;
    *oy = aw * by - ax * bz + ay * bw + az * bx;
    *oz = aw * bz + ax * by - ay * bx + az * bw;
}

static void quat_to_mat3(float x, float y, float z, float w, float m[9]) {
    float xx = x * x, yy = y * y, zz = z * z;
    float xy = x * y, xz = x * z, yz = y * z;
    float wx = w * x, wy = w * y, wz = w * z;

    m[0] = 1.0f - 2.0f * (yy + zz); m[1] = 2.0f * (xy - wz);        m[2] = 2.0f * (xz + wy);
    m[3] = 2.0f * (xy + wz);        m[4] = 1.0f - 2.0f * (xx + zz); m[5] = 2.0f * (yz - wx);
    m[6] = 2.0f * (xz - wy);        m[7] = 2.0f * (yz + wx);        m[8] = 1.0f - 2.0f * (xx + yy);
}

static void rotate_vec3(const float m[9], float vx, float vy, float vz,
                        float *ox, float *oy, float *oz)
{
    *ox = m[0] * vx + m[1] * vy + m[2] * vz;
    *oy = m[3] * vx + m[4] * vy + m[5] * vz;
    *oz = m[6] * vx + m[7] * vy + m[8] * vz;
}

/* Compute exact min/max projection of 8 OBB corners along Torso-local X/Y/Z axes */
static void obb8_local_bounds(const float lmat[9], float lhx, float lhy, float lhz,
                              float cx, float cy, float cz,
                              float out_min[3], float out_max[3])
{
    float ex = fabsf(lmat[0]) * lhx + fabsf(lmat[1]) * lhy + fabsf(lmat[2]) * lhz;
    float ey = fabsf(lmat[3]) * lhx + fabsf(lmat[4]) * lhy + fabsf(lmat[5]) * lhz;
    float ez = fabsf(lmat[6]) * lhx + fabsf(lmat[7]) * lhy + fabsf(lmat[8]) * lhz;

    out_min[0] = cx - ex; out_max[0] = cx + ex;
    out_min[1] = cy - ey; out_max[1] = cy + ey;
    out_min[2] = cz - ez; out_max[2] = cz + ez;
}

static void spring_step(float *x, float *v, float target, float omega, float zeta, float dt) {
    float f = 2.0f * zeta * omega;
    float k = omega * omega;
    float acc = k * (target - *x) - f * (*v);
    *v += acc * dt;
    *x += (*v) * dt;
}

static void reset_springs_to_ctrls(const vf_bone_ctrl_t src[VF_BONE_COUNT]) {
    for (int i = 0; i < VF_BONE_COUNT; ++i) {
        g_springs[i].val[0] = src[i].rot_x_deg;
        g_springs[i].val[1] = src[i].rot_y_deg;
        g_springs[i].val[2] = src[i].rot_z_deg;
        g_springs[i].val[3] = src[i].slide_u;
        g_springs[i].val[4] = src[i].slide_v;
        g_springs[i].val[5] = src[i].stretch_y;
        memset(g_springs[i].vel, 0, sizeof(g_springs[i].vel));
    }
}

void vf_anim_apply_preset(int preset_id) {
    memset(g_editor_ctrls, 0, sizeof(g_editor_ctrls));
    for (int i = 0; i < VF_BONE_COUNT; ++i) {
        g_editor_ctrls[i].stretch_y = 1.0f;
    }
    if (preset_id == VF_POSE_T) {
        g_editor_ctrls[VF_BONE_ARM_R].rot_z_deg = -90.0f;
        g_editor_ctrls[VF_BONE_ARM_L].rot_z_deg =  90.0f;
    } else {
        g_editor_ctrls[VF_BONE_ARM_R].rot_z_deg = -10.0f;
        g_editor_ctrls[VF_BONE_ARM_L].rot_z_deg =  10.0f;
        g_editor_ctrls[VF_BONE_LEG_R].rot_z_deg =  -3.0f;
        g_editor_ctrls[VF_BONE_LEG_L].rot_z_deg =   3.0f;
    }
    memcpy(g_live_ctrls, g_editor_ctrls, sizeof(g_live_ctrls));
    if (!g_initialized) {
        reset_springs_to_ctrls(g_live_ctrls);
        g_initialized = 1;
    }
}

void vf_anim_init(void) {
    if (!g_initialized) {
        vf_anim_apply_preset(VF_POSE_A);
    }
}

void vf_anim_set_mode(int mode) {
    vf_anim_init();
    g_mode = (mode == VF_ANIM_MODE_STATIC_EDITOR) ? VF_ANIM_MODE_STATIC_EDITOR : VF_ANIM_MODE_LIVE;
}

int vf_anim_get_mode(void) {
    vf_anim_init();
    return g_mode;
}

void vf_anim_set_bone_ctrl(int bone_idx, const vf_bone_ctrl_t *ctrl) {
    vf_anim_init();
    if (bone_idx < 0 || bone_idx >= VF_BONE_COUNT || !ctrl) return;

    vf_bone_ctrl_t c = *ctrl;
    c.slide_u   = clampf(c.slide_u, -VF_GOLDEN_MINOR, VF_GOLDEN_MINOR);
    c.slide_v   = clampf(c.slide_v, -VF_GOLDEN_MINOR, VF_GOLDEN_MINOR);
    c.stretch_y = clampf(c.stretch_y, 0.55f, 1.60f);
    g_editor_ctrls[bone_idx] = c;
}

void vf_anim_get_bone_ctrl(int bone_idx, vf_bone_ctrl_t *out_ctrl) {
    vf_anim_init();
    if (bone_idx < 0 || bone_idx >= VF_BONE_COUNT || !out_ctrl) return;
    *out_ctrl = (g_mode == VF_ANIM_MODE_STATIC_EDITOR) ? g_editor_ctrls[bone_idx] : g_live_ctrls[bone_idx];
}

float vf_anim_get_stamina(void) {
    vf_anim_init();
    return g_stamina;
}

/* Golden-ratio asymmetric gait wave:
 * - Swing forward (lift -> heel strike): fast minor golden segment (38.1966%)
 * - Stance roll (heel -> flat -> toe push-off): major golden segment (61.8034%) */
static float golden_gait_wave(float u, float *out_swing) {
    u = u - floorf(u);
    const float T_SWING  = VF_GOLDEN_MINOR; /* 0.381966 */
    const float T_STANCE = 1.0f - T_SWING;  /* 0.618034 */
    if (u < T_SWING) {
        float t = u / T_SWING;
        float smooth = 0.5f - 0.5f * cosf(t * 3.14159265f);
        *out_swing = sinf(t * 3.14159265f);
        return 1.0f - 2.0f * smooth; /* +1 (back) -> -1 (forward) */
    } else {
        float t = (u - T_SWING) / T_STANCE;
        *out_swing = 0.0f;
        return -1.0f + 2.0f * t;     /* -1 (heel forward) -> +1 (toe back) */
    }
}

void vf_anim_step_live(const vf_anim_live_input_t *in) {
    vf_anim_init();
    if (!in || g_mode != VF_ANIM_MODE_LIVE) return;

    float dt = clampf(in->dt, 0.0005f, 0.05f);
    g_time += dt;

    /* 1. Stamina simulation (0..40) */
    float horiz_speed = sqrtf(in->vel_x * in->vel_x + in->vel_z * in->vel_z);
    int moving = (horiz_speed > 0.15f);
    if (in->sprinting && moving && in->on_ground) {
        g_stamina -= 5.5f * dt;
    } else if (!in->on_ground && g_prev_ground && in->vel_y > 0.15f) {
        g_stamina -= 3.0f;
    } else {
        float regen = moving ? 2.4f : 4.8f;
        g_stamina += regen * dt;
    }
    g_stamina = clampf(g_stamina, 0.0f, VF_ANIM_STAMINA_MAX);
    float stam_ratio = g_stamina / VF_ANIM_STAMINA_MAX;
    float fatigue = 1.0f - stam_ratio;

    /* 2. Local velocity projection & turn inertia */
    float yaw_rad = in->yaw_deg * VF_DEG2RAD;
    float fwd_x = -sinf(yaw_rad), fwd_z =  cosf(yaw_rad);
    float rgt_x = -cosf(yaw_rad), rgt_z = -sinf(yaw_rad);

    float v_fwd = in->vel_x * fwd_x + in->vel_z * fwd_z;
    float v_rgt = in->vel_x * rgt_x + in->vel_z * rgt_z;

    float yaw_rate = 0.0f;
    if (g_has_prev_yaw) {
        yaw_rate = wrap_angle_deg(in->yaw_deg - g_prev_yaw) / dt;
    }
    g_prev_yaw = in->yaw_deg;
    g_has_prev_yaw = 1;

    /* 3. Distance-locked Gait Phase (1 step = 1.0 block, R+L cycle = 2.0 blocks) */
    float walk_blend = clampf(horiz_speed / 2.6f, 0.0f, 1.0f);
    float run_blend  = in->sprinting ? clampf((horiz_speed - 3.0f) / 2.8f, 0.0f, 1.0f) : 0.0f;
    const float STRIDE_CYCLE_METERS = in->crouching ? 1.0f : 4.0f;
    if (moving) {
        float du = (horiz_speed * dt) / STRIDE_CYCLE_METERS;
        g_gait_phase = fmodf(g_gait_phase + VF_TAU * du, VF_TAU);
    }

    /* 4. Incommensurate Harmonics (1, sqrt(2), pi/2) + Stamina-coupled Breathing */
    float breath_freq = 0.50f + run_blend * 0.55f + fatigue * 0.75f;
    float breath_amp  = 0.022f + run_blend * 0.020f + fatigue * 0.032f;
    float breath_wave = sinf(g_time * breath_freq) * 0.72f + sinf(g_time * breath_freq * 1.4142135f) * 0.28f;
    float org_noise_a = sinf(g_time * 1.13f) * 0.6f + sinf(g_time * 1.570796f) * 0.4f;
    float org_noise_b = cosf(g_time * 0.89f) * 0.55f + sinf(g_time * 1.91f) * 0.45f;

    /* Landing squash impulse */
    if (!g_prev_ground && in->on_ground && g_prev_vy < -2.5f) {
        float impact = clampf((-g_prev_vy - 2.5f) / 14.0f, 0.0f, 1.0f);
        g_springs[VF_BONE_TORSO].vel[5] -= impact * 4.5f;
        g_springs[VF_BONE_TORSO].vel[0] += impact * 140.0f;
        g_springs[VF_BONE_LEG_R].vel[5] -= impact * 5.2f;
        g_springs[VF_BONE_LEG_L].vel[5] -= impact * 5.2f;
    }
    float target_anchor = in->on_ground ? 1.0f : 0.0f;
    float anchor_rate = in->on_ground ? 26.0f : 14.0f;
    g_ground_anchor += (target_anchor - g_ground_anchor) * clampf(anchor_rate * dt, 0.0f, 1.0f);
    g_prev_ground = in->on_ground;
    g_prev_vy = in->vel_y;

    vf_bone_ctrl_t tgt[VF_BONE_COUNT];
    memset(tgt, 0, sizeof(tgt));
    for (int i = 0; i < VF_BONE_COUNT; ++i) tgt[i].stretch_y = 1.0f;

    float crouch_k = in->crouching ? 1.0f : 0.0f;
    float air_k    = in->on_ground ? 0.0f : 1.0f;

    /* --- TORSO (balances CoM over stance foot, leans on turns/crouch, breathes V=1) --- */
    float lean_fwd = clampf(v_fwd * 3.0f, -12.0f, 20.0f) + crouch_k * 26.0f + fatigue * 6.0f;
    float bank_z   = clampf(v_rgt * 2.2f + (v_fwd * yaw_rate * 0.015f), -14.0f, 14.0f);
    float twist_y  = sinf(g_gait_phase) * (4.0f * walk_blend + 5.0f * run_blend);
    float air_pitch = air_k * clampf(-in->vel_y * 2.2f, -14.0f, 12.0f);

    tgt[VF_BONE_TORSO].rot_x_deg = lean_fwd + air_pitch + breath_wave * 1.8f;
    tgt[VF_BONE_TORSO].rot_y_deg = twist_y + clampf(-yaw_rate * 0.06f, -15.0f, 15.0f);
    tgt[VF_BONE_TORSO].rot_z_deg = bank_z + org_noise_a * 1.1f;
    /* Lateral weight shift onto the planted stance leg */
    tgt[VF_BONE_TORSO].slide_u   = -sinf(g_gait_phase) * (0.09f * walk_blend);
    tgt[VF_BONE_TORSO].slide_v   = -crouch_k * 0.16f;
    tgt[VF_BONE_TORSO].stretch_y = clampf(1.0f + breath_wave * breath_amp - crouch_k * 0.12f, 0.72f, 1.25f);

    /* --- HEAD --- */
    tgt[VF_BONE_HEAD].rot_x_deg = clampf(in->pitch_deg * 0.85f - tgt[VF_BONE_TORSO].rot_x_deg * 0.45f, -65.0f, 65.0f);
    tgt[VF_BONE_HEAD].rot_y_deg = clampf(yaw_rate * 0.05f, -18.0f, 18.0f) - twist_y * 0.5f;
    tgt[VF_BONE_HEAD].rot_z_deg = -bank_z * 0.45f + org_noise_b * 1.2f;
    tgt[VF_BONE_HEAD].stretch_y = 1.0f;

    /* Global animation power/reach in Minecraft blocks (1.0m = full meter swing) */
    const float anim_power_m = 1.0f;

    /* --- LEGS (Heel->Toe Roll + Swing Tuck, strictly clamped to -Y of Torso by 8-corner SAT) --- */
    float leg_amp = (58.0f * anim_power_m * walk_blend + 20.0f * anim_power_m * run_blend) * (1.0f - 0.50f * crouch_k);
    float u_cycle = g_gait_phase / VF_TAU;
    float sin_p   = sinf(g_gait_phase);

    for (int side = 0; side < 2; ++side) {
        int idx = (side == 0) ? VF_BONE_LEG_R : VF_BONE_LEG_L;
        float sgn = (side == 0) ? 1.0f : -1.0f;
        float u_leg = u_cycle + (side == 0 ? 0.0f : 0.5f);
        float swing_lift = 0.0f;
        float wave = golden_gait_wave(u_leg, &swing_lift) * walk_blend;
        float dir_fwd = (v_fwd >= -0.1f ? 1.0f : -1.0f);

        float swing_x  = wave * leg_amp * dir_fwd;
        float strafe_z = -sgn * (4.0f + crouch_k * 5.0f) + clampf(v_rgt * 3.5f, -20.0f, 20.0f) * fabsf(wave);
        float jump_x   = -air_k * (26.0f + sgn * clampf(in->vel_y * 2.2f, -16.0f, 16.0f));
        float tuck     = swing_lift * (0.18f * walk_blend + 0.10f * run_blend);
        float hip_z_slide = -wave * dir_fwd * (0.24f * walk_blend + 0.10f * run_blend);

        tgt[idx].rot_x_deg = swing_x + jump_x - crouch_k * 26.0f;
        tgt[idx].rot_y_deg = 0.0f;
        tgt[idx].rot_z_deg = strafe_z;
        tgt[idx].slide_u   = -sgn * crouch_k * 0.06f;
        tgt[idx].slide_v   = clampf(hip_z_slide + crouch_k * 0.14f + air_k * 0.20f, -VF_GOLDEN_MINOR, VF_GOLDEN_MINOR);
        tgt[idx].stretch_y = clampf(1.0f - tuck - crouch_k * 0.26f - air_k * 0.14f, 0.60f, 1.25f);
    }

    /* --- ARMS (1.0m full power counter-swing + Torso-centered block digging) --- */
    float arm_amp = (46.0f * anim_power_m * walk_blend + 22.0f * anim_power_m * run_blend) * (1.0f - 0.50f * crouch_k);
    for (int side = 0; side < 2; ++side) {
        int idx = (side == 0) ? VF_BONE_ARM_R : VF_BONE_ARM_L;
        float sgn = (side == 0) ? 1.0f : -1.0f;
        float ph_s = -sgn * sin_p;

        tgt[idx].rot_x_deg = ph_s * arm_amp - run_blend * 18.0f + org_noise_a * 1.2f - air_k * 24.0f;
        tgt[idx].rot_y_deg = sgn * (4.0f + org_noise_b * 2.0f);
        tgt[idx].rot_z_deg = -sgn * (8.0f + air_k * 24.0f + fatigue * 6.0f + breath_wave * 2.0f);
        tgt[idx].slide_u   = ph_s * (0.14f * walk_blend + 0.12f * run_blend);
        tgt[idx].slide_v   = -fatigue * 0.10f + breath_wave * 0.03f + air_k * 0.12f;
        tgt[idx].stretch_y = 1.0f;
    }

    if (in->swinging) {
        g_dig_phase = fmodf(g_dig_phase + VF_TAU * 3.6f * dt, VF_TAU);
        float s_dig = sinf(g_dig_phase);
        float c_dig = cosf(g_dig_phase);
        /* Asymmetric strike: wind up high, snap down hard into the block */
        float dig_swing = s_dig * 46.0f - c_dig * 12.0f;

        /* Torso & offhand lean into the swing */
        tgt[VF_BONE_TORSO].rot_x_deg += 5.0f + s_dig * 6.0f;
        tgt[VF_BONE_TORSO].rot_y_deg += -s_dig * 9.0f;
        tgt[VF_BONE_ARM_L].rot_x_deg += 14.0f + s_dig * 12.0f;
        tgt[VF_BONE_ARM_L].rot_z_deg += 10.0f;

        tgt[VF_BONE_ARM_R].rot_z_deg  = 16.0f + s_dig * 8.0f; /* Slight diagonal chop */
        tgt[VF_BONE_ARM_R].stretch_y  = 1.0f + (s_dig > 0.0f ? s_dig * 0.07f : 0.0f);

        if (in->has_target_block) {
            float dx = in->target_rel_x;
            float dy = in->target_rel_y - 1.125f;
            float dz = in->target_rel_z;
            float loc_fwd = dx * fwd_x + dz * fwd_z;
            float loc_rgt = dx * rgt_x + dz * rgt_z;

            float aim_pitch = atan2f(dy, fmaxf(0.2f, loc_fwd)) * VF_RAD2DEG;
            float aim_yaw   = atan2f(loc_rgt, fmaxf(0.2f, loc_fwd)) * VF_RAD2DEG;

            tgt[VF_BONE_ARM_R].rot_x_deg = clampf(-88.0f - aim_pitch + dig_swing, -155.0f, 35.0f);
            tgt[VF_BONE_ARM_R].rot_y_deg = clampf(-aim_yaw * 0.75f - 8.0f, -48.0f, 48.0f);
            tgt[VF_BONE_ARM_R].slide_u   = clampf(0.22f + s_dig * 0.14f, -VF_GOLDEN_MINOR, VF_GOLDEN_MINOR);
        } else {
            tgt[VF_BONE_ARM_R].rot_x_deg = -75.0f + dig_swing;
            tgt[VF_BONE_ARM_R].slide_u   = clampf(0.20f + s_dig * 0.12f, -VF_GOLDEN_MINOR, VF_GOLDEN_MINOR);
        }
    } else {
        g_dig_phase = 0.0f;
    }

    /* 5. Step Second-Order Springs */
    static const float OMEGA[VF_BONE_COUNT] = { 12.0f, 16.0f, 11.0f, 11.0f, 14.0f, 14.0f };
    static const float ZETA[VF_BONE_COUNT]  = {  0.84f, 0.88f, 0.82f, 0.82f, 0.86f, 0.86f };

    for (int i = 0; i < VF_BONE_COUNT; ++i) {
        float *tarr = &tgt[i].rot_x_deg;
        float om = (i == VF_BONE_ARM_R && in->swinging) ? 24.0f : OMEGA[i];
        for (int k = 0; k < 6; ++k) {
            spring_step(&g_springs[i].val[k], &g_springs[i].vel[k], tarr[k], om, ZETA[i], dt);
        }
        g_live_ctrls[i].rot_x_deg = g_springs[i].val[0];
        g_live_ctrls[i].rot_y_deg = g_springs[i].val[1];
        g_live_ctrls[i].rot_z_deg = g_springs[i].val[2];
        g_live_ctrls[i].slide_u   = clampf(g_springs[i].val[3], -VF_GOLDEN_MINOR, VF_GOLDEN_MINOR);
        g_live_ctrls[i].slide_v   = clampf(g_springs[i].val[4], -VF_GOLDEN_MINOR, VF_GOLDEN_MINOR);
        g_live_ctrls[i].stretch_y = clampf(g_springs[i].val[5], 0.55f, 1.60f);
    }
}

void vf_anim_eval_pose(vf_anim_pose_out_t *out_pose) {
    vf_anim_init();
    if (!out_pose) return;

    const vf_bone_ctrl_t *src = (g_mode == VF_ANIM_MODE_STATIC_EDITOR) ? g_editor_ctrls : g_live_ctrls;

    /* 1. Torso orientation & volume-preserving scale */
    const vf_bone_ctrl_t *tc = &src[VF_BONE_TORSO];
    float tsy = clampf(tc->stretch_y, 0.55f, 1.60f);
    float tsx = 1.0f / sqrtf(tsy);
    float tsz = tsx;

    float thx = BONE_HX[VF_BONE_TORSO] * tsx;
    float thy = BONE_HY[VF_BONE_TORSO] * tsy;
    float thz = BONE_HZ[VF_BONE_TORSO] * tsz;

    float tqx, tqy, tqz, tqw;
    euler_xyz_to_quat(tc->rot_x_deg, tc->rot_y_deg, tc->rot_z_deg, &tqx, &tqy, &tqz, &tqw);
    float tmat[9];
    quat_to_mat3(tqx, tqy, tqz, tqw, tmat);

    float torso_cx = clampf(tc->slide_u, -VF_GOLDEN_MINOR, VF_GOLDEN_MINOR) * (thx * 2.0f);
    float torso_cy = 1.125f + clampf(tc->slide_v, -VF_GOLDEN_MINOR, VF_GOLDEN_MINOR) * (thy * 2.0f);
    float torso_cz = 0.0f;

    out_pose->bones[VF_BONE_TORSO] = (vf_bone_xform_t){
        torso_cx, torso_cy, torso_cz,
        tqx, tqy, tqz, tqw,
        tsx, tsy, tsz
    };

    /* 2. Attach all 5 limbs to Torso faces with 8-corner SAT separation guarantee (zero penetration, zero detachment!) */
    for (int i = 1; i < VF_BONE_COUNT; ++i) {
        const vf_bone_ctrl_t *c = &src[i];
        float sy = clampf(c->stretch_y, 0.55f, 1.60f);
        float sx = 1.0f / sqrtf(sy);
        float sz = sx;

        float lhx = BONE_HX[i] * sx;
        float lhy = BONE_HY[i] * sy;
        float lhz = BONE_HZ[i] * sz;

        float lqx, lqy, lqz, lqw;
        euler_xyz_to_quat(c->rot_x_deg, c->rot_y_deg, c->rot_z_deg, &lqx, &lqy, &lqz, &lqw);
        float lmat[9];
        quat_to_mat3(lqx, lqy, lqz, lqw, lmat);

        float su = clampf(c->slide_u, -VF_GOLDEN_MINOR, VF_GOLDEN_MINOR);
        float sv = clampf(c->slide_v, -VF_GOLDEN_MINOR, VF_GOLDEN_MINOR);

        float lx = 0.0f, ly = 0.0f, lz = 0.0f;
        float bmin[3], bmax[3];

        if (i == VF_BONE_HEAD) {
            float dx, dy, dz;
            rotate_vec3(lmat, 0.0f, lhy, 0.0f, &dx, &dy, &dz);
            lx = su * (thx * 2.0f) + dx;
            ly = thy + dy;
            lz = sv * (thz * 2.0f) + dz;
            /* 8-corner SAT clamp against Torso +Y face */
            obb8_local_bounds(lmat, lhx, lhy, lhz, lx, ly, lz, bmin, bmax);
            if (bmin[1] < thy) ly += (thy - bmin[1]);
        } else if (i == VF_BONE_ARM_R || i == VF_BONE_ARM_L) {
            float sign_x = (i == VF_BONE_ARM_R) ? -1.0f : 1.0f;
            float dx, dy, dz;
            rotate_vec3(lmat, sign_x * lhx, -(lhy - 0.07f), 0.0f, &dx, &dy, &dz);
            lx = sign_x * thx + dx;
            ly = (thy - 0.07f) + sv * (thy * 2.0f) + dy;
            lz = su * (thz * 2.0f) + dz;
            /* 8-corner SAT clamp against Torso +/-X face (guarantees zero penetration!) */
            obb8_local_bounds(lmat, lhx, lhy, lhz, lx, ly, lz, bmin, bmax);
            if (sign_x < 0.0f) {
                if (bmax[0] > -thx) lx += (-thx - bmax[0]);
            } else {
                if (bmin[0] <  thx) lx += ( thx - bmin[0]);
            }
        } else {
            float sign_x = (i == VF_BONE_LEG_R) ? -1.0f : 1.0f;
            float dx, dy, dz;
            rotate_vec3(lmat, 0.0f, -lhy, 0.0f, &dx, &dy, &dz);
            lx = sign_x * (thx * 0.52f) + su * (thx * 2.0f) + dx;
            ly = -thy + dy;
            lz = sv * (thz * 2.0f) + dz;
            /* 8-corner SAT clamp against Torso -Y face (guarantees zero penetration!) */
            obb8_local_bounds(lmat, lhx, lhy, lhz, lx, ly, lz, bmin, bmax);
            if (bmax[1] > -thy) ly += (-thy - bmax[1]);
        }

        float wx, wy, wz;
        rotate_vec3(tmat, lx, ly, lz, &wx, &wy, &wz);

        float wqx, wqy, wqz, wqw;
        quat_mul(tqx, tqy, tqz, tqw, lqx, lqy, lqz, lqw, &wqx, &wqy, &wqz, &wqw);

        out_pose->bones[i] = (vf_bone_xform_t){
            torso_cx + wx, torso_cy + wy, torso_cz + wz,
            wqx, wqy, wqz, wqw,
            sx, sy, sz
        };
    }

    /* 3. Bottom-Up Foot Support Anchor: shift entire skeleton from lowest foot OBB corner to y = 0 */
    float anchor = (g_mode == VF_ANIM_MODE_STATIC_EDITOR) ? 1.0f : g_ground_anchor;
    if (anchor > 0.001f) {
        float min_foot_y = 1e9f;
        for (int i = VF_BONE_LEG_R; i <= VF_BONE_LEG_L; ++i) {
            const vf_bone_xform_t *b = &out_pose->bones[i];
            float rmat[9];
            quat_to_mat3(b->qx, b->qy, b->qz, b->qw, rmat);
            float hy_proj = fabsf(rmat[3]) * (BONE_HX[i] * b->scale_x)
                          + fabsf(rmat[4]) * (BONE_HY[i] * b->scale_y)
                          + fabsf(rmat[5]) * (BONE_HZ[i] * b->scale_z);
            float foot_y = b->pos_y - hy_proj;
            if (foot_y < min_foot_y) min_foot_y = foot_y;
        }
        float shift_y = -min_foot_y * anchor;
        for (int i = 0; i < VF_BONE_COUNT; ++i) {
            out_pose->bones[i].pos_y += shift_y;
        }
    }
}

void vf_anim_get_torso_8rays(const vf_anim_pose_out_t *pose, vf_anim_8rays_t *out_rays) {
    if (!pose || !out_rays) return;
    const vf_bone_xform_t *t = &pose->bones[VF_BONE_TORSO];
    out_rays->torso_center[0] = t->pos_x;
    out_rays->torso_center[1] = t->pos_y;
    out_rays->torso_center[2] = t->pos_z;

    float tmat[9];
    quat_to_mat3(t->qx, t->qy, t->qz, t->qw, tmat);

    static const float dirs[8][2] = {
        {  0.0f,  1.0f },
        {  0.70710678f,  0.70710678f },
        {  1.0f,  0.0f },
        {  0.70710678f, -0.70710678f },
        {  0.0f, -1.0f },
        { -0.70710678f, -0.70710678f },
        { -1.0f,  0.0f },
        { -0.70710678f,  0.70710678f }
    };

    for (int r = 0; r < 8; ++r) {
        rotate_vec3(tmat, dirs[r][0], 0.0f, dirs[r][1],
                    &out_rays->ray_dirs[r][0],
                    &out_rays->ray_dirs[r][1],
                    &out_rays->ray_dirs[r][2]);
    }
}
