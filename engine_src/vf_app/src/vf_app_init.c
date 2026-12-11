#include "vf_app_internal.h"

/* Layer-5 (vf_app) hook wiring + top-level engine initialization */
static void hook_on_block_changed(uint16_t body_id, int32_t x, int32_t y, int32_t z, uint16_t cell) {
    rs_sync_block_at_body(body_id, x, y, z, cell);
}

static int hook_is_rs_powered(uint16_t body_id, int32_t wx, int32_t wy, int32_t wz) {
    return vf_rs_is_powered_at(&g_rs, body_id, wx, wy, wz);
}

static void hook_free_punch_card(uint8_t card_id) {
    vf_bb_card_free(&g_bb_cards, card_id);
}

static void hook_on_body_block_changed(uint16_t body_id, int32_t lx, int32_t ly, int32_t lz,
                                       uint16_t old_cell, uint16_t new_cell) {
    vf_body_recompute_bounds(body_id, lx, ly, lz, old_cell, new_cell);
}

static void hook_spawn_dropped_item(uint16_t item_id, uint16_t tex_layer,
                                    uint8_t set_item_id, uint8_t set_item_count, uint8_t item_count,
                                    float px, float py, float pz,
                                    float vx, float vy, float vz,
                                    float hw, float h, float mass, float bounce, float fric,
                                    float rest_timer, uint32_t drop_flags) {
    uint32_t pf = 0u;
    if (drop_flags & VF_DROP_F_GRAVITY)      pf |= VF_PHYS_FLAG_GRAVITY;
    if (drop_flags & VF_DROP_F_BAKE_ON_REST) pf |= VF_PHYS_FLAG_BAKE_ON_REST;
    uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex_layer,
                                    px, py, pz, vx, vy, vz,
                                    hw, h, mass, bounce, fric, 50.0f, -1.0f, pf);
    if (bid != UINT32_MAX) {
        if (set_item_id)    g_phys.tiles[bid >> 3u].item_id[bid & 7u]    = item_id;
        if (set_item_count) g_phys.tiles[bid >> 3u].item_count[bid & 7u] = item_count;
        g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = rest_timer;
    }
}

static void hook_get_player_pos(float out3[3]) {
    out3[0] = g_phys.tiles[0].px[0];
    out3[1] = g_phys.tiles[0].py[0];
    out3[2] = g_phys.tiles[0].pz[0];
}

static void hook_get_cam_eye(float out3[3]) {
    get_cam_eye(out3);
}

static void hook_on_hinge_detach(uint16_t rs_node_id) {
    vf_body_detach_hinge_node(rs_node_id);
}

static void hook_on_hinge_attach(uint16_t body_id, int32_t wx, int32_t wy, int32_t wz,
                                 uint8_t meta_dir, uint16_t rs_node_id) {
    (void)vf_body_attach_hinge(body_id, wx, wy, wz, meta_dir, rs_node_id);
}

static int hook_is_vk_active(void) {
    return vf_vk_is_active();
}

static void hook_upload_sprite_rgba(uint32_t layer, const uint8_t *rgba, uint32_t w, uint32_t h) {
    vf_vk_upload_sprite_rgba(layer, rgba, w, h);
}

static void hook_upload_ui_icon(uint32_t layer, const uint8_t *rgba16) {
    vf_ui_upload_icon_tex(layer, rgba16);
}

static void hook_upload_tex_meta(const uint32_t *meta, uint32_t count) {
    vf_vk_upload_tex_meta(meta, count);
}

void vf_app_register_hooks(void) {
    g_vf_hooks.on_block_changed      = hook_on_block_changed;
    g_vf_hooks.is_rs_powered         = hook_is_rs_powered;
    g_vf_hooks.free_punch_card       = hook_free_punch_card;
    g_vf_hooks.on_body_block_changed = hook_on_body_block_changed;
    g_vf_hooks.spawn_dropped_item    = hook_spawn_dropped_item;
    g_vf_hooks.get_player_pos        = hook_get_player_pos;
    g_vf_hooks.get_cam_eye           = hook_get_cam_eye;
    g_vf_hooks.on_hinge_detach       = hook_on_hinge_detach;
    g_vf_hooks.on_hinge_attach       = hook_on_hinge_attach;
    g_vf_hooks.is_vk_active          = hook_is_vk_active;
    g_vf_hooks.upload_sprite_rgba    = hook_upload_sprite_rgba;
    g_vf_hooks.upload_ui_icon        = hook_upload_ui_icon;
    g_vf_hooks.upload_tex_meta       = hook_upload_tex_meta;
}

#if defined(__GNUC__)
__attribute__((constructor))
static void vf_app_auto_register_hooks(void) {
    vf_app_register_hooks();
}
#endif

void vf_stone_init(uint16_t dirt_tex, uint16_t cobble_tex, uint16_t stone_tex, const char *save_path) {
    vf_app_register_hooks();
    if (save_path && save_path[0]) {
        snprintf(g_save_path, sizeof(g_save_path), "%s", save_path);
    }
    if (vf_vk_is_active()) {
        if (vf_vk_world_init(16u, 2048u) == 0 && dirt_tex == 0u && cobble_tex == 0u && stone_tex == 0u) {
            upload_procedural_block(0u, 128, 128, 132, 16);
            upload_procedural_block(1u, 134, 96, 67, 16);
            upload_procedural_block(2u, 114, 114, 118, 22);
            g_tex[VF_ST_STONE]  = 0;
            g_tex[VF_ST_DIRT]   = 1;
            g_tex[VF_ST_COBBLE] = 2;
        } else {
            g_tex[VF_ST_DIRT]   = dirt_tex;
            g_tex[VF_ST_COBBLE] = cobble_tex;
            g_tex[VF_ST_STONE]  = stone_tex;
        }
    } else {
        g_tex[VF_ST_DIRT]   = dirt_tex;
        g_tex[VF_ST_COBBLE] = cobble_tex;
        g_tex[VF_ST_STONE]  = stone_tex;
    }

    if (g_inited) return;
    g_secs = (stone_sec_t *)calloc(STONE_MAX_SECTIONS, sizeof(stone_sec_t));
    g_hash = (int32_t *)malloc(STONE_HASH_CAP * sizeof(int32_t));
    g_cmds = (vf_draw_indirect_cmd_t *)malloc(STONE_MAX_SECTIONS * sizeof(vf_draw_indirect_cmd_t));
    for (uint32_t i = 0; i < STONE_HASH_CAP; ++i) g_hash[i] = -1;
    g_sec_cnt = 0;
    g_face_cursor = 0;
    g_accum = 0.0f;

    memset(g_dmg_hp, 0, sizeof(g_dmg_hp));
    vf_cont_pool_init(&g_cont);
    vf_rs_init(&g_rs);
    vf_bb_pools_init(&g_bb_cards, &g_bb_drums);
    vf_body_init();
    g_open_drum = -1;
    g_bb_tex_uploaded = 0;
    memset(g_chest_anims, 0, sizeof(g_chest_anims));
    vf_fp_init(&g_footprints);
    vf_sapling_heap_init(&g_sapling_heap);
    g_flora_sec_cursor = 0u;
    vf_world_init_defs();
    vf_stone_sync_tex_meta();
    if (!g_dag) g_dag = vf_dag_create(0u);
    if (!g_mesh_arena_ready) {
        if (vf_arena_init(&g_mesh_arena, 16u * 1024u * 1024u) == 0) {
            g_mesh_arena_ready = 1;
        }
    }
    if (!g_worker_mesh_scratch) {
        g_worker_mesh_scratch = (vf_solid_face_t *)calloc(
            (size_t)VF_DAG_MAX_WORKERS * 24576u, sizeof(vf_solid_face_t));
    }
    vf_phys_init(&g_phys);
    vf_phys_set_box_collider(&g_phys, world_box_collides_shape);
    /* Body 0 = Player (walk mode with gravity by default, V toggles fly) */
    vf_phys_spawn(&g_phys, VF_BODY_PLAYER, 0u,
                  0.5f, 2.0f, 0.5f, 0.0f, 0.0f, 0.0f,
                  0.28f, 1.80f, 70.0f, 0.22f, 100.0f, VF_PHYS_FLAG_GRAVITY);

    memset(g_inv, 0, sizeof(g_inv));
    g_inv[0] = (vf_inv_slot_t){ VF_ST_DIRT,   64, 0 };
    g_inv[1] = (vf_inv_slot_t){ VF_ST_COBBLE, 64, 0 };
    g_inv[2] = (vf_inv_slot_t){ VF_ST_STONE,  64, 0 };
    g_inv[3] = (vf_inv_slot_t){ VF_ST_SAND,   64, 0 };
    g_inv[4] = (vf_inv_slot_t){ VF_ST_TORCH,  64, 0 };
    g_inv_cursor = (vf_inv_slot_t){ 0, 0, 0 };
    g_inited = 1;
    load_world_file();
    vf_cmd_init();
}



