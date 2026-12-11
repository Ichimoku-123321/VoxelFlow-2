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
    if (vf_rs_is_powered_at(&g_rs, 0u, wx, wy, wz)) return 0;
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
            if (vf_rs_is_powered_at(&g_rs, 0u, g_cont.wx[cid], g_cont.wy[cid], g_cont.wz[cid])) continue;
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

/* Crafting Table 3x3 basic recipes (evaluated on temp_slots[0..8] -> temp_slots[9]) */
static void cont_eval_crafting(void) {
    vf_inv_slot_t *g = g_cont.temp_slots;
    g[9] = (vf_inv_slot_t){ 0, 0, 0 };
    int non_empty = 0;
    uint16_t first_id = 0u;
    int all_same = 1;
    for (int i = 0; i < 9; ++i) {
        if (g[i].item_id != 0u && g[i].count > 0u) {
            if (first_id == 0u) first_id = g[i].item_id;
            else if (g[i].item_id != first_id) all_same = 0;
            non_empty++;
        }
    }
    if (non_empty == 0 || !all_same) return;
    const char *nm = vf_stone_get_block_name(first_id);
    if (!nm) return;

    /* 1 Log -> 4 Planks */
    if (non_empty == 1 && strstr(nm, "log") != NULL) {
        uint16_t pl = find_blk_by_name(strstr(nm, "spruce") ? "spruce_planks" : "oak_planks");
        if (pl) { g[9] = (vf_inv_slot_t){ pl, 4u, 0u }; return; }
    }
    /* 4 Planks (2x2) -> Crafting Table; 4 Stone (2x2) -> 4 Stone Bricks */
    if (non_empty == 4) {
        int is2x2 = 0;
        for (int r = 0; r < 2; ++r) for (int c = 0; c < 2; ++c) {
            if (g[r*3+c].count && g[r*3+c+1].count && g[(r+1)*3+c].count && g[(r+1)*3+c+1].count) is2x2 = 1;
        }
        if (is2x2) {
            if (strstr(nm, "planks") != NULL) { g[9] = (vf_inv_slot_t){ find_blk_by_name("crafting_table"), 1u, 0u }; return; }
            if (first_id == VF_ST_STONE)      { g[9] = (vf_inv_slot_t){ find_blk_by_name("stone_bricks"), 4u, 0u }; return; }
        }
    }
    /* 3 in a horizontal row -> 6 Slabs */
    if (non_empty == 3) {
        int row3 = (g[0].count && g[1].count && g[2].count) ||
                   (g[3].count && g[4].count && g[5].count) ||
                   (g[6].count && g[7].count && g[8].count);
        if (row3) {
            uint16_t sl = 0u;
            if (strcmp(nm, "oak_planks") == 0)   sl = find_blk_by_name("oak_slab");
            else if (strcmp(nm, "spruce_planks") == 0) sl = find_blk_by_name("spruce_slab");
            else if (first_id == VF_ST_STONE)    sl = find_blk_by_name("stone_slab");
            else if (first_id == VF_ST_COBBLE)   sl = find_blk_by_name("cobblestone_slab");
            else if (strcmp(nm, "stone_bricks") == 0) sl = find_blk_by_name("stone_brick_slab");
            else if (strcmp(nm, "bricks") == 0)  sl = find_blk_by_name("brick_slab");
            if (sl) { g[9] = (vf_inv_slot_t){ sl, 6u, 0u }; return; }
        }
    }
    /* 6 in stair shape -> 4 Stairs; 6 planks in 2x3 -> 2 Trapdoors */
    if (non_empty == 6) {
        int stair_l = (g[0].count && g[3].count && g[4].count && g[6].count && g[7].count && g[8].count) ||
                      (g[2].count && g[4].count && g[5].count && g[6].count && g[7].count && g[8].count);
        if (stair_l) {
            uint16_t st = 0u;
            if (strcmp(nm, "oak_planks") == 0)   st = find_blk_by_name("oak_stairs");
            else if (strcmp(nm, "spruce_planks") == 0) st = find_blk_by_name("spruce_stairs");
            else if (first_id == VF_ST_STONE)    st = find_blk_by_name("stone_stairs");
            else if (first_id == VF_ST_COBBLE)   st = find_blk_by_name("cobblestone_stairs");
            else if (strcmp(nm, "stone_bricks") == 0) st = find_blk_by_name("stone_brick_stairs");
            else if (strcmp(nm, "bricks") == 0)  st = find_blk_by_name("brick_stairs");
            if (st) { g[9] = (vf_inv_slot_t){ st, 4u, 0u }; return; }
        }
        int rect2x3 = (g[0].count && g[1].count && g[2].count && g[3].count && g[4].count && g[5].count) ||
                      (g[3].count && g[4].count && g[5].count && g[6].count && g[7].count && g[8].count);
        if (rect2x3 && strstr(nm, "planks") != NULL) {
            uint16_t td = find_blk_by_name(strstr(nm, "spruce") ? "spruce_trapdoor" : "oak_trapdoor");
            if (td) { g[9] = (vf_inv_slot_t){ td, 2u, 0u }; return; }
        }
    }
    /* 8 ring (center empty) -> Chest (planks) or Furnace (cobble) */
    if (non_empty == 8 && g[4].count == 0u) {
        if (strstr(nm, "planks") != NULL) { g[9] = (vf_inv_slot_t){ find_blk_by_name("chest"), 1u, 0u }; return; }
        if (first_id == VF_ST_COBBLE)     { g[9] = (vf_inv_slot_t){ find_blk_by_name("furnace"), 1u, 0u }; return; }
    }
}

static void cont_eval_stonecutter(uint16_t in_id, uint16_t out[8], uint8_t *out_cnt) {
    *out_cnt = 0u;
    if (in_id == 0u || in_id >= g_block_def_count) return;
    const char *nm = vf_stone_get_block_name(in_id);
    if (!nm) return;
    uint16_t cands[6] = {0};
    int nc = 0;
    if (in_id == VF_ST_STONE) {
        cands[nc++] = find_blk_by_name("stone_slab");
        cands[nc++] = find_blk_by_name("stone_stairs");
        cands[nc++] = find_blk_by_name("stone_bricks");
        cands[nc++] = find_blk_by_name("stone_brick_slab");
        cands[nc++] = find_blk_by_name("stone_brick_stairs");
        cands[nc++] = find_blk_by_name("stone_brick_wall");
    } else if (in_id == VF_ST_COBBLE) {
        cands[nc++] = find_blk_by_name("cobblestone_slab");
        cands[nc++] = find_blk_by_name("cobblestone_stairs");
        cands[nc++] = find_blk_by_name("cobblestone_wall");
    } else if (strcmp(nm, "stone_bricks") == 0) {
        cands[nc++] = find_blk_by_name("stone_brick_slab");
        cands[nc++] = find_blk_by_name("stone_brick_stairs");
        cands[nc++] = find_blk_by_name("stone_brick_wall");
    } else if (strcmp(nm, "bricks") == 0) {
        cands[nc++] = find_blk_by_name("brick_slab");
        cands[nc++] = find_blk_by_name("brick_stairs");
    } else if (strcmp(nm, "oak_planks") == 0) {
        cands[nc++] = find_blk_by_name("oak_slab");
        cands[nc++] = find_blk_by_name("oak_stairs");
        cands[nc++] = find_blk_by_name("oak_fence");
    } else if (strcmp(nm, "spruce_planks") == 0) {
        cands[nc++] = find_blk_by_name("spruce_slab");
        cands[nc++] = find_blk_by_name("spruce_stairs");
        cands[nc++] = find_blk_by_name("spruce_fence");
    }
    for (int i = 0; i < nc && *out_cnt < 8u; ++i) {
        if (cands[i] != 0u) out[(*out_cnt)++] = cands[i];
    }
}

int vf_stone_has_open_container(void) {
    return (g_cont.open_active || g_open_drum >= 0) ? 1 : 0;
}

void vf_stone_close_container(void) {
    g_open_drum = -1;
    if (!g_cont.open_active) return;
    /* Return leftover stateless station slots (Crafting, Stonecutter, Smithing, Beacon) to player inv or drop */
    if (g_cont.open_type == VF_CONT_CRAFTING || g_cont.open_type == VF_CONT_STONECUTTER ||
        g_cont.open_type == VF_CONT_SMITHING || g_cont.open_type == VF_CONT_BEACON) {
        int lim = (g_cont.open_type == VF_CONT_CRAFTING) ? 9
                : ((g_cont.open_type == VF_CONT_SMITHING) ? 3 : 1);
        for (int i = 0; i < lim; ++i) {
            vf_inv_slot_t *s = &g_cont.temp_slots[i];
            if (s->item_id != 0u && s->count > 0u) {
                if (is_shulker_block(s->item_id) || s->flags != 0u) {
                    int placed = 0;
                    for (int k = 0; k < 36; ++k) {
                        if (g_inv[k].count == 0u) { g_inv[k] = *s; placed = 1; break; }
                    }
                    if (!placed) {
                        uint16_t tex = g_block_defs[s->item_id].tex_faces[0];
                        uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex,
                                                        g_phys.tiles[0].px[0], g_phys.tiles[0].py[0] + 1.0f, g_phys.tiles[0].pz[0],
                                                        0.0f, 2.0f, 0.0f, 0.20f, 0.40f, 5.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
                        if (bid != UINT32_MAX) {
                            g_phys.tiles[bid >> 3u].item_id[bid & 7u]    = s->item_id;
                            g_phys.tiles[bid >> 3u].item_count[bid & 7u] = s->flags; /* carry shulker bag_id */
                            g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.40f;
                        }
                    }
                } else {
                    inv_add_item(s->item_id, s->count);
                }
                *s = (vf_inv_slot_t){ 0, 0, 0 };
            }
        }
        g_cont.temp_slots[9] = (vf_inv_slot_t){ 0, 0, 0 };
    }
    for (uint32_t i = 0u; i < VF_CHEST_ANIM_MAX; ++i) {
        if (g_chest_anims[i].active) g_chest_anims[i].target = 0.0f;
    }
    g_cont.open_active  = 0;
    g_cont.open_cont_id = VF_CONT_NONE;
    g_dirty_disk = 1;
}

void vf_stone_get_open_cont_info(vf_open_cont_info_t *out_info, vf_inv_slot_t *out_slots, int max_slots) {
    if (!out_info) return;
    memset(out_info, 0, sizeof(*out_info));
    if (!g_cont.open_active) return;
    out_info->active = 1;
    out_info->type   = g_cont.open_type;
    static const char *const TITLES[15] = {
        "", "СУНДУК", "ЭНДЕР-СУНДУК", "БОЧКА", "ШАЛКЕР-БОКС",
        "ВЕРСТАК", "ПЕЧЬ", "ПЛАВИЛЬНЯ", "КОПТИЛЬНЯ", "КАМНЕРЕЗ",
        "СТОЛ КУЗНЕЦА", "ЗЕЛЬЕВАРКА", "МАЯК", "ВОРОНКА", "РАЗДАТЧИК"
    };
    const char *ttl = (g_cont.open_type < 15u) ? TITLES[g_cont.open_type] : "КОНТЕЙНЕР";

    if (g_cont.open_type == VF_CONT_ENDER) {
        out_info->slot_count = 27u;
        snprintf(out_info->title, sizeof(out_info->title), "%s", ttl);
        if (out_slots) {
            int n = (max_slots < 27) ? max_slots : 27;
            memcpy(out_slots, g_cont.ender_inv, (size_t)n * sizeof(vf_inv_slot_t));
        }
        return;
    }
    if (g_cont.open_type == VF_CONT_CRAFTING) {
        cont_eval_crafting();
        out_info->slot_count = 10u;
        snprintf(out_info->title, sizeof(out_info->title), "%s", ttl);
        if (out_slots) {
            int n = (max_slots < 10) ? max_slots : 10;
            memcpy(out_slots, g_cont.temp_slots, (size_t)n * sizeof(vf_inv_slot_t));
        }
        return;
    }
    if (g_cont.open_type == VF_CONT_STONECUTTER) {
        out_info->slot_count = 1u;
        snprintf(out_info->title, sizeof(out_info->title), "%s", ttl);
        cont_eval_stonecutter(g_cont.temp_slots[0].item_id, out_info->cut_outputs, &out_info->cut_count);
        if (out_slots && max_slots >= 1) out_slots[0] = g_cont.temp_slots[0];
        return;
    }
    if (g_cont.open_type == VF_CONT_SMITHING || g_cont.open_type == VF_CONT_BEACON) {
        uint8_t sc = (g_cont.open_type == VF_CONT_SMITHING) ? 3u : 1u;
        out_info->slot_count = sc;
        snprintf(out_info->title, sizeof(out_info->title), "%s", ttl);
        if (out_slots) {
            int n = (max_slots < (int)sc) ? max_slots : (int)sc;
            memcpy(out_slots, g_cont.temp_slots, (size_t)n * sizeof(vf_inv_slot_t));
        }
        return;
    }

    uint16_t cid = g_cont.open_cont_id;
    if (cid >= VF_CONT_MAX || !(g_cont.hdrs[cid].flags & VF_CONT_F_USED)) {
        g_cont.open_active = 0;
        out_info->active = 0;
        return;
    }
    const vf_container_t *c = &g_cont.hdrs[cid];
    vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
    uint16_t pid = c->partner_id;
    if (c->type == VF_CONT_CHEST && pid != VF_CONT_NONE && pid < VF_CONT_MAX && (g_cont.hdrs[pid].flags & VF_CONT_F_USED)) {
        out_info->slot_count = 54u;
        snprintf(out_info->title, sizeof(out_info->title), "ДВОЙНОЙ СУНДУК");
        vf_inv_slot_t *psl = vf_cont_slots_ptr(&g_cont, pid);
        if (out_slots && sl && psl) {
            int n1 = (max_slots < 27) ? max_slots : 27;
            memcpy(out_slots, sl, (size_t)n1 * sizeof(vf_inv_slot_t));
            if (max_slots > 27) {
                int n2 = (max_slots - 27 < 27) ? (max_slots - 27) : 27;
                memcpy(out_slots + 27, psl, (size_t)n2 * sizeof(vf_inv_slot_t));
            }
        }
    } else {
        out_info->slot_count = c->slot_count;
        snprintf(out_info->title, sizeof(out_info->title), "%s", ttl);
        if (c->type == VF_CONT_FURNACE || c->type == VF_CONT_BLAST || c->type == VF_CONT_SMOKER) {
            out_info->furn_burn     = c->u.furn.burn;
            out_info->furn_burn_max = c->u.furn.burn_max ? c->u.furn.burn_max : 1u;
            out_info->furn_cook     = c->u.furn.cook;
            out_info->furn_cook_max = (c->type == VF_CONT_FURNACE) ? 160u : 80u;
        }
        if (out_slots && sl) {
            int n = (max_slots < (int)c->slot_count) ? max_slots : (int)c->slot_count;
            memcpy(out_slots, sl, (size_t)n * sizeof(vf_inv_slot_t));
        }
    }
}

static vf_inv_slot_t *cont_resolve_open_slot(int idx, uint16_t *out_mut_cid) {
    if (out_mut_cid) *out_mut_cid = VF_CONT_NONE;
    if (!g_cont.open_active || idx < 0) return NULL;
    if (g_cont.open_type == VF_CONT_ENDER) return (idx < 27) ? &g_cont.ender_inv[idx] : NULL;
    if (g_cont.open_type == VF_CONT_CRAFTING) return (idx < 10) ? &g_cont.temp_slots[idx] : NULL;
    if (g_cont.open_type == VF_CONT_STONECUTTER) return (idx == 0) ? &g_cont.temp_slots[0] : NULL;
    if (g_cont.open_type == VF_CONT_SMITHING) return (idx < 3) ? &g_cont.temp_slots[idx] : NULL;
    if (g_cont.open_type == VF_CONT_BEACON) return (idx == 0) ? &g_cont.temp_slots[0] : NULL;
    uint16_t cid = g_cont.open_cont_id;
    if (cid >= VF_CONT_MAX || !(g_cont.hdrs[cid].flags & VF_CONT_F_USED)) return NULL;
    if (idx < (int)g_cont.hdrs[cid].slot_count) {
        if (out_mut_cid) *out_mut_cid = cid;
        vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
        return sl ? &sl[idx] : NULL;
    }
    uint16_t pid = g_cont.hdrs[cid].partner_id;
    if (g_cont.hdrs[cid].type == VF_CONT_CHEST && pid != VF_CONT_NONE && idx >= 27 && idx < 54) {
        if (out_mut_cid) *out_mut_cid = pid;
        vf_inv_slot_t *psl = vf_cont_slots_ptr(&g_cont, pid);
        return psl ? &psl[idx - 27] : NULL;
    }
    return NULL;
}

void vf_stone_cont_click(int cont_slot_idx, int right_click, int shift_down) {
    if (!g_cont.open_active) return;

    /* Special case: Crafting Table output slot 9 */
    if (g_cont.open_type == VF_CONT_CRAFTING && cont_slot_idx == 9) {
        cont_eval_crafting();
        vf_inv_slot_t out = g_cont.temp_slots[9];
        if (out.item_id == 0u || out.count == 0u) return;
        int loops = shift_down ? 64 : 1;
        while (loops-- > 0) {
            cont_eval_crafting();
            out = g_cont.temp_slots[9];
            if (out.item_id == 0u || out.count == 0u) break;
            if (shift_down) {
                inv_add_item(out.item_id, out.count);
            } else {
                if (g_inv_cursor.count == 0u) {
                    g_inv_cursor = out;
                } else if (g_inv_cursor.item_id == out.item_id && g_inv_cursor.flags == 0u &&
                           (uint16_t)g_inv_cursor.count + out.count <= 64u) {
                    g_inv_cursor.count = (uint8_t)(g_inv_cursor.count + out.count);
                } else {
                    break;
                }
            }
            for (int i = 0; i < 9; ++i) {
                if (g_cont.temp_slots[i].count > 0u) {
                    g_cont.temp_slots[i].count--;
                    if (g_cont.temp_slots[i].count == 0u) g_cont.temp_slots[i].item_id = 0u;
                }
            }
        }
        g_dirty_disk = 1;
        return;
    }

    uint16_t mut_cid = VF_CONT_NONE;
    vf_inv_slot_t *s = cont_resolve_open_slot(cont_slot_idx, &mut_cid);
    if (!s) return;

    /* Shift+LMB quick-move from container slot -> player inventory */
    if (shift_down && !right_click && s->item_id != 0u && s->count > 0u) {
        if (is_shulker_block(s->item_id) || s->flags != 0u) {
            for (int i = 0; i < 36; ++i) {
                if (g_inv[i].count == 0u) { g_inv[i] = *s; *s = (vf_inv_slot_t){0,0,0}; break; }
            }
        } else {
            inv_add_item(s->item_id, s->count);
            *s = (vf_inv_slot_t){0,0,0};
        }
        if (mut_cid != VF_CONT_NONE) cont_on_mutated(mut_cid);
        g_dirty_disk = 1;
        return;
    }

    /* Enforce shulker-in-shulker ban on cursor placement */
    if (g_inv_cursor.count > 0u && g_cont.open_type == VF_CONT_SHULKER && is_shulker_block(g_inv_cursor.item_id)) {
        return;
    }
    /* Furnace output slot 2 is take-only */
    int is_furn_out = ((g_cont.open_type == VF_CONT_FURNACE || g_cont.open_type == VF_CONT_BLAST ||
                        g_cont.open_type == VF_CONT_SMOKER) && cont_slot_idx == 2);
    if (is_furn_out && g_inv_cursor.count > 0u) {
        if (s->count > 0u && g_inv_cursor.item_id == s->item_id && g_inv_cursor.flags == 0u &&
            (uint16_t)g_inv_cursor.count + s->count <= 64u) {
            g_inv_cursor.count = (uint8_t)(g_inv_cursor.count + s->count);
            *s = (vf_inv_slot_t){0,0,0};
            if (mut_cid != VF_CONT_NONE) cont_on_mutated(mut_cid);
        }
        return;
    }

    uint8_t cap = (g_inv_cursor.count > 0u && (is_shulker_block(g_inv_cursor.item_id) || g_inv_cursor.flags != 0u)) ? 1u : 64u;
    if (!right_click) {
        if (g_inv_cursor.count == 0u) {
            g_inv_cursor = *s;
            *s = (vf_inv_slot_t){0,0,0};
        } else if (s->count == 0u) {
            *s = g_inv_cursor;
            g_inv_cursor = (vf_inv_slot_t){0,0,0};
        } else if (s->item_id == g_inv_cursor.item_id && s->flags == g_inv_cursor.flags && cap > 1u && s->count < cap) {
            uint8_t space = (uint8_t)(cap - s->count);
            uint8_t mv = (g_inv_cursor.count < space) ? g_inv_cursor.count : space;
            s->count += mv;
            g_inv_cursor.count -= mv;
            if (g_inv_cursor.count == 0u) g_inv_cursor = (vf_inv_slot_t){0,0,0};
        } else {
            vf_inv_slot_t tmp = *s;
            *s = g_inv_cursor;
            g_inv_cursor = tmp;
        }
    } else {
        if (g_inv_cursor.count == 0u && s->count > 0u) {
            uint8_t half = (uint8_t)((s->count + 1u) >> 1u);
            g_inv_cursor.item_id = s->item_id;
            g_inv_cursor.count   = half;
            g_inv_cursor.flags   = s->flags;
            s->count = (uint8_t)(s->count - half);
            if (s->count == 0u) *s = (vf_inv_slot_t){0,0,0};
        } else if (g_inv_cursor.count > 0u) {
            if (s->count == 0u) {
                s->item_id = g_inv_cursor.item_id;
                s->count   = 1u;
                s->flags   = g_inv_cursor.flags;
                g_inv_cursor.count--;
                if (g_inv_cursor.count == 0u) g_inv_cursor = (vf_inv_slot_t){0,0,0};
            } else if (s->item_id == g_inv_cursor.item_id && s->flags == g_inv_cursor.flags && cap > 1u && s->count < cap) {
                s->count++;
                g_inv_cursor.count--;
                if (g_inv_cursor.count == 0u) g_inv_cursor = (vf_inv_slot_t){0,0,0};
            }
        }
    }
    if (mut_cid != VF_CONT_NONE) cont_on_mutated(mut_cid);
    g_dirty_disk = 1;
}

void vf_stone_cont_cut_click(int variant_idx) {
    if (!g_cont.open_active || g_cont.open_type != VF_CONT_STONECUTTER) return;
    vf_inv_slot_t *in = &g_cont.temp_slots[0];
    if (in->item_id == 0u || in->count == 0u) return;
    uint16_t outs[8]; uint8_t oc = 0u;
    cont_eval_stonecutter(in->item_id, outs, &oc);
    if (variant_idx < 0 || variant_idx >= (int)oc) return;
    uint16_t res = outs[variant_idx];
    const vf_block_def_t *rd = &g_block_defs[res];
    uint8_t qty = (rd->category == VF_CAT_SHAPE && rd->orient_mode == VF_SHAPE_SLAB) ? 2u : 1u;
    in->count--;
    if (in->count == 0u) in->item_id = 0u;
    inv_add_item(res, qty);
    g_dirty_disk = 1;
}

void vf_stone_cont_fire_dispenser(void) {
    if (!g_cont.open_active || g_cont.open_type != VF_CONT_DISPENSER) return;
    uint16_t cid = g_cont.open_cont_id;
    if (cid >= VF_CONT_MAX || !(g_cont.hdrs[cid].flags & VF_CONT_F_USED)) return;
    uint32_t m = g_cont.hdrs[cid].non_empty_mask;
    if (!m) return;
    int s = __builtin_ctz(m);
    vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
    if (!sl || sl[s].count == 0u) return;
    uint16_t iid = sl[s].item_id;
    uint8_t  flg = sl[s].flags;
    sl[s].count--;
    if (sl[s].count == 0u) { sl[s].item_id = 0u; sl[s].flags = 0u; }
    cont_on_mutated(cid);

    static const float FD[6][3] = { {0,0,1}, {0,0,-1}, {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0} };
    uint32_t f = g_cont.hdrs[cid].flags & VF_CONT_F_FACING_MASK;
    if (f > 5u) f = 0u;
    float ox = (float)g_cont.wx[cid] + 0.5f + FD[f][0] * 0.72f;
    float oy = (float)g_cont.wy[cid] + 0.5f + FD[f][1] * 0.72f;
    float oz = (float)g_cont.wz[cid] + 0.5f + FD[f][2] * 0.72f;
    uint16_t tex = g_block_defs[iid].tex_faces[0];
    uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex, ox, oy, oz,
                                    FD[f][0] * 8.5f, FD[f][1] * 8.5f + 1.8f, FD[f][2] * 8.5f,
                                    0.20f, 0.40f, 5.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
    if (bid != UINT32_MAX) {
        g_phys.tiles[bid >> 3u].item_id[bid & 7u]    = iid;
        g_phys.tiles[bid >> 3u].item_count[bid & 7u] = is_aux_flagged_item(iid) ? flg : 1u;
        g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.25f;
    }
}


