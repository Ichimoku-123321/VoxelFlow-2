#include "vf_world_internal.h"

uint16_t            g_rs_rt_start = 0u;
vf_rs_world_t       g_rs;
vf_punchcard_pool_t g_bb_cards;
vf_drum_pool_t      g_bb_drums;
int                 g_open_drum = -1;
int                 g_bb_tex_uploaded = 0;

const vf_rs_rt_spec_t VF_RS_RT_SPECS[VF_RS_RT_COUNT] = {
    { "redstone_wire",        1296u, 1296u, VF_RS_KIND_WIRE,          0u },
    { "redstone_block",       1297u, 1297u, VF_RS_KIND_BLOCK,         1u },
    { "redstone_torch",       1298u, 1299u, VF_RS_KIND_TORCH,         0u },
    { "repeater",             1300u, 1301u, VF_RS_KIND_REPEATER,      0u },
    { "comparator",           1302u, 1303u, VF_RS_KIND_COMPARATOR,    0u },
    { "lever",                1304u, 1304u, VF_RS_KIND_LEVER,         0u },
    { "stone_button",         1305u, 1305u, VF_RS_KIND_BUTTON,        0u },
    { "oak_button",           1306u, 1306u, VF_RS_KIND_BUTTON,        0u },
    { "stone_pressure_plate", 1305u, 1305u, VF_RS_KIND_PLATE,         0u },
    { "oak_pressure_plate",   1306u, 1306u, VF_RS_KIND_PLATE,         0u },
    { "observer",             1307u, 1308u, VF_RS_KIND_OBSERVER,      1u },
    { "piston",               1310u, 1312u, VF_RS_KIND_PISTON,        1u },
    { "sticky_piston",        1311u, 1312u, VF_RS_KIND_STICKY_PISTON, 1u },
    { "iron_door",            1313u, 1313u, VF_RS_KIND_DOOR,          0u },
    { "oak_door",             1325u, 1325u, VF_RS_KIND_DOOR,          0u },
    { "tnt",                  1314u, 1315u, VF_RS_KIND_TNT,           1u },
    { "daylight_detector",    1316u, 1316u, VF_RS_KIND_DAYLIGHT,      1u },
    { "target",               1317u, 1317u, VF_RS_KIND_TARGET,        1u },
    { "tripwire_hook",        1318u, 1318u, VF_RS_KIND_TRIPWIRE,      0u },
    { "note_block",           1319u, 1319u, VF_RS_KIND_NOTEBLOCK,     1u },
    { "redstone_bus",         VF_RS8B_TEX_BUS_OFF,  VF_RS8B_TEX_BUS_ON,   VF_RS_KIND_BUS,  0u },
    { "redstone_mux",         VF_RS8B_TEX_MUX,      VF_RS8B_TEX_MUX,      VF_RS_KIND_MUX,  0u },
    { "redstone_reg",         VF_RS8B_TEX_REG,      VF_RS8B_TEX_REG,      VF_RS_KIND_REG,  0u },
    { "redstone_alu",         VF_RS8B_TEX_ALU_BASE, VF_RS8B_TEX_ALU_BASE, VF_RS_KIND_ALU,  0u },
    { "babbage_drum",         VF_RS8B_TEX_DRUM_SIDE,VF_RS8B_TEX_DRUM_TOP, VF_RS_KIND_DRUM, 1u },
    { "punch_card",           VF_RS8B_TEX_PUNCHCARD,VF_RS8B_TEX_PUNCHCARD,VF_RS_KIND_NONE, 0u }
};


void vf_rs_compile_dirty(vf_rs_world_t *rs) {
    if (!rs->dirty_graph) return;
    rs->dirty_graph     = 0u;
    rs->driver_count    = 0u;
    rs->op_count        = 0u;
    rs->island_count    = 0u;
    rs->used_node_count = 0u;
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

    /* 2. 0-1 BFS from every driver -> populate (driver_net, dist, clamp/port)
     *    dist_code encoding: 0x00 = pure 8-bit bus/direct, 0x80..0x8F = 4-bit clamped dust dist 0..15 */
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
        int dir_only = (k == VF_RS_KIND_REPEATER || k == VF_RS_KIND_COMPARATOR || k == VF_RS_KIND_OBSERVER ||
                        k == VF_RS_KIND_MUX || k == VF_RS_KIND_REG || k == VF_RS_KIND_ALU);
        int f_out    = (rs->facing[drv] < 6u) ? (int)rs->facing[drv] : 0;
        int pass_cnt = is_drum ? 6 : 1;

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
            } else { \
                vf_rs_add_drv_slot(s_tmp_drv[(NB)], s_tmp_dst[(NB)], s_tmp_meta[(NB)], &s_tmp_cnt[(NB)], 8u, drv, (DIST_CODE), (PORT3)); \
            } \
        } while (0)

        for (int ppass = 0; ppass < pass_cnt; ++ppass) {
            uint8_t  cur_port = is_drum ? (uint8_t)ppass : 7u;
            uint32_t qh = 0u, qt = 0u, q_cnt = 0u;
            memset(s_dist, 0xFF, sizeof(s_dist));
            memset(s_inq, 0, sizeof(s_inq));

            for (int d = 0; d < 6; ++d) {
                if (is_drum && d != ppass) continue;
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
                if (uk == VF_RS_KIND_WIRE && u_d4 >= 15u) continue;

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
                            step_d = 0x80u; /* 8-bit bus saturates to 15 on dust entry */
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

                if (uk == VF_RS_KIND_BUS) continue;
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



void bb_ensure_procedural_textures(void) {
    if (g_bb_tex_uploaded) return;
    if (!vf_stone_is_gl_ok()) return;
    uint8_t rgba16[16u * 16u * 4u];
    for (uint32_t layer = VF_RS8B_TEX_BASE; layer < VF_RS8B_TEX_BASE + 16u; ++layer) {
        vf_bb_gen_tex16(layer, rgba16);
        vf_world_gl_upload_sprite_bc1(layer, rgba16, 16u, 16u);
        vf_ui_upload_icon_tex(layer, rgba16);
    }
    g_bb_tex_uploaded = 1;
}


void rs_sync_block_at(int32_t wx, int32_t wy, int32_t wz, uint16_t cell) {
    uint16_t bid  = VF_CELL_ID(cell);
    uint8_t  meta = VF_CELL_META(cell);
    uint8_t  rk   = rs_kind_for_block(bid);
    uint8_t  param = (rk == VF_RS_KIND_REPEATER) ? 1u : 0u;
    uint16_t prev_id = vf_rs_find(&g_rs, 0u, wx, wy, wz);
    if (prev_id != VF_RS_NONE && g_rs.kind[prev_id] == VF_RS_KIND_DRUM && rk != VF_RS_KIND_DRUM) {
        uint8_t d = g_rs.drum_id[prev_id];
        if (d < VF_BB_MAX_DRUMS) {
            vf_bb_card_free(&g_bb_cards, g_bb_drums.card_id[d]);
            vf_bb_drum_free(&g_bb_drums, d);
            memset(g_rs.drum_port_out[d], 0, VF_BB_PORTS);
            if (g_open_drum == (int)d) g_open_drum = -1;
        }
    }
    uint16_t nid = vf_rs_set_node(&g_rs, 0u, wx, wy, wz, rk, meta & 7u, param);
    if (nid != VF_RS_NONE && rk == VF_RS_KIND_DRUM && g_rs.drum_id[nid] == 0xFFu) {
        uint8_t d = vf_bb_drum_alloc(&g_bb_drums, nid);
        g_rs.drum_id[nid] = d;
        if (d < VF_BB_MAX_DRUMS) {
            uint8_t cid = vf_bb_card_alloc(&g_bb_cards, "COUNTER_255");
            if (cid > 0u) {
                vf_bb_card_load_preset(&g_bb_cards, cid, 0);
                g_bb_drums.card_id[d] = cid;
            }
        }
    }

    /* Notify adjacent Observers looking at (wx, wy, wz) -> 2-tick pulse 15 */
    for (int d = 0; d < 6; ++d) {
        uint16_t oid = vf_rs_find(&g_rs, 0u, wx + VF_RS_DX[d], wy + VF_RS_DY[d], wz + VF_RS_DZ[d]);
        if (oid != VF_RS_NONE && g_rs.kind[oid] == VF_RS_KIND_OBSERVER && g_rs.facing[oid] == (uint8_t)d) {
            g_rs.net_val[oid] = 15u;
            g_rs.state[oid]   = 15u;
            vf_rs_wake_island(&g_rs, g_rs.island_id[oid]);
            vf_rs_schedule(&g_rs, oid, g_rs.island_id[oid], 0u, 1u, 3u);
        }
    }
}


static void rs_piston_try_push(uint16_t pid, int sticky, int extend) {
    if (g_rs.cooldown[pid] > 0u) return;
    int f = (g_rs.facing[pid] < 6u) ? (int)g_rs.facing[pid] : 0;
    int dx = VF_RS_DX[f], dy = VF_RS_DY[f], dz = VF_RS_DZ[f];
    int32_t bx = g_rs.wx[pid], by = g_rs.wy[pid], bz = g_rs.wz[pid];
    if (extend) {
        int cnt = 0;
        uint16_t cells[VF_RS_PISTON_MAX_PUSH];
        while (cnt < (int)VF_RS_PISTON_MAX_PUSH) {
            int32_t tx = bx + dx * (cnt + 1), ty = by + dy * (cnt + 1), tz = bz + dz * (cnt + 1);
            uint16_t c = get_block_world(tx, ty, tz);
            uint16_t id = VF_CELL_ID(c);
            if (id == VF_ST_AIR) break;
            if (id >= g_block_def_count || g_block_defs[id].hardness_ticks == 0xFFFFu) return;
            cells[cnt++] = c;
        }
        if (cnt == (int)VF_RS_PISTON_MAX_PUSH) {
            uint16_t end_c = get_block_world(bx + dx * (cnt + 1), by + dy * (cnt + 1), bz + dz * (cnt + 1));
            if (VF_CELL_ID(end_c) != VF_ST_AIR) return;
        }
        for (int i = cnt - 1; i >= 0; --i) {
            set_block_world(bx + dx * (i + 2), by + dy * (i + 2), bz + dz * (i + 2), cells[i]);
        }
        if (cnt > 0) set_block_world(bx + dx, by + dy, bz + dz, VF_ST_AIR);
        g_rs.cooldown[pid] = VF_RS_PISTON_CD;
    } else if (sticky) {
        int32_t sx = bx + dx * 2, sy = by + dy * 2, sz = bz + dz * 2;
        uint16_t c = get_block_world(sx, sy, sz);
        uint16_t id = VF_CELL_ID(c);
        if (id != VF_ST_AIR && id < g_block_def_count && g_block_defs[id].hardness_ticks != 0xFFFFu &&
            VF_CELL_ID(get_block_world(bx + dx, by + dy, bz + dz)) == VF_ST_AIR) {
            set_block_world(bx + dx, by + dy, bz + dz, c);
            set_block_world(sx, sy, sz, VF_ST_AIR);
            g_rs.cooldown[pid] = VF_RS_PISTON_CD;
        }
    }
}

static void rs_tnt_detonate(int32_t cx, int32_t cy, int32_t cz) {
    set_block_world(cx, cy, cz, VF_ST_AIR);
    for (int dz = -3; dz <= 3; ++dz) {
        for (int dy = -3; dy <= 3; ++dy) {
            for (int dx = -3; dx <= 3; ++dx) {
                if (dx * dx + dy * dy + dz * dz > 10) continue;
                int32_t x = cx + dx, y = cy + dy, z = cz + dz;
                uint16_t id = VF_CELL_ID(get_block_world(x, y, z));
                if (id == VF_ST_AIR || id >= g_block_def_count) continue;
                if (g_block_defs[id].hardness_ticks == 0xFFFFu) continue;
                set_block_world(x, y, z, VF_ST_AIR);
                if (((x ^ y ^ z) & 3) == 0) {
                    uint16_t tex = g_block_defs[id].tex_faces[0];
                    uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex,
                                                    (float)x + 0.5f, (float)y + 0.4f, (float)z + 0.5f,
                                                    (float)dx * 1.8f, 4.2f, (float)dz * 1.8f,
                                                    0.18f, 0.36f, 4.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
                    if (bid != UINT32_MAX) {
                        g_phys.tiles[bid >> 3u].item_id[bid & 7u] = id;
                        g_phys.tiles[bid >> 3u].item_count[bid & 7u] = 1u;
                        g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.25f;
                    }
                }
            }
        }
    }
}

void rs_step_world(void) {
    bb_ensure_procedural_textures();
    if (g_rs.node_count == 0u) return;
    vf_rs_compile_dirty(&g_rs);
    int32_t pbx = (int32_t)floorf(g_phys.tiles[0].px[0]);
    int32_t pby = (int32_t)floorf(g_phys.tiles[0].py[0] + 0.05f);
    int32_t pbz = (int32_t)floorf(g_phys.tiles[0].pz[0]);

    /* Refresh external sensors (daylight, pressure plates, tripwire, comparator container read) */
    uint8_t sun_lvl = (g_time_u < 0.666f) ? (uint8_t)(15.0f * sinf(g_time_u * 4.712389f)) : 0u;
    if (sun_lvl > 15u) sun_lvl = 15u;

    for (uint16_t ui = 0u; ui < g_rs.used_node_count; ++ui) {
        uint16_t id = g_rs.used_nodes[ui];
        if (!g_rs.used[id]) continue;
        uint8_t k = g_rs.kind[id];
        if (k == VF_RS_KIND_DAYLIGHT) {
            if (g_rs.net_val[id] != sun_lvl) {
                g_rs.net_val[id] = sun_lvl;
                g_rs.state[id]   = sun_lvl;
                vf_rs_wake_island(&g_rs, g_rs.island_id[id]);
            }
        } else if (k == VF_RS_KIND_PLATE || k == VF_RS_KIND_TRIPWIRE) {
            uint8_t on = (g_rs.wx[id] == pbx && g_rs.wy[id] == pby && g_rs.wz[id] == pbz) ? 15u : 0u;
            if (g_rs.net_val[id] != on) {
                g_rs.net_val[id] = on;
                g_rs.state[id]   = on;
                vf_rs_wake_island(&g_rs, g_rs.island_id[id]);
            }
        } else if (k == VF_RS_KIND_COMPARATOR) {
            int f = (g_rs.facing[id] < 6u) ? (int)g_rs.facing[id] : 0;
            int32_t cx = g_rs.wx[id] - VF_RS_DX[f], cy = g_rs.wy[id] - VF_RS_DY[f], cz = g_rs.wz[id] - VF_RS_DZ[f];
            uint16_t cid = vf_cont_hash_find(&g_cont, pack_blk_key(cx, cy, cz));
            uint8_t lvl = 0u;
            if (cid < VF_CONT_MAX) {
                uint32_t non_empty = (uint32_t)__builtin_popcount(g_cont.hdrs[cid].non_empty_mask);
                uint32_t sc = g_cont.hdrs[cid].slot_count ? g_cont.hdrs[cid].slot_count : 1u;
                lvl = (uint8_t)((non_empty * 15u + sc - 1u) / sc);
                if (lvl > 15u) lvl = 15u;
            }
            if (g_rs.ext_input[id] != lvl) {
                g_rs.ext_input[id] = lvl;
                vf_rs_wake_island(&g_rs, g_rs.island_id[id]);
            }
        }
    }

    /* Step Babbage Analytical Drums (WFE 0% CPU sleep + per-drum 16 ops/tick budget) */
    for (uint8_t d = 0u; d < VF_BB_MAX_DRUMS; ++d) {
        if (!g_bb_drums.used[d]) continue;
        uint16_t nid = g_bb_drums.node_id[d];
        if (nid >= VF_RS_MAX_NODES || !g_rs.used[nid] || g_rs.kind[nid] != VF_RS_KIND_DRUM) continue;
        int32_t dx = g_rs.wx[nid], dy = g_rs.wy[nid], dz = g_rs.wz[nid];
        uint8_t changed_mask = 0u;
        for (int p = 0; p < 6; ++p) {
            uint16_t nb = vf_rs_find(&g_rs, g_rs.body_id[nid], dx + VF_RS_DX[p], dy + VF_RS_DY[p], dz + VF_RS_DZ[p]);
            uint8_t v = (nb != VF_RS_NONE) ? g_rs.visual_power[nb] : 0u;
            if (v != g_bb_drums.in_port[d][p]) {
                g_bb_drums.in_port[d][p] = v;
                changed_mask |= (uint8_t)(1u << p);
            }
        }
        if (vf_bb_drum_step_tick(&g_bb_cards, &g_bb_drums, d, changed_mask)) {
            uint8_t best_out = 0u;
            int any_ch = 0;
            for (int p = 0; p < 6; ++p) {
                uint8_t ov = g_bb_drums.out_port[d][p];
                if (ov > best_out) best_out = ov;
                if (g_rs.drum_port_out[d][p] != ov) {
                    g_rs.drum_port_out[d][p] = ov;
                    any_ch = 1;
                }
            }
            if (any_ch || g_rs.net_val[nid] != best_out) {
                g_rs.net_val[nid] = best_out;
                g_rs.state[nid]   = best_out;
                vf_rs_wake_island(&g_rs, g_rs.island_id[nid]);
            }
        }
    }
    vf_rs_step(&g_rs);

    /* Process rising/falling edge actuators */
    for (uint16_t ui = 0u; ui < g_rs.used_node_count; ++ui) {
        uint16_t id = g_rs.used_nodes[ui];
        if (!g_rs.used[id]) continue;
        uint8_t k  = g_rs.kind[id];
        int was_on = (g_rs.prev_state[id] > 0u);
        int is_on  = (g_rs.state[id] > 0u);
        if (k == VF_RS_KIND_PISTON || k == VF_RS_KIND_STICKY_PISTON) {
            if (is_on && !was_on)  rs_piston_try_push(id, k == VF_RS_KIND_STICKY_PISTON, 1);
            if (!is_on && was_on)  rs_piston_try_push(id, k == VF_RS_KIND_STICKY_PISTON, 0);
        } else if (k == VF_RS_KIND_TNT && is_on && !was_on) {
            rs_tnt_detonate(g_rs.wx[id], g_rs.wy[id], g_rs.wz[id]);
        } else if (k == VF_RS_KIND_CONTAINER_IO) {
            int p_now = (g_rs.visual_power[id] > 0u);
            if (p_now && !was_on) {
                g_rs.state[id] = 15u;
                uint16_t cid = vf_cont_hash_find(&g_cont, pack_blk_key(g_rs.wx[id], g_rs.wy[id], g_rs.wz[id]));
                if (cid < VF_CONT_MAX && g_cont.hdrs[cid].type == VF_CONT_DISPENSER) {
                    vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
                    for (uint32_t i = 0u; sl && i < g_cont.hdrs[cid].slot_count; ++i) {
                        if (sl[i].count == 0u || sl[i].item_id == 0u) continue;
                        uint16_t iid = sl[i].item_id;
                        uint16_t itex = vf_stone_get_tool_tex(iid, sl[i].flags);
                        uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, itex,
                                                        (float)g_rs.wx[id] + 0.5f, (float)g_rs.wy[id] + 1.1f, (float)g_rs.wz[id] + 0.5f,
                                                        0.0f, 3.8f, 0.0f,
                                                        0.18f, 0.36f, 4.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
                        if (bid != UINT32_MAX) {
                            g_phys.tiles[bid >> 3u].item_id[bid & 7u] = iid;
                            g_phys.tiles[bid >> 3u].item_count[bid & 7u] = 1u;
                            g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.25f;
                        }
                        sl[i].count--;
                        if (sl[i].count == 0u) sl[i] = (vf_inv_slot_t){0,0,0};
                        cont_on_mutated(cid);
                        break;
                    }
                }
            } else if (!p_now) {
                g_rs.state[id] = 0u;
            }
        }
    }
}


/* ============================================================================
 * 8B/20 REDSTONE — Babbage Analytical Drum & Punch-Card UI Bridge
 * ============================================================================ */
int vf_stone_get_open_drum(void) { return g_open_drum; }
void vf_stone_close_drum(void)   { g_open_drum = -1; }

int vf_stone_drum_get_state(int drum_idx, uint8_t *out_pc, uint8_t *out_wait, uint8_t *out_wfe,
                            uint8_t *out_paused, uint8_t *out_card_id,
                            uint8_t out_regs8[8], uint8_t out_in6[6], uint8_t out_out6[6]) {
    if (drum_idx < 0 || drum_idx >= (int)VF_BB_MAX_DRUMS || !g_bb_drums.used[drum_idx]) return 0;
    if (out_pc)      *out_pc      = g_bb_drums.pc[drum_idx];
    if (out_wait)    *out_wait    = g_bb_drums.wait_ticks[drum_idx];
    if (out_wfe)     *out_wfe     = g_bb_drums.wfe_mask[drum_idx];
    if (out_paused)  *out_paused  = g_bb_drums.paused[drum_idx];
    if (out_card_id) *out_card_id = g_bb_drums.card_id[drum_idx];
    if (out_regs8)   memcpy(out_regs8, g_bb_drums.regs[drum_idx], 8u);
    if (out_in6)     memcpy(out_in6,   g_bb_drums.in_port[drum_idx], 6u);
    if (out_out6)    memcpy(out_out6,  g_bb_drums.out_port[drum_idx], 6u);
    return 1;
}

int vf_stone_drum_get_code(int drum_idx, uint16_t out_code64[64], char out_label[16]) {
    if (drum_idx < 0 || drum_idx >= (int)VF_BB_MAX_DRUMS || !g_bb_drums.used[drum_idx]) return 0;
    uint8_t cid = g_bb_drums.card_id[drum_idx];
    if (cid == 0u || !g_bb_cards.used[cid]) {
        if (out_code64) memset(out_code64, 0, sizeof(uint16_t) * 64u);
        if (out_label)  memcpy(out_label, "NO_CARD", 8u);
        return 0;
    }
    if (out_code64) memcpy(out_code64, g_bb_cards.code[cid], sizeof(uint16_t) * 64u);
    if (out_label)  memcpy(out_label,  g_bb_cards.label[cid], 16u);
    return 1;
}

/* action: 0=toggle pause, 1=single step, 2=reset, 3=load preset(arg0), 4=eject card to inv,
 *         5=insert fresh card, 6=cycle row(arg0) op, 7=cycle row(arg0) rd, 8=inc row(arg0) imm(arg1) */
void vf_stone_drum_ui_action(int drum_idx, int action, int arg0, int arg1) {
    if (drum_idx < 0 || drum_idx >= (int)VF_BB_MAX_DRUMS || !g_bb_drums.used[drum_idx]) return;
    uint8_t d = (uint8_t)drum_idx;
    if (action == 0) {
        g_bb_drums.paused[d] ^= 1u;
    } else if (action == 1) {
        int ch = 0;
        g_bb_drums.wfe_mask[d] = 0u;
        g_bb_drums.wait_ticks[d] = 0u;
        vf_bb_drum_exec_one(&g_bb_cards, &g_bb_drums, d, &ch);
    } else if (action == 2) {
        vf_bb_drum_reset(&g_bb_drums, d);
    } else if (action == 3) {
        uint8_t cid = g_bb_drums.card_id[d];
        if (cid == 0u) { cid = vf_bb_card_alloc(&g_bb_cards, "PRESET"); g_bb_drums.card_id[d] = cid; }
        if (cid > 0u) {
            vf_bb_card_load_preset(&g_bb_cards, cid, arg0);
            vf_bb_drum_reset(&g_bb_drums, d);
        }
    } else if (action == 4) {
        uint8_t cid = g_bb_drums.card_id[d];
        if (cid > 0u && g_rs_rt_start > 0u) {
            uint16_t card_item = (uint16_t)(g_rs_rt_start + 25u);
            for (int i = 0; i < 36; ++i) {
                if (g_inv[i].count == 0u || g_inv[i].item_id == VF_ST_AIR) {
                    g_inv[i].item_id = card_item;
                    g_inv[i].count   = 1u;
                    g_inv[i].flags   = cid;
                    g_bb_drums.card_id[d] = 0u;
                    vf_bb_drum_reset(&g_bb_drums, d);
                    break;
                }
            }
        }
    } else if (action == 5) {
        uint8_t cid = vf_bb_card_alloc(&g_bb_cards, "CUSTOM");
        if (cid > 0u) {
            g_bb_drums.card_id[d] = cid;
            vf_bb_drum_reset(&g_bb_drums, d);
        }
    } else if (action >= 6 && action <= 8) {
        uint8_t cid = g_bb_drums.card_id[d];
        if (cid == 0u || !g_bb_cards.used[cid] || arg0 < 0 || arg0 >= 64) return;
        uint16_t ins = g_bb_cards.code[cid][arg0];
        if (action == 6) {
            uint8_t op = (uint8_t)(((ins >> 12u) + 1u) & 15u);
            ins = (uint16_t)((ins & 0x0FFFu) | ((uint16_t)op << 12u));
        } else if (action == 7) {
            uint8_t rd = (uint8_t)(((ins >> 9u) + 1u) & 7u);
            ins = (uint16_t)((ins & 0xF1FFu) | ((uint16_t)rd << 9u));
        } else if (action == 8) {
            uint8_t lo = (uint8_t)((ins + (uint32_t)arg1) & 0xFFu);
            ins = (uint16_t)((ins & 0xFF00u) | lo);
        }
        g_bb_cards.code[cid][arg0] = ins;
    }
    if (action >= 1 && action <= 5) {
        uint16_t nid = g_bb_drums.node_id[d];
        if (nid < VF_RS_MAX_NODES && g_rs.used[nid] && g_rs.kind[nid] == VF_RS_KIND_DRUM) {
            uint8_t best_out = 0u;
            for (int p = 0; p < 6; ++p) {
                uint8_t ov = g_bb_drums.out_port[d][p];
                if (ov > best_out) best_out = ov;
                g_rs.drum_port_out[d][p] = ov;
            }
            g_rs.net_val[nid] = best_out;
            g_rs.state[nid]   = best_out;
            vf_rs_wake_island(&g_rs, g_rs.island_id[nid]);
        }
    }
}

int vf_stone_get_look_rs_hud(char *out_buf, int cap) {
    if (!out_buf || cap <= 1 || !g_hit_valid) { if (out_buf && cap > 0) out_buf[0] = '\0'; return 0; }
    uint16_t rid = vf_rs_find(&g_rs, 0u, g_hit_x, g_hit_y, g_hit_z);
    if (rid == VF_RS_NONE) { out_buf[0] = '\0'; return 0; }
    static const char *DIR4[4] = { "N", "S", "E", "W" };
    static const char *ALU8[8] = { "ADD+", "SUB-", "AND&", "OR|", "XOR^", "SHL<", "SHR>", "CMP=" };
    uint8_t rk = g_rs.kind[rid];
    uint8_t pwr = g_rs.visual_power[rid];
    uint8_t f = g_rs.facing[rid] & 3u;
    if (rk == VF_RS_KIND_BUS) {
        snprintf(out_buf, (size_t)cap, "ШИНА [SIG:%u]  MASK:0x%02X  |  Shift+ПКМ: грань", (unsigned)pwr, (unsigned)g_rs.conn_mask[rid]);
        return 1;
    } else if (rk == VF_RS_KIND_MUX) {
        snprintf(out_buf, (size_t)cap, "MUX [%s%s] OUT:%u  |  Shift+ПКМ: зеркало", DIR4[f], g_rs.mirror[rid] ? " MIR" : "", (unsigned)pwr);
        return 1;
    } else if (rk == VF_RS_KIND_REG) {
        snprintf(out_buf, (size_t)cap, "REG [%s%s] Q:%u  |  Shift+ПКМ: зеркало", DIR4[f], g_rs.mirror[rid] ? " MIR" : "", (unsigned)pwr);
        return 1;
    } else if (rk == VF_RS_KIND_ALU) {
        snprintf(out_buf, (size_t)cap, "ALU [%s %s%s] OUT:%u  |  ПКМ: режим", ALU8[g_rs.param[rid] & 7u], DIR4[f], g_rs.mirror[rid] ? " MIR" : "", (unsigned)pwr);
        return 1;
    } else if (rk == VF_RS_KIND_DRUM) {
        uint8_t d = g_rs.drum_id[rid];
        if (d < VF_BB_MAX_DRUMS && g_bb_drums.used[d]) {
            const char *st = g_bb_drums.paused[d] ? "PAUSE" : (g_bb_drums.wfe_mask[d] ? "WFE(0%)" : (g_bb_drums.wait_ticks[d] ? "WAIT" : "RUN"));
            snprintf(out_buf, (size_t)cap, "БАРАБАН #%u [%s PC:%02u] OUT N:%u S:%u E:%u W:%u  |  ПКМ: редактор",
                     (unsigned)d, st, (unsigned)g_bb_drums.pc[d],
                     (unsigned)g_bb_drums.out_port[d][0], (unsigned)g_bb_drums.out_port[d][1],
                     (unsigned)g_bb_drums.out_port[d][2], (unsigned)g_bb_drums.out_port[d][3]);
            return 1;
        }
    } else if (rk == VF_RS_KIND_WIRE) {
        snprintf(out_buf, (size_t)cap, "ПЫЛЬ [SIG:%u/15]", (unsigned)pwr);
        return 1;
    }
    out_buf[0] = '\0';
    return 0;
}

