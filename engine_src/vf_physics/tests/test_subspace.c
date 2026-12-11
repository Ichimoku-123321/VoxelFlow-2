#define _POSIX_C_SOURCE 200809L
#include "vf_stone_world.h"
#include "vf_world_internal.h"
#include "vf_subspace.h"
#include "vf_cmd.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int approx_f(float a, float b, float eps) { return fabsf(a - b) <= eps; }

static void test_quaternion_math(void) {
    float qy[4], qx[4], qm[4], v_rot[3], v_back[3];
    const float ay[3] = { 0.0f, 1.0f, 0.0f };
    const float ax[3] = { 1.0f, 0.0f, 0.0f };
    const float v[3]  = { 1.0f, 0.0f, 0.0f };

    vf_quat_from_axis_angle(qy, ay, VF_PI_F * 0.5f); /* +90 deg around Y */
    vf_quat_rot_vec3(v_rot, qy, v);
    assert(approx_f(v_rot[0],  0.0f, 1e-4f));
    assert(approx_f(v_rot[1],  0.0f, 1e-4f));
    assert(approx_f(v_rot[2], -1.0f, 1e-4f));

    vf_quat_inv_rot_vec3(v_back, qy, v_rot);
    assert(approx_f(v_back[0], v[0], 1e-4f));
    assert(approx_f(v_back[1], v[1], 1e-4f));
    assert(approx_f(v_back[2], v[2], 1e-4f));

    vf_quat_from_axis_angle(qx, ax, VF_PI_F * 0.5f);
    vf_quat_mul(qm, qy, qx);
    vf_quat_norm(qm);
    const float v2[3] = { 0.0f, 1.0f, 0.0f };
    vf_quat_rot_vec3(v_rot, qm, v2); /* qx(0,1,0)=(0,0,1) -> qy(0,0,1)=(1,0,0) */
    assert(approx_f(v_rot[0], 1.0f, 1e-4f));
    assert(approx_f(v_rot[1], 0.0f, 1e-4f));
    assert(approx_f(v_rot[2], 0.0f, 1e-4f));

    printf("[PASS] test_quaternion_math\n");
}

static void test_anchor_bfs_detach(void) {
    uint16_t anchor_id = find_blk_by_name("subspace_anchor");
    uint16_t bus_id    = find_blk_by_name("redstone_bus");
    uint16_t planks_id = find_blk_by_name("oak_planks");
    if (planks_id == VF_ST_AIR) planks_id = VF_ST_COBBLE;
    assert(anchor_id != VF_ST_AIR && bus_id != VF_ST_AIR);

    /* Natural ground under craft (must stay in body_id = 0) */
    for (int x = 10; x <= 14; ++x) {
        set_block_world(x, 4, 10, (x & 1) ? VF_ST_STONE : VF_ST_DIRT);
    }
    /* Craft above ground: anchor + 2 planks + 1 redstone_bus = 4 blocks */
    set_block_world(12, 5, 10, anchor_id);
    set_block_world(11, 5, 10, planks_id);
    set_block_world(13, 5, 10, planks_id);
    set_block_world(12, 6, 10, bus_id);

    uint16_t bid = vf_body_detach_from_anchor(12, 5, 10);
    assert(bid == 1u);
    assert((g_bodies.flags[bid] & VF_BODY_F_ACTIVE) != 0u);
    assert((g_bodies.flags[bid] & VF_BODY_F_DRYDOCK) != 0u);
    assert(g_bodies.block_count[bid] == 4u);
    assert(g_bodies.mass[bid] > 0.0f);

    /* Craft blocks removed from world and present in body_id=1 */
    assert(VF_CELL_ID(get_block_world(12, 5, 10)) == VF_ST_AIR);
    assert(VF_CELL_ID(get_block_world(11, 5, 10)) == VF_ST_AIR);
    assert(VF_CELL_ID(get_block_body(bid, 0, 0, 0)) == anchor_id);
    assert(VF_CELL_ID(get_block_body(bid, -1, 0, 0)) == planks_id);
    assert(VF_CELL_ID(get_block_body(bid, 0, 1, 0)) == bus_id);
    assert(vf_rs_find(&g_rs, bid, 0, 1, 0) != VF_RS_NONE);

    /* Natural ground stayed intact in world (body_id=0) */
    assert(VF_CELL_ID(get_block_world(12, 4, 10)) == VF_ST_DIRT);
    assert(VF_CELL_ID(get_block_world(11, 4, 10)) == VF_ST_STONE);

    printf("[PASS] test_anchor_bfs_detach (bid=%u, blocks=%u, mass=%.0f)\n",
           (unsigned)bid, g_bodies.block_count[bid], g_bodies.mass[bid]);
}

static void test_hinge_servo_motor_and_depth_limit(void) {
    uint16_t hinge_id = find_blk_by_name("hinge_360");
    uint16_t drum_id  = find_blk_by_name("babbage_drum");
    assert(hinge_id != VF_ST_AIR && drum_id != VF_ST_AIR);

    /* Place Drum at (20,5,20) driving Hinge at (20,5,21) on port 1 (S/+Z), axis = 4 (+Y) */
    set_block_world(20, 5, 20, drum_id);
    set_block_world(20, 5, 21, VF_CELL_PACK(hinge_id, 4u));

    uint16_t h_nid = vf_rs_find(&g_rs, 0u, 20, 5, 21);
    uint16_t d_nid = vf_rs_find(&g_rs, 0u, 20, 5, 20);
    assert(h_nid != VF_RS_NONE && d_nid != VF_RS_NONE);

    /* Find child body attached to h_nid */
    uint16_t c1 = 0u;
    for (uint16_t i = 1u; i < VF_BODY_MAX; ++i) {
        if (g_bodies.used[i] && (g_bodies.flags[i] & VF_BODY_F_CHILD) && g_bodies.rs_node_id[i] == h_nid) {
            c1 = i; break;
        }
    }
    assert(c1 > 0u);
    assert(g_bodies.depth[c1] == 1u);
    assert(g_bodies.joint_mode[c1] == VF_HINGE_MODE_SERVO);

    /* Helper to program Drum to output constant byte `v` on port 1 (S/+Z) */
    uint8_t d = g_rs.drum_id[d_nid];
    uint8_t cid = g_bb_drums.card_id[d];
    const float DT = 1.0f / 64.0f;

    /* 1) Servo: 0 -> 0 deg */
    g_bb_cards.code[cid][0] = vf_bb_enc_ldi(0u, 0u);
    g_bb_cards.code[cid][1] = vf_bb_enc_out(1u, 0u, 0u, 0u);
    g_bb_cards.code[cid][2] = vf_bb_enc_wait_ticks(64u);
    vf_bb_drum_reset(&g_bb_drums, d); memset(g_rs.drum_port_out[d], 0, VF_BB_PORTS);
    for (int t = 0; t < 40; ++t) { rs_step_world(); vf_body_step_all(DT); }
    assert(approx_f(g_bodies.joint_angle[c1] * (180.0f / VF_PI_F), 0.0f, 1.0f));

    /* 2) Servo: 64 -> 90 deg */
    g_bb_cards.code[cid][0] = vf_bb_enc_ldi(0u, 64u);
    vf_bb_drum_reset(&g_bb_drums, d); memset(g_rs.drum_port_out[d], 0, VF_BB_PORTS);
    for (int t = 0; t < 64; ++t) { rs_step_world(); vf_body_step_all(DT); }
    assert(approx_f(g_bodies.joint_angle[c1] * (180.0f / VF_PI_F), 90.0f, 1.0f));

    /* 3) Servo: 128 -> 180 deg */
    g_bb_cards.code[cid][0] = vf_bb_enc_ldi(0u, 128u);
    vf_bb_drum_reset(&g_bb_drums, d); memset(g_rs.drum_port_out[d], 0, VF_BB_PORTS);
    for (int t = 0; t < 64; ++t) { rs_step_world(); vf_body_step_all(DT); }
    assert(approx_f(g_bodies.joint_angle[c1] * (180.0f / VF_PI_F), 180.0f, 1.0f));

    /* 4) Motor mode: 0 -> stop, +64 -> CW (+angle), 192 (-64) -> CCW (-angle) */
    assert(vf_body_toggle_hinge_mode(h_nid) == VF_HINGE_MODE_MOTOR);
    float a0 = g_bodies.joint_angle[c1];
    g_bb_cards.code[cid][0] = vf_bb_enc_ldi(0u, 0u);
    vf_bb_drum_reset(&g_bb_drums, d); memset(g_rs.drum_port_out[d], 0, VF_BB_PORTS);
    for (int t = 0; t < 16; ++t) { rs_step_world(); vf_body_step_all(DT); }
    assert(approx_f(g_bodies.joint_angle[c1], a0, 1e-5f));

    g_bb_cards.code[cid][0] = vf_bb_enc_ldi(0u, 64u); /* +64 CW */
    vf_bb_drum_reset(&g_bb_drums, d); memset(g_rs.drum_port_out[d], 0, VF_BB_PORTS);
    for (int t = 0; t < 16; ++t) { rs_step_world(); vf_body_step_all(DT); }
    float a_cw = g_bodies.joint_angle[c1];
    assert(a_cw > a0 + 0.3f);

    g_bb_cards.code[cid][0] = vf_bb_enc_ldi(0u, 192u); /* int8_t(-64) CCW */
    vf_bb_drum_reset(&g_bb_drums, d); memset(g_rs.drum_port_out[d], 0, VF_BB_PORTS);
    for (int t = 0; t < 16; ++t) { rs_step_world(); vf_body_step_all(DT); }
    float a_ccw = g_bodies.joint_angle[c1];
    assert(a_ccw < a_cw - 0.3f);

    /* 5) Depth limit: c1 (depth 1) -> c2 (depth 2 OK) -> c3 (depth 3 REJECTED) */
    uint16_t c2 = vf_body_attach_hinge(c1, 0, 1, 0, 4u, VF_RS_NONE);
    assert(c2 > 0u && g_bodies.depth[c2] == 2u);
    uint16_t c3 = vf_body_attach_hinge(c2, 0, 1, 0, 4u, VF_RS_NONE);
    assert(c3 == 0u);

    printf("[PASS] test_hinge_servo_motor_and_depth_limit (Servo 0/90/180, Motor 0/+64/-64, depth<=2)\n");
}

static void test_cmd_vf_subspace_scenario(void) {
    const char *vf_path = "/tmp/vf_test_subspace.vf";
    FILE *f = fopen(vf_path, "w");
    assert(f != NULL);
    fprintf(f,
        "clear 40 4 40 50 10 50\n"
        "box 40 4 40 46 4 46 stone\n"
        "set 43 5 43 subspace_anchor\n"
        "set 44 5 43 cobblestone\n"
        "body_detach 43 5 43\n"
        "assert_body 4 active 1\n"
        "assert_body 4 blocks 2\n"
        "body_set 4 0 1 0 cobblestone\n"
        "assert_body 4 blocks 3\n"
        "body_rot 4 90.0 0.0 0.0\n"
        "body_drydock 4 0\n"
        "tick 16\n"
        "assert_body 4 active 1\n"
    );
    fclose(f);

    vf_cmd_reset_stats();
    assert(vf_cmd_exec_file(vf_path) == 0);
    assert(vf_cmd_drain_tick() > 0u);
    assert(vf_cmd_get_fail_count() == 0u);
    assert(vf_cmd_get_pass_count() == 4u);
    unlink(vf_path);

    printf("[PASS] test_cmd_vf_subspace_scenario (%u assertions)\n", vf_cmd_get_pass_count());
}

int main(void) {
    _Static_assert(sizeof(vf_vk_body_xform_t) == 32u, "vf_vk_body_xform_t must be 32B");
    vf_stone_init(1u, 2u, 3u, NULL);

    test_quaternion_math();
    test_anchor_bfs_detach();
    test_hinge_servo_motor_and_depth_limit();
    test_cmd_vf_subspace_scenario();

    vf_cmd_shutdown();
    printf("ALL 6-DOF SUBSPACE / ANCHOR / HINGE TESTS PASSED!\n");
    return 0;
}
