#include "vf_physics_internal.h"

/* Layer-3 owned physics world, falling-block baking & fluid buoyancy */
vf_phys_world_t g_phys;

void on_body_bake(uint32_t body_id, uint8_t kind, uint16_t tex_layer,
                         float px, float py, float pz, float rot_y) {
    (void)kind; (void)rot_y;
    int32_t wx = (int32_t)floorf(px);
    int32_t wy = (int32_t)floorf(py + 0.1f);
    int32_t wz = (int32_t)floorf(pz);
    uint16_t blk = g_phys.tiles[body_id >> 3u].item_id[body_id & 7u];
    if (blk == VF_ST_AIR || blk >= g_block_def_count) {
        blk = VF_ST_STONE;
        if (tex_layer == g_tex[VF_ST_DIRT])   blk = VF_ST_DIRT;
        if (tex_layer == g_tex[VF_ST_COBBLE]) blk = VF_ST_COBBLE;
        if (tex_layer == g_tex[VF_ST_SAND])   blk = VF_ST_SAND;
    }
    if (world_has_support_bit(wx, wy, wz)) {
        uint16_t drop_id = g_block_defs[blk].drop_item_id;
        if (drop_id == VF_ST_AIR || drop_id >= g_block_def_count) drop_id = blk;
        uint16_t dtex = g_block_defs[drop_id].tex_faces[0];
        uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, dtex,
                                        (float)wx + 0.5f, (float)wy + 0.25f, (float)wz + 0.5f,
                                        0.0f, 2.2f, 0.0f,
                                        0.20f, 0.40f, 5.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
        if (bid != UINT32_MAX) {
            g_phys.tiles[bid >> 3u].item_id[bid & 7u]    = drop_id;
            g_phys.tiles[bid >> 3u].item_count[bid & 7u] = 1u;
            g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.20f;
        }
    } else if (get_block_world(wx, wy, wz) == VF_ST_AIR) {
        set_block_world(wx, wy, wz, blk);
    }
}




void step_fluid_physics(int jump_up, int is_fly) {
    for (uint32_t id = 0u; id < g_phys.body_count; ++id) {
        vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
        uint32_t ln = id & 7u;
        if (!(t->flags[ln] & VF_PHYS_FLAG_ACTIVE)) continue;
        if (id == 0u && is_fly) continue;

        int32_t bx = (int32_t)floorf(t->px[ln]);
        int32_t by = (int32_t)floorf(t->py[ln] + 0.25f);
        int32_t bz = (int32_t)floorf(t->pz[ln]);
        uint8_t fl = get_fluid_world(bx, by, bz);
        uint32_t fty = VF_FLUID_TYPE(fl);

        if (fty == VF_FLUID_WATER) {
            /* Compute branchless-style horizontal flow gradient from 4 neighbors */
            int32_t clvl = (int32_t)(VF_FLUID_FALL(fl) ? 0u : VF_FLUID_LVL(fl));
            static const int8_t FD[4][2] = { {1,0}, {-1,0}, {0,1}, {0,-1} };
            float fx = 0.0f, fz = 0.0f;
            for (int d = 0; d < 4; ++d) {
                uint8_t nf = get_fluid_world(bx + FD[d][0], by, bz + FD[d][1]);
                if (VF_FLUID_TYPE(nf) == VF_FLUID_WATER) {
                    int32_t nlvl = (int32_t)(VF_FLUID_FALL(nf) ? 0u : VF_FLUID_LVL(nf));
                    float diff = (float)(nlvl - clvl);
                    fx += (float)FD[d][0] * diff;
                    fz += (float)FD[d][1] * diff;
                }
            }
            float flen = sqrtf(fx * fx + fz * fz);
            if (flen > 0.01f) {
                float push = (id == 0u) ? 0.22f : 0.34f;
                t->vx[ln] += (fx / flen) * push;
                t->vz[ln] += (fz / flen) * push;
            }
            t->vx[ln] *= 0.88f;
            t->vz[ln] *= 0.88f;
            if (id == 0u) {
                if (jump_up) t->vy[ln] = 4.2f;
                else         t->vy[ln] = (t->vy[ln] < -2.2f) ? -2.2f : (t->vy[ln] * 0.86f + 0.14f);
            } else {
                /* Dropped items gently bob & float along water streams into hoppers! */
                t->vy[ln] = t->vy[ln] * 0.80f + 0.32f;
                if (t->vy[ln] > 1.8f) t->vy[ln] = 1.8f;
            }
        } else if (fty == VF_FLUID_LAVA) {
            t->vx[ln] *= 0.62f;
            t->vz[ln] *= 0.62f;
            t->vy[ln] = (id == 0u && jump_up) ? 2.4f : (t->vy[ln] * 0.72f);
            if (t->vy[ln] < -1.4f) t->vy[ln] = -1.4f;
        } else if (g_powder_snow_id > 0u && VF_CELL_ID(get_block_world(bx, by, bz)) == g_powder_snow_id) {
            t->vx[ln] *= 0.65f;
            t->vz[ln] *= 0.65f;
            if (id == 0u && jump_up) t->vy[ln] = 2.6f;
            else if (t->vy[ln] < -1.5f) t->vy[ln] = -1.5f;
        }
    }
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
