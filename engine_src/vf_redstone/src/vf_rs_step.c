#include "vf_redstone.h"

void vf_rs_step(vf_rs_world_t *rs) {
    vf_rs_compile_dirty(rs);
    rs->tick++;

    /* 1. Reset per-island token buckets */
    for (uint16_t i = 0u; i < rs->island_count; ++i) {
        rs->islands[i].budget_left = VF_RS_ISLAND_BUDGET;
        rs->islands[i].throttled   = 0u;
    }

    /* 2. Pop due events from O(1) Timing Wheel */
    uint32_t slot = rs->tick & VF_RS_WHEEL_MASK;
    int16_t cur = rs->wheel_head[slot];
    rs->wheel_head[slot] = -1;
    while (cur >= 0) {
        vf_rs_event_t ev = rs->events[cur];
        int16_t nxt = ev.next;
        rs->events[cur].next = rs->ev_free_head;
        rs->ev_free_head = cur;

        if (ev.net_id < VF_RS_MAX_NETS && rs->used[ev.net_id]) {
            uint8_t isl = (uint8_t)ev.island_id;
            if (ev.kind == 2u) {
                /* Burnout cooldown expired: revive gate */
                rs->burnout_cd[ev.net_id] = 0u;
                vf_rs_wake_island(rs, isl);
            } else if (rs->islands[isl].budget_left > 0u) {
                rs->islands[isl].budget_left--;
                if (ev.kind == 1u) {
                    rs->ext_input[ev.net_id]   = ev.new_val;
                    rs->pending_val[ev.net_id] = ev.new_val;
                }
                if (rs->net_val[ev.net_id] != ev.new_val) {
                    rs->net_val[ev.net_id] = ev.new_val;
                    rs->state[ev.net_id]   = ev.new_val;
                    vf_rs_wake_island(rs, isl);
                }
            } else {
                rs->islands[isl].throttled = 1u;
                vf_rs_schedule(rs, ev.net_id, isl, ev.new_val, ev.kind, 4u);
            }
        }
        cur = nxt;
    }

    /* 2b. Sync IMU sensors (ext_input -> net_val/state/visual_power) before bridges & island eval */
    for (uint8_t ii = 0u; ii < rs->imu_count; ++ii) {
        uint16_t id = rs->imu_nodes[ii];
        if (id < VF_RS_MAX_NODES && rs->used[id] && rs->kind[id] == VF_RS_KIND_IMU) {
            uint8_t iv = rs->ext_input[id];
            rs->net_val[id]      = iv;
            rs->state[id]        = iv;
            rs->visual_power[id] = iv;
        }
    }

    /* 3. Apply docking bridges (8D Aeronautics cross-island links) */
    for (uint16_t b = 0u; b < rs->bridge_count; ++b) {
        if (!rs->bridges[b].active) continue;
        uint16_t s = rs->bridges[b].src_net, d = rs->bridges[b].dst_net;
        if (s < VF_RS_MAX_NETS && d < VF_RS_MAX_NETS && rs->used[s] && rs->used[d]) {
            uint8_t sk = rs->kind[s];
            uint8_t sv = (sk == VF_RS_KIND_WIRE || sk == VF_RS_KIND_BUS)
                       ? rs->state[s] : rs->net_val[s];
            if (rs->net_val[d] != sv) {
                rs->net_val[d]     = sv;
                rs->pending_val[d] = sv;
                vf_rs_wake_island(rs, rs->island_id[d]);
            }
        }
    }

    /* 4. Evaluate only ACTIVE islands via 4x64-bit active_mask (0% CPU for sleeping circuits!) */
    for (uint32_t w = 0u; w < 4u; ++w) {
        uint64_t mask = rs->active_mask[w];
        rs->active_mask[w] = 0ULL;
        while (mask) {
            uint32_t bit = (uint32_t)__builtin_ctzll(mask);
            mask &= (mask - 1ULL);
            uint8_t isl = (uint8_t)((w << 6u) | bit);
            if (isl >= rs->island_count) continue;
            vf_rs_island_t *is = &rs->islands[isl];
            uint16_t end = (uint16_t)(is->op_start + is->op_count);
            for (uint16_t oi = is->op_start; oi < end; ++oi) {
                if (is->budget_left == 0u) { is->throttled = 1u; break; }
                is->budget_left--;
                vf_rs_op_t op = rs->ops[oi];
                uint16_t dst = op.dst;
                if (rs->burnout_cd[dst] > 0u) continue;

                switch (op.op) {
                    case VF_RS_OP_NOT: {
                        uint8_t inp    = vf_rs_eval_slice(rs, rs->drv_start[dst], rs->drv_count[dst]);
                        uint8_t target = (uint8_t)(0u - (uint32_t)(inp == 0u)) & 15u;
                        if (target != rs->pending_val[dst]) {
                            rs->burnout_cnt[dst]++;
                            if (rs->burnout_cnt[dst] > 8u) {
                                rs->burnout_cd[dst]  = 32u;
                                rs->burnout_cnt[dst] = 0u;
                                rs->pending_val[dst] = 0u;
                                vf_rs_schedule(rs, dst, isl, 0u, 0u, 2u);
                                vf_rs_schedule(rs, dst, isl, 0u, 2u, 32u);
                            } else if (vf_rs_schedule(rs, dst, isl, target, 0u, 2u)) {
                                rs->pending_val[dst] = target;
                            }
                        }
                        break;
                    }
                    case VF_RS_OP_REPEATER: {
                        uint8_t locked = vf_rs_eval_slice(rs, rs->side_drv_start[dst], rs->side_drv_count[dst]);
                        if (locked == 0u) {
                            uint8_t inp    = vf_rs_eval_slice(rs, rs->drv_start[dst], rs->drv_count[dst]);
                            uint8_t target = (uint8_t)(0u - (uint32_t)(inp > 0u)) & 15u;
                            uint32_t dly   = (uint32_t)((op.flags >> 1u) & 7u) << 1u;
                            if (dly < 2u) dly = 2u;
                            if (target != rs->pending_val[dst]) {
                                if (vf_rs_schedule(rs, dst, isl, target, 0u, dly)) {
                                    rs->pending_val[dst] = target;
                                }
                            }
                        }
                        break;
                    }
                    case VF_RS_OP_CMP_CMP:
                    case VF_RS_OP_CMP_SUB: {
                        uint8_t rear   = vf_rs_eval_slice(rs, rs->drv_start[dst], rs->drv_count[dst]);
                        uint8_t ext    = rs->ext_input[dst];
                        uint8_t a      = (ext > rear) ? ext : rear;
                        uint8_t b      = vf_rs_eval_slice(rs, rs->side_drv_start[dst], rs->side_drv_count[dst]);
                        uint8_t is_sub = (uint8_t)(op.op == VF_RS_OP_CMP_SUB);
                        uint8_t m_cmp  = (uint8_t)(0u - (uint32_t)(a >= b));
                        uint8_t m_sub  = (uint8_t)(0u - (uint32_t)(a > b));
                        uint8_t r_cmp  = (uint8_t)(a & m_cmp);
                        uint8_t r_sub  = (uint8_t)((uint8_t)(a - b) & m_sub);
                        uint8_t ms     = (uint8_t)(0u - (uint32_t)is_sub);
                        uint8_t target = (uint8_t)((r_sub & ms) | (r_cmp & (uint8_t)~ms));
                        if (target != rs->pending_val[dst]) {
                            if (vf_rs_schedule(rs, dst, isl, target, 0u, 2u)) {
                                rs->pending_val[dst] = target;
                            }
                        }
                        break;
                    }
                    case VF_RS_OP_MUX:
                    case VF_RS_OP_ALU: {
                        uint8_t a = vf_rs_eval_slice(rs, rs->drv_start[dst], rs->drv_count[dst]);
                        uint8_t b = vf_rs_eval_slice(rs, rs->side_drv_start[dst], rs->side_drv_count[dst]);
                        uint8_t res;
                        if (op.op == VF_RS_OP_MUX) {
                            uint8_t sel = vf_rs_eval_slice(rs, rs->c_drv_start[dst], rs->c_drv_count[dst]);
                            uint8_t m   = (uint8_t)(0u - (uint32_t)(sel != 0u));
                            res         = (uint8_t)((b & m) | (a & (uint8_t)~m));
                        } else {
                            res = vf_alu_eval((uint8_t)((op.flags >> 1u) & 7u), a, b);
                        }
                        if (op.flags & VF_RS_OP_FLAG_CYCLE_BREAK) {
                            if (res != rs->pending_val[dst]) {
                                rs->burnout_cnt[dst]++;
                                if (rs->burnout_cnt[dst] > 8u) {
                                    rs->burnout_cd[dst]  = 32u;
                                    rs->burnout_cnt[dst] = 0u;
                                    rs->pending_val[dst] = 0u;
                                    vf_rs_schedule(rs, dst, isl, 0u, 0u, 1u);
                                    vf_rs_schedule(rs, dst, isl, 0u, 2u, 32u);
                                } else if (vf_rs_schedule(rs, dst, isl, res, 0u, 1u)) {
                                    rs->pending_val[dst] = res;
                                }
                            }
                        } else {
                            rs->net_val[dst]     = res;
                            rs->pending_val[dst] = res;
                            rs->state[dst]       = res;
                        }
                        break;
                    }
                    case VF_RS_OP_REG: {
                        uint8_t d_in   = vf_rs_eval_slice(rs, rs->drv_start[dst], rs->drv_count[dst]);
                        uint8_t clk    = (uint8_t)(vf_rs_eval_slice(rs, rs->side_drv_start[dst], rs->side_drv_count[dst]) > 0u);
                        uint8_t rst    = (uint8_t)(vf_rs_eval_slice(rs, rs->c_drv_start[dst], rs->c_drv_count[dst]) > 0u);
                        uint8_t rise   = (uint8_t)((rs->prev_clk[dst] ^ 1u) & clk);
                        rs->prev_clk[dst] = clk;
                        uint8_t do_upd = (uint8_t)(rst | rise);
                        uint8_t m_rst  = (uint8_t)(0u - (uint32_t)rst);
                        uint8_t target = (uint8_t)(d_in & (uint8_t)~m_rst);
                        if (do_upd && target != rs->pending_val[dst]) {
                            if (vf_rs_schedule(rs, dst, isl, target, 0u, 1u)) {
                                rs->pending_val[dst] = target;
                            }
                        }
                        break;
                    }
                    default: break;
                }
            }
        }
    }

    /* 5. Decay burnout counters & refresh visual_power[] / wire_dist[] over DENSE used_nodes[] only */
    int decay_burn = ((rs->tick & 15u) == 0u);

    for (uint16_t ui = 0u; ui < rs->used_node_count; ++ui) {
        uint16_t id = rs->used_nodes[ui];
        if (decay_burn && rs->burnout_cnt[id] > 0u) rs->burnout_cnt[id]--;
        rs->prev_state[id] = rs->state[id];
        uint8_t k = rs->kind[id];
        if (k == VF_RS_KIND_WIRE) {
            uint8_t wd = 15u;
            uint8_t p = vf_rs_eval_slice_wire(rs, rs->drv_start[id], rs->drv_count[id], &wd);
            rs->visual_power[id] = p;
            rs->wire_dist[id]    = wd;
            rs->state[id]        = p;
        } else if (k == VF_RS_KIND_BUS || k == VF_RS_KIND_ANCHOR || k == VF_RS_KIND_HINGE ||
                   k == VF_RS_KIND_SLIDER || k == VF_RS_KIND_COUPLER ||
                   k == VF_RS_KIND_PROPELLER || k == VF_RS_KIND_BALLOON) {
            uint8_t p = vf_rs_eval_slice(rs, rs->drv_start[id], rs->drv_count[id]);
            rs->visual_power[id] = p;
            rs->state[id]        = p;
        } else if (k == VF_RS_KIND_IMU) {
            uint8_t iv = rs->ext_input[id];
            rs->net_val[id]      = iv;
            rs->state[id]        = iv;
            rs->visual_power[id] = iv;
        } else {
            rs->visual_power[id] = rs->net_val[id];
        }
    }
}

