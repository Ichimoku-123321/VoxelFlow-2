#include "vf_combat.h"
#include "vf_world_nav.h"
#include "vf_log.h"
#include <math.h>
#include <string.h>

void vf_wheel_init(vf_timing_wheel_t *wheel) {
    for (uint32_t i = 0; i < VF_WHEEL_SLOTS; ++i) wheel->buckets[i] = -1;
    for (uint32_t i = 0; i + 1 < VF_MAX_ACTIVE_TIMERS; ++i) {
        wheel->nodes[i].next_in_bucket = (int32_t)(i + 1u);
    }
    wheel->nodes[VF_MAX_ACTIVE_TIMERS - 1u].next_in_bucket = -1;
    wheel->perm_head    = -1;
    wheel->free_head    = 0;
    wheel->active_count = 0;
}

static int vf_wheel_schedule(vf_combat_world_t *world, uint32_t entity_id,
                             uint8_t channel, uint16_t duration_ticks,
                             uint16_t cure_flags, float delta)
{
    vf_timing_wheel_t *w = &world->wheel;
    if (w->free_head == UINT32_MAX || duration_ticks == 0 || channel >= VF_CH_COUNT) return -1;

    uint32_t node_idx  = w->free_head;
    int32_t  next_free = w->nodes[node_idx].next_in_bucket;
    w->free_head = (next_free >= 0) ? (uint32_t)next_free : UINT32_MAX;

    uint32_t expire_slot = (world->current_tick + duration_ticks) & VF_WHEEL_MASK;
    w->nodes[node_idx].entity_id      = entity_id;
    w->nodes[node_idx].channel        = channel;
    w->nodes[node_idx].cure_flags     = cure_flags;
    w->nodes[node_idx].delta          = delta;
    w->nodes[node_idx].next_in_bucket = w->buckets[expire_slot];
    w->buckets[expire_slot]           = (int32_t)node_idx;
    w->active_count++;
    return 0;
}

void vf_wheel_step(vf_combat_world_t *world) {
    vf_timing_wheel_t *w = &world->wheel;
    uint32_t slot = world->current_tick & VF_WHEEL_MASK;
    int32_t  cur  = w->buckets[slot];
    w->buckets[slot] = -1;

    while (cur >= 0) {
        vf_buff_timer_node_t *n = &w->nodes[cur];
        int32_t next = n->next_in_bucket;

        if (n->entity_id < world->entity_count && n->delta != 0.0f) {
            uint32_t ti = n->entity_id >> VF_TILE_SHIFT;
            uint32_t ln = n->entity_id & VF_TILE_MASK;
            vf_combat_tile_t *t = &world->tiles[ti];
            t->channels[n->channel][ln] -= n->delta;
            if (t->buff_count[ln] > 0) t->buff_count[ln]--;
            n->delta = 0.0f;
        }

        n->next_in_bucket = (w->free_head == UINT32_MAX) ? -1 : (int32_t)w->free_head;
        w->free_head      = (uint32_t)cur;
        w->active_count--;
        cur = next;
    }
}

int vf_apply_channel_effect(vf_combat_world_t *world, uint32_t entity_id,
                            uint8_t channel, float delta,
                            uint16_t duration_ticks, uint16_t cure_flags)
{
    if (entity_id >= world->entity_count || channel >= VF_CH_COUNT) return -1;
    uint32_t ti = entity_id >> VF_TILE_SHIFT, ln = entity_id & VF_TILE_MASK;
    vf_combat_tile_t *t = &world->tiles[ti];
    if (t->buff_count[ln] >= VF_MAX_BUFFS) return 0;

    t->channels[channel][ln]  += delta;
    t->active_cure_mask[ln]   |= cure_flags;
    t->buff_count[ln]++;

    if (duration_ticks > 0) {
        vf_wheel_schedule(world, entity_id, channel, duration_ticks, cure_flags, delta);
    } else if (cure_flags != 0u && world->wheel.free_head != UINT32_MAX) {
        /* Permanent curable buff: link into wheel.perm_head so vf_cure_status can remove it */
        vf_timing_wheel_t *w = &world->wheel;
        uint32_t node_idx = w->free_head;
        int32_t next_free = w->nodes[node_idx].next_in_bucket;
        w->free_head = (next_free >= 0) ? (uint32_t)next_free : UINT32_MAX;
        w->nodes[node_idx].entity_id      = entity_id;
        w->nodes[node_idx].channel        = channel;
        w->nodes[node_idx].cure_flags     = cure_flags;
        w->nodes[node_idx].delta          = delta;
        w->nodes[node_idx].next_in_bucket = w->perm_head;
        w->perm_head                      = (int32_t)node_idx;
        w->active_count++;
    }
    return 1;
}

void vf_cure_status(vf_combat_world_t *world, uint32_t entity_id, uint16_t cure_action_mask) {
    if (entity_id >= world->entity_count) return;
    uint32_t ti = entity_id >> VF_TILE_SHIFT, ln = entity_id & VF_TILE_MASK;
    vf_combat_tile_t *t = &world->tiles[ti];

    if (!(t->active_cure_mask[ln] & cure_action_mask)) return;

    /* 1. Scan expiring timer buckets */
    for (uint32_t s = 0; s < VF_WHEEL_SLOTS; ++s) {
        int32_t cur = world->wheel.buckets[s];
        while (cur >= 0) {
            vf_buff_timer_node_t *n = &world->wheel.nodes[cur];
            if (n->entity_id == entity_id && (n->cure_flags & cure_action_mask) && n->delta != 0.0f) {
                t->channels[n->channel][ln] -= n->delta;
                n->delta = 0.0f;
                if (t->buff_count[ln] > 0) t->buff_count[ln]--;
            }
            cur = n->next_in_bucket;
        }
    }
    /* 2. Scan and unlink permanent curable buffs (duration_ticks == 0) */
    int32_t *pp = &world->wheel.perm_head;
    while (*pp >= 0) {
        int32_t cur = *pp;
        vf_buff_timer_node_t *n = &world->wheel.nodes[cur];
        if (n->entity_id == entity_id && (n->cure_flags & cure_action_mask)) {
            if (n->delta != 0.0f) {
                t->channels[n->channel][ln] -= n->delta;
                n->delta = 0.0f;
                if (t->buff_count[ln] > 0) t->buff_count[ln]--;
            }
            *pp = n->next_in_bucket;
            n->next_in_bucket = (world->wheel.free_head == UINT32_MAX) ? -1 : (int32_t)world->wheel.free_head;
            world->wheel.free_head = (uint32_t)cur;
            if (world->wheel.active_count > 0u) world->wheel.active_count--;
        } else {
            pp = &n->next_in_bucket;
        }
    }
    t->active_cure_mask[ln] &= ~cure_action_mask;
}

void vf_entity_equip_armor(vf_combat_world_t *world, uint32_t entity_id, uint16_t armor_id) {
    if (entity_id >= world->entity_count || armor_id >= VF_MAX_ARMORS) return;
    const vf_armor_spec_t *a = &world->armors[armor_id];
    uint32_t ti = entity_id >> VF_TILE_SHIFT, ln = entity_id & VF_TILE_MASK;
    vf_combat_tile_t *t = &world->tiles[ti];

    for (uint32_t z = 0; z < VF_MAX_ZONES; ++z) {
        if ((a->zone_mask >> z) & 1u) t->armor_durability[z][ln] = a->max_durability;
    }
}

int vf_cast_artifact(vf_combat_world_t *world, uint32_t caster_id,
                     uint32_t target_id, uint16_t artifact_id,
                     float dir_x, float dir_y, float dir_z)
{
    VF_CHECK(caster_id < world->entity_count && artifact_id < VF_MAX_ARTIFACTS, -1,
             "Invalid cast params: caster=%u art=%u", caster_id, artifact_id);

    const vf_artifact_spec_t *art = &world->artifacts[artifact_id];
    uint32_t c_ti = caster_id >> VF_TILE_SHIFT, c_ln = caster_id & VF_TILE_MASK;
    vf_combat_tile_t *ct = &world->tiles[c_ti];

    if (!(ct->flags[c_ln] & VF_FLAG_ALIVE) || (ct->flags[c_ln] & VF_FLAG_STAND)) return -1;
    if (ct->channels[VF_CH_SILENCE_MASK][c_ln] > 0.5f) return 0; /* Silenced! */
    if (ct->mana[c_ln] < art->mana_cost) return 0;

    ct->mana[c_ln]    -= art->mana_cost;
    ct->stamina[c_ln] -= art->stamina_cost;
    if (ct->mana[c_ln] <= 0.0f) {
        ct->mana[c_ln]   = 0.0f;
        ct->flags[c_ln] &= ~VF_FLAG_ALIVE;
        ct->flags[c_ln] |=  VF_FLAG_STAND;
    }

    if (target_id < world->entity_count) {
        uint32_t t_ti = target_id >> VF_TILE_SHIFT, t_ln = target_id & VF_TILE_MASK;
        vf_combat_tile_t *tt = &world->tiles[t_ti];

        if (art->instant_mana_delta != 0.0f) {
            float nm = tt->mana[t_ln] + art->instant_mana_delta;
            if (nm > tt->mana_max[t_ln]) nm = tt->mana_max[t_ln];
            tt->mana[t_ln] = nm;
            if (tt->mana[t_ln] <= 0.0f) {
                tt->mana[t_ln]   = 0.0f;
                tt->flags[t_ln] &= ~VF_FLAG_ALIVE;
                tt->flags[t_ln] |=  VF_FLAG_STAND;
            }
        }

        for (uint8_t ch = 0; ch < VF_CH_COUNT; ++ch) {
            if (art->channel_deltas[ch] != 0.0f) {
                vf_apply_channel_effect(world, target_id, ch, art->channel_deltas[ch],
                                        art->duration_ticks, art->cure_flags);
            }
        }
    }

    if (art->spawn_weapon_id < VF_MAX_WEAPONS) {
        vf_spawn_projectile(world, caster_id, art->spawn_weapon_id,
                            ct->pos_x[c_ln], ct->pos_y[c_ln] + 1.4f, ct->pos_z[c_ln],
                            dir_x, dir_y, dir_z);
    }
    return 1;
}

uint32_t vf_spawn_projectile(vf_combat_world_t *world, uint32_t owner_id, uint16_t weapon_id,
                             float ox, float oy, float oz, float dx, float dy, float dz)
{
    vf_projectile_pool_t *p = &world->projectiles;
    if (p->count >= VF_MAX_PROJECTILES || weapon_id >= VF_MAX_WEAPONS) return UINT32_MAX;

    float len = sqrtf(dx * dx + dy * dy + dz * dz);
    if (len < 1e-6f) { dx = 0; dy = 0; dz = 1; len = 1; }
    float spd = world->weapons[weapon_id].proj_speed;
    if (spd <= 0.0f) spd = 30.0f;

    uint32_t idx = p->count++;
    p->px[idx] = ox; p->py[idx] = oy; p->pz[idx] = oz;
    p->vx[idx] = (dx / len) * spd;
    p->vy[idx] = (dy / len) * spd;
    p->vz[idx] = (dz / len) * spd;
    p->owner_id[idx]  = owner_id;
    p->weapon_id[idx] = weapon_id;
    p->ttl_ticks[idx] = 120;
    return idx;
}

uint32_t vf_step_projectiles(vf_combat_world_t *world,
                             const vf_bit_world_t *bw,
                             const vf_spatial_grid_t *grid,
                             float dt)
{
    vf_projectile_pool_t *p = &world->projectiles;
    uint32_t hits = 0;
    uint32_t candidates[64];

    for (uint32_t i = 0; i < p->count; ) {
        if (p->ttl_ticks[i] == 0) {
            uint32_t last = --p->count;
            p->px[i] = p->px[last]; p->py[i] = p->py[last]; p->pz[i] = p->pz[last];
            p->vx[i] = p->vx[last]; p->vy[i] = p->vy[last]; p->vz[i] = p->vz[last];
            p->owner_id[i]  = p->owner_id[last];
            p->weapon_id[i] = p->weapon_id[last];
            p->ttl_ticks[i] = p->ttl_ticks[last];
            continue;
        }
        p->ttl_ticks[i]--;

        float grav = world->weapons[p->weapon_id[i]].proj_gravity;
        p->vy[i] -= grav * dt;

        float ox = p->px[i], oy = p->py[i], oz = p->pz[i];
        float nx = ox + p->vx[i] * dt, ny = oy + p->vy[i] * dt, nz = oz + p->vz[i] * dt;
        float dx = nx - ox, dy = ny - oy, dz = nz - oz;
        float step_len = sqrtf(dx * dx + dy * dy + dz * dz);

        if (bw && step_len > 1e-5f) {
            vf_ray_hit_t bhit = vf_bitworld_raycast(bw, ox, oy, oz, dx, dy, dz, step_len);
            if (bhit.hit) { p->ttl_ticks[i] = 0; continue; }
        }

        int hit_ent = 0;
        if (grid && step_len > 1e-5f) {
            /* AoSoA-safe spatial hash segment query (works for entity_count > VF_TILE_SIZE) */
            int32_t cx0 = (int32_t)floorf(ox) >> 4, cz0 = (int32_t)floorf(oz) >> 4;
            int32_t cx1 = (int32_t)floorf(nx) >> 4, cz1 = (int32_t)floorf(nz) >> 4;
            int32_t min_cx = (cx0 < cx1) ? cx0 : cx1, max_cx = (cx0 > cx1) ? cx0 : cx1;
            int32_t min_cz = (cz0 < cz1) ? cz0 : cz1, max_cz = (cz0 > cz1) ? cz0 : cz1;
            uint32_t cand_cnt = 0u;
            for (int32_t cz = min_cz; cz <= max_cz && cand_cnt < 64u; ++cz) {
                for (int32_t cx = min_cx; cx <= max_cx && cand_cnt < 64u; ++cx) {
                    uint32_t hh = (((uint32_t)cx * 73856093u) ^ ((uint32_t)cz * 19349663u)) & VF_SPATIAL_MASK;
                    int32_t cur = grid->head[hh];
                    while (cur >= 0 && cand_cnt < 64u) {
                        uint32_t eid = (uint32_t)cur;
                        if (eid < world->entity_count) {
                            const vf_combat_tile_t *et = &world->tiles[eid >> VF_TILE_SHIFT];
                            uint32_t eln = eid & VF_TILE_MASK;
                            int32_t ecx = (int32_t)floorf(et->pos_x[eln]) >> 4;
                            int32_t ecz = (int32_t)floorf(et->pos_z[eln]) >> 4;
                            if (ecx == cx && ecz == cz) candidates[cand_cnt++] = eid;
                        }
                        cur = grid->next[cur];
                    }
                }
            }

            for (uint32_t c = 0; c < cand_cnt; ++c) {
                uint32_t tid = candidates[c];
                if (tid == p->owner_id[i] || tid >= world->entity_count) continue;

                uint32_t o_ti = p->owner_id[i] >> VF_TILE_SHIFT, o_ln = p->owner_id[i] & VF_TILE_MASK;
                uint16_t saved_wpn = world->tiles[o_ti].weapon_id[o_ln];
                world->tiles[o_ti].weapon_id[o_ln] = p->weapon_id[i];

                vf_hit_result_t hr = vf_resolve_hit(world, p->owner_id[i], tid,
                                                    ox, oy, oz, dx / step_len, dy / step_len, dz / step_len,
                                                    world->current_tick);

                world->tiles[o_ti].weapon_id[o_ln] = saved_wpn;
                if (hr.outcome != VF_HIT_MISS) {
                    hits++;
                    hit_ent = 1;
                    p->ttl_ticks[i] = 0;
                    break;
                }
            }
        }

        if (!hit_ent) {
            p->px[i] = nx; p->py[i] = ny; p->pz[i] = nz;
            ++i;
        }
    }
    return hits;
}
