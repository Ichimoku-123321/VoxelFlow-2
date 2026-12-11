#include "vf_ai.h"
#include <math.h>
#include <string.h>

void vf_squad_init(vf_squad_t *sq, uint32_t target_id, float nest_x, float nest_y, float nest_z) {
    memset(sq, 0, sizeof(*sq));
    sq->commander_slot = 0xFFu;
    sq->target_id      = target_id;
    sq->coordination   = 1.0f;
    sq->nest_x         = nest_x;
    sq->nest_y         = nest_y;
    sq->nest_z         = nest_z;
}

int vf_squad_add_member(vf_squad_t *sq, uint32_t entity_id) {
    if (sq->member_count >= VF_SQUAD_MAX_MEMBERS) return -1;
    sq->member_ids[sq->member_count++] = entity_id;
    return 0;
}

static inline float vf_unit_power(const vf_combat_world_t *w, uint32_t id) {
    if (id >= w->entity_count) return -1.0f;
    uint32_t ti = id >> VF_TILE_SHIFT, ln = id & VF_TILE_MASK;
    const vf_combat_tile_t *t = &w->tiles[ti];
    if (!(t->flags[ln] & VF_FLAG_ALIVE) || (t->flags[ln] & VF_FLAG_STAND)) return -1.0f;
    float wpn_pwr = fabsf(w->weapons[t->weapon_id[ln]].damage) * 3.0f;
    return t->stamina[ln] + t->mana[ln] * 1.5f + wpn_pwr;
}

void vf_squad_step(vf_combat_world_t *w,
                   vf_squad_t *sq,
                   float out_role_flank[VF_SQUAD_MAX_MEMBERS],
                   float out_wp_x[VF_SQUAD_MAX_MEMBERS],
                   float out_wp_z[VF_SQUAD_MAX_MEMBERS])
{
    uint32_t n = sq->member_count;
    if (n == 0 || n > VF_SQUAD_MAX_MEMBERS) return;

    float    powers[VF_SQUAD_MAX_MEMBERS];
    uint8_t  alive_cnt = 0;
    uint8_t  stand_cnt = 0;
    uint8_t  first_stand_slot = 0xFFu;
    uint8_t  best_slot = 0xFFu;
    float    best_pwr  = -1.0f;

    for (uint32_t i = 0; i < n; ++i) {
        uint32_t id = sq->member_ids[i];
        powers[i] = vf_unit_power(w, id);
        if (powers[i] >= 0.0f) {
            alive_cnt++;
            if (powers[i] > best_pwr) {
                best_pwr  = powers[i];
                best_slot = (uint8_t)i;
            }
        } else if (id < w->entity_count) {
            uint32_t ti = id >> VF_TILE_SHIFT, ln = id & VF_TILE_MASK;
            if (w->tiles[ti].flags[ln] & VF_FLAG_STAND) {
                stand_cnt++;
                if (first_stand_slot == 0xFFu) first_stand_slot = (uint8_t)i;
            }
        }
        sq->roles[i]      = VF_ROLE_NONE;
        out_role_flank[i] = 0.0f;
        out_wp_x[i]       = 0.0f;
        out_wp_z[i]       = 0.0f;
    }

    if (alive_cnt == 0) {
        sq->commander_slot = 0xFFu;
        sq->coordination   = 0.0f;
        return;
    }

    /* Check if current commander died or became a Stand */
    if (sq->commander_slot == 0xFFu) {
        sq->commander_slot = best_slot;
    } else if (sq->commander_slot < n && powers[sq->commander_slot] < 0.0f) {
        /* Commander fell! Pass leadership to 2nd strongest and trigger disorganization */
        sq->commander_slot = best_slot;
        sq->leader_transfers++;
        sq->disorg_ticks   = 20u;
        sq->coordination  *= 0.65f;
        if (sq->coordination < 0.25f) sq->coordination = 0.25f;
    }

    /* Target geometry (default to origin if target invalid) */
    float tx = 0.0f, tz = 0.0f, tfwd_x = 0.0f, tfwd_z = 1.0f;
    if (sq->target_id < w->entity_count) {
        uint32_t t_ti = sq->target_id >> VF_TILE_SHIFT, t_ln = sq->target_id & VF_TILE_MASK;
        const vf_combat_tile_t *tt = &w->tiles[t_ti];
        tx = tt->pos_x[t_ln];
        tz = tt->pos_z[t_ln];
        float fy = 0.0f;
        vf_quat_rotate_vec3(tt->quat_x[t_ln], tt->quat_y[t_ln], tt->quat_z[t_ln], tt->quat_w[t_ln],
                            0.0f, 0.0f, 1.0f, 0, &tfwd_x, &fy, &tfwd_z);
        float len = sqrtf(tfwd_x * tfwd_x + tfwd_z * tfwd_z);
        if (len > 1e-4f) { tfwd_x /= len; tfwd_z /= len; }
        else             { tfwd_x = 0.0f; tfwd_z = 1.0f; }
    }

    /* During disorganization after leader death: no coordinated flanks, morale drops */
    if (sq->disorg_ticks > 0) {
        sq->disorg_ticks--;
        for (uint32_t i = 0; i < n; ++i) {
            if (powers[i] < 0.0f) continue;
            uint32_t id = sq->member_ids[i];
            uint32_t ti = id >> VF_TILE_SHIFT, ln = id & VF_TILE_MASK;
            w->tiles[ti].morale[ln] = fmaxf(0.1f, w->tiles[ti].morale[ln] - 0.02f);
            sq->roles[i]      = (i == sq->commander_slot) ? VF_ROLE_COMMANDER : VF_ROLE_CALL_HELP;
            out_role_flank[i] = -1.0f;
            out_wp_x[i]       = tx;
            out_wp_z[i]       = tz;
        }
        return;
    }

    sq->roles[sq->commander_slot] = VF_ROLE_COMMANDER;
    out_wp_x[sq->commander_slot]  = tx + tfwd_x * 1.8f;
    out_wp_z[sq->commander_slot]  = tz + tfwd_z * 1.8f;

    /* Assign up to 2 teammates to drag a fallen Stand to the nest */
    uint8_t draggers_needed = (stand_cnt > 0 && alive_cnt >= 3) ? 2u : 0u;
    float   stand_x = sq->nest_x, stand_z = sq->nest_z;
    if (first_stand_slot != 0xFFu) {
        uint32_t sid = sq->member_ids[first_stand_slot];
        stand_x = w->tiles[sid >> VF_TILE_SHIFT].pos_x[sid & VF_TILE_MASK];
        stand_z = w->tiles[sid >> VF_TILE_SHIFT].pos_z[sid & VF_TILE_MASK];
    }

    uint8_t flankers_assigned = 0;
    uint8_t front_assigned    = 0;

    for (uint32_t i = 0; i < n; ++i) {
        if (powers[i] < 0.0f || i == sq->commander_slot) continue;

        uint32_t id = sq->member_ids[i];
        uint32_t ti = id >> VF_TILE_SHIFT, ln = id & VF_TILE_MASK;
        const vf_weapon_spec_t *wpn = &w->weapons[w->tiles[ti].weapon_id[ln]];

        /* 1. Heavy casualties -> survivor calls for backup */
        if (alive_cnt == 1u || (alive_cnt <= n / 3u && i != sq->commander_slot && draggers_needed == 0)) {
            sq->roles[i]      = VF_ROLE_CALL_HELP;
            out_role_flank[i] = -1.0f;
            out_wp_x[i]       = sq->nest_x;
            out_wp_z[i]       = sq->nest_z;
            continue;
        }

        /* 2. Drag fallen body to nest (2 teammates) */
        if (draggers_needed > 0) {
            sq->roles[i]      = VF_ROLE_DRAG_BODY;
            out_role_flank[i] = 0.0f;
            out_wp_x[i]       = 0.5f * (stand_x + sq->nest_x);
            out_wp_z[i]       = 0.5f * (stand_z + sq->nest_z);
            draggers_needed--;
            continue;
        }

        /* 3. Ranged / Caster stays at standoff range */
        if ((wpn->flags & VF_WPN_RANGED) || w->tiles[ti].mana[ln] > w->tiles[ti].stamina[ln]) {
            sq->roles[i]      = VF_ROLE_RANGED_SUPPORT;
            out_role_flank[i] = -0.5f;
            out_wp_x[i]       = tx + tfwd_x * 11.0f;
            out_wp_z[i]       = tz + tfwd_z * 11.0f;
            continue;
        }

        /* 4. Alternate front pressure and backstab flankers */
        if (front_assigned == 0 || flankers_assigned >= 2u) {
            sq->roles[i]      = VF_ROLE_PRESS_FRONT;
            out_role_flank[i] = 0.0f;
            out_wp_x[i]       = tx + tfwd_x * 1.6f;
            out_wp_z[i]       = tz + tfwd_z * 1.6f;
            front_assigned++;
        } else {
            /* Flank behind target (-tfwd) where dot < -0.5f bypasses block/parry! */
            float side = (flankers_assigned & 1u) ? 1.2f : -1.2f;
            sq->roles[i]      = VF_ROLE_FLANK_BACK;
            out_role_flank[i] = 1.0f * sq->coordination;
            out_wp_x[i]       = tx - tfwd_x * 2.2f - tfwd_z * side;
            out_wp_z[i]       = tz - tfwd_z * 2.2f + tfwd_x * side;
            flankers_assigned++;
        }
    }
}
