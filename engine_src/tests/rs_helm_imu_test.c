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

static void build_yxz_quat(float out_q[4], float yaw, float pitch, float roll) {
    float qy[4], qx[4], qz[4], qyx[4];
    const float ay[3] = { 0.0f, 1.0f, 0.0f };
    const float ax[3] = { 1.0f, 0.0f, 0.0f };
    const float az[3] = { 0.0f, 0.0f, 1.0f };
    vf_quat_from_axis_angle(qy, ay, yaw);
    vf_quat_from_axis_angle(qx, ax, pitch);
    vf_quat_from_axis_angle(qz, az, roll);
    vf_quat_mul(qyx, qy, qx);
    vf_quat_mul(out_q, qyx, qz);
    vf_quat_norm(out_q);
}

static float quat_abs_dot(const float a[4], const float b[4]) {
    return fabsf(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]);
}

static uint32_t lcg_next(uint32_t *state) {
    *state = (*state) * 1664525u + 1013904223u;
    return *state;
}

static float lcg_unit_f(uint32_t *state) {
    return (float)(lcg_next(state) >> 8u) * (1.0f / 16777216.0f);
}

static int is_rs_idle(void) {
    return (g_rs.active_mask[0] | g_rs.active_mask[1] | g_rs.active_mask[2] | g_rs.active_mask[3]) == 0ULL;
}

static void reset_rs_clean(void) {
    vf_rs_init(&g_rs);
    vf_bb_pools_init(&g_bb_cards, &g_bb_drums);
    vf_body_init();
    g_seated_helm_nid = VF_RS_NONE;
    g_helm_lmb = 0u;
}

/* ============================================================================
 * 1. Vanilla cleanup + 8-bit bridge (no 15u clamp) + 16-block wire attenuation
 * ============================================================================ */
static void test_8bit_bridge_and_16block_wire(void) {
    reset_rs_clean();

    /* Verify redstone_lamp is gone from registry, helm & imu_sensor registered */
    assert(find_blk_by_name("redstone_lamp") == VF_ST_AIR);
    assert(find_blk_by_name("helm") != VF_ST_AIR);
    assert(find_blk_by_name("imu_sensor") != VF_ST_AIR);

    /* (a) Non-byte-bus bridge (is_byte_bus = 0) MUST pass full 8-bit byte (200) without 15u clamp */
    uint16_t src   = vf_rs_set_node(&g_rs, 0u, 0, 10, 0, VF_RS_KIND_IMU,  0u, 0u);
    uint16_t dst   = vf_rs_set_node(&g_rs, 1u, 0, 10, 0, VF_RS_KIND_WIRE, 0u, 0u);
    uint16_t probe = vf_rs_set_node(&g_rs, 1u, 1, 10, 0, VF_RS_KIND_BUS,  0u, 0u);
    assert(src != VF_RS_NONE && dst != VF_RS_NONE && probe != VF_RS_NONE);
    g_rs.ext_input[src] = 200u;
    g_rs.bridges[0] = (vf_rs_bridge_t){ src, dst, 1u, 0u /* is_byte_bus = 0 */, 0u };
    g_rs.bridge_count = 1u;
    g_rs.dirty_graph = 1u;

    for (int t = 0; t < 4; ++t) vf_rs_step(&g_rs);
    assert(g_rs.visual_power[src] == 200u);
    assert(g_rs.visual_power[probe] == 200u);

    /* (b) 16-block wire (dist 0..15) passes full 8-bit 200; 17th block (dist 16) drops to 0 */
    vf_rs_init(&g_rs);
    uint16_t drv = vf_rs_set_node(&g_rs, 0u, 10, 10, 10, VF_RS_KIND_IMU, 0u, 0u);
    assert(drv != VF_RS_NONE);
    g_rs.ext_input[drv] = 200u;
    uint16_t wires[18];
    for (int i = 0; i < 18; ++i) {
        wires[i] = vf_rs_set_node(&g_rs, 0u, 11 + i, 10, 10, VF_RS_KIND_WIRE, 0u, 0u);
        assert(wires[i] != VF_RS_NONE);
    }
    for (int t = 0; t < 4; ++t) vf_rs_step(&g_rs);

    for (int i = 0; i < 16; ++i) {
        assert(g_rs.visual_power[wires[i]] == 200u);
        assert(g_rs.wire_dist[wires[i]] == (uint8_t)i);
    }
    /* 17th and 18th blocks cut off cleanly to 0 */
    assert(g_rs.visual_power[wires[16]] == 0u);
    assert(g_rs.visual_power[wires[17]] == 0u);

    printf("[PASS] test_8bit_bridge_and_16block_wire (bridge=200, wire[0..15]=200, wire[16]=0)\n");
}

/* ============================================================================
 * 2. Unified Multi-Port Bank: 64 Drums + 64 Helms + 65th reject + 32 reuse
 * ============================================================================ */
static void test_multiport_bank_64_drums_64_helms(void) {
    reset_rs_clean();

    uint16_t drum_blk = find_blk_by_name("babbage_drum");
    uint16_t helm_blk = find_blk_by_name("helm");
    assert(drum_blk != VF_ST_AIR && helm_blk != VF_ST_AIR);

    uint16_t drum_nids[64];
    uint16_t helm_nids[64];
    uint8_t seen_helm_slots[64];
    memset(seen_helm_slots, 0, sizeof(seen_helm_slots));

    /* Allocate 64 drums (slots 0..63) */
    for (int i = 0; i < 64; ++i) {
        int x = 100 + (i % 16) * 2;
        int z = 100 + (i / 16) * 2;
        set_block_world(x, 20, z, drum_blk);
        drum_nids[i] = vf_rs_find(&g_rs, 0u, x, 20, z);
        assert(drum_nids[i] != VF_RS_NONE);
        uint8_t did = g_rs.drum_id[drum_nids[i]];
        assert(did < VF_BB_MAX_DRUMS);
        assert(g_rs.port_slot[drum_nids[i]] == did);
    }

    /* Allocate 64 helms (slots 64..127) simultaneously */
    for (int i = 0; i < 64; ++i) {
        int x = 200 + (i % 16) * 2;
        int z = 100 + (i / 16) * 2;
        set_block_world(x, 20, z, VF_CELL_PACK(helm_blk, (uint8_t)(i & 3)));
        helm_nids[i] = vf_rs_find(&g_rs, 0u, x, 20, z);
        assert(helm_nids[i] != VF_RS_NONE);
        uint8_t ps = g_rs.port_slot[helm_nids[i]];
        assert(ps >= VF_RS_HELM_SLOT_BASE && ps < VF_RS_MAX_PORT_SLOTS);
        uint8_t bit = (uint8_t)(ps - VF_RS_HELM_SLOT_BASE);
        assert(seen_helm_slots[bit] == 0u);
        seen_helm_slots[bit] = 1u;
    }
    assert(g_rs.helm_slot_mask == ~0ULL);

    /* 65th helm must NOT crash or overwrite any slot */
    set_block_world(300, 20, 100, helm_blk);
    uint16_t helm65 = vf_rs_find(&g_rs, 0u, 300, 20, 100);
    assert(helm65 != VF_RS_NONE);
    assert(g_rs.port_slot[helm65] == VF_RS_PORT_NONE);
    assert(g_rs.helm_slot_mask == ~0ULL);

    /* Verify drum[0] and helm[0] write to independent port_out slots */
    uint8_t d0_slot = g_rs.port_slot[drum_nids[0]];
    uint8_t h0_slot = g_rs.port_slot[helm_nids[0]];
    assert(d0_slot < 64u && h0_slot >= 64u);
    g_rs.port_out[d0_slot][0] = 0x5Au;
    vf_rs_helm_set_inputs(&g_rs, helm_nids[0], 1, 0, 0, 0, 0, 0, 0, 0);
    assert(g_rs.port_out[d0_slot][0] == 0x5Au);
    assert(g_rs.port_out[h0_slot][0] == 127u);

    /* Free 32 helms (all even indices), verify mask & O(1) ctzll reuse */
    for (int i = 0; i < 64; i += 2) {
        int x = 200 + (i % 16) * 2;
        int z = 100 + (i / 16) * 2;
        set_block_world(x, 20, z, VF_ST_AIR);
    }
    assert(__builtin_popcountll(g_rs.helm_slot_mask) == 32);

    /* Re-allocate 32 helms and verify all 32 slots are cleanly reclaimed */
    for (int i = 0; i < 64; i += 2) {
        int x = 200 + (i % 16) * 2;
        int z = 100 + (i / 16) * 2;
        set_block_world(x, 20, z, VF_CELL_PACK(helm_blk, 1u));
        uint16_t nid = vf_rs_find(&g_rs, 0u, x, 20, z);
        assert(nid != VF_RS_NONE);
        assert(g_rs.port_slot[nid] >= VF_RS_HELM_SLOT_BASE && g_rs.port_slot[nid] < VF_RS_MAX_PORT_SLOTS);
    }
    assert(g_rs.helm_slot_mask == ~0ULL);

    /* Clean up placed blocks */
    set_block_world(300, 20, 100, VF_ST_AIR);
    for (int i = 0; i < 64; ++i) {
        set_block_world(100 + (i % 16) * 2, 20, 100 + (i / 16) * 2, VF_ST_AIR);
        set_block_world(200 + (i % 16) * 2, 20, 100 + (i / 16) * 2, VF_ST_AIR);
    }
    assert(g_rs.helm_slot_mask == 0ULL);

    printf("[PASS] test_multiport_bank_64_drums_64_helms (128 slots active, 65th rejected, 32 reused)\n");
}

/* ============================================================================
 * 3. Helm: 4 Orientations x 6 Faces (24 checks), Opposing Keys, LMB/RMB, Release, Sleep
 * ============================================================================ */
static void test_helm_orientations_and_idle_sleep(void) {
    static const uint8_t EXPECT_LUT[4][4] = {
        { 0u, 2u, 3u, 1u }, /* facing 0 (N/-Z): Front=0, Right=2, Left=3, Back=1 */
        { 1u, 3u, 2u, 0u }, /* facing 1 (S/+Z): Front=1, Right=3, Left=2, Back=0 */
        { 2u, 1u, 0u, 3u }, /* facing 2 (E/+X): Front=2, Right=1, Left=0, Back=3 */
        { 3u, 0u, 1u, 2u }  /* facing 3 (W/-X): Front=3, Right=0, Left=1, Back=2 */
    };
    static const int DX[6] = {  0,  0,  1, -1,  0,  0 };
    static const int DY[6] = {  0,  0,  0,  0,  1, -1 };
    static const int DZ[6] = { -1,  1,  0,  0,  0,  0 };

    uint16_t helm_blk = find_blk_by_name("helm");
    uint16_t bus_blk  = find_blk_by_name("redstone_bus");
    assert(helm_blk != VF_ST_AIR && bus_blk != VF_ST_AIR);

    int total_face_checks = 0;

    for (uint8_t facing = 0u; facing < 4u; ++facing) {
        reset_rs_clean();
        const int cx = 30, cy = 30, cz = 30;
        set_block_world(cx, cy, cz, VF_CELL_PACK(helm_blk, facing));
        uint16_t hnid = vf_rs_find(&g_rs, 0u, cx, cy, cz);
        assert(hnid != VF_RS_NONE);

        uint16_t probes[6];
        for (int f = 0; f < 6; ++f) {
            set_block_world(cx + DX[f], cy + DY[f], cz + DZ[f], bus_blk);
            probes[f] = vf_rs_find(&g_rs, 0u, cx + DX[f], cy + DY[f], cz + DZ[f]);
            assert(probes[f] != VF_RS_NONE);
        }

        /* Drive all 4 distinct channels simultaneously: W(+127), A(-127), Space(+127), LMB(127) */
        vf_rs_helm_set_inputs(&g_rs, hnid, 1, 0, 1, 0, 1, 0, 1, 0);
        for (int t = 0; t < 3; ++t) vf_rs_step(&g_rs);

        uint8_t pf = EXPECT_LUT[facing][0];
        uint8_t pr = EXPECT_LUT[facing][1];
        uint8_t pl = EXPECT_LUT[facing][2];
        uint8_t pb = EXPECT_LUT[facing][3];

        assert(g_rs.visual_power[probes[pf]] == (uint8_t)(int8_t)127);
        assert(g_rs.visual_power[probes[pr]] == (uint8_t)(int8_t)-127);
        assert(g_rs.visual_power[probes[pl]] == (uint8_t)(int8_t)127);
        assert(g_rs.visual_power[probes[pb]] == 127u);
        assert(g_rs.visual_power[probes[4]] == 0u); /* +Y dead */
        assert(g_rs.visual_power[probes[5]] == 0u); /* -Y dead */
        total_face_checks += 6;

        /* Opposite polarity + RMB: S(-127), D(+127), Shift(-127), RMB(255) */
        vf_rs_helm_set_inputs(&g_rs, hnid, 0, 1, 0, 1, 0, 1, 0, 1);
        for (int t = 0; t < 3; ++t) vf_rs_step(&g_rs);
        assert(g_rs.visual_power[probes[pf]] == (uint8_t)(int8_t)-127);
        assert(g_rs.visual_power[probes[pr]] == (uint8_t)(int8_t)127);
        assert(g_rs.visual_power[probes[pl]] == (uint8_t)(int8_t)-127);
        assert(g_rs.visual_power[probes[pb]] == 255u);
        assert(g_rs.visual_power[probes[4]] == 0u);
        assert(g_rs.visual_power[probes[5]] == 0u);

        /* Opposing keys cancel to 0; LMB+RMB = 255 */
        vf_rs_helm_set_inputs(&g_rs, hnid, 1, 1, 1, 1, 1, 1, 1, 1);
        for (int t = 0; t < 3; ++t) vf_rs_step(&g_rs);
        assert(g_rs.visual_power[probes[pf]] == 0u);
        assert(g_rs.visual_power[probes[pr]] == 0u);
        assert(g_rs.visual_power[probes[pl]] == 0u);
        assert(g_rs.visual_power[probes[pb]] == 255u);

        /* Idle sleep: settle, then re-send identical inputs -> active_mask MUST stay 0 */
        for (int t = 0; t < 4; ++t) vf_rs_step(&g_rs);
        assert(is_rs_idle());
        vf_rs_helm_set_inputs(&g_rs, hnid, 1, 1, 1, 1, 1, 1, 1, 1);
        assert(is_rs_idle());

        /* Release: must immediately zero all 4 ports and wake island */
        vf_rs_helm_release(&g_rs, hnid);
        assert(!is_rs_idle());
        for (int t = 0; t < 3; ++t) vf_rs_step(&g_rs);
        for (int f = 0; f < 6; ++f) {
            assert(g_rs.visual_power[probes[f]] == 0u);
        }

        /* Clean up */
        set_block_world(cx, cy, cz, VF_ST_AIR);
        for (int f = 0; f < 6; ++f) set_block_world(cx + DX[f], cy + DY[f], cz + DZ[f], VF_ST_AIR);
    }
    assert(total_face_checks == 24);
    printf("[PASS] test_helm_orientations_and_idle_sleep (4x6=%d checks, opposing keys, release, active_mask==0)\n",
           total_face_checks);
}

/* ============================================================================
 * 4. IMU Sensor: 2000-case LCG Differential Fuzzing + Gimbal Lock + 6 Modes
 * ============================================================================ */
static void test_imu_quat_fuzz_and_6_modes(void) {
    /* (a) 2000-case LCG differential fuzzing for vf_quat_to_euler_yxz */
    uint32_t rng = 0xCAFEBABEu;
    for (int i = 0; i < 2000; ++i) {
        float yaw   = (lcg_unit_f(&rng) * 2.0f - 1.0f) * VF_PI_F;          /* [-pi, +pi] */
        float pitch = (lcg_unit_f(&rng) * 2.0f - 1.0f) * (85.0f * VF_PI_F / 180.0f);
        float roll  = (lcg_unit_f(&rng) * 2.0f - 1.0f) * VF_PI_F;          /* [-pi, +pi] */

        float q1[4], q2[4], y2 = 0.0f, p2 = 0.0f, r2 = 0.0f;
        build_yxz_quat(q1, yaw, pitch, roll);
        vf_quat_to_euler_yxz(q1, &y2, &p2, &r2);
        assert(isfinite(y2) && isfinite(p2) && isfinite(r2));
        build_yxz_quat(q2, y2, p2, r2);
        assert(quat_abs_dot(q1, q2) >= 0.9999f);
        assert(approx_f(p2, pitch, 1e-3f));
    }

    /* (b) Gimbal lock at pitch = +90 deg and -90 deg */
    const float gl_pitches[2] = { VF_PI_F * 0.5f, -VF_PI_F * 0.5f };
    for (int k = 0; k < 2; ++k) {
        for (int j = 0; j < 16; ++j) {
            float yaw  = (float)(j - 8) * 0.35f;
            float roll = (float)(j - 4) * 0.25f;
            float q1[4], q2[4], y2 = 0.0f, p2 = 0.0f, r2 = 0.0f;
            build_yxz_quat(q1, yaw, gl_pitches[k], roll);
            vf_quat_to_euler_yxz(q1, &y2, &p2, &r2);
            assert(isfinite(y2) && isfinite(p2) && isfinite(r2));
            build_yxz_quat(q2, y2, p2, r2);
            assert(quat_abs_dot(q1, q2) >= 0.9995f);
        }
    }

    /* (c) Live 6-mode checkpoints on subspace body_id = 1 */
    reset_rs_clean();
    uint16_t bid = vf_body_alloc();
    assert(bid == 1u);
    g_bodies.flags[bid] = VF_BODY_F_ACTIVE;

    uint16_t imu_blk = find_blk_by_name("imu_sensor");
    uint16_t bus_blk = find_blk_by_name("redstone_bus");
    assert(imu_blk != VF_ST_AIR && bus_blk != VF_ST_AIR);

    /* Place IMU at local (0,0,0) facing +Y (4), probe bus at (0,0,1) */
    set_block_body(bid, 0, 0, 0, VF_CELL_PACK(imu_blk, 4u));
    set_block_body(bid, 0, 0, 1, bus_blk);
    uint16_t inid = vf_rs_find(&g_rs, bid, 0, 0, 0);
    uint16_t pnid = vf_rs_find(&g_rs, bid, 0, 0, 1);
    assert(inid != VF_RS_NONE && pnid != VF_RS_NONE);

    /* Mode 0: ROLL (+45 -> +32, -45 -> -32, +90 -> +64, -90 -> -64, 0 -> 0) */
    g_rs.param[inid] = 0u;
    const float roll_deg[5] = { 0.0f, 45.0f, -45.0f, 90.0f, -90.0f };
    const int8_t roll_exp[5] = { 0, 32, -32, 64, -64 };
    for (int i = 0; i < 5; ++i) {
        build_yxz_quat(g_bodies.quat[bid], 0.0f, 0.0f, roll_deg[i] * (VF_PI_F / 180.0f));
        vf_subspace_step_imu();
        rs_step_world();
        assert((int8_t)g_rs.visual_power[pnid] == roll_exp[i]);
    }

    /* Mode 1: PITCH (+45 -> +32, -45 -> -32) */
    g_rs.param[inid] = 1u;
    build_yxz_quat(g_bodies.quat[bid], 0.0f, 45.0f * (VF_PI_F / 180.0f), 0.0f);
    vf_subspace_step_imu(); rs_step_world();
    assert((int8_t)g_rs.visual_power[pnid] == 32);
    build_yxz_quat(g_bodies.quat[bid], 0.0f, -45.0f * (VF_PI_F / 180.0f), 0.0f);
    vf_subspace_step_imu(); rs_step_world();
    assert((int8_t)g_rs.visual_power[pnid] == -32);

    /* Mode 2: YAW (0 -> 0, +90 -> 64, 180 -> 128, -90 -> 192) */
    g_rs.param[inid] = 2u;
    const float yaw_deg[4] = { 0.0f, 90.0f, 180.0f, -90.0f };
    const uint8_t yaw_exp[4] = { 0u, 64u, 128u, 192u };
    for (int i = 0; i < 4; ++i) {
        build_yxz_quat(g_bodies.quat[bid], yaw_deg[i] * (VF_PI_F / 180.0f), 0.0f, 0.0f);
        vf_subspace_step_imu(); rs_step_world();
        assert(g_rs.visual_power[pnid] == yaw_exp[i]);
    }

    /* Mode 3: ALT (normal, negative clamp 0, high clamp 255, and world body_id=0) */
    g_rs.param[inid] = 3u;
    vf_quat_identity(g_bodies.quat[bid]);
    g_bodies.pos[bid][1] = 64.0f; /* local wy=0 -> center 0.5 -> 64.5 -> floor(65.0) = 65 */
    vf_subspace_step_imu(); rs_step_world();
    assert(g_rs.visual_power[pnid] == 65u);
    g_bodies.pos[bid][1] = -25.0f;
    vf_subspace_step_imu(); rs_step_world();
    assert(g_rs.visual_power[pnid] == 0u);
    g_bodies.pos[bid][1] = 310.0f;
    vf_subspace_step_imu(); rs_step_world();
    assert(g_rs.visual_power[pnid] == 255u);

    /* Static world IMU (body_id = 0) at wy = 120 -> ALT = 120 */
    set_block_world(5, 120, 5, VF_CELL_PACK(imu_blk, 4u));
    uint16_t w_inid = vf_rs_find(&g_rs, 0u, 5, 120, 5);
    assert(w_inid != VF_RS_NONE);
    g_rs.param[w_inid] = 3u;
    vf_subspace_step_imu(); rs_step_world();
    assert(g_rs.visual_power[w_inid] == 120u);
    set_block_world(5, 120, 5, VF_ST_AIR);

    /* Mode 4: SPEED (|v|=5.0 -> 20, |v|=100 -> clamp 255) */
    g_rs.param[inid] = 4u;
    g_bodies.vel[bid][0] = 3.0f; g_bodies.vel[bid][1] = 4.0f; g_bodies.vel[bid][2] = 0.0f;
    vf_subspace_step_imu(); rs_step_world();
    assert(g_rs.visual_power[pnid] == 20u);
    g_bodies.vel[bid][0] = 100.0f; g_bodies.vel[bid][1] = 0.0f; g_bodies.vel[bid][2] = 0.0f;
    vf_subspace_step_imu(); rs_step_world();
    assert(g_rs.visual_power[pnid] == 255u);

    /* Mode 5: GYRO (facing +Y=4): upright +1.0 rad/s -> +32; INVERTED (roll 180 deg) -> -32! */
    g_rs.param[inid] = 5u;
    vf_quat_identity(g_bodies.quat[bid]);
    g_bodies.ang_vel[bid][0] = 0.0f; g_bodies.ang_vel[bid][1] = 1.0f; g_bodies.ang_vel[bid][2] = 0.0f;
    vf_subspace_step_imu(); rs_step_world();
    assert((int8_t)g_rs.visual_power[pnid] == 32);

    /* Roll body 180 deg around Z -> local +Y now points along world -Y -> sign MUST flip! */
    build_yxz_quat(g_bodies.quat[bid], 0.0f, 0.0f, VF_PI_F);
    vf_subspace_step_imu(); rs_step_world();
    assert((int8_t)g_rs.visual_power[pnid] == -32);

    /* Saturation clamp at +-127 */
    g_bodies.ang_vel[bid][1] = -20.0f; /* inverted * -20 = +20 rad/s -> +640 -> clamp +127 */
    vf_subspace_step_imu(); rs_step_world();
    assert((int8_t)g_rs.visual_power[pnid] == 127);

    /* Z-axis sign regression: facing=0 (N, -Z) -> -64 (192u), facing=1 (S, +Z) -> +64 (64u) at ang_vel=(0,0,+2.0) */
    vf_quat_identity(g_bodies.quat[bid]);
    g_bodies.ang_vel[bid][0] = 0.0f; g_bodies.ang_vel[bid][1] = 0.0f; g_bodies.ang_vel[bid][2] = 2.0f;
    g_rs.facing[inid] = 0u; /* N (-Z) */
    vf_subspace_step_imu(); rs_step_world();
    assert(g_rs.visual_power[pnid] == 192u && (int8_t)g_rs.visual_power[pnid] == -64);
    g_rs.facing[inid] = 1u; /* S (+Z) */
    vf_subspace_step_imu(); rs_step_world();
    assert(g_rs.visual_power[pnid] == 64u && (int8_t)g_rs.visual_power[pnid] == 64);

    /* Idle sleep: unchanged state must keep active_mask == 0 */
    for (int t = 0; t < 4; ++t) vf_rs_step(&g_rs);
    assert(is_rs_idle());
    vf_subspace_step_imu();
    assert(is_rs_idle());

    printf("[PASS] test_imu_quat_fuzz_and_6_modes (2000 LCG + 32 gimbal-lock + 6 modes + inverted gyro)\n");
}

/* ============================================================================
 * 5. Closed-Loop Autopilot: IMU (ROLL) -> Babbage Drum -> hinge_360 Motor
 * ============================================================================ */
static void test_closed_loop_autopilot(void) {
    reset_rs_clean();
    uint16_t anchor_id = find_blk_by_name("subspace_anchor");
    uint16_t imu_id    = find_blk_by_name("imu_sensor");
    uint16_t drum_id   = find_blk_by_name("babbage_drum");
    uint16_t hinge_id  = find_blk_by_name("hinge_360");
    assert(anchor_id != VF_ST_AIR && imu_id != VF_ST_AIR &&
           drum_id != VF_ST_AIR && hinge_id != VF_ST_AIR);

    /* Craft on body_id = 1:
     *   (0, 0, -1): imu_sensor (Mode 0 = ROLL) -> feeds Drum North port (0 = -Z)
     *   (0, 0,  0): babbage_drum              -> reads port 0, outputs -R1 on South port (1 = +Z)
     *   (0, 0, +1): hinge_360 (MOTOR mode)    -> driven by Drum South port */
    uint16_t bid = vf_body_alloc();
    assert(bid == 1u);
    g_bodies.flags[bid] = VF_BODY_F_ACTIVE | VF_BODY_F_LOCKED;

    set_block_body(bid, 0, 1,  0, anchor_id);
    set_block_body(bid, 0, 0, -1, VF_CELL_PACK(imu_id, 4u));
    set_block_body(bid, 0, 0,  0, drum_id);
    set_block_body(bid, 0, 0,  1, VF_CELL_PACK(hinge_id, 4u));

    uint16_t inid = vf_rs_find(&g_rs, bid, 0, 0, -1);
    uint16_t dnid = vf_rs_find(&g_rs, bid, 0, 0,  0);
    uint16_t hnid = vf_rs_find(&g_rs, bid, 0, 0,  1);
    assert(inid != VF_RS_NONE && dnid != VF_RS_NONE && hnid != VF_RS_NONE);
    g_rs.param[inid] = 0u; /* ROLL mode */

    /* Locate hinge child body and switch to VF_HINGE_MODE_MOTOR */
    uint16_t cbid = 0u;
    for (uint16_t i = 1u; i < VF_BODY_MAX; ++i) {
        if (g_bodies.used[i] && (g_bodies.flags[i] & VF_BODY_F_CHILD) && g_bodies.rs_node_id[i] == hnid) {
            cbid = i; break;
        }
    }
    assert(cbid > 0u);
    assert(vf_body_toggle_hinge_mode(hnid) == VF_HINGE_MODE_MOTOR);

    /* Program Babbage Drum: R0 = 0; loop: R1 = IN(port 0); R2 = R0 - R1; OUT(port 1, R2); JMP loop */
    uint8_t d   = g_rs.drum_id[dnid];
    uint8_t cid = g_bb_drums.card_id[d];
    assert(d < VF_BB_MAX_DRUMS && cid > 0u);
    g_bb_cards.code[cid][0] = vf_bb_enc_ldi(0u, 0u);
    g_bb_cards.code[cid][1] = vf_bb_enc_in(1u, 0u);
    g_bb_cards.code[cid][2] = vf_bb_enc_alu(VF_BB_OP_SUB, 2u, 0u, 0u, 1u);
    g_bb_cards.code[cid][3] = vf_bb_enc_out(1u, 2u, 0u, 0u);
    g_bb_cards.code[cid][4] = vf_bb_enc_jmp(1u);
    vf_bb_drum_reset(&g_bb_drums, d);

    const float DT = 1.0f / 64.0f;

    /* Case A: Roll = +45 deg (+32) -> Drum outputs -32 -> hinge rotates CCW (angle decreases from pi) */
    g_bodies.joint_angle[cbid] = VF_PI_F;
    build_yxz_quat(g_bodies.quat[bid], 0.0f, 0.0f, 45.0f * (VF_PI_F / 180.0f));
    for (int t = 0; t < 20; ++t) {
        vf_subspace_step_imu();
        rs_step_world();
        vf_body_step_all(DT);
    }
    assert((int8_t)g_rs.visual_power[inid] == 32);
    assert((int8_t)g_rs.visual_power[hnid] == -32);
    assert(g_bodies.joint_angle[cbid] < VF_PI_F - 0.1f);

    /* Case B: Roll = -45 deg (-32) -> Drum outputs +32 -> hinge rotates CW (angle increases from pi) */
    g_bodies.joint_angle[cbid] = VF_PI_F;
    build_yxz_quat(g_bodies.quat[bid], 0.0f, 0.0f, -45.0f * (VF_PI_F / 180.0f));
    for (int t = 0; t < 20; ++t) {
        vf_subspace_step_imu();
        rs_step_world();
        vf_body_step_all(DT);
    }
    assert((int8_t)g_rs.visual_power[inid] == -32);
    assert((int8_t)g_rs.visual_power[hnid] == 32);
    assert(g_bodies.joint_angle[cbid] > VF_PI_F + 0.1f);

    /* Case C: Roll = 0 deg (0) -> Drum outputs 0 -> hinge stops completely */
    build_yxz_quat(g_bodies.quat[bid], 0.0f, 0.0f, 0.0f);
    for (int t = 0; t < 4; ++t) { vf_subspace_step_imu(); rs_step_world(); }
    assert((int8_t)g_rs.visual_power[hnid] == 0);
    float locked_angle = g_bodies.joint_angle[cbid];
    for (int t = 0; t < 16; ++t) {
        vf_subspace_step_imu();
        rs_step_world();
        vf_body_step_all(DT);
    }
    assert(approx_f(g_bodies.joint_angle[cbid], locked_angle, 1e-6f));

    printf("[PASS] test_closed_loop_autopilot (IMU->Drum->Hinge Motor at +45/-45/0 deg)\n");
}

/* ============================================================================
 * 6. AVX1 vs Scalar Bit-Exact Procedural Texture Parity (HELM & IMU)
 * ============================================================================ */
static void test_avx1_scalar_texture_parity(void) {
    const uint32_t layers[2] = { VF_RS8B_TEX_HELM, VF_RS8B_TEX_IMU };
    uint8_t buf_simd[16u * 16u * 4u];
    uint8_t buf_scal[16u * 16u * 4u];

    for (int i = 0; i < 2; ++i) {
        memset(buf_simd, 0xAA, sizeof(buf_simd));
        memset(buf_scal, 0x55, sizeof(buf_scal));
        vf_bb_gen_tex16(layers[i], buf_simd);
        vf_bb_gen_tex16_scalar(layers[i], buf_scal);
        assert(memcmp(buf_simd, buf_scal, sizeof(buf_simd)) == 0);

        /* Verify non-trivial procedural pattern (multiple distinct pixel colors, opaque alpha) */
        int distinct = 0;
        for (size_t p = 0; p < 256u; ++p) {
            assert(buf_simd[p * 4u + 3u] == 255u);
            if (p > 0u && memcmp(&buf_simd[p * 4u], &buf_simd[0], 4u) != 0) distinct++;
        }
        assert(distinct > 64);
    }
    printf("[PASS] test_avx1_scalar_texture_parity (HELM=%u, IMU=%u bit-exact)\n",
           VF_RS8B_TEX_HELM, VF_RS8B_TEX_IMU);
}

/* ============================================================================
 * 7. L5 Headless Command `helm` + Save/Load Round-Trip
 * ============================================================================ */
static void test_cmd_helm_and_save_load(void) {
    const char *save_path = "/tmp/vf_rs_helm_imu_test_save.vfs";
    const char *vf_path   = "/tmp/vf_rs_helm_imu_cmd.vf";
    unlink(save_path);
    unlink(vf_path);

    vf_stone_init(1u, 2u, 3u, save_path);
    reset_rs_clean();

    uint16_t helm_blk = find_blk_by_name("helm");
    uint16_t imu_blk  = find_blk_by_name("imu_sensor");
    uint16_t bus_blk  = find_blk_by_name("redstone_bus");
    assert(helm_blk != VF_ST_AIR && imu_blk != VF_ST_AIR && bus_blk != VF_ST_AIR);

    /* Place helm (facing 0=N) at (40, 10, 40) + probe at Front (40, 10, 39) */
    set_block_world(40, 10, 40, VF_CELL_PACK(helm_blk, 0u));
    set_block_world(40, 10, 39, bus_blk);
    /* Place imu_sensor at (42, 10, 40) with mode 4 (SPEED) */
    set_block_world(42, 10, 40, VF_CELL_PACK(imu_blk, 2u));
    uint16_t inid = vf_rs_find(&g_rs, 0u, 42, 10, 40);
    assert(inid != VF_RS_NONE);
    g_rs.param[inid] = 4u;

    /* Run headless command script: helm 40 10 40 1 0 0 0 0 0 0 0 (W=1) */
    FILE *f = fopen(vf_path, "w");
    assert(f != NULL);
    fprintf(f,
        "helm 40 10 40 1 0 0 0 0 0 0 0\n"
        "tick 3\n"
        "assert_sig 40 10 39 127\n"
    );
    fclose(f);
    vf_cmd_reset_stats();
    assert(vf_cmd_exec_file(vf_path) == 0);
    assert(vf_cmd_drain_tick() > 0u);
    assert(vf_cmd_get_fail_count() == 0u);
    assert(vf_cmd_get_pass_count() == 1u);
    unlink(vf_path);

    /* Save world, clear state, reload, verify helm slot & imu mode restored */
    vf_stone_save();
    vf_stone_init(1u, 2u, 3u, save_path);
    unlink(save_path);

    uint16_t hnid2 = vf_rs_find(&g_rs, 0u, 40, 10, 40);
    uint16_t inid2 = vf_rs_find(&g_rs, 0u, 42, 10, 40);
    assert(hnid2 != VF_RS_NONE && inid2 != VF_RS_NONE);
    assert(g_rs.port_slot[hnid2] >= VF_RS_HELM_SLOT_BASE && g_rs.port_slot[hnid2] < VF_RS_MAX_PORT_SLOTS);
    assert(g_rs.helm_slot_mask != 0ULL);
    assert(g_rs.param[inid2] == 4u);

    /* Verify restored helm works immediately after reload */
    vf_rs_helm_set_inputs(&g_rs, hnid2, 0, 1, 0, 0, 0, 0, 0, 0); /* S = -127 */
    for (int t = 0; t < 3; ++t) rs_step_world();
    uint16_t pnid2 = vf_rs_find(&g_rs, 0u, 40, 10, 39);
    assert(pnid2 != VF_RS_NONE && g_rs.visual_power[pnid2] == (uint8_t)(int8_t)-127);

    printf("[PASS] test_cmd_helm_and_save_load\n");
}

int main(void) {
    vf_stone_init(1u, 2u, 3u, NULL);

    test_8bit_bridge_and_16block_wire();
    test_multiport_bank_64_drums_64_helms();
    test_helm_orientations_and_idle_sleep();
    test_imu_quat_fuzz_and_6_modes();
    test_closed_loop_autopilot();
    test_avx1_scalar_texture_parity();
    test_cmd_helm_and_save_load();

    vf_cmd_shutdown();
    printf("=== ALL rs_helm_imu_test CHECKS PASSED ===\n");
    return 0;
}
