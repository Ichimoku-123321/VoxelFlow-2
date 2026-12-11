#include "vf_world_internal.h"

uint16_t           g_flora_rt_start      = 0u;
uint16_t           g_flora_farmland_id   = 0u;
uint16_t           g_flora_tallgrass_id  = 0u;
uint16_t           g_flora_oak_sap_id    = 0u;
uint16_t           g_flora_birch_sap_id  = 0u;
uint16_t           g_flora_spruce_sap_id = 0u;
uint16_t           g_flora_oak_leaf_id   = 0u;
uint16_t           g_flora_birch_leaf_id = 0u;
uint16_t           g_flora_spruce_leaf_id= 0u;
uint16_t           g_flora_oak_log_id    = 0u;
uint16_t           g_flora_birch_log_id  = 0u;
uint16_t           g_flora_spruce_log_id = 0u;
uint16_t           g_flora_wheat_id      = 0u;
uint16_t           g_flora_carrots_id    = 0u;
uint16_t           g_flora_potatoes_id   = 0u;
uint16_t           g_flora_sugarcane_id  = 0u;
uint16_t           g_flora_cactus_id     = 0u;
uint16_t           g_flora_bamboo_id     = 0u;
uint16_t           g_flora_vine_id       = 0u;
vf_footprint_map_t g_footprints;
vf_sapling_heap_t  g_sapling_heap;
uint32_t           g_flora_sec_cursor    = 0u;
vf_flora_inst_t    g_flora_insts[65536];

grav_q_entry_t     g_grav_q[VF_GRAV_Q_CAP];
uint32_t           g_grav_head = 0;
uint32_t           g_grav_tail = 0;

const vf_flora_rt_spec_t VF_FLORA_RT_SPECS[VF_FLORA_RT_COUNT] = {
    /* 0..2: Grass & Fern (Sub-UV 5 blades) */
    { "short_grass",       1200u, 1200u, 1200u, VF_FLORA_KIND_GRASS,   VF_FLORA_TINT_PLAINS, 0u, 0u, VF_CAT_FLORA, 0u,  1u },
    { "tall_grass",        1201u, 1202u, 1201u, VF_FLORA_KIND_GRASS,   VF_FLORA_TINT_PLAINS, 0u, 0u, VF_CAT_FLORA, 0u,  1u },
    { "fern",              1203u, 1203u, 1203u, VF_FLORA_KIND_GRASS,   VF_FLORA_TINT_FERN,   0u, 0u, VF_CAT_FLORA, 0u,  1u },
    /* 3..9: Flowers (Crossed planes) */
    { "dandelion",         1204u, 1204u, 1204u, VF_FLORA_KIND_CROSS,   VF_FLORA_TINT_NONE,   0u, 0u, VF_CAT_FLORA, 0u,  1u },
    { "poppy",             1205u, 1205u, 1205u, VF_FLORA_KIND_CROSS,   VF_FLORA_TINT_NONE,   0u, 0u, VF_CAT_FLORA, 0u,  1u },
    { "blue_orchid",       1206u, 1206u, 1206u, VF_FLORA_KIND_CROSS,   VF_FLORA_TINT_NONE,   0u, 0u, VF_CAT_FLORA, 0u,  1u },
    { "red_tulip",         1207u, 1207u, 1207u, VF_FLORA_KIND_CROSS,   VF_FLORA_TINT_NONE,   0u, 0u, VF_CAT_FLORA, 0u,  1u },
    { "oxeye_daisy",       1208u, 1208u, 1208u, VF_FLORA_KIND_CROSS,   VF_FLORA_TINT_NONE,   0u, 0u, VF_CAT_FLORA, 0u,  1u },
    { "cornflower",        1209u, 1209u, 1209u, VF_FLORA_KIND_CROSS,   VF_FLORA_TINT_NONE,   0u, 0u, VF_CAT_FLORA, 0u,  1u },
    { "lily_of_the_valley",1210u, 1210u, 1210u, VF_FLORA_KIND_CROSS,   VF_FLORA_TINT_NONE,   0u, 0u, VF_CAT_FLORA, 0u,  1u },
    /* 10..11: Mushrooms */
    { "red_mushroom",      1211u, 1211u, 1211u, VF_FLORA_KIND_CROSS,   VF_FLORA_TINT_NONE,   0u, 0u, VF_CAT_FLORA, 0u,  1u },
    { "brown_mushroom",    1212u, 1212u, 1212u, VF_FLORA_KIND_CROSS,   VF_FLORA_TINT_NONE,   0u, 0u, VF_CAT_FLORA, 0u,  1u },
    /* 12..14: Vines, Hanging Moss, Firefly Bush */
    { "vine",              1213u, 1213u, 1213u, VF_FLORA_KIND_VINE,    VF_FLORA_TINT_VINE,   0u, 0u, VF_CAT_FLORA, 0u,  6u },
    { "pale_hanging_moss", 1214u, 1214u, 1214u, VF_FLORA_KIND_HANGING, VF_FLORA_TINT_NONE,   0u, 0u, VF_CAT_FLORA, 0u,  4u },
    { "firefly_bush",      1215u, 1215u, 1215u, VF_FLORA_KIND_CROSS,   VF_FLORA_TINT_NONE,   0u, 0u, VF_CAT_FLORA, 1u,  4u },
    /* 15: Farmland (dry 1216 / moist 1217 via meta bit 0) */
    { "farmland",          1u,    1216u, 1u,    0xFFu,                 VF_FLORA_TINT_NONE,   1u, 1u, VF_CAT_FLORA, 0u, 18u },
    /* 16..18: Crops ('#' 4-plane grid) */
    { "wheat",             1218u, 1225u, 1218u, VF_FLORA_KIND_CROP,    VF_FLORA_TINT_NONE,   7u, 0u, VF_CAT_FLORA, 0u,  1u },
    { "carrots",           1226u, 1229u, 1226u, VF_FLORA_KIND_CROP,    VF_FLORA_TINT_NONE,   3u, 0u, VF_CAT_FLORA, 0u,  1u },
    { "potatoes",          1230u, 1233u, 1230u, VF_FLORA_KIND_CROP,    VF_FLORA_TINT_NONE,   3u, 0u, VF_CAT_FLORA, 0u,  1u },
    /* 19..21: Tall Stalks */
    { "sugar_cane",        1234u, 1234u, 1234u, VF_FLORA_KIND_CROSS,   VF_FLORA_TINT_VINE,   0u, 0u, VF_CAT_FLORA, 0u,  2u },
    { "cactus",            1235u, 1236u, 1236u, 0xFFu,                 VF_FLORA_TINT_NONE,   0u, 1u, VF_CAT_FLORA, 0u, 12u },
    { "bamboo",            1237u, 1237u, 1237u, VF_FLORA_KIND_CROSS,   VF_FLORA_TINT_NONE,   0u, 0u, VF_CAT_FLORA, 0u, 10u },
    /* 22..24: Saplings */
    { "oak_sapling",       1238u, 1238u, 1238u, VF_FLORA_KIND_CROSS,   VF_FLORA_TINT_NONE,   0u, 0u, VF_CAT_FLORA, 0u,  1u },
    { "birch_sapling",     1239u, 1239u, 1239u, VF_FLORA_KIND_CROSS,   VF_FLORA_TINT_NONE,   0u, 0u, VF_CAT_FLORA, 0u,  1u },
    { "spruce_sapling",    1240u, 1240u, 1240u, VF_FLORA_KIND_CROSS,   VF_FLORA_TINT_NONE,   0u, 0u, VF_CAT_FLORA, 0u,  1u },
    /* 25..27: Leaves (pre-tinted solid cubes) */
    { "oak_leaves",        1241u, 1241u, 1241u, 0xFFu,                 VF_FLORA_TINT_NONE,   0u, 1u, VF_CAT_FLORA, 0u,  8u },
    { "birch_leaves",      1242u, 1242u, 1242u, 0xFFu,                 VF_FLORA_TINT_NONE,   0u, 1u, VF_CAT_FLORA, 0u,  8u },
    { "spruce_leaves",     1243u, 1243u, 1243u, 0xFFu,                 VF_FLORA_TINT_NONE,   0u, 1u, VF_CAT_FLORA, 0u,  8u },
    /* 28..30: Tree Logs (solid cubes for procedural oak/birch/spruce trees) */
    { "oak_log_tree",      1244u, 1244u, 1244u, 0xFFu,                 VF_FLORA_TINT_NONE,   0u, 1u, VF_CAT_CUBE,  0u, 45u },
    { "birch_log_tree",    1245u, 1245u, 1245u, 0xFFu,                 VF_FLORA_TINT_NONE,   0u, 1u, VF_CAT_CUBE,  0u, 45u },
    { "spruce_log_tree",   1246u, 1246u, 1246u, 0xFFu,                 VF_FLORA_TINT_NONE,   0u, 1u, VF_CAT_CUBE,  0u, 45u }
};


void enqueue_grav_check(int32_t wx, int32_t wy, int32_t wz, uint8_t delay) {
    uint32_t next = (g_grav_tail + 1u) & VF_GRAV_Q_MASK;
    if (next == g_grav_head) return;
    g_grav_q[g_grav_tail].x = wx;
    g_grav_q[g_grav_tail].y = wy;
    g_grav_q[g_grav_tail].z = wz;
    g_grav_q[g_grav_tail].delay = delay;
    g_grav_tail = next;
}

/* ============================================================================
 * 5/20 FLORA Simulation & GPU Instance Builder
 *  - Single light hook vf_get_flora_light() (fast sky+day/night stub -> 6/20 LIGHT)
 *  - Cached farmland moisture with honest 9x9 alternative-water-source recheck
 *  - Binary min-heap sapling scheduler (strict <= 1 tree/tick cap, lazy pop)
 *  - Time-sliced section growth (<= 2 sections/tick, 600-tick pulse, organic %)
 * ============================================================================ */
uint8_t vf_get_flora_light(int32_t wx, int32_t wy, int32_t wz) {
    /* 6/20 LIGHT: Real sky + artificial light_mask query (crops/saplings grow under torches & lanterns!) */
    int sky_open = 1;
    for (int32_t dy = 1; dy <= 24; ++dy) {
        if (is_world_solid_1bit(wx, wy + dy, wz)) { sky_open = 0; break; }
    }
    uint8_t best = 5u;
    if (sky_open) {
        float day_f = sinf(g_time_u * 6.2831853f);
        best = (day_f >= -0.15f) ? 15u : 5u;
    }
    if (best >= 12u) return best;
    int32_t csx = wx >> 4, csy = wy >> 4, csz = wz >> 4;
    for (int32_t dsy = -1; dsy <= 1; ++dsy) {
        for (int32_t dsz = -1; dsz <= 1; ++dsz) {
            for (int32_t dsx = -1; dsx <= 1; ++dsx) {
                int32_t s = find_slot(csx + dsx, csy + dsy, csz + dsz);
                if (s < 0 || !g_secs[s].light_mask) continue;
                int32_t bx0 = g_secs[s].sx * 16, by0 = g_secs[s].sy * 16, bz0 = g_secs[s].sz * 16;
                for (uint32_t w = 0u; w < 64u; ++w) {
                    uint64_t m = g_secs[s].light_mask[w];
                    while (m) {
                        uint32_t bit = (uint32_t)__builtin_ctzll(m);
                        m &= m - 1ULL;
                        int32_t lx = bx0 + (int32_t)(bit & 15u);
                        int32_t lz = bz0 + (int32_t)(((w & 3u) << 2u) | (bit >> 4u));
                        int32_t ly = by0 + (int32_t)(w >> 2u);
                        int32_t md = abs(lx - wx) + abs(ly - wy) + abs(lz - wz);
                        if (md < 14) {
                            uint8_t lv = (uint8_t)(15 - md);
                            if (lv > best) best = lv;
                        }
                    }
                }
            }
        }
    }
    return best;
}

int is_farmland_hydrated(int32_t fx, int32_t fy, int32_t fz) {
    for (int32_t dy = 0; dy <= 1; ++dy) {
        for (int32_t dz = -4; dz <= 4; ++dz) {
            for (int32_t dx = -4; dx <= 4; ++dx) {
                if (VF_FLUID_TYPE(get_fluid_world(fx + dx, fy + dy, fz + dz)) == VF_FLUID_WATER) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

void update_farmland_moisture_area(int32_t wx, int32_t wy, int32_t wz) {
    if (g_flora_farmland_id == 0u) return;
    for (int32_t dy = -1; dy <= 0; ++dy) {
        for (int32_t dz = -4; dz <= 4; ++dz) {
            for (int32_t dx = -4; dx <= 4; ++dx) {
                int32_t fx = wx + dx, fy = wy + dy, fz = wz + dz;
                uint16_t cell = get_block_world(fx, fy, fz);
                if (VF_CELL_ID(cell) != g_flora_farmland_id) continue;
                uint8_t want = is_farmland_hydrated(fx, fy, fz) ? 1u : 0u;
                if ((VF_CELL_META(cell) & 1u) != want) {
                    set_block_world(fx, fy, fz, VF_CELL_PACK(g_flora_farmland_id, want));
                }
            }
        }
    }
}

static int is_tree_leaf_or_log(uint16_t bid) {
    return (bid == g_flora_oak_leaf_id || bid == g_flora_birch_leaf_id || bid == g_flora_spruce_leaf_id ||
            bid == g_flora_oak_log_id  || bid == g_flora_birch_log_id  || bid == g_flora_spruce_log_id);
}

static int is_tree_replaceable(int32_t wx, int32_t wy, int32_t wz, int allow_wood_leaves) {
    uint16_t bid = VF_CELL_ID(get_block_world(wx, wy, wz));
    if (bid == VF_ST_AIR) return 1;
    if (bid < g_block_def_count && g_block_defs[bid].category == VF_CAT_FLORA &&
        (g_block_defs[bid].flags & VF_BLK_F_CUSTOM_MODEL)) return 1;
    if (allow_wood_leaves && is_tree_leaf_or_log(bid)) return 1;
    return 0;
}

static int try_grow_tree(int32_t wx, int32_t wy, int32_t wz, uint16_t sap_bid) {
    uint32_t h = ((uint32_t)wx * 73856093u) ^ ((uint32_t)wy * 19349663u) ^ ((uint32_t)wz * 83492791u) ^ (uint32_t)g_world_tick;
    if (sap_bid == g_flora_oak_sap_id) {
        int32_t th = 4 + (int32_t)(h % 3u); /* 4..6 */
        /* Oak ignores adjacent logs/leaves so dense plantations grow! */
        for (int32_t dy = 1; dy <= th + 1; ++dy) {
            int32_t r = (dy >= th - 1) ? 1 : 0;
            for (int32_t dz = -r; dz <= r; ++dz)
                for (int32_t dx = -r; dx <= r; ++dx)
                    if (!is_tree_replaceable(wx + dx, wy + dy, wz + dz, 1)) return 0;
        }
        for (int32_t dy = 0; dy < th; ++dy) set_block_world(wx, wy + dy, wz, g_flora_oak_log_id);
        for (int32_t dy = th - 2; dy <= th + 1; ++dy) {
            int32_t r = (dy <= th - 1) ? 2 : 1;
            for (int32_t dz = -r; dz <= r; ++dz) {
                for (int32_t dx = -r; dx <= r; ++dx) {
                    if (dx == 0 && dz == 0 && dy < th) continue;
                    if (abs(dx) == r && abs(dz) == r && (dy == th + 1 || (((h >> (uint32_t)((dx + dz + 8) & 15)) & 1u) != 0u))) continue;
                    if (is_tree_replaceable(wx + dx, wy + dy, wz + dz, 0)) {
                        set_block_world(wx + dx, wy + dy, wz + dz, g_flora_oak_leaf_id);
                    }
                }
            }
        }
        return 1;
    }
    if (sap_bid == g_flora_birch_sap_id) {
        int32_t th = 5 + (int32_t)(h % 3u); /* 5..7 */
        /* Birch requires clear air around trunk & crown */
        for (int32_t dy = 1; dy <= th + 1; ++dy) {
            int32_t r = (dy >= th - 2) ? 2 : 1;
            for (int32_t dz = -r; dz <= r; ++dz)
                for (int32_t dx = -r; dx <= r; ++dx)
                    if (!is_tree_replaceable(wx + dx, wy + dy, wz + dz, 0)) return 0;
        }
        for (int32_t dy = 0; dy < th; ++dy) set_block_world(wx, wy + dy, wz, g_flora_birch_log_id);
        for (int32_t dy = th - 2; dy <= th + 1; ++dy) {
            int32_t r = (dy <= th - 1) ? 2 : 1;
            for (int32_t dz = -r; dz <= r; ++dz) {
                for (int32_t dx = -r; dx <= r; ++dx) {
                    if (dx == 0 && dz == 0 && dy < th) continue;
                    if (abs(dx) == r && abs(dz) == r && (dy >= th || ((h ^ (uint32_t)(dx * 3 + dz)) & 1u))) continue;
                    if (is_tree_replaceable(wx + dx, wy + dy, wz + dz, 0)) {
                        set_block_world(wx + dx, wy + dy, wz + dz, g_flora_birch_leaf_id);
                    }
                }
            }
        }
        return 1;
    }
    if (sap_bid == g_flora_spruce_sap_id) {
        int32_t th = 6 + (int32_t)(h % 3u); /* 6..8 */
        for (int32_t dy = 1; dy <= th + 1; ++dy) {
            int32_t r = (dy >= 2) ? 2 : 1;
            for (int32_t dz = -r; dz <= r; ++dz)
                for (int32_t dx = -r; dx <= r; ++dx)
                    if (!is_tree_replaceable(wx + dx, wy + dy, wz + dz, 0)) return 0;
        }
        for (int32_t dy = 0; dy < th; ++dy) set_block_world(wx, wy + dy, wz, g_flora_spruce_log_id);
        for (int32_t dy = 2; dy <= th + 1; ++dy) {
            int32_t r = (dy == th + 1) ? 0 : ((dy == th || dy == th - 2) ? 1 : ((dy % 2 == 0) ? 2 : 1));
            for (int32_t dz = -r; dz <= r; ++dz) {
                for (int32_t dx = -r; dx <= r; ++dx) {
                    if (dx == 0 && dz == 0 && dy < th) continue;
                    if (r == 2 && abs(dx) == 2 && abs(dz) == 2) continue;
                    if (is_tree_replaceable(wx + dx, wy + dy, wz + dz, 0)) {
                        set_block_world(wx + dx, wy + dy, wz + dz, g_flora_spruce_leaf_id);
                    }
                }
            }
        }
        return 1;
    }
    return 0;
}

void step_flora_simulation(void) {
    /* 1. Binary min-heap sapling scheduler: O(1) peek, strict <= 1 tree/tick cap */
    uint32_t skipped = 0u;
    while (g_sapling_heap.count > 0u && g_sapling_heap.nodes[0].grow_at_tick <= g_world_tick && skipped < 16u) {
        vf_sapling_node_t n;
        if (!vf_sapling_heap_pop(&g_sapling_heap, &n)) break;
        /* Lazy validation: broken or unloaded saplings are silently dropped */
        if (find_slot(n.wx >> 4, n.wy >> 4, n.wz >> 4) < 0) { skipped++; continue; }
        uint16_t cur = VF_CELL_ID(get_block_world(n.wx, n.wy, n.wz));
        if (cur != n.bid) { skipped++; continue; }
        if (vf_get_flora_light(n.wx, n.wy, n.wz) >= 9u && try_grow_tree(n.wx, n.wy, n.wz, n.bid)) {
            break; /* Strict cap: <= 1 tree per tick eliminates lag spikes! */
        }
        /* Deferred retry (+1200 ticks = 20s) so dark/blocked root never stalls the queue */
        vf_sapling_heap_push(&g_sapling_heap, g_world_tick + 1200ULL, n.wx, n.wy, n.wz, n.bid);
        skipped++;
    }

    /* 2. Time-sliced section growth (<= 2 sections/tick, 600-tick pulse, organic probability) */
    if (g_sec_cnt == 0u) return;
    uint32_t scanned = 0u;
    uint32_t grown_secs = 0u;
    while (scanned < g_sec_cnt && grown_secs < 2u) {
        if (g_flora_sec_cursor >= g_sec_cnt) g_flora_sec_cursor = 0u;
        stone_sec_t *sec = &g_secs[g_flora_sec_cursor++];
        scanned++;
        if (!sec->flora_mask) continue;
        if (g_world_tick < sec->last_growth_tick + 600ULL) continue;
        sec->last_growth_tick = g_world_tick;
        grown_secs++;

        int32_t bx0 = sec->sx * 16, by0 = sec->sy * 16, bz0 = sec->sz * 16;
        for (uint32_t w = 0u; w < 64u; ++w) {
            uint64_t bits = sec->flora_mask[w];
            while (bits) {
                uint32_t bit = (uint32_t)__builtin_ctzll(bits);
                bits &= bits - 1ULL;
                uint32_t lx = bit & 15u;
                uint32_t lz = ((w & 3u) << 2u) | (bit >> 4u);
                uint32_t ly = w >> 2u;
                int32_t wx = bx0 + (int32_t)lx, wy = by0 + (int32_t)ly, wz = bz0 + (int32_t)lz;
                uint16_t cell = sec_read_blk(sec, (ly << 8u) | (lz << 4u) | lx);
                uint16_t bid  = VF_CELL_ID(cell);
                uint8_t  meta = VF_CELL_META(cell);
                uint32_t rnd  = ((uint32_t)wx * 73856093u) ^ ((uint32_t)wy * 19349663u) ^
                                ((uint32_t)wz * 83492791u) ^ ((uint32_t)g_world_tick * 2654435761u);
                uint32_t pct  = rnd % 100u;

                /* Crops: wheat (0..7), carrots (0..3), potatoes (0..3) */
                if (bid == g_flora_wheat_id || bid == g_flora_carrots_id || bid == g_flora_potatoes_id) {
                    uint8_t max_st = (bid == g_flora_wheat_id) ? 7u : 3u;
                    if (meta >= max_st) continue;
                    if (vf_get_flora_light(wx, wy, wz) < 9u) continue;
                    uint16_t below = get_block_world(wx, wy - 1, wz);
                    int moist = (VF_CELL_ID(below) == g_flora_farmland_id && (VF_CELL_META(below) & 1u) != 0u);
                    if (pct < (moist ? 60u : 25u)) {
                        set_block_world(wx, wy, wz, VF_CELL_PACK(bid, (uint8_t)(meta + 1u)));
                    }
                    continue;
                }
                /* Sugar cane & cactus: up to 3 blocks high */
                if (bid == g_flora_sugarcane_id || bid == g_flora_cactus_id) {
                    if (pct >= 30u) continue;
                    if (VF_CELL_ID(get_block_world(wx, wy + 1, wz)) != VF_ST_AIR) continue;
                    int h = 1;
                    while (h < 3 && VF_CELL_ID(get_block_world(wx, wy - h, wz)) == bid) h++;
                    if (h < 3) set_block_world(wx, wy + 1, wz, bid);
                    continue;
                }
                /* Bamboo: up to 10 blocks high */
                if (bid == g_flora_bamboo_id) {
                    if (pct >= 35u) continue;
                    if (VF_CELL_ID(get_block_world(wx, wy + 1, wz)) != VF_ST_AIR) continue;
                    int h = 1;
                    while (h < 10 && VF_CELL_ID(get_block_world(wx, wy - h, wz)) == bid) h++;
                    if (h < 10) set_block_world(wx, wy + 1, wz, bid);
                    continue;
                }
                /* Vine: grows downward up to 8 blocks */
                if (bid == g_flora_vine_id) {
                    if (pct >= 25u) continue;
                    if (VF_CELL_ID(get_block_world(wx, wy - 1, wz)) != VF_ST_AIR) continue;
                    int h = 1;
                    while (h < 8 && VF_CELL_ID(get_block_world(wx, wy + h, wz)) == bid) h++;
                    if (h < 8) set_block_world(wx, wy - 1, wz, VF_CELL_PACK(bid, meta ? meta : 1u));
                    continue;
                }
            }
        }
    }
}

uint32_t build_flora_instances(vf_flora_inst_t *out, uint32_t max_cnts, const float cam[3]) {
    uint32_t cnt = 0u;
    for (uint32_t i = 0u; i < g_sec_cnt && cnt < max_cnts; ++i) {
        const stone_sec_t *sec = &g_secs[i];
        if (!sec->flora_mask) continue;
        float scx = (float)(sec->sx * 16 + 8) - cam[0];
        float scy = (float)(sec->sy * 16 + 8) - cam[1];
        float scz = (float)(sec->sz * 16 + 8) - cam[2];
        if (scx * scx + scy * scy + scz * scz > 74.0f * 74.0f) continue;

        for (uint32_t w = 0u; w < 64u && cnt < max_cnts; ++w) {
            uint64_t bits = sec->flora_mask[w];
            while (bits && cnt < max_cnts) {
                uint32_t bit = (uint32_t)__builtin_ctzll(bits);
                bits &= bits - 1ULL;
                uint32_t lx = bit & 15u;
                uint32_t lz = ((w & 3u) << 2u) | (bit >> 4u);
                uint32_t ly = w >> 2u;
                uint16_t cell = sec_read_blk(sec, (ly << 8u) | (lz << 4u) | lx);
                uint16_t bid  = VF_CELL_ID(cell);
                uint8_t  meta = VF_CELL_META(cell);
                const vf_flora_rt_spec_t *sp = get_flora_spec(bid);
                if (!sp || sp->is_cube) continue;
                uint32_t tex = sp->tex_side;
                if (bid == g_flora_tallgrass_id && (meta & 1u)) {
                    tex = sp->tex_top; /* 1202 = tall_grass_top */
                } else if (sp->max_stage > 0u) {
                    uint8_t st = (meta <= sp->max_stage) ? meta : sp->max_stage;
                    tex = (uint32_t)sp->tex_side + (uint32_t)st;
                }
                out[cnt++] = vf_pack_flora_inst(lx, ly, lz, sp->flora_kind, tex, sp->tint_id, i, meta);
            }
        }
    }
    return cnt;
}


void step_fluid_physics(int jump_up, int is_fly) {
    for (uint32_t id = 0u; id < g_phys.body_count; ++id) {
        vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
        uint32_t ln = id & 7u;
        if (!(t->flags[ln] & VF_PHYS_FLAG_ACTIVE)) continue;
        if (id == 0u && is_fly) continue;

        int32_t bx = (int32_t)floorf(t->px[ln]);
        int32_t by = (int32_t)floorf(t->py[ln] + 0.25f);
        int32_t bz = (int32_t)floorf(t->pz[ln]);
        uint8_t fl = get_fluid_world(bx, by, bz);
        uint32_t fty = VF_FLUID_TYPE(fl);

        if (fty == VF_FLUID_WATER) {
            /* Compute branchless-style horizontal flow gradient from 4 neighbors */
            int32_t clvl = (int32_t)(VF_FLUID_FALL(fl) ? 0u : VF_FLUID_LVL(fl));
            static const int8_t FD[4][2] = { {1,0}, {-1,0}, {0,1}, {0,-1} };
            float fx = 0.0f, fz = 0.0f;
            for (int d = 0; d < 4; ++d) {
                uint8_t nf = get_fluid_world(bx + FD[d][0], by, bz + FD[d][1]);
                if (VF_FLUID_TYPE(nf) == VF_FLUID_WATER) {
                    int32_t nlvl = (int32_t)(VF_FLUID_FALL(nf) ? 0u : VF_FLUID_LVL(nf));
                    float diff = (float)(nlvl - clvl);
                    fx += (float)FD[d][0] * diff;
                    fz += (float)FD[d][1] * diff;
                }
            }
            float flen = sqrtf(fx * fx + fz * fz);
            if (flen > 0.01f) {
                float push = (id == 0u) ? 0.22f : 0.34f;
                t->vx[ln] += (fx / flen) * push;
                t->vz[ln] += (fz / flen) * push;
            }
            t->vx[ln] *= 0.88f;
            t->vz[ln] *= 0.88f;
            if (id == 0u) {
                if (jump_up) t->vy[ln] = 4.2f;
                else         t->vy[ln] = (t->vy[ln] < -2.2f) ? -2.2f : (t->vy[ln] * 0.86f + 0.14f);
            } else {
                /* Dropped items gently bob & float along water streams into hoppers! */
                t->vy[ln] = t->vy[ln] * 0.80f + 0.32f;
                if (t->vy[ln] > 1.8f) t->vy[ln] = 1.8f;
            }
        } else if (fty == VF_FLUID_LAVA) {
            t->vx[ln] *= 0.62f;
            t->vz[ln] *= 0.62f;
            t->vy[ln] = (id == 0u && jump_up) ? 2.4f : (t->vy[ln] * 0.72f);
            if (t->vy[ln] < -1.4f) t->vy[ln] = -1.4f;
        } else if (g_powder_snow_id > 0u && VF_CELL_ID(get_block_world(bx, by, bz)) == g_powder_snow_id) {
            t->vx[ln] *= 0.65f;
            t->vz[ln] *= 0.65f;
            if (id == 0u && jump_up) t->vy[ln] = 2.6f;
            else if (t->vy[ln] < -1.5f) t->vy[ln] = -1.5f;
        }
    }
}


void step_gravity_queue(void) {
    uint32_t count = (g_grav_tail - g_grav_head) & VF_GRAV_Q_MASK;
    for (uint32_t k = 0; k < count; ++k) {
        grav_q_entry_t e = g_grav_q[g_grav_head];
        g_grav_head = (g_grav_head + 1u) & VF_GRAV_Q_MASK;
        if (e.delay > 1u) {
            enqueue_grav_check(e.x, e.y, e.z, (uint8_t)(e.delay - 1u));
            continue;
        }
        if (!world_has_grav_bit(e.x, e.y, e.z)) continue;
        if (is_world_solid_1bit(e.x, e.y - 1, e.z)) continue;
        uint16_t gblk = get_block_world(e.x, e.y, e.z);
        if (gblk == VF_ST_AIR || gblk >= g_block_def_count) continue;
        set_block_world(e.x, e.y, e.z, VF_ST_AIR);
        uint16_t gtex = g_block_defs[gblk].tex_faces[0];
        uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, gtex,
                                        (float)e.x + 0.5f, (float)e.y, (float)e.z + 0.5f,
                                        0.0f, -0.5f, 0.0f,
                                        0.48f, 0.96f, 20.0f, 0.05f, 0.9f, 50.0f, -1.0f,
                                        VF_PHYS_FLAG_GRAVITY | VF_PHYS_FLAG_BAKE_ON_REST);
        if (bid != UINT32_MAX) {
            g_phys.tiles[bid >> 3u].item_id[bid & 7u]    = gblk;
            g_phys.tiles[bid >> 3u].item_count[bid & 7u] = 1u;
            g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.85f;
        }
    }
}

void step_fluids(uint32_t target_type) {
    /* Bitmask-driven DOD fluid step: skips dry & calm sections in 1 check, hard budget 4096/tick */
    static const int8_t HD[4][2] = { {1,0}, {-1,0}, {0,1}, {0,-1} };
    uint32_t step_drop = (target_type == VF_FLUID_WATER) ? 1u : 2u;
    uint32_t budget = 4096u;

    for (uint32_t s = 0; s < g_sec_cnt && budget > 0u; ++s) {
        stone_sec_t *sec = &g_secs[s];
        if (!sec->active_fluid || !sec->fluid_lvl) continue;
        int32_t bx0 = sec->sx * 16, by0 = sec->sy * 16, bz0 = sec->sz * 16;

        for (int w = 0; w < 64 && budget > 0u; ++w) {
            uint64_t mask = sec->active_fluid[w];
            if (!mask) continue;
            uint64_t keep_other = 0ULL;
            while (mask && budget > 0u) {
                int bit = __builtin_ctzll(mask);
                mask &= mask - 1ULL;
                int y = w >> 2, z = ((w & 3) << 2) | (bit >> 4), x = bit & 15;
                uint32_t idx = ((uint32_t)y << 8u) | ((uint32_t)z << 4u) | (uint32_t)x;
                uint8_t cur = sec->fluid_lvl[idx];
                uint32_t cty = VF_FLUID_TYPE(cur);
                if (cty == VF_FLUID_NONE) continue;
                if (cty != target_type) { keep_other |= (1ULL << bit); continue; }
                budget--;

                int32_t wx = bx0 + x, wy = by0 + y, wz = bz0 + z;
                uint32_t clvl  = VF_FLUID_LVL(cur);
                uint32_t cfall = VF_FLUID_FALL(cur);

                /* 1. Recompute non-source level from neighbors (decay or infinite water source) */
                if (clvl > 0u || cfall == 1u) {
                    uint8_t up = get_fluid_world(wx, wy + 1, wz);
                    if (VF_FLUID_TYPE(up) == target_type) {
                        uint8_t nv = VF_FLUID_PACK(target_type, 0u, 1u);
                        if (nv != cur) set_fluid_world(wx, wy, wz, nv, 1);
                        clvl = 0u; cfall = 1u;
                    } else {
                        uint32_t best = 99u;
                        uint32_t src_cnt = 0u;
                        for (int d = 0; d < 4; ++d) {
                            uint8_t nf = get_fluid_world(wx + HD[d][0], wy, wz + HD[d][1]);
                            if (VF_FLUID_TYPE(nf) == target_type) {
                                uint32_t nl = VF_FLUID_LVL(nf);
                                if (nl == 0u && VF_FLUID_FALL(nf) == 0u) src_cnt++;
                                if (nl < best) best = nl;
                            }
                        }
                        if (target_type == VF_FLUID_WATER && src_cnt >= 2u &&
                            (is_world_solid_1bit(wx, wy - 1, wz) ||
                             (VF_FLUID_TYPE(get_fluid_world(wx, wy - 1, wz)) == VF_FLUID_WATER &&
                              VF_FLUID_LVL(get_fluid_world(wx, wy - 1, wz)) == 0u))) {
                            /* Vanilla infinite water source */
                            set_fluid_world(wx, wy, wz, VF_FLUID_PACK(VF_FLUID_WATER, 0u, 0u), 1);
                            clvl = 0u; cfall = 0u;
                        } else if (best + step_drop > 7u) {
                            set_fluid_world(wx, wy, wz, 0u, 1);
                            continue;
                        } else {
                            uint32_t nl = best + step_drop;
                            uint8_t nv = VF_FLUID_PACK(target_type, nl, 0u);
                            if (nv != cur) set_fluid_world(wx, wy, wz, nv, 1);
                            clvl = nl; cfall = 0u;
                        }
                    }
                }

                /* 2. Flow downward first (gravity; lava strictly blocked by shapes/chests!) */
                int below_solid = is_world_solid_1bit(wx, wy - 1, wz) || (target_type == VF_FLUID_LAVA && world_has_shape_bit(wx, wy - 1, wz));
                if (!below_solid && wy > -64) {
                    uint8_t bf = get_fluid_world(wx, wy - 1, wz);
                    uint32_t bty = VF_FLUID_TYPE(bf);
                    if (bty == VF_FLUID_NONE) {
                        set_fluid_world(wx, wy - 1, wz, VF_FLUID_PACK(target_type, 0u, 1u), 1);
                    } else if (bty != target_type) {
                        /* Lava flowing down onto water -> Stone; Water flowing down onto lava -> Obsidian/Cobble */
                        if (target_type == VF_FLUID_LAVA && bty == VF_FLUID_WATER) {
                            set_block_world(wx, wy - 1, wz, VF_ST_STONE);
                        } else if (target_type == VF_FLUID_WATER && bty == VF_FLUID_LAVA) {
                            set_block_world(wx, wy - 1, wz, (VF_FLUID_LVL(bf) == 0u && VF_FLUID_FALL(bf) == 0u) ? g_obsidian_blk_id : VF_ST_COBBLE);
                        }
                    }
                }

                /* 3. Spread horizontally if source or resting on solid ground */
                if ((below_solid || (clvl == 0u && cfall == 0u)) && clvl + step_drop <= 7u) {
                    uint32_t next_lvl = clvl + step_drop;
                    for (int d = 0; d < 4; ++d) {
                        int32_t nx = wx + HD[d][0], nz = wz + HD[d][1];
                        if (is_world_solid_1bit(nx, wy, nz) || (target_type == VF_FLUID_LAVA && world_has_shape_bit(nx, wy, nz))) continue;
                        uint8_t nf = get_fluid_world(nx, wy, nz);
                        uint32_t nty = VF_FLUID_TYPE(nf);
                        if (nty == VF_FLUID_NONE) {
                            set_fluid_world(nx, wy, nz, VF_FLUID_PACK(target_type, next_lvl, 0u), 1);
                        } else if (nty == target_type) {
                            if (VF_FLUID_FALL(nf) == 0u && VF_FLUID_LVL(nf) > next_lvl) {
                                set_fluid_world(nx, wy, nz, VF_FLUID_PACK(target_type, next_lvl, 0u), 1);
                            }
                        } else {
                            /* Horizontal Water + Lava interaction */
                            if (target_type == VF_FLUID_WATER && nty == VF_FLUID_LAVA) {
                                set_block_world(nx, wy, nz, (VF_FLUID_LVL(nf) == 0u && VF_FLUID_FALL(nf) == 0u) ? g_obsidian_blk_id : VF_ST_COBBLE);
                            } else if (target_type == VF_FLUID_LAVA && nty == VF_FLUID_WATER) {
                                set_block_world(nx, wy, nz, VF_ST_COBBLE);
                            }
                        }
                    }
                }
            }
            sec->active_fluid[w] = mask | keep_other;
        }
    }

    /* Merge double-buffered next_fluid -> active_fluid */
    for (uint32_t s = 0; s < g_sec_cnt; ++s) {
        stone_sec_t *sec = &g_secs[s];
        if (!sec->next_fluid || !sec->active_fluid) continue;
        for (int w = 0; w < 64; ++w) {
            if (sec->next_fluid[w]) {
                sec->active_fluid[w] |= sec->next_fluid[w];
                sec->next_fluid[w] = 0ULL;
            }
        }
    }
}


