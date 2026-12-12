#include "vf_app_internal.h"

void load_world_file(void) {
    FILE *f = fopen(g_save_path, "rb");
    if (!f) return;
    uint32_t hdr[2] = { 0, 0 };
    if (fread(hdr, sizeof(uint32_t), 2u, f) != 2u) { fclose(f); return; }

    if (hdr[0] == VF_SAVE_MAGIC_V3) {
        uint16_t rle[8192];
        uint16_t remap[VF_CONT_MAX];
        for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) remap[i] = VF_CONT_NONE;
        int has_rdst = 0;
        int has_babb = 0;
        vf_body_load_ctx_t bctx;
        memset(&bctx, 0, sizeof(bctx));
        uint32_t thdr[2];
        while (fread(thdr, sizeof(uint32_t), 2u, f) == 2u) {
            uint32_t tag = thdr[0], len = thdr[1];
            long next_pos = ftell(f) + (long)len;
            if (tag == VF_TAG_END) break;
            if (tag == VF_TAG_PLYR && len >= sizeof(vf_save_plyr_chunk_t)) {
                vf_save_plyr_chunk_t plyr;
                if (fread(&plyr, sizeof(plyr), 1u, f) == 1u) {
                    g_phys.tiles[0].px[0] = plyr.px;
                    g_phys.tiles[0].py[0] = plyr.py;
                    g_phys.tiles[0].pz[0] = plyr.pz;
                    if (plyr.sel32 >= 0 && plyr.sel32 < 9) g_selected = plyr.sel32;
                    memcpy(g_inv, plyr.inv, sizeof(g_inv));
                }
            } else if (tag == VF_TAG_SECS && len >= sizeof(uint32_t)) {
                uint32_t mod_cnt = 0u;
                if (fread(&mod_cnt, sizeof(uint32_t), 1u, f) == 1u) {
                    for (uint32_t i = 0u; i < mod_cnt; ++i) {
                        int32_t coords[3];
                        uint32_t rle_pairs = 0u;
                        if (fread(coords, sizeof(int32_t), 3u, f) != 3u) break;
                        if (fread(&rle_pairs, sizeof(uint32_t), 1u, f) != 1u || rle_pairs > 4096u) break;
                        if (fread(rle, sizeof(uint16_t), rle_pairs * 2u, f) != rle_pairs * 2u) break;
                        int32_t s = get_or_alloc_slot(coords[0], coords[1], coords[2]);
                        if (s < 0) continue;
                        int32_t bx0 = coords[0] * 16, by0 = coords[1] * 16, bz0 = coords[2] * 16;
                        uint32_t pos = 0u;
                        for (uint32_t p = 0u; p < rle_pairs && pos < 4096u; ++p) {
                            uint16_t run = rle[p * 2u + 0u], val = rle[p * 2u + 1u];
                            int need_rs = (val != 0u && rs_kind_for_block(VF_CELL_ID(val)) != VF_RS_KIND_NONE);
                            for (uint16_t k = 0u; k < run && pos < 4096u; ++k) {
                                uint32_t lx = pos & 15u, ly = (pos >> 8u) & 15u, lz = (pos >> 4u) & 15u;
                                sec_write_blk(&g_secs[s], lx, ly, lz, val);
                                if (need_rs) {
                                    rs_sync_block_at(bx0 + (int32_t)lx, by0 + (int32_t)ly, bz0 + (int32_t)lz, val);
                                }
                                pos++;
                            }
                        }
                        g_secs[s].modified = 1;
                        g_secs[s].dirty_mesh = 1;
                    }
                }
            } else if (tag == VF_TAG_CONT && len >= sizeof(uint32_t)) {
                uint32_t cnt = 0u;
                if (fread(&cnt, sizeof(uint32_t), 1u, f) == 1u) {
                    uint16_t saved_partners[VF_CONT_MAX];
                    for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) saved_partners[i] = VF_CONT_NONE;
                    for (uint32_t i = 0u; i < cnt; ++i) {
                        vf_save_cont_rec_t rec;
                        if (fread(&rec, sizeof(rec), 1u, f) != 1u) break;
                        uint16_t nid = vf_cont_alloc(&g_cont, pack_blk_key(rec.wx, rec.wy, rec.wz),
                                                     rec.wx, rec.wy, rec.wz, rec.type, rec.slot_count,
                                                     rec.flags & VF_CONT_F_FACING_MASK);
                        if (nid < VF_CONT_MAX) {
                            g_cont.hdrs[nid].flags = (uint8_t)(rec.flags | VF_CONT_F_USED);
                            g_cont.hdrs[nid].u.furn.burn     = rec.burn;
                            g_cont.hdrs[nid].u.furn.burn_max = rec.burn_max;
                            g_cont.hdrs[nid].u.furn.cook     = rec.cook;
                            if (rec.type == VF_CONT_HOPPER) g_cont.hdrs[nid].u.hop.cooldown = rec.cooldown;
                            vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, nid);
                            if (sl && rec.slot_count > 0u) {
                                if (fread(sl, sizeof(vf_inv_slot_t), rec.slot_count, f) != rec.slot_count) break;
                            }
                            if (rec.old_id < VF_CONT_MAX) remap[rec.old_id] = nid;
                            saved_partners[nid] = rec.partner_id;
                            vf_cont_rebuild_masks(&g_cont, nid);
                            vf_cont_wake(&g_cont, nid);
                        } else if (rec.slot_count > 0u) {
                            fseek(f, (long)(rec.slot_count * sizeof(vf_inv_slot_t)), SEEK_CUR);
                        }
                    }
                    /* Remap double-chest partner_id via old_id -> new_id table */
                    for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) {
                        if (!(g_cont.hdrs[i].flags & VF_CONT_F_USED)) continue;
                        uint16_t old_p = saved_partners[i];
                        if (old_p < VF_CONT_MAX && remap[old_p] != VF_CONT_NONE) {
                            g_cont.hdrs[i].partner_id = remap[old_p];
                        }
                    }
                }
            } else if (tag == VF_TAG_ENDR && len >= sizeof(g_cont.ender_inv)) {
                if (fread(g_cont.ender_inv, sizeof(g_cont.ender_inv), 1u, f) != 1u) { /* ignore */ }
            } else if (tag == VF_TAG_SHLK && len >= sizeof(uint32_t)) {
                uint32_t bcnt = 0u;
                if (fread(&bcnt, sizeof(uint32_t), 1u, f) == 1u) {
                    for (uint32_t i = 0u; i < bcnt; ++i) {
                        uint8_t bid8 = 0u;
                        if (fread(&bid8, 1u, 1u, f) != 1u) break;
                        vf_inv_slot_t tmp[27];
                        if (fread(tmp, sizeof(vf_inv_slot_t), 27u, f) != 27u) break;
                        if (bid8 > 0u) {
                            g_cont.shulker_bags[bid8].used = 1u;
                            memcpy(g_cont.shulker_bags[bid8].slots, tmp, sizeof(tmp));
                        }
                    }
                }
            } else if (tag == VF_TAG_RDST && len >= sizeof(uint32_t)) {
                uint32_t rcnt = 0u;
                if (fread(&rcnt, sizeof(uint32_t), 1u, f) == 1u) {
                    has_rdst = 1;
                    for (uint32_t i = 0u; i < rcnt; ++i) {
                        vf_save_rdst_rec_t rec;
                        if (fread(&rec, sizeof(rec), 1u, f) != 1u) break;
                        uint16_t nid = vf_rs_find(&g_rs, 0u, rec.wx, rec.wy, rec.wz);
                        if (nid == VF_RS_NONE) {
                            nid = vf_rs_set_node(&g_rs, 0u, rec.wx, rec.wy, rec.wz, rec.kind, rec.facing, rec.param);
                        }
                        if (nid != VF_RS_NONE) {
                            g_rs.kind[nid]         = rec.kind;
                            g_rs.facing[nid]       = rec.facing;
                            g_rs.param[nid]        = rec.param;
                            g_rs.state[nid]        = rec.state;
                            g_rs.prev_state[nid]   = rec.state;
                            g_rs.net_val[nid]      = rec.state;
                            g_rs.pending_val[nid]  = rec.state;
                            g_rs.visual_power[nid] = rec.state;
                            g_rs.conn_mask[nid]    = rec.conn_mask;
                            g_rs.mirror[nid]       = rec.mirror;
                            g_rs.prev_clk[nid]     = rec.prev_clk;
                            g_rs.drum_id[nid]      = rec.drum_id;
                            if (rec.kind == VF_RS_KIND_LEVER) {
                                g_rs.ext_input[nid] = rec.state ? 15u : 0u;
                            } else if (rec.kind == VF_RS_KIND_IMU) {
                                g_rs.ext_input[nid] = rec.state;
                            } else if (rec.kind == VF_RS_KIND_DRUM && rec.drum_id < VF_BB_MAX_DRUMS) {
                                g_rs.port_slot[nid] = rec.drum_id;
                            } else if (rec.kind == VF_RS_KIND_HELM) {
                                (void)vf_rs_helm_alloc_slot(&g_rs, nid);
                            }
                        }
                    }
                    g_rs.dirty_graph = 1u;
                    vf_subspace_aero_init(); vf_subspace_coupler_init();
                }
            } else if (tag == VF_TAG_BABB && len >= sizeof(g_bb_cards) + sizeof(g_bb_drums)) {
                if (fread(&g_bb_cards, sizeof(g_bb_cards), 1u, f) == 1u &&
                    fread(&g_bb_drums, sizeof(g_bb_drums), 1u, f) == 1u) {
                    has_babb = 1;
                }
            } else if (tag == VF_TAG_FLUD && len >= sizeof(uint32_t)) {
                uint32_t flud_secs = 0u;
                uint16_t frle[4096];
                if (fread(&flud_secs, sizeof(uint32_t), 1u, f) == 1u) {
                    for (uint32_t i = 0u; i < flud_secs; ++i) {
                        int32_t coords[3];
                        uint32_t pairs = 0u;
                        if (fread(coords, sizeof(int32_t), 3u, f) != 3u) break;
                        if (fread(&pairs, sizeof(uint32_t), 1u, f) != 1u || pairs > 4096u) break;
                        if (fread(frle, sizeof(uint16_t), pairs, f) != pairs) break;
                        int32_t s = get_or_alloc_slot(coords[0], coords[1], coords[2]);
                        if (s < 0) continue;
                        stone_sec_t *sec = &g_secs[s];
                        if (!sec->fluid_lvl) sec->fluid_lvl = (uint8_t *)calloc(4096u, 1u);
                        if (!sec->fluid_lvl) continue;
                        sec->lava_count = 0u;
                        sec->lava_sum_x = 0u;
                        sec->lava_sum_y = 0u;
                        sec->lava_sum_z = 0u;
                        int32_t bx0 = coords[0] * 16, by0 = coords[1] * 16, bz0 = coords[2] * 16;
                        uint32_t pos = 0u;
                        for (uint32_t p = 0u; p < pairs && pos < 4096u; ++p) {
                            uint32_t run = (uint32_t)(frle[p] >> 8u);
                            uint8_t  val = (uint8_t)(frle[p] & 0xFFu);
                            for (uint32_t k = 0u; k < run && pos < 4096u; ++k) {
                                sec->fluid_lvl[pos] = val;
                                if (val != 0u) {
                                    uint32_t lx = pos & 15u, lz = (pos >> 4u) & 15u, ly = (pos >> 8u) & 15u;
                                    if (VF_FLUID_TYPE(val) == VF_FLUID_LAVA) {
                                        sec->lava_count++;
                                        sec->lava_sum_x += lx;
                                        sec->lava_sum_y += ly;
                                        sec->lava_sum_z += lz;
                                    }
                                    wake_fluid_voxel(bx0 + (int32_t)lx, by0 + (int32_t)ly, bz0 + (int32_t)lz, 0);
                                }
                                pos++;
                            }
                        }
                        sec->modified   = 1;
                        sec->dirty_mesh = 1;
                    }
                }
            } else if (tag == VF_TAG_TOOL && len >= sizeof(g_tool_pool)) {
                if (fread(&g_tool_pool, sizeof(g_tool_pool), 1u, f) == 1u) {
                    if (len >= sizeof(g_tool_pool) + 4u) {
                        uint32_t next_alloc32 = 1u;
                        if (fread(&next_alloc32, sizeof(uint32_t), 1u, f) == 1u &&
                            next_alloc32 >= 1u && next_alloc32 < VF_TOOL_POOL_CAP) {
                            g_tool_next_alloc = (uint8_t)next_alloc32;
                        }
                    }
                    resynth_all_tool_icons();
                }
            } else {
                (void)vf_load_bodies_v3_tag(f, tag, len, &bctx);
            }
            /* Forward-compatible seek: cleanly skips any unknown future chunk or trailing bytes */
            fseek(f, next_pos, SEEK_SET);
        }
        /* Flush any phantom observer pulses queued during block-by-block SECS load */
        for (uint32_t s = 0u; s < VF_RS_WHEEL_SLOTS; ++s) g_rs.wheel_head[s] = -1;
        for (uint32_t e = 0u; e + 1u < VF_RS_MAX_EVENTS; ++e) g_rs.events[e].next = (int16_t)(e + 1u);
        g_rs.events[VF_RS_MAX_EVENTS - 1u].next = -1;
        g_rs.ev_free_head = 0;
        /* Post-load sync: relink Babbage drums to restored Redstone node IDs & latched outputs */
        if (has_babb) {
            for (uint32_t d = 0u; d < VF_BB_MAX_DRUMS; ++d) {
                if (g_bb_drums.used[d]) {
                    memcpy(g_rs.port_out[d], g_bb_drums.out_port[d], VF_BB_PORT_STRIDE);
                }
            }
            if (has_rdst) {
                for (uint32_t i = 0u; i < VF_RS_MAX_NODES; ++i) {
                    if (g_rs.used[i] && g_rs.kind[i] == VF_RS_KIND_DRUM && g_rs.drum_id[i] < VF_BB_MAX_DRUMS) {
                        uint8_t d = g_rs.drum_id[i];
                        g_bb_drums.node_id[d] = (uint16_t)i;
                        g_rs.port_slot[i] = d;
                        uint8_t best_out = 0u;
                        for (int p = 0; p < 6; ++p) {
                            if (g_bb_drums.out_port[d][p] > best_out) best_out = g_bb_drums.out_port[d][p];
                        }
                        g_rs.net_val[i]      = best_out;
                        g_rs.pending_val[i]  = best_out;
                        g_rs.state[i]        = best_out;
                        g_rs.visual_power[i] = best_out;
                    }
                }
            }
            g_rs.dirty_graph = 1u;
        }
        vf_load_bodies_v3_finalize(&bctx);
        fclose(f);
        return;
    }

    if (hdr[0] != STONE_SAVE_MAGIC && hdr[0] != STONE_SAVE_MAGIC_V1) {
        fclose(f);
        return;
    }
    float px = 0, py = 2, pz = 0;
    if (fread(&px, sizeof(float), 1, f) == 1 &&
        fread(&py, sizeof(float), 1, f) == 1 &&
        fread(&pz, sizeof(float), 1, f) == 1) {
        g_phys.tiles[0].px[0] = px;
        g_phys.tiles[0].py[0] = py;
        g_phys.tiles[0].pz[0] = pz;
    }
    if (hdr[0] == STONE_SAVE_MAGIC) {
        int32_t sel32 = 0;
        if (fread(&sel32, sizeof(int32_t), 1, f) == 1 && sel32 >= 0 && sel32 < 9) g_selected = sel32;
        if (fread(g_inv, sizeof(g_inv), 1, f) != 1) { /* keep defaults on short read */ }
    }

    uint16_t rle[8192];
    uint32_t mod_cnt = hdr[1];
    for (uint32_t i = 0; i < mod_cnt; ++i) {
        int32_t coords[3];
        uint32_t rle_pairs = 0;
        if (fread(coords, sizeof(int32_t), 3, f) != 3) break;
        if (fread(&rle_pairs, sizeof(uint32_t), 1, f) != 1 || rle_pairs > 4096u) break;
        if (fread(rle, sizeof(uint16_t), rle_pairs * 2u, f) != rle_pairs * 2u) break;

        int32_t s = get_or_alloc_slot(coords[0], coords[1], coords[2]);
        if (s < 0) continue;
        int32_t bx0 = coords[0] * 16, by0 = coords[1] * 16, bz0 = coords[2] * 16;
        uint32_t pos = 0;
        for (uint32_t p = 0; p < rle_pairs && pos < 4096u; ++p) {
            uint16_t run = rle[p * 2u + 0u];
            uint16_t val = rle[p * 2u + 1u];
            int need_rs = (val != 0u && rs_kind_for_block(VF_CELL_ID(val)) != VF_RS_KIND_NONE);
            for (uint16_t k = 0; k < run && pos < 4096u; ++k) {
                uint32_t x = pos & 15u, z = (pos >> 4u) & 15u, y = (pos >> 8u) & 15u;
                sec_write_blk(&g_secs[s], x, y, z, val);
                if (need_rs) {
                    rs_sync_block_at(bx0 + (int32_t)x, by0 + (int32_t)y, bz0 + (int32_t)z, val);
                }
                pos++;
            }
        }
        g_secs[s].modified   = 1;
        g_secs[s].dirty_mesh = 1;
    }
    fclose(f);
}
