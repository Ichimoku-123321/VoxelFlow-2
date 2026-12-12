#include "vf_redstone_internal.h"

vf_rs_world_t       g_rs;
vf_punchcard_pool_t g_bb_cards;
vf_drum_pool_t      g_bb_drums;


void vf_rs_compile_dirty(vf_rs_world_t *rs) {
    if (!rs->dirty_graph) return;
    rs->dirty_graph     = 0u;
    rs->topo_gen++;
    rs->driver_count    = 0u;
    rs->op_count        = 0u;
    rs->island_count    = 0u;
    rs->used_node_count = 0u;
    rs->imu_count       = 0u;
    memset(rs->islands, 0, sizeof(rs->islands));
    memset(rs->active_mask, 0, sizeof(rs->active_mask));

    static uint16_t s_q[VF_RS_MAX_NODES];
    static uint8_t  s_dist[VF_RS_MAX_NODES];
    static uint8_t  s_vis[VF_RS_MAX_NODES];
    static uint8_t  s_inq[VF_RS_MAX_NODES];
    static uint16_t s_tmp_drv[VF_RS_MAX_NODES][8];
    static uint8_t  s_tmp_dst[VF_RS_MAX_NODES][8];
    static uint8_t  s_tmp_meta[VF_RS_MAX_NODES][8];
    static uint8_t  s_tmp_cnt[VF_RS_MAX_NODES];
    static uint16_t s_b_drv[VF_RS_MAX_NODES][4];
    static uint8_t  s_b_dst[VF_RS_MAX_NODES][4];
    static uint8_t  s_b_meta[VF_RS_MAX_NODES][4];
    static uint8_t  s_b_cnt[VF_RS_MAX_NODES];
    static uint16_t s_c_drv[VF_RS_MAX_NODES][4];
    static uint8_t  s_c_dst[VF_RS_MAX_NODES][4];
    static uint8_t  s_c_meta[VF_RS_MAX_NODES][4];
    static uint8_t  s_c_cnt[VF_RS_MAX_NODES];

    /* Kahn topo-sort scratch */
    static int16_t  s_adj_head[VF_RS_MAX_NODES];
    static uint16_t s_adj_to[VF_RS_MAX_DRIVERS];
    static int16_t  s_adj_next[VF_RS_MAX_DRIVERS];
    static uint8_t  s_indeg[VF_RS_MAX_NODES];
    static uint8_t  s_comb_mark[VF_RS_MAX_NODES];

    memset(s_vis, 0, sizeof(s_vis));
    memset(s_tmp_cnt, 0, sizeof(s_tmp_cnt));
    memset(s_b_cnt, 0, sizeof(s_b_cnt));
    memset(s_c_cnt, 0, sizeof(s_c_cnt));
    memset(s_comb_mark, 0, sizeof(s_comb_mark));

    /* 1. Connected components -> islands + packed used_nodes[] (respects BUS conn_mask) */
    for (uint16_t root = 0u; root < VF_RS_MAX_NODES; ++root) {
        if (!rs->used[root] || s_vis[root]) continue;
        uint8_t isl = (uint8_t)(rs->island_count < VF_RS_MAX_ISLANDS ? rs->island_count++ : (VF_RS_MAX_ISLANDS - 1u));
        if (!rs->islands[isl].used) {
            rs->islands[isl].used        = 1u;
            rs->islands[isl].node_start  = rs->used_node_count;
            rs->islands[isl].node_count  = 0u;
            rs->islands[isl].budget_left = VF_RS_ISLAND_BUDGET;
        }
        uint32_t qh = 0u, qt = 0u;
        s_q[qt++] = root;
        s_vis[root] = 1u;
        rs->island_id[root] = isl;
        while (qh < qt) {
            uint16_t u = s_q[qh++];
            if (rs->used_node_count < VF_RS_MAX_NODES) {
                rs->used_nodes[rs->used_node_count++] = u;
                rs->islands[isl].node_count++;
            }
            uint16_t ub = rs->body_id[u];
            uint8_t  uk = rs->kind[u];
            if (uk == VF_RS_KIND_IMU && rs->imu_count < VF_RS_MAX_IMUS) {
                rs->imu_nodes[rs->imu_count++] = u;
            }
            int32_t  ux = rs->wx[u], uy = rs->wy[u], uz = rs->wz[u];
            for (int d = 0; d < 6; ++d) {
                if (uk == VF_RS_KIND_BUS && ((rs->conn_mask[u] & (1u << d)) == 0u)) continue;
                uint16_t v = vf_rs_find(rs, ub, ux + VF_RS_DX[d], uy + VF_RS_DY[d], uz + VF_RS_DZ[d]);
                if (v == VF_RS_NONE || s_vis[v]) continue;
                if (rs->kind[v] == VF_RS_KIND_BUS && ((rs->conn_mask[v] & (1u << VF_RS_OPP[d])) == 0u)) continue;
                s_vis[v] = 1u;
                rs->island_id[v] = isl;
                s_q[qt++] = v;
            }
            /* Diagonal step up/down for redstone wire */
            if (uk == VF_RS_KIND_WIRE) {
                for (int d = 0; d < 4; ++d) {
                    for (int dy = -1; dy <= 1; dy += 2) {
                        uint16_t v = vf_rs_find(rs, ub, ux + VF_RS_DX[d], uy + dy, uz + VF_RS_DZ[d]);
                        if (v != VF_RS_NONE && rs->kind[v] == VF_RS_KIND_WIRE && !s_vis[v]) {
                            s_vis[v] = 1u;
                            rs->island_id[v] = isl;
                            s_q[qt++] = v;
                        }
                    }
                }
            }
        }
        vf_rs_wake_island(rs, isl);
    }

    /* 2. 0-1 BFS from every driver -> populate (driver_net, dist, port)
     *    dist_code encoding: 0x00 = pure 8-bit bus/direct, 0x80..0x8F = 8-bit dust visual dist 0..15 (16 blocks) */
    for (uint16_t ui = 0u; ui < rs->used_node_count; ++ui) {
        uint16_t drv = rs->used_nodes[ui];
        int is_bridge_dst = 0;
        for (uint16_t b = 0u; b < rs->bridge_count; ++b) {
            if (rs->bridges[b].active && rs->bridges[b].dst_net == drv) { is_bridge_dst = 1; break; }
        }
        uint8_t k = rs->kind[drv];
        if (!vf_rs_is_driver_kind(k) && !is_bridge_dst) continue;
        if (is_bridge_dst) {
            uint8_t self_dc = (k == VF_RS_KIND_WIRE) ? 0x80u : 0x00u;
            vf_rs_add_drv_slot(s_tmp_drv[drv], s_tmp_dst[drv], s_tmp_meta[drv],
                               &s_tmp_cnt[drv], 8u, drv, self_dc, 7u);
        }

        uint16_t db = rs->body_id[drv];
        int32_t dx0 = rs->wx[drv], dy0 = rs->wy[drv], dz0 = rs->wz[drv];
        int is_drum  = (k == VF_RS_KIND_DRUM);
        int is_helm  = (k == VF_RS_KIND_HELM);
        int is_multi = is_drum || is_helm;
        int dir_only = (k == VF_RS_KIND_REPEATER || k == VF_RS_KIND_COMPARATOR || k == VF_RS_KIND_OBSERVER ||
                        k == VF_RS_KIND_MUX || k == VF_RS_KIND_REG || k == VF_RS_KIND_ALU);
        int f_out    = (rs->facing[drv] < 6u) ? (int)rs->facing[drv] : 0;
        int pass_cnt = is_drum ? 6 : (is_helm ? 4 : 1);

        #define VF_RS_ROUTE_PIN(NB, APPROACH_DIR, DIST_CODE, PORT3) do { \
            uint8_t _nk = rs->kind[(NB)]; \
            uint8_t _in_side = VF_RS_OPP[(APPROACH_DIR)]; \
            if (_nk == VF_RS_KIND_MUX || _nk == VF_RS_KIND_REG || _nk == VF_RS_KIND_ALU) { \
                uint8_t _nf     = rs->facing[(NB)] & 3u; \
                uint8_t _b_side = rs->mirror[(NB)] ? VF_RS_RIGHT[_nf] : VF_RS_LEFT[_nf]; \
                uint8_t _c_side = rs->mirror[(NB)] ? VF_RS_LEFT[_nf]  : VF_RS_RIGHT[_nf]; \
                if (_in_side == VF_RS_OPP[_nf]) { \
                    vf_rs_add_drv_slot(s_tmp_drv[(NB)], s_tmp_dst[(NB)], s_tmp_meta[(NB)], &s_tmp_cnt[(NB)], 8u, drv, (DIST_CODE), (PORT3)); \
                } else if (_in_side == _b_side) { \
                    vf_rs_add_drv_slot(s_b_drv[(NB)], s_b_dst[(NB)], s_b_meta[(NB)], &s_b_cnt[(NB)], 4u, drv, (DIST_CODE), (PORT3)); \
                } else if (_in_side == _c_side) { \
                    vf_rs_add_drv_slot(s_c_drv[(NB)], s_c_dst[(NB)], s_c_meta[(NB)], &s_c_cnt[(NB)], 4u, drv, (DIST_CODE), (PORT3)); \
                } \
            } else if (_nk == VF_RS_KIND_REPEATER) { \
                uint8_t _nf = rs->facing[(NB)] & 3u; \
                if (_in_side == VF_RS_OPP[_nf]) { \
                    vf_rs_add_drv_slot(s_tmp_drv[(NB)], s_tmp_dst[(NB)], s_tmp_meta[(NB)], &s_tmp_cnt[(NB)], 8u, drv, (DIST_CODE), (PORT3)); \
                } else if ((_in_side == VF_RS_LEFT[_nf] || _in_side == VF_RS_RIGHT[_nf]) && \
                           (k == VF_RS_KIND_REPEATER || k == VF_RS_KIND_COMPARATOR)) { \
                    vf_rs_add_drv_slot(s_b_drv[(NB)], s_b_dst[(NB)], s_b_meta[(NB)], &s_b_cnt[(NB)], 4u, drv, (DIST_CODE), (PORT3)); \
                } \
            } else if (_nk == VF_RS_KIND_COMPARATOR) { \
                uint8_t _nf = rs->facing[(NB)] & 3u; \
                if (_in_side == VF_RS_OPP[_nf]) { \
                    vf_rs_add_drv_slot(s_tmp_drv[(NB)], s_tmp_dst[(NB)], s_tmp_meta[(NB)], &s_tmp_cnt[(NB)], 8u, drv, (DIST_CODE), (PORT3)); \
                } else if (_in_side == VF_RS_LEFT[_nf] || _in_side == VF_RS_RIGHT[_nf]) { \
                    vf_rs_add_drv_slot(s_b_drv[(NB)], s_b_dst[(NB)], s_b_meta[(NB)], &s_b_cnt[(NB)], 4u, drv, (DIST_CODE), (PORT3)); \
                } \
            } else if (_nk == VF_RS_KIND_COUPLER) { \
                uint8_t _nf = (uint8_t)(rs->facing[(NB)] % 6u); \
                if (_in_side == VF_RS_OPP[_nf]) { \
                    vf_rs_add_drv_slot(s_tmp_drv[(NB)], s_tmp_dst[(NB)], s_tmp_meta[(NB)], &s_tmp_cnt[(NB)], 8u, drv, (DIST_CODE), (PORT3)); \
                } \
            } else { \
                vf_rs_add_drv_slot(s_tmp_drv[(NB)], s_tmp_dst[(NB)], s_tmp_meta[(NB)], &s_tmp_cnt[(NB)], 8u, drv, (DIST_CODE), (PORT3)); \
            } \
        } while (0)

        for (int ppass = 0; ppass < pass_cnt; ++ppass) {
            uint8_t  cur_port = is_multi ? (uint8_t)ppass : 7u;
            uint32_t qh = 0u, qt = 0u, q_cnt = 0u;
            memset(s_dist, 0xFF, sizeof(s_dist));
            memset(s_inq, 0, sizeof(s_inq));

            for (int d = 0; d < 6; ++d) {
                if (is_multi && d != ppass) continue;
                if (dir_only && d != f_out) continue;
                if (k == VF_RS_KIND_BUS && ((rs->conn_mask[drv] & (1u << d)) == 0u)) continue;
                uint16_t nb = vf_rs_find(rs, db, dx0 + VF_RS_DX[d], dy0 + VF_RS_DY[d], dz0 + VF_RS_DZ[d]);
                if (nb == VF_RS_NONE || nb == drv) continue;
                uint8_t nbk = rs->kind[nb];
                if (nbk == VF_RS_KIND_BUS && ((rs->conn_mask[nb] & (1u << VF_RS_OPP[d])) == 0u)) continue;

                uint8_t d0 = (nbk == VF_RS_KIND_WIRE) ? ((k == VF_RS_KIND_WIRE) ? 0x81u : 0x80u)
                                                      : ((k == VF_RS_KIND_WIRE) ? 0x80u : 0x00u);
                if (s_dist[nb] > d0) {
                    s_dist[nb] = d0;
                    VF_RS_ROUTE_PIN(nb, d, d0, cur_port);
                    if ((nbk == VF_RS_KIND_WIRE || nbk == VF_RS_KIND_BUS) && !s_inq[nb]) {
                        s_inq[nb] = 1u;
                        if (d0 == 0x00u) {
                            qh = (qh - 1u) & VF_RS_NODE_MASK;
                            s_q[qh] = nb;
                        } else {
                            s_q[qt] = nb;
                            qt = (qt + 1u) & VF_RS_NODE_MASK;
                        }
                        q_cnt++;
                    }
                }
            }

            while (q_cnt > 0u) {
                uint16_t u = s_q[qh];
                qh = (qh + 1u) & VF_RS_NODE_MASK;
                q_cnt--;
                s_inq[u] = 0u;

                uint8_t du = s_dist[u];
                uint8_t uk = rs->kind[u];
                uint8_t u_clamped = (uint8_t)(du & 0x80u);
                uint8_t u_d4      = (uint8_t)(du & 0x0Fu);

                uint16_t ub = rs->body_id[u];
                int32_t ux = rs->wx[u], uy = rs->wy[u], uz = rs->wz[u];

                for (int d = 0; d < 6; ++d) {
                    if (uk == VF_RS_KIND_BUS && ((rs->conn_mask[u] & (1u << d)) == 0u)) continue;
                    uint16_t nb = vf_rs_find(rs, ub, ux + VF_RS_DX[d], uy + VF_RS_DY[d], uz + VF_RS_DZ[d]);
                    if (nb == VF_RS_NONE || nb == drv) continue;
                    uint8_t nbk = rs->kind[nb];
                    if (nbk == VF_RS_KIND_BUS && ((rs->conn_mask[nb] & (1u << VF_RS_OPP[d])) == 0u)) continue;

                    uint8_t step_d;
                    if (nbk == VF_RS_KIND_WIRE) {
                        if (u_clamped == 0u) {
                            step_d = 0x80u; /* 8-bit dust entry: full byte 0..255, visual dist 0..15 */
                        } else {
                            if (u_d4 >= 15u) continue;
                            step_d = (uint8_t)(0x80u | (u_d4 + 1u));
                        }
                    } else {
                        step_d = du; /* BUS or sink preserves current attenuation/clamp */
                    }

                    if (s_dist[nb] > step_d) {
                        s_dist[nb] = step_d;
                        VF_RS_ROUTE_PIN(nb, d, step_d, cur_port);
                        if ((nbk == VF_RS_KIND_WIRE || nbk == VF_RS_KIND_BUS) && !s_inq[nb]) {
                            s_inq[nb] = 1u;
                            if (step_d == du) {
                                qh = (qh - 1u) & VF_RS_NODE_MASK;
                                s_q[qh] = nb;
                            } else {
                                s_q[qt] = nb;
                                qt = (qt + 1u) & VF_RS_NODE_MASK;
                            }
                            q_cnt++;
                        }
                    }
                }

                if (uk == VF_RS_KIND_BUS || u_d4 >= 15u) continue;
                /* Diagonal wire step up/down */
                uint8_t diag_d = (uint8_t)(0x80u | (u_d4 + 1u));
                for (int d = 0; d < 4; ++d) {
                    for (int dy = -1; dy <= 1; dy += 2) {
                        uint16_t nb = vf_rs_find(rs, ub, ux + VF_RS_DX[d], uy + dy, uz + VF_RS_DZ[d]);
                        if (nb != VF_RS_NONE && nb != drv && rs->kind[nb] == VF_RS_KIND_WIRE && s_dist[nb] > diag_d) {
                            s_dist[nb] = diag_d;
                            vf_rs_add_drv_slot(s_tmp_drv[nb], s_tmp_dst[nb], s_tmp_meta[nb],
                                               &s_tmp_cnt[nb], 8u, drv, diag_d, cur_port);
                            if (!s_inq[nb]) {
                                s_inq[nb] = 1u;
                                s_q[qt] = nb;
                                qt = (qt + 1u) & VF_RS_NODE_MASK;
                                q_cnt++;
                            }
                        }
                    }
                }
            }
        }
        #undef VF_RS_ROUTE_PIN
    }

    /* Pack flat driver slices (A, B/side, C/sel) */
    for (uint16_t ui = 0u; ui < rs->used_node_count; ++ui) {
        uint16_t id = rs->used_nodes[ui];
        rs->drv_start[id] = (uint16_t)rs->driver_count;
        uint8_t cnt = s_tmp_cnt[id];
        if (rs->driver_count + cnt > VF_RS_MAX_DRIVERS) cnt = (uint8_t)(VF_RS_MAX_DRIVERS - rs->driver_count);
        for (uint8_t i = 0u; i < cnt; ++i) {
            rs->drivers[rs->driver_count++] = (vf_rs_drv_pair_t){ s_tmp_drv[id][i], s_tmp_dst[id][i], s_tmp_meta[id][i] };
        }
        rs->drv_count[id] = cnt;

        rs->side_drv_start[id] = (uint16_t)rs->driver_count;
        uint8_t bcnt = s_b_cnt[id];
        if (rs->driver_count + bcnt > VF_RS_MAX_DRIVERS) bcnt = (uint8_t)(VF_RS_MAX_DRIVERS - rs->driver_count);
        for (uint8_t i = 0u; i < bcnt; ++i) {
            rs->drivers[rs->driver_count++] = (vf_rs_drv_pair_t){ s_b_drv[id][i], s_b_dst[id][i], s_b_meta[id][i] };
        }
        rs->side_drv_count[id] = bcnt;

        rs->c_drv_start[id] = (uint16_t)rs->driver_count;
        uint8_t ccnt = s_c_cnt[id];
        if (rs->driver_count + ccnt > VF_RS_MAX_DRIVERS) ccnt = (uint8_t)(VF_RS_MAX_DRIVERS - rs->driver_count);
        for (uint8_t i = 0u; i < ccnt; ++i) {
            rs->drivers[rs->driver_count++] = (vf_rs_drv_pair_t){ s_c_drv[id][i], s_c_dst[id][i], s_c_meta[id][i] };
        }
        rs->c_drv_count[id] = ccnt;
    }

    /* 3. Per-island Kahn topological sort (combinational 0-tick first, cycle-break, then sequential) */
    for (uint16_t isl = 0u; isl < rs->island_count; ++isl) {
        rs->islands[isl].op_start = (uint16_t)rs->op_count;
        uint16_t nstart = rs->islands[isl].node_start;
        uint16_t ncnt   = rs->islands[isl].node_count;
        uint16_t op_cnt = 0u;
        uint32_t edge_cnt = 0u;

        /* Mark combinational nodes in this island */
        for (uint16_t i = 0u; i < ncnt; ++i) {
            uint16_t id = rs->used_nodes[nstart + i];
            uint8_t k = rs->kind[id];
            s_indeg[id]     = 0u;
            s_adj_head[id]  = -1;
            s_comb_mark[id] = (uint8_t)(k == VF_RS_KIND_MUX || k == VF_RS_KIND_ALU);
        }

        /* Build combinational DAG edges (MUX/ALU -> MUX/ALU within island) */
        for (uint16_t i = 0u; i < ncnt; ++i) {
            uint16_t id = rs->used_nodes[nstart + i];
            if (!s_comb_mark[id]) continue;
            uint16_t seen[16];
            uint8_t  seen_cnt = 0u;

            uint16_t starts[3] = { rs->drv_start[id], rs->side_drv_start[id], rs->c_drv_start[id] };
            uint8_t  counts[3] = { rs->drv_count[id], rs->side_drv_count[id], rs->c_drv_count[id] };
            for (int p = 0; p < 3; ++p) {
                for (uint8_t j = 0u; j < counts[p]; ++j) {
                    uint16_t pred = rs->drivers[starts[p] + j].driver_net;
                    if (!s_comb_mark[pred]) continue;
                    int dup = 0;
                    for (uint8_t s = 0u; s < seen_cnt; ++s) {
                        if (seen[s] == pred) { dup = 1; break; }
                    }
                    if (dup || seen_cnt >= 16u) continue;
                    seen[seen_cnt++] = pred;
                    s_indeg[id]++;
                    if (edge_cnt < VF_RS_MAX_DRIVERS) {
                        s_adj_to[edge_cnt]   = id;
                        s_adj_next[edge_cnt] = s_adj_head[pred];
                        s_adj_head[pred]     = (int16_t)edge_cnt;
                        edge_cnt++;
                    }
                }
            }
        }

        /* Kahn BFS: emit acyclic combinational ops in true topological order */
        uint32_t qh = 0u, qt = 0u;
        for (uint16_t i = 0u; i < ncnt; ++i) {
            uint16_t id = rs->used_nodes[nstart + i];
            if (s_comb_mark[id] && s_indeg[id] == 0u) s_q[qt++] = id;
        }
        while (qh < qt) {
            uint16_t u = s_q[qh++];
            s_comb_mark[u] = 2u;
            if (rs->op_count < VF_RS_MAX_OPS) {
                if (rs->kind[u] == VF_RS_KIND_MUX) {
                    rs->ops[rs->op_count++] = (vf_rs_op_t){ VF_RS_OP_MUX, VF_RS_OP_FLAG_8BIT, u, u, 0u };
                } else {
                    rs->ops[rs->op_count++] = (vf_rs_op_t){ VF_RS_OP_ALU, (uint8_t)(VF_RS_OP_FLAG_8BIT | ((rs->param[u] & 7u) << 1u)), u, u, 0u };
                }
                op_cnt++;
            }
            for (int16_t e = s_adj_head[u]; e >= 0; e = s_adj_next[e]) {
                uint16_t v = s_adj_to[e];
                if (s_indeg[v] > 0u && --s_indeg[v] == 0u) s_q[qt++] = v;
            }
        }

        /* Emit remaining combinational nodes (0-tick loops) with CYCLE_BREAK flag */
        for (uint16_t i = 0u; i < ncnt; ++i) {
            uint16_t id = rs->used_nodes[nstart + i];
            if (s_comb_mark[id] == 1u && rs->op_count < VF_RS_MAX_OPS) {
                if (rs->kind[id] == VF_RS_KIND_MUX) {
                    rs->ops[rs->op_count++] = (vf_rs_op_t){ VF_RS_OP_MUX, (uint8_t)(VF_RS_OP_FLAG_8BIT | VF_RS_OP_FLAG_CYCLE_BREAK), id, id, 0u };
                } else {
                    rs->ops[rs->op_count++] = (vf_rs_op_t){ VF_RS_OP_ALU, (uint8_t)(VF_RS_OP_FLAG_8BIT | VF_RS_OP_FLAG_CYCLE_BREAK | ((rs->param[id] & 7u) << 1u)), id, id, 0u };
                }
                op_cnt++;
            }
            s_comb_mark[id] = 0u;
        }

        /* Emit sequential / delayed ops AFTER combinational ops */
        for (uint16_t i = 0u; i < ncnt && rs->op_count < VF_RS_MAX_OPS; ++i) {
            uint16_t id = rs->used_nodes[nstart + i];
            uint8_t k = rs->kind[id];
            if (k == VF_RS_KIND_TORCH) {
                rs->ops[rs->op_count++] = (vf_rs_op_t){ VF_RS_OP_NOT, 0u, id, id, 0u };
                op_cnt++;
            } else if (k == VF_RS_KIND_REPEATER) {
                uint8_t dly = (rs->param[id] >= 1u && rs->param[id] <= 4u) ? rs->param[id] : 1u;
                rs->ops[rs->op_count++] = (vf_rs_op_t){ VF_RS_OP_REPEATER, (uint8_t)(dly << 1u), id, id, 0u };
                op_cnt++;
            } else if (k == VF_RS_KIND_COMPARATOR) {
                uint8_t op = (rs->param[id] & 1u) ? VF_RS_OP_CMP_SUB : VF_RS_OP_CMP_CMP;
                rs->ops[rs->op_count++] = (vf_rs_op_t){ op, 0u, id, id, 0u };
                op_cnt++;
            } else if (k == VF_RS_KIND_REG) {
                rs->ops[rs->op_count++] = (vf_rs_op_t){ VF_RS_OP_REG, VF_RS_OP_FLAG_8BIT, id, id, 0u };
                op_cnt++;
            }
        }
        rs->islands[isl].op_count = op_cnt;
    }
}



