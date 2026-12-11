#include "vf_app_internal.h"

void vf_stone_place(void) {
    if (vf_app_try_use_rmb()) return;

    vf_inv_slot_t *act = &g_inv[g_selected];
    uint16_t place_blk = act->item_id;
    const vf_block_def_t *pdef = &g_block_defs[place_blk];

    /* 2. Slab-on-slab merge into full cube */
    if (pdef->category == VF_CAT_SHAPE && pdef->orient_mode == VF_SHAPE_SLAB && pdef->next_state_id != 0u) {
        uint16_t hcell = get_block_world(g_hit_x, g_hit_y, g_hit_z);
        if (VF_CELL_ID(hcell) == place_blk) {
            uint8_t htop = VF_CELL_META(hcell) & 1u;
            if ((g_hit_ny == 1 && !htop) || (g_hit_ny == -1 && htop)) {
                set_block_world(g_hit_x, g_hit_y, g_hit_z, pdef->next_state_id);
                if (!g_creative_mode) {
                    act->count--;
                    if (act->count == 0) act->item_id = VF_ST_AIR;
                }
                return;
            }
        }
    }

    int32_t px = g_hit_x + g_hit_nx, py = g_hit_y + g_hit_ny, pz = g_hit_z + g_hit_nz;
    float p_x = g_phys.tiles[0].px[0], p_y = g_phys.tiles[0].py[0], p_z = g_phys.tiles[0].pz[0];

    /* 3. Compute 4-bit shape metadata for 3/20 SHAPE blocks */
    uint8_t shape_meta = 0u;
    if (pdef->category == VF_CAT_SHAPE) {
        float yr = g_last_yaw * 0.0174532925f;
        float lx = -sinf(yr), lz = cosf(yr);
        uint8_t facing = (fabsf(lz) >= fabsf(lx)) ? ((lz >= 0.0f) ? 0u : 1u) : ((lx >= 0.0f) ? 2u : 3u);
        int top = (g_hit_ny == -1) || (g_hit_ny == 0 && g_hit_fy >= 0.5f);
        uint8_t sk = pdef->orient_mode;
        if (sk == VF_SHAPE_SLAB)          shape_meta = top ? 1u : 0u;
        else if (sk == VF_SHAPE_STAIRS)   shape_meta = (uint8_t)(facing | (top ? 4u : 0u));
        else if (sk == VF_SHAPE_TRAPDOOR) shape_meta = (uint8_t)(facing | (top ? 8u : 0u));

        /* Exact sub-box player AABB overlap test (allows placing carpets/slabs safely near feet) */
        vf_subbox_t boxes[5];
        uint32_t nb = vf_shape_get_boxes(sk, shape_meta, 0u, 0u, 1, boxes);
        for (uint32_t i = 0u; i < nb; ++i) {
            float bx0 = (float)px + (float)boxes[i].x0 * 0.0625f;
            float bx1 = (float)px + (float)boxes[i].x1 * 0.0625f;
            float by0 = (float)py + (float)boxes[i].y0 * 0.0625f;
            float by1 = (float)py + (float)boxes[i].y1 * 0.0625f;
            float bz0 = (float)pz + (float)boxes[i].z0 * 0.0625f;
            float bz1 = (float)pz + (float)boxes[i].z1 * 0.0625f;
            if (bx1 > p_x - 0.28f && bx0 < p_x + 0.28f &&
                by1 > p_y + 0.05f && by0 < p_y + 1.78f &&
                bz1 > p_z - 0.28f && bz0 < p_z + 0.28f) {
                return;
            }
        }
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, shape_meta));
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) act->item_id = VF_ST_AIR;
        }
        return;
    }

    /* 3b. 5/20 FLORA placement (non-solid flora skips player AABB block) */
    if (pdef->category == VF_CAT_FLORA && (pdef->flags & VF_BLK_F_CUSTOM_MODEL)) {
        uint8_t fmeta = 0u;
        if (place_blk == g_flora_vine_id) {
            if (g_hit_nz ==  1)      fmeta = 1u; /* attached to -Z wall */
            else if (g_hit_nz == -1) fmeta = 2u; /* attached to +Z wall */
            else if (g_hit_nx ==  1) fmeta = 4u; /* attached to -X wall */
            else if (g_hit_nx == -1) fmeta = 8u; /* attached to +X wall */
            else                     fmeta = 1u;
        }
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, fmeta));
        if (place_blk == g_flora_tallgrass_id && VF_CELL_ID(get_block_world(px, py + 1, pz)) == VF_ST_AIR) {
            set_block_world(px, py + 1, pz, VF_CELL_PACK(place_blk, 1u));
        }
        if (place_blk == g_flora_oak_sap_id || place_blk == g_flora_birch_sap_id || place_blk == g_flora_spruce_sap_id) {
            uint32_t sh = ((uint32_t)px * 73856093u) ^ ((uint32_t)py * 19349663u) ^ ((uint32_t)pz * 83492791u) ^ (uint32_t)g_world_tick;
            uint64_t delay = 1800ULL + (uint64_t)(sh % 2400u); /* 30..70s staggered organic growth */
            vf_sapling_heap_push(&g_sapling_heap, g_world_tick + delay, px, py, pz, place_blk);
        }
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) act->item_id = VF_ST_AIR;
        }
        return;
    }

    /* 3c. 6/20 LIGHT custom-model placement (torches wall/floor, lanterns hanging/floor, 1..4 candles, campfires) */
    if (pdef->category == VF_CAT_LIGHT && (pdef->flags & VF_BLK_F_CUSTOM_MODEL)) {
        uint8_t sk = pdef->orient_mode;
        if (sk == VF_SHAPE_CANDLE && place_blk == g_light_candle_id) {
            uint16_t hcell = get_block_world(g_hit_x, g_hit_y, g_hit_z);
            if (VF_CELL_ID(hcell) == g_light_candle_id) {
                uint8_t cur_m = VF_CELL_META(hcell) & 3u;
                if (cur_m < 3u) {
                    set_block_world(g_hit_x, g_hit_y, g_hit_z, VF_CELL_PACK(g_light_candle_id, (uint8_t)(cur_m + 1u)));
                    if (!g_creative_mode) {
                        act->count--;
                        if (act->count == 0) act->item_id = VF_ST_AIR;
                    }
                    return;
                }
            }
        }
        uint8_t lmeta = 0u;
        if (sk == VF_SHAPE_TORCH) {
            if (g_hit_ny == -1) return; /* Torches cannot hang from ceiling */
            if (g_hit_nz ==  1)      lmeta = 1u; /* mounted on -Z wall */
            else if (g_hit_nz == -1) lmeta = 2u; /* mounted on +Z wall */
            else if (g_hit_nx ==  1) lmeta = 3u; /* mounted on -X wall */
            else if (g_hit_nx == -1) lmeta = 4u; /* mounted on +X wall */
            else                     lmeta = 0u; /* floor */
        } else if (sk == VF_SHAPE_LANTERN) {
            lmeta = (g_hit_ny == -1) ? 1u : 0u; /* hanging from ceiling or standing on floor */
        }
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, lmeta));
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) act->item_id = VF_ST_AIR;
        }
        return;
    }

    /* 3d. 8A/8B REDSTONE directional placement (facing away from player; non-cube skips player AABB) */
    if (pdef->category == VF_CAT_REDSTONE) {
        float yr = g_last_yaw * 0.0174532925f;
        float lx = -sinf(yr), lz = cosf(yr);
        /* Facing LUT: 0:N(-Z), 1:S(+Z), 2:E(+X), 3:W(-X), 4:U(+Y), 5:D(-Y) */
        uint8_t rfacing = (fabsf(lz) >= fabsf(lx)) ? ((lz < 0.0f) ? 0u : 1u) : ((lx >= 0.0f) ? 2u : 3u);
        uint8_t rk = rs_kind_for_block(place_blk);
        if (rk == VF_RS_KIND_OBSERVER) {
            if (g_last_pitch > 55.0f)       rfacing = 5u;
            else if (g_last_pitch < -55.0f) rfacing = 4u;
        } else if (rk == VF_RS_KIND_TORCH) {
            if (g_hit_ny == -1) return;
            if (g_hit_nz ==  1)      rfacing = 1u;
            else if (g_hit_nz == -1) rfacing = 2u;
            else if (g_hit_nx ==  1) rfacing = 3u;
            else if (g_hit_nx == -1) rfacing = 4u;
            else                     rfacing = 0u;
        }
        int is_cube = (pdef->flags & VF_BLK_F_SOLID) != 0u;
        if (is_cube) {
            if (px >= (int32_t)floorf(p_x - 0.28f) && px <= (int32_t)floorf(p_x + 0.28f) &&
                py >= (int32_t)floorf(p_y)         && py <= (int32_t)floorf(p_y + 1.78f) &&
                pz >= (int32_t)floorf(p_z - 0.28f) && pz <= (int32_t)floorf(p_z + 0.28f)) {
                return;
            }
        }
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, rfacing));
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) act->item_id = VF_ST_AIR;
        }
        return;
    }

    /* Full-cube player AABB overlap check */
    if (px >= (int32_t)floorf(p_x - 0.28f) && px <= (int32_t)floorf(p_x + 0.28f) &&
        py >= (int32_t)floorf(p_y)         && py <= (int32_t)floorf(p_y + 1.78f) &&
        pz >= (int32_t)floorf(p_z - 0.28f) && pz <= (int32_t)floorf(p_z + 0.28f)) {
        return;
    }
    if (pdef->orient_mode == VF_ORIENT_AXIS) {
        uint16_t base = pdef->base_block_id ? pdef->base_block_id : place_blk;
        uint16_t off = (g_hit_nx != 0) ? 1u : ((g_hit_nz != 0) ? 2u : 0u);
        if ((uint32_t)base + off < g_block_def_count) place_blk = (uint16_t)(base + off);
        pdef = &g_block_defs[place_blk];
    }
    if (pdef->flags & VF_BLK_F_FLUID) {
        uint32_t fty = (place_blk == g_lava_blk_id) ? VF_FLUID_LAVA : VF_FLUID_WATER;
        set_fluid_world(px, py, pz, VF_FLUID_PACK(fty, 0u, 0u), 0);
        return;
    }
    if (place_blk != 0u && place_blk == g_flora_farmland_id) {
        uint8_t moist = is_farmland_hydrated(px, py, pz) ? 1u : 0u;
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, moist));
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) act->item_id = VF_ST_AIR;
        }
        return;
    }
    /* 4/20 CONTAINER placement (facing + slab allocation + double chest pairing + shulker unpack) */
    if (pdef->category == VF_CAT_CONTAINER) {
        uint8_t ctype = get_block_cont_type(place_blk);
        uint8_t scnt  = get_block_cont_slot_count(place_blk);
        float yr = g_last_yaw * 0.0174532925f;
        float lx = -sinf(yr), lz = cosf(yr);
        /* Facing towards player (opposite of look vector) */
        uint8_t facing = (fabsf(lz) >= fabsf(lx)) ? ((lz >= 0.0f) ? 1u : 0u) : ((lx >= 0.0f) ? 3u : 2u);
        if (ctype == VF_CONT_BARREL || ctype == VF_CONT_DISPENSER || ctype == VF_CONT_SHULKER) {
            if (g_last_pitch > 55.0f)       facing = 4u; /* +Y */
            else if (g_last_pitch < -55.0f) facing = 5u; /* -Y */
        } else if (ctype == VF_CONT_HOPPER) {
            /* Hopper points into clicked face: 0:down, 1:+Z, 2:-Z, 3:+X, 4:-X */
            if (g_hit_ny != 0)      facing = 0u;
            else if (g_hit_nz == -1) facing = 1u;
            else if (g_hit_nz ==  1) facing = 2u;
            else if (g_hit_nx == -1) facing = 3u;
            else if (g_hit_nx ==  1) facing = 4u;
            else                     facing = 0u;
        }
        uint16_t cid = VF_CONT_NONE;
        if (scnt > 0u) {
            cid = vf_cont_alloc(&g_cont, pack_blk_key(px, py, pz), px, py, pz, ctype, scnt, facing);
            if (cid < VF_CONT_MAX) {
                /* Unpack Shulker Bag contents into placed Shulker Box */
                if (ctype == VF_CONT_SHULKER && act->flags != 0u && g_cont.shulker_bags[act->flags].used) {
                    vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
                    if (sl) {
                        memcpy(sl, g_cont.shulker_bags[act->flags].slots, 27u * sizeof(vf_inv_slot_t));
                        vf_cont_rebuild_masks(&g_cont, cid);
                    }
                    if (!g_creative_mode) {
                        vf_shulker_bag_free(&g_cont, act->flags);
                        act->flags = 0u;
                    }
                }
                /* Double Chest pairing (only if neighbor is same-facing unpaired chest) */
                if (ctype == VF_CONT_CHEST && !g_player_sneaking) {
                    int32_t sx1 = (facing < 2u) ? 1 : 0, sz1 = (facing < 2u) ? 0 : 1;
                    int32_t offs[2][2] = { {sx1, sz1}, {-sx1, -sz1} };
                    for (int k = 0; k < 2; ++k) {
                        int32_t nx = px + offs[k][0], nz = pz + offs[k][1];
                        uint16_t nid = vf_cont_hash_find(&g_cont, pack_blk_key(nx, py, nz));
                        if (nid < VF_CONT_MAX && g_cont.hdrs[nid].type == VF_CONT_CHEST &&
                            g_cont.hdrs[nid].partner_id == VF_CONT_NONE &&
                            (g_cont.hdrs[nid].flags & 3u) == (facing & 3u)) {
                            g_cont.hdrs[cid].partner_id = nid;
                            g_cont.hdrs[nid].partner_id = cid;
                            int32_t ns = find_slot(nx >> 4, py >> 4, nz >> 4);
                            if (ns >= 0) g_secs[ns].dirty_mesh = 1;
                            break;
                        }
                    }
                }
                if (ctype == VF_CONT_HOPPER) vf_cont_wake(&g_cont, cid);
                cont_wake_nearby_hoppers(px, py, pz);
            }
        }
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, facing));
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) { act->item_id = VF_ST_AIR; act->flags = 0u; }
        }
        return;
    }
    if ((pdef->flags & VF_BLK_F_GRAVITY) && !is_world_solid_1bit(px, py - 1, pz)) {
        uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, pdef->tex_faces[0],
                         (float)px + 0.5f, (float)py, (float)pz + 0.5f,
                         0.0f, -0.2f, 0.0f,
                         0.48f, 0.96f, 20.0f, 0.05f, 0.9f, 50.0f, -1.0f,
                         VF_PHYS_FLAG_GRAVITY | VF_PHYS_FLAG_BAKE_ON_REST);
        if (bid != UINT32_MAX) g_phys.tiles[bid >> 3u].item_id[bid & 7u] = place_blk;
    } else {
        set_block_world(px, py, pz, place_blk);
    }
    if (!g_creative_mode) {
        act->count--;
        if (act->count == 0) act->item_id = VF_ST_AIR;
    }
}

