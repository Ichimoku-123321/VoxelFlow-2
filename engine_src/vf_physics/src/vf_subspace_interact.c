#include "vf_physics_internal.h"
#include "vf_subspace.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* ============================================================================
 * VoxelFlow 8D-3.1 — Sub-Box Deck Collision, Player Carry & World-0 Impact
 *  - Pure C11 Full-DOD, zero OOP, zero heap allocs in tick
 * ============================================================================ */

static int body_aabb_hits_subbox(uint16_t bid, float x0, float y0, float z0, float x1, float y1, float z1) {
    int32_t bx0 = (int32_t)floorf(x0), bx1 = (int32_t)floorf(x1 - 1e-4f);
    int32_t by0 = (int32_t)floorf(y0) - 1, by1 = (int32_t)floorf(y1 - 1e-4f);
    int32_t bz0 = (int32_t)floorf(z0), bz1 = (int32_t)floorf(z1 - 1e-4f);
    for (int32_t by = by0; by <= by1; ++by) {
        for (int32_t bz = bz0; bz <= bz1; ++bz) {
            for (int32_t bx = bx0; bx <= bx1; ++bx) {
                vf_subbox_t boxes[5];
                uint32_t nb = vf_body_get_block_boxes(bid, bx, by, bz, boxes, 1);
                for (uint32_t i = 0u; i < nb; ++i) {
                    float sx0 = (float)bx + (float)boxes[i].x0 * 0.0625f, sx1 = (float)bx + (float)boxes[i].x1 * 0.0625f;
                    float sy0 = (float)by + (float)boxes[i].y0 * 0.0625f, sy1 = (float)by + (float)boxes[i].y1 * 0.0625f;
                    float sz0 = (float)bz + (float)boxes[i].z0 * 0.0625f, sz1 = (float)bz + (float)boxes[i].z1 * 0.0625f;
                    if (sx1 > x0 + 1e-4f && sx0 < x1 - 1e-4f &&
                        sy1 > y0 + 1e-4f && sy0 < y1 - 1e-4f &&
                        sz1 > z0 + 1e-4f && sz0 < z1 - 1e-4f) {
                        return 1;
                    }
                }
            }
        }
    }
    return 0;
}

void vf_body_collide_and_carry_player(uint16_t bid, const float prev_p[3], const float prev_q[4]) {
    if (bid == 0u || bid >= VF_BODY_MAX || !g_bodies.used[bid]) return;
    if (g_bodies.block_count[bid] == 0u) return;
    if ((g_phys.tiles[0].flags[0] & VF_BODY_FLAG_SEATED) != 0u) return;
    const float HW = 0.30f;
    const float PH = 1.80f;
    int is_fly = (g_phys.tiles[0].flags[0] & VF_BODY_FLAG_FLY) != 0u;
    /* 1. Carry player using previous body transform if standing on any solid sub-box */
    float rel_prev[3] = {
        g_phys.tiles[0].px[0] - prev_p[0],
        g_phys.tiles[0].py[0] - prev_p[1],
        g_phys.tiles[0].pz[0] - prev_p[2]
    };
    float loc_prev[3];
    vf_quat_inv_rot_vec3(loc_prev, prev_q, rel_prev);
    if (loc_prev[0] >= (float)g_bodies.min_b[bid][0] - 2.0f && loc_prev[0] <= (float)g_bodies.max_b[bid][0] + 3.0f &&
        loc_prev[1] >= (float)g_bodies.min_b[bid][1] - 2.5f && loc_prev[1] <= (float)g_bodies.max_b[bid][1] + 3.5f &&
        loc_prev[2] >= (float)g_bodies.min_b[bid][2] - 2.0f && loc_prev[2] <= (float)g_bodies.max_b[bid][2] + 3.0f) {
        if (g_phys.tiles[0].vy[0] <= 0.1f) {
            int32_t x0 = (int32_t)floorf(loc_prev[0] - HW), x1 = (int32_t)floorf(loc_prev[0] + HW);
            int32_t z0 = (int32_t)floorf(loc_prev[2] - HW), z1 = (int32_t)floorf(loc_prev[2] + HW);
            int32_t y0 = (int32_t)floorf(loc_prev[1] - 1.15f), y1 = (int32_t)floorf(loc_prev[1] + 0.15f);
            int on_deck = 0;
            for (int32_t by = y0; by <= y1 && !on_deck; ++by) {
                for (int32_t bz = z0; bz <= z1 && !on_deck; ++bz) {
                    for (int32_t bx = x0; bx <= x1 && !on_deck; ++bx) {
                        vf_subbox_t boxes[5];
                        uint32_t nb = vf_body_get_block_boxes(bid, bx, by, bz, boxes, 1);
                        for (uint32_t i = 0u; i < nb; ++i) {
                            float sx0 = (float)bx + (float)boxes[i].x0 * 0.0625f, sx1 = (float)bx + (float)boxes[i].x1 * 0.0625f;
                            float sy0 = (float)by + (float)boxes[i].y0 * 0.0625f, sy1 = (float)by + (float)boxes[i].y1 * 0.0625f;
                            float sz0 = (float)bz + (float)boxes[i].z0 * 0.0625f, sz1 = (float)bz + (float)boxes[i].z1 * 0.0625f;
                            if (sx1 > loc_prev[0] - HW && sx0 < loc_prev[0] + HW &&
                                sz1 > loc_prev[2] - HW && sz0 < loc_prev[2] + HW &&
                                loc_prev[1] >= sy0 - 0.05f && loc_prev[1] <= sy1 + 0.15f) {
                                on_deck = 1;
                                break;
                            }
                        }
                    }
                }
            }
            if (on_deck) {
                float carried[3];
                vf_quat_rot_vec3(carried, g_bodies.quat[bid], loc_prev);
                g_phys.tiles[0].px[0] = g_bodies.pos[bid][0] + carried[0]; g_phys.tiles[0].py[0] = g_bodies.pos[bid][1] + carried[1]; g_phys.tiles[0].pz[0] = g_bodies.pos[bid][2] + carried[2];
                if (!is_fly) g_phys.tiles[0].flags[0] |= VF_PHYS_FLAG_ONGROUND;
            }
        }
    }
    /* 2. Resolve exact sub-box floor/step-up, lateral walls, and ceiling in current body transform */
    float rel[3] = {
        g_phys.tiles[0].px[0] - g_bodies.pos[bid][0],
        g_phys.tiles[0].py[0] - g_bodies.pos[bid][1],
        g_phys.tiles[0].pz[0] - g_bodies.pos[bid][2]
    };
    float loc[3];
    vf_quat_inv_rot_vec3(loc, g_bodies.quat[bid], rel);
    if (loc[0] < (float)g_bodies.min_b[bid][0] - 1.5f || loc[0] > (float)g_bodies.max_b[bid][0] + 2.5f ||
        loc[1] < (float)g_bodies.min_b[bid][1] - 2.5f || loc[1] > (float)g_bodies.max_b[bid][1] + 3.0f ||
        loc[2] < (float)g_bodies.min_b[bid][2] - 1.5f || loc[2] > (float)g_bodies.max_b[bid][2] + 2.5f) {
        return;
    }
    int modified = 0;
    /* 2a. Floor support & step-up (step_h = 0.55f for slabs/stairs/trapdoors) */
    if (g_phys.tiles[0].vy[0] <= 0.1f) {
        int32_t x0 = (int32_t)floorf(loc[0] - HW), x1 = (int32_t)floorf(loc[0] + HW);
        int32_t z0 = (int32_t)floorf(loc[2] - HW), z1 = (int32_t)floorf(loc[2] + HW);
        int32_t y0 = (int32_t)floorf(loc[1] - 1.05f), y1 = (int32_t)floorf(loc[1] + 0.60f);
        int found_top = 0;
        float best_top = -1e9f;
        for (int32_t by = y0; by <= y1; ++by) {
            for (int32_t bz = z0; bz <= z1; ++bz) {
                for (int32_t bx = x0; bx <= x1; ++bx) {
                    vf_subbox_t boxes[5];
                    uint32_t nb = vf_body_get_block_boxes(bid, bx, by, bz, boxes, 1);
                    for (uint32_t i = 0u; i < nb; ++i) {
                        float sx0 = (float)bx + (float)boxes[i].x0 * 0.0625f, sx1 = (float)bx + (float)boxes[i].x1 * 0.0625f;
                        float sy0 = (float)by + (float)boxes[i].y0 * 0.0625f, sy1 = (float)by + (float)boxes[i].y1 * 0.0625f;
                        float sz0 = (float)bz + (float)boxes[i].z0 * 0.0625f, sz1 = (float)bz + (float)boxes[i].z1 * 0.0625f;
                        if (sx1 <= loc[0] - HW + 1e-4f || sx0 >= loc[0] + HW - 1e-4f) continue;
                        if (sz1 <= loc[2] - HW + 1e-4f || sz0 >= loc[2] + HW - 1e-4f) continue;
                        if (loc[1] >= sy0 - 0.05f && sy1 <= loc[1] + 0.55f && sy1 >= loc[1] - 0.15f) {
                            if (!found_top || sy1 > best_top) {
                                if (!body_aabb_hits_subbox(bid, loc[0] - HW + 0.02f, sy1 + 0.05f, loc[2] - HW + 0.02f,
                                                           loc[0] + HW - 0.02f, sy1 + PH, loc[2] + HW - 0.02f)) {
                                    best_top = sy1;
                                    found_top = 1;
                                }
                            }
                        }
                    }
                }
            }
        }
        if (found_top) {
            loc[1] = best_top;
            if (g_phys.tiles[0].vy[0] < 0.0f) g_phys.tiles[0].vy[0] = 0.0f;
            if (!is_fly) g_phys.tiles[0].flags[0] |= VF_PHYS_FLAG_ONGROUND;
            modified = 1;
        }
    }
    /* 2b. Lateral walls: sub-boxes vertically overlapping [loc.y + 0.56f, loc.y + 1.75f] */
    {
        float wy0 = loc[1] + 0.56f, wy1 = loc[1] + 1.75f;
        int32_t by0 = (int32_t)floorf(wy0) - 1, by1 = (int32_t)floorf(wy1);
        int32_t x0 = (int32_t)floorf(loc[0] - HW), x1 = (int32_t)floorf(loc[0] + HW);
        int32_t z0 = (int32_t)floorf(loc[2] - HW), z1 = (int32_t)floorf(loc[2] + HW);
        for (int32_t by = by0; by <= by1; ++by) {
            for (int32_t bz = z0; bz <= z1; ++bz) {
                for (int32_t bx = x0; bx <= x1; ++bx) {
                    vf_subbox_t boxes[5];
                    uint32_t nb = vf_body_get_block_boxes(bid, bx, by, bz, boxes, 1);
                    for (uint32_t i = 0u; i < nb; ++i) {
                        float sy0 = (float)by + (float)boxes[i].y0 * 0.0625f, sy1 = (float)by + (float)boxes[i].y1 * 0.0625f;
                        if (sy1 <= wy0 || sy0 >= wy1) continue;
                        float sx0 = (float)bx + (float)boxes[i].x0 * 0.0625f, sx1 = (float)bx + (float)boxes[i].x1 * 0.0625f;
                        float sz0 = (float)bz + (float)boxes[i].z0 * 0.0625f, sz1 = (float)bz + (float)boxes[i].z1 * 0.0625f;
                        float px_neg = (loc[0] + HW) - sx0, px_pos = sx1 - (loc[0] - HW);
                        float pz_neg = (loc[2] + HW) - sz0, pz_pos = sz1 - (loc[2] - HW);
                        if (px_neg <= 0.0f || px_pos <= 0.0f || pz_neg <= 0.0f || pz_pos <= 0.0f) continue;
                        float mx = (px_neg < px_pos) ? px_neg : px_pos;
                        float mz = (pz_neg < pz_pos) ? pz_neg : pz_pos;
                        float m  = (mx < mz) ? mx : mz;
                        if (m < 0.65f) {
                            if (mx <= mz) loc[0] += (px_neg < px_pos) ? -px_neg : px_pos;
                            else          loc[2] += (pz_neg < pz_pos) ? -pz_neg : pz_pos;
                            modified = 1;
                        }
                    }
                }
            }
        }
    }
    /* 2c. Ceiling clamp when jumping / rising (vy > 0) */
    if (g_phys.tiles[0].vy[0] > 0.0f) {
        int32_t x0 = (int32_t)floorf(loc[0] - HW), x1 = (int32_t)floorf(loc[0] + HW);
        int32_t z0 = (int32_t)floorf(loc[2] - HW), z1 = (int32_t)floorf(loc[2] + HW);
        int32_t by0 = (int32_t)floorf(loc[1] + 1.0f), by1 = (int32_t)floorf(loc[1] + PH + 0.1f);
        for (int32_t by = by0; by <= by1; ++by) {
            for (int32_t bz = z0; bz <= z1; ++bz) {
                for (int32_t bx = x0; bx <= x1; ++bx) {
                    vf_subbox_t boxes[5];
                    uint32_t nb = vf_body_get_block_boxes(bid, bx, by, bz, boxes, 1);
                    for (uint32_t i = 0u; i < nb; ++i) {
                        float sx0 = (float)bx + (float)boxes[i].x0 * 0.0625f, sx1 = (float)bx + (float)boxes[i].x1 * 0.0625f;
                        float sy0 = (float)by + (float)boxes[i].y0 * 0.0625f, sy1 = (float)by + (float)boxes[i].y1 * 0.0625f;
                        float sz0 = (float)bz + (float)boxes[i].z0 * 0.0625f, sz1 = (float)bz + (float)boxes[i].z1 * 0.0625f;
                        if (sx1 <= loc[0] - HW + 1e-4f || sx0 >= loc[0] + HW - 1e-4f) continue;
                        if (sz1 <= loc[2] - HW + 1e-4f || sz0 >= loc[2] + HW - 1e-4f) continue;
                        if (loc[1] + PH > sy0 && loc[1] + 1.0f < sy1) {
                            loc[1] = sy0 - PH;
                            g_phys.tiles[0].vy[0] = 0.0f;
                            modified = 1;
                        }
                    }
                }
            }
        }
    }
    if (modified) {
        float wrel[3];
        vf_quat_rot_vec3(wrel, g_bodies.quat[bid], loc);
        g_phys.tiles[0].px[0] = g_bodies.pos[bid][0] + wrel[0]; g_phys.tiles[0].py[0] = g_bodies.pos[bid][1] + wrel[1]; g_phys.tiles[0].pz[0] = g_bodies.pos[bid][2] + wrel[2];
    }
}

void vf_body_carry_player(uint16_t bid, const float prev_p[3], const float prev_q[4]) {
    vf_body_collide_and_carry_player(bid, prev_p, prev_q);
}

void vf_body_collide_world(uint16_t bid) {
    if (bid == 0u || bid >= VF_BODY_MAX || !g_bodies.used[bid]) return;
    if (g_bodies.block_count[bid] == 0u) return;
    int32_t x0 = g_bodies.min_b[bid][0], x1 = g_bodies.max_b[bid][0];
    int32_t y0 = g_bodies.min_b[bid][1], y1 = g_bodies.max_b[bid][1];
    int32_t z0 = g_bodies.min_b[bid][2], z1 = g_bodies.max_b[bid][2];
    int32_t sx = x1 - x0 + 1, sy = y1 - y0 + 1, sz = z1 - z0 + 1;
    if (sx <= 0 || sy <= 0 || sz <= 0) return;
    int32_t step_x = (sx > 16) ? ((sx + 15) / 16) : 1;
    int32_t step_y = (sy > 16) ? ((sy + 15) / 16) : 1;
    int32_t step_z = (sz > 16) ? ((sz + 15) / 16) : 1;
    float com_rot[3], com_w[3];
    vf_quat_rot_vec3(com_rot, g_bodies.quat[bid], g_bodies.com[bid]);
    com_w[0] = g_bodies.pos[bid][0] + com_rot[0]; com_w[1] = g_bodies.pos[bid][1] + com_rot[1]; com_w[2] = g_bodies.pos[bid][2] + com_rot[2];
    float best_pen = 0.0f;
    float best_n[3] = { 0.0f, 1.0f, 0.0f };
    float best_p[3] = { 0.0f, 0.0f, 0.0f };
    int hit_cnt = 0;
    static const int8_t D6[6][3] = {
        { 0, 1, 0 }, { 0,-1, 0 }, { 1, 0, 0 }, { -1, 0, 0 }, { 0, 0, 1 }, { 0, 0,-1 }
    };
    for (int32_t by = y0; by <= y1; by += step_y) {
        for (int32_t bz = z0; bz <= z1; bz += step_z) {
            for (int32_t bx = x0; bx <= x1; bx += step_x) {
                vf_subbox_t boxes[5];
                uint32_t nb = vf_body_get_block_boxes(bid, bx, by, bz, boxes, 1);
                if (nb == 0u) continue;
                for (uint32_t bi = 0u; bi < nb; ++bi) {
                    const vf_subbox_t *sb = &boxes[bi];
                    float hx = (float)(sb->x1 - sb->x0) * 0.03125f, hy = (float)(sb->y1 - sb->y0) * 0.03125f, hz = (float)(sb->z1 - sb->z0) * 0.03125f;
                    float c_loc[3] = {
                        (float)bx + (float)(sb->x0 + sb->x1) * 0.03125f,
                        (float)by + (float)(sb->y0 + sb->y1) * 0.03125f,
                        (float)bz + (float)(sb->z0 + sb->z1) * 0.03125f
                    };
                    float c_rot[3], p_w[3];
                    vf_quat_rot_vec3(c_rot, g_bodies.quat[bid], c_loc);
                    p_w[0] = g_bodies.pos[bid][0] + c_rot[0]; p_w[1] = g_bodies.pos[bid][1] + c_rot[1]; p_w[2] = g_bodies.pos[bid][2] + c_rot[2];
                    /* Sample center and bottom of sub-box against world-0 solid grid */
                    int32_t wx = (int32_t)floorf(p_w[0]);
                    int32_t wy = (int32_t)floorf(p_w[1] - hy + 0.02f);
                    int32_t wz = (int32_t)floorf(p_w[2]);
                    if (!is_world_solid_1bit(wx, wy, wz)) {
                        wy = (int32_t)floorf(p_w[1]);
                        if (!is_world_solid_1bit(wx, wy, wz)) continue;
                    }
                    /* Project sub-box local half-extents onto candidate world escape normal */
                    float min_esc = 1e9f;
                    float n_w[3] = { 0.0f, 1.0f, 0.0f };
                    float best_r_ext = hy;
                    int found_dir = 0;
                    for (int d = 0; d < 6; ++d) {
                        if (is_world_solid_1bit(wx + D6[d][0], wy + D6[d][1], wz + D6[d][2])) continue;
                        float nw[3] = { (float)D6[d][0], (float)D6[d][1], (float)D6[d][2] };
                        float nl[3];
                        vf_quat_inv_rot_vec3(nl, g_bodies.quat[bid], nw);
                        float rext = fabsf(nl[0]) * hx + fabsf(nl[1]) * hy + fabsf(nl[2]) * hz;
                        float pen = rext;
                        if (d == 0)      pen = ((float)(wy + 1) - p_w[1]) + rext;
                        else if (d == 1) pen = (p_w[1] - (float)wy) + rext;
                        else if (d == 2) pen = ((float)(wx + 1) - p_w[0]) + rext;
                        else if (d == 3) pen = (p_w[0] - (float)wx) + rext;
                        else if (d == 4) pen = ((float)(wz + 1) - p_w[2]) + rext;
                        else             pen = (p_w[2] - (float)wz) + rext;
                        float score = (d == 0) ? (pen * 0.85f) : pen;
                        if (!found_dir || score < min_esc) {
                            min_esc = score;
                            n_w[0] = nw[0]; n_w[1] = nw[1]; n_w[2] = nw[2];
                            best_r_ext = rext;
                            found_dir = 1;
                        }
                    }
                    float real_pen = best_r_ext;
                    if (n_w[1] > 0.5f)       real_pen = ((float)(wy + 1) - p_w[1]) + best_r_ext;
                    else if (n_w[1] < -0.5f) real_pen = (p_w[1] - (float)wy) + best_r_ext;
                    else if (n_w[0] > 0.5f)  real_pen = ((float)(wx + 1) - p_w[0]) + best_r_ext;
                    else if (n_w[0] < -0.5f) real_pen = (p_w[0] - (float)wx) + best_r_ext;
                    else if (n_w[2] > 0.5f)  real_pen = ((float)(wz + 1) - p_w[2]) + best_r_ext;
                    else if (n_w[2] < -0.5f) real_pen = (p_w[2] - (float)wz) + best_r_ext;
                    if (real_pen > best_pen) {
                        best_pen = real_pen;
                        best_n[0] = n_w[0]; best_n[1] = n_w[1]; best_n[2] = n_w[2];
                        best_p[0] = p_w[0]; best_p[1] = p_w[1]; best_p[2] = p_w[2];
                    }
                    hit_cnt++;
                }
            }
        }
    }
    if (hit_cnt == 0 || best_pen <= 0.0f) return;
    float push = (best_pen > 0.5f) ? 0.5f : best_pen;
    for (int k = 0; k < 3; ++k) g_bodies.pos[bid][k] += best_n[k] * push;
    float r_w[3] = { best_p[0] - com_w[0], best_p[1] - com_w[1], best_p[2] - com_w[2] };
    float w_xr[3] = {
        g_bodies.ang_vel[bid][1] * r_w[2] - g_bodies.ang_vel[bid][2] * r_w[1],
        g_bodies.ang_vel[bid][2] * r_w[0] - g_bodies.ang_vel[bid][0] * r_w[2],
        g_bodies.ang_vel[bid][0] * r_w[1] - g_bodies.ang_vel[bid][1] * r_w[0]
    };
    float v_pt[3] = {
        g_bodies.vel[bid][0] + w_xr[0],
        g_bodies.vel[bid][1] + w_xr[1],
        g_bodies.vel[bid][2] + w_xr[2]
    };
    float vn = v_pt[0]*best_n[0] + v_pt[1]*best_n[1] + v_pt[2]*best_n[2];
    if (vn < 0.0f) {
        float rn[3] = {
            r_w[1]*best_n[2] - r_w[2]*best_n[1],
            r_w[2]*best_n[0] - r_w[0]*best_n[2],
            r_w[0]*best_n[1] - r_w[1]*best_n[0]
        };
        float rn_loc[3], irn_loc[3], irn_w[3];
        vf_quat_inv_rot_vec3(rn_loc, g_bodies.quat[bid], rn);
        for (int k = 0; k < 3; ++k) irn_loc[k] = rn_loc[k] * g_bodies.inv_inertia[bid][k];
        vf_quat_rot_vec3(irn_w, g_bodies.quat[bid], irn_loc);
        float ang_term[3] = {
            irn_w[1]*r_w[2] - irn_w[2]*r_w[1],
            irn_w[2]*r_w[0] - irn_w[0]*r_w[2],
            irn_w[0]*r_w[1] - irn_w[1]*r_w[0]
        };
        float denom = g_bodies.inv_mass[bid] + (best_n[0]*ang_term[0] + best_n[1]*ang_term[1] + best_n[2]*ang_term[2]);
        if (denom < 1e-6f) denom = 1e-6f;
        float j = -(1.0f + 0.15f) * vn / denom;
        for (int k = 0; k < 3; ++k) { g_bodies.vel[bid][k] += best_n[k] * (j * g_bodies.inv_mass[bid]); g_bodies.ang_vel[bid][k] += irn_w[k] * j; }
        float vt[3] = { v_pt[0] - best_n[0]*vn, v_pt[1] - best_n[1]*vn, v_pt[2] - best_n[2]*vn };
        float vt_len = sqrtf(vt[0]*vt[0] + vt[1]*vt[1] + vt[2]*vt[2]);
        if (vt_len > 1e-4f) {
            float jt = vt_len / denom;
            float max_jt = 0.35f * j;
            if (jt > max_jt) jt = max_jt;
            float inv_l = 1.0f / vt_len;
            for (int k = 0; k < 3; ++k) g_bodies.vel[bid][k] -= (vt[k] * inv_l) * (jt * g_bodies.inv_mass[bid]);
        }
    }
}

void vf_body_recompute_bounds_mass(uint16_t bid) {
    if (bid == 0u || bid >= VF_BODY_MAX || !g_bodies.used[bid]) return;
    int32_t mn[3] = { INT32_MAX, INT32_MAX, INT32_MAX };
    int32_t mx[3] = { INT32_MIN, INT32_MIN, INT32_MIN };
    double sx = 0.0, sy = 0.0, sz = 0.0;
    uint32_t cnt = 0u;
    for (uint32_t s = 0u; s < g_sec_cnt; ++s) {
        if (g_secs[s].body_id != bid) continue;
        int32_t bx0 = g_secs[s].sx * 16, by0 = g_secs[s].sy * 16, bz0 = g_secs[s].sz * 16;
        for (uint32_t idx = 0u; idx < 4096u; ++idx) {
            if (VF_CELL_ID(sec_read_blk(&g_secs[s], idx)) == VF_ST_AIR) continue;
            int32_t lx = bx0 + (int32_t)(idx & 15u);
            int32_t lz = bz0 + (int32_t)((idx >> 4u) & 15u);
            int32_t ly = by0 + (int32_t)(idx >> 8u);
            mn[0] = (lx < mn[0]) ? lx : mn[0]; mx[0] = (lx > mx[0]) ? lx : mx[0];
            mn[1] = (ly < mn[1]) ? ly : mn[1]; mx[1] = (ly > mx[1]) ? ly : mx[1];
            mn[2] = (lz < mn[2]) ? lz : mn[2]; mx[2] = (lz > mx[2]) ? lz : mx[2];
            sx += (double)lx + 0.5; sy += (double)ly + 0.5; sz += (double)lz + 0.5;
            cnt++;
        }
    }
    g_bodies.block_count[bid] = cnt;
    if (cnt == 0u) {
        memset(g_bodies.min_b[bid], 0, 12u); memset(g_bodies.max_b[bid], 0, 12u);
        memset(g_bodies.com[bid], 0, 12u);
        g_bodies.mass[bid] = 1.0f; g_bodies.inv_mass[bid] = 1.0f;
        g_bodies.inv_inertia[bid][0] = g_bodies.inv_inertia[bid][1] = g_bodies.inv_inertia[bid][2] = 1.0f;
        return;
    }
    g_bodies.min_b[bid][0] = mn[0]; g_bodies.min_b[bid][1] = mn[1]; g_bodies.min_b[bid][2] = mn[2];
    g_bodies.max_b[bid][0] = mx[0]; g_bodies.max_b[bid][1] = mx[1]; g_bodies.max_b[bid][2] = mx[2];
    g_bodies.com[bid][0] = (float)(sx / (double)cnt);
    g_bodies.com[bid][1] = (float)(sy / (double)cnt);
    g_bodies.com[bid][2] = (float)(sz / (double)cnt);
    float m = (float)cnt * 100.0f;
    g_bodies.mass[bid] = m; g_bodies.inv_mass[bid] = 1.0f / m;
    float ex = (float)(mx[0] - mn[0] + 1), ey = (float)(mx[1] - mn[1] + 1), ez = (float)(mx[2] - mn[2] + 1);
    float ix = (1.0f / 12.0f) * m * (ey*ey + ez*ez);
    float iy = (1.0f / 12.0f) * m * (ex*ex + ez*ez);
    float iz = (1.0f / 12.0f) * m * (ex*ex + ey*ey);
    g_bodies.inv_inertia[bid][0] = (ix > 1e-3f) ? (1.0f / ix) : 1.0f;
    g_bodies.inv_inertia[bid][1] = (iy > 1e-3f) ? (1.0f / iy) : 1.0f;
    g_bodies.inv_inertia[bid][2] = (iz > 1e-3f) ? (1.0f / iz) : 1.0f;
}
