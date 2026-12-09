#include "vf_world_internal.h"

dmg_slot_t    g_dmg_hp[SP_DMG_CAP];
int32_t       g_destroy_tex[10] = { -1,-1,-1,-1,-1,-1,-1,-1,-1,-1 };

float         g_accum = 0.0f;
int           g_prev_jump_tick = 0;
uint32_t      g_space_tap_ticks = 0;
uint64_t      g_world_tick = 0;
float         g_time_u = 0.0f;
float         g_time_scale = 1.0f;
double        g_moon_sec = 0.0;
float         g_sky_clear[3] = { 0.48f, 0.70f, 0.96f };
float         g_blur_amount = 0.0f;
int           g_selected = 0;
int           g_creative_mode = 0;
float         g_mine_prog_ui = 0.0f;
vf_inv_slot_t g_inv[36];
vf_inv_slot_t g_inv_cursor;
int           g_hit_valid = 0;
int32_t       g_hit_x = 0, g_hit_y = 0, g_hit_z = 0;
int32_t       g_hit_nx = 0, g_hit_ny = 0, g_hit_nz = 0;
float         g_hit_fx = 0.0f, g_hit_fy = 0.0f, g_hit_fz = 0.0f;
float         g_cam_step_offset = 0.0f;
int           g_player_sneaking = 0;
float         g_last_yaw = 0.0f, g_last_pitch = 0.0f;

void vf_stone_set_destroy_stages(const int32_t stages10[10]) {
    if (!stages10) return;
    for (int i = 0; i < 10; ++i) g_destroy_tex[i] = stages10[i];
}


void get_cam_eye_interp(float out[3], float alpha) {
    const vf_phys_tile8_t *t = &g_phys.tiles[0];
    float px = t->prev_px[0] + (t->px[0] - t->prev_px[0]) * alpha;
    float py = t->prev_py[0] + (t->py[0] - t->prev_py[0]) * alpha;
    float pz = t->prev_pz[0] + (t->pz[0] - t->prev_pz[0]) * alpha;
    float def = t->deform[0];
    float eye_y = py + (g_player_sneaking ? 1.40f : 1.62f) * (1.0f + def) + g_cam_step_offset;

    /* Camera hitbox clamp (0.22m margin from solid walls/ceiling) */
    int32_t bx = (int32_t)floorf(px), by = (int32_t)floorf(eye_y), bz = (int32_t)floorf(pz);
    if (is_world_solid_1bit(bx, by, bz)) {
        eye_y = py + 1.40f;
    }
    out[0] = px; out[1] = eye_y; out[2] = pz;
}

void get_cam_eye(float out[3]) {
    get_cam_eye_interp(out, 1.0f);
}

static void update_raycast(float yaw_deg, float pitch_deg) {
    float cam[3];
    get_cam_eye(cam);
    float yr = yaw_deg * 0.0174532925f, pr = pitch_deg * 0.0174532925f;
    float cp = cosf(pr);
    float dx = -sinf(yr) * cp, dy = -sinf(pr), dz = cosf(yr) * cp;

    g_hit_valid = 0;
    int holding_empty_bucket = (g_selected >= 0 && g_selected < 9 && g_inv[g_selected].count > 0 &&
                                g_bucket_empty_id > 0u && g_inv[g_selected].item_id == g_bucket_empty_id);
    int32_t prev_x = INT32_MIN, prev_y = INT32_MIN, prev_z = INT32_MIN;
    const float MAX_DIST = 8.0f;
    for (int step = 0; step <= 320; ++step) {
        float t = (float)step * 0.025f;
        int32_t bx = (int32_t)floorf(cam[0] + dx * t);
        int32_t by = (int32_t)floorf(cam[1] + dy * t);
        int32_t bz = (int32_t)floorf(cam[2] + dz * t);
        if (bx == prev_x && by == prev_y && bz == prev_z) continue;

        if (holding_empty_bucket && step > 0) {
            uint8_t fl = get_fluid_world(bx, by, bz);
            int is_src = (fl != 0u && VF_FLUID_LVL(fl) == 0u && VF_FLUID_FALL(fl) == 0u);
            int is_ps  = (g_powder_snow_id > 0u && VF_CELL_ID(get_block_world(bx, by, bz)) == g_powder_snow_id);
            if (is_src || is_ps) {
                g_hit_valid = 1;
                g_hit_x = bx; g_hit_y = by; g_hit_z = bz;
                g_hit_nx = prev_x - bx; g_hit_ny = prev_y - by; g_hit_nz = prev_z - bz;
                g_hit_fx = 0.5f; g_hit_fy = 0.5f; g_hit_fz = 0.5f;
                return;
            }
        }

        {
            uint16_t rcell = get_block_world(bx, by, bz);
            uint16_t rbid  = VF_CELL_ID(rcell);
            int hit_door_top = 0;
            if (rbid == VF_ST_AIR && by > 0) {
                uint16_t bbelow = VF_CELL_ID(get_block_world(bx, by - 1, bz));
                if (is_rs_block(bbelow) && VF_RS_RT_SPECS[bbelow - g_rs_rt_start].rs_kind == VF_RS_KIND_DOOR) {
                    rbid = bbelow;
                    hit_door_top = 1;
                }
            }
            if (step > 0 && is_rs_block(rbid) && !VF_RS_RT_SPECS[rbid - g_rs_rt_start].is_cube &&
                VF_RS_RT_SPECS[rbid - g_rs_rt_start].rs_kind != VF_RS_KIND_TORCH) {
                uint8_t rk = VF_RS_RT_SPECS[rbid - g_rs_rt_start].rs_kind;
                vf_subbox_t rbox = { 0, 0, 0, 16, 16, 16 };
                if (rk == VF_RS_KIND_WIRE)            rbox = (vf_subbox_t){ 0, 0, 0, 16, 2, 16 };
                else if (rk == VF_RS_KIND_PLATE)      rbox = (vf_subbox_t){ 1, 0, 1, 15, 2, 15 };
                else if (rk == VF_RS_KIND_BUTTON)     rbox = (vf_subbox_t){ 5, 0, 5, 11, 3, 11 };
                else if (rk == VF_RS_KIND_REPEATER || rk == VF_RS_KIND_COMPARATOR)
                                                      rbox = (vf_subbox_t){ 0, 0, 0, 16, 3, 16 };
                else if (rk == VF_RS_KIND_TORCH)      rbox = (vf_subbox_t){ 6, 0, 6, 10, 10, 10 };
                else if (rk == VF_RS_KIND_LEVER)      rbox = (vf_subbox_t){ 5, 0, 5, 11, 10, 11 };
                else if (rk == VF_RS_KIND_TRIPWIRE)   rbox = (vf_subbox_t){ 5, 1, 5, 11, 8, 11 };
                else if (rk == VF_RS_KIND_BUS) {
                    int has_up = (vf_rs_find(&g_rs, 0u, bx, by + 1, bz) != VF_RS_NONE);
                    rbox = has_up ? (vf_subbox_t){ 2, 0, 2, 14, 16, 14 }
                                  : (vf_subbox_t){ 2, 0, 2, 14, 5, 14 };
                }
                else if (rk == VF_RS_KIND_MUX || rk == VF_RS_KIND_REG || rk == VF_RS_KIND_ALU)
                                                      rbox = (vf_subbox_t){ 0, 0, 0, 16, 3, 16 };
                else if (rk == VF_RS_KIND_DOOR)       rbox = (vf_subbox_t){ 0, 0, 0, 16, 16, 16 };
                float ht = 0.0f;
                int32_t hnx = prev_x - bx, hny = prev_y - by, hnz = prev_z - bz;
                float hfx = 0.5f, hfy = 0.5f, hfz = 0.5f;
                if (vf_ray_hit_subboxes(cam[0], cam[1], cam[2], dx, dy, dz, bx, by, bz,
                                        &rbox, 1u, MAX_DIST, &ht, &hnx, &hny, &hnz, &hfx, &hfy, &hfz)) {
                    g_hit_valid = 1;
                    g_hit_x = bx; g_hit_y = hit_door_top ? (by - 1) : by; g_hit_z = bz;
                    g_hit_nx = hnx; g_hit_ny = hny; g_hit_nz = hnz;
                    g_hit_fx = hfx; g_hit_fy = hfy; g_hit_fz = hfz;
                    return;
                }
            }
        }
        if (world_has_shape_bit(bx, by, bz)) {
            uint16_t cell = get_block_world(bx, by, bz);
            uint16_t bid  = VF_CELL_ID(cell);
            if (bid < g_block_def_count) {
                uint8_t sk   = g_block_defs[bid].orient_mode;
                uint8_t meta = VF_CELL_META(cell);
                uint8_t conn = get_shape_conn4(bx, by, bz, sk);
                uint8_t corn = (sk == VF_SHAPE_STAIRS) ? get_stair_corner(bx, by, bz, meta) : 0u;
                vf_subbox_t boxes[5];
                uint32_t nb = vf_shape_get_boxes(sk, meta, conn, corn, 0, boxes);
                float ht = 0.0f;
                int32_t hnx = 0, hny = 0, hnz = 0;
                float hfx = 0.5f, hfy = 0.5f, hfz = 0.5f;
                if (vf_ray_hit_subboxes(cam[0], cam[1], cam[2], dx, dy, dz, bx, by, bz,
                                        boxes, nb, MAX_DIST, &ht, &hnx, &hny, &hnz, &hfx, &hfy, &hfz)) {
                    g_hit_valid = 1;
                    g_hit_x = bx; g_hit_y = by; g_hit_z = bz;
                    g_hit_nx = hnx; g_hit_ny = hny; g_hit_nz = hnz;
                    g_hit_fx = hfx; g_hit_fy = hfy; g_hit_fz = hfz;
                    return;
                }
            }
        } else if (step > 0 && (is_world_solid_1bit(bx, by, bz) || world_has_support_bit(bx, by, bz) || world_has_flora_bit(bx, by, bz) || (g_powder_snow_id > 0u && VF_CELL_ID(get_block_world(bx, by, bz)) == g_powder_snow_id))) {
            vf_subbox_t full = { 0, 0, 0, 16, 16, 16 };
            float ht = 0.0f;
            int32_t hnx = prev_x - bx, hny = prev_y - by, hnz = prev_z - bz;
            float hfx = 0.5f, hfy = 0.5f, hfz = 0.5f;
            (void)vf_ray_hit_subboxes(cam[0], cam[1], cam[2], dx, dy, dz, bx, by, bz,
                                      &full, 1u, MAX_DIST, &ht, &hnx, &hny, &hnz, &hfx, &hfy, &hfz);
            g_hit_valid = 1;
            g_hit_x = bx; g_hit_y = by; g_hit_z = bz;
            g_hit_nx = hnx; g_hit_ny = hny; g_hit_nz = hnz;
            g_hit_fx = hfx; g_hit_fy = hfy; g_hit_fz = hfz;
            return;
        }
        prev_x = bx; prev_y = by; prev_z = bz;
    }
}



void vf_stone_step(float frame_dt, float fwd, float strafe, int jump_up, int down, int fast,
                   int toggle_fly, float yaw_deg, float pitch_deg, int render_dist_chunks)
{
    if (!g_inited) return;
    if (frame_dt > 0.05f) frame_dt = 0.05f;



    if (toggle_fly) {
        g_phys.tiles[0].flags[0] ^= VF_BODY_FLAG_FLY;
        g_phys.tiles[0].vy[0] = 0.0f;
    }

    const float TICK_DT = 1.0f / 64.0f; /* Exact IEEE-754 2^-6 = 0.015625f */
    g_accum += frame_dt;

    float yr = yaw_deg * 0.0174532925f;
    float fx = -sinf(yr), fz = cosf(yr);
    float rx = -cosf(yr), rz = -sinf(yr);
    float mx = fx * fwd + rx * strafe;
    float mz = fz * fwd + rz * strafe;
    float mlen = sqrtf(mx * mx + mz * mz);
    if (mlen > 1.0f) { mx /= mlen; mz /= mlen; }

    while (g_accum >= TICK_DT) {
        g_world_tick++;
        float sim_dt = TICK_DT * g_time_scale;
        g_time_u += sim_dt / 3600.0f;
        g_time_u -= floorf(g_time_u);
        g_moon_sec += (double)sim_dt;
        if (g_moon_sec >= 3780.0) g_moon_sec -= 3780.0 * floor(g_moon_sec / 3780.0);

        if (g_space_tap_ticks > 0u) g_space_tap_ticks--;
        if (jump_up && !g_prev_jump_tick) {
            if (g_space_tap_ticks > 0u) {
                g_phys.tiles[0].flags[0] ^= VF_BODY_FLAG_FLY;
                g_phys.tiles[0].vy[0] = 0.0f;
                g_space_tap_ticks = 0u;
            } else {
                g_space_tap_ticks = 21u; /* 7 MC ticks * 3 = 21 ticks at 60 TPS (0.35s) */
            }
        }
        g_prev_jump_tick = jump_up;
        uint32_t fl = g_phys.tiles[0].flags[0];
        int is_fly = (fl & VF_BODY_FLAG_FLY) != 0;
        int sneaking = (!is_fly && down);
        g_player_sneaking = sneaking;
        int was_grounded = ((fl & VF_PHYS_FLAG_ONGROUND) != 0);
        float pre_px = g_phys.tiles[0].px[0], pre_py = g_phys.tiles[0].py[0], pre_pz = g_phys.tiles[0].pz[0];
        float spd = is_fly ? (fast ? 52.0f : 20.0f) : (sneaking ? 2.6f : (fast ? 12.0f : 7.0f));

        g_phys.tiles[0].vx[0] = mx * spd;
        g_phys.tiles[0].vz[0] = mz * spd;
        if (is_fly) {
            g_phys.tiles[0].vy[0] = ((float)jump_up - (float)down) * spd;
        } else if (jump_up && was_grounded) {
            g_phys.tiles[0].vy[0] = 8.4f;
            g_phys.tiles[0].flags[0] &= ~VF_PHYS_FLAG_ONGROUND;
        }

        vf_phys_integrate_auto(&g_phys, TICK_DT);
        vf_phys_collide_world_ex(&g_phys, TICK_DT, is_world_solid_1bit,
                                 get_world_friction, on_world_impact, on_body_bake);
        step_fluid_physics(jump_up, is_fly);
        rs_step_world();

        /* Shift-sneak edge clamp checked against real sub-boxes (not occ_mask!) */
        if (sneaking && was_grounded && !jump_up) {
            float cur_px = g_phys.tiles[0].px[0], cur_py = g_phys.tiles[0].py[0], cur_pz = g_phys.tiles[0].pz[0];
            float phw = g_phys.tiles[0].half_w[0];
            if (!world_box_collides_shape(cur_px, pre_py - 0.35f, pre_pz, phw, 0.36f, NULL, NULL)) {
                g_phys.tiles[0].px[0] = pre_px;
                g_phys.tiles[0].vx[0] = 0.0f;
            }
            if (!world_box_collides_shape(g_phys.tiles[0].px[0], pre_py - 0.35f, cur_pz, phw, 0.36f, NULL, NULL)) {
                g_phys.tiles[0].pz[0] = pre_pz;
                g_phys.tiles[0].vz[0] = 0.0f;
            }
            if (cur_py < pre_py - 0.01f &&
                world_box_collides_shape(g_phys.tiles[0].px[0], pre_py - 0.08f, g_phys.tiles[0].pz[0], phw, 0.10f, NULL, NULL)) {
                g_phys.tiles[0].py[0] = pre_py;
                g_phys.tiles[0].vy[0] = 0.0f;
                g_phys.tiles[0].flags[0] |= VF_PHYS_FLAG_ONGROUND;
            }
        }

        /* Smooth camera step-up offset decay (instant physics lift, silky camera) */
        if (g_phys.player_step_delta != 0.0f) {
            g_cam_step_offset -= g_phys.player_step_delta;
            g_phys.player_step_delta = 0.0f;
        }
        g_cam_step_offset *= 0.72f;
        if (fabsf(g_cam_step_offset) < 0.002f) g_cam_step_offset = 0.0f;
        step_gravity_queue();
        step_containers();
        step_chest_anims(TICK_DT);
        if ((g_world_tick & 15u) == 0u) step_fluids(VF_FLUID_WATER);
        if ((g_world_tick & 63u) == 0u) step_fluids(VF_FLUID_LAVA);
        step_flora_simulation();
        if ((g_world_tick % 3u) == 0u) {
            vf_fp_step(&g_footprints,
                       g_phys.tiles[0].px[0], g_phys.tiles[0].py[0], g_phys.tiles[0].pz[0],
                       g_phys.tiles[0].vx[0], g_phys.tiles[0].vz[0]);
            vf_vk_upload_footprints(g_footprints.rgba16f);
        }
        vf_phys_collide_bodies_ex(&g_phys, is_world_solid_1bit, get_item_stack_shift);
        /* Item pickup magnet + shrink (Minecraft-style, deletes even if inv full) */
        float plx = g_phys.tiles[0].px[0];
        float ply = g_phys.tiles[0].py[0] + 0.90f;
        float plz = g_phys.tiles[0].pz[0];
        for (uint32_t id = 1u; id < g_phys.body_count; ++id) {
            vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
            uint32_t ln = id & 7u;
            if (!(t->flags[ln] & VF_PHYS_FLAG_ACTIVE) || t->kind[ln] != VF_BODY_ITEM) continue;
            /* Push-model Hopper suction: item checks block at (ix, iy, iz) & (ix, iy-1, iz) */
            if (!(t->flags[ln] & VF_BODY_FLAG_PICKUP)) {
                int32_t ix = (int32_t)floorf(t->px[ln]);
                int32_t iy = (int32_t)floorf(t->py[ln]);
                int32_t iz = (int32_t)floorf(t->pz[ln]);
                uint16_t iid = t->item_id[ln];
                if (iid > 0u && iid < g_block_def_count) {
                    int is_sh = is_aux_flagged_item(iid);
                    uint8_t cnt = is_sh ? 1u : (t->item_count[ln] ? t->item_count[ln] : 1u);
                    uint8_t flg = is_sh ? t->item_count[ln] : 0u;
                    uint8_t left = cnt;
                    if (cont_try_hopper_pickup_item(ix, iy, iz, iid, cnt, flg, &left) ||
                        cont_try_hopper_pickup_item(ix, iy - 1, iz, iid, cnt, flg, &left)) {
                        if (left == 0u) {
                            t->flags[ln] &= ~VF_PHYS_FLAG_ACTIVE;
                            continue;
                        } else if (!is_sh) {
                            t->item_count[ln] = left;
                        }
                    }
                }
            }
            if (t->rest_timer[ln] > 0.0f) {
                t->rest_timer[ln] -= TICK_DT;
                continue;
            }
            float dx = plx - t->px[ln], dy = ply - t->py[ln], dz = plz - t->pz[ln];
            float d2 = dx * dx + dy * dy + dz * dz;
            if (!(t->flags[ln] & VF_BODY_FLAG_PICKUP)) {
                if (d2 < 2.2f * 2.2f) {
                    t->flags[ln] |= VF_BODY_FLAG_PICKUP | VF_BODY_FLAG_FLY;
                }
            }
            if (t->flags[ln] & VF_BODY_FLAG_PICKUP) {
                float k = 18.0f * TICK_DT;
                if (k > 1.0f) k = 1.0f;
                t->px[ln] += dx * k;
                t->py[ln] += dy * k;
                t->pz[ln] += dz * k;
                t->half_w[ln] *= 0.86f;
                t->half_h[ln] *= 0.86f;
                if (d2 < 0.45f * 0.45f) {
                    uint16_t item_id = t->item_id[ln];
                    if (item_id == VF_ST_AIR || item_id >= g_block_def_count) {
                        item_id = VF_ST_STONE;
                        if (t->tex_layer[ln] == g_tex[VF_ST_DIRT])        item_id = VF_ST_DIRT;
                        else if (t->tex_layer[ln] == g_tex[VF_ST_COBBLE]) item_id = VF_ST_COBBLE;
                        else if (t->tex_layer[ln] == g_tex[VF_ST_SAND])   item_id = VF_ST_SAND;
                        else if (t->tex_layer[ln] == g_tex[VF_ST_TORCH])  item_id = VF_ST_TORCH;
                    }
                    if (is_aux_flagged_item(item_id)) {
                        for (int k = 0; k < 36; ++k) {
                            if (g_inv[k].count == 0u) {
                                g_inv[k].item_id = item_id;
                                g_inv[k].count   = 1u;
                                g_inv[k].flags   = t->item_count[ln]; /* restore shulker bag_id */
                                break;
                            }
                        }
                    } else {
                        uint8_t pcnt = t->item_count[ln] ? t->item_count[ln] : 1u;
                        inv_add_item(item_id, pcnt);
                    }
                    g_dirty_disk = 1;
                    t->flags[ln] &= ~VF_PHYS_FLAG_ACTIVE;
                }
            }
        }
        for (uint32_t i = 0; i < SP_DMG_CAP; ++i) {
            if (g_dmg_hp[i].used) {
                g_dmg_hp[i].cool_timer -= TICK_DT;
                if (g_dmg_hp[i].cool_timer <= 0.0f) g_dmg_hp[i].used = 0;
            }
        }
        g_accum -= TICK_DT;
    }

    g_last_yaw = yaw_deg;
    g_last_pitch = pitch_deg;
    update_raycast(yaw_deg, pitch_deg);

    int32_t pcx = (int32_t)floorf(g_phys.tiles[0].px[0] / 16.0f);
    int32_t pcz = (int32_t)floorf(g_phys.tiles[0].pz[0] / 16.0f);
    if (render_dist_chunks < 4) render_dist_chunks = 4;
    if (render_dist_chunks > 32) render_dist_chunks = 32;

    for (int32_t dz = -render_dist_chunks; dz <= render_dist_chunks; ++dz) {
        for (int32_t dx = -render_dist_chunks; dx <= render_dist_chunks; ++dx) {
            if (dx * dx + dz * dz <= render_dist_chunks * render_dist_chunks) {
                int32_t s = get_or_alloc_slot(pcx + dx, -1, pcz + dz);
                if (s >= 0 && !g_secs[s].meshed) g_secs[s].dirty_mesh = 1;
            }
        }
    }

    (void)solve_section_light_cross;
    uint32_t job_cnt = 0;
    for (uint32_t s = 0; s < g_sec_cnt && job_cnt < VF_MAX_MESH_JOBS_PER_FRAME; ++s) {
        if (g_secs[s].dirty_mesh) {
            g_mesh_jobs[job_cnt].slot_idx   = (int32_t)s;
            g_mesh_jobs[job_cnt].face_count = 0;
            g_mesh_jobs[job_cnt].faces      = NULL;
            job_cnt++;
        }
    }
    if (job_cnt > 0 && g_mesh_arena_ready) {
        vf_arena_reset(&g_mesh_arena);
        if (job_cnt == 1u || !g_dag) {
            mesh_job_kernel(0u, 0u, job_cnt, NULL);
        } else {
            vf_dag_reset_tasks(g_dag);
            vf_dag_task_desc_t tdesc;
            memset(&tdesc, 0, sizeof(tdesc));
            tdesc.name       = "greedy_mesh_sections";
            tdesc.kernel     = mesh_job_kernel;
            tdesc.user_data  = NULL;
            tdesc.item_count = job_cnt;
            tdesc.grain_size = 4u;
            vf_mask256_set(&tdesc.write_mask, 0u);
            if (vf_dag_add_task(g_dag, &tdesc) >= 0 && vf_dag_compile(g_dag) == 0) {
                vf_dag_execute(g_dag);
            } else {
                mesh_job_kernel(0u, 0u, job_cnt, NULL);
            }
        }
        vf_vk_wait_idle();
        upload_meshed_jobs_gl(job_cnt);
    }
}


void vf_stone_get_pos(float out3[3]) {
    if (out3) {
        out3[0] = g_phys.tiles[0].px[0];
        out3[1] = g_phys.tiles[0].py[0];
        out3[2] = g_phys.tiles[0].pz[0];
    }
}
int   vf_stone_get_sec_count(void)  { return (int)g_sec_cnt; }
int   vf_stone_is_gl_ok(void)       { return vf_vk_is_active(); }
int   vf_stone_is_flying(void)      { return (g_phys.tiles[0].flags[0] & VF_BODY_FLAG_FLY) ? 1 : 0; }
void  vf_stone_toggle_creative(void){ g_creative_mode = !g_creative_mode; }
int   vf_stone_is_creative(void)    { return g_creative_mode; }
int   vf_stone_get_dyn_light_shift(void) { return g_dyn_light_shift; }
void  vf_stone_set_dyn_light_shift(int shift) { g_dyn_light_shift = (shift < 2) ? 2 : ((shift > 7) ? 7 : shift); }
float vf_stone_get_mine_progress(void) { return g_mine_prog_ui; }

void vf_stone_drop_all_blocks_burst(void) {
    if (!g_inited) return;
    float cam[3];
    get_cam_eye(cam);
    uint32_t spawned = 0u;
    for (uint32_t bid = 1u; bid < g_block_def_count; ++bid) {
        const vf_block_def_t *def = &g_block_defs[bid];
        if (def->base_block_id != 0u && def->base_block_id != (uint16_t)bid) continue;
        float ang = (float)spawned * 2.39996323f; /* Golden angle 360-deg spiral */
        float spd = 5.0f + (float)((spawned * 37u) & 63u) * (10.0f / 63.0f);
        float vy  = 3.5f + (float)((spawned * 19u) & 31u) * (8.5f / 31.0f);
        float vx  = cosf(ang) * spd;
        float vz  = sinf(ang) * spd;
        uint16_t tex = def->tex_faces[0];
        uint32_t id = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex,
                                       cam[0] + cosf(ang) * 0.45f, cam[1] - 0.15f, cam[2] + sinf(ang) * 0.45f,
                                       vx, vy, vz,
                                       0.20f, 0.40f, 5.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
        if (id == UINT32_MAX) break;
        uint32_t sh = def->max_stack_shift ? (uint32_t)def->max_stack_shift : 6u;
        uint32_t cap = (sh > 6u) ? 64u : (1u << sh);
        g_phys.tiles[id >> 3u].item_id[id & 7u]    = (uint16_t)bid;
        g_phys.tiles[id >> 3u].item_count[id & 7u] = (uint8_t)cap;
        g_phys.tiles[id >> 3u].rest_timer[id & 7u] = 2.0f; /* Let fountain explode before magnet pickup */
        spawned++;
    }
    fprintf(stdout, "[VoxelFlow][CrashTest] Burst spawned %u full stacks (active bodies=%u/%u)\n",
            spawned, g_phys.body_count, (unsigned)VF_PHYS_MAX_BODIES);
    fflush(stdout);
}
int   vf_stone_get_body_count(void) { return (int)g_phys.body_count; }
float vf_stone_get_durability(void) { return g_phys.tiles[0].durability[0]; }

void vf_stone_upload_sky_textures(const uint8_t *sun_rgba32, const uint8_t *moon_rgba32) {
    if (vf_vk_is_active()) {
        vf_vk_upload_sky_textures(sun_rgba32, moon_rgba32);
    }
}

void vf_stone_set_time_u(float u) {
    u -= floorf(u);
    if (u < 0.0f) u += 1.0f;
    g_time_u = u;
}

float vf_stone_get_time_u(void) { return g_time_u; }

void vf_stone_set_time_scale(float scale) {
    if (scale < 0.0f) scale = 0.0f;
    if (scale > 2000.0f) scale = 2000.0f;
    g_time_scale = scale;
}

float vf_stone_get_time_scale(void) { return g_time_scale; }

void vf_stone_get_sky_clear(float out3[3]) {
    if (!out3) return;
    float sun_dir[3], moon_dir[3], sky_col[3], sun_col[3], moon_col[3], ambient[3];
    float sa, ma;
    compute_celestials(sun_dir, moon_dir, sky_col, sun_col, moon_col, ambient, &sa, &ma);
    out3[0] = g_sky_clear[0];
    out3[1] = g_sky_clear[1];
    out3[2] = g_sky_clear[2];
}

void vf_stone_set_blur(float amount) {
    if (amount < 0.0f) amount = 0.0f;
    if (amount > 1.0f) amount = 1.0f;
    g_blur_amount = amount;
}


