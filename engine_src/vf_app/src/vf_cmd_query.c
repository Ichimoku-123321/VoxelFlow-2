#include "vf_cmd.h"
#include "vf_app_internal.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static float q_u32_to_f32(uint32_t u) {
    float f = 0.0f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

static void compute_local_basis(float left_out[3], float up_out[3], float fwd_out[3]) {
    float yr = g_last_yaw * 0.0174532925f;
    float pr = g_last_pitch * 0.0174532925f;
    float cp = cosf(pr);
    float sp = sinf(pr);
    float sy = sinf(yr);
    float cy = cosf(yr);

    /* Forward matches update_raycast: (-sin(yr)*cos(pr), -sin(pr), cos(yr)*cos(pr)) */
    fwd_out[0] = -sy * cp;
    fwd_out[1] = -sp;
    fwd_out[2] =  cy * cp;

    /* Singularity-free Left vector: always unit-length in XZ plane even at pitch == +-90 deg */
    left_out[0] =  cy;
    left_out[1] =  0.0f;
    left_out[2] =  sy;

    /* Up = Forward x Left (unit-length orthogonal triad) */
    up_out[0] = fwd_out[1] * left_out[2] - fwd_out[2] * left_out[1];
    up_out[1] = fwd_out[2] * left_out[0] - fwd_out[0] * left_out[2];
    up_out[2] = fwd_out[0] * left_out[1] - fwd_out[1] * left_out[0];
}

int vf_cmd_resolve_f32(int32_t x, int32_t y, int32_t z, const float f[3], uint8_t mode,
                       float *ox, float *oy, float *oz)
{
    if (mode == VF_CM_HIT) {
        if (!g_hit_valid) { vf_cmd_outf("ERR: @hit requires a valid target block\n"); return 0; }
        *ox = (float)g_hit_x + 0.5f;
        *oy = (float)g_hit_y + 1.0f;
        *oz = (float)g_hit_z + 0.5f;
        return 1;
    }
    if (mode == VF_CM_PLACE) {
        if (!g_hit_valid) { vf_cmd_outf("ERR: @place requires a valid target block\n"); return 0; }
        *ox = (float)(g_hit_x + g_hit_nx) + 0.5f;
        *oy = (float)(g_hit_y + g_hit_ny) + 0.5f;
        *oz = (float)(g_hit_z + g_hit_nz) + 0.5f;
        return 1;
    }
    if (mode == VF_CM_LOCAL) {
        float L[3], U[3], F[3];
        compute_local_basis(L, U, F);
        float px = g_phys.tiles[0].px[0];
        float py = g_phys.tiles[0].py[0];
        float pz = g_phys.tiles[0].pz[0];
        *ox = px + L[0] * f[0] + U[0] * f[1] + F[0] * f[2];
        *oy = py + L[1] * f[0] + U[1] * f[1] + F[1] * f[2];
        *oz = pz + L[2] * f[0] + U[2] * f[1] + F[2] * f[2];
        return 1;
    }

    float base[3] = { g_phys.tiles[0].px[0], g_phys.tiles[0].py[0], g_phys.tiles[0].pz[0] };
    float abs_v[3] = { q_u32_to_f32((uint32_t)x), q_u32_to_f32((uint32_t)y), q_u32_to_f32((uint32_t)z) };
    float out[3];
    for (int a = 0; a < 3; ++a) {
        if (mode & VF_CM_AXIS_REL(a)) out[a] = base[a] + f[a];
        else                          out[a] = abs_v[a];
    }
    *ox = out[0]; *oy = out[1]; *oz = out[2];
    return 1;
}

int vf_cmd_resolve_i32(int32_t x, int32_t y, int32_t z, const float f[3], uint8_t mode,
                       int32_t *ox, int32_t *oy, int32_t *oz)
{
    if (mode == VF_CM_ABS) {
        *ox = x; *oy = y; *oz = z;
        return 1;
    }
    if (mode == VF_CM_HIT) {
        if (!g_hit_valid) { vf_cmd_outf("ERR: @hit requires a valid target block\n"); return 0; }
        *ox = g_hit_x; *oy = g_hit_y; *oz = g_hit_z;
        return 1;
    }
    if (mode == VF_CM_PLACE) {
        if (!g_hit_valid) { vf_cmd_outf("ERR: @place requires a valid target block\n"); return 0; }
        *ox = g_hit_x + g_hit_nx; *oy = g_hit_y + g_hit_ny; *oz = g_hit_z + g_hit_nz;
        return 1;
    }
    if (mode == VF_CM_LOCAL) {
        float L[3], U[3], F[3];
        compute_local_basis(L, U, F);
        float eye[3];
        get_cam_eye(eye);
        *ox = (int32_t)floorf(eye[0] + L[0] * f[0] + U[0] * f[1] + F[0] * f[2]);
        *oy = (int32_t)floorf(eye[1] + L[1] * f[0] + U[1] * f[1] + F[1] * f[2]);
        *oz = (int32_t)floorf(eye[2] + L[2] * f[0] + U[2] * f[1] + F[2] * f[2]);
        return 1;
    }

    float base[3] = { g_phys.tiles[0].px[0], g_phys.tiles[0].py[0], g_phys.tiles[0].pz[0] };
    int32_t abs_v[3] = { x, y, z };
    int32_t out[3];
    for (int a = 0; a < 3; ++a) {
        if (mode & VF_CM_AXIS_REL(a)) out[a] = (int32_t)floorf(base[a] + f[a]);
        else                          out[a] = abs_v[a];
    }
    *ox = out[0]; *oy = out[1]; *oz = out[2];
    return 1;
}

void vf_cmd_exec_query(const vf_cmd_t *c) {
    if (!c) return;
    switch (c->op) {
        case VF_CMD_QUERY_POS:
            vf_cmd_outf("POS %.2f %.2f %.2f yaw=%.1f pitch=%.1f\n",
                        g_phys.tiles[0].px[0], g_phys.tiles[0].py[0], g_phys.tiles[0].pz[0],
                        g_last_yaw, g_last_pitch);
            break;
        case VF_CMD_QUERY_HIT:
            if (!g_hit_valid) {
                vf_cmd_outf("HIT none\n");
            } else {
                uint16_t cell = get_block_body(g_hit_body_id, g_hit_x, g_hit_y, g_hit_z);
                uint16_t bid  = VF_CELL_ID(cell);
                const char *nm = (bid < g_block_def_count) ? vf_stone_get_block_name(bid) : "unknown";
                vf_cmd_outf("HIT body=%u pos=%d %d %d norm=%d %d %d blk=%s(%u:%u)\n",
                            (unsigned)g_hit_body_id, g_hit_x, g_hit_y, g_hit_z,
                            g_hit_nx, g_hit_ny, g_hit_nz, nm ? nm : "air",
                            (unsigned)bid, (unsigned)VF_CELL_META(cell));
            }
            break;
        case VF_CMD_QUERY_GET: {
            int32_t gx = 0, gy = 0, gz = 0;
            if (!vf_cmd_resolve_i32(c->x0, c->y0, c->z0, c->f0, c->c0_mode, &gx, &gy, &gz)) return;
            uint16_t b = (c->c0_mode == VF_CM_HIT) ? g_hit_body_id : 0u;
            uint16_t cell = get_block_body(b, gx, gy, gz);
            uint16_t id   = VF_CELL_ID(cell);
            const char *nm = (id < g_block_def_count) ? vf_stone_get_block_name(id) : "unknown";
            vf_cmd_outf("BLK %d %d %d body=%u id=%u meta=%u name=%s\n",
                        gx, gy, gz, (unsigned)b, (unsigned)id, (unsigned)VF_CELL_META(cell), nm ? nm : "air");
            break;
        }
        case VF_CMD_QUERY_RS: {
            int32_t gx = 0, gy = 0, gz = 0;
            if (!vf_cmd_resolve_i32(c->x0, c->y0, c->z0, c->f0, c->c0_mode, &gx, &gy, &gz)) return;
            uint16_t b = (c->c0_mode == VF_CM_HIT) ? g_hit_body_id : 0u;
            uint16_t nid = vf_rs_find(&g_rs, b, gx, gy, gz);
            if (nid == VF_RS_NONE) {
                vf_cmd_outf("RS (%d,%d,%d) body=%u none\n", gx, gy, gz, (unsigned)b);
            } else {
                vf_cmd_outf("RS (%d,%d,%d) body=%u nid=%u kind=%u net=%u state=%u param=%u\n",
                            gx, gy, gz, (unsigned)b, (unsigned)nid, (unsigned)g_rs.kind[nid],
                            (unsigned)g_rs.net_val[nid], (unsigned)g_rs.state[nid], (unsigned)g_rs.param[nid]);
            }
            break;
        }
        case VF_CMD_BODY_LIST: {
            uint32_t cnt = 0u;
            for (uint16_t i = 1u; i < VF_BODY_MAX; ++i) {
                if (!g_bodies.used[i]) continue;
                uint8_t fl = g_bodies.flags[i];
                const char *st = (fl & VF_BODY_F_DRYDOCK) ? "DRYDOCK"
                               : (fl & VF_BODY_F_LOCKED)  ? "LOCKED"
                               : (fl & VF_BODY_F_COUPLED) ? "COUPLED" : "FREE";
                vf_cmd_outf("BODY #%u [%s] blk=%u pos=(%.2f,%.2f,%.2f)\n",
                            (unsigned)i, st, (unsigned)g_bodies.block_count[i],
                            g_bodies.pos[i][0], g_bodies.pos[i][1], g_bodies.pos[i][2]);
                cnt++;
            }
            if (cnt == 0u) vf_cmd_outf("BODY none\n");
            break;
        }
        case VF_CMD_HELP:
            vf_cmd_outf("CMDS: set box boxh line ring clear pal map tp time mode rs drum tick body_detach body_drydock body_rot body_set body list helm pos hit get run py\n");
            vf_cmd_outf("COORDS: x y z | ~dx ~dy ~dz | ^L ^U ^F | @hit | @place  (leading / optional)\n");
            break;
        default:
            break;
    }
}
