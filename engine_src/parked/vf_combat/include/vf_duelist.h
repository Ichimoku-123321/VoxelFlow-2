#ifndef VF_DUELIST_H
#define VF_DUELIST_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow Test Combat Duelist (Albino C11 Bot with 2x7 Ore Sword)
 * - Synced strictly 1:1 to Minecraft server ticks (safe if TPS drops)
 * - Chooses 8-sector attack direction directly from current movement dir
 * - Move_dir == 0 (stationary) -> overhead attack (sector 0)
 * - Spams attack immediately after 10-tick cooldown
 * ============================================================================ */

#define VF_MAX_DUELISTS 16

enum {
    VF_DUEL_IDLE = 0,
    VF_DUEL_WINDUP,
    VF_DUEL_ACTIVE,
    VF_DUEL_RECOVERY,
    VF_DUEL_COOLDOWN
};

typedef struct vf_duelist {
    uint8_t  active;
    uint8_t  phase;       /* VF_DUEL_* */
    uint8_t  move_dir;    /* 0 = idle, 1..8 = W..DW */
    uint8_t  atk_sector;  /* 0..7 */
    uint16_t timer_ticks;
    uint16_t move_ticks;
    uint32_t rng_state;

    float    anchor_x, anchor_y, anchor_z;
    float    x, y, z;
    float    yaw_deg;
    float    speed_tier;  /* 1.0 = standard MC walk (~4.3 m/s) */
    uint16_t ores[7];     /* {2,2,2,2,2,2,2} */
} vf_duelist_t;

void vf_duelist_clear(void);
int  vf_duelist_spawn(float x, float y, float z, float yaw_deg);
void vf_duelist_tick(float tick_dt, float player_x, float player_z);

const vf_duelist_t *vf_duelist_get_pool(int *out_cap);

#ifdef __cplusplus
}
#endif

#endif /* VF_DUELIST_H */
