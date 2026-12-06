#include "vf_world_nav.h"
#include <string.h>
#include <stdlib.h>

/* ============================================================================
 * Walkable Surface Helper (Supports +1 step-up, -2 step-down)
 * ============================================================================ */

static int32_t vf_find_step_y(const vf_bit_world_t *w, int32_t x, int32_t base_y, int32_t z) {
    /* Check same level first, then +1 up, then -1/-2 down */
    static const int8_t DY[4] = { 0, 1, -1, -2 };
    for (int i = 0; i < 4; ++i) {
        int32_t ty = base_y + DY[i];
        if (vf_bitworld_is_walkable(w, x, ty, z)) return ty;
    }
    return -32768;
}

/* ============================================================================
 * Flow Field Solver (64x64 around target, BFS Wave + Vector Directions)
 * ============================================================================ */

void vf_flow_build(const vf_bit_world_t *w, vf_flow_field_t *ff,
                   int32_t goal_x, int32_t goal_y, int32_t goal_z)
{
    int32_t half = (int32_t)(VF_FLOW_SIZE >> 1);
    ff->origin_x = goal_x - half;
    ff->origin_z = goal_z - half;

    for (uint32_t i = 0; i < VF_FLOW_CELLS; ++i) {
        ff->floor_y[i] = -32768;
        ff->dist[i]    = 0xFFFFu;
        ff->dir_x[i]   = 0;
        ff->dir_z[i]   = 0;
    }

    uint16_t queue[VF_FLOW_CELLS];
    uint32_t head = 0, tail = 0;

    uint32_t g_lx = (uint32_t)half;
    uint32_t g_lz = (uint32_t)half;
    uint32_t g_idx = g_lz * VF_FLOW_SIZE + g_lx;

    int32_t gy = vf_find_step_y(w, goal_x, goal_y, goal_z);
    if (gy == -32768) gy = goal_y;
    ff->floor_y[g_idx] = (int16_t)gy;
    ff->dist[g_idx]    = 0;
    queue[tail++]      = (uint16_t)g_idx;

    static const int8_t DX[4] = { 1, -1, 0,  0 };
    static const int8_t DZ[4] = { 0,  0, 1, -1 };

    while (head < tail) {
        uint32_t cidx = queue[head++];
        uint32_t lx = cidx & (VF_FLOW_SIZE - 1u);
        uint32_t lz = cidx / VF_FLOW_SIZE;
        int32_t  cy = ff->floor_y[cidx];
        uint16_t nd = (uint16_t)(ff->dist[cidx] + 1u);

        for (int d = 0; d < 4; ++d) {
            int32_t nlx = (int32_t)lx + DX[d];
            int32_t nlz = (int32_t)lz + DZ[d];
            if ((uint32_t)nlx >= VF_FLOW_SIZE || (uint32_t)nlz >= VF_FLOW_SIZE) continue;

            uint32_t nidx = (uint32_t)nlz * VF_FLOW_SIZE + (uint32_t)nlx;
            if (ff->dist[nidx] <= nd) continue;

            int32_t wx = ff->origin_x + nlx;
            int32_t wz = ff->origin_z + nlz;
            int32_t ny = vf_find_step_y(w, wx, cy, wz);
            if (ny == -32768) continue;

            ff->floor_y[nidx] = (int16_t)ny;
            ff->dist[nidx]    = nd;
            queue[tail++]     = (uint16_t)nidx;
        }
    }

    /* Compute flow vectors pointing toward lowest-distance neighbor */
    for (uint32_t lz = 0; lz < VF_FLOW_SIZE; ++lz) {
        for (uint32_t lx = 0; lx < VF_FLOW_SIZE; ++lx) {
            uint32_t idx = lz * VF_FLOW_SIZE + lx;
            uint16_t best_d = ff->dist[idx];
            if (best_d == 0xFFFFu || best_d == 0) continue;

            int8_t bdx = 0, bdz = 0;
            for (int d = 0; d < 4; ++d) {
                int32_t nlx = (int32_t)lx + DX[d];
                int32_t nlz = (int32_t)lz + DZ[d];
                if ((uint32_t)nlx >= VF_FLOW_SIZE || (uint32_t)nlz >= VF_FLOW_SIZE) continue;
                uint16_t nd = ff->dist[(uint32_t)nlz * VF_FLOW_SIZE + (uint32_t)nlx];
                if (nd < best_d) {
                    best_d = nd;
                    bdx = DX[d];
                    bdz = DZ[d];
                }
            }
            ff->dir_x[idx] = bdx;
            ff->dir_z[idx] = bdz;
        }
    }
}

void vf_flow_sample(const vf_flow_field_t *ff, int32_t x, int32_t z,
                    int8_t *out_dx, int8_t *out_dz)
{
    int32_t lx = x - ff->origin_x;
    int32_t lz = z - ff->origin_z;
    if ((uint32_t)lx >= VF_FLOW_SIZE || (uint32_t)lz >= VF_FLOW_SIZE) {
        *out_dx = 0; *out_dz = 0;
        return;
    }
    uint32_t idx = (uint32_t)lz * VF_FLOW_SIZE + (uint32_t)lx;
    *out_dx = ff->dir_x[idx];
    *out_dz = ff->dir_z[idx];
}

/* ============================================================================
 * Bounded A* Solver for Smart Hunters (Stack-Allocated, Zero Malloc)
 * ============================================================================ */

#define VF_ASTAR_WINDOW 64u
#define VF_ASTAR_CELLS  (VF_ASTAR_WINDOW * VF_ASTAR_WINDOW)

int vf_nav_astar_2d(const vf_bit_world_t *w,
                    int32_t sx, int32_t sy, int32_t sz,
                    int32_t gx, int32_t gy, int32_t gz,
                    vf_nav_point_t *out_path, uint32_t max_steps)
{
    (void)gy;
    int32_t ox = sx - (int32_t)(VF_ASTAR_WINDOW >> 1);
    int32_t oz = sz - (int32_t)(VF_ASTAR_WINDOW >> 1);

    int32_t glx = gx - ox, glz = gz - oz;
    if ((uint32_t)glx >= VF_ASTAR_WINDOW || (uint32_t)glz >= VF_ASTAR_WINDOW) return -1;

    uint16_t g_score[VF_ASTAR_CELLS];
    uint16_t f_score[VF_ASTAR_CELLS];
    int16_t  parent[VF_ASTAR_CELLS];
    int16_t  cell_y[VF_ASTAR_CELLS];
    uint8_t  closed[VF_ASTAR_CELLS];
    uint16_t open_list[VF_ASTAR_CELLS];

    for (uint32_t i = 0; i < VF_ASTAR_CELLS; ++i) {
        g_score[i] = 0xFFFFu; f_score[i] = 0xFFFFu;
        parent[i]  = -1;      closed[i]  = 0;
    }

    uint32_t slx = VF_ASTAR_WINDOW >> 1, slz = VF_ASTAR_WINDOW >> 1;
    uint32_t s_idx = slz * VF_ASTAR_WINDOW + slx;
    uint32_t g_idx = (uint32_t)glz * VF_ASTAR_WINDOW + (uint32_t)glx;

    g_score[s_idx] = 0;
    f_score[s_idx] = (uint16_t)(abs(glx - (int32_t)slx) + abs(glz - (int32_t)slz));
    cell_y[s_idx]  = (int16_t)sy;

    uint32_t open_cnt = 0;
    open_list[open_cnt++] = (uint16_t)s_idx;

    static const int8_t DX[4] = { 1, -1, 0,  0 };
    static const int8_t DZ[4] = { 0,  0, 1, -1 };

    int found = 0;
    while (open_cnt > 0) {
        uint32_t best_i = 0;
        for (uint32_t i = 1; i < open_cnt; ++i) {
            if (f_score[open_list[i]] < f_score[open_list[best_i]]) best_i = i;
        }
        uint32_t cur = open_list[best_i];
        open_list[best_i] = open_list[--open_cnt];
        if (cur == g_idx) { found = 1; break; }
        closed[cur] = 1;

        uint32_t cx = cur & (VF_ASTAR_WINDOW - 1u);
        uint32_t cz = cur / VF_ASTAR_WINDOW;
        int32_t  cy = cell_y[cur];

        for (int d = 0; d < 4; ++d) {
            int32_t nx = (int32_t)cx + DX[d];
            int32_t nz = (int32_t)cz + DZ[d];
            if ((uint32_t)nx >= VF_ASTAR_WINDOW || (uint32_t)nz >= VF_ASTAR_WINDOW) continue;

            uint32_t nidx = (uint32_t)nz * VF_ASTAR_WINDOW + (uint32_t)nx;
            if (closed[nidx]) continue;

            int32_t ny = vf_find_step_y(w, ox + nx, cy, oz + nz);
            if (ny == -32768) continue;

            uint16_t tent_g = (uint16_t)(g_score[cur] + 1u);
            if (tent_g < g_score[nidx]) {
                parent[nidx]  = (int16_t)cur;
                cell_y[nidx]  = (int16_t)ny;
                g_score[nidx] = tent_g;
                f_score[nidx] = (uint16_t)(tent_g + abs(glx - nx) + abs(glz - nz));
                open_list[open_cnt++] = (uint16_t)nidx;
            }
        }
    }

    if (!found) return -1;

    /* Reconstruct reverse path onto temp buffer, then write forward */
    vf_nav_point_t rev[256];
    uint32_t len = 0;
    int32_t cur = (int32_t)g_idx;
    while (cur >= 0 && len < 256) {
        int32_t lx = cur & (int32_t)(VF_ASTAR_WINDOW - 1u);
        int32_t lz = cur / (int32_t)VF_ASTAR_WINDOW;
        rev[len++] = (vf_nav_point_t){ ox + lx, cell_y[cur], oz + lz };
        if ((uint32_t)cur == s_idx) break;
        cur = parent[cur];
    }

    uint32_t out_n = (len < max_steps) ? len : max_steps;
    for (uint32_t i = 0; i < out_n; ++i) {
        out_path[i] = rev[len - 1u - i];
    }
    return (int)out_n;
}

/* ============================================================================
 * 1-Bit Passive Mob Wander (Sheep / Cows — Microseconds for Hundreds)
 * ============================================================================ */

int vf_mob_wander_step(const vf_bit_world_t *w,
                       int32_t x, int32_t y, int32_t z,
                       uint32_t *rng_state,
                       int32_t *out_nx, int32_t *out_ny, int32_t *out_nz)
{
    static const int8_t DX[4] = { 1, -1, 0,  0 };
    static const int8_t DZ[4] = { 0,  0, 1, -1 };

    uint32_t r = *rng_state * 1664525u + 1013904223u;
    *rng_state = r;
    uint32_t start_d = (r >> 24) & 3u;

    for (uint32_t k = 0; k < 4; ++k) {
        uint32_t d = (start_d + k) & 3u;
        int32_t tx = x + DX[d], tz = z + DZ[d];
        int32_t ty = vf_find_step_y(w, tx, y, tz);
        if (ty != -32768) {
            *out_nx = tx; *out_ny = ty; *out_nz = tz;
            return 1;
        }
    }
    *out_nx = x; *out_ny = y; *out_nz = z;
    return 0;
}
