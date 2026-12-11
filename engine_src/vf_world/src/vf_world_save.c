#include "vf_world_internal.h"

typedef struct vf_save_plyr_chunk {
    float         px, py, pz;
    int32_t       sel32;
    vf_inv_slot_t inv[36];
} vf_save_plyr_chunk_t;

typedef struct vf_save_cont_rec {
    uint16_t old_id, partner_id;
    uint16_t burn, burn_max, cook, cooldown;
    int32_t  wx, wy, wz;
    uint8_t  type, slot_count, flags, pad;
} vf_save_cont_rec_t;

typedef struct vf_save_rdst_rec {
    int32_t  wx, wy, wz;
    uint8_t  kind, facing, param, state;
    uint8_t  conn_mask, mirror, prev_clk, drum_id;
} vf_save_rdst_rec_t;

void vf_stone_save(void) {
    if (!g_inited || !g_dirty_disk) return;
    char tmp_path[528];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", g_save_path);
    FILE *f = fopen(tmp_path, "wb");
    if (!f) return;

    uint32_t hdr[2] = { VF_SAVE_MAGIC_V3, 3u };
    fwrite(hdr, sizeof(uint32_t), 2u, f);

    /* Chunk 1: PLYR */
    vf_save_plyr_chunk_t plyr;
    plyr.px = g_phys.tiles[0].px[0];
    plyr.py = g_phys.tiles[0].py[0];
    plyr.pz = g_phys.tiles[0].pz[0];
    plyr.sel32 = (int32_t)g_selected;
    memcpy(plyr.inv, g_inv, sizeof(g_inv));
    vf_tlv_write_chunk(f, VF_TAG_PLYR, &plyr, (uint32_t)sizeof(plyr));

    /* Chunk 2: SECS (patch length after streaming RLE sections) */
    uint32_t mod_cnt = 0u;
    for (uint32_t i = 0; i < g_sec_cnt; ++i) {
        if (g_secs[i].modified && g_secs[i].blk_data) mod_cnt++;
    }
    uint32_t sec_hdr[2] = { VF_TAG_SECS, 0u };
    long sec_hdr_pos = ftell(f);
    fwrite(sec_hdr, sizeof(uint32_t), 2u, f);
    long sec_body_start = ftell(f);
    fwrite(&mod_cnt, sizeof(uint32_t), 1u, f);
    uint16_t rle[8192];
    for (uint32_t i = 0; i < g_sec_cnt; ++i) {
        if (!g_secs[i].modified || !g_secs[i].blk_data) continue;
        int32_t coords[3] = { g_secs[i].sx, g_secs[i].sy, g_secs[i].sz };
        fwrite(coords, sizeof(int32_t), 3u, f);
        uint32_t rle_pairs = 0u, pos = 0u;
        while (pos < 4096u) {
            uint16_t val = sec_read_blk(&g_secs[i], pos);
            uint16_t run = 1u;
            while (pos + run < 4096u && sec_read_blk(&g_secs[i], pos + run) == val && run < 4096u) run++;
            rle[rle_pairs * 2u + 0u] = run;
            rle[rle_pairs * 2u + 1u] = val;
            rle_pairs++;
            pos += run;
        }
        fwrite(&rle_pairs, sizeof(uint32_t), 1u, f);
        fwrite(rle, sizeof(uint16_t), rle_pairs * 2u, f);
    }
    long sec_end = ftell(f);
    uint32_t sec_len = (uint32_t)(sec_end - sec_body_start);
    fseek(f, sec_hdr_pos + (long)sizeof(uint32_t), SEEK_SET);
    fwrite(&sec_len, sizeof(uint32_t), 1u, f);
    fseek(f, sec_end, SEEK_SET);

    /* Chunk 3: CONT (only active containers; masks/hash/tickers rebuilt on load) */
    uint32_t cont_cnt = 0u;
    for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) {
        if (g_cont.hdrs[i].flags & VF_CONT_F_USED) cont_cnt++;
    }
    if (cont_cnt > 0u) {
        uint32_t chdr[2] = { VF_TAG_CONT, 0u };
        long chdr_pos = ftell(f);
        fwrite(chdr, sizeof(uint32_t), 2u, f);
        long cbody_start = ftell(f);
        fwrite(&cont_cnt, sizeof(uint32_t), 1u, f);
        for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) {
            const vf_container_t *c = &g_cont.hdrs[i];
            if (!(c->flags & VF_CONT_F_USED)) continue;
            vf_save_cont_rec_t rec;
            memset(&rec, 0, sizeof(rec));
            rec.old_id     = (uint16_t)i;
            rec.partner_id = c->partner_id;
            rec.burn       = c->u.furn.burn;
            rec.burn_max   = c->u.furn.burn_max;
            rec.cook       = c->u.furn.cook;
            rec.cooldown   = c->u.hop.cooldown;
            rec.wx         = g_cont.wx[i];
            rec.wy         = g_cont.wy[i];
            rec.wz         = g_cont.wz[i];
            rec.type       = c->type;
            rec.slot_count = c->slot_count;
            rec.flags      = c->flags;
            fwrite(&rec, sizeof(rec), 1u, f);
            vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, (uint16_t)i);
            if (sl && c->slot_count > 0u) fwrite(sl, sizeof(vf_inv_slot_t), c->slot_count, f);
        }
        long cend = ftell(f);
        uint32_t clen = (uint32_t)(cend - cbody_start);
        fseek(f, chdr_pos + (long)sizeof(uint32_t), SEEK_SET);
        fwrite(&clen, sizeof(uint32_t), 1u, f);
        fseek(f, cend, SEEK_SET);
    }

    /* Chunk 4: ENDR (player Ender Chest 27 slots) */
    vf_tlv_write_chunk(f, VF_TAG_ENDR, g_cont.ender_inv, (uint32_t)sizeof(g_cont.ender_inv));

    /* Chunk 5: SHLK (active Shulker Bags) */
    uint32_t bag_cnt = 0u;
    for (uint32_t b = 1u; b < VF_SHULKER_BAG_CAP; ++b) if (g_cont.shulker_bags[b].used) bag_cnt++;
    if (bag_cnt > 0u) {
        uint32_t blen = (uint32_t)(sizeof(uint32_t) + bag_cnt * (1u + sizeof(vf_inv_slot_t) * 27u));
        uint32_t bhdr[2] = { VF_TAG_SHLK, blen };
        fwrite(bhdr, sizeof(uint32_t), 2u, f);
        fwrite(&bag_cnt, sizeof(uint32_t), 1u, f);
        for (uint32_t b = 1u; b < VF_SHULKER_BAG_CAP; ++b) {
            if (!g_cont.shulker_bags[b].used) continue;
            uint8_t bid8 = (uint8_t)b;
            fwrite(&bid8, 1u, 1u, f);
            fwrite(g_cont.shulker_bags[b].slots, sizeof(vf_inv_slot_t), 27u, f);
        }
    }

    /* Chunk 6: RDST (8A/8B Redstone node state: param/conn_mask/mirror/state/prev_clk/drum_id) */
    uint32_t rs_cnt = 0u;
    for (uint32_t i = 0u; i < VF_RS_MAX_NODES; ++i) {
        if (g_rs.used[i]) rs_cnt++;
    }
    if (rs_cnt > 0u) {
        uint32_t rlen = (uint32_t)(sizeof(uint32_t) + rs_cnt * sizeof(vf_save_rdst_rec_t));
        uint32_t rhdr[2] = { VF_TAG_RDST, rlen };
        fwrite(rhdr, sizeof(uint32_t), 2u, f);
        fwrite(&rs_cnt, sizeof(uint32_t), 1u, f);
        for (uint32_t i = 0u; i < VF_RS_MAX_NODES; ++i) {
            if (!g_rs.used[i]) continue;
            vf_save_rdst_rec_t rec;
            rec.wx        = g_rs.wx[i];
            rec.wy        = g_rs.wy[i];
            rec.wz        = g_rs.wz[i];
            rec.kind      = g_rs.kind[i];
            rec.facing    = g_rs.facing[i];
            rec.param     = g_rs.param[i];
            rec.state     = g_rs.state[i];
            rec.conn_mask = g_rs.conn_mask[i];
            rec.mirror    = g_rs.mirror[i];
            rec.prev_clk  = g_rs.prev_clk[i];
            rec.drum_id   = g_rs.drum_id[i];
            fwrite(&rec, sizeof(rec), 1u, f);
        }
    }

    /* Chunk 7: BABB (8B Babbage Punchcards & Drums pools - flat POD SoA) */
    uint32_t bb_used = 0u;
    for (uint32_t i = 1u; i < VF_BB_CARD_POOL_CAP; ++i) if (g_bb_cards.used[i]) { bb_used = 1u; break; }
    if (!bb_used) {
        for (uint32_t i = 0u; i < VF_BB_MAX_DRUMS; ++i) if (g_bb_drums.used[i]) { bb_used = 1u; break; }
    }
    if (bb_used) {
        uint32_t bblen = (uint32_t)(sizeof(g_bb_cards) + sizeof(g_bb_drums));
        uint32_t bbhdr[2] = { VF_TAG_BABB, bblen };
        fwrite(bbhdr, sizeof(uint32_t), 2u, f);
        fwrite(&g_bb_cards, sizeof(g_bb_cards), 1u, f);
        fwrite(&g_bb_drums, sizeof(g_bb_drums), 1u, f);
    }

    /* Chunk 8: FLUD (7/20 per-section fluid_lvl RLE: uint16_t pair = (run8 << 8) | fval8) */
    uint32_t flud_secs = 0u;
    for (uint32_t i = 0u; i < g_sec_cnt; ++i) {
        if (!g_secs[i].fluid_lvl) continue;
        int any = 0;
        for (uint32_t k = 0u; k < 4096u; ++k) {
            if (g_secs[i].fluid_lvl[k] != 0u) { any = 1; break; }
        }
        if (any) flud_secs++;
    }
    if (flud_secs > 0u) {
        uint32_t fhdr[2] = { VF_TAG_FLUD, 0u };
        long fhdr_pos = ftell(f);
        fwrite(fhdr, sizeof(uint32_t), 2u, f);
        long fbody_start = ftell(f);
        fwrite(&flud_secs, sizeof(uint32_t), 1u, f);
        uint16_t frle[4096];
        for (uint32_t i = 0u; i < g_sec_cnt; ++i) {
            const uint8_t *fl = g_secs[i].fluid_lvl;
            if (!fl) continue;
            int any = 0;
            for (uint32_t k = 0u; k < 4096u; ++k) if (fl[k] != 0u) { any = 1; break; }
            if (!any) continue;
            int32_t coords[3] = { g_secs[i].sx, g_secs[i].sy, g_secs[i].sz };
            fwrite(coords, sizeof(int32_t), 3u, f);
            uint32_t pairs = 0u, pos = 0u;
            while (pos < 4096u) {
                uint8_t val = fl[pos];
                uint32_t run = 1u;
                while (pos + run < 4096u && fl[pos + run] == val && run < 255u) run++;
                frle[pairs++] = (uint16_t)((run << 8u) | (uint32_t)val);
                pos += run;
            }
            fwrite(&pairs, sizeof(uint32_t), 1u, f);
            fwrite(frle, sizeof(uint16_t), pairs, f);
        }
        long fend = ftell(f);
        uint32_t flen = (uint32_t)(fend - fbody_start);
        fseek(f, fhdr_pos + (long)sizeof(uint32_t), SEEK_SET);
        fwrite(&flen, sizeof(uint32_t), 1u, f);
        fseek(f, fend, SEEK_SET);
    }

    /* Chunk 9: TOOL (9/20 g_tool_pool alloy instances + next_alloc cursor) */
    uint32_t tool_used = 0u;
    for (uint32_t i = 1u; i < VF_TOOL_POOL_CAP; ++i) {
        if (g_tool_pool.used[i]) { tool_used = 1u; break; }
    }
    if (tool_used) {
        uint32_t tlen = (uint32_t)(sizeof(g_tool_pool) + 4u);
        uint32_t thdr_w[2] = { VF_TAG_TOOL, tlen };
        uint32_t next_alloc32 = (uint32_t)g_tool_next_alloc;
        fwrite(thdr_w, sizeof(uint32_t), 2u, f);
        fwrite(&g_tool_pool, sizeof(g_tool_pool), 1u, f);
        fwrite(&next_alloc32, sizeof(uint32_t), 1u, f);
    }

    /* Sentinel: END! */
    vf_tlv_write_chunk(f, VF_TAG_END, NULL, 0u);

    int write_err = ferror(f);
    if (fclose(f) != 0 || write_err) {
        remove(tmp_path);
        return;
    }
    rename(tmp_path, g_save_path);
    g_dirty_disk = 0;
    printf("[VoxelFlow][Save] Saved VFS3 TLV (%u secs, %u conts, %u shulkers, %u rs, babb=%u, flud=%u, tool=%u) -> %s\n",
           mod_cnt, cont_cnt, bag_cnt, rs_cnt, bb_used, flud_secs, tool_used, g_save_path);
    fflush(stdout);
}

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
                            }
                        }
                    }
                    g_rs.dirty_graph = 1u;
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
                    memcpy(g_rs.drum_port_out[d], g_bb_drums.out_port[d], VF_BB_PORT_STRIDE);
                }
            }
            if (has_rdst) {
                for (uint32_t i = 0u; i < VF_RS_MAX_NODES; ++i) {
                    if (g_rs.used[i] && g_rs.kind[i] == VF_RS_KIND_DRUM && g_rs.drum_id[i] < VF_BB_MAX_DRUMS) {
                        uint8_t d = g_rs.drum_id[i];
                        g_bb_drums.node_id[d] = (uint16_t)i;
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
