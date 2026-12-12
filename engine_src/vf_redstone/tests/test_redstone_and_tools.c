#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include "vf_redstone.h"
#include "vf_tool.h"

static vf_rs_world_t g_rs_test;

static int px_is_rgb(const uint8_t rgba[1024], int x, int y, uint8_t r, uint8_t g, uint8_t b) {
    int idx = (y * 16 + x) * 4;
    return rgba[idx + 0] == r && rgba[idx + 1] == g && rgba[idx + 2] == b && rgba[idx + 3] == 255u;
}

static void test_rs_attenuation_two_drivers(void) {
    /* New rule: dust carries full 8-bit 0..255 for 16 blocks (dist 0..15) with ZERO logical attenuation,
     * drops sharply to 0 on the 17th block, and records wire_dist[] (0..15) for visual fade. */
    vf_rs_init(&g_rs_test);
    uint16_t src = vf_rs_set_node(&g_rs_test, 0u, 0, 10, 0, VF_RS_KIND_DRUM, 0u, 0u);
    g_rs_test.net_val[src] = 222u;
    for (int32_t x = 1; x <= 17; ++x) {
        vf_rs_set_node(&g_rs_test, 0u, x, 10, 0, VF_RS_KIND_WIRE, 0u, 0u);
    }
    vf_rs_step(&g_rs_test);
    for (int32_t x = 1; x <= 16; ++x) {
        assert(vf_rs_get_visual_power(&g_rs_test, 0u, x, 10, 0) == 222u);
        uint16_t wid = vf_rs_find(&g_rs_test, 0u, x, 10, 0);
        assert(wid != VF_RS_NONE && g_rs_test.wire_dist[wid] == (uint8_t)(x - 1));
    }
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 17, 10, 0) == 0u);

    uint16_t lev = vf_rs_set_node(&g_rs_test, 0u, 18, 10, 0, VF_RS_KIND_LEVER, 0u, 15u);
    g_rs_test.ext_input[lev] = 15u;
    g_rs_test.net_val[lev]   = 15u;
    vf_rs_step(&g_rs_test);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 17, 10, 0) == 15u);

    g_rs_test.param[lev]     = 0u;
    g_rs_test.ext_input[lev] = 0u;
    g_rs_test.net_val[lev]   = 0u;
    vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[lev]);
    vf_rs_step(&g_rs_test);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 17, 10, 0) == 0u);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 16, 10, 0) == 222u);
    printf("[PASS] test_rs_attenuation_two_drivers (16-block full byte, 17th=0, wire_dist=0..15)\n");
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
    vf_rs_set_node(&g_rs_test, 1u, 1, 10, 0, VF_RS_KIND_BUS, 0u, 0u);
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

static void test_rs_dust_clamp_and_repeater_lock(void) {
    /* 1. DRUM(200) -> BUS -> WIRE -> WIRE -> BUS -> ALU: full 8-bit 200 preserved across dust (<=16 blocks)! */
    vf_rs_init(&g_rs_test);
    uint16_t src = vf_rs_set_node(&g_rs_test, 0u, 0, 10, 0, VF_RS_KIND_DRUM, 0u, 0u);
    g_rs_test.net_val[src] = 200u;
    vf_rs_set_node(&g_rs_test, 0u, 1, 10, 0, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 2, 10, 0, VF_RS_KIND_WIRE, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 3, 10, 0, VF_RS_KIND_WIRE, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 4, 10, 0, VF_RS_KIND_BUS, 0u, 0u);
    uint16_t alu = vf_rs_set_node(&g_rs_test, 0u, 5, 10, 0, VF_RS_KIND_ALU, 2u, VF_ALU_ADD);
    vf_rs_step(&g_rs_test);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 1, 10, 0) == 200u);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 2, 10, 0) == 200u);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 3, 10, 0) == 200u);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 4, 10, 0) == 200u);
    assert(g_rs_test.net_val[alu] == 200u);

    /* 2. Repeater side-lock + diode directionality */
    vf_rs_init(&g_rs_test);
    uint16_t rep      = vf_rs_set_node(&g_rs_test, 0u, 10, 10, 10, VF_RS_KIND_REPEATER, 2u, 1u);
    uint16_t rear_lev = vf_rs_set_node(&g_rs_test, 0u, 9,  10, 10, VF_RS_KIND_LEVER, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 10, 10, 9, VF_RS_KIND_REPEATER, 1u, 1u); /* faces S into rep N side */
    uint16_t lock_lev = vf_rs_set_node(&g_rs_test, 0u, 10, 10, 8, VF_RS_KIND_LEVER, 0u, 0u);
    uint16_t side_lev = vf_rs_set_node(&g_rs_test, 0u, 10, 10, 11, VF_RS_KIND_LEVER, 0u, 0u);

    /* Engage side-lock first */
    g_rs_test.net_val[lock_lev] = 15u;
    vf_rs_step(&g_rs_test);
    for (int t = 0; t < 4; ++t) vf_rs_step(&g_rs_test);

    /* Power rear while locked -> output MUST remain 0 */
    g_rs_test.net_val[rear_lev] = 15u;
    vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[rep]);
    for (int t = 0; t < 6; ++t) vf_rs_step(&g_rs_test);
    assert(g_rs_test.net_val[rep] == 0u);

    /* Release side-lock -> output turns ON (15) */
    g_rs_test.net_val[lock_lev] = 0u;
    vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[rep]);
    for (int t = 0; t < 8; ++t) vf_rs_step(&g_rs_test);
    assert(g_rs_test.net_val[rep] == 15u);

    /* Drop rear, raise side lever -> diode must ignore side lever and turn OFF */
    g_rs_test.net_val[rear_lev] = 0u;
    g_rs_test.net_val[side_lev] = 15u;
    vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[rep]);
    for (int t = 0; t < 6; ++t) vf_rs_step(&g_rs_test);
    assert(g_rs_test.net_val[rep] == 0u);
    printf("[PASS] test_rs_dust_clamp_and_repeater_lock\n");
}

static void test_rs_kahn_0tick_and_cycle_break(void) {
    /* 1. Reverse-allocated 3-stage combinational chain: id(MUX) < id(ALU2) < id(ALU1)
     *    Must resolve ((10 + 20) << 2) = 120 in ONE single tick via Kahn topo-sort! */
    vf_rs_init(&g_rs_test);
    uint16_t mux  = vf_rs_set_node(&g_rs_test, 0u, 3, 10, 5, VF_RS_KIND_MUX, 2u, 0u);
    uint16_t alu2 = vf_rs_set_node(&g_rs_test, 0u, 2, 10, 5, VF_RS_KIND_ALU, 2u, VF_ALU_SHL);
    uint16_t alu1 = vf_rs_set_node(&g_rs_test, 0u, 1, 10, 5, VF_RS_KIND_ALU, 2u, VF_ALU_ADD);
    assert(mux < alu2 && alu2 < alu1);

    uint16_t in_a = vf_rs_set_node(&g_rs_test, 0u, 0, 10, 5, VF_RS_KIND_DRUM, 0u, 0u);
    uint16_t in_b = vf_rs_set_node(&g_rs_test, 0u, 1, 10, 4, VF_RS_KIND_DRUM, 0u, 0u);
    uint16_t in_c = vf_rs_set_node(&g_rs_test, 0u, 2, 10, 4, VF_RS_KIND_DRUM, 0u, 0u);
    uint16_t alt  = vf_rs_set_node(&g_rs_test, 0u, 3, 10, 4, VF_RS_KIND_DRUM, 0u, 0u);
    uint16_t sel  = vf_rs_set_node(&g_rs_test, 0u, 3, 10, 6, VF_RS_KIND_LEVER, 0u, 0u);
    g_rs_test.net_val[in_a] = 10u;
    g_rs_test.net_val[in_b] = 20u;
    g_rs_test.net_val[in_c] = 2u;
    g_rs_test.net_val[alt]  = 99u;
    g_rs_test.net_val[sel]  = 0u;

    vf_rs_step(&g_rs_test);
    assert(g_rs_test.net_val[alu1] == 30u);
    assert(g_rs_test.net_val[alu2] == 120u);
    assert(g_rs_test.net_val[mux]  == 120u);

    /* Change in_a to 50 -> ((50 + 20) << 2) & 0xFF = 24 in ONE tick */
    g_rs_test.net_val[in_a] = 50u;
    vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[alu1]);
    vf_rs_step(&g_rs_test);
    assert(g_rs_test.net_val[mux] == 24u);

    /* 2. Combinational 2-ALU ring -> Kahn marks CYCLE_BREAK -> burns out -> revives after 32 ticks */
    vf_rs_init(&g_rs_test);
    uint16_t c_alu1 = vf_rs_set_node(&g_rs_test, 0u, 10, 10, 10, VF_RS_KIND_ALU, 2u, VF_ALU_ADD);
    uint16_t c_one  = vf_rs_set_node(&g_rs_test, 0u, 10, 10, 9,  VF_RS_KIND_DRUM, 0u, 0u);
    g_rs_test.net_val[c_one] = 1u;
    vf_rs_set_node(&g_rs_test, 0u, 11, 10, 10, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 12, 10, 10, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 12, 10, 11, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 12, 10, 12, VF_RS_KIND_BUS, 0u, 0u);
    uint16_t c_alu2 = vf_rs_set_node(&g_rs_test, 0u, 11, 10, 12, VF_RS_KIND_ALU, 3u, VF_ALU_ADD);
    vf_rs_set_node(&g_rs_test, 0u, 10, 10, 12, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 9,  10, 12, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 9,  10, 11, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 9,  10, 10, VF_RS_KIND_BUS, 0u, 0u);

    vf_rs_compile_dirty(&g_rs_test);
    int cb_cnt = 0;
    for (uint32_t oi = 0u; oi < g_rs_test.op_count; ++oi) {
        if (g_rs_test.ops[oi].flags & VF_RS_OP_FLAG_CYCLE_BREAK) cb_cnt++;
    }
    assert(cb_cnt == 2);

    int saw_burnout = 0;
    int saw_revive  = 0;
    for (int t = 0; t < 80; ++t) {
        vf_rs_step(&g_rs_test);
        if (g_rs_test.burnout_cd[c_alu1] > 0u) saw_burnout = 1;
        else if (saw_burnout && g_rs_test.net_val[c_alu1] > 0u) saw_revive = 1;
    }
    assert(saw_burnout && saw_revive);
    (void)c_alu2;
    printf("[PASS] test_rs_kahn_0tick_and_cycle_break\n");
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
    uint16_t par = vf_rs_set_node(&g_rs_test, 0u, 10, 10, 1, VF_RS_KIND_BUS, 0u, 0u);
    g_rs_test.conn_mask[par] = (uint8_t)(0x3Fu & ~(1u << 0u));
    vf_rs_step(&g_rs_test);

    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 20, 10, 0) == 200u);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 21, 10, 0) == 200u);
    assert(vf_rs_get_visual_power(&g_rs_test, 0u, 10, 10, 1) == 0u);
    /* Isolated parallel bus MUST be in a separate island */
    assert(g_rs_test.island_id[par] != g_rs_test.island_id[src]);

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
    g_rs_test.net_val[clk] = 15u;
    vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[reg]);
    vf_rs_step(&g_rs_test);
    vf_rs_step(&g_rs_test);
    assert(g_rs_test.net_val[reg] == 77u);
    g_rs_test.net_val[din] = 123u;
    vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[reg]);
    vf_rs_step(&g_rs_test);
    vf_rs_step(&g_rs_test);
    assert(g_rs_test.net_val[reg] == 77u);
    printf("[PASS] test_8b_bus_mux_alu_reg\n");
}

static void test_8b_reg_counter_mirror_rst_and_hash_erase(void) {
    /* 1. Synchronous counter Q -> ALU(+1) -> D with mirrored REG (CLK=S, RST=N) */
    vf_rs_init(&g_rs_test);
    uint16_t reg = vf_rs_set_node(&g_rs_test, 0u, 10, 10, 10, VF_RS_KIND_REG, 2u, 0u);
    g_rs_test.mirror[reg] = 1u; /* E facing: D=W, CLK=S(swapped), RST=N(swapped) */
    uint16_t rst = vf_rs_set_node(&g_rs_test, 0u, 10, 10, 9,  VF_RS_KIND_LEVER, 0u, 0u);
    uint16_t clk = vf_rs_set_node(&g_rs_test, 0u, 10, 10, 11, VF_RS_KIND_LEVER, 0u, 0u);

    vf_rs_set_node(&g_rs_test, 0u, 11, 10, 10, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 12, 10, 10, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 12, 10, 11, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 12, 10, 12, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 12, 10, 13, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 11, 10, 13, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 10, 10, 13, VF_RS_KIND_BUS, 0u, 0u);

    uint16_t alu = vf_rs_set_node(&g_rs_test, 0u, 9, 10, 13, VF_RS_KIND_ALU, 3u, VF_ALU_ADD);
    uint16_t one = vf_rs_set_node(&g_rs_test, 0u, 9, 10, 14, VF_RS_KIND_DRUM, 0u, 0u);
    g_rs_test.net_val[one] = 1u;

    vf_rs_set_node(&g_rs_test, 0u, 8, 10, 13, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 8, 10, 12, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 8, 10, 11, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 8, 10, 10, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_set_node(&g_rs_test, 0u, 9, 10, 10, VF_RS_KIND_BUS, 0u, 0u);

    vf_rs_step(&g_rs_test);
    assert(g_rs_test.net_val[reg] == 0u && g_rs_test.net_val[alu] == 1u);

    for (uint8_t step = 1u; step <= 4u; ++step) {
        g_rs_test.net_val[clk] = 15u;
        vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[reg]);
        vf_rs_step(&g_rs_test);
        vf_rs_step(&g_rs_test);
        assert(g_rs_test.net_val[reg] == step);
        g_rs_test.net_val[clk] = 0u;
        vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[reg]);
        vf_rs_step(&g_rs_test);
    }

    /* Assert RST -> clears REG back to 0 */
    g_rs_test.net_val[rst] = 15u;
    vf_rs_wake_island(&g_rs_test, g_rs_test.island_id[reg]);
    vf_rs_step(&g_rs_test);
    vf_rs_step(&g_rs_test);
    assert(g_rs_test.net_val[reg] == 0u);

    /* 2. O(1) backward-shift hash erase integrity (512 insert -> 256 delete -> verify all) */
    vf_rs_init(&g_rs_test);
    for (int32_t i = 0; i < 512; ++i) {
        uint16_t id = vf_rs_set_node(&g_rs_test, 0u, i, 20, i & 7, VF_RS_KIND_BUS, 0u, 0u);
        assert(id != VF_RS_NONE);
    }
    for (int32_t i = 0; i < 512; i += 2) {
        vf_rs_set_node(&g_rs_test, 0u, i, 20, i & 7, VF_RS_KIND_NONE, 0u, 0u);
    }
    assert(g_rs_test.node_count == 256u);
    for (int32_t i = 0; i < 512; ++i) {
        uint16_t found = vf_rs_find(&g_rs_test, 0u, i, 20, i & 7);
        if ((i & 1) == 0) assert(found == VF_RS_NONE);
        else              assert(found != VF_RS_NONE);
    }
    printf("[PASS] test_8b_reg_counter_mirror_rst_and_hash_erase\n");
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

    vf_bb_drum_step_tick(&cp, &dp, d, 0u);
    assert(dp.regs[d][1] == 200u);
    assert(dp.wfe_mask[d] == 1u);
    uint32_t steps_before = dp.total_steps[d];

    for (int t = 0; t < 50; ++t) vf_bb_drum_step_tick(&cp, &dp, d, 0u);
    assert(dp.total_steps[d] == steps_before);

    dp.in_port[d][0] = 99u;
    int ch = vf_bb_drum_step_tick(&cp, &dp, d, 1u << 0u);
    assert(ch == 1 && dp.out_port[d][1] == 100u && dp.wfe_mask[d] == 1u);

    /* Full ISA coverage: SUB, AND, OR, XOR, SHL, SHR, JZ, JNZ, JLT, timed WAIT, invalid port=7 safety */
    uint8_t cid_isa = vf_bb_card_alloc(&cp, "ISA_FULL");
    uint16_t *p = cp.code[cid_isa];
    p[0]  = vf_bb_enc_ldi(0, 10);
    p[1]  = vf_bb_enc_alu(VF_BB_OP_SUB, 0, 0, 1, 20); /* 10 - 20 = 246 */
    p[2]  = vf_bb_enc_alu(VF_BB_OP_AND, 1, 0, 1, 15); /* 246 & 15 = 6 */
    p[3]  = vf_bb_enc_alu(VF_BB_OP_OR,  1, 1, 1, 16); /* 6 | 16 = 22 */
    p[4]  = vf_bb_enc_alu(VF_BB_OP_XOR, 1, 1, 1, 6);  /* 22 ^ 6 = 16 */
    p[5]  = vf_bb_enc_alu(VF_BB_OP_SHL, 2, 1, 1, 2);  /* 16 << 2 = 64 */
    p[6]  = vf_bb_enc_alu(VF_BB_OP_SHR, 2, 2, 1, 3);  /* 64 >> 3 = 8 */
    p[7]  = vf_bb_enc_in(3, 7);                       /* invalid port -> must yield 0 safely */
    p[8]  = vf_bb_enc_out(7, 2, 0, 0);                /* invalid port -> must not corrupt out_port[0..5] */
    p[9]  = vf_bb_enc_jcond(VF_BB_OP_JZ,  3, 0, 11);  /* R3==0 -> jump to 11 */
    p[10] = vf_bb_enc_ldi(4, 0xEE);                   /* skipped */
    p[11] = vf_bb_enc_jcond(VF_BB_OP_JNZ, 2, 0, 13);  /* R2==8 -> jump to 13 */
    p[12] = vf_bb_enc_ldi(4, 0xDD);                   /* skipped */
    p[13] = vf_bb_enc_jcond(VF_BB_OP_JLT, 2, 1, 15);  /* 8 < 16 -> jump to 15 */
    p[14] = vf_bb_enc_ldi(4, 0xCC);                   /* skipped */
    p[15] = vf_bb_enc_ldi(4, 0x5A);                   /* success marker */
    p[16] = vf_bb_enc_wait_ticks(3);
    p[17] = vf_bb_enc_out(2, 4, 0, 0);                /* OUT E, R4 */
    p[18] = vf_bb_enc_wfe(0x3Fu);

    dp.card_id[d] = cid_isa;
    vf_bb_drum_reset(&dp, d);
    int ch0 = vf_bb_drum_step_tick(&cp, &dp, d, 0u); /* hits WAIT 3 (14 ops executed) */
    assert(ch0 == 0 && dp.regs[d][0] == 246u && dp.regs[d][1] == 16u && dp.regs[d][2] == 8u);
    assert(dp.regs[d][3] == 0u && dp.regs[d][4] == 0x5Au && dp.wait_ticks[d] == 3u);
    assert(vf_bb_drum_step_tick(&cp, &dp, d, 0u) == 0 && dp.wait_ticks[d] == 2u);
    assert(vf_bb_drum_step_tick(&cp, &dp, d, 0u) == 0 && dp.wait_ticks[d] == 1u);
    assert(vf_bb_drum_step_tick(&cp, &dp, d, 0u) == 1 && dp.out_port[d][2] == 0x5Au);

    /* Per-drum budget test: infinite JMP 0 executes exactly VF_BB_OPS_PER_TICK (16) ops/tick */
    uint8_t cid2 = vf_bb_card_alloc(&cp, "INF_LOOP");
    cp.code[cid2][0] = vf_bb_enc_jmp(0);
    dp.card_id[d] = cid2;
    vf_bb_drum_reset(&dp, d);
    vf_bb_drum_step_tick(&cp, &dp, d, 0u);
    assert(dp.total_steps[d] == VF_BB_OPS_PER_TICK);

    /* Free & reuse pool slots */
    vf_bb_card_free(&cp, cid2);
    uint8_t cid_reused = vf_bb_card_alloc(&cp, "REUSED");
    assert(cid_reused == cid2);
    vf_bb_drum_free(&dp, d);
    uint8_t d_reused = vf_bb_drum_alloc(&dp, 0u);
    assert(d_reused == d);

    /* Per-port Drum output isolation in vf_rs_world_t */
    vf_rs_init(&g_rs_test);
    uint16_t dnid = vf_rs_set_node(&g_rs_test, 0u, 20, 10, 20, VF_RS_KIND_DRUM, 0u, 0u);
    g_rs_test.drum_id[dnid] = d;
    g_rs_test.port_slot[dnid] = d;
    g_rs_test.port_out[d][1] = 100u; /* S (+Z) */
    g_rs_test.port_out[d][0] = 0u;   /* N (-Z) */
    uint16_t bus_s = vf_rs_set_node(&g_rs_test, 0u, 20, 10, 21, VF_RS_KIND_BUS, 0u, 0u);
    uint16_t bus_n = vf_rs_set_node(&g_rs_test, 0u, 20, 10, 19, VF_RS_KIND_BUS, 0u, 0u);
    vf_rs_step(&g_rs_test);
    assert(g_rs_test.visual_power[bus_s] == 100u);
    assert(g_rs_test.visual_power[bus_n] == 0u);

    /* Real pixel verification for the 4 previously-broken ALU glyphs (+, &, <, >) */
    uint8_t rgba[1024];
    vf_bb_gen_tex16(VF_RS8B_TEX_ALU_BASE + VF_ALU_ADD, rgba);
    assert(px_is_rgb(rgba, 7, 7, 255, 95, 55) && px_is_rgb(rgba, 6, 7, 255, 95, 55));
    assert(px_is_rgb(rgba, 8, 7, 255, 95, 55) && px_is_rgb(rgba, 7, 6, 255, 95, 55));
    assert(px_is_rgb(rgba, 6, 5, 42, 44, 52));

    vf_bb_gen_tex16(VF_RS8B_TEX_ALU_BASE + VF_ALU_AND, rgba);
    assert(px_is_rgb(rgba, 7, 5, 255, 95, 55) && px_is_rgb(rgba, 6, 6, 255, 95, 55));
    assert(px_is_rgb(rgba, 7, 6, 42, 44, 52)  && px_is_rgb(rgba, 8, 9, 42, 44, 52));

    vf_bb_gen_tex16(VF_RS8B_TEX_ALU_BASE + VF_ALU_SHL, rgba);
    assert(px_is_rgb(rgba, 8, 5, 255, 95, 55) && px_is_rgb(rgba, 6, 7, 255, 95, 55));
    assert(px_is_rgb(rgba, 8, 9, 255, 95, 55) && px_is_rgb(rgba, 6, 9, 42, 44, 52));

    vf_bb_gen_tex16(VF_RS8B_TEX_ALU_BASE + VF_ALU_SHR, rgba);
    assert(px_is_rgb(rgba, 6, 5, 255, 95, 55) && px_is_rgb(rgba, 8, 7, 255, 95, 55));
    assert(px_is_rgb(rgba, 6, 9, 255, 95, 55) && px_is_rgb(rgba, 7, 7, 42, 44, 52));

    /* Verify 8B polish: power-of-2 port stride (8 = 1<<3) & synced REG CLK(gold Left/W)/RST(steel-blue Right/E) */
    assert(VF_BB_PORT_STRIDE == 8u);
    assert(sizeof(dp.in_port[0]) == 8u && sizeof(dp.out_port[0]) == 8u);
    vf_bb_gen_tex16(VF_RS8B_TEX_REG, rgba);
    assert(px_is_rgb(rgba, 1, 7, 240, 195, 45));   /* CLK gold Left/W */
    assert(px_is_rgb(rgba, 14, 7, 95, 165, 225)); /* RST steel-blue Right/E */

    printf("[PASS] test_8b_babbage_drum_isa_wfe (full 16-op ISA, WFE 0%% CPU, glyphs verified)\n");
}

int main(void) {
    printf("=== VoxelFlow 8A/8B Redstone + 9/20 Alloy Tools C11 DOD Tests ===\n");
    test_rs_attenuation_two_drivers();
    test_rs_repeater_torch_cmp_bridge();
    test_rs_dust_clamp_and_repeater_lock();
    test_rs_kahn_0tick_and_cycle_break();
    test_alloy_tools_diamond_pickaxe();
    test_8b_bus_mux_alu_reg();
    test_8b_reg_counter_mirror_rst_and_hash_erase();
    test_8b_babbage_drum_isa_wfe();
    printf("=== ALL REDSTONE & TOOL TESTS PASSED ===\n");
    return 0;
}
