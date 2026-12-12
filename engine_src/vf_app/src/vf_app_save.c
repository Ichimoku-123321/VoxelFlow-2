#include "vf_app_internal.h"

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

    /* Chunk 2: SECS (world 0 only; ship sections saved in BSEC) */
    uint32_t mod_cnt = 0u;
    for (uint32_t i = 0; i < g_sec_cnt; ++i) {
        if (g_secs[i].body_id == 0u && g_secs[i].modified && g_secs[i].blk_data) mod_cnt++;
    }
    uint32_t sec_hdr[2] = { VF_TAG_SECS, 0u };
    long sec_hdr_pos = ftell(f);
    fwrite(sec_hdr, sizeof(uint32_t), 2u, f);
    long sec_body_start = ftell(f);
    fwrite(&mod_cnt, sizeof(uint32_t), 1u, f);
    uint16_t rle[8192];
    for (uint32_t i = 0; i < g_sec_cnt; ++i) {
        if (g_secs[i].body_id != 0u || !g_secs[i].modified || !g_secs[i].blk_data) continue;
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

    /* Chunk 3: CONT (world 0 containers only; ship containers saved in BCNT) */
    uint32_t cont_cnt = 0u;
    for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) {
        if ((g_cont.hdrs[i].flags & VF_CONT_F_USED) && g_cont.body_id[i] == 0u) cont_cnt++;
    }
    if (cont_cnt > 0u) {
        uint32_t chdr[2] = { VF_TAG_CONT, 0u };
        long chdr_pos = ftell(f);
        fwrite(chdr, sizeof(uint32_t), 2u, f);
        long cbody_start = ftell(f);
        fwrite(&cont_cnt, sizeof(uint32_t), 1u, f);
        for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) {
            const vf_container_t *c = &g_cont.hdrs[i];
            if (!(c->flags & VF_CONT_F_USED) || g_cont.body_id[i] != 0u) continue;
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

    /* Chunk 6: RDST (world 0 redstone nodes only; ship nodes saved in BRST) */
    uint32_t rs_cnt = 0u;
    for (uint32_t i = 0u; i < VF_RS_MAX_NODES; ++i) {
        if (g_rs.used[i] && g_rs.body_id[i] == 0u) rs_cnt++;
    }
    if (rs_cnt > 0u) {
        uint32_t rlen = (uint32_t)(sizeof(uint32_t) + rs_cnt * sizeof(vf_save_rdst_rec_t));
        uint32_t rhdr[2] = { VF_TAG_RDST, rlen };
        fwrite(rhdr, sizeof(uint32_t), 2u, f);
        fwrite(&rs_cnt, sizeof(uint32_t), 1u, f);
        for (uint32_t i = 0u; i < VF_RS_MAX_NODES; ++i) {
            if (!g_rs.used[i] || g_rs.body_id[i] != 0u) continue;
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

    /* Chunk 8: FLUD (world 0 fluid_lvl RLE: uint16_t pair = (run8 << 8) | fval8) */
    uint32_t flud_secs = 0u;
    for (uint32_t i = 0u; i < g_sec_cnt; ++i) {
        if (g_secs[i].body_id != 0u || !g_secs[i].fluid_lvl) continue;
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
            if (g_secs[i].body_id != 0u || !fl) continue;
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

    /* Chunks 10..14: 6-DOF Subspace Bodies (BODY/BSEC/BRST/CPLR/BCNT) */
    vf_save_bodies_v3(f);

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
