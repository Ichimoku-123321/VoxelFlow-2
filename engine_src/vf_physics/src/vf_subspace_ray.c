#include "vf_physics_internal.h"
#include "vf_subspace.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* ============================================================================
 * VoxelFlow 8D-3.1 — Body-Local Sub-Box Extraction & Exact Sub-Box Raycast
 *  - Pure C11 Full-DOD, zero OOP, zero heap allocs
 *  - Shared by raycast, player/world collision, and selection outline rendering
 * ============================================================================ */

static int body_shape_connects_to(uint16_t bid, uint8_t my_kind, int32_t bx, int32_t by, int32_t bz) {
    uint16_t cell = get_block_body(bid, bx, by, bz);
    uint16_t id = VF_CELL_ID(cell);
    if (id == VF_ST_AIR || id >= g_block_def_count) return 0;
    const vf_block_def_t *d = &g_block_defs[id];
    if (d->category == VF_CAT_SHAPE) {
        uint8_t nk = d->orient_mode;
        if (nk == my_kind) return 1;
        if ((my_kind == VF_SHAPE_WALL && nk == VF_SHAPE_PANE) ||
            (my_kind == VF_SHAPE_PANE && nk == VF_SHAPE_WALL)) return 1;
        return 0;
    }
    return ((d->flags & VF_BLK_F_SOLID) && !(d->flags & VF_BLK_F_CUSTOM_MODEL)) ? 1 : 0;
}

static uint8_t body_shape_conn4(uint16_t bid, int32_t bx, int32_t by, int32_t bz, uint8_t shape_kind) {
    if (shape_kind == VF_SHAPE_CHEST) {
        uint16_t cid = vf_cont_find_body(&g_cont, bid, bx, by, bz);
        if (cid >= VF_CONT_MAX) return 0u;
        uint16_t pid = g_cont.hdrs[cid].partner_id;
        if (pid == VF_CONT_NONE || pid >= VF_CONT_MAX) return 0u;
        int32_t dx = g_cont.wx[pid] - bx, dz = g_cont.wz[pid] - bz;
        if (dz ==  1) return VF_CONN_S;
        if (dz == -1) return VF_CONN_N;
        if (dx ==  1) return VF_CONN_E;
        if (dx == -1) return VF_CONN_W;
        return 0u;
    }
    if (shape_kind != VF_SHAPE_FENCE && shape_kind != VF_SHAPE_WALL && shape_kind != VF_SHAPE_PANE) return 0u;
    uint8_t c = 0u;
    if (body_shape_connects_to(bid, shape_kind, bx, by, bz + 1)) c |= VF_CONN_S;
    if (body_shape_connects_to(bid, shape_kind, bx, by, bz - 1)) c |= VF_CONN_N;
    if (body_shape_connects_to(bid, shape_kind, bx + 1, by, bz)) c |= VF_CONN_E;
    if (body_shape_connects_to(bid, shape_kind, bx - 1, by, bz)) c |= VF_CONN_W;
    return c;
}

static int body_stair_at(uint16_t bid, int32_t bx, int32_t by, int32_t bz, uint8_t *out_f, uint8_t *out_top) {
    uint16_t cell = get_block_body(bid, bx, by, bz);
    uint16_t id = VF_CELL_ID(cell);
    if (id == VF_ST_AIR || id >= g_block_def_count) return 0;
    if (g_block_defs[id].category != VF_CAT_SHAPE || g_block_defs[id].orient_mode != VF_SHAPE_STAIRS) return 0;
    uint8_t m = VF_CELL_META(cell);
    *out_f   = m & 3u;
    *out_top = (m >> 2u) & 1u;
    return 1;
}

static uint8_t body_stair_corner(uint16_t bid, int32_t bx, int32_t by, int32_t bz, uint8_t meta) {
    static const int8_t  BACK_D[4][2] = { {0, 1}, {0, -1}, {1, 0}, {-1, 0} };
    static const uint8_t LEFT_F[4]    = { 3u, 2u, 0u, 1u };
    static const uint8_t RIGHT_F[4]   = { 2u, 3u, 1u, 0u };
    uint8_t f = meta & 3u, top = (meta >> 2u) & 1u;
    uint8_t nf = 0u, nt = 0u, sf = 0u, st = 0u;

    if (body_stair_at(bid, bx + BACK_D[f][0], by, bz + BACK_D[f][1], &nf, &nt) && nt == top) {
        if (nf == LEFT_F[f]) {
            if (!body_stair_at(bid, bx + BACK_D[RIGHT_F[f]][0], by, bz + BACK_D[RIGHT_F[f]][1], &sf, &st) ||
                sf != f || st != top) return VF_STAIR_OUTER_LEFT;
        } else if (nf == RIGHT_F[f]) {
            if (!body_stair_at(bid, bx + BACK_D[LEFT_F[f]][0], by, bz + BACK_D[LEFT_F[f]][1], &sf, &st) ||
                sf != f || st != top) return VF_STAIR_OUTER_RIGHT;
        }
    }
    if (body_stair_at(bid, bx - BACK_D[f][0], by, bz - BACK_D[f][1], &nf, &nt) && nt == top) {
        if (nf == LEFT_F[f]) {
            if (!body_stair_at(bid, bx + BACK_D[LEFT_F[f]][0], by, bz + BACK_D[LEFT_F[f]][1], &sf, &st) ||
                sf != f || st != top) return VF_STAIR_INNER_LEFT;
        } else if (nf == RIGHT_F[f]) {
            if (!body_stair_at(bid, bx + BACK_D[RIGHT_F[f]][0], by, bz + BACK_D[RIGHT_F[f]][1], &sf, &st) ||
                sf != f || st != top) return VF_STAIR_INNER_RIGHT;
        }
    }
    return VF_STAIR_STRAIGHT;
}

uint32_t vf_body_get_block_boxes(uint16_t bid, int32_t bx, int32_t by, int32_t bz,
                                 vf_subbox_t out_boxes[5], int for_collision)
{
    uint16_t cell = get_block_body(bid, bx, by, bz);
    uint16_t id   = VF_CELL_ID(cell);
    if (id == VF_ST_AIR || id >= g_block_def_count) return 0u;

    /* 1. Non-cube redstone blocks */
    if (is_rs_block(id) && !VF_RS_RT_SPECS[id - g_rs_rt_start].is_cube) {
        uint8_t rk = VF_RS_RT_SPECS[id - g_rs_rt_start].rs_kind;
        if (for_collision) {
            if (rk == VF_RS_KIND_WIRE || rk == VF_RS_KIND_BUS || rk == VF_RS_KIND_TORCH ||
                rk == VF_RS_KIND_LEVER || rk == VF_RS_KIND_BUTTON || rk == VF_RS_KIND_PLATE ||
                rk == VF_RS_KIND_TRIPWIRE) {
                return 0u;
            }
            if (rk == VF_RS_KIND_REPEATER || rk == VF_RS_KIND_COMPARATOR ||
                rk == VF_RS_KIND_MUX || rk == VF_RS_KIND_REG || rk == VF_RS_KIND_ALU) {
                out_boxes[0] = (vf_subbox_t){ 0, 0, 0, 16, 3, 16 };
                return 1u;
            }
            out_boxes[0] = (vf_subbox_t){ 0, 0, 0, 16, 16, 16 };
            return 1u;
        }
        vf_subbox_t rb = { 0, 0, 0, 16, 16, 16 };
        if (rk == VF_RS_KIND_WIRE)            rb = (vf_subbox_t){ 0, 0, 0, 16, 2, 16 };
        else if (rk == VF_RS_KIND_PLATE)      rb = (vf_subbox_t){ 1, 0, 1, 15, 2, 15 };
        else if (rk == VF_RS_KIND_BUTTON)     rb = (vf_subbox_t){ 5, 0, 5, 11, 3, 11 };
        else if (rk == VF_RS_KIND_REPEATER || rk == VF_RS_KIND_COMPARATOR ||
                 rk == VF_RS_KIND_MUX || rk == VF_RS_KIND_REG || rk == VF_RS_KIND_ALU)
                                              rb = (vf_subbox_t){ 0, 0, 0, 16, 3, 16 };
        else if (rk == VF_RS_KIND_TORCH)      rb = (vf_subbox_t){ 6, 0, 6, 10, 10, 10 };
        else if (rk == VF_RS_KIND_LEVER)      rb = (vf_subbox_t){ 5, 0, 5, 11, 10, 11 };
        else if (rk == VF_RS_KIND_TRIPWIRE)   rb = (vf_subbox_t){ 5, 1, 5, 11, 8, 11 };
        else if (rk == VF_RS_KIND_BUS) {
            int has_up = (vf_rs_find(&g_rs, bid, bx, by + 1, bz) != VF_RS_NONE);
            rb = has_up ? (vf_subbox_t){ 2, 0, 2, 14, 16, 14 }
                        : (vf_subbox_t){ 2, 0, 2, 14, 5, 14 };
        }
        out_boxes[0] = rb;
        return 1u;
    }

    const vf_block_def_t *d = &g_block_defs[id];

    /* 2. Shaped blocks (slabs, stairs, fences, walls, trapdoors, chests, lights) */
    int is_shaped = (d->category == VF_CAT_SHAPE) ||
                    ((d->category == VF_CAT_CONTAINER || d->category == VF_CAT_LIGHT) &&
                     (d->flags & VF_BLK_F_CUSTOM_MODEL) && d->orient_mode >= VF_SHAPE_SLAB);
    if (is_shaped) {
        uint8_t sk   = d->orient_mode;
        uint8_t meta = VF_CELL_META(cell);
        uint8_t conn = body_shape_conn4(bid, bx, by, bz, sk);
        uint8_t corn = (sk == VF_SHAPE_STAIRS) ? body_stair_corner(bid, bx, by, bz, meta) : 0u;
        return vf_shape_get_boxes(sk, meta, conn, corn, for_collision, out_boxes);
    }

    /* 3. Flora & non-solid decorative blocks */
    if (d->category == VF_CAT_FLORA || d->category == VF_CAT_FLUID || !(d->flags & VF_BLK_F_SOLID)) {
        if (for_collision) return 0u;
        out_boxes[0] = (vf_subbox_t){ 0, 0, 0, 16, 16, 16 };
        return 1u;
    }

    /* 4. Full solid cube */
    out_boxes[0] = (vf_subbox_t){ 0, 0, 0, 16, 16, 16 };
    return 1u;
}

int vf_body_raycast_all(const float cam[3], const float dir[3], float max_dist,
                        uint16_t *out_bid, int32_t *out_x, int32_t *out_y, int32_t *out_z,
                        int32_t *out_nx, int32_t *out_ny, int32_t *out_nz, float *out_t,
                        float *out_fx, float *out_fy, float *out_fz)
{
    int hit_any = 0;
    float best_t = max_dist;
    uint16_t best_bid = 0u;
    int32_t best_x = 0, best_y = 0, best_z = 0;
    int32_t best_nx = 0, best_ny = 1, best_nz = 0;
    float best_fx = 0.5f, best_fy = 0.5f, best_fz = 0.5f;

    for (uint16_t bid = 1u; bid < VF_BODY_MAX; ++bid) {
        if (!g_bodies.used[bid] || !(g_bodies.flags[bid] & VF_BODY_F_ACTIVE)) continue;
        if (g_bodies.block_count[bid] == 0u) continue;

        float rel_o[3] = {
            cam[0] - g_bodies.pos[bid][0],
            cam[1] - g_bodies.pos[bid][1],
            cam[2] - g_bodies.pos[bid][2]
        };
        float lo[3], ld[3];
        vf_quat_inv_rot_vec3(lo, g_bodies.quat[bid], rel_o);
        vf_quat_inv_rot_vec3(ld, g_bodies.quat[bid], dir);

        /* Broad-phase reject against expanded local AABB */
        float pad = best_t + 1.5f;
        if (lo[0] < (float)g_bodies.min_b[bid][0] - pad || lo[0] > (float)(g_bodies.max_b[bid][0] + 1) + pad ||
            lo[1] < (float)g_bodies.min_b[bid][1] - pad || lo[1] > (float)(g_bodies.max_b[bid][1] + 1) + pad ||
            lo[2] < (float)g_bodies.min_b[bid][2] - pad || lo[2] > (float)(g_bodies.max_b[bid][2] + 1) + pad) {
            continue;
        }

        const float DT_STEP = 0.025f;
        int max_steps = (int)(best_t / DT_STEP);
        if (max_steps > 320) max_steps = 320;
        int32_t prev_x = INT32_MIN, prev_y = INT32_MIN, prev_z = INT32_MIN;

        for (int step = 0; step <= max_steps; ++step) {
            float t = (float)step * DT_STEP;
            if (t >= best_t) break;
            int32_t bx = (int32_t)floorf(lo[0] + ld[0] * t);
            int32_t by = (int32_t)floorf(lo[1] + ld[1] * t);
            int32_t bz = (int32_t)floorf(lo[2] + ld[2] * t);
            if (bx == prev_x && by == prev_y && bz == prev_z) continue;

            if (bx >= g_bodies.min_b[bid][0] && bx <= g_bodies.max_b[bid][0] &&
                by >= g_bodies.min_b[bid][1] && by <= g_bodies.max_b[bid][1] &&
                bz >= g_bodies.min_b[bid][2] && bz <= g_bodies.max_b[bid][2]) {
                vf_subbox_t boxes[5];
                uint32_t nb = vf_body_get_block_boxes(bid, bx, by, bz, boxes, 0);
                if (nb > 0u) {
                    float ht = 0.0f, hfx = 0.5f, hfy = 0.5f, hfz = 0.5f;
                    int32_t hnx = (prev_x != INT32_MIN) ? (prev_x - bx) : 0;
                    int32_t hny = (prev_y != INT32_MIN) ? (prev_y - by) : 1;
                    int32_t hnz = (prev_z != INT32_MIN) ? (prev_z - bz) : 0;
                    if (vf_ray_hit_subboxes(lo[0], lo[1], lo[2], ld[0], ld[1], ld[2],
                                            bx, by, bz, boxes, nb, best_t,
                                            &ht, &hnx, &hny, &hnz, &hfx, &hfy, &hfz)) {
                        hit_any  = 1;
                        best_t   = ht;
                        best_bid = bid;
                        best_x   = bx; best_y  = by; best_z  = bz;
                        best_nx  = hnx; best_ny = hny; best_nz = hnz;
                        best_fx  = hfx; best_fy = hfy; best_fz = hfz;
                    }
                }
            }
            prev_x = bx; prev_y = by; prev_z = bz;
        }
    }

    if (hit_any) {
        if (out_bid) *out_bid = best_bid;
        if (out_x)   *out_x   = best_x;
        if (out_y)   *out_y   = best_y;
        if (out_z)   *out_z   = best_z;
        if (out_nx)  *out_nx  = best_nx;
        if (out_ny)  *out_ny  = best_ny;
        if (out_nz)  *out_nz  = best_nz;
        if (out_t)   *out_t   = best_t;
        if (out_fx)  *out_fx  = best_fx;
        if (out_fy)  *out_fy  = best_fy;
        if (out_fz)  *out_fz  = best_fz;
    }
    return hit_any;
}
