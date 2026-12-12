#define _POSIX_C_SOURCE 200809L
#include "vf_cmd.h"
#include "vf_app_internal.h"

#include <stdlib.h>
#include <string.h>

#define VF_CMD_MAX_BOX_VOXELS  262144u
#define VF_CMD_DIRTY_LIST_CAP  4096u

typedef struct cmd_batch {
    uint64_t sec_bits[STONE_MAX_SECTIONS / 64u];
    uint8_t  sec_border[STONE_MAX_SECTIONS];
    uint32_t dirty_list[VF_CMD_DIRTY_LIST_CAP];
    uint32_t dirty_cnt;
    int32_t  last_sx, last_sy, last_sz;
    int32_t  last_slot;
    int      dirty_any;
    int      rs_dirty;
} cmd_batch_t;

static cmd_batch_t g_batch;
static uint32_t    g_cmd_pass = 0u;
static uint32_t    g_cmd_fail = 0u;

void     vf_cmd_reset_stats(void)     { g_cmd_pass = 0u; g_cmd_fail = 0u; }
uint32_t vf_cmd_get_pass_count(void)  { return g_cmd_pass; }
uint32_t vf_cmd_get_fail_count(void)  { return g_cmd_fail; }

static float u32_to_f32(uint32_t u) {
    float f = 0.0f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

static void batch_mark_sec(int32_t slot, uint32_t lx, uint32_t ly, uint32_t lz) {
    uint32_t s = (uint32_t)slot;
    uint64_t bit = 1ULL << (s & 63u);
    if ((g_batch.sec_bits[s >> 6u] & bit) == 0ULL) {
        g_batch.sec_bits[s >> 6u] |= bit;
        if (g_batch.dirty_cnt < VF_CMD_DIRTY_LIST_CAP) {
            g_batch.dirty_list[g_batch.dirty_cnt++] = s;
        }
    }
    uint8_t b = 0u;
    if (lx == 0u)  b |= 1u;
    if (lx == 15u) b |= 2u;
    if (ly == 0u)  b |= 4u;
    if (ly == 15u) b |= 8u;
    if (lz == 0u)  b |= 16u;
    if (lz == 15u) b |= 32u;
    g_batch.sec_border[s] |= b;
    g_batch.dirty_any = 1;
}

static void batch_set_voxel(int32_t wx, int32_t wy, int32_t wz, uint16_t cell) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s;
    if (g_batch.last_slot >= 0 && sx == g_batch.last_sx && sy == g_batch.last_sy && sz == g_batch.last_sz) {
        s = g_batch.last_slot;
    } else {
        s = get_or_alloc_slot(sx, sy, sz);
        g_batch.last_sx = sx; g_batch.last_sy = sy; g_batch.last_sz = sz;
        g_batch.last_slot = s;
    }
    if (s < 0) return;

    uint32_t lx = (uint32_t)(wx & 15), ly = (uint32_t)(wy & 15), lz = (uint32_t)(wz & 15);
    uint32_t idx = (ly << 8u) | (lz << 4u) | lx;
    uint16_t old_cell = sec_read_blk(&g_secs[s], idx);
    if (old_cell == cell) return;

    sec_write_blk(&g_secs[s], lx, ly, lz, cell);
    batch_mark_sec(s, lx, ly, lz);

    if (is_rs_block(VF_CELL_ID(old_cell)) || is_rs_block(VF_CELL_ID(cell))) {
        rs_sync_block_at(wx, wy, wz, cell);
        g_batch.rs_dirty = 1;
    }
}

static void batch_commit(void) {
    if (!g_batch.dirty_any) return;
    for (uint32_t i = 0u; i < g_batch.dirty_cnt; ++i) {
        uint32_t s = g_batch.dirty_list[i];
        stone_sec_t *sec = &g_secs[s];
        sec->modified    = 1u;
        sec->dirty_light = 1u;
        sec->dirty_mesh  = 1u;
        uint8_t b = g_batch.sec_border[s];
        if (b & 1u)  mark_dirty_neighbor(sec->sx - 1, sec->sy, sec->sz);
        if (b & 2u)  mark_dirty_neighbor(sec->sx + 1, sec->sy, sec->sz);
        if (b & 4u)  mark_dirty_neighbor(sec->sx, sec->sy - 1, sec->sz);
        if (b & 8u)  mark_dirty_neighbor(sec->sx, sec->sy + 1, sec->sz);
        if (b & 16u) mark_dirty_neighbor(sec->sx, sec->sy, sec->sz - 1);
        if (b & 32u) mark_dirty_neighbor(sec->sx, sec->sy, sec->sz + 1);
        g_batch.sec_bits[s >> 6u] = 0ULL;
        g_batch.sec_border[s]     = 0u;
    }
    if (g_batch.dirty_cnt >= VF_CMD_DIRTY_LIST_CAP) {
        memset(g_batch.sec_bits, 0, sizeof(g_batch.sec_bits));
        memset(g_batch.sec_border, 0, sizeof(g_batch.sec_border));
    }
    g_dirty_disk = 1;
    g_occ_dirty  = 1;
    if (g_batch.rs_dirty) {
        g_rs.dirty_graph = 1u;
    }
    g_batch.dirty_cnt = 0u;
    g_batch.dirty_any = 0;
    g_batch.rs_dirty  = 0;
    g_batch.last_slot = -1;
}

static void exec_box(const vf_cmd_t *c, uint16_t cell, int hollow) {
    int32_t x0 = (c->x0 < c->x1) ? c->x0 : c->x1;
    int32_t x1 = (c->x0 < c->x1) ? c->x1 : c->x0;
    int32_t y0 = (c->y0 < c->y1) ? c->y0 : c->y1;
    int32_t y1 = (c->y0 < c->y1) ? c->y1 : c->y0;
    int32_t z0 = (c->z0 < c->z1) ? c->z0 : c->z1;
    int32_t z1 = (c->z0 < c->z1) ? c->z1 : c->z0;
    uint64_t vol = (uint64_t)(x1 - x0 + 1) * (uint64_t)(y1 - y0 + 1) * (uint64_t)(z1 - z0 + 1);
    if (vol > VF_CMD_MAX_BOX_VOXELS) {
        vf_cmd_outf("[FAIL] box volume %llu exceeds cap %u\n",
                    (unsigned long long)vol, VF_CMD_MAX_BOX_VOXELS);
        return;
    }
    for (int32_t y = y0; y <= y1; ++y) {
        for (int32_t z = z0; z <= z1; ++z) {
            for (int32_t x = x0; x <= x1; ++x) {
                if (hollow && x > x0 && x < x1 && y > y0 && y < y1 && z > z0 && z < z1) continue;
                batch_set_voxel(x, y, z, cell);
            }
        }
    }
}

static void exec_line3d(const vf_cmd_t *c, uint16_t cell) {
    int32_t x = c->x0, y = c->y0, z = c->z0;
    int32_t dx = abs(c->x1 - c->x0), sx = (c->x1 >= c->x0) ? 1 : -1;
    int32_t dy = abs(c->y1 - c->y0), sy = (c->y1 >= c->y0) ? 1 : -1;
    int32_t dz = abs(c->z1 - c->z0), sz = (c->z1 >= c->z0) ? 1 : -1;
    batch_set_voxel(x, y, z, cell);
    if (dx >= dy && dx >= dz) {
        int32_t p1 = 2 * dy - dx, p2 = 2 * dz - dx;
        for (int32_t i = 0; i < dx; ++i) {
            x += sx;
            if (p1 >= 0) { y += sy; p1 -= 2 * dx; }
            if (p2 >= 0) { z += sz; p2 -= 2 * dx; }
            p1 += 2 * dy; p2 += 2 * dz;
            batch_set_voxel(x, y, z, cell);
        }
    } else if (dy >= dx && dy >= dz) {
        int32_t p1 = 2 * dx - dy, p2 = 2 * dz - dy;
        for (int32_t i = 0; i < dy; ++i) {
            y += sy;
            if (p1 >= 0) { x += sx; p1 -= 2 * dy; }
            if (p2 >= 0) { z += sz; p2 -= 2 * dy; }
            p1 += 2 * dx; p2 += 2 * dz;
            batch_set_voxel(x, y, z, cell);
        }
    } else {
        int32_t p1 = 2 * dy - dz, p2 = 2 * dx - dz;
        for (int32_t i = 0; i < dz; ++i) {
            z += sz;
            if (p1 >= 0) { y += sy; p1 -= 2 * dz; }
            if (p2 >= 0) { x += sx; p2 -= 2 * dz; }
            p1 += 2 * dy; p2 += 2 * dx;
            batch_set_voxel(x, y, z, cell);
        }
    }
}

static void exec_ring(const vf_cmd_t *c, uint16_t cell) {
    int32_t r = c->x1;
    int32_t thick = (c->y1 > 0) ? c->y1 : 1;
    if (r < 0 || r > 256) return;
    int32_t r_in = (r > thick) ? (r - thick) : 0;
    int32_t r_out2 = r * r;
    int32_t r_in2  = r_in * r_in;
    for (int32_t dz = -r; dz <= r; ++dz) {
        for (int32_t dx = -r; dx <= r; ++dx) {
            int32_t d2 = dx * dx + dz * dz;
            if (d2 <= r_out2 && (r_in == 0 || d2 > r_in2)) {
                batch_set_voxel(c->x0 + dx, c->y0, c->z0 + dz, cell);
            }
        }
    }
}

static void exec_rs_cfg(const vf_cmd_t *c) {
    batch_commit();
    uint16_t nid = vf_rs_find(&g_rs, 0u, c->x0, c->y0, c->z0);
    if (nid == VF_RS_NONE) {
        vf_cmd_outf("[FAIL] rs: no node at (%d,%d,%d)\n", c->x0, c->y0, c->z0);
        return;
    }
    g_rs.param[nid] = (uint8_t)(c->blk_id & 0xFFu);
    if (c->meta & 1u) g_rs.conn_mask[nid] = (uint8_t)(c->x1 & 0x3Fu);
    if (c->meta & 2u) g_rs.mirror[nid]    = (uint8_t)(c->y1 & 1u);
    g_rs.dirty_graph = 1u;
    vf_rs_wake_island(&g_rs, g_rs.island_id[nid]);
}

static void exec_drum_cmd(const vf_cmd_t *c, int is_op) {
    batch_commit();
    uint16_t nid = vf_rs_find(&g_rs, 0u, c->x0, c->y0, c->z0);
    if (nid == VF_RS_NONE || g_rs.kind[nid] != VF_RS_KIND_DRUM) {
        vf_cmd_outf("[FAIL] drum: no babbage_drum at (%d,%d,%d)\n", c->x0, c->y0, c->z0);
        return;
    }
    uint8_t d = g_rs.drum_id[nid];
    if (d >= VF_BB_MAX_DRUMS || !g_bb_drums.used[d]) return;
    uint8_t cid = g_bb_drums.card_id[d];
    if (cid == 0u) {
        cid = vf_bb_card_alloc(&g_bb_cards, "CMD_CARD");
        if (cid == 0u) return;
        g_bb_drums.card_id[d] = cid;
    }
    if (!is_op) {
        vf_bb_card_load_preset(&g_bb_cards, cid, (int)c->blk_id);
    } else {
        g_bb_cards.code[cid][c->blk_id & VF_BB_CODE_MASK] = (uint16_t)(c->aux & 0xFFFFu);
    }
    vf_bb_drum_reset(&g_bb_drums, d);
    memset(g_rs.port_out[d], 0, VF_BB_PORTS);
    g_rs.dirty_graph = 1u;
    vf_rs_wake_island(&g_rs, g_rs.island_id[nid]);
}

static void exec_assert_sig(const vf_cmd_t *c) {
    batch_commit();
    uint32_t got = (uint32_t)vf_rs_get_visual_power(&g_rs, 0u, c->x0, c->y0, c->z0);
    if (got == c->aux) {
        g_cmd_pass++;
        vf_cmd_outf("[PASS] assert_sig (%d,%d,%d) == %u\n", c->x0, c->y0, c->z0, c->aux);
    } else {
        g_cmd_fail++;
        vf_cmd_outf("[FAIL] assert_sig (%d,%d,%d) got=%u expected=%u\n",
                    c->x0, c->y0, c->z0, got, c->aux);
    }
}

static void exec_assert_body(const vf_cmd_t *c) {
    batch_commit();
    uint16_t bid = c->blk_id;
    int ok = 0;
    uint32_t got = 0u;
    if (bid > 0u && bid < VF_BODY_MAX && g_bodies.used[bid]) {
        if (c->meta == 0u) {
            got = (g_bodies.flags[bid] & VF_BODY_F_ACTIVE) ? 1u : 0u;
            ok = (got == c->aux);
        } else if (c->meta == 1u) {
            got = g_bodies.block_count[bid];
            ok = (got == c->aux);
        } else {
            float deg = g_bodies.joint_angle[bid] * (180.0f / VF_PI_F);
            while (deg < 0.0f) deg += 360.0f;
            while (deg >= 360.0f) deg -= 360.0f;
            float exp_d = (float)(c->aux % 360u);
            float diff = fabsf(deg - exp_d);
            if (diff > 180.0f) diff = 360.0f - diff;
            got = (uint32_t)(deg + 0.5f) % 360u;
            ok = (diff <= 2.0f);
        }
    } else if (c->meta == 0u && c->aux == 0u) {
        ok = 1;
    }
    if (ok) {
        g_cmd_pass++;
        vf_cmd_outf("[PASS] assert_body id=%u kind=%u got=%u exp=%u\n",
                    (unsigned)bid, (unsigned)c->meta, got, c->aux);
    } else {
        g_cmd_fail++;
        vf_cmd_outf("[FAIL] assert_body id=%u kind=%u got=%u exp=%u\n",
                    (unsigned)bid, (unsigned)c->meta, got, c->aux);
    }
}

static void exec_assert_blk(const vf_cmd_t *c) {
    batch_commit();
    uint16_t got = VF_CELL_ID(get_block_world(c->x0, c->y0, c->z0));
    if (got == c->blk_id) {
        g_cmd_pass++;
        vf_cmd_outf("[PASS] assert_blk (%d,%d,%d) == %u\n",
                    c->x0, c->y0, c->z0, (unsigned)c->blk_id);
    } else {
        g_cmd_fail++;
        vf_cmd_outf("[FAIL] assert_blk (%d,%d,%d) got=%u expected=%u\n",
                    c->x0, c->y0, c->z0, (unsigned)got, (unsigned)c->blk_id);
    }
}

uint32_t vf_cmd_drain_tick(void) {
    vf_cmd_ring_t *r = vf_cmd_ring_ptr();
    uint32_t tail = atomic_load_explicit(&r->tail, memory_order_relaxed);
    uint32_t head = atomic_load_explicit(&r->head, memory_order_acquire);
    if (tail == head) return 0u;

    g_batch.last_slot = -1;
    uint32_t executed = 0u;
    while (tail != head) {
        vf_cmd_t c = r->slots[tail & VF_CMD_RING_MASK];
        tail++;
        atomic_store_explicit(&r->tail, tail, memory_order_release);
        vf_cmd_set_reply_slot(c.reply_slot);
        uint16_t cell = VF_CELL_PACK(c.blk_id, c.meta);
        int ok = 1;

        if (c.op == VF_CMD_SET || c.op == VF_CMD_RING || c.op == VF_CMD_RS || c.op == VF_CMD_DRUM ||
            c.op == VF_CMD_DRUM_OP || c.op == VF_CMD_ASSERT_SIG || c.op == VF_CMD_ASSERT_BLK ||
            c.op == VF_CMD_BODY_DETACH || c.op == VF_CMD_HELM) {
            ok = vf_cmd_resolve_i32(c.x0, c.y0, c.z0, c.f0, c.c0_mode, &c.x0, &c.y0, &c.z0);
        } else if (c.op == VF_CMD_BOX || c.op == VF_CMD_BOXH || c.op == VF_CMD_LINE || c.op == VF_CMD_CLEAR) {
            ok = vf_cmd_resolve_i32(c.x0, c.y0, c.z0, c.f0, c.c0_mode, &c.x0, &c.y0, &c.z0) &&
                 vf_cmd_resolve_i32(c.x1, c.y1, c.z1, c.f1, c.c1_mode, &c.x1, &c.y1, &c.z1);
        }

        if (ok) switch (c.op) {
            case VF_CMD_SET:   batch_set_voxel(c.x0, c.y0, c.z0, cell); break;
            case VF_CMD_BOX:   exec_box(&c, cell, 0); break;
            case VF_CMD_BOXH:  exec_box(&c, cell, 1); break;
            case VF_CMD_LINE:  exec_line3d(&c, cell); break;
            case VF_CMD_RING:  exec_ring(&c, cell); break;
            case VF_CMD_CLEAR: exec_box(&c, VF_ST_AIR, 0); break;
            case VF_CMD_TP: {
                float tx = 0.0f, ty = 0.0f, tz = 0.0f;
                if (vf_cmd_resolve_f32(c.x0, c.y0, c.z0, c.f0, c.c0_mode, &tx, &ty, &tz)) {
                    g_phys.tiles[0].px[0] = g_phys.tiles[0].prev_px[0] = tx;
                    g_phys.tiles[0].py[0] = g_phys.tiles[0].prev_py[0] = ty;
                    g_phys.tiles[0].pz[0] = g_phys.tiles[0].prev_pz[0] = tz;
                    g_phys.tiles[0].vx[0] = g_phys.tiles[0].vy[0] = g_phys.tiles[0].vz[0] = 0.0f;
                    if (c.meta & 1u) { g_last_yaw = u32_to_f32((uint32_t)c.x1); g_last_pitch = u32_to_f32((uint32_t)c.y1); }
                }
                break;
            }
            case VF_CMD_TIME:  vf_stone_set_time_u(u32_to_f32(c.aux)); break;
            case VF_CMD_MODE:
                if (c.meta == 0u) g_creative_mode = 0;
                else if (c.meta == 1u) g_creative_mode = 1;
                else if (c.meta == 2u) g_phys.tiles[0].flags[0] |= VF_BODY_FLAG_FLY;
                else if (c.meta == 3u) g_phys.tiles[0].flags[0] &= ~VF_BODY_FLAG_FLY;
                break;
            case VF_CMD_RS:         exec_rs_cfg(&c); break;
            case VF_CMD_DRUM:       exec_drum_cmd(&c, 0); break;
            case VF_CMD_DRUM_OP:    exec_drum_cmd(&c, 1); break;
            case VF_CMD_TICK:
                batch_commit();
                for (uint32_t t = 0u; t < c.aux; ++t) {
                    vf_subspace_step_imu(); rs_step_world(); vf_subspace_step_couplers();
                    vf_subspace_step_aero(1.0f / 64.0f); vf_body_step_all(1.0f / 64.0f);
                }
                break;
            case VF_CMD_ASSERT_SIG: exec_assert_sig(&c); break;
            case VF_CMD_ASSERT_BLK: exec_assert_blk(&c); break;
            case VF_CMD_BODY_DETACH: {
                batch_commit();
                uint16_t nb = vf_body_detach_from_anchor(c.x0, c.y0, c.z0);
                if (nb > 0u) vf_cmd_outf("OK body_id=%u\n", (unsigned)nb);
                else         vf_cmd_outf("ERR: body_detach failed\n");
                break;
            }
            case VF_CMD_BODY_DRYDOCK: (void)vf_body_set_drydock(c.blk_id, (int)c.meta); break;
            case VF_CMD_BODY_ROT:
                (void)vf_body_set_rot_euler(c.blk_id, u32_to_f32((uint32_t)c.x0),
                                            u32_to_f32((uint32_t)c.y0), u32_to_f32((uint32_t)c.z0));
                break;
            case VF_CMD_BODY_SET:
                batch_commit();
                set_block_body((uint16_t)c.aux, c.x0, c.y0, c.z0, cell);
                vf_body_recompute_bounds_mass((uint16_t)c.aux);
                break;
            case VF_CMD_ASSERT_BODY: exec_assert_body(&c); break;
            case VF_CMD_HELM: {
                batch_commit();
                uint16_t nid = (c.meta & 1u) ? vf_rs_find(&g_rs, c.blk_id, c.x0, c.y0, c.z0)
                                             : vf_rs_find(&g_rs, 0u, c.x0, c.y0, c.z0);
                if (nid == VF_RS_NONE && !(c.meta & 1u)) {
                    for (uint16_t i = 0u; i < VF_RS_MAX_NODES; ++i) {
                        if (g_rs.used[i] && g_rs.kind[i] == VF_RS_KIND_HELM &&
                            g_rs.wx[i] == c.x0 && g_rs.wy[i] == c.y0 && g_rs.wz[i] == c.z0) { nid = i; break; }
                    }
                }
                if (nid != VF_RS_NONE && g_rs.kind[nid] == VF_RS_KIND_HELM) {
                    uint32_t m = c.aux;
                    vf_rs_helm_set_inputs(&g_rs, nid,
                        (uint8_t)(m & 1u), (uint8_t)((m >> 1u) & 1u), (uint8_t)((m >> 2u) & 1u), (uint8_t)((m >> 3u) & 1u),
                        (uint8_t)((m >> 4u) & 1u), (uint8_t)((m >> 5u) & 1u), (uint8_t)((m >> 6u) & 1u), (uint8_t)((m >> 7u) & 1u));
                }
                break;
            }
            case VF_CMD_QUERY_POS:
            case VF_CMD_QUERY_HIT:
            case VF_CMD_QUERY_GET:
            case VF_CMD_QUERY_RS:
            case VF_CMD_BODY_LIST:
            case VF_CMD_HELP:
                batch_commit();
                vf_cmd_exec_query(&c);
                break;
            default: break;
        }
        if (c.reply_slot >= 0 && !vf_cmd_reply_emitted()) vf_cmd_outf("OK\n");
        vf_cmd_set_reply_slot(-1);
        executed++;
        head = atomic_load_explicit(&r->head, memory_order_acquire);
    }
    batch_commit();
    return executed;
}
