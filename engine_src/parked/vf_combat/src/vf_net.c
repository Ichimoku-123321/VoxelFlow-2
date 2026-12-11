#include "vf_net.h"
#include "vf_log.h"
#include <math.h>

void vf_net_clock_init(vf_net_clock_t *clk, float base_tps, uint32_t max_rewind_ms) {
    clk->base_tps   = (base_tps > 1.0f) ? base_tps : 20.0f;
    clk->time_scale = 1.0f;
    uint32_t ticks  = (uint32_t)((float)max_rewind_ms * clk->base_tps / 1000.0f);
    if (ticks >= VF_HISTORY_TICKS) ticks = VF_HISTORY_TICKS - 1u;
    clk->max_rewind_ticks = ticks;
}

void vf_net_clock_set_timescale(vf_net_clock_t *clk, float scale) {
    if (scale < 0.0f) scale = 0.0f;
    if (scale > 10.0f) scale = 10.0f;
    clk->time_scale = scale;
}

int vf_net_apply_input(vf_combat_world_t *world, const vf_net_input_packet_t *pkt) {
    VF_CHECK(world != NULL && pkt != NULL, -1, "Null pointer in vf_net_apply_input");
    VF_CHECK(pkt->entity_id < world->entity_count, -1,
             "Invalid entity_id %u (count=%u)", pkt->entity_id, world->entity_count);

    uint32_t ti = pkt->entity_id >> VF_TILE_SHIFT;
    uint32_t ln = pkt->entity_id & VF_TILE_MASK;
    vf_combat_tile_t *t = &world->tiles[ti];

    /* Preserve server-authoritative bits (ALIVE, STAND, CLASH, DEMON) */
    uint32_t keep_mask = VF_FLAG_ALIVE | VF_FLAG_STAND | VF_FLAG_CLASH | VF_FLAG_DEMON;
    uint32_t client_mask = VF_FLAG_BLOCKING | VF_FLAG_SPRINTING | VF_FLAG_WALKING |
                           VF_FLAG_CROUCH_C | VF_FLAG_FALL_QTE | VF_FLAG_INSURED_ATK;
    t->flags[ln] = (t->flags[ln] & keep_mask) | ((uint32_t)pkt->flags_low & client_mask);

    t->move_dir[ln]      = (pkt->move_dir <= 8u) ? pkt->move_dir : 0u;
    t->attack_sector[ln] = vf_move_to_attack_sector(t->move_dir[ln]);
    t->block_sector[ln]  = pkt->block_sector & 7u;

    /* Unpack compressed unit quaternion xyz -> reconstruct positive w */
    float qx = (float)pkt->q_xyz[0] / 32767.0f;
    float qy = (float)pkt->q_xyz[1] / 32767.0f;
    float qz = (float)pkt->q_xyz[2] / 32767.0f;
    float sq = 1.0f - (qx * qx + qy * qy + qz * qz);
    float qw = (sq > 0.0f) ? sqrtf(sq) : 0.0f;

    t->quat_x[ln] = qx;
    t->quat_y[ln] = qy;
    t->quat_z[ln] = qz;
    t->quat_w[ln] = qw;
    return 0;
}

void vf_net_tick(vf_combat_world_t *world, const vf_net_clock_t *clk) {
    float dt = (1.0f / clk->base_tps) * clk->time_scale;
    if (dt > 0.0f) {
        vf_step_resources(world, dt);
    }
}

uint32_t vf_net_safe_rewind_tick(const vf_combat_world_t *world,
                                 const vf_net_clock_t *clk,
                                 uint32_t client_tick)
{
    if (client_tick >= world->current_tick) return world->current_tick;
    uint32_t diff = world->current_tick - client_tick;
    if (diff > clk->max_rewind_ticks) {
        return world->current_tick - clk->max_rewind_ticks;
    }
    return client_tick;
}
