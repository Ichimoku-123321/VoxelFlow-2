#include "vf_inventory.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define VF_DEG2RAD 0.017453292519943295f

static vf_c_weapon_item_t g_slots[VF_EQUIP_SLOT_COUNT];
static vf_ground_item_t   g_ground[VF_MAX_GROUND_ITEMS];
static int g_inv_inited   = 0;
static int g_combat_mode  = 0;
static int g_active_slot  = 0;

static uint32_t hash_weapon(int cls, const uint16_t ores[7]) {
    uint32_t h = 2166136261u ^ (uint32_t)cls;
    for (int i = 0; i < 7; ++i) {
        h = (h ^ (uint32_t)ores[i]) * 16777619u;
    }
    return h;
}

static void copy_name(char dst[VF_WEAPON_NAME_MAX], const char *src, int cls) {
    static const char *DEF_NAMES[6] = { "Меч", "Щит", "Копьё", "Топор", "Катана", "Молот" };
    const char *use = (src && src[0]) ? src : ((cls >= 0 && cls < 6) ? DEF_NAMES[cls] : "Оружие");
    strncpy(dst, use, VF_WEAPON_NAME_MAX - 1);
    dst[VF_WEAPON_NAME_MAX - 1] = '\0';
}

static int slot_accepts(int slot_idx, int is_ranged) {
    if (slot_idx == VF_EQUIP_SLOT_MELEE_ONLY) return !is_ranged;
    if (slot_idx == VF_EQUIP_SLOT_RANGED)     return is_ranged != 0;
    if (slot_idx == VF_EQUIP_SLOT_ANY)        return 1;
    return 0;
}

static int spawn_on_ground(const vf_c_weapon_item_t *item, float px, float py, float pz, float yaw_deg) {
    for (int i = 0; i < VF_MAX_GROUND_ITEMS; ++i) {
        if (!g_ground[i].active) {
            float rad = yaw_deg * VF_DEG2RAD;
            float fwd_x = -sinf(rad), fwd_z = cosf(rad);
            g_ground[i].active   = 1;
            g_ground[i].sleeping = 0;
            g_ground[i].x        = px + fwd_x * 0.85f;
            g_ground[i].y        = py + 1.15f;
            g_ground[i].z        = pz + fwd_z * 0.85f;
            g_ground[i].vx       = fwd_x * 2.2f;
            g_ground[i].vy       = 1.2f;
            g_ground[i].vz       = fwd_z * 2.2f;
            g_ground[i].yaw_deg  = yaw_deg;
            g_ground[i].ground_y = py;
            g_ground[i].item     = *item;
            return i;
        }
    }
    return -1;
}

void vf_inv_init(void) {
    if (!g_inv_inited) {
        memset(g_slots, 0, sizeof(g_slots));
        memset(g_ground, 0, sizeof(g_ground));
        g_combat_mode = 0;
        g_active_slot = 0;
        g_inv_inited = 1;
    }
}

void vf_inv_set_combat_mode(int enabled) {
    vf_inv_init();
    g_combat_mode = enabled ? 1 : 0;
}

int vf_inv_toggle_combat_mode(void) {
    vf_inv_init();
    g_combat_mode = !g_combat_mode;
    return g_combat_mode;
}

int vf_inv_is_combat_mode(void) {
    vf_inv_init();
    return g_combat_mode;
}

int vf_inv_select_slot(int slot_idx) {
    vf_inv_init();
    if (slot_idx >= 0 && slot_idx < VF_EQUIP_SLOT_COUNT) {
        g_active_slot = slot_idx;
    }
    return g_active_slot;
}


int vf_inv_swap_slots(int a, int b) {
    vf_inv_init();
    if (a < 0 || a >= VF_EQUIP_SLOT_COUNT || b < 0 || b >= VF_EQUIP_SLOT_COUNT || a == b) return -1;
    /* Respect slot type rules: [0]=melee, [1]=ranged, [2]=any */
    if (g_slots[a].occupied && !slot_accepts(b, g_slots[a].is_ranged)) return -2;
    if (g_slots[b].occupied && !slot_accepts(a, g_slots[b].is_ranged)) return -2;
    vf_c_weapon_item_t tmp = g_slots[a];
    g_slots[a] = g_slots[b];
    g_slots[b] = tmp;
    return 0;
}

int vf_inv_get_active_slot(void) {
    vf_inv_init();
    return g_active_slot;
}

int vf_inv_spawn_from_forge(int weapon_class, const uint16_t ores[7], const char *name,
                             float px, float py, float pz, float yaw_deg)
{
    vf_inv_init();
    int is_ranged = (weapon_class >= 6) ? 1 : 0;

    vf_c_weapon_item_t item;
    memset(&item, 0, sizeof(item));
    item.occupied     = 1;
    item.weapon_class = (uint8_t)weapon_class;
    item.is_ranged    = (uint8_t)is_ranged;
    if (ores) memcpy(item.ores, ores, sizeof(item.ores));
    item.content_hash = hash_weapon(weapon_class, item.ores);
    copy_name(item.custom_name, name, weapon_class);

    int primary = is_ranged ? VF_EQUIP_SLOT_RANGED : VF_EQUIP_SLOT_MELEE_ONLY;
    if (!g_slots[primary].occupied) {
        g_slots[primary] = item;
        g_active_slot = primary;
        return primary;
    }
    if (!g_slots[VF_EQUIP_SLOT_ANY].occupied) {
        g_slots[VF_EQUIP_SLOT_ANY] = item;
        g_active_slot = VF_EQUIP_SLOT_ANY;
        return VF_EQUIP_SLOT_ANY;
    }

    /* Both compatible slots full -> replace compatible active slot (or primary) and drop old on ground */
    int target = slot_accepts(g_active_slot, is_ranged) ? g_active_slot : primary;
    if (g_slots[target].occupied) {
        spawn_on_ground(&g_slots[target], px, py, pz, yaw_deg);
    }
    g_slots[target] = item;
    g_active_slot = target;
    return target;
}

int vf_inv_drop_active(float px, float py, float pz, float yaw_deg) {
    vf_inv_init();
    if (!g_slots[g_active_slot].occupied) return -1;
    int gi = spawn_on_ground(&g_slots[g_active_slot], px, py, pz, yaw_deg);
    if (gi >= 0) {
        memset(&g_slots[g_active_slot], 0, sizeof(g_slots[g_active_slot]));
    }
    return gi;
}

int vf_inv_pickup_nearest(float px, float py, float pz) {
    vf_inv_init();
    int best = -1;
    float best_d2 = 2.8f * 2.8f;
    for (int i = 0; i < VF_MAX_GROUND_ITEMS; ++i) {
        if (!g_ground[i].active) continue;
        float dx = g_ground[i].x - px;
        float dy = g_ground[i].y - py;
        float dz = g_ground[i].z - pz;
        float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < best_d2) {
            best_d2 = d2;
            best = i;
        }
    }
    if (best < 0) return -1;

    int is_ranged = g_ground[best].item.is_ranged;
    int primary = is_ranged ? VF_EQUIP_SLOT_RANGED : VF_EQUIP_SLOT_MELEE_ONLY;
    int dst = -1;
    if (!g_slots[primary].occupied) dst = primary;
    else if (!g_slots[VF_EQUIP_SLOT_ANY].occupied) dst = VF_EQUIP_SLOT_ANY;
    else return -2; /* No compatible free slot */

    g_slots[dst] = g_ground[best].item;
    g_active_slot = dst;
    memset(&g_ground[best], 0, sizeof(g_ground[best]));
    return dst;
}

void vf_inv_step_ground(float dt) {
    vf_inv_init();
    if (dt <= 0.0f || dt > 0.1f) dt = 0.016f;
    const float GRAVITY = -36.0f; /* Crisp, fast drop (no vanilla float) */

    for (int i = 0; i < VF_MAX_GROUND_ITEMS; ++i) {
        vf_ground_item_t *g = &g_ground[i];
        if (!g->active || g->sleeping) continue;

        g->vy += GRAVITY * dt;
        g->x  += g->vx * dt;
        g->y  += g->vy * dt;
        g->z  += g->vz * dt;
        g->vx *= 0.90f;
        g->vz *= 0.90f;

        if (g->y <= g->ground_y + 0.04f) {
            g->y = g->ground_y + 0.04f;
            g->vx = 0.0f;
            g->vy = 0.0f;
            g->vz = 0.0f;
            g->sleeping = 1; /* Sleep on ground: zero CPU cost! */
        }
    }
}

const vf_c_weapon_item_t *vf_inv_get_slot(int slot_idx) {
    vf_inv_init();
    if (slot_idx < 0 || slot_idx >= VF_EQUIP_SLOT_COUNT) return NULL;
    return &g_slots[slot_idx];
}

const vf_ground_item_t *vf_inv_get_ground_pool(int *out_capacity) {
    vf_inv_init();
    if (out_capacity) *out_capacity = VF_MAX_GROUND_ITEMS;
    return g_ground;
}

int vf_inv_get_ground_count(void) {
    vf_inv_init();
    int c = 0;
    for (int i = 0; i < VF_MAX_GROUND_ITEMS; ++i) {
        if (g_ground[i].active) c++;
    }
    return c;
}

#define VF_INV_MAGIC 0x56464931u /* 'VFI1' */

typedef struct vf_inv_file_hdr {
    uint32_t magic;
    uint32_t version;
    int32_t  active_slot;
    int32_t  combat_mode;
} vf_inv_file_hdr_t;

int vf_inv_save(const char *path) {
    vf_inv_init();
    if (!path || !path[0]) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) return -2;
    vf_inv_file_hdr_t hdr = { VF_INV_MAGIC, 1u, (int32_t)g_active_slot, (int32_t)g_combat_mode };
    size_t w1 = fwrite(&hdr, sizeof(hdr), 1, f);
    size_t w2 = fwrite(g_slots, sizeof(g_slots), 1, f);
    size_t w3 = fwrite(g_ground, sizeof(g_ground), 1, f);
    fclose(f);
    return (w1 == 1 && w2 == 1 && w3 == 1) ? 0 : -3;
}

int vf_inv_load(const char *path) {
    vf_inv_init();
    if (!path || !path[0]) return -1;
    FILE *f = fopen(path, "rb");
    if (!f) return -2;
    vf_inv_file_hdr_t hdr;
    if (fread(&hdr, sizeof(hdr), 1, f) != 1 || hdr.magic != VF_INV_MAGIC || hdr.version != 1u) {
        fclose(f);
        return -3;
    }
    if (fread(g_slots, sizeof(g_slots), 1, f) != 1 ||
        fread(g_ground, sizeof(g_ground), 1, f) != 1) {
        fclose(f);
        return -4;
    }
    fclose(f);
    g_active_slot = (hdr.active_slot >= 0 && hdr.active_slot < VF_EQUIP_SLOT_COUNT) ? hdr.active_slot : 0;
    g_combat_mode = hdr.combat_mode ? 1 : 0;
    return 0;
}
