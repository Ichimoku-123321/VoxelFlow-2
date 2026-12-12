#include "vf_app_internal.h"
#include <string.h>

/* ============================================================================
 * VoxelFlow 8D-3.1 — VFS3 Persistence for 6-DOF Bodies (BODY/BSEC/BRST/CPLR/BCNT)
 *  - Pure C11 POD records with _Static_assert, zero hidden padding
 *  - Zero raw rs_node_id serialization: all links rebound by (body_id, x, y, z)
 * ============================================================================ */

typedef struct vf_vfs3_body {
    uint16_t bid;
    uint8_t  flags, parent_id, depth, joint_type, joint_axis, joint_mode;
    uint32_t block_count;
    float    pos[3], quat[4], vel[3], ang_vel[3], com[3];
    float    mass, inv_mass, inv_inertia[3];
    int32_t  min_b[3], max_b[3];
    float    pivot_parent[3], pivot_child[3], joint_angle, joint_target, joint_pos;
    uint16_t rs_node_bid, has_rs_node;
    int32_t  rs_nx, rs_ny, rs_nz;
} vf_vfs3_body_t;
_Static_assert(sizeof(vf_vfs3_body_t) == 172u, "vf_vfs3_body_t must be 172B");

typedef struct vf_vfs3_brst {
    uint16_t body_id;
    uint8_t  kind, facing, param, state, net_val, conn_mask;
    int32_t  wx, wy, wz;
    uint8_t  mirror, prev_clk, has_drum, drum_id;
    uint8_t  card_slot_id, _p[3];
} vf_vfs3_brst_t;
_Static_assert(sizeof(vf_vfs3_brst_t) == 28u, "vf_vfs3_brst_t must be 28B");

typedef struct vf_vfs3_bcnt {
    uint16_t body_id, old_id, partner_id, burn;
    uint16_t burn_max, cook, cooldown, _p;
    int32_t  wx, wy, wz;
    uint8_t  type, slot_count, flags, _p2;
} vf_vfs3_bcnt_t;
_Static_assert(sizeof(vf_vfs3_bcnt_t) == 32u, "vf_vfs3_bcnt_t must be 32B");

static void vfs3_patch_chunk_len(FILE *f, long hdr_pos, long body_start) {
    long end = ftell(f);
    uint32_t len = (uint32_t)(end - body_start);
    fseek(f, hdr_pos + (long)sizeof(uint32_t), SEEK_SET);
    fwrite(&len, sizeof(uint32_t), 1u, f);
    fseek(f, end, SEEK_SET);
}

void vf_save_bodies_v3(FILE *f) {
    /* 1. BODY */
    uint32_t body_cnt = 0u;
    for (uint16_t bid = 1u; bid < VF_BODY_MAX; ++bid) if (g_bodies.used[bid]) body_cnt++;
    if (body_cnt == 0u) return;

    {
        uint32_t len = (uint32_t)(sizeof(uint32_t) + body_cnt * sizeof(vf_vfs3_body_t));
        uint32_t hdr[2] = { VF_TAG_BODY, len };
        fwrite(hdr, sizeof(uint32_t), 2u, f);
        fwrite(&body_cnt, sizeof(uint32_t), 1u, f);
        for (uint16_t bid = 1u; bid < VF_BODY_MAX; ++bid) {
            if (!g_bodies.used[bid]) continue;
            vf_vfs3_body_t r;
            memset(&r, 0, sizeof(r));
            r.bid = bid; r.flags = g_bodies.flags[bid]; r.parent_id = g_bodies.parent_id[bid];
            r.depth = g_bodies.depth[bid]; r.joint_type = g_bodies.joint_type[bid];
            r.joint_axis = g_bodies.joint_axis[bid]; r.joint_mode = g_bodies.joint_mode[bid];
            r.block_count = g_bodies.block_count[bid];
            memcpy(r.pos, g_bodies.pos[bid], 12u); memcpy(r.quat, g_bodies.quat[bid], 16u);
            memcpy(r.vel, g_bodies.vel[bid], 12u); memcpy(r.ang_vel, g_bodies.ang_vel[bid], 12u);
            memcpy(r.com, g_bodies.com[bid], 12u);
            r.mass = g_bodies.mass[bid]; r.inv_mass = g_bodies.inv_mass[bid];
            memcpy(r.inv_inertia, g_bodies.inv_inertia[bid], 12u);
            memcpy(r.min_b, g_bodies.min_b[bid], 12u); memcpy(r.max_b, g_bodies.max_b[bid], 12u);
            memcpy(r.pivot_parent, g_bodies.pivot_parent[bid], 12u);
            memcpy(r.pivot_child, g_bodies.pivot_child[bid], 12u);
            r.joint_angle = g_bodies.joint_angle[bid];
            r.joint_target = g_bodies.joint_target[bid];
            r.joint_pos = g_bodies.joint_pos[bid];
            uint16_t nid = g_bodies.rs_node_id[bid];
            if (nid < VF_RS_MAX_NODES && g_rs.used[nid]) {
                r.has_rs_node = 1u; r.rs_node_bid = g_rs.body_id[nid];
                r.rs_nx = g_rs.wx[nid]; r.rs_ny = g_rs.wy[nid]; r.rs_nz = g_rs.wz[nid];
            }
            fwrite(&r, sizeof(r), 1u, f);
        }
    }

    /* 2. BSEC (subspace sections with body_id > 0) */
    uint32_t bsec_cnt = 0u;
    for (uint32_t i = 0u; i < g_sec_cnt; ++i) {
        uint16_t bid = g_secs[i].body_id;
        if (bid > 0u && bid < VF_BODY_MAX && g_bodies.used[bid] && g_secs[i].blk_data) bsec_cnt++;
    }
    if (bsec_cnt > 0u) {
        uint32_t shdr[2] = { VF_TAG_BSEC, 0u };
        long hdr_pos = ftell(f);
        fwrite(shdr, sizeof(uint32_t), 2u, f);
        long body_start = ftell(f);
        fwrite(&bsec_cnt, sizeof(uint32_t), 1u, f);
        uint16_t rle[8192];
        for (uint32_t i = 0u; i < g_sec_cnt; ++i) {
            uint16_t bid = g_secs[i].body_id;
            if (bid == 0u || bid >= VF_BODY_MAX || !g_bodies.used[bid] || !g_secs[i].blk_data) continue;
            uint16_t bh[2] = { bid, 0u };
            int32_t coords[3] = { g_secs[i].sx, g_secs[i].sy, g_secs[i].sz };
            fwrite(bh, sizeof(uint16_t), 2u, f);
            fwrite(coords, sizeof(int32_t), 3u, f);
            uint32_t rle_pairs = 0u, pos = 0u;
            while (pos < 4096u) {
                uint16_t val = sec_read_blk(&g_secs[i], pos), run = 1u;
                while (pos + run < 4096u && sec_read_blk(&g_secs[i], pos + run) == val && run < 4096u) run++;
                rle[rle_pairs * 2u + 0u] = run;
                rle[rle_pairs * 2u + 1u] = val;
                rle_pairs++; pos += run;
            }
            fwrite(&rle_pairs, sizeof(uint32_t), 1u, f);
            fwrite(rle, sizeof(uint16_t), rle_pairs * 2u, f);
        }
        vfs3_patch_chunk_len(f, hdr_pos, body_start);
    }

    /* 3. BRST (redstone nodes on body_id > 0) */
    uint32_t brst_cnt = 0u;
    for (uint32_t i = 0u; i < VF_RS_MAX_NODES; ++i) if (g_rs.used[i] && g_rs.body_id[i] > 0u) brst_cnt++;
    if (brst_cnt > 0u) {
        uint32_t len = (uint32_t)(sizeof(uint32_t) + brst_cnt * sizeof(vf_vfs3_brst_t));
        uint32_t hdr[2] = { VF_TAG_BRST, len };
        fwrite(hdr, sizeof(uint32_t), 2u, f);
        fwrite(&brst_cnt, sizeof(uint32_t), 1u, f);
        for (uint32_t i = 0u; i < VF_RS_MAX_NODES; ++i) {
            if (!g_rs.used[i] || g_rs.body_id[i] == 0u) continue;
            vf_vfs3_brst_t r;
            memset(&r, 0, sizeof(r));
            r.body_id = g_rs.body_id[i]; r.kind = g_rs.kind[i]; r.facing = g_rs.facing[i];
            r.param = g_rs.param[i]; r.state = g_rs.state[i]; r.net_val = g_rs.net_val[i];
            r.conn_mask = g_rs.conn_mask[i];
            r.wx = g_rs.wx[i]; r.wy = g_rs.wy[i]; r.wz = g_rs.wz[i];
            r.mirror = g_rs.mirror[i]; r.prev_clk = g_rs.prev_clk[i];
            if (r.kind == VF_RS_KIND_DRUM && g_rs.drum_id[i] < VF_BB_MAX_DRUMS) {
                r.has_drum = 1u; r.drum_id = g_rs.drum_id[i];
                r.card_slot_id = g_bb_drums.card_id[r.drum_id];
            }
            fwrite(&r, sizeof(r), 1u, f);
        }
    }

    /* 4. CPLR (active couplers exported by node coordinates) */
    vf_coupler_save_rec_t cplrs[64];
    uint32_t cplr_cnt = vf_coupler_export(cplrs, 64u);
    if (cplr_cnt > 0u) {
        uint32_t len = (uint32_t)(sizeof(uint32_t) + cplr_cnt * sizeof(vf_coupler_save_rec_t));
        uint32_t hdr[2] = { VF_TAG_CPLR, len };
        fwrite(hdr, sizeof(uint32_t), 2u, f);
        fwrite(&cplr_cnt, sizeof(uint32_t), 1u, f);
        fwrite(cplrs, sizeof(vf_coupler_save_rec_t), cplr_cnt, f);
    }

    /* 5. BCNT (containers on body_id > 0) */
    uint32_t bcnt_cnt = 0u;
    for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) {
        if ((g_cont.hdrs[i].flags & VF_CONT_F_USED) && g_cont.body_id[i] > 0u) bcnt_cnt++;
    }
    if (bcnt_cnt > 0u) {
        uint32_t hdr[2] = { VF_TAG_BCNT, 0u };
        long hdr_pos = ftell(f);
        fwrite(hdr, sizeof(uint32_t), 2u, f);
        long body_start = ftell(f);
        fwrite(&bcnt_cnt, sizeof(uint32_t), 1u, f);
        for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) {
            const vf_container_t *c = &g_cont.hdrs[i];
            if (!(c->flags & VF_CONT_F_USED) || g_cont.body_id[i] == 0u) continue;
            vf_vfs3_bcnt_t r;
            memset(&r, 0, sizeof(r));
            r.body_id = g_cont.body_id[i]; r.old_id = (uint16_t)i; r.partner_id = c->partner_id;
            r.burn = c->u.furn.burn; r.burn_max = c->u.furn.burn_max;
            r.cook = c->u.furn.cook; r.cooldown = c->u.hop.cooldown;
            r.wx = g_cont.wx[i]; r.wy = g_cont.wy[i]; r.wz = g_cont.wz[i];
            r.type = c->type; r.slot_count = c->slot_count; r.flags = c->flags;
            fwrite(&r, sizeof(r), 1u, f);
            vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, (uint16_t)i);
            if (sl && c->slot_count > 0u) fwrite(sl, sizeof(vf_inv_slot_t), c->slot_count, f);
        }
        vfs3_patch_chunk_len(f, hdr_pos, body_start);
    }
}

int vf_load_bodies_v3_tag(FILE *f, uint32_t tag, uint32_t len, vf_body_load_ctx_t *ctx) {
    if (tag == VF_TAG_BODY && len >= sizeof(uint32_t)) {
        uint32_t cnt = 0u;
        if (fread(&cnt, sizeof(uint32_t), 1u, f) != 1u) return 1;
        vf_body_init();
        ctx->has_bodies = 1;
        for (uint32_t i = 0u; i < cnt; ++i) {
            vf_vfs3_body_t r;
            if (fread(&r, sizeof(r), 1u, f) != 1u) break;
            if (r.bid == 0u || r.bid >= VF_BODY_MAX) continue;
            uint16_t bid = r.bid;
            g_bodies.used[bid] = 1u; g_bodies.flags[bid] = r.flags;
            g_bodies.parent_id[bid] = r.parent_id; g_bodies.depth[bid] = r.depth;
            g_bodies.joint_type[bid] = r.joint_type; g_bodies.joint_axis[bid] = r.joint_axis;
            g_bodies.joint_mode[bid] = r.joint_mode; g_bodies.block_count[bid] = r.block_count;
            memcpy(g_bodies.pos[bid], r.pos, 12u); memcpy(g_bodies.prev_pos[bid], r.pos, 12u);
            memcpy(g_bodies.quat[bid], r.quat, 16u); memcpy(g_bodies.prev_quat[bid], r.quat, 16u);
            memcpy(g_bodies.vel[bid], r.vel, 12u); memcpy(g_bodies.ang_vel[bid], r.ang_vel, 12u);
            memcpy(g_bodies.com[bid], r.com, 12u);
            g_bodies.mass[bid] = r.mass; g_bodies.inv_mass[bid] = r.inv_mass;
            memcpy(g_bodies.inv_inertia[bid], r.inv_inertia, 12u);
            memcpy(g_bodies.min_b[bid], r.min_b, 12u); memcpy(g_bodies.max_b[bid], r.max_b, 12u);
            memcpy(g_bodies.pivot_parent[bid], r.pivot_parent, 12u);
            memcpy(g_bodies.pivot_child[bid], r.pivot_child, 12u);
            g_bodies.joint_angle[bid] = r.joint_angle;
            g_bodies.joint_target[bid] = r.joint_target;
            g_bodies.joint_pos[bid] = r.joint_pos;
            memset(g_bodies.force_acc[bid], 0, 12u); memset(g_bodies.torque_acc[bid], 0, 12u);
            g_bodies.rs_node_id[bid] = VF_RS_NONE;
            ctx->has_rs[bid] = r.has_rs_node; ctx->rs_bid[bid] = r.rs_node_bid;
            ctx->rs_x[bid] = r.rs_nx; ctx->rs_y[bid] = r.rs_ny; ctx->rs_z[bid] = r.rs_nz;
        }
        return 1;
    }
    if (tag == VF_TAG_BSEC && len >= sizeof(uint32_t)) {
        uint32_t cnt = 0u;
        uint16_t rle[8192];
        if (fread(&cnt, sizeof(uint32_t), 1u, f) != 1u) return 1;
        for (uint32_t i = 0u; i < cnt; ++i) {
            uint16_t bh[2];
            int32_t coords[3];
            uint32_t rle_pairs = 0u;
            if (fread(bh, sizeof(uint16_t), 2u, f) != 2u) break;
            if (fread(coords, sizeof(int32_t), 3u, f) != 3u) break;
            if (fread(&rle_pairs, sizeof(uint32_t), 1u, f) != 1u || rle_pairs > 4096u) break;
            if (fread(rle, sizeof(uint16_t), rle_pairs * 2u, f) != rle_pairs * 2u) break;
            uint16_t bid = bh[0];
            if (bid == 0u || bid >= VF_BODY_MAX || !g_bodies.used[bid]) continue;
            int32_t s = get_or_alloc_slot_body(bid, coords[0], coords[1], coords[2]);
            if (s < 0) continue;
            uint32_t pos = 0u;
            for (uint32_t p = 0u; p < rle_pairs && pos < 4096u; ++p) {
                uint16_t run = rle[p * 2u + 0u], val = rle[p * 2u + 1u];
                for (uint16_t k = 0u; k < run && pos < 4096u; ++k) {
                    sec_write_blk(&g_secs[s], pos & 15u, (pos >> 8u) & 15u, (pos >> 4u) & 15u, val);
                    pos++;
                }
            }
            g_secs[s].modified = 1; g_secs[s].dirty_light = 1; g_secs[s].dirty_mesh = 1;
        }
        return 1;
    }
    if (tag == VF_TAG_BRST && len >= sizeof(uint32_t)) {
        uint32_t cnt = 0u;
        if (fread(&cnt, sizeof(uint32_t), 1u, f) != 1u) return 1;
        for (uint32_t i = 0u; i < cnt; ++i) {
            vf_vfs3_brst_t r;
            if (fread(&r, sizeof(r), 1u, f) != 1u) break;
            if (r.body_id == 0u || r.body_id >= VF_BODY_MAX || !g_bodies.used[r.body_id]) continue;
            uint16_t nid = vf_rs_set_node(&g_rs, r.body_id, r.wx, r.wy, r.wz, r.kind, r.facing, r.param);
            if (nid == VF_RS_NONE) continue;
            g_rs.state[nid] = r.state; g_rs.prev_state[nid] = r.state;
            g_rs.net_val[nid] = r.net_val; g_rs.pending_val[nid] = r.net_val;
            g_rs.visual_power[nid] = r.net_val; g_rs.conn_mask[nid] = r.conn_mask;
            g_rs.mirror[nid] = r.mirror; g_rs.prev_clk[nid] = r.prev_clk;
            if (r.kind == VF_RS_KIND_LEVER) g_rs.ext_input[nid] = r.state ? 15u : 0u;
            else if (r.kind == VF_RS_KIND_IMU) g_rs.ext_input[nid] = r.state;
            else if (r.kind == VF_RS_KIND_HELM) (void)vf_rs_helm_alloc_slot(&g_rs, nid);
            else if (r.kind == VF_RS_KIND_DRUM && r.has_drum && r.drum_id < VF_BB_MAX_DRUMS) {
                g_rs.drum_id[nid] = r.drum_id; g_rs.port_slot[nid] = r.drum_id;
                g_bb_drums.used[r.drum_id] = 1u; g_bb_drums.node_id[r.drum_id] = nid;
                if (r.card_slot_id > 0u) g_bb_drums.card_id[r.drum_id] = r.card_slot_id;
            }
        }
        g_rs.dirty_graph = 1u;
        return 1;
    }
    if (tag == VF_TAG_CPLR && len >= sizeof(uint32_t)) {
        uint32_t cnt = 0u;
        if (fread(&cnt, sizeof(uint32_t), 1u, f) != 1u) return 1;
        if (cnt > 64u) cnt = 64u;
        ctx->cplr_cnt = (uint32_t)fread(ctx->cplrs, sizeof(vf_coupler_save_rec_t), cnt, f);
        return 1;
    }
    if (tag == VF_TAG_BCNT && len >= sizeof(uint32_t)) {
        uint32_t cnt = 0u;
        if (fread(&cnt, sizeof(uint32_t), 1u, f) != 1u) return 1;
        uint16_t remap[VF_CONT_MAX], saved_p[VF_CONT_MAX];
        for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) { remap[i] = VF_CONT_NONE; saved_p[i] = VF_CONT_NONE; }
        for (uint32_t i = 0u; i < cnt; ++i) {
            vf_vfs3_bcnt_t r;
            if (fread(&r, sizeof(r), 1u, f) != 1u) break;
            uint16_t nid = VF_CONT_NONE;
            if (r.body_id > 0u && r.body_id < VF_BODY_MAX && g_bodies.used[r.body_id]) {
                nid = vf_cont_alloc_body(&g_cont, r.body_id, r.wx, r.wy, r.wz,
                                         r.type, r.slot_count, r.flags & VF_CONT_F_FACING_MASK);
            }
            if (nid < VF_CONT_MAX) {
                g_cont.hdrs[nid].flags = (uint8_t)(r.flags | VF_CONT_F_USED);
                g_cont.hdrs[nid].u.furn.burn = r.burn; g_cont.hdrs[nid].u.furn.burn_max = r.burn_max;
                g_cont.hdrs[nid].u.furn.cook = r.cook;
                if (r.type == VF_CONT_HOPPER) g_cont.hdrs[nid].u.hop.cooldown = r.cooldown;
                vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, nid);
                if (sl && r.slot_count > 0u && fread(sl, sizeof(vf_inv_slot_t), r.slot_count, f) != r.slot_count) break;
                if (r.old_id < VF_CONT_MAX) remap[r.old_id] = nid;
                saved_p[nid] = r.partner_id;
                vf_cont_rebuild_masks(&g_cont, nid);
                vf_cont_wake(&g_cont, nid);
            } else if (r.slot_count > 0u) {
                fseek(f, (long)(r.slot_count * sizeof(vf_inv_slot_t)), SEEK_CUR);
            }
        }
        for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) {
            if ((g_cont.hdrs[i].flags & VF_CONT_F_USED) && saved_p[i] < VF_CONT_MAX && remap[saved_p[i]] != VF_CONT_NONE) {
                g_cont.hdrs[i].partner_id = remap[saved_p[i]];
            }
        }
        return 1;
    }
    return 0;
}

void vf_load_bodies_v3_finalize(vf_body_load_ctx_t *ctx) {
    if (!ctx || !ctx->has_bodies) return;
    for (uint16_t bid = 1u; bid < VF_BODY_MAX; ++bid) {
        if (!g_bodies.used[bid] || !ctx->has_rs[bid]) continue;
        g_bodies.rs_node_id[bid] = vf_rs_find(&g_rs, ctx->rs_bid[bid], ctx->rs_x[bid], ctx->rs_y[bid], ctx->rs_z[bid]);
    }
    if (ctx->cplr_cnt > 0u) vf_coupler_import(ctx->cplrs, ctx->cplr_cnt);
    vf_subspace_aero_init();
    g_rs.dirty_graph = 1u;
}
