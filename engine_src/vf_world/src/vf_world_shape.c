#include "vf_world_internal.h"

static int shape_connects_to(uint8_t my_kind, int32_t wx, int32_t wy, int32_t wz) {
    if (is_world_solid_1bit(wx, wy, wz)) return 1;
    if (!world_has_shape_bit(wx, wy, wz)) return 0;
    uint16_t nb_id = VF_CELL_ID(get_block_world(wx, wy, wz));
    if (nb_id >= g_block_def_count) return 0;
    uint8_t nk = g_block_defs[nb_id].orient_mode;
    if (nk == my_kind) return 1;
    if ((my_kind == VF_SHAPE_WALL && nk == VF_SHAPE_PANE) ||
        (my_kind == VF_SHAPE_PANE && nk == VF_SHAPE_WALL)) return 1;
    return 0;
}

uint8_t get_shape_conn4(int32_t wx, int32_t wy, int32_t wz, uint8_t shape_kind) {
    if (shape_kind == VF_SHAPE_CHEST) {
        uint16_t cid = vf_cont_hash_find(&g_cont, pack_blk_key(wx, wy, wz));
        if (cid >= VF_CONT_MAX) return 0u;
        uint16_t pid = g_cont.hdrs[cid].partner_id;
        if (pid == VF_CONT_NONE || pid >= VF_CONT_MAX) return 0u;
        int32_t dx = g_cont.wx[pid] - wx, dz = g_cont.wz[pid] - wz;
        if (dz ==  1) return VF_CONN_S;
        if (dz == -1) return VF_CONN_N;
        if (dx ==  1) return VF_CONN_E;
        if (dx == -1) return VF_CONN_W;
        return 0u;
    }
    if (shape_kind != VF_SHAPE_FENCE && shape_kind != VF_SHAPE_WALL && shape_kind != VF_SHAPE_PANE) return 0u;
    uint8_t c = 0u;
    if (shape_connects_to(shape_kind, wx, wy, wz + 1)) c |= VF_CONN_S;
    if (shape_connects_to(shape_kind, wx, wy, wz - 1)) c |= VF_CONN_N;
    if (shape_connects_to(shape_kind, wx + 1, wy, wz)) c |= VF_CONN_E;
    if (shape_connects_to(shape_kind, wx - 1, wy, wz)) c |= VF_CONN_W;
    return c;
}

static int get_stair_at(int32_t wx, int32_t wy, int32_t wz, uint8_t *out_facing, uint8_t *out_top) {
    if (!world_has_shape_bit(wx, wy, wz)) return 0;
    uint16_t cell = get_block_world(wx, wy, wz);
    uint16_t bid = VF_CELL_ID(cell);
    if (bid >= g_block_def_count || g_block_defs[bid].orient_mode != VF_SHAPE_STAIRS) return 0;
    uint8_t m = VF_CELL_META(cell);
    *out_facing = m & 3u;
    *out_top    = (m >> 2u) & 1u;
    return 1;
}

/* On-the-fly inner/outer stair corners (0 bits stored in world memory) */
uint8_t get_stair_corner(int32_t wx, int32_t wy, int32_t wz, uint8_t meta) {
    static const int8_t  BACK_D[4][2] = { {0, 1}, {0, -1}, {1, 0}, {-1, 0} };
    static const uint8_t LEFT_F[4]    = { 3u, 2u, 0u, 1u };
    static const uint8_t RIGHT_F[4]   = { 2u, 3u, 1u, 0u };
    uint8_t f = meta & 3u;
    uint8_t top = (meta >> 2u) & 1u;
    uint8_t nf = 0u, nt = 0u;

    /* Check back neighbor -> outer corner */
    if (get_stair_at(wx + BACK_D[f][0], wy, wz + BACK_D[f][1], &nf, &nt) && nt == top) {
        if (nf == LEFT_F[f]) {
            uint8_t sf = 0u, st = 0u;
            if (!get_stair_at(wx + BACK_D[RIGHT_F[f]][0], wy, wz + BACK_D[RIGHT_F[f]][1], &sf, &st) || sf != f || st != top) {
                return VF_STAIR_OUTER_LEFT;
            }
        } else if (nf == RIGHT_F[f]) {
            uint8_t sf = 0u, st = 0u;
            if (!get_stair_at(wx + BACK_D[LEFT_F[f]][0], wy, wz + BACK_D[LEFT_F[f]][1], &sf, &st) || sf != f || st != top) {
                return VF_STAIR_OUTER_RIGHT;
            }
        }
    }
    /* Check front neighbor -> inner corner */
    if (get_stair_at(wx - BACK_D[f][0], wy, wz - BACK_D[f][1], &nf, &nt) && nt == top) {
        if (nf == LEFT_F[f]) {
            uint8_t sf = 0u, st = 0u;
            if (!get_stair_at(wx + BACK_D[LEFT_F[f]][0], wy, wz + BACK_D[LEFT_F[f]][1], &sf, &st) || sf != f || st != top) {
                return VF_STAIR_INNER_LEFT;
            }
        } else if (nf == RIGHT_F[f]) {
            uint8_t sf = 0u, st = 0u;
            if (!get_stair_at(wx + BACK_D[RIGHT_F[f]][0], wy, wz + BACK_D[RIGHT_F[f]][1], &sf, &st) || sf != f || st != top) {
                return VF_STAIR_INNER_RIGHT;
            }
        }
    }
    return VF_STAIR_STRAIGHT;
}

/* Exact sub-box world collider: checks full cubes (occ_mask) + 3/20 SHAPE sub-boxes (including y1=24 fences/walls) */
int world_box_collides_shape(float cx, float by, float cz, float hw, float h,
                                    int32_t out_hit[3], float *out_top_y) {
    float x0 = cx - hw, x1 = cx + hw;
    float y0 = by,      y1 = by + h;
    float z0 = cz - hw, z1 = cz + hw;
    int32_t min_x = (int32_t)floorf(x0);
    int32_t max_x = (int32_t)floorf(x1 - 1e-4f);
    int32_t min_y = (int32_t)floorf(y0) - 1; /* -1 catches y1=24 (1.5-block) fences/walls below */
    int32_t max_y = (int32_t)floorf(y1 - 1e-4f);
    int32_t min_z = (int32_t)floorf(z0);
    int32_t max_z = (int32_t)floorf(z1 - 1e-4f);

    int hit = 0;
    float best_top = -1e30f;
    int32_t hx = 0, hy = 0, hz = 0;

    for (int32_t wy = min_y; wy <= max_y; ++wy) {
        for (int32_t wz = min_z; wz <= max_z; ++wz) {
            for (int32_t wx = min_x; wx <= max_x; ++wx) {
                if (is_world_solid_1bit(wx, wy, wz)) {
                    float fy0 = (float)wy, fy1 = (float)wy + 1.0f;
                    if (fy1 > y0 + 1e-4f && fy0 < y1 - 1e-4f) {
                        if (!hit || fy1 > best_top) {
                            best_top = fy1; hx = wx; hy = wy; hz = wz;
                        }
                        hit = 1;
                    }
                } else if (world_has_shape_bit(wx, wy, wz)) {
                    uint16_t cell = get_block_world(wx, wy, wz);
                    uint16_t bid  = VF_CELL_ID(cell);
                    if (bid >= g_block_def_count) continue;
                    uint8_t sk   = g_block_defs[bid].orient_mode;
                    uint8_t meta = VF_CELL_META(cell);
                    uint8_t conn = get_shape_conn4(wx, wy, wz, sk);
                    uint8_t corn = (sk == VF_SHAPE_STAIRS) ? get_stair_corner(wx, wy, wz, meta) : 0u;
                    vf_subbox_t boxes[5];
                    uint32_t nb = vf_shape_get_boxes(sk, meta, conn, corn, 1, boxes);
                    for (uint32_t i = 0u; i < nb; ++i) {
                        float bx0 = (float)wx + (float)boxes[i].x0 * 0.0625f;
                        float bx1 = (float)wx + (float)boxes[i].x1 * 0.0625f;
                        float by0 = (float)wy + (float)boxes[i].y0 * 0.0625f;
                        float by1 = (float)wy + (float)boxes[i].y1 * 0.0625f;
                        float bz0 = (float)wz + (float)boxes[i].z0 * 0.0625f;
                        float bz1 = (float)wz + (float)boxes[i].z1 * 0.0625f;
                        if (bx1 > x0 + 1e-4f && bx0 < x1 - 1e-4f &&
                            by1 > y0 + 1e-4f && by0 < y1 - 1e-4f &&
                            bz1 > z0 + 1e-4f && bz0 < z1 - 1e-4f) {
                            if (!hit || by1 > best_top) {
                                best_top = by1; hx = wx; hy = wy; hz = wz;
                            }
                            hit = 1;
                        }
                    }
                }
            }
        }
    }
    if (hit) {
        if (out_hit) { out_hit[0] = hx; out_hit[1] = hy; out_hit[2] = hz; }
        if (out_top_y) *out_top_y = best_top;
    }
    return hit;
}

