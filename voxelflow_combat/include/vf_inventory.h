#ifndef VF_INVENTORY_H
#define VF_INVENTORY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow C11 Combat Inventory & Ground Item Pool (Zero Vanilla ItemStack)
 * - 3 Equipment Slots: [0] Melee Only, [1] Ranged Only, [2] Universal (Any)
 * - 256-item Ground Pool with fast gravity & auto-sleep on ground
 * - Combat Mode flag toggled by Right Alt
 * ============================================================================ */

#define VF_EQUIP_SLOT_MELEE_ONLY 0
#define VF_EQUIP_SLOT_RANGED     1
#define VF_EQUIP_SLOT_ANY        2
#define VF_EQUIP_SLOT_COUNT      3

#define VF_MAX_GROUND_ITEMS      256
#define VF_WEAPON_NAME_MAX       96

typedef struct vf_c_weapon_item {
    uint8_t  occupied;
    uint8_t  weapon_class; /* 0..5 melee, >=6 ranged */
    uint8_t  is_ranged;
    uint8_t  _pad;
    uint16_t ores[7];
    uint32_t content_hash;
    char     custom_name[VF_WEAPON_NAME_MAX];
} vf_c_weapon_item_t;

typedef struct vf_ground_item {
    uint8_t            active;
    uint8_t            sleeping;
    uint8_t            _pad[2];
    float              x, y, z;
    float              vx, vy, vz;
    float              yaw_deg;
    float              ground_y;
    vf_c_weapon_item_t item;
} vf_ground_item_t;

void vf_inv_init(void);
void vf_inv_set_combat_mode(int enabled);
int  vf_inv_toggle_combat_mode(void);
int  vf_inv_is_combat_mode(void);

int  vf_inv_select_slot(int slot_idx);
int  vf_inv_get_active_slot(void);
int  vf_inv_swap_slots(int a, int b);

/* Spawns forged weapon directly into suitable free C11 slot (or drops displaced item on ground) */
int  vf_inv_spawn_from_forge(int weapon_class, const uint16_t ores[7], const char *name,
                             float px, float py, float pz, float yaw_deg);

/* Drops active slot weapon onto the ground in front of player (G) */
int  vf_inv_drop_active(float px, float py, float pz, float yaw_deg);

/* Picks up nearest ground item within 2.8m into a valid slot (F) */
int  vf_inv_pickup_nearest(float px, float py, float pz);

/* Steps falling ground items and sleeps them on contact */
void vf_inv_step_ground(float dt);

const vf_c_weapon_item_t *vf_inv_get_slot(int slot_idx);
const vf_ground_item_t   *vf_inv_get_ground_pool(int *out_capacity);
int                       vf_inv_get_ground_count(void);

/* Pure C11 binary persistence (zero Java NBT!) */
int vf_inv_save(const char *path);
int vf_inv_load(const char *path);

#ifdef __cplusplus
}
#endif

#endif /* VF_INVENTORY_H */
