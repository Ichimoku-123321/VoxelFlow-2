#include "vf_redstone.h"

/* ============================================================================
 * VoxelFlow 8A/8B/8D — Redstone Node Pool & Open-Addressed Spatial Hash
 *  - Moved out of vf_redstone.h to keep header compact (<= 380 lines)
 *  - Pure C11 DOD, zero malloc/free, O(1) backward-shift hash deletion
 * ============================================================================ */

void vf_rs_init(vf_rs_world_t *rs) {
    memset(rs, 0, sizeof(*rs));
    memset(rs->port_slot, VF_RS_PORT_NONE, sizeof(rs->port_slot));
    for (uint32_t i = 0u; i < VF_RS_HASH_CAP; ++i) rs->hash_val[i] = VF_RS_NONE;
    for (uint32_t i = 0u; i < VF_RS_WHEEL_SLOTS; ++i) rs->wheel_head[i] = -1;
    for (uint32_t i = 0u; i + 1u < VF_RS_MAX_EVENTS; ++i) rs->events[i].next = (int16_t)(i + 1u);
    rs->events[VF_RS_MAX_EVENTS - 1u].next = -1;
    rs->ev_free_head = 0;
}

void vf_rs_hash_insert(vf_rs_world_t *rs, uint64_t k, uint16_t id) {
    uint32_t h = vf_rs_hash64(k);
    for (uint32_t step = 0u; step < VF_RS_HASH_CAP; ++step) {
        uint32_t idx = (h + step) & VF_RS_HASH_MASK;
        if (rs->hash_val[idx] == VF_RS_NONE) {
            rs->hash_key[idx] = k;
            rs->hash_val[idx] = id;
            return;
        }
    }
}

/* O(1) backward-shift deletion: zero tombstones, zero full-table rebuilds */
void vf_rs_hash_erase(vf_rs_world_t *rs, uint64_t k) {
    uint32_t h = vf_rs_hash64(k);
    uint32_t hole = VF_RS_HASH_CAP;
    for (uint32_t step = 0u; step < VF_RS_HASH_CAP; ++step) {
        uint32_t idx = (h + step) & VF_RS_HASH_MASK;
        if (rs->hash_val[idx] == VF_RS_NONE) return;
        if (rs->hash_key[idx] == k) { hole = idx; break; }
    }
    if (hole == VF_RS_HASH_CAP) return;

    for (uint32_t step = 1u; step < VF_RS_HASH_CAP; ++step) {
        uint32_t cur = (hole + step) & VF_RS_HASH_MASK;
        uint16_t v   = rs->hash_val[cur];
        if (v == VF_RS_NONE) break;
        uint32_t ideal     = vf_rs_hash64(rs->hash_key[cur]);
        uint32_t dist_cur  = (cur - ideal) & VF_RS_HASH_MASK;
        uint32_t dist_hole = (cur - hole)  & VF_RS_HASH_MASK;
        if (dist_cur >= dist_hole) {
            rs->hash_key[hole] = rs->hash_key[cur];
            rs->hash_val[hole] = v;
            hole = cur;
            step = 0u;
        }
    }
    rs->hash_val[hole] = VF_RS_NONE;
}

void vf_rs_hash_rebuild(vf_rs_world_t *rs) {
    for (uint32_t i = 0u; i < VF_RS_HASH_CAP; ++i) rs->hash_val[i] = VF_RS_NONE;
    for (uint16_t id = 0u; id < VF_RS_MAX_NODES; ++id) {
        if (rs->used[id]) vf_rs_hash_insert(rs, rs->key[id], id);
    }
}

uint16_t vf_rs_set_node(vf_rs_world_t *rs, uint16_t body_id, int32_t x, int32_t y, int32_t z,
                        uint8_t kind, uint8_t facing, uint8_t param)
{
    uint16_t id = vf_rs_find(rs, body_id, x, y, z);
    if (kind == VF_RS_KIND_NONE) {
        if (id != VF_RS_NONE) {
            vf_rs_hash_erase(rs, rs->key[id]);
            rs->used[id]         = 0u;
            rs->net_val[id]      = 0u;
            rs->pending_val[id]  = 0u;
            rs->visual_power[id] = 0u;
            rs->state[id]        = 0u;
            rs->prev_state[id]   = 0u;
            rs->burnout_cd[id]   = 0u;
            if (rs->port_slot[id] >= VF_RS_HELM_SLOT_BASE && rs->port_slot[id] < VF_RS_MAX_PORT_SLOTS) {
                uint8_t ps = rs->port_slot[id];
                memset(rs->port_out[ps], 0, 8u);
                rs->helm_slot_mask &= ~(1ULL << (uint32_t)(ps - VF_RS_HELM_SLOT_BASE));
            }
            rs->port_slot[id]    = VF_RS_PORT_NONE;
            if (rs->node_count > 0u) rs->node_count--;
            rs->dirty_graph = 1u;
        }
        return VF_RS_NONE;
    }

    int is_new = 0;
    if (id == VF_RS_NONE) {
        for (uint32_t k = 0u; k < VF_RS_MAX_NODES; ++k) {
            uint16_t cand = (uint16_t)((rs->free_hint + k) & VF_RS_NODE_MASK);
            if (!rs->used[cand]) {
                id = cand;
                rs->free_hint = (uint16_t)((cand + 1u) & VF_RS_NODE_MASK);
                break;
            }
        }
        if (id == VF_RS_NONE) return VF_RS_NONE;
        rs->used[id] = 1u;
        rs->node_count++;
        is_new = 1;
    }

    uint8_t init_pwr     = (uint8_t)(0u - (uint32_t)(kind == VF_RS_KIND_BLOCK || kind == VF_RS_KIND_TORCH)) & 15u;
    rs->kind[id]         = kind;
    rs->facing[id]       = (kind == VF_RS_KIND_HELM) ? (facing & 3u) : (facing & 7u);
    rs->param[id]        = param;
    rs->state[id]        = init_pwr;
    rs->prev_state[id]   = 0u;
    rs->net_val[id]      = init_pwr;
    rs->pending_val[id]  = init_pwr;
    rs->visual_power[id] = init_pwr;
    rs->ext_input[id]    = (uint8_t)(0u - (uint32_t)(kind == VF_RS_KIND_BLOCK)) & 15u;
    rs->burnout_cnt[id]  = 0u;
    rs->burnout_cd[id]   = 0u;
    rs->port_slot[id]    = VF_RS_PORT_NONE;
    rs->conn_mask[id]    = 0x3Fu;
    rs->mirror[id]       = 0u;
    rs->prev_clk[id]     = 0u;
    rs->drum_id[id]      = 0xFFu;
    rs->body_id[id]      = body_id;
    rs->wx[id]           = x;
    rs->wy[id]           = y;
    rs->wz[id]           = z;
    rs->key[id]          = vf_rs_pack_key(body_id, x, y, z);
    if (is_new) vf_rs_hash_insert(rs, rs->key[id], id);
    rs->dirty_graph = 1u;
    return id;
}
