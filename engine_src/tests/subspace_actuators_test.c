#define _POSIX_C_SOURCE 200809L
#include "vf_stone_world.h"
#include "vf_app_internal.h"
#include "vf_subspace.h"
#include "vf_cmd.h"
#include "vf_babbage.h"

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int approx_f(float a, float b, float eps) { return fabsf(a - b) <= eps; }

static uint32_t lcg_next(uint32_t *st) {
    *st = (*st) * 1664525u + 1013904223u;
    return *st;
}

static float lcg_range(uint32_t *st, float lo, float hi) {
    float u = (float)(lcg_next(st) >> 8u) * (1.0f / 16777216.0f);
    return lo + u * (hi - lo);
}

static void reset_all(void) {
    vf_rs_init(&g_rs);
    vf_bb_pools_init(&g_bb_cards, &g_bb_drums);
    vf_body_init();
    vf_subspace_aero_init();
    vf_subspace_coupler_init();
    g_seated_helm_nid = VF_RS_NONE;
    g_helm_lmb = 0u;
    g_helm_rmb_ticks = 0u;
}

static uint16_t find_child_by_rs_nid(uint16_t nid) {
    for (uint16_t i = 1u; i < VF_BODY_MAX; ++i) {
        if (g_bodies.used[i] && (g_bodies.flags[i] & VF_BODY_F_CHILD) && g_bodies.rs_node_id[i] == nid)
            return i;
    }
    return 0u;
}

/* ============================================================================
 * 1. linear_slider: POS & VEL modes, all 6 facings, depth-2 (root->slider->hinge)
 * ============================================================================ */
static void test_linear_slider_and_depth2(void) {
    const float DT = 1.0f / 64.0f;
    uint16_t slider_blk = find_blk_by_name("linear_slider");
    uint16_t hinge_blk  = find_blk_by_name("hinge_360");
    uint16_t imu_blk    = find_blk_by_name("imu_sensor");
    assert(slider_blk != VF_ST_AIR && hinge_blk != VF_ST_AIR && imu_blk != VF_ST_AIR);

    /* (a) POS mode across all 6 facings (including 0=-Z, 1=+Z): 0 -> 0.0, 127 -> ~7.97, 255 -> 16.0 */
    for (uint8_t f = 0u; f < 6u; ++f) {
        reset_all();
        uint16_t root = vf_body_alloc();
        assert(root == 1u);
        g_bodies.flags[root] = VF_BODY_F_ACTIVE | VF_BODY_F_LOCKED;
        g_bodies.pos[root][0] = 10.0f; g_bodies.pos[root][1] = 20.0f; g_bodies.pos[root][2] = 30.0f;

        set_block_body(root, 0, 0, 0, VF_CELL_PACK(slider_blk, f));
        set_block_body(root, 0, 1, 0, VF_CELL_PACK(imu_blk, 0u));
        uint16_t snid = vf_rs_find(&g_rs, root, 0, 0, 0);
        uint16_t dnid = vf_rs_find(&g_rs, root, 0, 1, 0);
        assert(snid != VF_RS_NONE && dnid != VF_RS_NONE);
        uint16_t cbid = find_child_by_rs_nid(snid);
        assert(cbid > 0u && g_bodies.joint_type[cbid] == VF_JOINT_SLIDER);
        assert(g_bodies.joint_mode[cbid] == VF_SLIDER_MODE_POS);

        float av[3];
        vf_rs_facing_vec3(f, av);
        float base_pos[3] = { g_bodies.pos[cbid][0], g_bodies.pos[cbid][1], g_bodies.pos[cbid][2] };

        /* val = 127 -> target = 127 * 16 / 255 = 7.9686 */
        g_rs.ext_input[dnid] = 127u;
        vf_rs_wake_island(&g_rs, g_rs.island_id[dnid]);
        for (int t = 0; t < 96; ++t) { rs_step_world(); vf_body_step_all(DT); }
        float exp127 = 127.0f * (16.0f / 255.0f);
        assert(approx_f(g_bodies.joint_pos[cbid], exp127, 1e-3f));
        for (int k = 0; k < 3; ++k) {
            assert(approx_f(g_bodies.pos[cbid][k], base_pos[k] + av[k] * exp127, 1e-3f));
        }
        /* No relative rotation */
        assert(approx_f(g_bodies.quat[cbid][3], 1.0f, 1e-5f));

        /* val = 255 -> 16.0 exactly */
        g_rs.ext_input[dnid] = 255u;
        vf_rs_wake_island(&g_rs, g_rs.island_id[dnid]);
        for (int t = 0; t < 128; ++t) { rs_step_world(); vf_body_step_all(DT); }
        assert(approx_f(g_bodies.joint_pos[cbid], 16.0f, 1e-4f));

        /* val = 0 -> 0.0 exactly */
        g_rs.ext_input[dnid] = 0u;
        vf_rs_wake_island(&g_rs, g_rs.island_id[dnid]);
        for (int t = 0; t < 160; ++t) { rs_step_world(); vf_body_step_all(DT); }
        assert(approx_f(g_bodies.joint_pos[cbid], 0.0f, 1e-4f));
    }

    /* (b) VEL mode: 0 = dead stop, +127 = extend to hard clamp 16.0, -127 = retract to hard clamp 0.0 */
    reset_all();
    uint16_t root = vf_body_alloc();
    g_bodies.flags[root] = VF_BODY_F_ACTIVE | VF_BODY_F_LOCKED;
    set_block_body(root, 0, 0, 0, VF_CELL_PACK(slider_blk, 2u)); /* +X */
    set_block_body(root, 0, 1, 0, VF_CELL_PACK(imu_blk, 0u));
    uint16_t snid = vf_rs_find(&g_rs, root, 0, 0, 0);
    uint16_t dnid = vf_rs_find(&g_rs, root, 0, 1, 0);
    uint16_t cbid = find_child_by_rs_nid(snid);
    assert(vf_body_toggle_hinge_mode(snid) == VF_SLIDER_MODE_VEL);

    g_rs.ext_input[dnid] = 0u;
    for (int t = 0; t < 64; ++t) { rs_step_world(); vf_body_step_all(DT); }
    assert(approx_f(g_bodies.joint_pos[cbid], 0.0f, 1e-6f));

    g_rs.ext_input[dnid] = 127u;
    vf_rs_wake_island(&g_rs, g_rs.island_id[dnid]);
    for (int t = 0; t < 200; ++t) { rs_step_world(); vf_body_step_all(DT); }
    assert(approx_f(g_bodies.joint_pos[cbid], 16.0f, 1e-5f)); /* clamped at 16.0 */

    g_rs.ext_input[dnid] = (uint8_t)(int8_t)-127;
    vf_rs_wake_island(&g_rs, g_rs.island_id[dnid]);
    for (int t = 0; t < 200; ++t) { rs_step_world(); vf_body_step_all(DT); }
    assert(approx_f(g_bodies.joint_pos[cbid], 0.0f, 1e-5f)); /* clamped at 0.0 */

    /* (c) Depth-2 hierarchy: root -> linear_slider (+X, stroke 8.0) -> hinge_360 (+Y, 90 deg) */
    reset_all();
    root = vf_body_alloc();
    g_bodies.flags[root] = VF_BODY_F_ACTIVE | VF_BODY_F_LOCKED;
    g_bodies.pos[root][0] = 5.0f; g_bodies.pos[root][1] = 10.0f; g_bodies.pos[root][2] = 15.0f;
    set_block_body(root, 0, 0, 0, VF_CELL_PACK(slider_blk, 2u)); /* +X */
    set_block_body(root, 0, 1, 0, VF_CELL_PACK(imu_blk, 0u));
    snid = vf_rs_find(&g_rs, root, 0, 0, 0);
    dnid = vf_rs_find(&g_rs, root, 0, 1, 0);
    uint16_t s_child = find_child_by_rs_nid(snid);
    assert(s_child > 0u && g_bodies.depth[s_child] == 1u);

    /* Attach hinge on s_child at local (0,0,0), axis = 4 (+Y) */
    set_block_body(s_child, 0, 0, 0, VF_CELL_PACK(hinge_blk, 4u));
    set_block_body(s_child, 1, 0, 0, VF_CELL_PACK(imu_blk, 0u));
    uint16_t hnid  = vf_rs_find(&g_rs, s_child, 0, 0, 0);
    uint16_t hdrv  = vf_rs_find(&g_rs, s_child, 1, 0, 0);
    uint16_t gchild = find_child_by_rs_nid(hnid);
    assert(gchild > 0u && g_bodies.depth[gchild] == 2u);

    /* Extend slider to ~8.0 (val = 128 -> 8.03137) and rotate hinge to 90 deg (val = 64) */
    g_rs.ext_input[dnid] = 128u;
    g_rs.ext_input[hdrv] = 64u;
    vf_rs_wake_island(&g_rs, g_rs.island_id[dnid]);
    vf_rs_wake_island(&g_rs, g_rs.island_id[hdrv]);
    for (int t = 0; t < 160; ++t) { rs_step_world(); vf_body_step_all(DT); }

    float exp_stroke = 128.0f * (16.0f / 255.0f);
    assert(approx_f(g_bodies.joint_pos[s_child], exp_stroke, 1e-3f));
    assert(approx_f(g_bodies.joint_angle[gchild], VF_PI_F * 0.5f, 1e-3f));
    /* World pos of s_child: root(5,10,15) + pivot_parent(1.5 + stroke, 0.5, 0.5) - pivot_child(0.5,0.5,0.5) */
    assert(approx_f(g_bodies.pos[s_child][0], 5.0f + 1.0f + exp_stroke, 1e-3f));
    assert(approx_f(g_bodies.pos[s_child][1], 10.0f, 1e-3f));
    assert(approx_f(g_bodies.pos[s_child][2], 15.0f, 1e-3f));
    /* World pos of gchild: s_child + pivot_parent(0.5, 1.5, 0.5) - rot90Y(0.5, 0.5, 0.5) */
    float rot_pc[3], q90[4];
    const float ay[3] = { 0.0f, 1.0f, 0.0f };
    vf_quat_from_axis_angle(q90, ay, VF_PI_F * 0.5f);
    const float pc[3] = { 0.5f, 0.5f, 0.5f };
    vf_quat_rot_vec3(rot_pc, q90, pc);
    assert(approx_f(g_bodies.pos[gchild][0], g_bodies.pos[s_child][0] + 0.5f - rot_pc[0], 1e-3f));
    assert(approx_f(g_bodies.pos[gchild][1], g_bodies.pos[s_child][1] + 1.5f - rot_pc[1], 1e-3f));
    assert(approx_f(g_bodies.pos[gchild][2], g_bodies.pos[s_child][2] + 0.5f - rot_pc[2], 1e-3f));
    assert(approx_f(fabsf(g_bodies.quat[gchild][1]), sinf(VF_PI_F * 0.25f), 1e-3f));
    assert(approx_f(fabsf(g_bodies.quat[gchild][3]), cosf(VF_PI_F * 0.25f), 1e-3f));

    printf("[PASS] test_linear_slider_and_depth2 (POS 6 facings, VEL clamp 0..16, root->slider->hinge)\n");
}

/* ============================================================================
 * 2. propeller: int8_t sign, torque r x F, 640-tick clamp stress, AVX1 vs Scalar
 * ============================================================================ */
static void test_propeller_and_simd_parity(void) {
    const float DT = 1.0f / 64.0f;
    uint16_t prop_blk = find_blk_by_name("propeller");
    uint16_t imu_blk  = find_blk_by_name("imu_sensor");
    assert(prop_blk != VF_ST_AIR && imu_blk != VF_ST_AIR);

    /* (a) Centered propeller facing 0 (-Z): 0 -> still, +127 -> -Z, -127 -> +Z */
    reset_all();
    uint16_t bid = vf_body_alloc();
    g_bodies.flags[bid] = VF_BODY_F_ACTIVE;
    g_bodies.pos[bid][1] = 200.0f;
    g_bodies.mass[bid] = 400.0f; g_bodies.inv_mass[bid] = 1.0f / 400.0f;
    g_bodies.com[bid][0] = 0.5f; g_bodies.com[bid][1] = 0.5f; g_bodies.com[bid][2] = 0.5f;
    g_bodies.inv_inertia[bid][0] = g_bodies.inv_inertia[bid][1] = g_bodies.inv_inertia[bid][2] = 1.0f / 400.0f;

    set_block_body(bid, 0, 0, 0, VF_CELL_PACK(prop_blk, 0u)); /* N (-Z) */
    set_block_body(bid, 0, 1, 0, VF_CELL_PACK(imu_blk, 0u));
    uint16_t dnid = vf_rs_find(&g_rs, bid, 0, 1, 0);

    /* sig = 0 -> vz == 0 */
    g_rs.ext_input[dnid] = 0u;
    for (int t = 0; t < 16; ++t) { rs_step_world(); vf_subspace_step_aero(DT); vf_body_step_all(DT); }
    assert(approx_f(g_bodies.vel[bid][2], 0.0f, 1e-6f));

    /* sig = +127 -> accelerates strictly in -Z */
    g_rs.ext_input[dnid] = 127u;
    vf_rs_wake_island(&g_rs, g_rs.island_id[dnid]);
    for (int t = 0; t < 32; ++t) { rs_step_world(); vf_subspace_step_aero(DT); vf_body_step_all(DT); }
    assert(g_bodies.vel[bid][2] < -2.0f);

    /* sig = -127 -> reverses toward +Z */
    g_bodies.vel[bid][2] = 0.0f;
    g_rs.ext_input[dnid] = (uint8_t)(int8_t)-127;
    vf_rs_wake_island(&g_rs, g_rs.island_id[dnid]);
    for (int t = 0; t < 32; ++t) { rs_step_world(); vf_subspace_step_aero(DT); vf_body_step_all(DT); }
    assert(g_bodies.vel[bid][2] > 2.0f);

    /* (b) Offset propeller at +3 X, thrust -Z -> r x F = (+3,0,0) x (0,0,-F) = (0, +3F, 0) -> ang_vel[1] > 0! */
    reset_all();
    bid = vf_body_alloc();
    g_bodies.flags[bid] = VF_BODY_F_ACTIVE;
    g_bodies.pos[bid][1] = 200.0f;
    g_bodies.mass[bid] = 400.0f; g_bodies.inv_mass[bid] = 1.0f / 400.0f;
    g_bodies.com[bid][0] = 0.5f; g_bodies.com[bid][1] = 0.5f; g_bodies.com[bid][2] = 0.5f;
    g_bodies.inv_inertia[bid][0] = g_bodies.inv_inertia[bid][1] = g_bodies.inv_inertia[bid][2] = 1.0f / 400.0f;

    set_block_body(bid, 3, 0, 0, VF_CELL_PACK(prop_blk, 0u)); /* lever +3 X, thrust -Z */
    set_block_body(bid, 3, 1, 0, VF_CELL_PACK(imu_blk, 0u));
    dnid = vf_rs_find(&g_rs, bid, 3, 1, 0);
    g_rs.ext_input[dnid] = 127u;
    vf_rs_wake_island(&g_rs, g_rs.island_id[dnid]);

    for (int t = 0; t < 8; ++t) { rs_step_world(); vf_subspace_step_aero(DT); vf_body_step_all(DT); }
    assert(g_bodies.ang_vel[bid][1] > 0.5f);

    /* (c) 640-tick (10s) asymmetric full-throttle stress: zero NaN/Inf, |vel| <= 80, |ang_vel| <= 6 */
    for (int t = 0; t < 640; ++t) {
        g_bodies.pos[bid][1] = 200.0f; /* keep airborne */
        rs_step_world();
        vf_subspace_step_aero(DT);
        vf_body_step_all(DT);
        float vmag = sqrtf(g_bodies.vel[bid][0]*g_bodies.vel[bid][0] +
                           g_bodies.vel[bid][1]*g_bodies.vel[bid][1] +
                           g_bodies.vel[bid][2]*g_bodies.vel[bid][2]);
        float wmag = sqrtf(g_bodies.ang_vel[bid][0]*g_bodies.ang_vel[bid][0] +
                           g_bodies.ang_vel[bid][1]*g_bodies.ang_vel[bid][1] +
                           g_bodies.ang_vel[bid][2]*g_bodies.ang_vel[bid][2]);
        assert(isfinite(vmag) && isfinite(wmag));
        assert(vmag <= 80.001f && wmag <= 6.001f);
    }

    /* (d) Differential SIMD AVX1 vs Scalar across 1000 random configs + edge tails */
    const uint32_t TAIL_SIZES[8] = { 1u, 7u, 8u, 9u, 15u, 17u, 63u, 65u };
    uint32_t rng = 0xDEADBEEFu;
    float rx[72], ry[72], rz[72], dx[72], dy[72], dz[72], th[72];
    float fx_s[72], fy_s[72], fz_s[72], tx_s[72], ty_s[72], tz_s[72];
    float fx_v[72], fy_v[72], fz_v[72], tx_v[72], ty_v[72], tz_v[72];

    for (int tc = 0; tc < 1000; ++tc) {
        uint32_t n = (tc < 8) ? TAIL_SIZES[tc] : (1u + (lcg_next(&rng) % 65u));
        for (uint32_t i = 0u; i < n; ++i) {
            rx[i] = lcg_range(&rng, -16.0f, 16.0f);
            ry[i] = lcg_range(&rng, -16.0f, 16.0f);
            rz[i] = lcg_range(&rng, -16.0f, 16.0f);
            dx[i] = lcg_range(&rng, -1.0f, 1.0f);
            dy[i] = lcg_range(&rng, -1.0f, 1.0f);
            dz[i] = lcg_range(&rng, -1.0f, 1.0f);
            th[i] = lcg_range(&rng, -4000.0f, 4000.0f);
        }
        vf_subspace_aero_eval_propellers_scalar(n, rx, ry, rz, dx, dy, dz, th, fx_s, fy_s, fz_s, tx_s, ty_s, tz_s);
        vf_subspace_aero_eval_propellers(n, rx, ry, rz, dx, dy, dz, th, fx_v, fy_v, fz_v, tx_v, ty_v, tz_v);
        for (uint32_t i = 0u; i < n; ++i) {
            assert(approx_f(fx_s[i], fx_v[i], 1e-3f));
            assert(approx_f(fy_s[i], fy_v[i], 1e-3f));
            assert(approx_f(fz_s[i], fz_v[i], 1e-3f));
            assert(approx_f(tx_s[i], tx_v[i], 1e-3f));
            assert(approx_f(ty_s[i], ty_v[i], 1e-3f));
            assert(approx_f(tz_s[i], tz_v[i], 1e-3f));
        }
    }

    printf("[PASS] test_propeller_and_simd_parity (sign, r x F, 640-tick clamps, 1000 AVX1 vs Scalar)\n");
}

/* ============================================================================
 * 3. lift_balloon: hover, climb, descend, overload fall, pendulum stabilization
 * ============================================================================ */
static void test_lift_balloon_physics(void) {
    const float DT = 1.0f / 64.0f;
    uint16_t bal_blk = find_blk_by_name("lift_balloon");
    uint16_t imu_blk = find_blk_by_name("imu_sensor");
    assert(bal_blk != VF_ST_AIR && imu_blk != VF_ST_AIR);

    /* (a) Hover (sig=0), climb (sig=+127), descend (sig=-127) */
    reset_all();
    uint16_t bid = vf_body_alloc();
    g_bodies.flags[bid] = VF_BODY_F_ACTIVE;
    g_bodies.pos[bid][1] = 100.0f;
    g_bodies.mass[bid] = 300.0f; g_bodies.inv_mass[bid] = 1.0f / 300.0f; /* weight = 2943 N < 3500 N cap */
    g_bodies.com[bid][0] = 0.5f; g_bodies.com[bid][1] = 0.5f; g_bodies.com[bid][2] = 0.5f;
    g_bodies.inv_inertia[bid][0] = g_bodies.inv_inertia[bid][1] = g_bodies.inv_inertia[bid][2] = 1.0f / 300.0f;

    set_block_body(bid, 0, 0, 0, bal_blk);
    set_block_body(bid, 1, 0, 0, VF_CELL_PACK(imu_blk, 0u));
    uint16_t dnid = vf_rs_find(&g_rs, bid, 1, 0, 0);

    g_rs.ext_input[dnid] = 0u;
    for (int t = 0; t < 128; ++t) { rs_step_world(); vf_subspace_step_aero(DT); vf_body_step_all(DT); }
    assert(fabsf(g_bodies.vel[bid][1]) < 0.05f);
    assert(approx_f(g_bodies.pos[bid][1], 100.0f, 0.2f));

    g_rs.ext_input[dnid] = 127u;
    vf_rs_wake_island(&g_rs, g_rs.island_id[dnid]);
    for (int t = 0; t < 32; ++t) { rs_step_world(); vf_subspace_step_aero(DT); vf_body_step_all(DT); }
    assert(g_bodies.vel[bid][1] > 1.0f && g_bodies.pos[bid][1] > 100.5f);

    g_bodies.vel[bid][1] = 0.0f;
    g_rs.ext_input[dnid] = (uint8_t)(int8_t)-127;
    vf_rs_wake_island(&g_rs, g_rs.island_id[dnid]);
    for (int t = 0; t < 32; ++t) { rs_step_world(); vf_subspace_step_aero(DT); vf_body_step_all(DT); }
    assert(g_bodies.vel[bid][1] < -1.0f);

    /* (b) Overload: 1 balloon on 2000 kg craft (weight 19620 N > 3500 N cap) MUST fall! */
    reset_all();
    bid = vf_body_alloc();
    g_bodies.flags[bid] = VF_BODY_F_ACTIVE;
    g_bodies.pos[bid][1] = 100.0f;
    g_bodies.mass[bid] = 2000.0f; g_bodies.inv_mass[bid] = 1.0f / 2000.0f;
    g_bodies.com[bid][0] = 0.5f; g_bodies.com[bid][1] = 0.5f; g_bodies.com[bid][2] = 0.5f;
    g_bodies.inv_inertia[bid][0] = g_bodies.inv_inertia[bid][1] = g_bodies.inv_inertia[bid][2] = 1.0f / 2000.0f;
    set_block_body(bid, 0, 0, 0, bal_blk);
    for (int t = 0; t < 64; ++t) { rs_step_world(); vf_subspace_step_aero(DT); vf_body_step_all(DT); }
    assert(g_bodies.vel[bid][1] < -2.0f && g_bodies.pos[bid][1] < 97.0f);

    /* (c) Pendulum stabilization: balloon at +4 Y above CoM, initial 30 deg roll -> reduces toward 0 */
    reset_all();
    bid = vf_body_alloc();
    g_bodies.flags[bid] = VF_BODY_F_ACTIVE;
    g_bodies.pos[bid][1] = 100.0f;
    g_bodies.mass[bid] = 300.0f; g_bodies.inv_mass[bid] = 1.0f / 300.0f;
    g_bodies.com[bid][0] = 0.5f; g_bodies.com[bid][1] = 0.5f; g_bodies.com[bid][2] = 0.5f;
    g_bodies.inv_inertia[bid][0] = g_bodies.inv_inertia[bid][1] = g_bodies.inv_inertia[bid][2] = 1.0f / 2000.0f;
    set_block_body(bid, 0, 4, 0, bal_blk);
    vf_body_set_rot_euler(bid, 0.0f, 0.0f, 30.0f);
    float y0, p0, r0;
    vf_quat_to_euler_yxz(g_bodies.quat[bid], &y0, &p0, &r0);
    for (int t = 0; t < 128; ++t) { rs_step_world(); vf_subspace_step_aero(DT); vf_body_step_all(DT); }
    float y1, p1, r1;
    vf_quat_to_euler_yxz(g_bodies.quat[bid], &y1, &p1, &r1);
    assert(fabsf(r1) < fabsf(r0) * 0.5f);

    printf("[PASS] test_lift_balloon_physics (hover, climb, descend, overload fall, pendulum %.1f->%.1f deg)\n",
           r0 * 180.0f / VF_PI_F, r1 * 180.0f / VF_PI_F);
}

/* ============================================================================
 * 4. coupler + auto-bridges vf_rs_bridge_t (world-0 lock, body-to-body, 0 self-latch)
 * ============================================================================ */
static void test_coupler_and_auto_bridges(void) {
    const float DT = 1.0f / 64.0f;
    uint16_t cpl_blk = find_blk_by_name("coupler");
    uint16_t bus_blk = find_blk_by_name("redstone_bus");
    uint16_t imu_blk = find_blk_by_name("imu_sensor");
    assert(cpl_blk != VF_ST_AIR && bus_blk != VF_ST_AIR && imu_blk != VF_ST_AIR);

    /* (a) World-0 docking: sig > 0 locks VF_BODY_F_COUPLED (no fall); sig = 0 releases & falls */
    reset_all();
    set_block_world(50, 20, 50, VF_ST_STONE);
    uint16_t ba = vf_body_alloc();
    g_bodies.flags[ba] = VF_BODY_F_ACTIVE;
    g_bodies.pos[ba][0] = 50.0f; g_bodies.pos[ba][1] = 21.0f; g_bodies.pos[ba][2] = 50.0f;
    g_bodies.mass[ba] = 200.0f; g_bodies.inv_mass[ba] = 1.0f / 200.0f;

    set_block_body(ba, 0, 0, 0, VF_CELL_PACK(cpl_blk, 5u)); /* facing -Y toward (50,20,50) stone */
    set_block_body(ba, 0, 1, 0, VF_CELL_PACK(imu_blk, 0u));
    uint16_t dnid = vf_rs_find(&g_rs, ba, 0, 1, 0);
    g_rs.ext_input[dnid] = 100u;
    vf_rs_wake_island(&g_rs, g_rs.island_id[dnid]);

    for (int t = 0; t < 32; ++t) { rs_step_world(); vf_subspace_step_couplers(); vf_subspace_step_aero(DT); vf_body_step_all(DT); }
    assert((g_bodies.flags[ba] & VF_BODY_F_COUPLED) != 0u);
    assert(approx_f(g_bodies.pos[ba][1], 21.0f, 1e-3f));

    /* Release coupler -> falls under gravity */
    g_rs.ext_input[dnid] = 0u;
    vf_rs_wake_island(&g_rs, g_rs.island_id[dnid]);
    for (int t = 0; t < 32; ++t) { rs_step_world(); vf_subspace_step_couplers(); vf_subspace_step_aero(DT); vf_body_step_all(DT); }
    assert((g_bodies.flags[ba] & VF_BODY_F_COUPLED) == 0u);
    assert(g_bodies.pos[ba][1] < 20.5f);
    set_block_world(50, 20, 50, VF_ST_AIR);

    /* (b) Body-to-body docking + 8-bit auto-bridge (213 -> 213 -> 0 without self-latch!)
     *     + second independent coupler bridge stays intact when first uncouples! */
    reset_all();
    ba = vf_body_alloc();
    uint16_t bb = vf_body_alloc();
    uint16_t bc = vf_body_alloc();
    uint16_t bd = vf_body_alloc();
    g_bodies.flags[ba] = VF_BODY_F_ACTIVE | VF_BODY_F_LOCKED;
    g_bodies.flags[bb] = VF_BODY_F_ACTIVE;
    g_bodies.flags[bc] = VF_BODY_F_ACTIVE | VF_BODY_F_LOCKED;
    g_bodies.flags[bd] = VF_BODY_F_ACTIVE;

    /* Pair 1: A at (10,50,10) facing +X(2), B at (11,50,10) facing -X(3) */
    g_bodies.pos[ba][0] = 10.0f; g_bodies.pos[ba][1] = 50.0f; g_bodies.pos[ba][2] = 10.0f;
    g_bodies.pos[bb][0] = 11.0f; g_bodies.pos[bb][1] = 50.0f; g_bodies.pos[bb][2] = 10.0f;
    set_block_body(ba, 0, 0, 0, VF_CELL_PACK(cpl_blk, 2u)); /* +X */
    set_block_body(ba, -1, 0, 0, VF_CELL_PACK(imu_blk, 0u)); /* coupler power (back face -X) */
    set_block_body(ba, 0, 0, 1, bus_blk);                   /* side data bus A */
    set_block_body(ba, 0, 0, 2, VF_CELL_PACK(imu_blk, 0u)); /* data driver A */

    set_block_body(bb, 0, 0, 0, VF_CELL_PACK(cpl_blk, 3u)); /* -X */
    set_block_body(bb, 0, 0, 1, bus_blk);                   /* side data bus B */

    /* Pair 2 (independent): C at (30,50,10) facing +X(2), D at (31,50,10) facing -X(3) */
    g_bodies.pos[bc][0] = 30.0f; g_bodies.pos[bc][1] = 50.0f; g_bodies.pos[bc][2] = 10.0f;
    g_bodies.pos[bd][0] = 31.0f; g_bodies.pos[bd][1] = 50.0f; g_bodies.pos[bd][2] = 10.0f;
    set_block_body(bc, 0, 0, 0, VF_CELL_PACK(cpl_blk, 2u));
    set_block_body(bc, -1, 0, 0, VF_CELL_PACK(imu_blk, 0u));
    set_block_body(bc, 0, 0, 1, bus_blk);
    set_block_body(bc, 0, 0, 2, VF_CELL_PACK(imu_blk, 0u));
    set_block_body(bd, 0, 0, 0, VF_CELL_PACK(cpl_blk, 3u));
    set_block_body(bd, 0, 0, 1, bus_blk);

    uint16_t pwr_a  = vf_rs_find(&g_rs, ba, -1, 0, 0);
    uint16_t drv_a  = vf_rs_find(&g_rs, ba, 0, 0, 2);
    uint16_t bus_b  = vf_rs_find(&g_rs, bb, 0, 0, 1);
    uint16_t pwr_c  = vf_rs_find(&g_rs, bc, -1, 0, 0);
    uint16_t drv_c  = vf_rs_find(&g_rs, bc, 0, 0, 2);
    uint16_t bus_d  = vf_rs_find(&g_rs, bd, 0, 0, 1);
    assert(pwr_a != VF_RS_NONE && drv_a != VF_RS_NONE && bus_b != VF_RS_NONE);
    assert(pwr_c != VF_RS_NONE && drv_c != VF_RS_NONE && bus_d != VF_RS_NONE);

    /* Engage both couplers and send 213u on A and 177u on C */
    g_rs.ext_input[pwr_a] = 1u;   g_rs.ext_input[drv_a] = 213u;
    g_rs.ext_input[pwr_c] = 1u;   g_rs.ext_input[drv_c] = 177u;
    for (int t = 0; t < 4; ++t) { rs_step_world(); vf_subspace_step_couplers(); vf_body_step_all(DT); }
    assert((g_bodies.flags[bb] & VF_BODY_F_COUPLED) != 0u);
    assert((g_bodies.flags[bd] & VF_BODY_F_COUPLED) != 0u);
    assert(g_rs.visual_power[bus_b] == 213u);
    assert(g_rs.visual_power[bus_d] == 177u);

    /* Drop A signal to 0 -> B MUST drop to 0 in <= 2 ticks (ZERO self-latch!) */
    g_rs.ext_input[drv_a] = 0u;
    vf_rs_wake_island(&g_rs, g_rs.island_id[drv_a]);
    for (int t = 0; t < 2; ++t) { rs_step_world(); vf_subspace_step_couplers(); }
    assert(g_rs.visual_power[bus_b] == 0u);

    /* Raise A back to 213u, then uncouple A while A is still 213u -> B drops to 0, D stays 177u! */
    g_rs.ext_input[drv_a] = 213u;
    vf_rs_wake_island(&g_rs, g_rs.island_id[drv_a]);
    for (int t = 0; t < 2; ++t) { rs_step_world(); vf_subspace_step_couplers(); }
    assert(g_rs.visual_power[bus_b] == 213u);

    g_rs.ext_input[pwr_a] = 0u;
    vf_rs_wake_island(&g_rs, g_rs.island_id[pwr_a]);
    for (int t = 0; t < 3; ++t) { rs_step_world(); vf_subspace_step_couplers(); }
    assert((g_bodies.flags[bb] & VF_BODY_F_COUPLED) == 0u);
    assert(g_rs.visual_power[bus_b] == 0u);
    assert(g_rs.visual_power[bus_d] == 177u); /* Pair 2 untouched! */

    printf("[PASS] test_coupler_and_auto_bridges (world-0 lock, 213->213->0 no self-latch, isolated uncouple)\n");
}

/* ============================================================================
 * 5. Procedural Textures 1356..1359 (AVX1 vs Scalar) + Save/Load + Helm RMB Split
 * ============================================================================ */
static void test_textures_saveload_and_helm_rmb(void) {
    /* (a) Bit-exact AVX1 vs Scalar parity for layers 1356..1359 */
    uint8_t simd_px[1024], scal_px[1024];
    for (uint32_t layer = VF_RS8B_TEX_SLIDER; layer <= VF_RS8B_TEX_BALLOON; ++layer) {
        memset(simd_px, 0xAA, sizeof(simd_px));
        memset(scal_px, 0x55, sizeof(scal_px));
        vf_bb_gen_tex16(layer, simd_px);
        vf_bb_gen_tex16_scalar(layer, scal_px);
        assert(memcmp(simd_px, scal_px, sizeof(simd_px)) == 0);
        int distinct = 0;
        for (size_t p = 0; p < 256u; ++p) {
            assert(simd_px[p * 4u + 3u] == 255u);
            if (p > 0u && memcmp(&simd_px[p * 4u], &simd_px[0], 4u) != 0) distinct++;
        }
        assert(distinct > 32);
    }

    /* (b) Helm RMB split: looking straight -> fires RMB=255 (stays seated); pitch < -60 -> dismounts */
    reset_all();
    uint16_t helm_blk = find_blk_by_name("helm");
    set_block_world(10, 10, 10, VF_CELL_PACK(helm_blk, 0u));
    uint16_t hnid = vf_rs_find(&g_rs, 0u, 10, 10, 10);
    assert(hnid != VF_RS_NONE);
    g_seated_helm_nid = hnid;
    g_hit_valid = 0;
    g_last_pitch = 0.0f;
    assert(vf_app_try_use_rmb() == 1);
    assert(g_seated_helm_nid == hnid);
    assert(g_helm_rmb_ticks == 4u);

    g_last_pitch = -75.0f;
    assert(vf_app_try_use_rmb() == 1);
    assert(g_seated_helm_nid == VF_RS_NONE);
    assert(g_helm_rmb_ticks == 0u);
    set_block_world(10, 10, 10, VF_ST_AIR);

    /* (c) VFS save/load round-trip with all 4 new actuator blocks */
    const char *save_path = "/tmp/vf_subspace_actuators_save.vfs";
    unlink(save_path);
    vf_stone_init(1u, 2u, 3u, save_path);
    reset_all();

    set_block_world(60, 10, 60, VF_CELL_PACK(find_blk_by_name("linear_slider"), 2u));
    set_block_world(62, 10, 60, VF_CELL_PACK(find_blk_by_name("coupler"), 1u));
    set_block_world(64, 10, 60, VF_CELL_PACK(find_blk_by_name("propeller"), 0u));
    set_block_world(66, 10, 60, VF_CELL_PACK(find_blk_by_name("lift_balloon"), 4u));
    uint16_t cnid = vf_rs_find(&g_rs, 0u, 62, 10, 60);
    assert(cnid != VF_RS_NONE);
    g_rs.param[cnid] = 1u; /* RX mode */

    vf_stone_save();
    vf_stone_init(1u, 2u, 3u, save_path);
    unlink(save_path);

    assert(vf_rs_find(&g_rs, 0u, 60, 10, 60) != VF_RS_NONE);
    assert(g_rs.kind[vf_rs_find(&g_rs, 0u, 60, 10, 60)] == VF_RS_KIND_SLIDER);
    uint16_t cnid2 = vf_rs_find(&g_rs, 0u, 62, 10, 60);
    assert(cnid2 != VF_RS_NONE && g_rs.kind[cnid2] == VF_RS_KIND_COUPLER && g_rs.param[cnid2] == 1u);
    assert(g_rs.kind[vf_rs_find(&g_rs, 0u, 64, 10, 60)] == VF_RS_KIND_PROPELLER);
    assert(g_rs.kind[vf_rs_find(&g_rs, 0u, 66, 10, 60)] == VF_RS_KIND_BALLOON);

    printf("[PASS] test_textures_saveload_and_helm_rmb (tex 1356..1359 AVX1=scalar, RMB split, VFS round-trip)\n");
}

int main(void) {
    vf_stone_init(1u, 2u, 3u, NULL);

    test_linear_slider_and_depth2();
    test_propeller_and_simd_parity();
    test_lift_balloon_physics();
    test_coupler_and_auto_bridges();
    test_textures_saveload_and_helm_rmb();

    vf_cmd_shutdown();
    printf("=== ALL subspace_actuators_test CHECKS PASSED ===\n");
    return 0;
}
