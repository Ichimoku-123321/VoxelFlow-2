#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include "vf_redstone.h"
#include "vf_tool.h"

static vf_rs_world_t g_rs_test;

static void test_rs_attenuation_two_drivers(void) {
    vf_rs_init(&g_rs_test);
    vf_rs_set_node(&g_rs_test, 0u, 0, 10, 0, VF_RS_KIND_BLOCK, 0u, 15u);
    for (int32_t x = 1; x <= 16; ++x) {
        vf_rs_set_node(&g_rs_test, 0u, x, 10, 0, VF_RS_KIND_WIRE, 0u, 0u);
    }
    vf_rs_step(&g_rs_test);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 1, 10, 0) == 15u);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 5, 10, 0) == 11u);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 15, 10, 0) == 1u);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 16, 10, 0) == 0u);

    uint16_t lev = vf_rs_set_node(&g_rs_test, 0u, 17, 10, 0, VF_RS_KIND_LEVER, 0u, 15u);
    g_rs_test.ext_input[lev] = 15u;
    g_rs_test.net_val[lev]   = 15u;
    vf_rs_step(&g_rs_test);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 16, 10, 0) == 15u);

    g_rs_test.param[lev]     = 0u;
    g_rs_test.ext_input[lev] = 0u;
    g_rs_test.net_val[lev]   = 0u;
    vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[lev]);
    vf_rs_step(&g_rs_test);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 16, 10, 0) == 0u);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 1, 10, 0) == 15u);
    printf("[PASS] test_rs_attenuation_two_drivers\n");
}

static void test_rs_repeater_torch_cmp_bridge(void) {
    /* Repeater delay + sleep mask == 0 */
    vf_rs_init(&g_rs_test);
    uint16_t lev = vf_rs_set_node(&g_rs_test, 0u, 0, 10, 0, VF_RS_KIND_LEVER, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 1, 10, 0, VF_RS_KIND_REPEATER, 2u, 2u);
    vf_rs_set_node(&g_rs_test, 0u, 2, 10, 0, VF_RS_KIND_WIRE, 0u, 0u);
    vf_rs_step(&g_rs_test);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 2, 10, 0) == 0u);

    g_rs_test.param[lev] = 15u; g_rs_test.ext_input[lev] = 15u; g_rs_test.net_val[lev] = 15u;
    vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[lev]);
    int on_tick = -1;
    for (int t = 1; t <= 12; ++t) {
        vf_rs_step(&g_rs_test);
        if (vf_rs_get_visual_power(&g_rs_test, 0u, 2, 10, 0) > 0u && on_tick < 0) on_tick = t;
    }
    assert(on_tick >= 2 && on_tick <= 8);
    for (int t = 0; t < 8; ++t) vf_rs_step(&g_rs_test);
    uint64_t active = g_rs_test.active_mask[0] | g_rs_test.active_mask[1] |
                      g_rs_test.active_mask[2] | g_rs_test.active_mask[3];
    assert(active == 0ULL);

    /* Torch NOT gate */
    vf_rs_init(&g_rs_test);
    lev = vf_rs_set_node(&g_rs_test, 0u, 0, 10, 0, VF_RS_KIND_LEVER, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 1, 10, 0, VF_RS_KIND_TORCH, 2u, 15u);
    vf_rs_set_node(&g_rs_test, 0u, 2, 10, 0, VF_RS_KIND_WIRE, 0u, 0u);
    for (int t = 0; t < 4; ++t) vf_rs_step(&g_rs_test);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 2, 10, 0) == 15u);
    g_rs_test.param[lev] = 15u; g_rs_test.ext_input[lev] = 15u; g_rs_test.net_val[lev] = 15u;
    vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[lev]);
    for (int t = 0; t < 5; ++t) vf_rs_step(&g_rs_test);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 2, 10, 0) == 0u);

    /* Comparator SUB mode */
    vf_rs_init(&g_rs_test);
    uint16_t cmp = vf_rs_set_node(&g_rs_test, 0u, 1, 10, 0, VF_RS_KIND_COMPARATOR, 2u, 1u);
    g_rs_test.ext_input[cmp] = 10u;
    uint16_t side_src = vf_rs_set_node(&g_rs_test, 0u, 1, 10, 1, VF_RS_KIND_LEVER, 0u, 4u);
    g_rs_test.ext_input[side_src] = 4u; g_rs_test.net_val[side_src] = 4u;
    for (int t = 0; t < 4; ++t) vf_rs_step(&g_rs_test);
    assert(g_rs_test.net_val[cmp] == 6u);

    /* 8D Airship docking bridge (body_id=0 -> body_id=1) */
    vf_rs_init(&g_rs_test);
    uint16_t src_n = vf_rs_set_node(&g_rs_test, 0u, 0, 10, 0, VF_RS_KIND_BLOCK, 0u, 15u);
    uint16_t dst_n = vf_rs_set_node(&g_rs_test, 1u, 0, 10, 0, VF_RS_KIND_WIRE, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 1u, 1, 10, 0, VF_RS_KIND_LAMP, 0u, 0u);
    vf_rs_step(&g_rs_test);
    assert(vf_rs_get_visual_power(&g_rs_test, 1u, 1, 10, 0) == 0u);
    g_rs_test.bridges[0] = (vf_rs_bridge_t){ src_n, dst_n, 1u, 0u, 0u };
    g_rs_test.bridge_count = 1u;
    g_rs_test.dirty_graph = 1u;
    vf_rs_step(&g_rs_test);
    vf_rs_step(&g_rs_test);
    assert(vf_rs_get_visual_power(&g_rs_test, 1u, 1, 10, 0) == 15u);
    printf("[PASS] test_rs_repeater_torch_cmp_bridge\n");
}

static void test_alloy_tools_diamond_pickaxe(void) {
    vf_tool_stats_t st;
    uint16_t ores[VF_TOOL_ORE_COUNT];

    /* Bare wood */
    memset(ores, 0, sizeof(ores));
    vf_tool_compute_stats(ores, &st);
    assert(st.max_durability == 64u);
    assert(st.indigo_val == 1u);

    /* Full diamond pickaxe (256 diamond) */
    memset(ores, 0, sizeof(ores));
    ores[VF_TORE_DIAMOND] = 256u;
    vf_tool_compute_stats(ores, &st);
    assert(st.max_durability == 320u);
    assert(st.speed_mult >= 9.9f);

    /* Synthesize 16x16 texture for diamond pickaxe */
    static vf_tool_tmpl_bank_t bank;
    memset(&bank, 0, sizeof(bank));
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            uint8_t *pi = &bank.ore_rgba[0][VF_TORE_IRON][(y * 16 + x) * 4];
            uint8_t *pd = &bank.ore_rgba[0][VF_TORE_DIAMOND][(y * 16 + x) * 4];
            if (x == y && x > 4) {
                pi[0] = 120u; pi[1] = 85u; pi[2] = 45u; pi[3] = 255u;
                memcpy(pd, pi, 4u);
            } else if (y < 4 && x > 4 && x < 14) {
                pi[0] = 200u; pi[1] = 200u; pi[2] = 200u; pi[3] = 255u;
                pd[0] = 40u;  pd[1] = 220u; pd[2] = 240u; pd[3] = 255u;
            }
        }
    }
    bank.has_ore[0][VF_TORE_IRON] = 1u;
    bank.has_ore[0][VF_TORE_DIAMOND] = 1u;
    vf_tool_rebuild_head_mask(&bank, 0u);
    uint8_t out_rgba[16u * 16u * 4u];
    vf_tool_synth_tex16(&bank, 0u, ores, out_rgba);
    /* Verify cyan diamond pixels present */
    int cyan_cnt = 0;
    for (int i = 0; i < 256; ++i) {
        if (out_rgba[i * 4 + 3] > 128u && out_rgba[i * 4 + 2] > out_rgba[i * 4 + 0]) cyan_cnt++;
    }
    assert(cyan_cnt > 0);
    printf("[PASS] test_alloy_tools_diamond_pickaxe (dur=%u, cyan_px=%d)\n",
           st.max_durability, cyan_cnt);
}


static void test_8b_bus_mux_alu_reg(void) {
    /* 1. 6-sided byte bus (0..255, dist=0 over 20 blocks) + saturation into dust (15) + conn_mask isolation */
    vf_rs_init(&g_rs_test);
    uint16_t src = vf_rs_set_node(&g_rs_test, 0u, 0, 10, 0, VF_RS_KIND_DRUM, 0u, 0u);
    g_rs_test.net_val[src] = 200u;
    for (int32_t x = 1; x <= 20; ++x) {
        vf_rs_set_node(&g_rs_test, 0u, x, 10, 0, VF_RS_KIND_BUS, 0u, 0u);
    }
    vf_rs_set_node(&g_rs_test, 0u, 21, 10, 0, VF_RS_KIND_WIRE, 0u, 0u);
    /* Isolated parallel bus at z=1 with conn_mask blocking North(-Z = bit 0) */
    uint16_t par = vf_rs_set_node(&g_rs_test, 0u, 10, 10, 1, VF_RS_KIND_BUS, 0u, 0u);
    g_rs_test.conn_mask[par] = (uint8_t)(0x3Fu & ~(1u << 0u));
    vf_rs_step(&g_rs_test);

    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 20, 10, 0) == 200u); /* zero attenuation! */
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 21, 10, 0) == 15u);  /* saturated in dust! */
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 10, 10, 1) == 0u);   /* isolated parallel bus! */

    /* 2. 0-tick MUX (facing N=0 -> back=S(z+1)=A, left=W(x-1)=B, right=E(x+1)=SEL) */
    vf_rs_init(&g_rs_test);
    uint16_t mux = vf_rs_set_node(&g_rs_test, 0u, 5, 10, 5, VF_RS_KIND_MUX, 0u, 0u);
    uint16_t sa  = vf_rs_set_node(&g_rs_test, 0u, 5, 10, 6, VF_RS_KIND_DRUM, 0u, 0u);
    uint16_t sb  = vf_rs_set_node(&g_rs_test, 0u, 4, 10, 5, VF_RS_KIND_DRUM, 0u, 0u);
    uint16_t sel = vf_rs_set_node(&g_rs_test, 0u, 6, 10, 5, VF_RS_KIND_LEVER, 0u, 0u);
    g_rs_test.net_val[sa] = 42u; g_rs_test.net_val[sb] = 199u; g_rs_test.net_val[sel] = 0u;
    vf_rs_step(&g_rs_test);
    assert(g_rs_test.net_val[mux] == 42u);
    g_rs_test.net_val[sel] = 15u;
    vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[mux]);
    vf_rs_step(&g_rs_test);
    assert(g_rs_test.net_val[mux] == 199u);

    /* 3. ALU all 8 modes (mod 256 + 3-bit CMP) */
    assert(vf_alu_eval(VF_ALU_ADD, 200u, 100u) == 44u);
    assert(vf_alu_eval(VF_ALU_SUB, 10u, 20u) == 246u);
    assert(vf_alu_eval(VF_ALU_AND, 0xF0u, 0x3Cu) == 0x30u);
    assert(vf_alu_eval(VF_ALU_OR,  0xA0u, 0x05u) == 0xA5u);
    assert(vf_alu_eval(VF_ALU_XOR, 0xFFu, 0x0Fu) == 0xF0u);
    assert(vf_alu_eval(VF_ALU_SHL, 3u, 2u) == 12u);
    assert(vf_alu_eval(VF_ALU_SHR, 128u, 3u) == 16u);
    assert(vf_alu_eval(VF_ALU_CMP, 50u, 50u) == 1u);
    assert(vf_alu_eval(VF_ALU_CMP, 80u, 50u) == 2u);
    assert(vf_alu_eval(VF_ALU_CMP, 20u, 50u) == 4u);

    /* 4. Edge-triggered REG (latches only on CLK 0->1, not transparent while CLK stays 1) */
    vf_rs_init(&g_rs_test);
    uint16_t reg = vf_rs_set_node(&g_rs_test, 0u, 5, 10, 5, VF_RS_KIND_REG, 0u, 0u);
    uint16_t din = vf_rs_set_node(&g_rs_test, 0u, 5, 10, 6, VF_RS_KIND_DRUM, 0u, 0u);
    uint16_t clk = vf_rs_set_node(&g_rs_test, 0u, 4, 10, 5, VF_RS_KIND_LEVER, 0u, 0u);
    g_rs_test.net_val[din] = 77u; g_rs_test.net_val[clk] = 0u;
    vf_rs_step(&g_rs_test);
    assert(g_rs_test.net_val[reg] == 0u);
    /* Rising edge CLK 0 -> 15 */
    g_rs_test.net_val[clk] = 15u;
    vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[reg]);
    vf_rs_step(&g_rs_test);
    vf_rs_step(&g_rs_test);
    assert(g_rs_test.net_val[reg] == 77u);
    /* Change D while CLK stays HIGH -> output MUST remain latched at 77! */
    g_rs_test.net_val[din] = 123u;
    vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[reg]);
    vf_rs_step(&g_rs_test);
    vf_rs_step(&g_rs_test);
    assert(g_rs_test.net_val[reg] == 77u);
    printf("[PASS] test_8b_bus_mux_alu_reg\n");
}

static void test_8b_babbage_drum_isa_wfe(void) {
    static vf_punchcard_pool_t cp;
    static vf_drum_pool_t      dp;
    vf_bb_pools_init(&cp, &dp);

    /* WFE reactive test: LDI R1, 200 -> WFE(N) -> IN R0, N -> ADD R0, R0, #1 -> OUT S, R0 -> JMP 1 */
    uint8_t cid = vf_bb_card_alloc(&cp, "WFE_TEST");
    uint8_t d   = vf_bb_drum_alloc(&dp, 0u);
    assert(cid > 0u && d < VF_BB_MAX_DRUMS);
    dp.card_id[d] = cid;
    cp.code[cid][0] = vf_bb_enc_ldi(1, 200);
    cp.code[cid][1] = vf_bb_enc_wfe(1u << 0u);
    cp.code[cid][2] = vf_bb_enc_in(0, 0);
    cp.code[cid][3] = vf_bb_enc_alu(VF_BB_OP_ADD, 0, 0, 1, 1);
    cp.code[cid][4] = vf_bb_enc_out(1, 0, 0, 0);
    cp.code[cid][5] = vf_bb_enc_jmp(1);

    /* Tick 1: executes LDI R1,200 + enters WFE(N) */
    vf_bb_drum_step_tick(&cp, &dp, d, 0u);
    assert(dp.regs[d][1] == 200u);
    assert(dp.wfe_mask[d] == 1u);
    uint32_t steps_before = dp.total_steps[d];

    /* 50 idle ticks with no port change -> 0 instructions executed (0% CPU!) */
    for (int t = 0; t < 50; ++t) vf_bb_drum_step_tick(&cp, &dp, d, 0u);
    assert(dp.total_steps[d] == steps_before);

    /* Port N changes to 99 -> wakes up, computes 99 + 1 = 100, latches OUT S = 100, sleeps again! */
    dp.in_port[d][0] = 99u;
    int ch = vf_bb_drum_step_tick(&cp, &dp, d, 1u << 0u);
    assert(ch == 1 && dp.out_port[d][1] == 100u && dp.wfe_mask[d] == 1u);

    /* Per-drum budget test: infinite JMP 0 executes exactly VF_BB_OPS_PER_TICK (16) ops/tick */
    uint8_t cid2 = vf_bb_card_alloc(&cp, "INF_LOOP");
    cp.code[cid2][0] = vf_bb_enc_jmp(0);
    dp.card_id[d] = cid2;
    vf_bb_drum_reset(&dp, d);
    vf_bb_drum_step_tick(&cp, &dp, d, 0u);
    assert(dp.total_steps[d] == VF_BB_OPS_PER_TICK);

    /* Per-port Drum output isolation in vf_rs_world_t: OUT S=100 drives South bus ONLY, not North bus */
    vf_rs_init(&g_rs_test);
    uint16_t dnid = vf_rs_set_node(&g_rs_test, 0u, 20, 10, 20, VF_RS_KIND_DRUM, 0u, 0u);
    g_rs_test.drum_id[dnid] = d;
    g_rs_test.drum_port_out[d][1] = 100u; /* S (+Z) */
    g_rs_test.drum_port_out[d][0] = 0u;   /* N (-Z) */
    uint16_t bus_s = vf_rs_set_node(&g_rs_test, 0u, 20, 10, 21, VF_RS_KIND_BUS, 0u, 0u);
    uint16_t bus_n = vf_rs_set_node(&g_rs_test, 0u, 20, 10, 19, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_step(&g_rs_test);
    assert(g_rs_test.visual_power[bus_s] == 100u);
    assert(g_rs_test.visual_power[bus_n] == 0u);

    /* Procedural 16x16 texture generation check */
    uint8_t rgba[1024];
    vf_bb_gen_tex16(VF_RS8B_TEX_ALU_BASE, rgba);
    assert(rgba[(5 * 16 + 7) * 4 + 3] == 255u);
    printf("[PASS] test_8b_babbage_drum_isa_wfe (LDI200, WFE 0%% CPU, 16 ops/tick budget)\n");
}

int main(void) {
    printf("=== VoxelFlow 8A Redstone + 9/20 Alloy Tools C11 DOD Tests ===\n");
    test_rs_attenuation_two_drivers();
    test_rs_repeater_torch_cmp_bridge();
    test_alloy_tools_diamond_pickaxe();
    test_8b_bus_mux_alu_reg();
    test_8b_babbage_drum_isa_wfe();
    printf("=== ALL REDSTONE & TOOL TESTS PASSED ===\n");
    return 0;
}
