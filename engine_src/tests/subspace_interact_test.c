#include "vf_app_internal.h"
#include "vf_cmd.h"
#include "vf_subspace.h"
#include "vf_redstone.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void init_clean_world(void) {
    vf_stone_init(1, 2, 0, NULL);
    vf_cmd_init();
    g_creative_mode = 1;
    /* Clear test arena */
    for (int32_t y = 8; y <= 36; ++y)
        for (int32_t z = -16; z <= 32; ++z)
            for (int32_t x = -16; x <= 32; ++x)
                set_block_world(x, y, z, VF_ST_AIR);
    /* Build solid world-0 floor at y = 10 */
    for (int32_t z = -16; z <= 32; ++z)
        for (int32_t x = -16; x <= 32; ++x)
            set_block_world(x, 10, z, VF_ST_STONE);
}

static void test_bus_opaque_casing(void) {
    uint8_t rgba[16 * 16 * 4];
    vf_bb_gen_tex16(VF_RS8B_TEX_BUS_OFF, rgba);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 4; ++x) {
            assert(rgba[(y * 16 + x) * 4 + 3] == 255u);
            assert(rgba[(y * 16 + (15 - x)) * 4 + 3] == 255u);
        }
    }
    vf_bb_gen_tex16(VF_RS8B_TEX_BUS_ON, rgba);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 4; ++x) {
            assert(rgba[(y * 16 + x) * 4 + 3] == 255u);
            assert(rgba[(y * 16 + (15 - x)) * 4 + 3] == 255u);
        }
    }
    printf("  [PASS] bus_opaque_casing\n");
}

static void test_raycast_and_deck_collision(void) {
    uint16_t anchor = find_blk_by_name("subspace_anchor");
    uint16_t helm   = find_blk_by_name("helm");
    uint16_t planks = find_blk_by_name("oak_planks");
    if (planks == VF_ST_AIR) planks = VF_ST_COBBLE;
    assert(anchor != VF_ST_AIR && helm != VF_ST_AIR);

    for (int32_t x = 0; x <= 2; ++x)
        for (int32_t z = 0; z <= 2; ++z)
            set_block_world(x, 20, z, planks);
    set_block_world(1, 20, 1, anchor);
    set_block_world(1, 21, 1, helm);

    uint16_t bid = vf_body_detach_from_anchor(1, 20, 1);
    assert(bid > 0u && g_bodies.used[bid]);
    assert((g_bodies.flags[bid] & VF_BODY_F_DRYDOCK) != 0u);
    uint32_t init_blks = g_bodies.block_count[bid];
    assert(init_blks == 10u);

    /* 1. Raycast directly down onto the deck */
    float orig[3] = { g_bodies.pos[bid][0] + 1.5f, g_bodies.pos[bid][1] + 4.0f, g_bodies.pos[bid][2] + 0.5f };
    float dir[3]  = { 0.0f, -1.0f, 0.0f };
    uint16_t hbid = 0u;
    int32_t hx = 0, hy = 0, hz = 0, nx = 0, ny = 0, nz = 0;
    float ht = 0.0f, fx = 0.0f, fy = 0.0f, fz = 0.0f;
    int hit = vf_body_raycast_all(orig, dir, 8.0f, &hbid, &hx, &hy, &hz, &nx, &ny, &nz, &ht, &fx, &fy, &fz);
    assert(hit == 1 && hbid == bid);
    assert(hx == 1 && hy == 0 && hz == 0);
    assert(nx == 0 && ny == 1 && nz == 0);
    assert(fy >= 0.99f);

    /* 2. Player standing on DRYDOCK deck does not fall through */
    g_phys.tiles[0].px[0] = g_bodies.pos[bid][0] + 1.5f;
    g_phys.tiles[0].py[0] = g_bodies.pos[bid][1] + 1.15f;
    g_phys.tiles[0].pz[0] = g_bodies.pos[bid][2] + 0.5f;
    g_phys.tiles[0].vx[0] = g_phys.tiles[0].vy[0] = g_phys.tiles[0].vz[0] = 0.0f;
    g_phys.tiles[0].flags[0] &= ~(VF_BODY_FLAG_FLY | VF_BODY_FLAG_SEATED);

    for (int t = 0; t < 32; ++t) {
        g_phys.tiles[0].vy[0] -= 28.0f * (1.0f / 64.0f);
        g_phys.tiles[0].py[0] += g_phys.tiles[0].vy[0] * (1.0f / 64.0f);
        vf_body_step_all(1.0f / 64.0f);
    }
    assert(g_phys.tiles[0].py[0] >= g_bodies.pos[bid][1] + 0.95f);
    assert((g_phys.tiles[0].flags[0] & VF_PHYS_FLAG_ONGROUND) != 0u);

    /* 3. Place & break block directly on body_id > 0 (move player aside so AABB check allows placement) */
    g_phys.tiles[0].px[0] = g_bodies.pos[bid][0] - 3.0f;
    g_hit_valid = 1; g_hit_body_id = bid;
    g_hit_x = 1; g_hit_y = 0; g_hit_z = 0;
    g_hit_nx = 0; g_hit_ny = 1; g_hit_nz = 0;
    g_selected = 0;
    g_inv[0].item_id = VF_ST_STONE;
    g_inv[0].count = 64u;
    vf_stone_place();
    assert(VF_CELL_ID(get_block_body(bid, 1, 1, 0)) == VF_ST_STONE);
    assert(g_bodies.block_count[bid] == init_blks + 1u);

    g_hit_x = 1; g_hit_y = 1; g_hit_z = 0;
    vf_stone_break();
    assert(VF_CELL_ID(get_block_body(bid, 1, 1, 0)) == VF_ST_AIR);
    assert(g_bodies.block_count[bid] == init_blks);

    /* Anchor protection while hull blocks exist */
    g_hit_x = 0; g_hit_y = 0; g_hit_z = 0;
    vf_stone_break();
    assert(VF_CELL_ID(get_block_body(bid, 0, 0, 0)) == anchor);

    /* RMB on anchor toggles drydock OFF -> FREE */
    assert(vf_app_try_use_rmb() == 1);
    assert((g_bodies.flags[bid] & VF_BODY_F_DRYDOCK) == 0u);

    /* 4. Free body falls onto world-0 stone floor at y = 10 and stops above it */
    for (int t = 0; t < 240; ++t) {
        vf_body_step_all(1.0f / 64.0f);
    }
    assert(g_bodies.pos[bid][1] >= 10.5f && g_bodies.pos[bid][1] <= 12.5f);

    /* 5. RMB on helm on body_id > 0 seats player, and pin syncs prev_pos */
    g_hit_valid = 1; g_hit_body_id = bid;
    g_hit_x = 0; g_hit_y = 1; g_hit_z = 0;
    assert(vf_app_try_use_rmb() == 1);
    assert(g_seated_helm_nid != VF_RS_NONE);
    vf_stone_step(1.0f / 64.0f, 0.0f, 0.0f, 0, 1, 0, 0, 0.0f, 0.0f, 4);
    assert((g_phys.tiles[0].flags[0] & VF_BODY_FLAG_SEATED) != 0u);
    assert(fabsf(g_phys.tiles[0].px[0] - g_phys.tiles[0].prev_px[0]) < 0.25f);
    vf_rs_helm_release(&g_rs, g_seated_helm_nid);
    g_seated_helm_nid = VF_RS_NONE;

    printf("  [PASS] raycast_deck_interact_world_collide\n");
}

static void test_subbox_raycast_and_deck(void) {
    uint16_t anchor = find_blk_by_name("subspace_anchor");
    uint16_t slab   = find_blk_by_name("oak_slab");
    assert(anchor != VF_ST_AIR && slab != VF_ST_AIR);

    set_block_world(-8, 25, 0, anchor);
    set_block_world(-7, 25, 0, VF_CELL_PACK(slab, 0u)); /* bottom slab: y in [0, 0.5] */
    uint16_t bid = vf_body_detach_from_anchor(-8, 25, 0);
    assert(bid > 0u);

    /* Ray through upper empty half (y = 0.75) of slab at local (1,0,0) must MISS slab! */
    float o_miss[3] = { g_bodies.pos[bid][0] + 1.5f, g_bodies.pos[bid][1] + 0.75f, g_bodies.pos[bid][2] + 3.0f };
    float d_z[3]    = { 0.0f, 0.0f, -1.0f };
    uint16_t hbid = 0u;
    int32_t hx = 0, hy = 0, hz = 0, nx = 0, ny = 0, nz = 0;
    float ht = 0.0f, fx = 0.0f, fy = 0.0f, fz = 0.0f;
    int hit = vf_body_raycast_all(o_miss, d_z, 6.0f, &hbid, &hx, &hy, &hz, &nx, &ny, &nz, &ht, &fx, &fy, &fz);
    assert(hit == 0);

    /* Ray through lower solid half (y = 0.25) of slab MUST hit at local (1,0,0) with fy ~ 0.25 */
    float o_hit[3] = { g_bodies.pos[bid][0] + 1.5f, g_bodies.pos[bid][1] + 0.25f, g_bodies.pos[bid][2] + 3.0f };
    hit = vf_body_raycast_all(o_hit, d_z, 6.0f, &hbid, &hx, &hy, &hz, &nx, &ny, &nz, &ht, &fx, &fy, &fz);
    assert(hit == 1 && hbid == bid && hx == 1 && hy == 0 && hz == 0);
    assert(fabsf(fy - 0.25f) < 0.05f);

    /* Player standing on bottom slab rests at y = body.py + 0.50 (NOT +1.00!) */
    g_phys.tiles[0].px[0] = g_bodies.pos[bid][0] + 1.5f;
    g_phys.tiles[0].py[0] = g_bodies.pos[bid][1] + 0.75f;
    g_phys.tiles[0].pz[0] = g_bodies.pos[bid][2] + 0.5f;
    g_phys.tiles[0].vx[0] = g_phys.tiles[0].vy[0] = g_phys.tiles[0].vz[0] = 0.0f;
    g_phys.tiles[0].flags[0] &= ~(VF_BODY_FLAG_FLY | VF_BODY_FLAG_SEATED);
    for (int t = 0; t < 24; ++t) {
        g_phys.tiles[0].vy[0] -= 28.0f * (1.0f / 64.0f);
        g_phys.tiles[0].py[0] += g_phys.tiles[0].vy[0] * (1.0f / 64.0f);
        vf_body_step_all(1.0f / 64.0f);
    }
    assert(fabsf(g_phys.tiles[0].py[0] - (g_bodies.pos[bid][1] + 0.5f)) < 0.08f);

    printf("  [PASS] subbox_raycast_and_deck\n");
}

static void test_body_containers_and_drops(void) {
    g_player_sneaking = 0;
    uint16_t anchor = find_blk_by_name("subspace_anchor");
    uint16_t chest  = find_blk_by_name("chest");
    assert(anchor != VF_ST_AIR && chest != VF_ST_AIR);

    set_block_world(8, 25, 8, anchor);
    set_block_world(9, 25, 8, VF_ST_STONE);
    uint16_t bid = vf_body_detach_from_anchor(8, 25, 8);
    assert(bid > 0u);
    /* Move ship far from origin so world-space drop check is unmistakable */
    g_bodies.pos[bid][0] = 40.0f;
    g_bodies.pos[bid][1] = 28.0f;
    g_bodies.pos[bid][2] = -15.0f;

    g_phys.tiles[0].px[0] = 35.0f;
    g_phys.tiles[0].py[0] = 28.0f;
    g_phys.tiles[0].pz[0] = -15.0f;
    g_hit_valid = 1; g_hit_body_id = bid;
    g_hit_x = 1; g_hit_y = 0; g_hit_z = 0;
    g_hit_nx = 0; g_hit_ny = 1; g_hit_nz = 0;
    g_selected = 0;
    g_inv[0].item_id = chest;
    g_inv[0].count = 1u;
    vf_stone_place();
    assert(VF_CELL_ID(get_block_body(bid, 1, 1, 0)) == chest);
    uint16_t cid = vf_cont_find_body(&g_cont, bid, 1, 1, 0);
    assert(cid < VF_CONT_MAX && g_cont.body_id[cid] == bid);

    /* Put item inside ship chest, open & close via RMB */
    vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
    assert(sl != NULL);
    sl[0].item_id = VF_ST_COBBLE;
    sl[0].count   = 12u;
    vf_cont_rebuild_masks(&g_cont, cid);

    g_hit_x = 1; g_hit_y = 1; g_hit_z = 0;
    assert(vf_app_try_use_rmb() == 1);
    assert(vf_stone_has_open_container() == 1);
    assert(g_cont.open_body_id == bid);
    vf_stone_close_container();
    assert(vf_stone_has_open_container() == 0);

    /* Break ship chest -> container freed & item spawned near world (41.5, 29.5, -14.5) */
    vf_stone_break();
    assert(vf_cont_find_body(&g_cont, bid, 1, 1, 0) == VF_CONT_NONE);
    int found_world_drop = 0;
    for (uint32_t t = 0u; t < VF_PHYS_MAX_TILES; ++t) {
        for (uint32_t l = 0u; l < 8u; ++l) {
            if (!(g_phys.tiles[t].flags[l] & VF_PHYS_FLAG_ACTIVE)) continue;
            if (g_phys.tiles[t].item_id[l] == 0u) continue;
            float ix = g_phys.tiles[t].px[l];
            float iy = g_phys.tiles[t].py[l];
            float iz = g_phys.tiles[t].pz[l];
            if (fabsf(ix - 41.5f) < 1.0f && fabsf(iy - 29.5f) < 1.0f && fabsf(iz - (-14.5f)) < 1.0f) {
                found_world_drop = 1;
                break;
            }
        }
        if (found_world_drop) break;
    }
    assert(found_world_drop == 1);

    printf("  [PASS] body_containers_and_drops\n");
}

static void test_vfs3_body_persistence_roundtrip(void) {
    const char *save_file = "/tmp/vf_tz31_persist_test.bin";
    remove(save_file);
    vf_stone_init(1, 2, 0, save_file);
    vf_cmd_init();
    g_creative_mode = 1;

    uint16_t anchor = find_blk_by_name("subspace_anchor");
    uint16_t helm   = find_blk_by_name("helm");
    uint16_t prop   = find_blk_by_name("propeller");
    uint16_t chest  = find_blk_by_name("chest");
    assert(anchor != VF_ST_AIR && helm != VF_ST_AIR && prop != VF_ST_AIR && chest != VF_ST_AIR);

    set_block_world(4, 24, 4, anchor);
    set_block_world(4, 25, 4, helm);
    set_block_world(5, 24, 4, prop);
    uint16_t bid = vf_body_detach_from_anchor(4, 24, 4);
    assert(bid > 0u);

    /* Place a chest on the ship with an item inside */
    g_bodies.pos[bid][0] = 52.25f;
    g_bodies.pos[bid][1] = 31.50f;
    g_bodies.pos[bid][2] = -18.75f;
    g_bodies.vel[bid][0] = 1.5f;
    g_bodies.flags[bid] &= ~VF_BODY_F_DRYDOCK;
    g_bodies.quat[bid][0] = 0.0f; g_bodies.quat[bid][1] = sinf(0.25f); g_bodies.quat[bid][2] = 0.0f; g_bodies.quat[bid][3] = cosf(0.25f);

    uint16_t cid = vf_cont_alloc_body(&g_cont, bid, 0, 0, 1, VF_CONT_CHEST, 27u, 0u);
    assert(cid < VF_CONT_MAX);
    vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
    sl[3].item_id = VF_ST_STONE;
    sl[3].count   = 37u;
    vf_cont_rebuild_masks(&g_cont, cid);
    set_block_body(bid, 0, 0, 1, VF_CELL_PACK(chest, 0u));
    vf_body_recompute_bounds_mass(bid);
    uint32_t saved_blks = g_bodies.block_count[bid];

    g_dirty_disk = 1;
    vf_stone_save();

    /* Cold reload from disk */
    vf_stone_init(1, 2, 0, save_file);
    assert(g_bodies.used[bid] == 1u);
    assert(g_bodies.block_count[bid] == saved_blks);
    assert(fabsf(g_bodies.pos[bid][0] - 52.25f) < 0.001f);
    assert(fabsf(g_bodies.pos[bid][1] - 31.50f) < 0.001f);
    assert(fabsf(g_bodies.pos[bid][2] - (-18.75f)) < 0.001f);
    assert(fabsf(g_bodies.vel[bid][0] - 1.5f) < 0.001f);
    assert((g_bodies.flags[bid] & VF_BODY_F_DRYDOCK) == 0u);

    /* World 0 must NOT have ship anchor leaked at (0,0,0) */
    assert(VF_CELL_ID(get_block_world(0, 0, 0)) != anchor);

    /* Ship blocks, redstone nodes, and chest contents all intact */
    assert(VF_CELL_ID(get_block_body(bid, 0, 0, 0)) == anchor);
    assert(VF_CELL_ID(get_block_body(bid, 0, 1, 0)) == helm);
    assert(VF_CELL_ID(get_block_body(bid, 1, 0, 0)) == prop);
    assert(VF_CELL_ID(get_block_body(bid, 0, 0, 1)) == chest);
    assert(vf_rs_find(&g_rs, bid, 0, 1, 0) != VF_RS_NONE);
    assert(vf_rs_find(&g_rs, bid, 1, 0, 0) != VF_RS_NONE);

    uint16_t rcid = vf_cont_find_body(&g_cont, bid, 0, 0, 1);
    assert(rcid < VF_CONT_MAX && g_cont.body_id[rcid] == bid);
    vf_inv_slot_t *rsl = vf_cont_slots_ptr(&g_cont, rcid);
    assert(rsl != NULL && rsl[3].item_id == VF_ST_STONE && rsl[3].count == 37u);

    remove(save_file);
    printf("  [PASS] vfs3_body_persistence_roundtrip\n");
}

static void test_duplex_coupler_release(void) {
    uint16_t anchor = find_blk_by_name("subspace_anchor");
    uint16_t coup   = find_blk_by_name("coupler");
    assert(anchor != VF_ST_AIR && coup != VF_ST_AIR);

    set_block_world(20, 24, 0, anchor);
    set_block_world(19, 24, 0, coup);
    set_block_world(21, 24, 0, coup);
    uint16_t ba = vf_body_detach_from_anchor(20, 24, 0);

    set_block_world(17, 24, 0, anchor);
    set_block_world(18, 24, 0, coup);
    uint16_t bb = vf_body_detach_from_anchor(17, 24, 0);

    set_block_world(23, 24, 0, anchor);
    set_block_world(22, 24, 0, coup);
    uint16_t bc = vf_body_detach_from_anchor(23, 24, 0);
    assert(ba > 0u && bb > 0u && bc > 0u);

    vf_body_set_drydock(ba, 0);
    vf_body_set_drydock(bb, 0);
    vf_body_set_drydock(bc, 0);

    uint16_t na_l = vf_rs_find(&g_rs, ba, -1, 0, 0);
    uint16_t na_r = vf_rs_find(&g_rs, ba,  1, 0, 0);
    uint16_t nb   = vf_rs_find(&g_rs, bb,  1, 0, 0);
    uint16_t nc   = vf_rs_find(&g_rs, bc, -1, 0, 0);
    assert(na_l != VF_RS_NONE && na_r != VF_RS_NONE && nb != VF_RS_NONE && nc != VF_RS_NONE);

    if (g_rs.dirty_graph) vf_rs_compile_dirty(&g_rs);
    g_rs.facing[na_l] = 3u; g_rs.facing[nb] = 2u;
    g_rs.facing[na_r] = 2u; g_rs.facing[nc] = 3u;
    g_rs.visual_power[nb] = 15u; g_rs.visual_power[nc] = 15u;
    g_rs.visual_power[na_l] = 0u; g_rs.visual_power[na_r] = 0u;
    vf_subspace_step_couplers();
    assert((g_bodies.flags[ba] & VF_BODY_F_COUPLED) != 0u);

    g_rs.visual_power[nb] = 0u;
    vf_subspace_step_couplers();
    assert((g_bodies.flags[ba] & VF_BODY_F_COUPLED) != 0u);

    g_rs.visual_power[nc] = 0u;
    vf_subspace_step_couplers();
    assert((g_bodies.flags[ba] & VF_BODY_F_COUPLED) == 0u);

    printf("  [PASS] duplex_coupler_release\n");
}

int main(void) {
    printf("[subspace_interact_test] starting...\n");
    init_clean_world();
    test_bus_opaque_casing();
    test_raycast_and_deck_collision();
    test_subbox_raycast_and_deck();
    test_body_containers_and_drops();
    test_duplex_coupler_release();
    test_vfs3_body_persistence_roundtrip();
    vf_cmd_shutdown();
    printf("[subspace_interact_test] ALL PASS!\n");
    return 0;
}
