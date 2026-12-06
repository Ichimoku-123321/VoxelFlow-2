#include "vf_combat.h"
#include <math.h>
#include <string.h>

#if defined(_MSC_VER)
#  include <intrin.h>
#else
#  include <cpuid.h>
#endif

static uint64_t vf_xgetbv(uint32_t xcr) {
#if defined(_MSC_VER)
    return _xgetbv(xcr);
#else
    uint32_t eax = 0, edx = 0;
    __asm__ __volatile__("xgetbv" : "=a"(eax), "=d"(edx) : "c"(xcr));
    return ((uint64_t)edx << 32) | eax;
#endif
}

static void vf_cpuid(uint32_t leaf, uint32_t subleaf, uint32_t out[4]) {
#if defined(_MSC_VER)
    int info[4];
    __cpuidex(info, (int)leaf, (int)subleaf);
    for (int i = 0; i < 4; ++i) out[i] = (uint32_t)info[i];
#else
    __cpuid_count(leaf, subleaf, out[0], out[1], out[2], out[3]);
#endif
}

vf_simd_backend_t vf_simd_detect(void) {
    uint32_t r[4] = {0};
    vf_cpuid(0, 0, r);
    uint32_t max_leaf = r[0];
    if (max_leaf < 1) return VF_SIMD_SSE42;

    vf_cpuid(1, 0, r);
    int osxsave = (r[2] >> 27) & 1;
    int avx1_hw = (r[2] >> 28) & 1;
    if (!osxsave || !avx1_hw) return VF_SIMD_SSE42;

    uint64_t xcr0 = vf_xgetbv(0);
    int os_ymm  = (xcr0 & 0x6u) == 0x6u;
    int os_zmm  = (xcr0 & 0xE6u) == 0xE6u;
    if (!os_ymm) return VF_SIMD_SSE42;

    if (max_leaf >= 7) {
        vf_cpuid(7, 0, r);
        int avx2_hw    = (r[1] >> 5)  & 1;
        int avx512f_hw = (r[1] >> 16) & 1;
        if (avx512f_hw && os_zmm) return VF_SIMD_AVX512;
        if (avx2_hw)              return VF_SIMD_AVX2;
    }
    return VF_SIMD_AVX1;
}

const char *vf_simd_backend_name(vf_simd_backend_t backend) {
    switch (backend) {
        case VF_SIMD_AVX512: return "AVX-512F (16-wide ZMM)";
        case VF_SIMD_AVX2:   return "AVX2 (8-wide YMM + 256i)";
        case VF_SIMD_AVX1:   return "AVX1 (8-wide YMM)";
        default:             return "SSE4.2 (4-wide XMM)";
    }
}

static const float VF_STAMINA_COST_MULT[5]  = { 0.5f, 1.0f, 2.0f, 4.0f, 6.0f };
static const float VF_STAMINA_REGEN_MULT[5] = { 2.0f, 1.0f, 0.5f, 0.25f, 1.0f / 6.0f };

static const uint8_t VF_INVERT_DIR[16] = {
    VF_DIR_IDLE, VF_DIR_S, VF_DIR_SD, VF_DIR_D, VF_DIR_DW,
    VF_DIR_W, VF_DIR_WA, VF_DIR_A, VF_DIR_AS,
    0, 0, 0, 0, 0, 0, 0
};

static const uint8_t VF_DIR_TO_SECTOR[16] = {
    0, 0, 1, 2, 3, 4, 5, 6, 7, 0, 0, 0, 0, 0, 0, 0
};

static inline uint32_t vf_calc_coeff_index(uint32_t f) {
    uint32_t base = 1u;
    base = (f & VF_FLAG_CROUCH_C)  ? 2u : base;
    base = (f & VF_FLAG_WALKING)   ? 3u : base;
    base = (f & VF_FLAG_SPRINTING) ? 4u : base;
    return base - ((f >> 2) & 1u);
}

void vf_world_init(vf_combat_world_t *world) {
    memset(world, 0, sizeof(*world));
    world->simd_backend = vf_simd_detect();
    world->weapon_count = 16u;
    vf_wheel_init(&world->wheel);

    world->zones[VF_ZONE_HEAD]    = (vf_obb_zone_template_t){  0.00f, 1.65f, 0.00f, 0.20f, 0.20f, 0.20f };
    world->zones[VF_ZONE_NECK]    = (vf_obb_zone_template_t){  0.00f, 1.42f, 0.00f, 0.10f, 0.06f, 0.10f };
    world->zones[VF_ZONE_TORSO]   = (vf_obb_zone_template_t){  0.00f, 1.18f, 0.00f, 0.22f, 0.20f, 0.14f };
    world->zones[VF_ZONE_ABDOMEN] = (vf_obb_zone_template_t){  0.00f, 0.85f, 0.00f, 0.20f, 0.14f, 0.13f };
    world->zones[VF_ZONE_ARM_L]   = (vf_obb_zone_template_t){ -0.34f, 1.10f, 0.00f, 0.11f, 0.32f, 0.11f };
    world->zones[VF_ZONE_ARM_R]   = (vf_obb_zone_template_t){  0.34f, 1.10f, 0.00f, 0.11f, 0.32f, 0.11f };
    world->zones[VF_ZONE_LEG_L]   = (vf_obb_zone_template_t){ -0.12f, 0.36f, 0.00f, 0.11f, 0.36f, 0.11f };
    world->zones[VF_ZONE_LEG_R]   = (vf_obb_zone_template_t){  0.12f, 0.36f, 0.00f, 0.11f, 0.36f, 0.11f };
}

uint32_t vf_entity_spawn(vf_combat_world_t *world,
                         float x, float y, float z,
                         float stamina_max, float mana_max,
                         uint16_t weapon_id, uint32_t initial_flags)
{
    uint32_t id = world->entity_count;
    if (id >= VF_MAX_ENTITIES) return UINT32_MAX;

    uint32_t ti = id >> VF_TILE_SHIFT;
    uint32_t ln = id & VF_TILE_MASK;
    vf_combat_tile_t *t = &world->tiles[ti];

    t->pos_x[ln] = x; t->pos_y[ln] = y; t->pos_z[ln] = z;
    t->vel_x[ln] = 0.0f; t->vel_y[ln] = 0.0f; t->vel_z[ln] = 0.0f;
    t->quat_x[ln] = 0.0f; t->quat_y[ln] = 0.0f; t->quat_z[ln] = 0.0f; t->quat_w[ln] = 1.0f;

    t->stamina[ln] = stamina_max; t->stamina_max[ln] = stamina_max; t->stamina_regen[ln] = 12.0f;
    t->mana[ln]    = mana_max;    t->mana_max[ln]    = mana_max;    t->mana_regen[ln]    = 5.0f;
    t->poise[ln]   = 50.0f;       t->poise_max[ln]   = 50.0f;

    for (uint32_t ch = 0; ch < VF_CH_COUNT; ++ch) t->channels[ch][ln] = 0.0f;
    t->active_cure_mask[ln] = 0;
    t->buff_count[ln]       = 0;

    for (uint32_t z_idx = 0; z_idx < VF_MAX_ZONES; ++z_idx) {
        t->armor_durability[z_idx][ln] = 0.0f;
    }

    t->vision_range[ln] = 24.0f;
    t->hearing_sens[ln] = 1.0f;
    t->noise_emit[ln]   = 0.0f;
    t->morale[ln]       = 1.0f;

    t->flags[ln]         = initial_flags | VF_FLAG_ALIVE;
    t->weapon_id[ln]     = weapon_id;
    t->clash_partner[ln] = 0xFFFFu;
    t->atk_timer[ln]     = 0;
    t->atk_phase[ln]     = VF_ATK_IDLE;
    t->attack_sector[ln] = 0;
    t->block_sector[ln]  = 0;
    t->move_dir[ln]      = VF_DIR_IDLE;
    t->poison_ticks[ln]  = 0;

    world->entity_count = id + 1u;
    return id;
}

uint8_t vf_quantize_sector(float dx, float dy) {
    if (dx == 0.0f && dy == 0.0f) return 0;
    float angle = atan2f(dx, dy);
    if (angle < 0.0f) angle += 6.28318530718f;
    int sec = (int)((angle + 0.3926990817f) * 1.2732395447f);
    return (uint8_t)(sec & 7);
}

uint8_t vf_move_to_attack_sector(uint8_t move_dir) {
    return VF_DIR_TO_SECTOR[move_dir & 15u];
}

void vf_quat_rotate_vec3(float qx, float qy, float qz, float qw,
                         float vx, float vy, float vz, int invert,
                         float *ox, float *oy, float *oz)
{
    if (invert) { qx = -qx; qy = -qy; qz = -qz; }
    float tx = 2.0f * (qy * vz - qz * vy);
    float ty = 2.0f * (qz * vx - qx * vz);
    float tz = 2.0f * (qx * vy - qy * vx);
    *ox = vx + qw * tx + (qy * tz - qz * ty);
    *oy = vy + qw * ty + (qz * tx - qx * tz);
    *oz = vz + qw * tz + (qx * ty - qy * tx);
}


uint16_t vf_forge_weapon(vf_combat_world_t *world, uint8_t weapon_class,
                         const uint16_t ores[VF_ORE_COUNT], int32_t existing_id)
{
    if (!world || !ores) return 0;
    if (weapon_class >= VF_WPN_CLASS_COUNT) weapon_class = VF_WPN_CLASS_SWORD;

    /* Clamp total ore sum to 256 (uint16_t so 256 never overflows uint8_t!) */
    uint16_t clamped[VF_ORE_COUNT];
    uint32_t rem = 256u;
    for (uint32_t i = 0; i < VF_ORE_COUNT; ++i) {
        uint32_t v = ores[i];
        if (v > rem) v = rem;
        clamped[i] = (uint16_t)v;
        rem -= v;
    }

    uint16_t id = 0;
    if (existing_id >= 0 && (uint32_t)existing_id < VF_MAX_WEAPONS) {
        id = (uint16_t)existing_id;
    } else {
        if (world->weapon_count < 16u) world->weapon_count = 16u;
        if (world->weapon_count >= VF_MAX_WEAPONS) return 0;
        id = (uint16_t)(world->weapon_count++);
    }

    vf_weapon_spec_t w;
    memset(&w, 0, sizeof(w));
    w.weapon_class = weapon_class;

    /* Immutable class geometry & slots */
    switch (weapon_class) {
    case VF_WPN_CLASS_SHIELD:
        w.range = 2.4f; w.block_sector_mask = 0x83u; w.artifact_slots = 2u; break;
    case VF_WPN_CLASS_SPEAR:
        w.range = 4.6f; w.inner_range = 1.8f; w.block_sector_mask = 0x01u; w.artifact_slots = 2u; break;
    case VF_WPN_CLASS_AXE:
        w.range = 3.2f; w.block_sector_mask = 0x01u; w.artifact_slots = 2u; break;
    case VF_WPN_CLASS_KATANA:
        w.range = 3.4f; w.block_sector_mask = 0x83u; w.artifact_slots = 2u; break;
    case VF_WPN_CLASS_HAMMER:
        w.range = 3.1f; w.block_sector_mask = 0x01u; w.artifact_slots = 6u; break;
    case VF_WPN_CLASS_SWORD:
    default:
        w.range = 3.0f; w.block_sector_mask = 0x01u; w.artifact_slots = 2u; break;
    }

    /* 1 Ore = 1 Stat (all start strictly at 0!) */
    w.damage          = -((float)clamped[VF_ORE_IRON] * 0.35f);
    uint32_t spd      = clamped[VF_ORE_DIAMOND];
    w.windup_ticks    = (uint16_t)((spd >= 225u) ? 1u : (10u - spd / 25u));
    w.active_ticks    = 2u;
    w.recovery_ticks  = (uint16_t)((spd >= 240u) ? 1u : (10u - spd / 26u));
    w.max_durability  = (uint16_t)((uint32_t)clamped[VF_ORE_NETHERITE] * 40u); /* 0 = unusable, 100 = 4000 */
    w.durability      = w.max_durability;
    w.cost            = -((float)clamped[VF_ORE_STONE] * 0.12f);
    w.resistance      = (float)clamped[VF_ORE_STONE] * 0.15f;
    w.silver_mult     = (float)clamped[VF_ORE_SILVER] * 0.04f;
    if (clamped[VF_ORE_SILVER] > 0u) w.flags |= VF_WPN_SILVER;
    w.artifact_power  = (float)clamped[VF_ORE_GOLD] * 0.04f;   /* 0 -> x0, 100 -> x4 */
    w.mana_efficiency = (float)clamped[VF_ORE_LAPIS] * 0.04f;  /* 0 -> x0, 100 -> x4 */

    world->weapons[id] = w;
    return id;
}

/* ============================================================================
 * Attack Phase State Machine (Windup -> Active -> Recovery) & Speed
 * ============================================================================ */

int vf_start_attack(vf_combat_world_t *world, uint32_t entity_id, uint8_t move_dir, int insured_rmb) {
    if (entity_id >= world->entity_count) return -1;
    uint32_t ti = entity_id >> VF_TILE_SHIFT, ln = entity_id & VF_TILE_MASK;
    vf_combat_tile_t *t = &world->tiles[ti];

    if (!(t->flags[ln] & VF_FLAG_ALIVE) || (t->flags[ln] & (VF_FLAG_STAND | VF_FLAG_STRUCTURE))) return -1;
    if (t->atk_phase[ln] != VF_ATK_IDLE) return 0; /* Busy in swing */
    if (t->channels[VF_CH_POISE_STUN][ln] > 0.5f) return 0; /* Stunned */

    const vf_weapon_spec_t *wpn = &world->weapons[t->weapon_id[ln]];
    if (t->weapon_id[ln] >= 16u && wpn->durability == 0u) return 0;
    uint16_t windup = wpn->windup_ticks ? wpn->windup_ticks : 4u;

    /* Insured LMB+RMB doubles windup time (halves swing speed) */
    if (insured_rmb) {
        t->flags[ln] |= VF_FLAG_INSURED_ATK | VF_FLAG_BLOCKING;
        windup = (uint16_t)(windup * 2u);
    } else {
        t->flags[ln] &= ~VF_FLAG_INSURED_ATK;
        if (wpn->weapon_class == VF_WPN_CLASS_SHIELD) t->flags[ln] |= VF_FLAG_BLOCKING;
    }

    /* Apply speed channel modifier (CH_SPEED_MULT) */
    float spd_mult = 1.0f + t->channels[VF_CH_SPEED_MULT][ln];
    if (spd_mult < 0.25f) spd_mult = 0.25f;
    windup = (uint16_t)fmaxf(1.0f, (float)windup / spd_mult);

    t->move_dir[ln]      = (move_dir <= 8u) ? move_dir : 0u;
    t->attack_sector[ln] = vf_move_to_attack_sector(t->move_dir[ln]);
    t->atk_phase[ln]     = VF_ATK_WINDUP;
    t->atk_timer[ln]     = windup;
    return 1;
}

void vf_step_combat_phases(vf_combat_world_t *world, float dt) {
    uint32_t total_tiles = (world->entity_count + VF_TILE_MASK) >> VF_TILE_SHIFT;
    for (uint32_t ti = 0; ti < total_tiles; ++ti) {
        vf_combat_tile_t *t = &world->tiles[ti];
        for (uint32_t l = 0; l < VF_TILE_WIDTH; ++l) {
            /* Knockback velocity integration & friction */
            t->pos_x[l] += t->vel_x[l] * dt;
            t->pos_y[l] += t->vel_y[l] * dt;
            t->pos_z[l] += t->vel_z[l] * dt;
            t->vel_x[l] *= 0.80f;
            t->vel_y[l] *= 0.80f;
            t->vel_z[l] *= 0.80f;

            /* Armor corrosion channel */
            float corr = t->channels[VF_CH_ARMOR_CORRODE][l];
            if (corr < 0.0f) {
                for (uint32_t z = 0; z < VF_MAX_ZONES; ++z) {
                    if (t->armor_durability[z][l] > 0.0f) {
                        t->armor_durability[z][l] = fmaxf(0.0f, t->armor_durability[z][l] + corr * dt);
                    }
                }
            }

            /* Break sword clash if either duelist drops block (RMB) */
            if ((t->flags[l] & VF_FLAG_CLASH) && !(t->flags[l] & VF_FLAG_BLOCKING)) {
                uint16_t pid = t->clash_partner[l];
                t->flags[l] &= ~VF_FLAG_CLASH;
                t->clash_partner[l] = 0xFFFFu;
                if (pid < world->entity_count) {
                    world->tiles[pid >> VF_TILE_SHIFT].flags[pid & VF_TILE_MASK] &= ~VF_FLAG_CLASH;
                    world->tiles[pid >> VF_TILE_SHIFT].clash_partner[pid & VF_TILE_MASK] = 0xFFFFu;
                }
            }
            if (t->atk_phase[l] == VF_ATK_IDLE) continue;
            if (t->atk_timer[l] > 0) {
                t->atk_timer[l]--;
                continue;
            }
            const vf_weapon_spec_t *wpn = &world->weapons[t->weapon_id[l]];
            if (t->atk_phase[l] == VF_ATK_WINDUP) {
                t->atk_phase[l] = VF_ATK_ACTIVE;
                t->atk_timer[l] = wpn->active_ticks ? wpn->active_ticks : 2u;
            } else if (t->atk_phase[l] == VF_ATK_ACTIVE) {
                t->atk_phase[l] = VF_ATK_RECOVERY;
                t->atk_timer[l] = wpn->recovery_ticks ? wpn->recovery_ticks : 4u;
            } else {
                t->atk_phase[l] = VF_ATK_IDLE;
            }
        }
    }
}

/* ============================================================================
 * Dispatched Resource Step
 * ============================================================================ */

typedef void (*vf_step_tile_fn)(vf_combat_tile_t *, const float *, const float *,
                                const float *, const float *, float);

void vf_step_resources(vf_combat_world_t *world, float dt) {
    static const vf_step_tile_fn DISPATCH[4] = {
        vf_step_tile_sse42,
        vf_step_tile_avx1,
        vf_step_tile_avx2,
        vf_step_tile_avx512
    };
    vf_step_tile_fn step_fn = DISPATCH[(uint32_t)world->simd_backend & 3u];

    uint32_t total_tiles = (world->entity_count + VF_TILE_MASK) >> VF_TILE_SHIFT;
    uint32_t hist_slot   = world->current_tick & VF_HISTORY_MASK;

    for (uint32_t ti = 0; ti < total_tiles; ++ti) {
        vf_combat_tile_t *t = &world->tiles[ti];
        _Alignas(64) float r_mult[VF_TILE_WIDTH];
        _Alignas(64) float c_mult[VF_TILE_WIDTH];
        _Alignas(64) float poison_dmg[VF_TILE_WIDTH];
        _Alignas(64) float alive_f[VF_TILE_WIDTH];

        uint32_t base_id = ti << VF_TILE_SHIFT;
        for (uint32_t l = 0; l < VF_TILE_WIDTH; ++l) {
            uint32_t id    = base_id + l;
            uint32_t f     = t->flags[l];
            uint32_t alive = (id < world->entity_count) && (f & VF_FLAG_ALIVE)
                             && !(f & (VF_FLAG_STAND | VF_FLAG_STRUCTURE));

            uint32_t idx = vf_calc_coeff_index(f);
            float cost_mod = 1.0f + t->channels[VF_CH_COST_MULT][l];
            if (cost_mod < 0.1f) cost_mod = 0.1f;

            r_mult[l]  = VF_STAMINA_REGEN_MULT[idx];
            c_mult[l]  = VF_STAMINA_COST_MULT[idx] * cost_mod;
            alive_f[l] = alive ? 1.0f : 0.0f;

            uint8_t pt = t->poison_ticks[l];
            poison_dmg[l] = (pt > 0) ? -2.0f : 0.0f;
            if (pt > 0) t->poison_ticks[l] = (uint8_t)(pt - 1u);

            if (id < world->entity_count) {
                world->history[hist_slot][id] = (vf_entity_snapshot_t){
                    .pos_x = t->pos_x[l], .pos_y = t->pos_y[l], .pos_z = t->pos_z[l],
                    .qx = t->quat_x[l], .qy = t->quat_y[l], .qz = t->quat_z[l], .qw = t->quat_w[l],
                    .flags = f, .block_sector = t->block_sector[l], .move_dir = t->move_dir[l], ._pad = 0
                };
            }
        }

        step_fn(t, r_mult, c_mult, poison_dmg, alive_f, dt);
    }

    world->current_tick++;
}

/* ============================================================================
 * OBB Raycast & Unified Hit Pipeline v2 (Stamina -> Armor -> Mana x4 -> Stand)
 * ============================================================================ */

static int vf_raycast_zones(const vf_combat_world_t *world,
                            float px, float py, float pz,
                            float qx, float qy, float qz, float qw,
                            float ox, float oy, float oz,
                            float dx, float dy, float dz,
                            float max_dist, uint32_t *out_zone)
{
    float lox, loy, loz, ldx, ldy, ldz;
    vf_quat_rotate_vec3(qx, qy, qz, qw, ox - px, oy - py, oz - pz, 1, &lox, &loy, &loz);
    vf_quat_rotate_vec3(qx, qy, qz, qw, dx, dy, dz, 1, &ldx, &ldy, &ldz);

    float inv_dx = (fabsf(ldx) > 1e-6f) ? (1.0f / ldx) : 1e30f;
    float inv_dy = (fabsf(ldy) > 1e-6f) ? (1.0f / ldy) : 1e30f;
    float inv_dz = (fabsf(ldz) > 1e-6f) ? (1.0f / ldz) : 1e30f;

    float best_t = max_dist;
    int hit_any  = 0;

    for (uint32_t z = 0; z < VF_MAX_ZONES; ++z) {
        const vf_obb_zone_template_t *b = &world->zones[z];
        float t1 = ((b->cx - b->hx) - lox) * inv_dx, t2 = ((b->cx + b->hx) - lox) * inv_dx;
        float t3 = ((b->cy - b->hy) - loy) * inv_dy, t4 = ((b->cy + b->hy) - loy) * inv_dy;
        float t5 = ((b->cz - b->hz) - loz) * inv_dz, t6 = ((b->cz + b->hz) - loz) * inv_dz;

        float tmin = fmaxf(fmaxf(fminf(t1, t2), fminf(t3, t4)), fminf(t5, t6));
        float tmax = fminf(fminf(fmaxf(t1, t2), fmaxf(t3, t4)), fmaxf(t5, t6));

        if (tmax >= 0.0f && tmin <= tmax && tmin < best_t && tmin >= 0.0f) {
            best_t = tmin; *out_zone = z; hit_any = 1;
        }
    }
    return hit_any;
}

static inline int vf_sector_covered(uint8_t atk_sec, uint8_t blk_sec, uint8_t mask) {
    if (mask == 0) return 0;
    return (mask >> (((int)atk_sec - (int)blk_sec) & 7)) & 1;
}

vf_hit_result_t vf_resolve_hit(vf_combat_world_t *world,
                               uint32_t attacker_id,
                               uint32_t defender_id,
                               float ray_ox, float ray_oy, float ray_oz,
                               float ray_dx, float ray_dy, float ray_dz,
                               uint32_t rewind_tick)
{
    vf_hit_result_t res = { VF_HIT_MISS, 0, 0.0f, 0.0f, 0.0f };
    if (attacker_id >= world->entity_count || defender_id >= world->entity_count) return res;

    uint32_t a_ti = attacker_id >> VF_TILE_SHIFT, a_ln = attacker_id & VF_TILE_MASK;
    uint32_t d_ti = defender_id >> VF_TILE_SHIFT, d_ln = defender_id & VF_TILE_MASK;
    vf_combat_tile_t *at = &world->tiles[a_ti];
    vf_combat_tile_t *dt = &world->tiles[d_ti];

    if (!(dt->flags[d_ln] & VF_FLAG_ALIVE) || (dt->flags[d_ln] & VF_FLAG_STAND)) return res;

    const vf_weapon_spec_t *awpn = &world->weapons[at->weapon_id[a_ln]];
    const vf_weapon_spec_t *dwpn = &world->weapons[dt->weapon_id[d_ln]];

    float d_px = dt->pos_x[d_ln], d_py = dt->pos_y[d_ln], d_pz = dt->pos_z[d_ln];
    float d_qx = dt->quat_x[d_ln], d_qy = dt->quat_y[d_ln], d_qz = dt->quat_z[d_ln], d_qw = dt->quat_w[d_ln];
    uint32_t d_flags = dt->flags[d_ln];
    uint8_t  d_bsec  = dt->block_sector[d_ln];
    uint8_t  d_mdir  = dt->move_dir[d_ln];

    if (rewind_tick < world->current_tick && (world->current_tick - rewind_tick) < VF_HISTORY_TICKS) {
        const vf_entity_snapshot_t *snap = &world->history[rewind_tick & VF_HISTORY_MASK][defender_id];
        d_px = snap->pos_x; d_py = snap->pos_y; d_pz = snap->pos_z;
        d_qx = snap->qx; d_qy = snap->qy; d_qz = snap->qz; d_qw = snap->qw;
        d_flags = snap->flags; d_bsec = snap->block_sector; d_mdir = snap->move_dir;
    }

    uint32_t hit_zone = VF_ZONE_TORSO;
    if (!vf_raycast_zones(world, d_px, d_py, d_pz, d_qx, d_qy, d_qz, d_qw,
                          ray_ox, ray_oy, ray_oz, ray_dx, ray_dy, ray_dz,
                          awpn->range, &hit_zone))
    {
        return res;
    }
    res.hit_zone = hit_zone;

    if (at->weapon_id[a_ln] >= 16u && awpn->durability == 0u) return res;
    float dmg = awpn->damage;
    if (awpn->max_durability > 0u) {
        dmg *= (float)awpn->durability / (float)awpn->max_durability;
        if (world->weapons[at->weapon_id[a_ln]].durability > 0u) world->weapons[at->weapon_id[a_ln]].durability--;
    }
    float spear_cost_mult = 1.0f;
    if (awpn->weapon_class == VF_WPN_CLASS_SPEAR && awpn->inner_range > 0.0f) {
        float sdx = at->pos_x[a_ln] - d_px, sdy = at->pos_y[a_ln] - d_py, sdz = at->pos_z[a_ln] - d_pz;
        if ((sdx * sdx + sdy * sdy + sdz * sdz) < (awpn->inner_range * awpn->inner_range)) {
            dmg *= 0.35f;
            spear_cost_mult = 2.0f;
        }
    }
    if (at->flags[a_ln] & VF_FLAG_INSURED_ATK) dmg *= 0.5f;
    if ((awpn->flags & VF_WPN_SILVER) && (d_flags & VF_FLAG_DEMON)) dmg *= awpn->silver_mult;

    uint32_t a_idx = vf_calc_coeff_index(at->flags[a_ln]);
    at->stamina[a_ln] += awpn->cost * VF_STAMINA_COST_MULT[a_idx] * spear_cost_mult;

    if (awpn->flags & VF_WPN_LIGHTNING_MANA) {
        dt->mana[d_ln] += dmg;
        res.mana_delta  = dmg;
        res.outcome     = VF_HIT_MANA_DRAINED;
        if (dt->mana[d_ln] <= 0.0f) {
            dt->mana[d_ln]   = 0.0f;
            dt->flags[d_ln] &= ~VF_FLAG_ALIVE;
            dt->flags[d_ln] |=  VF_FLAG_STAND;
            res.outcome      = VF_HIT_LETHAL_STAND;
        }
        return res;
    }

    /* Static structures bypass block/parry -> straight to stamina/armor */
    if (d_flags & VF_FLAG_STRUCTURE) {
        if (dt->stamina[d_ln] > 0.0f) {
            dt->stamina[d_ln] += dmg;
            res.stamina_delta = dmg;
            if (dt->stamina[d_ln] > 0.0f) { res.outcome = VF_HIT_AUTOBLOCK_STAMINA; return res; }
        }
        goto armor_stage;
    }

    /* Backstab check: bypasses stamina grouping -> straight to armor/mana x4 */
    float fwd_x, fwd_y, fwd_z;
    vf_quat_rotate_vec3(d_qx, d_qy, d_qz, d_qw, 0.0f, 0.0f, 1.0f, 0, &fwd_x, &fwd_y, &fwd_z);
    float to_ax = at->pos_x[a_ln] - d_px, to_az = at->pos_z[a_ln] - d_pz;
    float len   = sqrtf(to_ax * to_ax + to_az * to_az);
    float dot   = (len > 1e-5f) ? ((fwd_x * to_ax + fwd_z * to_az) / len) : 1.0f;
    if (dot < -0.5f) goto armor_stage;

    uint8_t atk_sec   = at->attack_sector[a_ln];
    uint8_t eff_bsec  = (dwpn->weapon_class == VF_WPN_CLASS_KATANA) ? (uint8_t)((d_bsec + 4u) & 7u) : d_bsec;
    int     can_block = (d_flags & VF_FLAG_BLOCKING) && (dwpn->block_sector_mask != 0);
    int     parry_ok  = (awpn->weapon_class != VF_WPN_CLASS_AXE && dwpn->weapon_class != VF_WPN_CLASS_AXE);
    int     imperf_ok = (awpn->weapon_class != VF_WPN_CLASS_HAMMER && dwpn->weapon_class != VF_WPN_CLASS_HAMMER);
    if (can_block && vf_sector_covered(atk_sec, eff_bsec, dwpn->block_sector_mask)) {
        uint8_t req_inv = VF_INVERT_DIR[at->move_dir[a_ln] & 15u];
        if (parry_ok && req_inv != VF_DIR_IDLE && d_mdir == req_inv) {
            uint32_t d_idx = vf_calc_coeff_index(d_flags);
            dt->stamina[d_ln] += dwpn->cost * VF_STAMINA_COST_MULT[d_idx];

            if ((at->flags[a_ln] & VF_FLAG_INSURED_ATK) && (at->flags[a_ln] & VF_FLAG_CLASH) && (d_flags & VF_FLAG_CLASH)) {
                res.outcome = VF_HIT_CLASH;
                return res;
            }
            if (at->flags[a_ln] & VF_FLAG_INSURED_ATK) {
                at->flags[a_ln] |= VF_FLAG_CLASH;
                dt->flags[d_ln] |= VF_FLAG_CLASH;
                at->clash_partner[a_ln] = (uint16_t)defender_id;
                dt->clash_partner[d_ln] = (uint16_t)attacker_id;
                res.outcome = VF_HIT_CLASH;
            } else {
                at->stamina[a_ln] += dwpn->damage;
                res.outcome = VF_HIT_PARRIED;
                if (at->stamina[a_ln] <= 0.0f) {
                    at->flags[a_ln] &= ~VF_FLAG_ALIVE;
                    at->flags[a_ln] |=  VF_FLAG_STAND;
                }
            }
            return res;
        }

        float gain = -dwpn->cost;
        dt->stamina[d_ln] = fminf(dt->stamina[d_ln] + gain, dt->stamina_max[d_ln]);
        res.stamina_delta = gain;
        res.outcome       = VF_HIT_PERFECT_BLOCK;
        return res;
    }

    if (can_block && imperf_ok) {
        float net = dmg + dwpn->resistance;
        dt->stamina[d_ln] = fminf(dt->stamina[d_ln] + net, dt->stamina_max[d_ln]);
        res.stamina_delta = net;
        if (dt->stamina[d_ln] > 0.0f) { res.outcome = VF_HIT_IMPERFECT_BLOCK; return res; }
    } else {
        dt->stamina[d_ln] += dmg;
        res.stamina_delta  = dmg;
        if (dt->stamina[d_ln] > 0.0f) { res.outcome = VF_HIT_AUTOBLOCK_STAMINA; return res; }
    }

armor_stage:
    if (awpn->flags & VF_WPN_POISON_ON_ARMOR) dt->poison_ticks[d_ln] = 60;

    /* Apply physical knockback impulse if poise breaks */
    if (!(d_flags & VF_FLAG_STRUCTURE) && awpn->knockback > 0.0f) {
        dt->poise[d_ln] -= awpn->poise_damage;
        if (dt->poise[d_ln] <= 0.0f) {
            dt->vel_x[d_ln] += ray_dx * awpn->knockback;
            dt->vel_z[d_ln] += ray_dz * awpn->knockback;
            dt->poise[d_ln]  = dt->poise_max[d_ln];
        }
    }

    float arm = dt->armor_durability[hit_zone][d_ln];
    if (arm > 0.0f) {
        float new_arm = arm + dmg;
        dt->armor_durability[hit_zone][d_ln] = (new_arm > 0.0f) ? new_arm : 0.0f;
        res.armor_delta = dt->armor_durability[hit_zone][d_ln] - arm;
        if (dt->armor_durability[hit_zone][d_ln] > 0.0f) {
            res.outcome = VF_HIT_ARMOR_ABSORBED;
            return res;
        }
    }

    /* Final Survival Layer: Mana absorbs overflow damage at 4x rate (even on backstab!) */
    if (!(d_flags & VF_FLAG_STRUCTURE) && dt->mana[d_ln] > 0.0f) {
        float mana_hit = dmg * 4.0f; /* dmg is negative */
        dt->mana[d_ln] += mana_hit;
        res.mana_delta  = mana_hit;
        if (dt->mana[d_ln] > 0.0f) {
            res.outcome = VF_HIT_MANA_SURVIVED;
            return res;
        }
        dt->mana[d_ln] = 0.0f;
    }

    dt->flags[d_ln] &= ~(VF_FLAG_ALIVE | VF_FLAG_CLASH);
    dt->flags[d_ln] |=  VF_FLAG_STAND;
    res.outcome      = VF_HIT_LETHAL_STAND;
    return res;
}

uint32_t vf_resolve_fall(vf_combat_world_t *world, uint32_t entity_id, float fall_damage) {
    if (entity_id >= world->entity_count) return VF_HIT_MISS;
    uint32_t ti = entity_id >> VF_TILE_SHIFT, ln = entity_id & VF_TILE_MASK;
    vf_combat_tile_t *t = &world->tiles[ti];

    if (t->flags[ln] & VF_FLAG_FALL_QTE) {
        t->flags[ln] &= ~VF_FLAG_FALL_QTE;
        return VF_HIT_PERFECT_BLOCK;
    }

    t->mana[ln] -= fabsf(fall_damage);
    if (t->mana[ln] <= 0.0f) {
        t->mana[ln]   = 0.0f;
        t->flags[ln] &= ~VF_FLAG_ALIVE;
        t->flags[ln] |=  VF_FLAG_STAND;
        return VF_HIT_LETHAL_STAND;
    }
    return VF_HIT_MANA_DRAINED;
}
