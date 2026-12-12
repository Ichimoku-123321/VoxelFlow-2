#include "vf_physics_internal.h"

/* ============================================================================
 * VoxelFlow 8D-2 — Articulated Subspace Joints (hinge_360 & linear_slider)
 *  - Pure C11 DOD, topological depth 1..2 (root -> slider -> hinge & vice versa)
 *  - hinge_360 preserves vf_axis_vec3() semantics; linear_slider uses vf_rs_facing_vec3()
 * ============================================================================ */

static float wrap_angle_tau(float a) {
    while (a < 0.0f) a += VF_TAU_F;
    while (a >= VF_TAU_F) a -= VF_TAU_F;
    return a;
}

uint16_t vf_body_attach_hinge(uint16_t parent_bid, int32_t hx, int32_t hy, int32_t hz,
                              uint8_t axis, uint16_t rs_nid) {
    if (parent_bid >= VF_BODY_MAX || !g_bodies.used[parent_bid]) return 0u;
    uint8_t pdepth = (parent_bid == 0u) ? 0u : g_bodies.depth[parent_bid];
    if (pdepth >= VF_BODY_MAX_DEPTH) return 0u; /* Hard reject depth >= 2 */

    uint16_t cbid = vf_body_alloc();
    if (cbid == 0u) return 0u;

    int is_slider = (rs_nid != VF_RS_NONE && rs_nid < VF_RS_MAX_NODES &&
                     g_rs.used[rs_nid] && g_rs.kind[rs_nid] == VF_RS_KIND_SLIDER);

    g_bodies.flags[cbid]      = (uint8_t)(VF_BODY_F_ACTIVE | VF_BODY_F_CHILD);
    g_bodies.parent_id[cbid]  = (uint8_t)parent_bid;
    g_bodies.depth[cbid]      = (uint8_t)(pdepth + 1u);
    g_bodies.joint_type[cbid] = is_slider ? VF_JOINT_SLIDER : VF_JOINT_HINGE;
    g_bodies.joint_axis[cbid] = is_slider ? (uint8_t)(g_rs.facing[rs_nid] % 6u) : (uint8_t)(axis % 6u);
    g_bodies.joint_mode[cbid] = is_slider ? VF_SLIDER_MODE_POS : VF_HINGE_MODE_SERVO;
    g_bodies.joint_angle[cbid]= 0.0f;
    g_bodies.joint_target[cbid]= 0.0f;
    g_bodies.joint_pos[cbid]  = 0.0f;
    g_bodies.rs_node_id[cbid] = rs_nid;

    float av[3];
    if (is_slider) vf_rs_facing_vec3(g_bodies.joint_axis[cbid], av);
    else           vf_axis_vec3(g_bodies.joint_axis[cbid], av);

    g_bodies.pivot_parent[cbid][0] = (float)hx + 0.5f + av[0];
    g_bodies.pivot_parent[cbid][1] = (float)hy + 0.5f + av[1];
    g_bodies.pivot_parent[cbid][2] = (float)hz + 0.5f + av[2];
    g_bodies.pivot_child[cbid][0] = g_bodies.pivot_child[cbid][1] = g_bodies.pivot_child[cbid][2] = 0.5f;

    /* Initial world placement */
    float p_rot[3], c_rot[3];
    vf_quat_rot_vec3(p_rot, g_bodies.quat[parent_bid], g_bodies.pivot_parent[cbid]);
    vf_quat_rot_vec3(c_rot, g_bodies.quat[parent_bid], g_bodies.pivot_child[cbid]);
    for (int k = 0; k < 3; ++k) {
        g_bodies.pos[cbid][k] = g_bodies.prev_pos[cbid][k] =
            g_bodies.pos[parent_bid][k] + p_rot[k] - c_rot[k];
    }
    memcpy(g_bodies.quat[cbid], g_bodies.quat[parent_bid], 16u);
    memcpy(g_bodies.prev_quat[cbid], g_bodies.quat[parent_bid], 16u);
    return cbid;
}

void vf_body_detach_hinge_node(uint16_t rs_nid) {
    if (rs_nid == VF_RS_NONE) return;
    for (uint16_t i = 1u; i < VF_BODY_MAX; ++i) {
        if (g_bodies.used[i] && (g_bodies.flags[i] & VF_BODY_F_CHILD) && g_bodies.rs_node_id[i] == rs_nid) {
            vf_body_free(i);
        }
    }
}

int vf_body_toggle_hinge_mode(uint16_t rs_nid) {
    if (rs_nid == VF_RS_NONE) return -1;
    for (uint16_t i = 1u; i < VF_BODY_MAX; ++i) {
        if (g_bodies.used[i] && (g_bodies.flags[i] & VF_BODY_F_CHILD) && g_bodies.rs_node_id[i] == rs_nid) {
            g_bodies.joint_mode[i] ^= 1u;
            return (int)g_bodies.joint_mode[i];
        }
    }
    return -1;
}

void vf_subspace_step_joints(float dt) {
    for (uint8_t d = 1u; d <= VF_BODY_MAX_DEPTH; ++d) {
        for (uint16_t i = 1u; i < VF_BODY_MAX; ++i) {
            if (!g_bodies.used[i] || !(g_bodies.flags[i] & VF_BODY_F_CHILD)) continue;
            if (g_bodies.depth[i] != d) continue;
            uint16_t p = g_bodies.parent_id[i];
            if (p >= VF_BODY_MAX || !g_bodies.used[p]) continue;

            uint16_t nid = g_bodies.rs_node_id[i];
            uint8_t val = (nid != VF_RS_NONE && nid < VF_RS_MAX_NODES && g_rs.used[nid])
                        ? g_rs.visual_power[nid] : 0u;

            if (g_bodies.joint_type[i] == VF_JOINT_SLIDER) {
                if (g_bodies.joint_mode[i] == VF_SLIDER_MODE_POS) {
                    float target = (float)val * (16.0f / 255.0f);
                    g_bodies.joint_target[i] = target;
                    float diff = target - g_bodies.joint_pos[i];
                    float max_step = 8.0f * dt;
                    if (fabsf(diff) <= max_step) g_bodies.joint_pos[i] = target;
                    else g_bodies.joint_pos[i] += (diff > 0.0f) ? max_step : -max_step;
                } else {
                    int8_t s = (int8_t)val;
                    g_bodies.joint_pos[i] += (float)s * (0.08f * dt);
                }
                if (g_bodies.joint_pos[i] < 0.0f)  g_bodies.joint_pos[i] = 0.0f;
                if (g_bodies.joint_pos[i] > 16.0f) g_bodies.joint_pos[i] = 16.0f;

                memcpy(g_bodies.quat[i], g_bodies.quat[p], 16u);
                float av[3], loc_p[3], pp_w[3], pc_w[3];
                vf_rs_facing_vec3(g_bodies.joint_axis[i], av);
                loc_p[0] = g_bodies.pivot_parent[i][0] + av[0] * g_bodies.joint_pos[i];
                loc_p[1] = g_bodies.pivot_parent[i][1] + av[1] * g_bodies.joint_pos[i];
                loc_p[2] = g_bodies.pivot_parent[i][2] + av[2] * g_bodies.joint_pos[i];
                vf_quat_rot_vec3(pp_w, g_bodies.quat[p], loc_p);
                vf_quat_rot_vec3(pc_w, g_bodies.quat[i], g_bodies.pivot_child[i]);
                for (int k = 0; k < 3; ++k) g_bodies.pos[i][k] = g_bodies.pos[p][k] + pp_w[k] - pc_w[k];
            } else {
                if (g_bodies.joint_mode[i] == VF_HINGE_MODE_SERVO) {
                    float target = (float)val * (VF_TAU_F / 256.0f);
                    g_bodies.joint_target[i] = target;
                    float diff = target - g_bodies.joint_angle[i];
                    if (diff > VF_PI_F)  diff -= VF_TAU_F;
                    if (diff < -VF_PI_F) diff += VF_TAU_F;
                    float max_step = 4.0f * dt;
                    if (fabsf(diff) <= max_step) g_bodies.joint_angle[i] = target;
                    else g_bodies.joint_angle[i] = wrap_angle_tau(g_bodies.joint_angle[i] + ((diff > 0.0f) ? max_step : -max_step));
                } else {
                    int8_t s = (int8_t)val; /* 0=stop, +1..+127=CW, -1..-128=CCW */
                    g_bodies.joint_angle[i] = wrap_angle_tau(g_bodies.joint_angle[i] + (float)s * (0.04f * dt));
                }

                float av[3], q_loc[4];
                vf_axis_vec3(g_bodies.joint_axis[i], av);
                vf_quat_from_axis_angle(q_loc, av, g_bodies.joint_angle[i]);
                vf_quat_mul(g_bodies.quat[i], g_bodies.quat[p], q_loc);
                vf_quat_norm(g_bodies.quat[i]);

                float pp_w[3], pc_w[3];
                vf_quat_rot_vec3(pp_w, g_bodies.quat[p], g_bodies.pivot_parent[i]);
                vf_quat_rot_vec3(pc_w, g_bodies.quat[i], g_bodies.pivot_child[i]);
                for (int k = 0; k < 3; ++k) g_bodies.pos[i][k] = g_bodies.pos[p][k] + pp_w[k] - pc_w[k];
            }

            vf_body_carry_player(i, g_bodies.prev_pos[i], g_bodies.prev_quat[i]);
        }
    }
}
