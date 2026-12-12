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
            if (g_hit_body_id > 0u && g_hit_body_id < VF_BODY_MAX) {
                const vf_vk_body_xform_t *xf = &body_xforms[g_hit_body_id];
                vf_subbox_t sb[5];
                uint32_t nb = vf_body_get_block_boxes(g_hit_body_id, g_hit_x, g_hit_y, g_hit_z, sb, 0);
                if (nb == 0u) { sb[0] = (vf_subbox_t){ 0, 0, 0, 16, 16, 16 }; nb = 1u; }
                for (uint32_t bi = 0u; bi < nb && ocnt < 8u; ++bi) {
                    float bx0 = (float)g_hit_x + (float)sb[bi].x0 * 0.0625f, bx1 = (float)g_hit_x + (float)sb[bi].x1 * 0.0625f;
                    float by0 = (float)g_hit_y + (float)sb[bi].y0 * 0.0625f, by1 = (float)g_hit_y + (float)sb[bi].y1 * 0.0625f;
                    float bz0 = (float)g_hit_z + (float)sb[bi].z0 * 0.0625f, bz1 = (float)g_hit_z + (float)sb[bi].z1 * 0.0625f;
                    float mn[3] = { 1e30f, 1e30f, 1e30f }, mx[3] = { -1e30f, -1e30f, -1e30f };
                    for (int ci = 0; ci < 8; ++ci) {
                        float lc[3] = { (ci & 1) ? bx1 : bx0, ((ci >> 1) & 1) ? by1 : by0, ((ci >> 2) & 1) ? bz1 : bz0 };
                        float wc[3];
                        vf_quat_rot_vec3(wc, xf->quat, lc);
                        wc[0] += xf->pos_scale[0]; wc[1] += xf->pos_scale[1]; wc[2] += xf->pos_scale[2];
                        for (int k = 0; k < 3; ++k) { if (wc[k] < mn[k]) { mn[k] = wc[k]; } if (wc[k] > mx[k]) { mx[k] = wc[k]; } }
                    }
                    float *dst = obox + (size_t)ocnt * 8u;
                    dst[0] = mn[0]; dst[1] = mn[1]; dst[2] = mn[2]; dst[3] = 0.0f;
                    dst[4] = mx[0] - mn[0]; dst[5] = mx[1] - mn[1]; dst[6] = mx[2] - mn[2]; dst[7] = 0.0f;
                    ocnt++;
                }
                vf_vk_draw_outline_boxes(vp, cam, obox, ocnt);
            } else {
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
    }
    { static int s_d = 0; if (!s_d) { s_d = 1; printf("[VoxelFlow][World] stone_draw finished!\n"); fflush(stdout); } }
}


