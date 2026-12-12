#include "vf_physics_internal.h"

/* ============================================================================
 * VoxelFlow 8D-2 — Magnetic Coupler & Auto-Bridges (vf_rs_bridge_t)
 *  - Pure C11 DOD, 64-slot SoA coupler lock pool, zero heap allocs
 *  - Rigid body-to-body docking (dist <= 1.35, dot < -0.5) & world-0 docking
 *  - Strict directional bridges by coupler param & 1 (0=TX A->B, 1=RX B->A)
 *    to guarantee 0% self-latch feedback loops and clean 0-reset on uncouple
 * ============================================================================ */

#define VF_COUPLER_MAX 64u

typedef struct vf_coupler_pool {
    uint8_t  used[VF_COUPLER_MAX];
    uint16_t nid_a[VF_COUPLER_MAX];
    uint16_t nid_b[VF_COUPLER_MAX]; /* VF_RS_NONE when locked to static world 0 */
    uint16_t body_a[VF_COUPLER_MAX];
    uint16_t body_b[VF_COUPLER_MAX];
    float    rel_pos[VF_COUPLER_MAX][3];
    float    rel_quat[VF_COUPLER_MAX][4];
    uint16_t br_src[VF_COUPLER_MAX][4];
    uint16_t br_dst[VF_COUPLER_MAX][4];
    uint8_t  br_cnt[VF_COUPLER_MAX];
} vf_coupler_pool_t;

static vf_coupler_pool_t g_couplers;

void vf_subspace_coupler_init(void) {
    memset(&g_couplers, 0, sizeof(g_couplers));
}

static int body_has_other_lock(uint16_t bid, uint32_t skip_c) {
    for (uint32_t c = 0u; c < VF_COUPLER_MAX; ++c) {
        if (c == skip_c || !g_couplers.used[c]) continue;
        if (g_couplers.body_b[c] == 0u && g_couplers.body_a[c] == bid) return 1;
        if (g_couplers.body_b[c] == bid) return 1;
    }
    return 0;
}

static int node_is_coupled(uint16_t nid) {
    for (uint32_t c = 0u; c < VF_COUPLER_MAX; ++c) {
        if (!g_couplers.used[c]) continue;
        if (g_couplers.nid_a[c] == nid || g_couplers.nid_b[c] == nid) return 1;
    }
    return 0;
}

static void coupler_remove_bridges(uint32_t c) {
    for (uint8_t k = 0u; k < g_couplers.br_cnt[c]; ++k) {
        uint16_t s = g_couplers.br_src[c][k];
        uint16_t d = g_couplers.br_dst[c][k];
        for (uint16_t b = 0u; b < g_rs.bridge_count; ++b) {
            if (g_rs.bridges[b].src_net == s && g_rs.bridges[b].dst_net == d) {
                g_rs.bridges[b] = g_rs.bridges[g_rs.bridge_count - 1u];
                g_rs.bridge_count--;
                break;
            }
        }
        if (d < VF_RS_MAX_NETS && g_rs.used[d]) {
            g_rs.net_val[d]      = 0u;
            g_rs.pending_val[d]  = 0u;
            g_rs.visual_power[d] = 0u;
            g_rs.state[d]        = 0u;
            vf_rs_wake_island(&g_rs, g_rs.island_id[d]);
        }
        if (s < VF_RS_MAX_NETS && g_rs.used[s]) {
            vf_rs_wake_island(&g_rs, g_rs.island_id[s]);
        }
        g_rs.dirty_graph = 1u;
    }
    g_couplers.br_cnt[c] = 0u;
}

static void coupler_release(uint32_t c) {
    if (!g_couplers.used[c]) return;
    coupler_remove_bridges(c);
    uint16_t ba = g_couplers.body_a[c];
    uint16_t bb = g_couplers.body_b[c];
    g_couplers.used[c] = 0u;
    if (ba > 0u && ba < VF_BODY_MAX && !body_has_other_lock(ba, c))
        g_bodies.flags[ba] &= (uint8_t)~VF_BODY_F_COUPLED;
    if (bb > 0u && bb < VF_BODY_MAX && !body_has_other_lock(bb, c))
        g_bodies.flags[bb] &= (uint8_t)~VF_BODY_F_COUPLED;
}

static void coupler_spawn_bridges(uint32_t c, uint16_t nid_a, uint16_t ba, uint16_t bb) {
    uint8_t f = (uint8_t)(g_rs.facing[nid_a] % 6u);
    uint8_t rx_mode = (uint8_t)(g_rs.param[nid_a] & 1u); /* 0 = TX (A->B), 1 = RX (B->A) */
    float dir_a_loc[3];
    vf_rs_facing_vec3(f, dir_a_loc);

    int32_t ax = g_rs.wx[nid_a], ay = g_rs.wy[nid_a], az = g_rs.wz[nid_a];
    for (uint8_t d = 0u; d < 6u; ++d) {
        if (d == f || d == VF_RS_OPP[f]) continue;
        if (g_couplers.br_cnt[c] >= 4u || g_rs.bridge_count >= VF_RS_MAX_BRIDGES) break;

        uint16_t u = vf_rs_find(&g_rs, ba, ax + VF_RS_DX[d], ay + VF_RS_DY[d], az + VF_RS_DZ[d]);
        if (u == VF_RS_NONE) continue;

        float pt_a_loc[3] = {
            (float)(ax + VF_RS_DX[d]) + 0.5f + dir_a_loc[0],
            (float)(ay + VF_RS_DY[d]) + 0.5f + dir_a_loc[1],
            (float)(az + VF_RS_DZ[d]) + 0.5f + dir_a_loc[2]
        };
        float pt_w[3];
        vf_quat_rot_vec3(pt_w, g_bodies.quat[ba], pt_a_loc);
        pt_w[0] += g_bodies.pos[ba][0];
        pt_w[1] += g_bodies.pos[ba][1];
        pt_w[2] += g_bodies.pos[ba][2];

        int32_t bx, by, bz;
        if (bb == 0u) {
            bx = (int32_t)floorf(pt_w[0]);
            by = (int32_t)floorf(pt_w[1]);
            bz = (int32_t)floorf(pt_w[2]);
        } else {
            float rel_w[3] = { pt_w[0] - g_bodies.pos[bb][0], pt_w[1] - g_bodies.pos[bb][1], pt_w[2] - g_bodies.pos[bb][2] };
            float pt_b[3];
            vf_quat_inv_rot_vec3(pt_b, g_bodies.quat[bb], rel_w);
            bx = (int32_t)floorf(pt_b[0]);
            by = (int32_t)floorf(pt_b[1]);
            bz = (int32_t)floorf(pt_b[2]);
        }

        uint16_t v = vf_rs_find(&g_rs, bb, bx, by, bz);
        if (v == VF_RS_NONE) continue;

        uint16_t src = rx_mode ? v : u;
        uint16_t dst = rx_mode ? u : v;

        /* Skip duplicate */
        int dup = 0;
        for (uint16_t b = 0u; b < g_rs.bridge_count; ++b) {
            if (g_rs.bridges[b].src_net == src && g_rs.bridges[b].dst_net == dst) { dup = 1; break; }
        }
        if (dup) continue;

        g_rs.bridges[g_rs.bridge_count++] = (vf_rs_bridge_t){ src, dst, 1u, 1u, 0u };
        uint8_t idx = g_couplers.br_cnt[c]++;
        g_couplers.br_src[c][idx] = src;
        g_couplers.br_dst[c][idx] = dst;
        vf_rs_wake_island(&g_rs, g_rs.island_id[src]);
        vf_rs_wake_island(&g_rs, g_rs.island_id[dst]);
        g_rs.dirty_graph = 1u;
    }
}

void vf_subspace_step_couplers(void) {
    if (g_rs.dirty_graph) vf_rs_compile_dirty(&g_rs);

    /* 1. Validate existing locks and release if signal dropped or node/body gone */
    for (uint32_t c = 0u; c < VF_COUPLER_MAX; ++c) {
        if (!g_couplers.used[c]) continue;
        uint16_t na = g_couplers.nid_a[c], nb = g_couplers.nid_b[c];
        uint16_t ba = g_couplers.body_a[c], bb = g_couplers.body_b[c];
        int alive = (na < VF_RS_MAX_NODES && g_rs.used[na] && g_rs.kind[na] == VF_RS_KIND_COUPLER &&
                     g_rs.visual_power[na] > 0u && ba > 0u && ba < VF_BODY_MAX && g_bodies.used[ba]);
        if (alive && bb > 0u) {
            alive = (nb < VF_RS_MAX_NODES && g_rs.used[nb] && g_rs.kind[nb] == VF_RS_KIND_COUPLER &&
                     bb < VF_BODY_MAX && g_bodies.used[bb]);
        }
        if (!alive) coupler_release(c);
    }

    /* 2. Try to lock active uncoupled couplers on root bodies */
    for (uint16_t ui = 0u; ui < g_rs.used_node_count; ++ui) {
        uint16_t na = g_rs.used_nodes[ui];
        if (na >= VF_RS_MAX_NODES || !g_rs.used[na] || g_rs.kind[na] != VF_RS_KIND_COUPLER) continue;
        if (g_rs.visual_power[na] == 0u) continue;
        uint16_t ba = g_rs.body_id[na];
        if (ba == 0u || ba >= VF_BODY_MAX || !g_bodies.used[ba]) continue;
        if (g_bodies.flags[ba] & VF_BODY_F_CHILD) continue;
        if (node_is_coupled(na)) continue;

        uint32_t free_c = VF_COUPLER_MAX;
        for (uint32_t c = 0u; c < VF_COUPLER_MAX; ++c) {
            if (!g_couplers.used[c]) { free_c = c; break; }
        }
        if (free_c == VF_COUPLER_MAX) break;

        float dir_a_loc[3], dir_a_w[3], probe_loc[3], probe_w[3];
        vf_rs_facing_vec3(g_rs.facing[na], dir_a_loc);
        vf_quat_rot_vec3(dir_a_w, g_bodies.quat[ba], dir_a_loc);
        probe_loc[0] = (float)g_rs.wx[na] + 0.5f + dir_a_loc[0];
        probe_loc[1] = (float)g_rs.wy[na] + 0.5f + dir_a_loc[1];
        probe_loc[2] = (float)g_rs.wz[na] + 0.5f + dir_a_loc[2];
        vf_quat_rot_vec3(probe_w, g_bodies.quat[ba], probe_loc);
        for (int k = 0; k < 3; ++k) probe_w[k] += g_bodies.pos[ba][k];

        /* Priority 1: opposing coupler on another root body B != A */
        uint16_t best_nb = VF_RS_NONE;
        uint16_t best_bb = 0u;
        float best_d2 = 1.35f * 1.35f;

        for (uint16_t uj = 0u; uj < g_rs.used_node_count; ++uj) {
            uint16_t nb = g_rs.used_nodes[uj];
            if (nb == na || nb >= VF_RS_MAX_NODES || !g_rs.used[nb] || g_rs.kind[nb] != VF_RS_KIND_COUPLER) continue;
            uint16_t bb = g_rs.body_id[nb];
            if (bb == 0u || bb == ba || bb >= VF_BODY_MAX || !g_bodies.used[bb]) continue;
            if (g_bodies.flags[bb] & VF_BODY_F_CHILD) continue;
            if (node_is_coupled(nb)) continue;

            float dir_b_loc[3], dir_b_w[3], cb_loc[3], cb_w[3];
            vf_rs_facing_vec3(g_rs.facing[nb], dir_b_loc);
            vf_quat_rot_vec3(dir_b_w, g_bodies.quat[bb], dir_b_loc);
            float dot = dir_a_w[0]*dir_b_w[0] + dir_a_w[1]*dir_b_w[1] + dir_a_w[2]*dir_b_w[2];
            if (dot >= -0.5f) continue;

            cb_loc[0] = (float)g_rs.wx[nb] + 0.5f;
            cb_loc[1] = (float)g_rs.wy[nb] + 0.5f;
            cb_loc[2] = (float)g_rs.wz[nb] + 0.5f;
            vf_quat_rot_vec3(cb_w, g_bodies.quat[bb], cb_loc);
            for (int k = 0; k < 3; ++k) cb_w[k] += g_bodies.pos[bb][k];

            float ex = cb_w[0] - probe_w[0], ey = cb_w[1] - probe_w[1], ez = cb_w[2] - probe_w[2];
            float d2 = ex*ex + ey*ey + ez*ez;
            if (d2 <= best_d2) {
                best_d2 = d2;
                best_nb = nb;
                best_bb = bb;
            }
        }

        if (best_nb != VF_RS_NONE) {
            g_couplers.used[free_c]   = 1u;
            g_couplers.nid_a[free_c]  = na;
            g_couplers.nid_b[free_c]  = best_nb;
            g_couplers.body_a[free_c] = ba;
            g_couplers.body_b[free_c] = best_bb;
            g_couplers.br_cnt[free_c] = 0u;

            float diff_w[3] = {
                g_bodies.pos[best_bb][0] - g_bodies.pos[ba][0],
                g_bodies.pos[best_bb][1] - g_bodies.pos[ba][1],
                g_bodies.pos[best_bb][2] - g_bodies.pos[ba][2]
            };
            vf_quat_inv_rot_vec3(g_couplers.rel_pos[free_c], g_bodies.quat[ba], diff_w);
            float qa_inv[4] = { -g_bodies.quat[ba][0], -g_bodies.quat[ba][1], -g_bodies.quat[ba][2], g_bodies.quat[ba][3] };
            vf_quat_mul(g_couplers.rel_quat[free_c], qa_inv, g_bodies.quat[best_bb]);
            vf_quat_norm(g_couplers.rel_quat[free_c]);

            g_bodies.flags[best_bb] |= VF_BODY_F_COUPLED;
            memset(g_bodies.vel[best_bb], 0, 12u);
            memset(g_bodies.ang_vel[best_bb], 0, 12u);
            coupler_spawn_bridges(free_c, na, ba, best_bb);
            continue;
        }

        /* Priority 2: static world 0 solid block or world-0 coupler */
        int32_t wx0 = (int32_t)floorf(probe_w[0]);
        int32_t wy0 = (int32_t)floorf(probe_w[1]);
        int32_t wz0 = (int32_t)floorf(probe_w[2]);
        uint16_t w_nid = vf_rs_find(&g_rs, 0u, wx0, wy0, wz0);
        int world_hit = is_world_solid_1bit(wx0, wy0, wz0) ||
                        (w_nid != VF_RS_NONE && g_rs.kind[w_nid] == VF_RS_KIND_COUPLER);
        if (world_hit) {
            g_couplers.used[free_c]   = 1u;
            g_couplers.nid_a[free_c]  = na;
            g_couplers.nid_b[free_c]  = VF_RS_NONE;
            g_couplers.body_a[free_c] = ba;
            g_couplers.body_b[free_c] = 0u;
            g_couplers.br_cnt[free_c] = 0u;
            g_bodies.flags[ba] |= VF_BODY_F_COUPLED;
            memset(g_bodies.vel[ba], 0, 12u);
            memset(g_bodies.ang_vel[ba], 0, 12u);
            coupler_spawn_bridges(free_c, na, ba, 0u);
        }
    }
}

void vf_subspace_apply_coupled_bodies(void) {
    for (uint32_t c = 0u; c < VF_COUPLER_MAX; ++c) {
        if (!g_couplers.used[c] || g_couplers.body_b[c] == 0u) continue;
        uint16_t ba = g_couplers.body_a[c];
        uint16_t bb = g_couplers.body_b[c];
        if (ba >= VF_BODY_MAX || bb >= VF_BODY_MAX || !g_bodies.used[ba] || !g_bodies.used[bb]) continue;

        float r_w[3];
        vf_quat_rot_vec3(r_w, g_bodies.quat[ba], g_couplers.rel_pos[c]);
        for (int k = 0; k < 3; ++k) g_bodies.pos[bb][k] = g_bodies.pos[ba][k] + r_w[k];
        vf_quat_mul(g_bodies.quat[bb], g_bodies.quat[ba], g_couplers.rel_quat[c]);
        vf_quat_norm(g_bodies.quat[bb]);
        memset(g_bodies.vel[bb], 0, 12u);
        memset(g_bodies.ang_vel[bb], 0, 12u);
        vf_body_carry_player(bb, g_bodies.prev_pos[bb], g_bodies.prev_quat[bb]);
    }
}

uint32_t vf_coupler_export(vf_coupler_save_rec_t *out, uint32_t cap) {
    uint32_t n = 0u;
    for (uint32_t c = 0u; c < VF_COUPLER_MAX && n < cap; ++c) {
        if (!g_couplers.used[c]) continue;
        uint16_t na = g_couplers.nid_a[c], nb = g_couplers.nid_b[c];
        if (na >= VF_RS_MAX_NODES || !g_rs.used[na]) continue;
        vf_coupler_save_rec_t r;
        memset(&r, 0, sizeof(r));
        r.ba = g_couplers.body_a[c];
        r.bb = g_couplers.body_b[c];
        r.ax = g_rs.wx[na]; r.ay = g_rs.wy[na]; r.az = g_rs.wz[na];
        r.mode = (uint8_t)(g_rs.param[na] & 1u);
        if (nb < VF_RS_MAX_NODES && g_rs.used[nb]) {
            r.has_b = 1u;
            r.bx = g_rs.wx[nb]; r.by = g_rs.wy[nb]; r.bz = g_rs.wz[nb];
        }
        memcpy(r.rel_pos, g_couplers.rel_pos[c], sizeof(r.rel_pos));
        memcpy(r.rel_quat, g_couplers.rel_quat[c], sizeof(r.rel_quat));
        out[n++] = r;
    }
    return n;
}

void vf_coupler_import(const vf_coupler_save_rec_t *recs, uint32_t count) {
    vf_subspace_coupler_init();
    for (uint32_t i = 0u; i < count && i < VF_COUPLER_MAX; ++i) {
        const vf_coupler_save_rec_t *r = &recs[i];
        if (r->ba == 0u || r->ba >= VF_BODY_MAX || !g_bodies.used[r->ba]) continue;
        uint16_t na = vf_rs_find(&g_rs, r->ba, r->ax, r->ay, r->az);
        if (na == VF_RS_NONE) continue;
        uint16_t nb = VF_RS_NONE;
        if (r->has_b) {
            if (r->bb >= VF_BODY_MAX || (r->bb > 0u && !g_bodies.used[r->bb])) continue;
            nb = vf_rs_find(&g_rs, r->bb, r->bx, r->by, r->bz);
            if (nb == VF_RS_NONE) continue;
        }
        uint32_t c = VF_COUPLER_MAX;
        for (uint32_t k = 0u; k < VF_COUPLER_MAX; ++k) {
            if (!g_couplers.used[k]) { c = k; break; }
        }
        if (c == VF_COUPLER_MAX) break;
        g_couplers.used[c]   = 1u;
        g_couplers.nid_a[c]  = na;
        g_couplers.nid_b[c]  = nb;
        g_couplers.body_a[c] = r->ba;
        g_couplers.body_b[c] = r->bb;
        g_couplers.br_cnt[c] = 0u;
        memcpy(g_couplers.rel_pos[c], r->rel_pos, sizeof(r->rel_pos));
        memcpy(g_couplers.rel_quat[c], r->rel_quat, sizeof(r->rel_quat));
        if (r->bb > 0u) g_bodies.flags[r->bb] |= VF_BODY_F_COUPLED;
        else            g_bodies.flags[r->ba] |= VF_BODY_F_COUPLED;
        coupler_spawn_bridges(c, na, r->ba, r->bb);
    }
}
