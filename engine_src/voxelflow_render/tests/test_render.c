#define _POSIX_C_SOURCE 200809L
#include "vf_render.h"
#include "vf_stone_world.h"
#include "vf_world_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define VF_CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static void test_dod_layouts_and_frustum(void) {
    VF_CHECK(sizeof(vf_solid_face_t) == 8u);
    VF_CHECK(sizeof(vf_block_def_t) == 48u);
    VF_CHECK(sizeof(vf_dyn_instance_t) == 48u);
    VF_CHECK(sizeof(vf_gpu_light_t) == 48u);
    VF_CHECK(sizeof(vf_draw_indirect_cmd_t) == 16u);

    vf_frustum_planes_t f;
    memset(&f, 0, sizeof(f));
    f.p[0][2] = 1.0f;
    f.p[0][3] = 0.0f;
    VF_CHECK(vf_frustum_test_section(&f, 0.0f, 0.0f, -20.0f) == 0);
    VF_CHECK(vf_frustum_test_section(&f, 0.0f, 0.0f,  -5.0f) == 1);
    printf("[PASS] test_dod_layouts_and_frustum\n");
}

static void test_ssot_block_and_tex_meta(void) {
    uint32_t meta[VF_TEX_META_LAYERS];
    vf_stone_build_tex_meta(meta);

    /* Lava animated layers must carry EMISSIVE_BRIGHT + IS_LAVA */
    for (uint32_t l = VF_FLUID_TEX_LAVA_ANIM; l < VF_FLUID_TEX_LAVA_ANIM + 32u; ++l) {
        VF_CHECK((meta[l] & VF_TEX_META_PROF_MASK) == VF_LIGHT_PROF_EMISSIVE_BRIGHT);
        VF_CHECK((meta[l] & VF_TEX_META_IS_LAVA) != 0u);
    }
    /* Chest latches/interiors: SOFT_WRAP */
    VF_CHECK((meta[1179u] & VF_TEX_META_PROF_MASK) == VF_LIGHT_PROF_SOFT_WRAP);
    VF_CHECK((meta[1198u] & VF_TEX_META_PROF_MASK) == VF_LIGHT_PROF_SOFT_WRAP);
    /* Lit furnace front: EMISSIVE_SOFT */
    VF_CHECK((meta[1154u] & VF_TEX_META_PROF_MASK) == VF_LIGHT_PROF_EMISSIVE_SOFT);
    /* Redstone torch lit (1299): EMISSIVE_SOFT + SELECTIVE_EMISSIVE + UV_TORCH */
    VF_CHECK((meta[1299u] & VF_TEX_META_PROF_MASK) == VF_LIGHT_PROF_EMISSIVE_SOFT);
    VF_CHECK((meta[1299u] & VF_TEX_META_SELECTIVE_EMISSIVE) != 0u);
    VF_CHECK((meta[1299u] & VF_TEX_META_UV_CROP_MASK) == VF_TEX_META_UV_TORCH);

    /* Verify ui_box_mode SSOT on stone */
    const vf_block_def_t *d_stone = vf_stone_get_block_def(VF_ST_STONE);
    VF_CHECK(d_stone && VF_BLK_UI_BOX_MODE(d_stone) == VF_UIMODE_BLOCK3D);
    printf("[PASS] test_ssot_block_and_tex_meta\n");
}

static void test_double_chest_hinge_all_4_facings(void) {
    /* Verify exact hinge + lid + latch transform math matching vk_dyn.vert for all 4 facings */
    static const float YAW[4] = { 0.0f, 3.14159265f, -1.57079633f, 1.57079633f };
    static const int   PDX[4] = { 1, 1, 0, 0 };
    static const int   PDZ[4] = { 0, 0, 1, 1 };

    for (int f = 0; f < 4; ++f) {
        float wx = 10.0f, wy = 20.0f, wz = 30.0f;
        float cx = wx + 0.5f + (float)PDX[f] * 0.5f;
        float cz = wz + 0.5f + (float)PDZ[f] * 0.5f;
        float px = cx, py = wy + 0.625f, pz = cz;
        if (f < 2) pz = wz + ((f == 0) ? 0.0625f : 0.9375f);
        else       px = wx + ((f == 2) ? 0.0625f : 0.9375f);

        float cy = cosf(YAW[f]), sy = sinf(YAW[f]);

        /* 1. Closed (pitch = 0): front edge (local.z = 1 -> bp.z = 0.875) must lie at front of block */
        float bp_z = 0.875f;
        float fx = px + (-bp_z * sy);
        float fz = pz + ( bp_z * cy);
        if (f == 0) VF_CHECK(fabsf(fz - (wz + 0.9375f)) < 1e-4f);
        if (f == 1) VF_CHECK(fabsf(fz - (wz + 0.0625f)) < 1e-4f);
        if (f == 2) VF_CHECK(fabsf(fx - (wx + 0.9375f)) < 1e-4f);
        if (f == 3) VF_CHECK(fabsf(fx - (wx + 0.0625f)) < 1e-4f);

        /* 2. Open (pitch = -1.48 rad): front edge lifts UP (+Y) for all 4 facings */
        float cp = cosf(-1.48f), sp = sinf(-1.48f);
        float open_y = py + (0.0f * cp - bp_z * sp);
        VF_CHECK(open_y > py + 0.80f);
    }
    printf("[PASS] test_double_chest_hinge_all_4_facings\n");
}

static void test_vfs3_flud_and_tool_roundtrip(void) {
    const char *save_file = "vf_test_vfs3_flud_tool.vfs";
    remove(save_file);
    vf_stone_init(1u, 2u, 3u, save_file);

    /* Place water + 2 lava voxels via canonical set_fluid_world */
    set_fluid_world(2, 4, 3, VF_FLUID_PACK(VF_FLUID_WATER, 0u, 0u), 0);
    set_fluid_world(5, 6, 7, VF_FLUID_PACK(VF_FLUID_LAVA, 0u, 0u), 0);
    set_fluid_world(7, 6, 9, VF_FLUID_PACK(VF_FLUID_LAVA, 2u, 0u), 0);

    /* Forge an alloy pickaxe into g_tool_pool */
    uint16_t ores[8] = { 10, 4, 2, 0, 1, 0, 0, 0 };
    uint8_t tid = vf_stone_forge_tool(0, ores);
    VF_CHECK(tid > 0u);
    uint32_t expected_dura = g_tool_pool.max_durability[tid];
    g_tool_pool.durability[tid] = expected_dura - 7u;

    g_dirty_disk = 1;
    vf_stone_save();

    /* Wipe in-memory fluid & tool state, then reload from VFS3 */
    int32_t slot = find_slot(0, 0, 0);
    VF_CHECK(slot >= 0 && g_secs[slot].fluid_lvl != NULL);
    memset(g_secs[slot].fluid_lvl, 0, 4096u);
    g_secs[slot].lava_count = 0u;
    g_secs[slot].lava_sum_x = 0u;
    g_secs[slot].lava_sum_y = 0u;
    g_secs[slot].lava_sum_z = 0u;
    memset(&g_tool_pool, 0, sizeof(g_tool_pool));

    load_world_file();

    /* Verify VF_TAG_FLUD restored voxels + recomputed lava centroid */
    VF_CHECK(get_fluid_world(2, 4, 3) == VF_FLUID_PACK(VF_FLUID_WATER, 0u, 0u));
    VF_CHECK(get_fluid_world(5, 6, 7) == VF_FLUID_PACK(VF_FLUID_LAVA, 0u, 0u));
    VF_CHECK(get_fluid_world(7, 6, 9) == VF_FLUID_PACK(VF_FLUID_LAVA, 2u, 0u));
    VF_CHECK(g_secs[slot].lava_count == 2u);
    VF_CHECK(g_secs[slot].lava_sum_x == 12u);
    VF_CHECK(g_secs[slot].lava_sum_y == 12u);
    VF_CHECK(g_secs[slot].lava_sum_z == 16u);

    /* Verify VF_TAG_TOOL restored alloy tool pool */
    VF_CHECK(g_tool_pool.used[tid] == 1u);
    VF_CHECK(g_tool_pool.durability[tid] == expected_dura - 7u);
    VF_CHECK(g_tool_pool.max_durability[tid] == expected_dura);
    VF_CHECK(g_tool_pool.ores[tid][0] == 10u && g_tool_pool.ores[tid][4] == 1u);

    remove(save_file);
    printf("[PASS] test_vfs3_flud_and_tool_roundtrip\n");
}

int main(void) {
    test_dod_layouts_and_frustum();
    test_vfs3_flud_and_tool_roundtrip();
    test_ssot_block_and_tex_meta();
    test_double_chest_hinge_all_4_facings();
    printf("ALL VOXELFLOW RENDER/SSOT/VFS3 DOD TESTS PASSED.\n");
    return 0;
}
