#ifndef VF_AI_H
#define VF_AI_H

#include "vf_combat.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow Micro-AI Core — Pure C11 MLP (36 -> 48 -> 32 -> 24 = 16.5 KB L1)
 * - Universal normalized inputs for Melee, Ranged/Firearms, Magic & 8 Channels
 * - Multi-head 24 outputs (simultaneous movement + stance + BDM actions)
 * - Separate-thread pthread Evolution Strategies (ES) trainer + Hall of Fame
 * - High-speed telemetry logger -> SQLite-ready .jsonl export
 * ============================================================================ */

#define VF_AI_IN        36u
#define VF_AI_H1        48u
#define VF_AI_H2        32u
#define VF_AI_OUT       24u

#define VF_AI_W1_SZ     (VF_AI_IN * VF_AI_H1)    /* 1728 */
#define VF_AI_W2_SZ     (VF_AI_H1 * VF_AI_H2)    /* 1536 */
#define VF_AI_W3_SZ     (VF_AI_H2 * VF_AI_OUT)   /* 768  */
#define VF_AI_TOTAL_PARAMS (VF_AI_W1_SZ + VF_AI_H1 + VF_AI_W2_SZ + VF_AI_H2 + VF_AI_W3_SZ + VF_AI_OUT) /* 4128 floats = 16.5 KB */

/* Output indices (0..23) */
enum {
    VF_OUT_MOVE_FWD = 0,    /* [-1..1] Forward / Backward (kite for ranged!) */
    VF_OUT_MOVE_STRAFE = 1, /* [-1..1] Left / Right */
    VF_OUT_JUMP_DODGE = 2,  /* >0: Jump / Dodge 9th line */
    VF_OUT_SPRINT = 3,      /* >0: Sprint */
    VF_OUT_CROUCH_ROLL = 4, /* >0: Crouch 'C' / Roll (extinguish fire!) */
    /* 5..12: 8 Radial Block/Aim Sectors */
    VF_OUT_SEC0 = 5,
    /* 13..20: Combat & Magic Actions */
    VF_OUT_MELEE_ATK = 13,
    VF_OUT_MELEE_INSURED = 14,
    VF_OUT_BLOCK_RMB = 15,
    VF_OUT_FIRE_RANGED = 16,
    VF_OUT_CAST_SELF_BUFF = 17,
    VF_OUT_CAST_OFFENSE = 18,
    VF_OUT_CALL_HELP = 19,
    VF_OUT_FLEE = 20,
    /* 21..23: Reserved tactical signals (flank / structure focus / stand drag) */
    VF_OUT_FLANK_BACK = 21,
    VF_OUT_TARGET_STRUCT = 22,
    VF_OUT_DRAG_BODY = 23
};

typedef struct vf_ai_brain {
    _Alignas(64) float params[VF_AI_TOTAL_PARAMS];
} vf_ai_brain_t;

typedef struct vf_ai_decision {
    int8_t  move_fwd;       /* -1, 0, +1 */
    int8_t  move_strafe;    /* -1, 0, +1 */
    uint8_t jump_dodge;
    uint8_t sprint;
    uint8_t crouch_roll;
    uint8_t sector;         /* 0..7 */
    uint8_t action_mask;    /* bit0=melee, bit1=insured, bit2=block, bit3=ranged, bit4=buff, bit5=offense, bit6=help, bit7=flee */
} vf_ai_decision_t;

typedef struct vf_ai_train_config {
    uint32_t generations;
    uint32_t population_size;
    uint32_t threads;
    uint32_t ticks_per_bout;
    float    sigma;          /* ES exploration noise */
    float    learning_rate;
    const char *weights_out_path;
    const char *telemetry_jsonl_path;
} vf_ai_train_config_t;

/* Extract 36 normalized inputs for entity `self_id` fighting `target_id` (with skill 0..1 noise) */
void vf_ai_extract_inputs(const vf_combat_world_t *w,
                          uint32_t self_id, uint32_t target_id,
                          float skill, float role_flank, uint32_t *rng,
                          float out_in[VF_AI_IN]);

/* Fast L1-resident forward pass (< 1 us) -> raw 24 outputs + decoded decision */
void vf_ai_forward(const vf_ai_brain_t *brain,
                   const float in[VF_AI_IN],
                   vf_ai_decision_t *out_dec);

/* Binary weight serialization */
int vf_ai_save_weights(const vf_ai_brain_t *brain, const char *path);
int vf_ai_load_weights(vf_ai_brain_t *brain, const char *path);
void vf_ai_init_random(vf_ai_brain_t *brain, uint32_t seed);

/* Multi-threaded Evolution Strategies Self-Play Trainer (runs on separate pthread workers) */
float vf_ai_train_es(vf_ai_brain_t *brain, const vf_ai_train_config_t *cfg);

/* ============================================================================
 * "Главный разум" — Squad Commander AI (Pure C11 DOD)
 * - Binds to strongest living warrior; drops coordination when commander dies
 * - Assigns tactical roles: PRESS_FRONT, FLANK_BACK, RANGED_SUPPORT, DRAG_BODY, CALL_HELP
 * ============================================================================ */

#define VF_SQUAD_MAX_MEMBERS 16u

enum {
    VF_ROLE_NONE = 0,
    VF_ROLE_COMMANDER,
    VF_ROLE_PRESS_FRONT,
    VF_ROLE_FLANK_BACK,
    VF_ROLE_RANGED_SUPPORT,
    VF_ROLE_DRAG_BODY,
    VF_ROLE_CALL_HELP
};

typedef struct vf_squad {
    uint32_t member_ids[VF_SQUAD_MAX_MEMBERS];
    uint8_t  roles[VF_SQUAD_MAX_MEMBERS];
    uint8_t  member_count;
    uint8_t  commander_slot;
    uint8_t  leader_transfers;
    uint8_t  reserved;
    uint16_t disorg_ticks;       /* Confusion window right after commander dies */
    uint16_t pad;
    uint32_t target_id;
    float    coordination;       /* 1.0f with original leader, degrades on transfer */
    float    nest_x, nest_y, nest_z;
} vf_squad_t;

void vf_squad_init(vf_squad_t *sq, uint32_t target_id, float nest_x, float nest_y, float nest_z);
int  vf_squad_add_member(vf_squad_t *sq, uint32_t entity_id);
void vf_squad_step(vf_combat_world_t *w,
                   vf_squad_t *sq,
                   float out_role_flank[VF_SQUAD_MAX_MEMBERS],
                   float out_wp_x[VF_SQUAD_MAX_MEMBERS],
                   float out_wp_z[VF_SQUAD_MAX_MEMBERS]);

#ifdef __cplusplus
}
#endif

#endif /* VF_AI_H */
