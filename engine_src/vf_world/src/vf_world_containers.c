#include "vf_world_internal.h"

vf_cont_pool_t  g_cont;
vf_chest_anim_t g_chest_anims[VF_CHEST_ANIM_MAX];
uint16_t        g_cont_rt_start = 0u;

const vf_cont_rt_spec_t VF_CONT_RT_SPECS[VF_CONT_RT_COUNT] = {
    /* 13 Core Containers & Workstations */
    { "chest",          VF_CONT_CHEST,       VF_SHAPE_CHEST,       VF_SOUND_WOOD,  27u, 60u, 1141u, 1142u, 1143u, 1143u },
    { "ender_chest",    VF_CONT_ENDER,       VF_SHAPE_CHEST,       VF_SOUND_STONE,  0u, 95u, 1144u, 1145u, 1146u, 1146u },
    { "barrel",         VF_CONT_BARREL,      0u,                   VF_SOUND_WOOD,  27u, 60u, 1147u, 1148u, 1147u, 1149u },
    { "crafting_table", VF_CONT_CRAFTING,    0u,                   VF_SOUND_WOOD,   0u, 60u, 1150u, 1151u, 1152u, 1151u },
    { "furnace",        VF_CONT_FURNACE,     0u,                   VF_SOUND_STONE,  3u, 85u, 1153u, 1155u, 1156u, 1156u },
    { "blast_furnace",  VF_CONT_BLAST,       0u,                   VF_SOUND_STONE,  3u, 90u, 1157u, 1159u, 1160u, 1160u },
    { "smoker",         VF_CONT_SMOKER,      0u,                   VF_SOUND_STONE,  3u, 85u, 1161u, 1163u, 1164u, 1164u },
    { "stonecutter",    VF_CONT_STONECUTTER, VF_SHAPE_STONECUTTER, VF_SOUND_STONE,  0u, 85u, 1165u, 1165u, 1166u, 1167u },
    { "smithing_table", VF_CONT_SMITHING,    0u,                   VF_SOUND_WOOD,   0u, 65u, 1168u, 1169u, 1170u, 1169u },
    { "brewing_stand",  VF_CONT_BREWING,     VF_SHAPE_BREWING,     VF_SOUND_METAL,  5u, 45u, 1172u, 1172u, 1171u, 1171u },
    { "beacon",         VF_CONT_BEACON,      VF_SHAPE_BEACON,      VF_SOUND_GLASS,  0u, 75u, 1173u, 1173u, 1173u, 1173u },
    { "hopper",         VF_CONT_HOPPER,      VF_SHAPE_HOPPER,      VF_SOUND_METAL,  5u, 80u, 1174u, 1174u, 1175u, 1174u },
    { "dispenser",      VF_CONT_DISPENSER,   0u,                   VF_SOUND_STONE,  9u, 85u, 1176u, 1177u, 1178u, 1178u },
    /* 16 Shulker Boxes (sides 1125..1140, tops/bottoms 1181..1196) */
    { "white_shulker_box",      VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1125u, 1125u, 1181u, 1181u },
    { "orange_shulker_box",     VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1126u, 1126u, 1182u, 1182u },
    { "magenta_shulker_box",    VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1127u, 1127u, 1183u, 1183u },
    { "light_blue_shulker_box", VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1128u, 1128u, 1184u, 1184u },
    { "yellow_shulker_box",     VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1129u, 1129u, 1185u, 1185u },
    { "lime_shulker_box",       VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1130u, 1130u, 1186u, 1186u },
    { "pink_shulker_box",       VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1131u, 1131u, 1187u, 1187u },
    { "gray_shulker_box",       VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1132u, 1132u, 1188u, 1188u },
    { "light_gray_shulker_box", VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1133u, 1133u, 1189u, 1189u },
    { "cyan_shulker_box",       VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1134u, 1134u, 1190u, 1190u },
    { "purple_shulker_box",     VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1135u, 1135u, 1191u, 1191u },
    { "blue_shulker_box",       VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1136u, 1136u, 1192u, 1192u },
    { "brown_shulker_box",      VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1137u, 1137u, 1193u, 1193u },
    { "green_shulker_box",      VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1138u, 1138u, 1194u, 1194u },
    { "red_shulker_box",        VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1139u, 1139u, 1195u, 1195u },
    { "black_shulker_box",      VF_CONT_SHULKER, 0u, VF_SOUND_STONE, 27u, 55u, 1140u, 1140u, 1196u, 1196u }
};


static void chest_mark_sec_dirty(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s >= 0) g_secs[s].dirty_mesh = 1;
}

uint8_t chest_is_lid_promoted(int32_t wx, int32_t wy, int32_t wz) {
    for (uint32_t i = 0u; i < VF_CHEST_ANIM_MAX; ++i) {
        if (g_chest_anims[i].active &&
            g_chest_anims[i].wx == wx && g_chest_anims[i].wy == wy && g_chest_anims[i].wz == wz) {
            return 1u;
        }
    }
    return 0u;
}

void chest_cancel_anim_at(int32_t wx, int32_t wy, int32_t wz) {
    for (uint32_t i = 0u; i < VF_CHEST_ANIM_MAX; ++i) {
        if (g_chest_anims[i].active &&
            g_chest_anims[i].wx == wx && g_chest_anims[i].wy == wy && g_chest_anims[i].wz == wz) {
            g_chest_anims[i].active = 0u;
        }
    }
}

void chest_promote_lid(int32_t wx, int32_t wy, int32_t wz, uint8_t facing, uint8_t conn4,
                              uint16_t lid_tex, uint16_t latch_tex, float target_angle,
                              uint8_t render_mode, int8_t pdx, int8_t pdz) {
    int32_t slot = -1;
    for (uint32_t i = 0u; i < VF_CHEST_ANIM_MAX; ++i) {
        if (g_chest_anims[i].active &&
            g_chest_anims[i].wx == wx && g_chest_anims[i].wy == wy && g_chest_anims[i].wz == wz) {
            g_chest_anims[i].target      = target_angle;
            g_chest_anims[i].facing      = facing & 3u;
            g_chest_anims[i].conn4       = conn4;
            g_chest_anims[i].render_mode = render_mode;
            g_chest_anims[i].partner_dx  = pdx;
            g_chest_anims[i].partner_dz  = pdz;
            return;
        }
        if (!g_chest_anims[i].active && slot < 0) slot = (int32_t)i;
    }
    if (slot < 0) slot = 0;
    vf_chest_anim_t *a = &g_chest_anims[slot];
    a->wx = wx; a->wy = wy; a->wz = wz;
    a->angle = 0.0f; a->prev_angle = 0.0f; a->vel = 0.0f; a->target = target_angle;
    a->lid_tex = lid_tex; a->latch_tex = latch_tex;
    a->facing = facing & 3u; a->conn4 = conn4;
    a->render_mode = render_mode; a->partner_dx = pdx; a->partner_dz = pdz;
    a->active = 1u;
    chest_mark_sec_dirty(wx, wy, wz);
}

void step_chest_anims(float dt) {
    for (uint32_t i = 0u; i < VF_CHEST_ANIM_MAX; ++i) {
        vf_chest_anim_t *a = &g_chest_anims[i];
        if (!a->active) continue;
        a->prev_angle = a->angle;
        /* Critically damped spring hinge: snappy open with subtle cushion */
        float k = 68.0f, c = 14.5f;
        float acc = (a->target - a->angle) * k - a->vel * c;
        a->vel   += acc * dt;
        a->angle += a->vel * dt;
        if (a->angle < -1.58f) { a->angle = -1.58f; a->vel = 0.0f; }
        if (a->angle >  0.0f)  { a->angle =  0.0f;  a->vel = 0.0f; }
        if (a->target == 0.0f && fabsf(a->angle) < 0.015f && fabsf(a->vel) < 0.05f) {
            a->active = 0u;
            chest_mark_sec_dirty(a->wx, a->wy, a->wz);
        }
    }
}

#define VF_CONT_RT_COUNT 29u

void cont_wake_nearby_hoppers(int32_t wx, int32_t wy, int32_t wz) {
    static const int8_t D6[6][3] = { {0,-1,0}, {0,1,0}, {1,0,0}, {-1,0,0}, {0,0,1}, {0,0,-1} };
    for (int i = 0; i < 6; ++i) {
        uint16_t nid = vf_cont_hash_find(&g_cont, pack_blk_key(wx + D6[i][0], wy + D6[i][1], wz + D6[i][2]));
        if (nid < VF_CONT_MAX && g_cont.hdrs[nid].type == VF_CONT_HOPPER) {
            vf_cont_wake(&g_cont, nid);
        }
    }
}

void cont_on_mutated(uint16_t cid) {
    if (cid >= VF_CONT_MAX || !(g_cont.hdrs[cid].flags & VF_CONT_F_USED)) return;
    vf_cont_rebuild_masks(&g_cont, cid);
    vf_cont_wake(&g_cont, cid);
    cont_wake_nearby_hoppers(g_cont.wx[cid], g_cont.wy[cid], g_cont.wz[cid]);
    uint16_t pid = g_cont.hdrs[cid].partner_id;
    if (pid != VF_CONT_NONE && pid < VF_CONT_MAX && (g_cont.hdrs[pid].flags & VF_CONT_F_USED)) {
        cont_wake_nearby_hoppers(g_cont.wx[pid], g_cont.wy[pid], g_cont.wz[pid]);
    }
    g_dirty_disk = 1;
}

static uint16_t furn_smelt_result(uint16_t in_id) {
    if (in_id == 0u || in_id >= g_block_def_count) return 0u;
    if (in_id == VF_ST_COBBLE) return VF_ST_STONE;
    if (in_id == VF_ST_STONE)  { uint16_t ss = find_blk_by_name("smooth_stone"); return ss ? ss : VF_ST_STONE; }
    if (in_id == VF_ST_SAND)   { uint16_t gl = find_blk_by_name("glass"); return gl ? gl : find_blk_by_name("glass_pane"); }
    const char *nm = vf_stone_get_block_name(in_id);
    if (!nm) return 0u;
    if (strcmp(nm, "red_sand") == 0) { uint16_t gl = find_blk_by_name("glass"); return gl ? gl : find_blk_by_name("glass_pane"); }
    if (strcmp(nm, "clay") == 0 || strcmp(nm, "dirt") == 0) { uint16_t br = find_blk_by_name("bricks"); return br; }
    if (strstr(nm, "iron_ore") != NULL)   return find_blk_by_name("iron_block");
    if (strstr(nm, "gold_ore") != NULL)   return find_blk_by_name("gold_block");
    if (strstr(nm, "copper_ore") != NULL) return find_blk_by_name("copper_block");
    return 0u;
}

static uint16_t furn_fuel_ticks(uint16_t fuel_id) {
    if (fuel_id == 0u || fuel_id >= g_block_def_count) return 0u;
    const vf_block_def_t *d = &g_block_defs[fuel_id];
    if (d->sound_group == VF_SOUND_WOOD) return 240u; /* ~3.75s = 1.5 items at 64 TPS */
    const char *nm = vf_stone_get_block_name(fuel_id);
    if (!nm) return 0u;
    if (strstr(nm, "coal") != NULL) return 1280u;
    if (strstr(nm, "log") != NULL || strstr(nm, "plank") != NULL || strstr(nm, "wood") != NULL) return 240u;
    return 0u;
}

static int cont_can_accept_item(uint8_t dst_type, uint16_t item_id) {
    if (item_id == 0u || item_id >= g_block_def_count) return 0;
    if (dst_type == VF_CONT_SHULKER && is_shulker_block(item_id)) return 0; /* Hard ban: shulker inside shulker */
    return 1;
}

/* Insert up to max_take items from *src into dst_cid (filtered by allowed_mask). Returns transferred count. */
static uint8_t cont_try_insert_slot(uint16_t dst_cid, uint32_t allowed_mask, vf_inv_slot_t *src, uint8_t max_take) {
    if (dst_cid >= VF_CONT_MAX || !src || src->item_id == 0u || src->count == 0u || max_take == 0u) return 0u;
    vf_container_t *dc = &g_cont.hdrs[dst_cid];
    if (!(dc->flags & VF_CONT_F_USED)) return 0u;
    if (!cont_can_accept_item(dc->type, src->item_id)) return 0u;
    vf_inv_slot_t *dsl = vf_cont_slots_ptr(&g_cont, dst_cid);
    if (!dsl) return 0u;

    uint8_t cap = (is_shulker_block(src->item_id) || src->flags != 0u) ? 1u : 64u;
    uint8_t want = (src->count < max_take) ? src->count : max_take;
    uint8_t moved = 0u;
    uint32_t m = dc->non_full_mask & allowed_mask;

    /* Pass 1: stack onto matching non-full slots (skip if cap == 1) */
    if (cap > 1u) {
        uint32_t m1 = m & dc->non_empty_mask;
        while (m1 && want > 0u) {
            int s = __builtin_ctz(m1);
            m1 &= m1 - 1u;
            if (dsl[s].item_id == src->item_id && dsl[s].flags == src->flags && dsl[s].count < cap) {
                uint8_t space = (uint8_t)(cap - dsl[s].count);
                uint8_t add = (want < space) ? want : space;
                dsl[s].count += add;
                src->count   -= add;
                want         -= add;
                moved        += add;
            }
        }
    }
    /* Pass 2: place into empty slots */
    uint32_t m2 = m & ~dc->non_empty_mask;
    while (m2 && want > 0u) {
        int s = __builtin_ctz(m2);
        m2 &= m2 - 1u;
        uint8_t add = (want < cap) ? want : cap;
        dsl[s].item_id = src->item_id;
        dsl[s].count   = add;
        dsl[s].flags   = src->flags;
        src->count    -= add;
        want          -= add;
        moved         += add;
        if (src->count == 0u) src->flags = 0u; /* Ownership of shulker bag transferred */
    }
    if (src->count == 0u) { src->item_id = 0u; src->flags = 0u; }
    if (moved > 0u) {
        /* Anti-1-tick hopper chain: if inserting into a previously empty hopper, set cooldown=8 */
        if (dc->type == VF_CONT_HOPPER && dc->non_empty_mask == 0u) {
            dc->u.hop.cooldown = 8u;
            dc->u.hop.last_tick_lo = (uint16_t)(g_world_tick & 0xFFFFu);
        }
        cont_on_mutated(dst_cid);
    }
    return moved;
}

static int cont_transfer_one(uint16_t src_cid, uint32_t src_mask, uint16_t dst_cid, uint32_t dst_mask) {
    if (src_cid >= VF_CONT_MAX || dst_cid >= VF_CONT_MAX) return 0;
    vf_container_t *sc = &g_cont.hdrs[src_cid];
    vf_inv_slot_t *ssl = vf_cont_slots_ptr(&g_cont, src_cid);
    if (!ssl) return 0;
    uint32_t m = sc->non_empty_mask & src_mask;
    while (m) {
        int s = __builtin_ctz(m);
        m &= m - 1u;
        if (cont_try_insert_slot(dst_cid, dst_mask, &ssl[s], 1u) > 0u) {
            cont_on_mutated(src_cid);
            return 1;
        }
    }
    return 0;
}

/* Push-model item suction: called by physics item loop when a dropped item sits on/above a hopper */
int cont_try_hopper_pickup_item(int32_t wx, int32_t wy, int32_t wz,
                                       uint16_t item_id, uint8_t count, uint8_t flags, uint8_t *out_left)
{
    uint16_t hid = vf_cont_hash_find(&g_cont, pack_blk_key(wx, wy, wz));
    if (hid >= VF_CONT_MAX || g_cont.hdrs[hid].type != VF_CONT_HOPPER) return 0;
    if (g_vf_hooks.is_rs_powered && g_vf_hooks.is_rs_powered(0u, wx, wy, wz)) return 0;
    vf_inv_slot_t tmp = { item_id, count, flags };
    uint8_t moved = cont_try_insert_slot(hid, 0x1Fu, &tmp, count);
    if (out_left) *out_left = tmp.count;
    return (moved > 0u) ? 1 : 0;
}

void step_containers(void) {
    uint16_t cur_tick_lo = (uint16_t)(g_world_tick & 0xFFFFu);
    /* Iterate backwards so O(1) swap-remove on sleep never skips an active ticker */
    for (int32_t i = (int32_t)g_cont.active_ticker_count - 1; i >= 0; --i) {
        uint16_t cid = g_cont.active_tickers[i];
        if (cid >= VF_CONT_MAX || !(g_cont.hdrs[cid].flags & VF_CONT_F_USED)) {
            vf_cont_sleep(&g_cont, cid);
            continue;
        }
        vf_container_t *c = &g_cont.hdrs[cid];
        if (c->type == VF_CONT_FURNACE || c->type == VF_CONT_BLAST || c->type == VF_CONT_SMOKER) {
            vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
            if (!sl) { vf_cont_sleep(&g_cont, cid); continue; }
            uint16_t cook_max = (c->type == VF_CONT_FURNACE) ? 160u : 80u; /* Blast/Smoker = 2x speed */
            uint16_t res = furn_smelt_result(sl[0].item_id);
            int can_smelt = (res != 0u && sl[0].count > 0u &&
                             (sl[2].count == 0u || (sl[2].item_id == res && sl[2].count < 64u)));
            int was_lit = (c->u.furn.burn > 0u);
            if (c->u.furn.burn > 0u) c->u.furn.burn--;

            if (c->u.furn.burn == 0u && can_smelt && sl[1].count > 0u) {
                uint16_t ft = furn_fuel_ticks(sl[1].item_id);
                if (ft > 0u) {
                    if (c->type != VF_CONT_FURNACE) ft = (uint16_t)(ft >> 1u);
                    c->u.furn.burn     = ft;
                    c->u.furn.burn_max = ft;
                    sl[1].count--;
                    if (sl[1].count == 0u) sl[1].item_id = 0u;
                    cont_on_mutated(cid);
                }
            }
            if (c->u.furn.burn > 0u && can_smelt) {
                c->u.furn.cook++;
                if (c->u.furn.cook >= cook_max) {
                    c->u.furn.cook = 0u;
                    sl[0].count--;
                    if (sl[0].count == 0u) sl[0].item_id = 0u;
                    sl[2].item_id = res;
                    sl[2].count++;
                    cont_on_mutated(cid);
                }
            } else {
                c->u.furn.cook = 0u;
            }
            int now_lit = (c->u.furn.burn > 0u);
            if (now_lit != was_lit) {
                if (now_lit) c->flags |= VF_CONT_F_LIT;
                else         c->flags &= (uint8_t)~VF_CONT_F_LIT;
                int32_t x = g_cont.wx[cid], y = g_cont.wy[cid], z = g_cont.wz[cid];
                uint16_t cell = get_block_world(x, y, z);
                uint8_t nmeta = (uint8_t)((VF_CELL_META(cell) & ~4u) | (now_lit ? 4u : 0u));
                set_block_world(x, y, z, VF_CELL_PACK(VF_CELL_ID(cell), nmeta));
            }
            if (c->u.furn.burn == 0u && !(can_smelt && furn_fuel_ticks(sl[1].item_id) > 0u)) {
                vf_cont_sleep(&g_cont, cid);
            }
        } else if (c->type == VF_CONT_HOPPER) {
            if (g_vf_hooks.is_rs_powered && g_vf_hooks.is_rs_powered(0u, g_cont.wx[cid], g_cont.wy[cid], g_cont.wz[cid])) continue;
            if (c->u.hop.last_tick_lo == cur_tick_lo) continue; /* Anti-1-tick chain */
            if (c->u.hop.cooldown > 0u) {
                c->u.hop.cooldown--;
                continue;
            }
            int32_t hx = g_cont.wx[cid], hy = g_cont.wy[cid], hz = g_cont.wz[cid];
            int moved = 0;

            /* 1. Push out to target container along facing (0:down, 1:+Z, 2:-Z, 3:+X, 4:-X) */
            if (c->non_empty_mask != 0u) {
                static const int8_t HD[5][3] = { {0,-1,0}, {0,0,1}, {0,0,-1}, {1,0,0}, {-1,0,0} };
                uint32_t hf = c->flags & VF_CONT_F_FACING_MASK;
                if (hf > 4u) hf = 0u;
                uint16_t did = vf_cont_hash_find(&g_cont, pack_blk_key(hx + HD[hf][0], hy + HD[hf][1], hz + HD[hf][2]));
                if (did < VF_CONT_MAX) {
                    uint8_t dtype = g_cont.hdrs[did].type;
                    uint32_t dmask = 0x07FFFFFFu;
                    if (dtype == VF_CONT_FURNACE || dtype == VF_CONT_BLAST || dtype == VF_CONT_SMOKER) {
                        dmask = (hf == 0u) ? (1u << 0u) : (1u << 1u); /* Top->input(0), Side->fuel(1) */
                    }
                    if (cont_transfer_one(cid, 0x1Fu, did, dmask)) moved = 1;
                    else if (g_cont.hdrs[did].partner_id != VF_CONT_NONE) {
                        if (cont_transfer_one(cid, 0x1Fu, g_cont.hdrs[did].partner_id, 0x07FFFFFFu)) moved = 1;
                    }
                }
            }
            /* 2. Pull from container directly above (wy + 1) */
            if (c->non_full_mask != 0u) {
                uint16_t sid = vf_cont_hash_find(&g_cont, pack_blk_key(hx, hy + 1, hz));
                if (sid < VF_CONT_MAX) {
                    uint8_t stype = g_cont.hdrs[sid].type;
                    uint32_t smask = 0x07FFFFFFu;
                    if (stype == VF_CONT_FURNACE || stype == VF_CONT_BLAST || stype == VF_CONT_SMOKER) {
                        smask = (1u << 2u); /* Bottom hopper ONLY pulls output slot 2! */
                    }
                    if (cont_transfer_one(sid, smask, cid, 0x1Fu)) moved = 1;
                    else if (g_cont.hdrs[sid].partner_id != VF_CONT_NONE) {
                        if (cont_transfer_one(g_cont.hdrs[sid].partner_id, 0x07FFFFFFu, cid, 0x1Fu)) moved = 1;
                    }
                }
            }
            if (moved) {
                c->u.hop.cooldown = 8u;
                c->u.hop.last_tick_lo = cur_tick_lo;
            } else {
                vf_cont_sleep(&g_cont, cid); /* Zero-cost sleep until neighbor mutates or item lands */
            }
        }
    }
}

