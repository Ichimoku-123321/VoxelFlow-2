#include "vf_render_internal.h"

vf_draw_indirect_cmd_t *g_cmds = NULL;

static void mat4_mul(float out[16], const float a[16], const float b[16]) {
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 4; ++r) {
            out[c * 4 + r] = a[0 * 4 + r] * b[c * 4 + 0]
                           + a[1 * 4 + r] * b[c * 4 + 1]
                           + a[2 * 4 + r] * b[c * 4 + 2]
                           + a[3 * 4 + r] * b[c * 4 + 3];
        }
    }
}

static void mat4_perspective(float out[16], float fovy_rad, float aspect, float zn, float zf) {
    float f = 1.0f / tanf(fovy_rad * 0.5f);
    memset(out, 0, 64);
    out[0]  = f / aspect;
    out[5]  = f;
    out[10] = (zf + zn) / (zn - zf);
    out[11] = -1.0f;
    out[14] = (2.0f * zf * zn) / (zn - zf);
}

static void mat4_look_dir(float out[16], float ex, float ey, float ez, float dx, float dy, float dz) {
    float fx = dx, fy = dy, fz = dz;
    float fl = sqrtf(fx * fx + fy * fy + fz * fz);
    fx /= fl; fy /= fl; fz /= fl;
    float rx = -fz, ry = 0.0f, rz = fx;
    float rl = sqrtf(rx * rx + rz * rz);
    if (rl > 1e-6f) { rx /= rl; rz /= rl; } else { rx = 1.0f; rz = 0.0f; }
    float ux = ry * fz - rz * fy, uy = rz * fx - rx * fz, uz = rx * fy - ry * fx;

    out[0] = rx;  out[4] = ry;  out[8]  = rz;  out[12] = -(rx * ex + ry * ey + rz * ez);
    out[1] = ux;  out[5] = uy;  out[9]  = uz;  out[13] = -(ux * ex + uy * ey + uz * ez);
    out[2] = -fx; out[6] = -fy; out[10] = -fz; out[14] = (fx * ex + fy * ey + fz * ez);
    out[3] = 0.0f;out[7] = 0.0f;out[11] = 0.0f;out[15] = 1.0f;
}

/* Extract 6 normalized frustum planes from column-major ViewProj matrix */
static void extract_frustum(vf_frustum_planes_t *f, const float m[16]) {
    /* Left, Right, Bottom, Top, Near, Far */
    float raw[6][4] = {
        { m[3] + m[0], m[7] + m[4], m[11] + m[8],  m[15] + m[12] },
        { m[3] - m[0], m[7] - m[4], m[11] - m[8],  m[15] - m[12] },
        { m[3] + m[1], m[7] + m[5], m[11] + m[9],  m[15] + m[13] },
        { m[3] - m[1], m[7] - m[5], m[11] - m[9],  m[15] - m[13] },
        { m[3] + m[2], m[7] + m[6], m[11] + m[10], m[15] + m[14] },
        { m[3] - m[2], m[7] - m[6], m[11] - m[10], m[15] - m[14] }
    };
    for (int i = 0; i < 6; ++i) {
        float len = sqrtf(raw[i][0]*raw[i][0] + raw[i][1]*raw[i][1] + raw[i][2]*raw[i][2]);
        float inv = (len > 1e-6f) ? (1.0f / len) : 1.0f;
        for (int k = 0; k < 4; ++k) f->p[i][k] = raw[i][k] * inv;
    }
}

static uint32_t build_dynamic_instances(vf_dyn_instance_t *out, uint32_t max_cnt, float alpha) {
    uint32_t cnt = 0;
    for (uint32_t id = 1u; id < g_phys.body_count && cnt < max_cnt; ++id) {
        const vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
        uint32_t ln = id & 7u;
        if (!(t->flags[ln] & VF_PHYS_FLAG_ACTIVE)) continue;

        vf_dyn_instance_t *d = &out[cnt++];
        d->pos[0]    = t->prev_px[ln] + (t->px[ln] - t->prev_px[ln]) * alpha;
        d->pos[1]    = t->prev_py[ln] + (t->py[ln] - t->prev_py[ln]) * alpha;
        d->pos[2]    = t->prev_pz[ln] + (t->pz[ln] - t->prev_pz[ln]) * alpha;
        d->deform    = (t->kind[ln] == VF_BODY_ITEM) ? 0.0f : t->deform[ln];
        d->size[0]   = t->half_w[ln] * 2.0f;
        d->size[1]   = t->half_h[ln];
        d->size[2]   = t->half_w[ln] * 2.0f;
        d->rot_y     = t->rot_angle[ln];
        d->bend[0]   = t->bend_x[ln];
        d->bend[1]   = t->bend_z[ln];
        d->tex_layer = (uint32_t)t->tex_layer[ln];
        d->segs      = (t->kind[ln] == VF_BODY_ITEM) ? 1u : 4u;
    }
    for (uint32_t i = 0; i < SP_DMG_CAP && cnt < max_cnt; ++i) {
        if (!g_dmg_hp[i].used) continue;
        float ratio = 1.0f - (g_dmg_hp[i].hp / g_dmg_hp[i].max_hp);
        int stage = (int)(ratio * 10.0f);
        if (stage < 0) stage = 0;
        if (stage > 9) stage = 9;
        int32_t tex = g_destroy_tex[stage];
        if (tex < 0) continue;

        vf_dyn_instance_t *d = &out[cnt++];
        d->pos[0]    = (float)g_dmg_hp[i].wx + 0.5f;
        d->pos[1]    = (float)g_dmg_hp[i].wy - 0.002f;
        d->pos[2]    = (float)g_dmg_hp[i].wz + 0.5f;
        d->deform    = 0.0f;
        d->size[0]   = 1.004f;
        d->size[1]   = 1.004f;
        d->size[2]   = 1.004f;
        d->rot_y     = 0.0f;
        d->bend[0]   = 0.0f;
        d->bend[1]   = 0.0f;
        d->tex_layer = (uint32_t)tex;
        d->segs      = 1u;
    }
    /* Placed torches from sections with non-NULL support_mask (thin 0.14 x 0.65 x 0.14 sticks) */
    for (uint32_t s = 0; s < g_sec_cnt && cnt < max_cnt; ++s) {
        if (!g_secs[s].support_mask) continue;
        int32_t bx0 = g_secs[s].sx * 16, by0 = g_secs[s].sy * 16, bz0 = g_secs[s].sz * 16;
        for (int w = 0; w < 64 && cnt < max_cnt; ++w) {
            uint64_t mask = g_secs[s].support_mask[w];
            while (mask && cnt < max_cnt) {
                int bit = __builtin_ctzll(mask);
                mask &= mask - 1ULL;
                int y = w >> 2, z = ((w & 3) << 2) | (bit >> 4), x = bit & 15;
                vf_dyn_instance_t *d = &out[cnt++];
                d->pos[0] = (float)(bx0 + x) + 0.5f;
                d->pos[1] = (float)(by0 + y);
                d->pos[2] = (float)(bz0 + z) + 0.5f;
                d->deform = 0.0f;
                d->size[0] = 0.14f; d->size[1] = 0.65f; d->size[2] = 0.14f;
                d->rot_y = 0.0f; d->bend[0] = 0.0f; d->bend[1] = 0.0f;
                d->tex_layer = g_tex[VF_ST_TORCH];
                d->segs = 1u;
            }
        }
    }
    /* Promoted articulated chest lids + child metallic latches (segs == 0x80000000u hinged-bone mode) */
    for (uint32_t i = 0u; i < VF_CHEST_ANIM_MAX && cnt + 1u < max_cnt; ++i) {
        const vf_chest_anim_t *a = &g_chest_anims[i];
        if (!a->active || a->render_mode == 2u) continue;
        float pitch = a->prev_angle + (a->angle - a->prev_angle) * alpha;
        float yaw = 0.0f;
        float cx = (float)a->wx + 0.5f + ((a->render_mode == 1u) ? (float)a->partner_dx * 0.5f : 0.0f);
        float cz = (float)a->wz + 0.5f + ((a->render_mode == 1u) ? (float)a->partner_dz * 0.5f : 0.0f);
        float px = cx, py = (float)a->wy + 0.625f, pz = cz;
        float lid_w = (a->render_mode == 1u) ? 1.875f : 0.875f;

        static const float CHEST_YAW[4] = { 0.0f, 3.14159265f, -1.57079633f, 1.57079633f };
        uint32_t cf = a->facing & 3u;
        yaw = CHEST_YAW[cf];
        if (cf < 2u) pz = (float)a->wz + ((cf == 0u) ? 0.0625f : 0.9375f);
        else         px = (float)a->wx + ((cf == 2u) ? 0.0625f : 0.9375f);

        /* Parent bone: unified lid (14/16 single or 30/16 double, h=4/16, depth=14/16) */
        vf_dyn_instance_t *lid = &out[cnt++];
        lid->pos[0]    = px; lid->pos[1] = py; lid->pos[2] = pz;
        lid->deform    = 0.0f;
        lid->size[0]   = lid_w; lid->size[1] = 0.25f; lid->size[2] = 0.875f;
        lid->rot_y     = yaw;
        lid->bend[0]   = pitch;
        lid->bend[1]   = 0.0f;
        lid->tex_layer = (uint32_t)a->lid_tex;
        lid->segs      = 0x80000000u;

        /* Child bone: single centered 3D metallic latch (2x4x1) at front edge z=+14/16 */
        vf_dyn_instance_t *lt = &out[cnt++];
        lt->pos[0]    = px; lt->pos[1] = py; lt->pos[2] = pz;
        lt->deform    = 0.875f;
        lt->size[0]   = 0.125f; lt->size[1] = 0.25f; lt->size[2] = 0.0625f;
        lt->rot_y     = yaw;
        lt->bend[0]   = pitch;
        lt->bend[1]   = -0.1875f;
        lt->tex_layer = (uint32_t)a->latch_tex;
        lt->segs      = 0x80000000u;
    }
    /* 8A/20 REDSTONE — zero dirty_mesh GPU instanced rendering driven by g_rs.visual_power[] */
    for (uint16_t ui = 0u; ui < g_rs.used_node_count && cnt < max_cnt; ++ui) {
        uint16_t id = g_rs.used_nodes[ui];
        if (!g_rs.used[id]) continue;
        uint8_t k = g_rs.kind[id];
        if (k == VF_RS_KIND_BLOCK || k == VF_RS_KIND_TORCH || k == VF_RS_KIND_OBSERVER ||
            k == VF_RS_KIND_DAYLIGHT || k == VF_RS_KIND_TARGET || k == VF_RS_KIND_DRUM) {
            continue;
        }
        uint8_t pwr = g_rs.visual_power[id];
        int32_t rwx = g_rs.wx[id], rwy = g_rs.wy[id], rwz = g_rs.wz[id];
        uint16_t wbid = VF_CELL_ID(get_block_world(rwx, rwy, rwz));
        uint16_t btex = is_rs_block(wbid) ? VF_RS_RT_SPECS[wbid - g_rs_rt_start].tex_off : 1305u;
        float cx = (float)rwx + 0.5f;
        float cy = (float)rwy;
        float cz = (float)rwz + 0.5f;
        uint16_t rbid = g_rs.body_id[id];
        uint32_t bid_bits = ((uint32_t)(rbid & 63u) << 24u);
        if (k == VF_RS_KIND_WIRE) {
            uint32_t wsegs = bid_bits | (pwr > 0u ? (0x10000u | ((uint32_t)(g_rs.wire_dist[id] & 15u) << 8u)) : 0u) | 1u;
            int conn_z = (vf_rs_find(&g_rs, rbid, rwx, rwy, rwz - 1) != VF_RS_NONE ||
                          vf_rs_find(&g_rs, rbid, rwx, rwy, rwz + 1) != VF_RS_NONE);
            int conn_x = (vf_rs_find(&g_rs, rbid, rwx - 1, rwy, rwz) != VF_RS_NONE ||
                          vf_rs_find(&g_rs, rbid, rwx + 1, rwy, rwz) != VF_RS_NONE);
            if (!conn_x && !conn_z) {
                vf_dyn_instance_t *d = &out[cnt++];
                memset(d, 0, sizeof(*d));
                d->segs = wsegs;
                d->pos[0] = cx; d->pos[1] = cy + 0.008f; d->pos[2] = cz;
                d->size[0] = 0.96f; d->size[1] = 0.012f; d->size[2] = 0.96f;
                d->tex_layer = pwr > 0u ? 1322u : 1321u;
            } else {
                if (conn_z) {
                    vf_dyn_instance_t *d = &out[cnt++];
                    memset(d, 0, sizeof(*d));
                    d->segs = wsegs;
                    d->pos[0] = cx; d->pos[1] = cy + 0.008f; d->pos[2] = cz;
                    d->size[0] = 0.98f; d->size[1] = 0.012f; d->size[2] = 0.98f;
                    d->tex_layer = pwr > 0u ? 1324u : 1323u;
                }
                if (conn_x && cnt < max_cnt) {
                    vf_dyn_instance_t *d = &out[cnt++];
                    memset(d, 0, sizeof(*d));
                    d->segs = wsegs;
                    d->pos[0] = cx; d->pos[1] = cy + 0.011f; d->pos[2] = cz;
                    d->size[0] = 0.98f; d->size[1] = 0.012f; d->size[2] = 0.98f;
                    d->rot_y = 1.5707963f;
                    d->tex_layer = pwr > 0u ? 1324u : 1323u;
                }
            }
            continue;
        }
        vf_dyn_instance_t *d = &out[cnt++];
        memset(d, 0, sizeof(*d));
        d->segs = bid_bits | 1u;
        if (k == VF_RS_KIND_REPEATER) {
            d->pos[0] = cx; d->pos[1] = cy + 0.07f; d->pos[2] = cz;
            d->size[0] = 0.98f; d->size[1] = 0.14f; d->size[2] = 0.98f;
            d->tex_layer = pwr > 0u ? 1301u : 1330u;
        } else if (k == VF_RS_KIND_COMPARATOR) {
            d->pos[0] = cx; d->pos[1] = cy + 0.07f; d->pos[2] = cz;
            d->size[0] = 0.98f; d->size[1] = 0.14f; d->size[2] = 0.98f;
            d->tex_layer = pwr > 0u ? 1303u : 1331u;
        } else if (k == VF_RS_KIND_LEVER) {
            d->pos[0] = cx; d->pos[1] = cy + 0.24f; d->pos[2] = cz;
            d->size[0] = 0.20f; d->size[1] = 0.48f; d->size[2] = 0.20f;
            d->rot_y   = pwr > 0u ? 0.65f : -0.65f;
            d->tex_layer = 1304u;
        } else if (k == VF_RS_KIND_BUTTON) {
            d->pos[0] = cx; d->pos[1] = cy + (pwr > 0u ? 0.03f : 0.06f); d->pos[2] = cz;
            d->size[0] = 0.38f; d->size[1] = pwr > 0u ? 0.06f : 0.12f; d->size[2] = 0.26f;
            d->tex_layer = btex;
        } else if (k == VF_RS_KIND_PLATE) {
            d->pos[0] = cx; d->pos[1] = cy + (pwr > 0u ? 0.015f : 0.035f); d->pos[2] = cz;
            d->size[0] = 0.88f; d->size[1] = pwr > 0u ? 0.03f : 0.07f; d->size[2] = 0.88f;
            d->tex_layer = btex;

        } else if (k == VF_RS_KIND_BUS) {
            uint16_t btl = pwr > 0u ? VF_RS8B_TEX_BUS_ON : VF_RS8B_TEX_BUS_OFF;
            /* Grounded armored conduit core (y=0.01..0.31, flush on floor — never floats!) */
            d->pos[0] = cx; d->pos[1] = cy + 0.16f; d->pos[2] = cz;
            d->size[0] = 0.30f; d->size[1] = 0.30f; d->size[2] = 0.30f;
            d->tex_layer = btl;
            uint8_t cm = g_rs.conn_mask[id];
            for (int dir = 0; dir < 6 && cnt < max_cnt; ++dir) {
                if ((cm & (1u << dir)) == 0u) continue;
                uint16_t nb = vf_rs_find(&g_rs, rbid, rwx + VF_RS_DX[dir], rwy + VF_RS_DY[dir], rwz + VF_RS_DZ[dir]);
                if (nb == VF_RS_NONE) continue;
                if (g_rs.kind[nb] == VF_RS_KIND_BUS && ((g_rs.conn_mask[nb] & (1u << VF_RS_OPP[dir])) == 0u)) continue;
                vf_dyn_instance_t *arm = &out[cnt++];
                memset(arm, 0, sizeof(*arm));
                arm->segs = bid_bits | 1u;
                if (dir == 4) { /* UP riser: seamless 0.16..1.00 */
                    arm->pos[0] = cx; arm->pos[1] = cy + 0.58f; arm->pos[2] = cz;
                    arm->size[0] = 0.22f; arm->size[1] = 0.84f; arm->size[2] = 0.22f;
                } else if (dir == 5) { /* DOWN riser: seamless 0.00..0.16 */
                    arm->pos[0] = cx; arm->pos[1] = cy + 0.08f; arm->pos[2] = cz;
                    arm->size[0] = 0.22f; arm->size[1] = 0.16f; arm->size[2] = 0.22f;
                } else {
                    arm->pos[0] = cx + (float)VF_RS_DX[dir] * 0.32f;
                    arm->pos[1] = cy + 0.16f;
                    arm->pos[2] = cz + (float)VF_RS_DZ[dir] * 0.32f;
                    arm->size[0] = VF_RS_DX[dir] ? 0.38f : 0.22f;
                    arm->size[1] = 0.22f;
                    arm->size[2] = VF_RS_DZ[dir] ? 0.38f : 0.22f;
                }
                arm->tex_layer = btl;
            }
        } else if (k == VF_RS_KIND_MUX || k == VF_RS_KIND_REG || k == VF_RS_KIND_ALU) {
            static const float F_YAW[4] = { 0.0f, 3.1415926f, -1.5707963f, 1.5707963f };
            d->pos[0] = cx; d->pos[1] = cy + 0.08f; d->pos[2] = cz;
            d->size[0] = 0.96f; d->size[1] = 0.16f; d->size[2] = 0.96f;
            d->rot_y   = F_YAW[g_rs.facing[id] & 3u];
            if (k == VF_RS_KIND_MUX)      d->tex_layer = VF_RS8B_TEX_MUX;
            else if (k == VF_RS_KIND_REG) d->tex_layer = VF_RS8B_TEX_REG;
            else                          d->tex_layer = (uint16_t)(VF_RS8B_TEX_ALU_BASE + (g_rs.param[id] & 7u));
        } else if (k == VF_RS_KIND_TRIPWIRE) {
            d->pos[0] = cx; d->pos[1] = cy + 0.22f; d->pos[2] = cz;
            d->size[0] = 0.24f; d->size[1] = 0.24f; d->size[2] = 0.24f;
            d->tex_layer = 1318u;
        }
    }
    return cnt;
}


static float smoothstepf(float e0, float e1, float x) {
    float t = (x - e0) / (e1 - e0);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

static void lerpf3(float out[3], const float a[3], const float b[3], float t) {
    out[0] = a[0] + (b[0] - a[0]) * t;
    out[1] = a[1] + (b[1] - a[1]) * t;
    out[2] = a[2] + (b[2] - a[2]) * t;
}

static void norm3(float v[3]) {
    float l = sqrtf(v[0]*v[0] + v[1]*v[1] + v[2]*v[2]);
    if (l > 1e-6f) { v[0] /= l; v[1] /= l; v[2] /= l; }
}

void compute_celestials(float sun_dir[3], float moon_dir[3],
                               float sky_col[3], float sun_col[3], float moon_col[3],
                               float ambient[3], float *out_sun_alpha, float *out_moon_alpha)
{
    const float PI = 3.14159265358979323846f;
    /* C^inf Mobius circle map: u=0 sunrise, u=1/3 noon(20m), u=2/3 sunset(40m), u=1 sunrise(60m) */
    float phase = PI * (g_time_u - (1.0f / 3.0f));
    float theta = 0.5f * PI + 2.0f * atan2f(sinf(phase), 1.73205081f * cosf(phase));
    sun_dir[0] = cosf(theta);
    sun_dir[1] = sinf(theta);
    sun_dir[2] = 0.18f;
    norm3(sun_dir);

    /* Decoupled Moon orbit: 3780s period, ~24 deg inclination */
    float phi = (float)(2.0 * (double)PI * (g_moon_sec / 3780.0));
    moon_dir[0] = cosf(phi) * 0.92f - 0.18f * sinf(phi);
    moon_dir[1] = sinf(phi) * 0.91f;
    moon_dir[2] = 0.41f * sinf(phi) + 0.35f * cosf(phi);
    norm3(moon_dir);

    float sy = sun_dir[1];
    const float NIGHT_SKY[3]  = { 0.008f, 0.012f, 0.028f };
    const float BLUE_SKY[3]   = { 0.045f, 0.105f, 0.250f };
    const float GOLD_SKY[3]   = { 0.550f, 0.330f, 0.210f };
    const float DAY_SKY[3]    = { 0.380f, 0.620f, 0.940f };

    /* Balanced Linear HDR: natural day, genuinely dark night, torches outshine sun up close */
    const float BLUE_SUN[3]   = { 0.160f, 0.280f, 0.550f };
    const float GOLD_SUN[3]   = { 2.150f, 0.950f, 0.350f };
    const float DAY_SUN[3]    = { 1.450f, 1.380f, 1.240f };

    const float NIGHT_AMB[3]  = { 0.005f, 0.008f, 0.018f };
    const float BLUE_AMB[3]   = { 0.030f, 0.055f, 0.120f };
    const float GOLD_AMB[3]   = { 0.140f, 0.100f, 0.080f };
    const float DAY_AMB[3]    = { 0.120f, 0.170f, 0.250f };

    if (sy < -0.18f) {
        memcpy(sky_col, NIGHT_SKY, 12);
        memset(sun_col, 0, 12);
        memcpy(ambient, NIGHT_AMB, 12);
    } else if (sy < 0.02f) {
        float t = smoothstepf(-0.18f, 0.02f, sy);
        lerpf3(sky_col, NIGHT_SKY, BLUE_SKY, t);
        lerpf3(sun_col, (const float[3]){0,0,0}, BLUE_SUN, t);
        lerpf3(ambient, NIGHT_AMB, BLUE_AMB, t);
    } else if (sy < 0.16f) {
        float t = smoothstepf(0.02f, 0.16f, sy);
        lerpf3(sky_col, BLUE_SKY, GOLD_SKY, t);
        lerpf3(sun_col, BLUE_SUN, GOLD_SUN, t);
        lerpf3(ambient, BLUE_AMB, GOLD_AMB, t);
    } else if (sy < 0.32f) {
        float t = smoothstepf(0.16f, 0.32f, sy);
        lerpf3(sky_col, GOLD_SKY, DAY_SKY, t);
        lerpf3(sun_col, GOLD_SUN, DAY_SUN, t);
        lerpf3(ambient, GOLD_AMB, DAY_AMB, t);
    } else {
        memcpy(sky_col, DAY_SKY, 12);
        memcpy(sun_col, DAY_SUN, 12);
        memcpy(ambient, DAY_AMB, 12);
    }

    *out_sun_alpha = smoothstepf(-0.12f, 0.05f, sy);

    float my = moon_dir[1];
    float moon_vis = smoothstepf(-0.08f, 0.10f, my);
    float night_boost = 1.0f - 0.55f * smoothstepf(0.0f, 0.35f, sy);
    float m_strength = moon_vis * night_boost;
    moon_col[0] = 0.045f * m_strength;
    moon_col[1] = 0.065f * m_strength;
    moon_col[2] = 0.115f * m_strength;
    *out_moon_alpha = moon_vis * (1.0f - 0.65f * smoothstepf(0.05f, 0.40f, sy));

    memcpy(g_sky_clear, sky_col, 12);
}

static int32_t g_occ_last_sx = 0x7FFFFFFF, g_occ_last_sy = 0x7FFFFFFF, g_occ_last_sz = 0x7FFFFFFF;

static void sync_occ_hierarchy_gpu(const float cam[3]) {
    int32_t csx = ((int32_t)floorf(cam[0]) >> 4) - 8;
    int32_t csy = ((int32_t)floorf(cam[1]) >> 4) - 4;
    int32_t csz = ((int32_t)floorf(cam[2]) >> 4) - 8;
    if (!g_occ_dirty && csx == g_occ_last_sx && csy == g_occ_last_sy && csz == g_occ_last_sz) return;

    static uint32_t occ_words[262144];
    static uint32_t macro_words[64];
    memset(occ_words, 0, sizeof(occ_words));
    memset(macro_words, 0, sizeof(macro_words));

    for (int32_t sy = 0; sy < 8; ++sy) {
        int32_t wsy = csy + sy;
        for (int32_t sz = 0; sz < 16; ++sz) {
            int32_t wsz = csz + sz;
            for (int32_t sx = 0; sx < 16; ++sx) {
                int32_t wsx = csx + sx;
                int32_t slot = find_slot(wsx, wsy, wsz);
                int has_solid = 0;
                if (slot >= 0) {
                    const stone_sec_t *sec = &g_secs[slot];
                    for (int i = 0; i < 64; ++i) {
                        if (sec->occ_mask[i] != 0ULL) { has_solid = 1; break; }
                    }
                    if (has_solid) {
                        for (uint32_t y = 0; y < 16u; ++y) {
                            uint32_t wy = (uint32_t)sy * 16u + y;
                            for (uint32_t z = 0; z < 16u; ++z) {
                                uint32_t wz = (uint32_t)sz * 16u + z;
                                uint64_t lrow64 = sec->light_mask ? sec->light_mask[(y << 2u) | (z >> 2u)] : 0ULL;
                                uint64_t row64 = sec->occ_mask[(y << 2u) | (z >> 2u)] & ~lrow64;
                                uint32_t row16 = (uint32_t)((row64 >> ((z & 3u) << 4u)) & 0xFFFFu);
                                if (row16) {
                                    uint32_t wx0 = (uint32_t)sx * 16u;
                                    uint32_t word_idx = ((wy * 256u + wz) * 256u + wx0) >> 5u;
                                    uint32_t shift = (wx0 & 16u);
                                    occ_words[word_idx] |= (row16 << shift);
                                }
                            }
                        }
                    }
                } else if (wsy < 0) {
                    has_solid = 1;
                    for (uint32_t y = 0; y < 16u; ++y) {
                        uint32_t wy = (uint32_t)sy * 16u + y;
                        for (uint32_t z = 0; z < 16u; ++z) {
                            uint32_t wz = (uint32_t)sz * 16u + z;
                            uint32_t wx0 = (uint32_t)sx * 16u;
                            uint32_t word_idx = ((wy * 256u + wz) * 256u + wx0) >> 5u;
                            occ_words[word_idx] |= (0xFFFFu << (wx0 & 16u));
                        }
                    }
                }
                if (has_solid) {
                    uint32_t mbit = (uint32_t)((sy * 16 + sz) * 16 + sx);
                    macro_words[mbit >> 5u] |= (1u << (mbit & 31u));
                }
            }
        }
    }
    int32_t origin[3] = { csx * 16, csy * 16, csz * 16 };
    vf_vk_upload_occ(origin, occ_words, 262144u, macro_words, 64u);
    g_occ_last_sx = csx; g_occ_last_sy = csy; g_occ_last_sz = csz;
    g_occ_dirty = 0;
}

void vf_stone_draw(int fb_w, int fb_h, float yaw_deg, float pitch_deg, int render_dist_chunks) {
    if (!vf_vk_is_active() || g_sec_cnt == 0 || fb_w <= 0 || fb_h <= 0) return;

    float alpha = g_accum * 64.0f;
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;

    float cam[3];
    get_cam_eye_interp(cam, alpha);
    float yr = yaw_deg * 0.0174532925f, pr = pitch_deg * 0.0174532925f;
    float cp = cosf(pr);
    float dx = -sinf(yr) * cp, dy = -sinf(pr), dz = cosf(yr) * cp;

    float proj[16], view[16], vp[16];
    mat4_perspective(proj, 1.3089969f, (float)fb_w / (float)fb_h, 0.1f, 1024.0f);
    mat4_look_dir(view, 0.0f, 0.0f, 0.0f, dx, dy, dz);
    mat4_mul(vp, proj, view);

    static int s_world_diag = 0;
    vf_frustum_planes_t frustum;
    extract_frustum(&frustum, vp);

    vf_vk_body_xform_t body_xforms[VF_BODY_MAX];
    vf_body_build_render_xforms(body_xforms, alpha);
    vf_vk_upload_bodies(body_xforms, VF_BODY_MAX);

    float dist_blk = (float)render_dist_chunks * 16.0f;
    float max_d2 = (dist_blk + 32.0f) * (dist_blk + 32.0f);
    uint32_t cmd_cnt = 0;

    for (uint32_t s = 0; s < g_sec_cnt; ++s) {
        if (!g_secs[s].meshed || g_secs[s].face_count == 0) continue;
        float rel_x, rel_y, rel_z, cx, cy, cz;
        uint16_t bid = g_secs[s].body_id;
        if (bid > 0u && bid < VF_BODY_MAX) {
            float lctr[3] = {
                (float)(g_secs[s].sx * 16) + 8.0f,
                (float)(g_secs[s].sy * 16) + 8.0f,
                (float)(g_secs[s].sz * 16) + 8.0f
            };
            float wctr[3];
            vf_quat_rot_vec3(wctr, body_xforms[bid].quat, lctr);
            cx = body_xforms[bid].pos_scale[0] + wctr[0] - cam[0];
            cy = body_xforms[bid].pos_scale[1] + wctr[1] - cam[1];
            cz = body_xforms[bid].pos_scale[2] + wctr[2] - cam[2];
            rel_x = cx - 8.0f; rel_y = cy - 8.0f; rel_z = cz - 8.0f;
        } else {
            rel_x = (float)(g_secs[s].sx * 16) - cam[0];
            rel_y = (float)(g_secs[s].sy * 16) - cam[1];
            rel_z = (float)(g_secs[s].sz * 16) - cam[2];
            cx = rel_x + 8.0f; cy = rel_y + 8.0f; cz = rel_z + 8.0f;
        }
        if (cx * cx + cy * cy + cz * cz > max_d2) continue;
        if (!vf_frustum_test_section(&frustum, rel_x, rel_y, rel_z)) continue;

        g_cmds[cmd_cnt++] = (vf_draw_indirect_cmd_t){
            .count         = g_secs[s].face_count * 6u,
            .instanceCount = 1u,
            .first         = g_secs[s].face_offset * 6u,
            .baseInstance  = s
        };
    }

    if (!s_world_diag) {
        s_world_diag = 1;
        printf("[VoxelFlow][World] first draw: fb=%dx%d g_sec_cnt=%u cmd_cnt=%u cam=(%.1f,%.1f,%.1f)\n",
                fb_w, fb_h, g_sec_cnt, cmd_cnt, cam[0], cam[1], cam[2]);
        fflush(stdout);
    }
    float sun_dir[3], moon_dir[3], sky_col[3], sun_col[3], moon_col[3], ambient[3];
    float sun_alpha = 0.0f, moon_alpha = 0.0f;
    compute_celestials(sun_dir, moon_dir, sky_col, sun_col, moon_col, ambient, &sun_alpha, &moon_alpha);
    vf_vk_begin_world_frame(fb_w, fb_h, sky_col);

    float sun_tint[3] = {
        (sun_col[0] > 0.01f) ? (sun_col[0] > 1.0f ? 1.0f : sun_col[0]) : 1.0f,
        (sun_col[1] > 0.01f) ? (sun_col[1] > 1.0f ? 1.0f : sun_col[1]) : 0.7f,
        (sun_col[2] > 0.01f) ? (sun_col[2] > 1.0f ? 1.0f : sun_col[2]) : 0.4f
    };
    float moon_tint[3] = { 0.85f, 0.90f, 1.00f };
    vf_vk_draw_sky(vp, sun_dir, sun_tint, sun_alpha, moon_dir, moon_tint, moon_alpha);

    sync_occ_hierarchy_gpu(cam);
    static vf_gpu_light_t lights[VF_MAX_GPU_LIGHTS];
    uint32_t lcnt = 0u;
    if (sun_dir[1] > -0.18f && (sun_col[0] + sun_col[1] + sun_col[2]) > 0.005f) {
        memset(&lights[lcnt], 0, sizeof(vf_gpu_light_t));
        memcpy(lights[lcnt].pos, sun_dir, 12);
        memcpy(lights[lcnt].color, sun_col, 12);
        lights[lcnt].type = VF_LIGHT_SUN;
        lcnt++;
    }
    if (moon_dir[1] > -0.05f && (moon_col[0] + moon_col[1] + moon_col[2]) > 0.005f) {
        memset(&lights[lcnt], 0, sizeof(vf_gpu_light_t));
        memcpy(lights[lcnt].pos, moon_dir, 12);
        memcpy(lights[lcnt].color, moon_col, 12);
        lights[lcnt].type = VF_LIGHT_SUN;
        lcnt++;
    }
    /* Gather static placed torches (radius 15 blocks) */
    for (uint32_t sec_i = 0; sec_i < g_sec_cnt && lcnt < VF_MAX_GPU_LIGHTS; ++sec_i) {
        if (!g_secs[sec_i].support_mask) continue;
        int32_t bx0 = g_secs[sec_i].sx * 16, by0 = g_secs[sec_i].sy * 16, bz0 = g_secs[sec_i].sz * 16;
        for (int w = 0; w < 64 && lcnt < VF_MAX_GPU_LIGHTS; ++w) {
            uint64_t mask = g_secs[sec_i].support_mask[w];
            while (mask && lcnt < VF_MAX_GPU_LIGHTS) {
                int bit = __builtin_ctzll(mask);
                mask &= mask - 1ULL;
                int y = w >> 2, z = ((w & 3) << 2) | (bit >> 4), x = bit & 15;
                float lx = (float)(bx0 + x) + 0.5f, ly = (float)(by0 + y) + 0.65f, lz = (float)(bz0 + z) + 0.5f;
                float dx_c = lx - cam[0], dy_c = ly - cam[1], dz_c = lz - cam[2];
                if (dx_c*dx_c + dy_c*dy_c + dz_c*dz_c > (dist_blk + 16.0f)*(dist_blk + 16.0f)) continue;
                lights[lcnt++] = (vf_gpu_light_t){
                    .pos = { lx, ly, lz }, .radius = 16.0f,
                    .color = { 7.50f, 3.60f, 1.10f }, .type = VF_LIGHT_POINT,
                    .dir = {0,0,0}, .cos_outer = 0.0f
                };
            }
        }
    }
    /* 6/20 LIGHT: Gather colored, flickering lights with 4x4x4 sub-cell clustering (zero malloc) */
    float ltime = (float)g_world_tick * (1.0f / 60.0f) + alpha * (1.0f / 60.0f);
    for (uint32_t sec_i = 0; sec_i < g_sec_cnt && lcnt < VF_MAX_GPU_LIGHTS; ++sec_i) {
        if (!g_secs[sec_i].light_mask) continue;
        const stone_sec_t *lsec = &g_secs[sec_i];
        int32_t bx0 = lsec->sx * 16, by0 = lsec->sy * 16, bz0 = lsec->sz * 16;
        float scx = (float)bx0 + 8.0f - cam[0], scy = (float)by0 + 8.0f - cam[1], scz = (float)bz0 + 8.0f - cam[2];
        float max_sd = dist_blk + 32.0f;
        if (scx * scx + scy * scy + scz * scz > max_sd * max_sd) continue;
        typedef struct { float sx, sy, sz, cr, cg, cb, max_r; uint16_t cnt; } vf_lcell_t;
        vf_lcell_t cells[64];
        uint64_t used_cells = 0ULL;
        for (int w = 0; w < 64; ++w) {
            uint64_t mask = lsec->light_mask[w];
            while (mask) {
                int bit = __builtin_ctzll(mask);
                mask &= mask - 1ULL;
                uint32_t ly_i = (uint32_t)(w >> 2), lz_i = (uint32_t)(((w & 3) << 2) | (bit >> 4)), lx_i = (uint32_t)(bit & 15);
                float lx = (float)(bx0 + (int32_t)lx_i) + 0.5f;
                float ly = (float)(by0 + (int32_t)ly_i) + 0.5f;
                float lz = (float)(bz0 + (int32_t)lz_i) + 0.5f;
                float dx_c = lx - cam[0], dy_c = ly - cam[1], dz_c = lz - cam[2];
                if (dx_c*dx_c + dy_c*dy_c + dz_c*dz_c > (dist_blk + 16.0f)*(dist_blk + 16.0f)) continue;

                uint16_t cell = sec_read_blk(lsec, (ly_i << 8u) | (lz_i << 4u) | lx_i);
                uint16_t bid  = VF_CELL_ID(cell);
                uint8_t  meta = VF_CELL_META(cell);
                const vf_block_def_t *ldef = (bid < g_block_def_count) ? &g_block_defs[bid] : &g_block_defs[VF_ST_TORCH];
                float lr = (ldef->light_radius > 0u) ? (float)ldef->light_radius : 16.0f;
                float cr = (float)(ldef->light_rgb[0] ? ldef->light_rgb[0] : 255u) / 255.0f;
                float cg = (float)(ldef->light_rgb[1] ? ldef->light_rgb[1] : 195u) / 255.0f;
                float cb = (float)(ldef->light_rgb[2] ? ldef->light_rgb[2] : 105u) / 255.0f;
                float intensity = 7.6f;

                const vf_light_rt_spec_t *lsp = get_light_spec(bid);
                if (lsp) {
                    if (lsp->shape_kind == VF_SHAPE_TORCH) {
                        ly = (float)(by0 + (int32_t)ly_i) + ((meta > 0u) ? 0.84f : 0.68f);
                        if (meta == 1u) lz -= 0.34f;
                        else if (meta == 2u) lz += 0.34f;
                        else if (meta == 3u) lx -= 0.34f;
                        else if (meta == 4u) lx += 0.34f;
                    } else if (lsp->shape_kind == VF_SHAPE_LANTERN) {
                        ly = (float)(by0 + (int32_t)ly_i) + ((meta & 1u) ? 0.32f : 0.28f);
                    } else if (lsp->shape_kind == VF_SHAPE_CANDLE) {
                        uint32_t ccnt = (meta & 3u) + 1u;
                        ly = (float)(by0 + (int32_t)ly_i) + 0.44f;
                        lr = 5.5f + (float)ccnt * 2.4f;
                        intensity = 3.2f + (float)ccnt * 1.35f;
                    } else if (lsp->shape_kind == VF_SHAPE_CAMPFIRE) {
                        ly = (float)(by0 + (int32_t)ly_i) + 0.56f;
                        intensity = 8.4f;
                    }
                    if (lsp->flicker) {
                        float ph = (float)(((uint32_t)(bx0 + (int32_t)lx_i) * 73u ^ (uint32_t)(bz0 + (int32_t)lz_i) * 31u) & 255u) * 0.1f;
                        float flk = 1.0f + 0.065f * sinf(ltime * 7.8f + ph) + 0.035f * cosf(ltime * 14.1f + ph * 1.7f);
                        intensity *= flk;
                    }
                } else if (bid == g_flora_rt_start + 14u) { /* firefly_bush */
                    float ph = (float)((lx_i * 19u + lz_i * 37u) & 63u);
                    intensity = 2.6f + 0.9f * sinf(ltime * 3.2f + ph);
                }
                uint32_t ci = ((ly_i >> 2u) << 4u) | ((lz_i >> 2u) << 2u) | (lx_i >> 2u);
                uint64_t cbit = 1ULL << ci;
                if ((used_cells & cbit) == 0ULL) {
                    cells[ci] = (vf_lcell_t){ lx, ly, lz, cr * intensity, cg * intensity, cb * intensity, lr, 1u };
                    used_cells |= cbit;
                } else {
                    cells[ci].sx += lx; cells[ci].sy += ly; cells[ci].sz += lz;
                    cells[ci].cr += cr * intensity; cells[ci].cg += cg * intensity; cells[ci].cb += cb * intensity;
                    if (lr > cells[ci].max_r) cells[ci].max_r = lr;
                    cells[ci].cnt++;
                }
            }
        }
        while (used_cells && lcnt < VF_MAX_GPU_LIGHTS) {
            int ci = __builtin_ctzll(used_cells);
            used_cells &= used_cells - 1ULL;
            const vf_lcell_t *cl = &cells[ci];
            float inv = 1.0f / (float)cl->cnt;
            float boost = 1.0f + 0.12f * (float)(cl->cnt - 1u);
            if (boost > 1.55f) boost = 1.55f;
            float rad = cl->max_r + ((cl->cnt > 1u) ? 1.5f : 0.0f);
            lights[lcnt++] = (vf_gpu_light_t){
                .pos = { cl->sx * inv, cl->sy * inv, cl->sz * inv }, .radius = rad,
                .color = { cl->cr * inv * boost, cl->cg * inv * boost, cl->cb * inv * boost }, .type = VF_LIGHT_POINT,
                .dir = {0,0,0}, .cos_outer = 0.0f
            };
        }
    }
    /* Dynamic Held Light: holding any glowing block in the active hotbar slot illuminates around player */
    if (lcnt < VF_MAX_GPU_LIGHTS && g_selected >= 0 && g_selected < 9) {
        uint16_t hid = g_inv[g_selected].item_id;
        if (g_inv[g_selected].count > 0 && hid > 0u && hid < g_block_def_count &&
            (g_block_defs[hid].flags & VF_BLK_F_EMITS_LIGHT)) {
            const vf_block_def_t *hdef = &g_block_defs[hid];
            float cr = (float)(hdef->light_rgb[0] ? hdef->light_rgb[0] : 255u) / 255.0f;
            float cg = (float)(hdef->light_rgb[1] ? hdef->light_rgb[1] : 200u) / 255.0f;
            float cb = (float)(hdef->light_rgb[2] ? hdef->light_rgb[2] : 115u) / 255.0f;
            float hrad = (hdef->light_radius > 0u) ? (float)hdef->light_radius : 14.0f;
            float hflk = 1.0f + 0.03f * sinf(ltime * 6.5f);
            lights[lcnt++] = (vf_gpu_light_t){
                .pos = { cam[0], cam[1] - 0.30f, cam[2] }, .radius = hrad,
                .color = { cr * 6.2f * hflk, cg * 6.2f * hflk, cb * 6.2f * hflk }, .type = VF_LIGHT_POINT,
                .dir = {0,0,0}, .cos_outer = 0.0f
            };
        }
    }
    /* Clustered Lava PointLights: O(1) cached centroid per section (zero 4096-voxel scan!) */
    for (uint32_t sec_i = 0; sec_i < g_sec_cnt && lcnt < VF_MAX_GPU_LIGHTS; ++sec_i) {
        uint32_t l_cnt = g_secs[sec_i].lava_count;
        if (l_cnt == 0u) continue;
        float inv = 1.0f / (float)l_cnt;
        float lx = (float)(g_secs[sec_i].sx * 16) + (float)g_secs[sec_i].lava_sum_x * inv + 0.5f;
        float ly = (float)(g_secs[sec_i].sy * 16) + (float)g_secs[sec_i].lava_sum_y * inv + 0.75f;
        float lz = (float)(g_secs[sec_i].sz * 16) + (float)g_secs[sec_i].lava_sum_z * inv + 0.5f;
        float dx_c = lx - cam[0], dy_c = ly - cam[1], dz_c = lz - cam[2];
        if (dx_c*dx_c + dy_c*dy_c + dz_c*dz_c <= (dist_blk + 16.0f)*(dist_blk + 16.0f)) {
            lights[lcnt++] = (vf_gpu_light_t){
                .pos = { lx, ly, lz }, .radius = 18.0f,
                .color = { 6.20f, 2.20f, 0.35f }, .type = VF_LIGHT_POINT,
                .dir = {0,0,0}, .cos_outer = 0.0f
            };
        }
    }
    /* 7/20 Fix: Gather ALL dropped glowing items, capped to nearest (1u << g_dyn_light_shift) bodies (zero malloc!) */
    {
        uint32_t cap = 1u << (uint32_t)((g_dyn_light_shift < 2) ? 2 : ((g_dyn_light_shift > 7) ? 7 : g_dyn_light_shift));
        uint32_t best_id[128];
        float    best_d2[128];
        uint32_t best_n = 0u;
        for (uint32_t id = 1u; id < g_phys.body_count; ++id) {
            const vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
            uint32_t ln = id & 7u;
            if (!(t->flags[ln] & VF_PHYS_FLAG_ACTIVE)) continue;
            uint16_t iid = t->item_id[ln];
            int glows = (iid > 0u && iid < g_block_def_count && (g_block_defs[iid].flags & VF_BLK_F_EMITS_LIGHT))
                     || (t->tex_layer[ln] == g_tex[VF_ST_TORCH]);
            if (!glows) continue;
            float dx_c = t->px[ln] - cam[0], dy_c = t->py[ln] - cam[1], dz_c = t->pz[ln] - cam[2];
            float d2 = dx_c * dx_c + dy_c * dy_c + dz_c * dz_c;
            if (d2 > (dist_blk + 12.0f) * (dist_blk + 12.0f)) continue;
            if (best_n < cap) {
                best_id[best_n] = id;
                best_d2[best_n] = d2;
                best_n++;
            } else {
                uint32_t wi = 0u;
                float wd = best_d2[0];
                for (uint32_t k = 1u; k < cap; ++k) {
                    if (best_d2[k] > wd) { wd = best_d2[k]; wi = k; }
                }
                if (d2 < wd) { best_id[wi] = id; best_d2[wi] = d2; }
            }
        }
        for (uint32_t k = 0u; k < best_n && lcnt < VF_MAX_GPU_LIGHTS; ++k) {
            uint32_t id = best_id[k];
            const vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
            uint32_t ln = id & 7u;
            uint16_t iid = t->item_id[ln];
            const vf_block_def_t *d = (iid > 0u && iid < g_block_def_count) ? &g_block_defs[iid] : &g_block_defs[VF_ST_TORCH];
            float cr = (float)(d->light_rgb[0] ? d->light_rgb[0] : 255u) / 255.0f;
            float cg = (float)(d->light_rgb[1] ? d->light_rgb[1] : 195u) / 255.0f;
            float cb = (float)(d->light_rgb[2] ? d->light_rgb[2] : 105u) / 255.0f;
            float rad = ((d->light_radius > 0u) ? (float)d->light_radius : 14.0f) * 0.78f;
            lights[lcnt++] = (vf_gpu_light_t){
                .pos = { t->px[ln], t->py[ln] + 0.30f, t->pz[ln] }, .radius = rad,
                .color = { cr * 6.0f, cg * 6.0f, cb * 6.0f }, .type = VF_LIGHT_POINT,
                .dir = {0,0,0}, .cos_outer = 0.0f
            };
        }
    }
    vf_vk_set_lights(lights, lcnt, ambient);

    float fog[3] = { sky_col[0], sky_col[1], sky_col[2] };
    if (cmd_cnt > 0) {
        vf_vk_draw_solid(g_cmds, cmd_cnt, vp, cam, fog, dist_blk);
    }

    uint32_t flora_cnt = build_flora_instances(g_flora_insts, 65536u, cam);
    if (flora_cnt > 0u) {
        float wind_time[4] = { 0.85f, 0.52f, (float)g_world_tick * (1.0f / 60.0f) + alpha * (1.0f / 60.0f), 1.0f };
        float benders[64];
        memset(benders, 0, sizeof(benders));
        /* Slot 0: Player feet (interpolated) */
        benders[0] = g_phys.tiles[0].prev_px[0] + (g_phys.tiles[0].px[0] - g_phys.tiles[0].prev_px[0]) * alpha;
        benders[1] = g_phys.tiles[0].prev_py[0] + (g_phys.tiles[0].py[0] - g_phys.tiles[0].prev_py[0]) * alpha;
        benders[2] = g_phys.tiles[0].prev_pz[0] + (g_phys.tiles[0].pz[0] - g_phys.tiles[0].prev_pz[0]) * alpha;
        benders[3] = 0.85f;
        /* Slots 1..15: Nearest active dynamic bodies within 24 blocks */
        uint32_t bcnt = 1u;
        for (uint32_t id = 1u; id < g_phys.body_count && bcnt < 16u; ++id) {
            const vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
            uint32_t ln = id & 7u;
            if (!(t->flags[ln] & VF_PHYS_FLAG_ACTIVE)) continue;
            float bx = t->px[ln], by = t->py[ln], bz = t->pz[ln];
            float d2 = (bx - cam[0])*(bx - cam[0]) + (by - cam[1])*(by - cam[1]) + (bz - cam[2])*(bz - cam[2]);
            if (d2 > 24.0f * 24.0f) continue;
            benders[bcnt * 4u + 0u] = bx;
            benders[bcnt * 4u + 1u] = by;
            benders[bcnt * 4u + 2u] = bz;
            benders[bcnt * 4u + 3u] = (t->kind[ln] == VF_BODY_ITEM) ? 0.35f : 0.70f;
            bcnt++;
        }
        vf_vk_draw_flora(g_flora_insts, flora_cnt, wind_time, benders, vp, cam, fog, dist_blk);
    }

    static vf_dyn_instance_t dyn_instances[4096];
    uint32_t dyn_cnt = build_dynamic_instances(dyn_instances, 4096u, alpha);
    if (dyn_cnt > 0) {
        vf_vk_draw_dynamic(dyn_instances, dyn_cnt, vp, cam, fog, dist_blk);
    }
    if (g_hit_valid) {
        {
            float obox[8 * 8];
            uint32_t ocnt = 0u;
            uint16_t hcell = get_block_world(g_hit_x, g_hit_y, g_hit_z);
            uint16_t hbid  = VF_CELL_ID(hcell);
            if (is_rs_block(hbid) && !VF_RS_RT_SPECS[hbid - g_rs_rt_start].is_cube &&
                VF_RS_RT_SPECS[hbid - g_rs_rt_start].rs_kind != VF_RS_KIND_TORCH) {
                uint8_t rk = VF_RS_RT_SPECS[hbid - g_rs_rt_start].rs_kind;
                vf_subbox_t rb = { 0, 0, 0, 16, 16, 16 };
                if (rk == VF_RS_KIND_WIRE)            rb = (vf_subbox_t){ 0, 0, 0, 16, 2, 16 };
                else if (rk == VF_RS_KIND_PLATE)      rb = (vf_subbox_t){ 1, 0, 1, 15, 2, 15 };
                else if (rk == VF_RS_KIND_BUTTON)     rb = (vf_subbox_t){ 5, 0, 5, 11, 3, 11 };
                else if (rk == VF_RS_KIND_REPEATER || rk == VF_RS_KIND_COMPARATOR ||
                         rk == VF_RS_KIND_MUX || rk == VF_RS_KIND_REG || rk == VF_RS_KIND_ALU)
                                                      rb = (vf_subbox_t){ 0, 0, 0, 16, 3, 16 };
                else if (rk == VF_RS_KIND_LEVER)      rb = (vf_subbox_t){ 5, 0, 5, 11, 10, 11 };
                else if (rk == VF_RS_KIND_TRIPWIRE)   rb = (vf_subbox_t){ 5, 1, 5, 11, 8, 11 };
                else if (rk == VF_RS_KIND_BUS) {
                    int hu = (vf_rs_find(&g_rs, 0u, g_hit_x, g_hit_y + 1, g_hit_z) != VF_RS_NONE);
                    rb = hu ? (vf_subbox_t){ 2, 0, 2, 14, 16, 14 } : (vf_subbox_t){ 2, 0, 2, 14, 5, 14 };
                }
                obox[0] = (float)g_hit_x + (float)rb.x0 * 0.0625f;
                obox[1] = (float)g_hit_y + (float)rb.y0 * 0.0625f;
                obox[2] = (float)g_hit_z + (float)rb.z0 * 0.0625f; obox[3] = 0.0f;
                obox[4] = (float)(rb.x1 - rb.x0) * 0.0625f;
                obox[5] = (float)(rb.y1 - rb.y0) * 0.0625f;
                obox[6] = (float)(rb.z1 - rb.z0) * 0.0625f; obox[7] = 0.0f;
                ocnt = 1u;
            } else if (world_has_shape_bit(g_hit_x, g_hit_y, g_hit_z) && hbid < g_block_def_count) {
                uint8_t sk = g_block_defs[hbid].orient_mode;
                uint8_t mt = VF_CELL_META(hcell);
                uint8_t cn = get_shape_conn4(g_hit_x, g_hit_y, g_hit_z, sk);
                uint8_t cr = (sk == VF_SHAPE_STAIRS) ? get_stair_corner(g_hit_x, g_hit_y, g_hit_z, mt) : 0u;
                vf_subbox_t sb[5];
                uint32_t nb = vf_shape_get_boxes(sk, mt, cn, cr, 0, sb);
                for (uint32_t k = 0u; k < nb && ocnt < 8u; ++k) {
                    float *dst = obox + (size_t)ocnt * 8u;
                    dst[0] = (float)g_hit_x + (float)sb[k].x0 * 0.0625f;
                    dst[1] = (float)g_hit_y + (float)sb[k].y0 * 0.0625f;
                    dst[2] = (float)g_hit_z + (float)sb[k].z0 * 0.0625f; dst[3] = 0.0f;
                    dst[4] = (float)(sb[k].x1 - sb[k].x0) * 0.0625f;
                    dst[5] = (float)(sb[k].y1 - sb[k].y0) * 0.0625f;
                    dst[6] = (float)(sb[k].z1 - sb[k].z0) * 0.0625f; dst[7] = 0.0f;
                    ocnt++;
                }
            }
            if (ocnt == 0u) {
                obox[0] = (float)g_hit_x; obox[1] = (float)g_hit_y; obox[2] = (float)g_hit_z; obox[3] = 0.0f;
                obox[4] = 1.0f; obox[5] = 1.0f; obox[6] = 1.0f; obox[7] = 0.0f;
                ocnt = 1u;
            }
            vf_vk_draw_outline_boxes(vp, cam, obox, ocnt);
        }
    }
    { static int s_d = 0; if (!s_d) { s_d = 1; printf("[VoxelFlow][World] stone_draw finished!\n"); fflush(stdout); } }
}


