#ifndef VF_COMBAT_H
#define VF_COMBAT_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow Combat Core v2 — Pure C11 DOD (AoSoA<16>, Multi-SIMD)
 * - 8 Universal Effect Channels + Cure Bitmask (20-year forward-compatible)
 * - Attack Phases (windup / active / recovery) + Speed + Knockback/Poise
 * - Damage Pipeline: Stamina -> OBB Armor -> Mana (x4, even on backstab) -> Stand
 * - Structures (VF_FLAG_STRUCTURE) + Sensor & Morale fields ready for AI
 * ============================================================================ */

#define VF_TILE_SHIFT       4u
#define VF_TILE_WIDTH       (1u << VF_TILE_SHIFT)   /* 16 entities */
#define VF_TILE_MASK        (VF_TILE_WIDTH - 1u)

#define VF_MAX_ENTITIES     16384u
#define VF_MAX_TILES        (VF_MAX_ENTITIES >> VF_TILE_SHIFT)

#define VF_MAX_ZONES        8u
#define VF_MAX_WEAPONS      4096u
#define VF_MAX_ARMORS       64u
#define VF_MAX_ARTIFACTS    256u
#define VF_MAX_BUFFS        256u
#define VF_MAX_PROJECTILES  4096u
#define VF_WHEEL_SLOTS      1024u
#define VF_WHEEL_MASK       (VF_WHEEL_SLOTS - 1u)
#define VF_MAX_ACTIVE_TIMERS 32768u
#define VF_HISTORY_TICKS    16u
#define VF_HISTORY_MASK     (VF_HISTORY_TICKS - 1u)

typedef enum vf_simd_backend {
    VF_SIMD_SSE42  = 0,
    VF_SIMD_AVX1   = 1,
    VF_SIMD_AVX2   = 2,
    VF_SIMD_AVX512 = 3
} vf_simd_backend_t;

/* Entity bitflags */
#define VF_FLAG_ALIVE       (1u << 0)
#define VF_FLAG_STAND       (1u << 1)
#define VF_FLAG_BLOCKING    (1u << 2)
#define VF_FLAG_SPRINTING   (1u << 3)
#define VF_FLAG_WALKING     (1u << 4)
#define VF_FLAG_CROUCH_C    (1u << 5)
#define VF_FLAG_CLASH       (1u << 6)
#define VF_FLAG_FALL_QTE    (1u << 7)
#define VF_FLAG_INSURED_ATK (1u << 8)
#define VF_FLAG_DEMON       (1u << 9)
#define VF_FLAG_STRUCTURE   (1u << 10)  /* Static destructible Create/base structure */

/* Attack phase states */
enum {
    VF_ATK_IDLE = 0,
    VF_ATK_WINDUP,
    VF_ATK_ACTIVE,
    VF_ATK_RECOVERY
};

/* 8 Universal Effect Channels (signed deltas) */
enum {
    VF_CH_STAMINA_DOT = 0,  /* +/- stamina per sec (bleed / regen) */
    VF_CH_MANA_DOT,         /* +/- mana per sec (fire / poison / mana regen) */
    VF_CH_ARMOR_CORRODE,    /* - armor durability per sec (acid / rust) */
    VF_CH_SPEED_MULT,       /* +/- speed modifier (base 1.0f + channel) */
    VF_CH_COST_MULT,        /* +/- stamina cost modifier (encumbrance) */
    VF_CH_VISION_NOISE,     /* sensory disruption / blindness / stun */
    VF_CH_SILENCE_MASK,     /* > 0.5f blocks magic & call-help */
    VF_CH_POISE_STUN,       /* > 0.5f stuns / breaks poise */
    VF_CH_COUNT = 8
};

/* Cure / Cleanse Bitmask */
#define VF_CURE_WATER       (1u << 0)  /* Extinguished by water */
#define VF_CURE_ROLL        (1u << 1)  /* Extinguished by dodge/roll */
#define VF_CURE_ANTIDOTE    (1u << 2)  /* Cleansed by antidote/artifact */
#define VF_CURE_TIME        (1u << 3)  /* Expires naturally via Timing Wheel */

/* Weapon / preset bitflags */
#define VF_WPN_SILVER           (1u << 0)
#define VF_WPN_RANGED           (1u << 1)
#define VF_WPN_POISON_ON_ARMOR  (1u << 2)
#define VF_WPN_LIGHTNING_MANA   (1u << 3)

/* Artifact bitflags */
#define VF_ART_PASSIVE          (1u << 0)
#define VF_ART_AOE              (1u << 1)
#define VF_ART_SELF_SPLASH      (1u << 2)

enum {
    VF_ZONE_HEAD = 0, VF_ZONE_NECK, VF_ZONE_TORSO, VF_ZONE_ABDOMEN,
    VF_ZONE_ARM_L, VF_ZONE_ARM_R, VF_ZONE_LEG_L, VF_ZONE_LEG_R
};

enum {
    VF_DIR_IDLE = 0, VF_DIR_W = 1, VF_DIR_WA = 2, VF_DIR_A = 3, VF_DIR_AS = 4,
    VF_DIR_S = 5, VF_DIR_SD = 6, VF_DIR_D = 7, VF_DIR_DW = 8
};

enum {
    VF_HIT_MISS = 0,
    VF_HIT_PERFECT_BLOCK,
    VF_HIT_IMPERFECT_BLOCK,
    VF_HIT_AUTOBLOCK_STAMINA,
    VF_HIT_PARRIED,
    VF_HIT_CLASH,
    VF_HIT_ARMOR_ABSORBED,
    VF_HIT_MANA_SURVIVED,   /* Armor bypassed/broken, survived via x4 Mana! */
    VF_HIT_LETHAL_STAND,
    VF_HIT_MANA_DRAINED
};

/* Weapon classes (immutable combat rules) */
enum {
    VF_WPN_CLASS_SWORD = 0,
    VF_WPN_CLASS_SHIELD,
    VF_WPN_CLASS_SPEAR,
    VF_WPN_CLASS_AXE,
    VF_WPN_CLASS_KATANA,
    VF_WPN_CLASS_HAMMER,
    VF_WPN_CLASS_COUNT
};

/* 7 Forge Ores (sum <= 256, 1 ore = 1 stat) */
enum {
    VF_ORE_IRON = 0,
    VF_ORE_DIAMOND,
    VF_ORE_NETHERITE,
    VF_ORE_STONE,
    VF_ORE_SILVER,
    VF_ORE_GOLD,
    VF_ORE_LAPIS,
    VF_ORE_COUNT
};

typedef struct vf_weapon_spec {
    float    damage;
    float    cost;
    float    resistance;
    float    range;
    float    inner_range;       /* Spear close-range shaft threshold */
    float    silver_mult;
    float    knockback;         /* Physical impulse on hit */
    float    poise_damage;
    float    proj_speed;
    float    proj_gravity;
    float    artifact_power;    /* Gold multiplier (0 = disabled, 100 = x4) */
    float    mana_efficiency;   /* Lapis multiplier */
    uint16_t windup_ticks;      /* Base swing windup (doubled if insured LMB+RMB) */
    uint16_t active_ticks;
    uint16_t recovery_ticks;
    uint16_t mag_size;
    uint16_t durability;
    uint16_t max_durability;
    uint8_t  weapon_class;      /* VF_WPN_CLASS_* */
    uint8_t  artifact_slots;    /* 6 for Hammer, 2 for others */
    uint8_t  block_sector_mask;
    uint8_t  flags;
} vf_weapon_spec_t;

typedef struct vf_armor_spec {
    float    max_durability;
    uint8_t  zone_mask;
    uint8_t  _pad[3];
} vf_armor_spec_t;

typedef struct vf_artifact_spec {
    float    mana_cost;
    float    stamina_cost;
    float    channel_deltas[VF_CH_COUNT]; /* Writes to any of the 8 universal channels */
    float    instant_mana_delta;
    uint16_t duration_ticks;
    uint16_t cure_flags;                  /* VF_CURE_* flags for this effect */
    uint16_t spawn_weapon_id;             /* 0xFFFF = none */
    uint8_t  flags;
    uint8_t  _pad;
} vf_artifact_spec_t;

typedef struct vf_obb_zone_template {
    float cx, cy, cz;
    float hx, hy, hz;
} vf_obb_zone_template_t;

/* AoSoA<16> Combat Tile */
typedef struct vf_combat_tile {
    /* Position & velocity (for knockback) */
    _Alignas(64) float pos_x[VF_TILE_WIDTH];
    _Alignas(64) float pos_y[VF_TILE_WIDTH];
    _Alignas(64) float pos_z[VF_TILE_WIDTH];
    _Alignas(64) float vel_x[VF_TILE_WIDTH];
    _Alignas(64) float vel_y[VF_TILE_WIDTH];
    _Alignas(64) float vel_z[VF_TILE_WIDTH];

    /* Combined unit quaternion (q_ship * q_camera_look) */
    _Alignas(64) float quat_x[VF_TILE_WIDTH];
    _Alignas(64) float quat_y[VF_TILE_WIDTH];
    _Alignas(64) float quat_z[VF_TILE_WIDTH];
    _Alignas(64) float quat_w[VF_TILE_WIDTH];

    /* Resources */
    _Alignas(64) float stamina[VF_TILE_WIDTH];
    _Alignas(64) float stamina_max[VF_TILE_WIDTH];
    _Alignas(64) float stamina_regen[VF_TILE_WIDTH];
    _Alignas(64) float mana[VF_TILE_WIDTH];
    _Alignas(64) float mana_max[VF_TILE_WIDTH];
    _Alignas(64) float mana_regen[VF_TILE_WIDTH];
    _Alignas(64) float poise[VF_TILE_WIDTH];
    _Alignas(64) float poise_max[VF_TILE_WIDTH];

    /* 8 Universal Status Channels [channel][lane] */
    _Alignas(64) float    channels[VF_CH_COUNT][VF_TILE_WIDTH];
    _Alignas(64) uint16_t active_cure_mask[VF_TILE_WIDTH];
    _Alignas(64) uint16_t buff_count[VF_TILE_WIDTH];

    /* Per-zone armor durability [zone][lane] */
    _Alignas(64) float armor_durability[VF_MAX_ZONES][VF_TILE_WIDTH];

    /* Sensor & Morale data (for upcoming AI & stealth) */
    _Alignas(64) float vision_range[VF_TILE_WIDTH];
    _Alignas(64) float hearing_sens[VF_TILE_WIDTH];
    _Alignas(64) float noise_emit[VF_TILE_WIDTH];
    _Alignas(64) float morale[VF_TILE_WIDTH];

    /* Combat state & attack phase timers */
    _Alignas(64) uint32_t flags[VF_TILE_WIDTH];
    _Alignas(64) uint16_t weapon_id[VF_TILE_WIDTH];
    _Alignas(64) uint16_t clash_partner[VF_TILE_WIDTH];
    _Alignas(64) uint16_t atk_timer[VF_TILE_WIDTH];
    uint8_t               atk_phase[VF_TILE_WIDTH];     /* VF_ATK_* */
    uint8_t               attack_sector[VF_TILE_WIDTH];
    uint8_t               block_sector[VF_TILE_WIDTH];
    uint8_t               move_dir[VF_TILE_WIDTH];
    uint8_t               poison_ticks[VF_TILE_WIDTH];
} vf_combat_tile_t;

typedef struct vf_projectile_pool {
    float    px[VF_MAX_PROJECTILES], py[VF_MAX_PROJECTILES], pz[VF_MAX_PROJECTILES];
    float    vx[VF_MAX_PROJECTILES], vy[VF_MAX_PROJECTILES], vz[VF_MAX_PROJECTILES];
    uint32_t owner_id[VF_MAX_PROJECTILES];
    uint16_t weapon_id[VF_MAX_PROJECTILES];
    uint16_t ttl_ticks[VF_MAX_PROJECTILES];
    uint32_t count;
} vf_projectile_pool_t;

typedef struct vf_buff_timer_node {
    uint32_t entity_id;
    uint8_t  channel;
    uint16_t cure_flags;
    float    delta;
    int32_t  next_in_bucket;
} vf_buff_timer_node_t;

typedef struct vf_timing_wheel {
    int32_t              buckets[VF_WHEEL_SLOTS];
    vf_buff_timer_node_t nodes[VF_MAX_ACTIVE_TIMERS];
    int32_t              perm_head;
    uint32_t             free_head;
    uint32_t             active_count;
} vf_timing_wheel_t;

typedef struct vf_entity_snapshot {
    float    pos_x, pos_y, pos_z;
    float    qx, qy, qz, qw;
    uint32_t flags;
    uint8_t  block_sector;
    uint8_t  move_dir;
    uint16_t _pad;
} vf_entity_snapshot_t;

typedef struct vf_combat_world {
    _Alignas(64) vf_combat_tile_t tiles[VF_MAX_TILES];
    vf_weapon_spec_t              weapons[VF_MAX_WEAPONS];
    vf_armor_spec_t               armors[VF_MAX_ARMORS];
    vf_artifact_spec_t            artifacts[VF_MAX_ARTIFACTS];
    vf_obb_zone_template_t        zones[VF_MAX_ZONES];
    vf_projectile_pool_t          projectiles;
    vf_timing_wheel_t             wheel;
    vf_entity_snapshot_t          history[VF_HISTORY_TICKS][VF_MAX_ENTITIES];
    uint32_t                      entity_count;
    uint32_t                      weapon_count;
    uint32_t                      current_tick;
    vf_simd_backend_t             simd_backend;
} vf_combat_world_t;

typedef struct vf_hit_result {
    uint32_t outcome;
    uint32_t hit_zone;
    float    stamina_delta;
    float    armor_delta;
    float    mana_delta;
} vf_hit_result_t;

struct vf_bit_world;
struct vf_spatial_grid;

vf_simd_backend_t vf_simd_detect(void);
const char       *vf_simd_backend_name(vf_simd_backend_t backend);

void     vf_world_init(vf_combat_world_t *world);
uint32_t vf_entity_spawn(vf_combat_world_t *world,
                         float x, float y, float z,
                         float stamina_max, float mana_max,
                         uint16_t weapon_id, uint32_t initial_flags);
void     vf_entity_equip_armor(vf_combat_world_t *world, uint32_t entity_id, uint16_t armor_id);

uint8_t  vf_quantize_sector(float dx, float dy);
uint8_t  vf_move_to_attack_sector(uint8_t move_dir);
void     vf_quat_rotate_vec3(float qx, float qy, float qz, float qw,
                             float vx, float vy, float vz, int invert,
                             float *ox, float *oy, float *oz);

/* Attack Phase Control (Windup -> Active -> Recovery) */
int      vf_start_attack(vf_combat_world_t *world, uint32_t entity_id, uint8_t move_dir, int insured_rmb);
void     vf_step_combat_phases(vf_combat_world_t *world, float dt);

/* Dispatched Multi-SIMD Resource + 8-Channel Step */
void     vf_step_resources(vf_combat_world_t *world, float dt);
void     vf_step_tile_sse42 (vf_combat_tile_t *t, const float *r_m, const float *c_m, const float *p_dmg, const float *alive_v, float dt);
void     vf_step_tile_avx1  (vf_combat_tile_t *t, const float *r_m, const float *c_m, const float *p_dmg, const float *alive_v, float dt);
void     vf_step_tile_avx2  (vf_combat_tile_t *t, const float *r_m, const float *c_m, const float *p_dmg, const float *alive_v, float dt);
void     vf_step_tile_avx512(vf_combat_tile_t *t, const float *r_m, const float *c_m, const float *p_dmg, const float *alive_v, float dt);

vf_hit_result_t vf_resolve_hit(vf_combat_world_t *world,
                               uint32_t attacker_id,
                               uint32_t defender_id,
                               float ray_ox, float ray_oy, float ray_oz,
                               float ray_dx, float ray_dy, float ray_dz,
                               uint32_t rewind_tick);

uint32_t vf_resolve_fall(vf_combat_world_t *world, uint32_t entity_id, float fall_damage);

/* 8-Channel Status & Cure API */
int      vf_apply_channel_effect(vf_combat_world_t *world, uint32_t entity_id,
                                 uint8_t channel, float delta,
                                 uint16_t duration_ticks, uint16_t cure_flags);
void     vf_cure_status(vf_combat_world_t *world, uint32_t entity_id, uint16_t cure_action_mask);

void     vf_wheel_init(vf_timing_wheel_t *wheel);
void     vf_wheel_step(vf_combat_world_t *world);
int      vf_cast_artifact(vf_combat_world_t *world, uint32_t caster_id,
                          uint32_t target_id, uint16_t artifact_id,
                          float dir_x, float dir_y, float dir_z);

uint32_t vf_spawn_projectile(vf_combat_world_t *world, uint32_t owner_id, uint16_t weapon_id,
                             float ox, float oy, float oz, float dx, float dy, float dz);
uint32_t vf_step_projectiles(vf_combat_world_t *world,
                             const struct vf_bit_world *bw,
                             const struct vf_spatial_grid *grid,
                             float dt);

uint16_t vf_forge_weapon(vf_combat_world_t *world, uint8_t weapon_class, const uint16_t ores[VF_ORE_COUNT], int32_t existing_id);
int      vf_load_presets_json(vf_combat_world_t *world, const char *json_path);

#ifdef __cplusplus
}
#endif

#endif /* VF_COMBAT_H */
