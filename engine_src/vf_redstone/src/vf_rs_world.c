#include "vf_redstone_internal.h"

uint16_t g_seated_helm_nid = VF_RS_NONE;

/* Right-hand rule (Front x Up = Right): [facing & 3][ch 0..3] -> world_port (0..3)
 * ch0=Front(W/S), ch1=Right(A/D), ch2=Left(Space/Shift), ch3=Back(LMB/RMB) */
static const uint8_t VF_HELM_SIDE_LUT[4][4] = {
    { 0u, 2u, 3u, 1u }, /* 0: N(-Z) */
    { 1u, 3u, 2u, 0u }, /* 1: S(+Z) */
    { 2u, 1u, 0u, 3u }, /* 2: E(+X) */
    { 3u, 0u, 1u, 2u }  /* 3: W(-X) */
};

uint8_t vf_rs_helm_alloc_slot(vf_rs_world_t *rs, uint16_t nid) {
    if (!rs || nid >= VF_RS_MAX_NODES || !rs->used[nid]) return VF_RS_PORT_NONE;
    uint8_t cur = rs->port_slot[nid];
    if (cur >= VF_RS_HELM_SLOT_BASE && cur < VF_RS_MAX_PORT_SLOTS) return cur;
    uint64_t inv = ~rs->helm_slot_mask;
    if (inv == 0ULL) return VF_RS_PORT_NONE;
    uint32_t bit = (uint32_t)__builtin_ctzll(inv);
    rs->helm_slot_mask |= (1ULL << bit);
    uint8_t slot = (uint8_t)(VF_RS_HELM_SLOT_BASE + bit);
    rs->port_slot[nid] = slot;
    memset(rs->port_out[slot], 0, 8u);
    return slot;
}

void vf_rs_helm_free_slot(vf_rs_world_t *rs, uint16_t nid) {
    if (!rs || nid >= VF_RS_MAX_NODES) return;
    uint8_t slot = rs->port_slot[nid];
    if (slot >= VF_RS_HELM_SLOT_BASE && slot < VF_RS_MAX_PORT_SLOTS) {
        uint32_t bit = (uint32_t)(slot - VF_RS_HELM_SLOT_BASE);
        memset(rs->port_out[slot], 0, 8u);
        rs->helm_slot_mask &= ~(1ULL << bit);
        rs->port_slot[nid] = VF_RS_PORT_NONE;
        if (rs->used[nid]) vf_rs_wake_island(rs, rs->island_id[nid]);
    }
}

void vf_rs_helm_set_inputs(vf_rs_world_t *rs, uint16_t nid,
                           uint8_t w, uint8_t s, uint8_t a, uint8_t d,
                           uint8_t sp, uint8_t sh, uint8_t lmb, uint8_t rmb)
{
    if (!rs || nid >= VF_RS_MAX_NODES || !rs->used[nid] || rs->kind[nid] != VF_RS_KIND_HELM) return;
    uint8_t slot = rs->port_slot[nid];
    if (slot < VF_RS_HELM_SLOT_BASE || slot >= VF_RS_MAX_PORT_SLOTS) return;
    w   = (uint8_t)(w   != 0u); s   = (uint8_t)(s   != 0u);
    a   = (uint8_t)(a   != 0u); d   = (uint8_t)(d   != 0u);
    sp  = (uint8_t)(sp  != 0u); sh  = (uint8_t)(sh  != 0u);
    lmb = (uint8_t)(lmb != 0u); rmb = (uint8_t)(rmb != 0u);

    uint8_t ch0 = (uint8_t)(int8_t)(((int)w  - (int)s)  * 127);
    uint8_t ch1 = (uint8_t)(int8_t)(((int)d  - (int)a)  * 127);
    uint8_t ch2 = (uint8_t)(int8_t)(((int)sp - (int)sh) * 127);
    uint8_t ch3 = (uint8_t)((0u - (uint32_t)rmb) | ((0u - (uint32_t)lmb) & 127u));

    const uint8_t *lut = VF_HELM_SIDE_LUT[rs->facing[nid] & 3u];
    uint8_t *po = rs->port_out[slot];
    uint8_t p0 = lut[0], p1 = lut[1], p2 = lut[2], p3 = lut[3];
    uint8_t changed = (uint8_t)((po[p0] ^ ch0) | (po[p1] ^ ch1) | (po[p2] ^ ch2) | (po[p3] ^ ch3));
    po[p0] = ch0;
    po[p1] = ch1;
    po[p2] = ch2;
    po[p3] = ch3;
    po[4]  = 0u;
    po[5]  = 0u;
    if (changed != 0u) {
        uint8_t best = ch0;
        if (ch1 > best) best = ch1;
        if (ch2 > best) best = ch2;
        if (ch3 > best) best = ch3;
        rs->net_val[nid] = best;
        rs->state[nid]   = best;
        vf_rs_wake_island(rs, rs->island_id[nid]);
    }
}

void vf_rs_helm_release(vf_rs_world_t *rs, uint16_t nid) {
    vf_rs_helm_set_inputs(rs, nid, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
}

void bb_ensure_procedural_textures(void) {
    if (g_bb_tex_uploaded) return;
    if (!g_vf_hooks.is_vk_active || !g_vf_hooks.is_vk_active()) return;
    uint8_t rgba16[16u * 16u * 4u];
    for (uint32_t layer = VF_RS8B_TEX_BASE; layer < VF_RS8B_TEX_BASE + 16u; ++layer) {
        vf_bb_gen_tex16(layer, rgba16);
        if (g_vf_hooks.upload_sprite_rgba) g_vf_hooks.upload_sprite_rgba(layer, rgba16, 16u, 16u);
        if (g_vf_hooks.upload_ui_icon)     g_vf_hooks.upload_ui_icon(layer, rgba16);
    }
    /* Procedural 16x16 textures for subspace_anchor (1352) & hinge_360 (1353) — steel/titanium + cyan/gold axis markers */
    for (int kind = 0; kind < 2; ++kind) {
        uint32_t layer = (kind == 0) ? VF_RS8B_TEX_ANCHOR : VF_RS8B_TEX_HINGE;
        for (int y = 0; y < 16; ++y) {
            for (int x = 0; x < 16; ++x) {
                uint8_t *px = &rgba16[(y * 16 + x) * 4];
                int border = (x == 0 || y == 0 || x == 15 || y == 15);
                int cross  = (x == 7 || x == 8 || y == 7 || y == 8);
                int core   = (x >= 5 && x <= 10 && y >= 5 && y <= 10);
                if (kind == 0) { /* subspace_anchor: dark steel frame + cyan core + top arrow */
                    px[0] = border ? 48u : (core ? 40u : (cross ? 90u : 68u));
                    px[1] = border ? 56u : (core ? 210u : (cross ? 140u : 76u));
                    px[2] = border ? 70u : (core ? 245u : (cross ? 175u : 92u));
                    if (y >= 2 && y <= 4 && (x == 7 || x == 8)) { px[0] = 240u; px[1] = 210u; px[2] = 64u; }
                } else { /* hinge_360: brushed steel + gold rotation ring + center axle */
                    int dx = x - 7, dy = y - 7;
                    int r2 = dx * dx + dy * dy;
                    int ring = (r2 >= 18 && r2 <= 30);
                    int axle = (r2 <= 4);
                    px[0] = border ? 54u : (axle ? 36u : (ring ? 235u : 86u));
                    px[1] = border ? 58u : (axle ? 190u : (ring ? 185u : 92u));
                    px[2] = border ? 66u : (axle ? 235u : (ring ? 48u : 102u));
                }
                px[3] = 255u;
            }
        }
        if (g_vf_hooks.upload_sprite_rgba) g_vf_hooks.upload_sprite_rgba(layer, rgba16, 16u, 16u);
        if (g_vf_hooks.upload_ui_icon)     g_vf_hooks.upload_ui_icon(layer, rgba16);
    }
    for (uint32_t layer = VF_RS8B_TEX_HELM; layer <= VF_RS8B_TEX_BALLOON; ++layer) {
        vf_bb_gen_tex16(layer, rgba16);
        if (g_vf_hooks.upload_sprite_rgba) g_vf_hooks.upload_sprite_rgba(layer, rgba16, 16u, 16u);
        if (g_vf_hooks.upload_ui_icon)     g_vf_hooks.upload_ui_icon(layer, rgba16);
    }
    g_bb_tex_uploaded = 1;
}


void rs_sync_block_at_body(uint16_t body_id, int32_t wx, int32_t wy, int32_t wz, uint16_t cell) {
    uint16_t bid  = VF_CELL_ID(cell);
    uint8_t  meta = VF_CELL_META(cell);
    uint8_t  rk   = rs_kind_for_block(bid);
    uint8_t  param = (rk == VF_RS_KIND_REPEATER) ? 1u : 0u;
    uint16_t prev_id = vf_rs_find(&g_rs, body_id, wx, wy, wz);
    if (prev_id != VF_RS_NONE && g_rs.kind[prev_id] == VF_RS_KIND_DRUM && rk != VF_RS_KIND_DRUM) {
        uint8_t d = g_rs.drum_id[prev_id];
        if (d < VF_BB_MAX_DRUMS) {
            vf_bb_card_free(&g_bb_cards, g_bb_drums.card_id[d]);
            vf_bb_drum_free(&g_bb_drums, d);
            memset(g_rs.port_out[d], 0, VF_BB_PORTS);
            g_rs.port_slot[prev_id] = VF_RS_PORT_NONE;
            if (g_open_drum == (int)d) g_open_drum = -1;
        }
    }
    if (prev_id != VF_RS_NONE && g_rs.kind[prev_id] == VF_RS_KIND_HELM && rk != VF_RS_KIND_HELM) {
        vf_rs_helm_release(&g_rs, prev_id);
        vf_rs_helm_free_slot(&g_rs, prev_id);
        if (g_seated_helm_nid == prev_id) g_seated_helm_nid = VF_RS_NONE;
    }
    if (prev_id != VF_RS_NONE && (g_rs.kind[prev_id] == VF_RS_KIND_HINGE || g_rs.kind[prev_id] == VF_RS_KIND_SLIDER) && rk != g_rs.kind[prev_id]) {
        if (g_vf_hooks.on_hinge_detach) g_vf_hooks.on_hinge_detach(prev_id);
    }
    uint16_t nid = vf_rs_set_node(&g_rs, body_id, wx, wy, wz, rk, meta & 7u, param);
    if (nid != VF_RS_NONE && rk == VF_RS_KIND_DRUM && g_rs.drum_id[nid] == 0xFFu) {
        uint8_t d = vf_bb_drum_alloc(&g_bb_drums, nid);
        g_rs.drum_id[nid] = d;
        if (d < VF_BB_MAX_DRUMS) {
            g_rs.port_slot[nid] = d;
            uint8_t cid = vf_bb_card_alloc(&g_bb_cards, "COUNTER_255");
            if (cid > 0u) {
                vf_bb_card_load_preset(&g_bb_cards, cid, 0);
                g_bb_drums.card_id[d] = cid;
            }
        }
    }
    if (nid != VF_RS_NONE && rk == VF_RS_KIND_HELM && g_rs.port_slot[nid] == VF_RS_PORT_NONE) {
        (void)vf_rs_helm_alloc_slot(&g_rs, nid);
    }
    if (nid != VF_RS_NONE && (rk == VF_RS_KIND_HINGE || rk == VF_RS_KIND_SLIDER) && prev_id != nid) {
        if (g_vf_hooks.on_hinge_attach) g_vf_hooks.on_hinge_attach(body_id, wx, wy, wz, meta & 7u, nid);
    }

    /* Notify adjacent Observers looking at (wx, wy, wz) -> 2-tick pulse 15 */
    for (int d = 0; d < 6; ++d) {
        uint16_t oid = vf_rs_find(&g_rs, body_id, wx + VF_RS_DX[d], wy + VF_RS_DY[d], wz + VF_RS_DZ[d]);
        if (oid != VF_RS_NONE && g_rs.kind[oid] == VF_RS_KIND_OBSERVER && g_rs.facing[oid] == (uint8_t)d) {
            g_rs.net_val[oid] = 15u;
            g_rs.state[oid]   = 15u;
            vf_rs_wake_island(&g_rs, g_rs.island_id[oid]);
            vf_rs_schedule(&g_rs, oid, g_rs.island_id[oid], 0u, 1u, 3u);
        }
    }
}


void rs_sync_block_at(int32_t wx, int32_t wy, int32_t wz, uint16_t cell) {
    rs_sync_block_at_body(0u, wx, wy, wz, cell);
}

void rs_step_world(void) {
    bb_ensure_procedural_textures();
    if (g_rs.node_count == 0u) return;
    vf_rs_compile_dirty(&g_rs);
    float ppos[3] = { 0.0f, 0.0f, 0.0f };
    if (g_vf_hooks.get_player_pos) g_vf_hooks.get_player_pos(ppos);
    int32_t pbx = (int32_t)floorf(ppos[0]);
    int32_t pby = (int32_t)floorf(ppos[1] + 0.05f);
    int32_t pbz = (int32_t)floorf(ppos[2]);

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
        } else if (k == VF_RS_KIND_IMU) {
            uint8_t iv = g_rs.ext_input[id];
            if (g_rs.net_val[id] != iv || g_rs.visual_power[id] != iv) {
                g_rs.net_val[id]      = iv;
                g_rs.state[id]        = iv;
                g_rs.visual_power[id] = iv;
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
                if (g_rs.port_out[d][p] != ov) {
                    g_rs.port_out[d][p] = ov;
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
            uint16_t card_item = (uint16_t)(g_rs_rt_start + VF_RS_PUNCHCARD_IDX);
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
                g_rs.port_out[d][p] = ov;
            }
            g_rs.net_val[nid] = best_out;
            g_rs.state[nid]   = best_out;
            vf_rs_wake_island(&g_rs, g_rs.island_id[nid]);
        }
    }
}

int vf_stone_get_look_rs_hud(char *out_buf, int cap) {
    if (!out_buf || cap <= 1 || !g_hit_valid) { if (out_buf && cap > 0) out_buf[0] = '\0'; return 0; }
    uint16_t rid = vf_rs_find(&g_rs, g_hit_body_id, g_hit_x, g_hit_y, g_hit_z);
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
    } else if (rk == VF_RS_KIND_HELM) {
        uint8_t ps = g_rs.port_slot[rid];
        int8_t c0 = 0, c1 = 0, c2 = 0; uint8_t c3 = 0u;
        if (ps >= VF_RS_HELM_SLOT_BASE && ps < VF_RS_MAX_PORT_SLOTS) {
            const uint8_t *lut = VF_HELM_SIDE_LUT[f];
            c0 = (int8_t)g_rs.port_out[ps][lut[0]];
            c1 = (int8_t)g_rs.port_out[ps][lut[1]];
            c2 = (int8_t)g_rs.port_out[ps][lut[2]];
            c3 = g_rs.port_out[ps][lut[3]];
        }
        snprintf(out_buf, (size_t)cap, "ШТУРВАЛ [%s] F:%+d R:%+d U:%+d B:%u  |  ПКМ: сесть",
                 DIR4[f], (int)c0, (int)c1, (int)c2, (unsigned)c3);
        return 1;
    } else if (rk == VF_RS_KIND_SLIDER) {
        snprintf(out_buf, (size_t)cap, "СЛАЙДЕР SIG:%u (%+d)  |  ПКМ: POS/VEL", (unsigned)pwr, (int)(int8_t)pwr);
        return 1;
    } else if (rk == VF_RS_KIND_COUPLER) {
        snprintf(out_buf, (size_t)cap, "СТЫКОВЩИК [%s] %s  |  ПКМ: TX/RX",
                 (g_rs.param[rid] & 1u) ? "RX" : "TX", pwr ? "ЗАХВАТ" : "СВОБОДЕН");
        return 1;
    } else if (rk == VF_RS_KIND_PROPELLER) {
        snprintf(out_buf, (size_t)cap, "ВИНТ ТЯГА:%+d (%.0f Н)", (int)(int8_t)pwr, (float)(int8_t)pwr * (4000.0f / 127.0f));
        return 1;
    } else if (rk == VF_RS_KIND_BALLOON) {
        snprintf(out_buf, (size_t)cap, "БАЛЛОН КЛАПАН:%+d", (int)(int8_t)pwr);
        return 1;
    } else if (rk == VF_RS_KIND_IMU) {
        static const char *IMU6[6] = { "ROLL", "PITCH", "YAW", "ALT", "SPEED", "GYRO" };
        uint8_t m = (uint8_t)(g_rs.param[rid] % 6u);
        if (m == 0u || m == 1u || m == 5u) {
            snprintf(out_buf, (size_t)cap, "IMU [%s] VAL:%+d  |  ПКМ: режим", IMU6[m], (int)(int8_t)pwr);
        } else {
            snprintf(out_buf, (size_t)cap, "IMU [%s] VAL:%u  |  ПКМ: режим", IMU6[m], (unsigned)pwr);
        }
        return 1;
    } else if (rk == VF_RS_KIND_WIRE) {
        snprintf(out_buf, (size_t)cap, "ПЫЛЬ [SIG:%u/255]", (unsigned)pwr);
        return 1;
    }
    out_buf[0] = '\0';
    return 0;
}

