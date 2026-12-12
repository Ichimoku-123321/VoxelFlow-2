#include "vf_physics_internal.h"

/* ============================================================================
 * VoxelFlow 8D-1 — Subspace Body Telemetry & IMU Sensor Solver (Pure C11 DOD)
 *  - Exact inverse of intrinsic YXZ quaternion: q = Ry(yaw) * Rx(pitch) * Rz(roll)
 *  - Gimbal-lock safe at pitch = +-90 deg (|sin_p| >= 0.9999f)
 *  - 6 modes (param % 6): 0=ROLL, 1=PITCH, 2=YAW, 3=ALT, 4=SPEED, 5=GYRO
 *  - Zero full-4096 scan: iterates compact g_rs.imu_nodes[0..imu_count - 1]
 *  - Wakes island ONLY on byte value change (0% idle CPU)
 * ============================================================================ */

void vf_quat_to_euler_yxz(const float q[4], float *out_yaw, float *out_pitch, float *out_roll) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    float sin_p = 2.0f * (w * x - y * z);
    if (sin_p >  1.0f) sin_p =  1.0f;
    if (sin_p < -1.0f) sin_p = -1.0f;
    float pitch = asinf(sin_p);
    float yaw, roll;
    if (fabsf(sin_p) < 0.9999f) {
        yaw  = atan2f(2.0f * (x * z + w * y), 1.0f - 2.0f * (x * x + y * y));
        roll = atan2f(2.0f * (x * y + w * z), 1.0f - 2.0f * (x * x + z * z));
    } else {
        roll = 0.0f;
        yaw  = atan2f(-2.0f * (x * z - w * y), 1.0f - 2.0f * (y * y + z * z));
    }
    if (out_yaw)   *out_yaw   = yaw;
    if (out_pitch) *out_pitch = pitch;
    if (out_roll)  *out_roll  = roll;
}

static inline uint8_t vf_imu_quantize_angle(float rad) {
    int32_t q = (int32_t)floorf(rad * (128.0f / VF_PI_F) + 0.5f);
    return (uint8_t)(q & 255);
}

static uint8_t vf_imu_eval_node(uint16_t nid) {
    uint16_t bid  = g_rs.body_id[nid];
    uint8_t  mode = (uint8_t)(g_rs.param[nid] % 6u);
    int has_body  = (bid > 0u && bid < VF_BODY_MAX && g_bodies.used[bid]);

    switch (mode) {
        case 0u: /* ROLL (int8_t) */
        case 1u: /* PITCH (int8_t) */
        case 2u: /* YAW (uint8_t) */ {
            if (!has_body) return 0u;
            float yaw = 0.0f, pitch = 0.0f, roll = 0.0f;
            vf_quat_to_euler_yxz(g_bodies.quat[bid], &yaw, &pitch, &roll);
            float ang = (mode == 0u) ? roll : ((mode == 1u) ? pitch : yaw);
            return vf_imu_quantize_angle(ang);
        }
        case 3u: /* ALT (uint8_t, world Y clamped to [0, 255]) */ {
            float wy_f;
            if (!has_body) {
                wy_f = (float)g_rs.wy[nid];
            } else {
                float loc[3] = {
                    (float)g_rs.wx[nid] + 0.5f,
                    (float)g_rs.wy[nid] + 0.5f,
                    (float)g_rs.wz[nid] + 0.5f
                };
                float rw[3];
                vf_quat_rot_vec3(rw, g_bodies.quat[bid], loc);
                wy_f = g_bodies.pos[bid][1] + rw[1];
            }
            int32_t alt = (int32_t)floorf(wy_f + 0.5f);
            if (alt < 0)   alt = 0;
            if (alt > 255) alt = 255;
            return (uint8_t)alt;
        }
        case 4u: /* SPEED (uint8_t, 0.25 blocks/s step, clamped [0, 255]) */ {
            if (!has_body) return 0u;
            float vx = g_bodies.vel[bid][0];
            float vy = g_bodies.vel[bid][1];
            float vz = g_bodies.vel[bid][2];
            float spd = sqrtf(vx * vx + vy * vy + vz * vz);
            int32_t q = (int32_t)floorf(spd * 4.0f + 0.5f);
            if (q < 0)   q = 0;
            if (q > 255) q = 255;
            return (uint8_t)q;
        }
        case 5u: /* GYRO (int8_t, world-space ang_vel dot rotated facing axis, 1/32 rad/s) */ {
            if (!has_body) return 0u;
            float ax_loc[3], ax_w[3];
            vf_rs_facing_vec3(g_rs.facing[nid], ax_loc);
            vf_quat_rot_vec3(ax_w, g_bodies.quat[bid], ax_loc);
            float omega = g_bodies.ang_vel[bid][0] * ax_w[0]
                        + g_bodies.ang_vel[bid][1] * ax_w[1]
                        + g_bodies.ang_vel[bid][2] * ax_w[2];
            int32_t q = (int32_t)floorf(omega * 32.0f + 0.5f);
            if (q < -127) q = -127;
            if (q >  127) q =  127;
            return (uint8_t)(int8_t)q;
        }
        default:
            return 0u;
    }
}

void vf_subspace_step_imu(void) {
    if (g_rs.dirty_graph) vf_rs_compile_dirty(&g_rs);
    if (g_rs.imu_count == 0u) return;

    for (uint8_t i = 0u; i < g_rs.imu_count; ++i) {
        uint16_t nid = g_rs.imu_nodes[i];
        if (nid >= VF_RS_MAX_NODES || !g_rs.used[nid] || g_rs.kind[nid] != VF_RS_KIND_IMU) continue;
        uint8_t new_val = vf_imu_eval_node(nid);
        if (new_val != g_rs.ext_input[nid]) {
            g_rs.ext_input[nid] = new_val;
            vf_rs_wake_island(&g_rs, g_rs.island_id[nid]);
        }
    }
}
