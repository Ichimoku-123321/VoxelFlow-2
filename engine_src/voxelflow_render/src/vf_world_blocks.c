#include "vf_world_internal.h"
#include "vf_cmd.h"

stone_sec_t            *g_secs = NULL;
int32_t                *g_hash = NULL;
vf_draw_indirect_cmd_t *g_cmds = NULL;
uint32_t                g_sec_cnt = 0;
uint32_t                g_face_cursor = 0;
uint16_t                g_tex[VF_ST_COUNT] = { 0 };
int                     g_inited = 0;
int                     g_dirty_disk = 0;
int                     g_occ_dirty = 1;
char                    g_save_path[512] = "world.vfs";

vf_phys_world_t         g_phys;

vf_block_def_t          g_block_defs[VF_MAX_BLOCK_DEFS];
uint32_t                g_block_def_count = 0;
uint16_t                g_water_blk_id    = 0u;
uint16_t                g_lava_blk_id     = 0u;
uint16_t                g_obsidian_blk_id = 0u;
uint16_t                g_grav_rt_start   = 0u;
uint16_t                g_shape_rt_start  = 0u;

uint16_t                g_light_rt_start  = 0u;
uint16_t                g_light_candle_id = 0u;

uint16_t                g_bucket_rt_start  = 0u;
uint16_t                g_powder_snow_id   = 0u;
uint16_t                g_bucket_empty_id  = 0u;
uint16_t                g_bucket_water_id  = 0u;
uint16_t                g_bucket_lava_id   = 0u;
uint16_t                g_bucket_snow_id   = 0u;
uint16_t                g_bucket_milk_id   = 0u;
uint16_t                g_bucket_mob_start = 0u;
int                     g_dyn_light_shift  = 4;

uint16_t                g_tool_rt_start   = 0u;
uint16_t                g_tool_pick_id    = 0u;
uint16_t                g_tool_axe_id     = 0u;
uint16_t                g_tool_shovel_id  = 0u;
uint16_t                g_tool_hoe_id     = 0u;
uint16_t                g_tool_shears_id  = 0u;
uint16_t                g_tool_brush_id   = 0u;
uint16_t                g_tool_flint_id   = 0u;
uint8_t                 g_block_harvest[VF_MAX_BLOCK_DEFS];
vf_tool_pool_t          g_tool_pool;
vf_tool_tmpl_bank_t     g_tool_bank;
uint8_t                 g_tool_next_alloc = 1u;

const char *const VF_GRAV_RT_NAMES[VF_GRAV_RT_COUNT] = {
    "red_sand", "gravel",
    "white_concrete_powder", "orange_concrete_powder", "magenta_concrete_powder",
    "light_blue_concrete_powder", "yellow_concrete_powder", "lime_concrete_powder",
    "pink_concrete_powder", "gray_concrete_powder", "light_gray_concrete_powder",
    "cyan_concrete_powder", "purple_concrete_powder", "blue_concrete_powder",
    "brown_concrete_powder", "green_concrete_powder", "red_concrete_powder",
    "black_concrete_powder"
};


const vf_shape_rt_spec_t VF_SHAPE_RT_SPECS[VF_SHAPE_RT_COUNT] = {
    /* 7 Slabs (1090..1096) */
    { "oak_slab",          "oak_planks",   VF_SHAPE_SLAB,     VF_SOUND_WOOD,  45u },
    { "spruce_slab",       "spruce_planks",VF_SHAPE_SLAB,     VF_SOUND_WOOD,  45u },
    { "stone_slab",        "stone",        VF_SHAPE_SLAB,     VF_SOUND_STONE, 75u },
    { "cobblestone_slab",  "cobblestone",  VF_SHAPE_SLAB,     VF_SOUND_STONE, 90u },
    { "stone_brick_slab",  "stone_bricks", VF_SHAPE_SLAB,     VF_SOUND_STONE, 75u },
    { "brick_slab",        "bricks",       VF_SHAPE_SLAB,     VF_SOUND_STONE, 80u },
    { "smooth_stone_slab", "smooth_stone", VF_SHAPE_SLAB,     VF_SOUND_STONE, 75u },
    /* 7 Stairs (1097..1103) */
    { "oak_stairs",        NULL,           VF_SHAPE_STAIRS,   VF_SOUND_WOOD,  45u },
    { "spruce_stairs",     NULL,           VF_SHAPE_STAIRS,   VF_SOUND_WOOD,  45u },
    { "stone_stairs",      NULL,           VF_SHAPE_STAIRS,   VF_SOUND_STONE, 75u },
    { "cobblestone_stairs",NULL,           VF_SHAPE_STAIRS,   VF_SOUND_STONE, 90u },
    { "stone_brick_stairs",NULL,           VF_SHAPE_STAIRS,   VF_SOUND_STONE, 75u },
    { "brick_stairs",      NULL,           VF_SHAPE_STAIRS,   VF_SOUND_STONE, 80u },
    { "quartz_stairs",     NULL,           VF_SHAPE_STAIRS,   VF_SOUND_STONE, 60u },
    /* 3 Fences (1104..1106) */
    { "oak_fence",         NULL,           VF_SHAPE_FENCE,    VF_SOUND_WOOD,  45u },
    { "spruce_fence",      NULL,           VF_SHAPE_FENCE,    VF_SOUND_WOOD,  45u },
    { "nether_brick_fence",NULL,           VF_SHAPE_FENCE,    VF_SOUND_STONE, 80u },
    /* 3 Walls (1107..1109) */
    { "cobblestone_wall",       NULL,      VF_SHAPE_WALL,     VF_SOUND_STONE, 90u },
    { "stone_brick_wall",       NULL,      VF_SHAPE_WALL,     VF_SOUND_STONE, 75u },
    { "mossy_cobblestone_wall", NULL,      VF_SHAPE_WALL,     VF_SOUND_STONE, 90u },
    /* 6 Carpets (1110..1115) */
    { "white_carpet",      NULL,           VF_SHAPE_CARPET,   VF_SOUND_WOOL,  12u },
    { "red_carpet",        NULL,           VF_SHAPE_CARPET,   VF_SOUND_WOOL,  12u },
    { "blue_carpet",       NULL,           VF_SHAPE_CARPET,   VF_SOUND_WOOL,  12u },
    { "green_carpet",      NULL,           VF_SHAPE_CARPET,   VF_SOUND_WOOL,  12u },
    { "yellow_carpet",     NULL,           VF_SHAPE_CARPET,   VF_SOUND_WOOL,  12u },
    { "black_carpet",      NULL,           VF_SHAPE_CARPET,   VF_SOUND_WOOL,  12u },
    /* 3 Trapdoors (1116..1118) */
    { "oak_trapdoor",      NULL,           VF_SHAPE_TRAPDOOR, VF_SOUND_WOOD,  50u },
    { "spruce_trapdoor",   NULL,           VF_SHAPE_TRAPDOOR, VF_SOUND_WOOD,  50u },
    { "iron_trapdoor",     NULL,           VF_SHAPE_TRAPDOOR, VF_SOUND_METAL, 95u },
    /* 2 Cutout Panes (1119..1120) */
    { "glass_pane",        NULL,           VF_SHAPE_PANE,     VF_SOUND_GLASS, 20u },
    { "iron_bars",         NULL,           VF_SHAPE_PANE,     VF_SOUND_METAL, 95u }
};

const vf_light_rt_spec_t VF_LIGHT_RT_SPECS[VF_LIGHT_RT_COUNT] = {
    { "torch",             1248u, 1248u, 1248u, VF_SHAPE_TORCH,    255u, 195u, 105u, 15u, 1u, VF_SOUND_WOOD,  1u },
    { "soul_torch",        1249u, 1249u, 1249u, VF_SHAPE_TORCH,     70u, 225u, 255u, 12u, 1u, VF_SOUND_WOOD,  1u },
    { "redstone_torch",    1250u, 1250u, 1250u, VF_SHAPE_TORCH,    255u,  55u,  45u,  9u, 0u, VF_SOUND_WOOD,  1u },
    { "lantern",           1251u, 1251u, 1251u, VF_SHAPE_LANTERN,  255u, 200u, 115u, 17u, 1u, VF_SOUND_METAL, 25u },
    { "soul_lantern",      1252u, 1252u, 1252u, VF_SHAPE_LANTERN,   75u, 230u, 255u, 13u, 1u, VF_SOUND_METAL, 25u },
    { "candle",            1253u, 1253u, 1253u, VF_SHAPE_CANDLE,   255u, 190u, 105u,  7u, 1u, VF_SOUND_WOOD,  2u },
    { "campfire",          1254u, 1254u, 1255u, VF_SHAPE_CAMPFIRE, 255u, 165u,  65u, 17u, 1u, VF_SOUND_WOOD, 25u },
    { "soul_campfire",     1254u, 1254u, 1256u, VF_SHAPE_CAMPFIRE,  60u, 225u, 255u, 14u, 1u, VF_SOUND_WOOD, 25u },
    { "sea_lantern",       1257u, 1257u, 1257u, 0u,                190u, 245u, 255u, 17u, 0u, VF_SOUND_GLASS, 15u },
    { "shroomlight",       1258u, 1258u, 1258u, 0u,                255u, 185u,  85u, 17u, 0u, VF_SOUND_WOOD,  18u },
    { "jack_o_lantern",    1259u, 1263u, 1263u, 0u,                255u, 185u,  80u, 17u, 0u, VF_SOUND_WOOD,  22u },
    { "redstone_lamp",     1260u, 1260u, 1260u, 0u,                255u, 205u, 125u, 17u, 0u, VF_SOUND_GLASS, 18u },
    { "ochre_froglight",   1261u, 1261u, 1261u, 0u,                255u, 235u, 175u, 17u, 0u, VF_SOUND_GLASS, 15u },
    { "verdant_froglight", 1262u, 1262u, 1262u, 0u,                175u, 255u, 195u, 17u, 0u, VF_SOUND_GLASS, 15u }
};

const vf_bucket_rt_spec_t VF_BUCKET_RT_SPECS[VF_BUCKET_RT_COUNT] = {
    { "powder_snow",          1264u, 6u, 1u },
    { "bucket",               1265u, 4u, 0u },
    { "water_bucket",         1266u, 0u, 0u },
    { "lava_bucket",          1267u, 0u, 0u },
    { "powder_snow_bucket",   1268u, 0u, 0u },
    { "milk_bucket",          1269u, 0u, 0u },
    { "cod_bucket",           1270u, 0u, 0u },
    { "salmon_bucket",        1271u, 0u, 0u },
    { "pufferfish_bucket",    1272u, 0u, 0u },
    { "tropical_fish_bucket", 1273u, 0u, 0u },
    { "axolotl_bucket",       1274u, 0u, 0u },
    { "tadpole_bucket",       1275u, 0u, 0u }
};


const vf_tool_rt_spec_t VF_TOOL_RT_SPECS[VF_TOOL_RT_COUNT] = {
    { "pickaxe",         1280u, VF_HARV_PICKAXE, 1u },
    { "axe",             1281u, VF_HARV_AXE,     1u },
    { "shovel",          1282u, VF_HARV_SHOVEL,  1u },
    { "hoe",             1283u, VF_HARV_HOE,     1u },
    { "shears",          1284u, VF_HARV_SHEARS,  0u },
    { "brush",           1285u, VF_HARV_BRUSH,   0u },
    { "flint_and_steel", 1286u, 0u,              0u }
};

static void set_block_def_tex_all(uint16_t blk, uint16_t tex) {
    for (int f = 0; f < 6; ++f) g_block_defs[blk].tex_faces[f] = tex;
}


static void build_block_harvest_lut(void) {
    memset(g_block_harvest, 0, sizeof(g_block_harvest));
    for (uint32_t id = 1u; id < g_block_def_count; ++id) {
        const vf_block_def_t *d = &g_block_defs[id];
        const char *nm = vf_stone_get_block_name((uint16_t)id);
        if (!nm) nm = "";
        uint8_t mask = 0u;

        /* 1. Tool class bits (0..5) */
        if (d->category == VF_CAT_FLORA) {
            if (strstr(nm, "leaves") != NULL || strstr(nm, "vine") != NULL ||
                strstr(nm, "grass") != NULL || strstr(nm, "fern") != NULL) {
                mask |= VF_HARV_SHEARS | VF_HARV_HOE;
            } else {
                mask |= VF_HARV_HOE | VF_HARV_AXE;
            }
        } else if (strstr(nm, "leaves") != NULL || strstr(nm, "wool") != NULL ||
                   strstr(nm, "cobweb") != NULL || strstr(nm, "vine") != NULL) {
            mask |= VF_HARV_SHEARS | VF_HARV_HOE;
        } else if (strstr(nm, "hay") != NULL || strstr(nm, "moss") != NULL ||
                   strstr(nm, "sponge") != NULL || strstr(nm, "sculk") != NULL ||
                   strstr(nm, "wart") != NULL || strstr(nm, "shroomlight") != NULL) {
            mask |= VF_HARV_HOE;
        } else if (strstr(nm, "sand") != NULL || strstr(nm, "gravel") != NULL ||
                   strstr(nm, "dirt") != NULL || strstr(nm, "grass_block") != NULL ||
                   strstr(nm, "clay") != NULL || strstr(nm, "snow") != NULL ||
                   strstr(nm, "mud") != NULL || strstr(nm, "mycelium") != NULL ||
                   strstr(nm, "podzol") != NULL || strstr(nm, "concrete_powder") != NULL ||
                   strstr(nm, "soul_soil") != NULL || id == VF_ST_DIRT || id == VF_ST_SAND) {
            mask |= VF_HARV_SHOVEL;
            if (strstr(nm, "sand") != NULL || strstr(nm, "gravel") != NULL) {
                mask |= VF_HARV_BRUSH;
            }
        } else if (strstr(nm, "log") != NULL || strstr(nm, "wood") != NULL ||
                   strstr(nm, "plank") != NULL || strstr(nm, "oak") != NULL ||
                   strstr(nm, "spruce") != NULL || strstr(nm, "birch") != NULL ||
                   strstr(nm, "jungle") != NULL || strstr(nm, "acacia") != NULL ||
                   strstr(nm, "mangrove") != NULL || strstr(nm, "cherry") != NULL ||
                   strstr(nm, "bamboo") != NULL || strstr(nm, "crimson") != NULL ||
                   strstr(nm, "warped") != NULL || strstr(nm, "chest") != NULL ||
                   strstr(nm, "barrel") != NULL || strstr(nm, "crafting") != NULL ||
                   strstr(nm, "bookshelf") != NULL || strstr(nm, "fence") != NULL ||
                   strstr(nm, "pumpkin") != NULL || strstr(nm, "melon") != NULL ||
                   strstr(nm, "campfire") != NULL || d->sound_group == VF_SOUND_WOOD) {
            mask |= VF_HARV_AXE;
        } else if (d->category != VF_CAT_FLUID && d->category != VF_CAT_TOOL) {
            mask |= VF_HARV_PICKAXE;
        }

        /* 2. Ore penetration bits: bit 6 = REQ_IRON, bit 7 = REQ_SILVER */
        if (strstr(nm, "obsidian") != NULL || strstr(nm, "ancient_debris") != NULL ||
            strstr(nm, "netherite") != NULL || strstr(nm, "respawn_anchor") != NULL) {
            mask |= (VF_HARV_REQ_IRON | VF_HARV_REQ_SILVER);
        } else {
            if (strstr(nm, "iron") != NULL || strstr(nm, "copper") != NULL ||
                strstr(nm, "gold") != NULL || strstr(nm, "diamond") != NULL ||
                strstr(nm, "deepslate") != NULL || strstr(nm, "anvil") != NULL ||
                strstr(nm, "furnace") != NULL || strstr(nm, "hopper") != NULL ||
                strstr(nm, "cauldron") != NULL || strstr(nm, "brick") != NULL ||
                strstr(nm, "chain") != NULL || strstr(nm, "lantern") != NULL) {
                mask |= VF_HARV_REQ_IRON;
            }
            if (strstr(nm, "lapis") != NULL || strstr(nm, "redstone") != NULL ||
                strstr(nm, "emerald") != NULL || strstr(nm, "amethyst") != NULL ||
                strstr(nm, "glowstone") != NULL || strstr(nm, "sea_lantern") != NULL ||
                strstr(nm, "sculk") != NULL || strstr(nm, "soul_") != NULL ||
                strstr(nm, "ender") != NULL || strstr(nm, "beacon") != NULL ||
                strstr(nm, "spawner") != NULL || strstr(nm, "prismarine") != NULL ||
                strstr(nm, "quartz") != NULL || strstr(nm, "shroomlight") != NULL ||
                strstr(nm, "froglight") != NULL) {
                mask |= VF_HARV_REQ_SILVER;
            }
        }
        g_block_harvest[id] = mask;
    }
}


static void init_block_defs(void) {
    memset(g_block_defs, 0, sizeof(g_block_defs));

    /* VF_ST_AIR = 0 */
    g_block_defs[VF_ST_AIR].hardness_ticks = 0;
    g_block_defs[VF_ST_AIR].friction_q8    = 166;
    g_block_defs[VF_ST_AIR].flags          = 0u;

    /* VF_ST_DIRT = 1 */
    set_block_def_tex_all(VF_ST_DIRT, g_tex[VF_ST_DIRT]);
    g_block_defs[VF_ST_DIRT].hardness_ticks = 30;
    g_block_defs[VF_ST_DIRT].friction_q8    = 217; /* ~0.85 */
    g_block_defs[VF_ST_DIRT].flags          = VF_BLK_F_SOLID | VF_BLK_F_OPAQUE;

    /* VF_ST_COBBLE = 2 */
    set_block_def_tex_all(VF_ST_COBBLE, g_tex[VF_ST_COBBLE]);
    g_block_defs[VF_ST_COBBLE].hardness_ticks = 120;
    g_block_defs[VF_ST_COBBLE].friction_q8    = 173; /* ~0.68 */
    g_block_defs[VF_ST_COBBLE].flags          = VF_BLK_F_SOLID | VF_BLK_F_OPAQUE;

    /* VF_ST_STONE = 3 */
    set_block_def_tex_all(VF_ST_STONE, g_tex[VF_ST_STONE]);
    g_block_defs[VF_ST_STONE].hardness_ticks = 90;
    g_block_defs[VF_ST_STONE].friction_q8    = 153; /* ~0.60 */
    g_block_defs[VF_ST_STONE].flags          = VF_BLK_F_SOLID | VF_BLK_F_OPAQUE;

    /* VF_ST_SAND = 4 */
    set_block_def_tex_all(VF_ST_SAND, g_tex[VF_ST_SAND]);
    g_block_defs[VF_ST_SAND].hardness_ticks = 30;
    g_block_defs[VF_ST_SAND].friction_q8    = 190; /* ~0.745 */
    g_block_defs[VF_ST_SAND].flags          = VF_BLK_F_SOLID | VF_BLK_F_OPAQUE | VF_BLK_F_GRAVITY;

    /* VF_ST_TORCH = 5 -> Glowstone (full glowing solid cube) */
    set_block_def_tex_all(VF_ST_TORCH, g_tex[VF_ST_TORCH]);
    g_block_defs[VF_ST_TORCH].hardness_ticks = 20;
    g_block_defs[VF_ST_TORCH].light_rgb[0]   = 255;
    g_block_defs[VF_ST_TORCH].light_rgb[1]   = 215;
    g_block_defs[VF_ST_TORCH].light_rgb[2]   = 130;
    g_block_defs[VF_ST_TORCH].light_radius   = 15;
    g_block_defs[VF_ST_TORCH].friction_q8    = 166;
    g_block_defs[VF_ST_TORCH].roughness_q8   = 120;
    g_block_defs[VF_ST_TORCH].category       = VF_CAT_LIGHT;
    g_block_defs[VF_ST_TORCH].flags          = VF_BLK_F_SOLID | VF_BLK_F_OPAQUE | VF_BLK_F_EMITS_LIGHT;
    g_block_def_count = VF_ST_COUNT;
#ifdef VF_HAS_PANTRY_CUBES
    {
        uint32_t cnt = VF_PANTRY_CUBE_COUNT;
        if (cnt > VF_MAX_BLOCK_DEFS) cnt = VF_MAX_BLOCK_DEFS;
        for (uint32_t i = VF_ST_COUNT; i < cnt; ++i) {
            g_block_defs[i] = VF_PANTRY_CUBE_DEFS[i];
        }
        /* Enrich core dirt/cobblestone/stone metadata while preserving dynamic g_tex[] */
        for (uint32_t i = 1u; i <= 3u && i < cnt; ++i) {
            uint16_t saved_tex[6];
            memcpy(saved_tex, g_block_defs[i].tex_faces, sizeof(saved_tex));
            g_block_defs[i] = VF_PANTRY_CUBE_DEFS[i];
            memcpy(g_block_defs[i].tex_faces, saved_tex, sizeof(saved_tex));
        }
        g_block_def_count = cnt;
    }
#endif
    g_obsidian_blk_id = VF_ST_STONE;
#ifdef VF_HAS_PANTRY_CUBES
    for (uint32_t i = 1u; i < g_block_def_count && i < VF_PANTRY_CUBE_COUNT; ++i) {
        const char *nm = VF_PANTRY_BLOCK_NAMES[i];
        if (!nm) continue;
        if (strcmp(nm, "obsidian") == 0) g_obsidian_blk_id = (uint16_t)i;
        int is_grav = (strstr(nm, "concrete_powder") != NULL ||
                       strstr(nm, "gravel") != NULL ||
                       strstr(nm, "anvil") != NULL ||
                       strstr(nm, "dragon_egg") != NULL ||
                       (strstr(nm, "sand") != NULL && strstr(nm, "sandstone") == NULL));
        if (is_grav) {
            g_block_defs[i].flags |= VF_BLK_F_GRAVITY;
            g_block_defs[i].category = VF_CAT_GRAVITY;
        }
    }
#endif
    /* Register 18 runtime 2/20 GRAVITY blocks (red_sand, gravel, 16x concrete_powder) */
    g_grav_rt_start = (uint16_t)g_block_def_count;
    for (uint32_t g = 0u; g < VF_GRAV_RT_COUNT && g_block_def_count < VF_MAX_BLOCK_DEFS - 2u; ++g) {
        uint16_t gid = (uint16_t)(g_block_def_count++);
        memset(&g_block_defs[gid], 0, sizeof(vf_block_def_t));
        set_block_def_tex_all(gid, (uint16_t)(VF_GRAV_TEX_BASE + g));
        g_block_defs[gid].hardness_ticks  = 30u;
        g_block_defs[gid].friction_q8     = 190u;
        g_block_defs[gid].roughness_q8    = 230u;
        g_block_defs[gid].sound_group     = (g == 1u) ? VF_SOUND_GRAVEL : VF_SOUND_SAND;
        g_block_defs[gid].category        = VF_CAT_GRAVITY;
        g_block_defs[gid].max_stack_shift = 6u;
        g_block_defs[gid].flags           = VF_BLK_F_SOLID | VF_BLK_F_OPAQUE | VF_BLK_F_GRAVITY | VF_BLK_F_SHADOW_OPAQUE;
    }
    /* Register runtime Water & Lava sources at end of g_block_defs[] (preserves all Pantry IDs) */
    if (g_block_def_count + 2u <= VF_MAX_BLOCK_DEFS) {
        g_water_blk_id = (uint16_t)(g_block_def_count++);
        memset(&g_block_defs[g_water_blk_id], 0, sizeof(vf_block_def_t));
        set_block_def_tex_all(g_water_blk_id, VF_FLUID_TEX_WATER);
        g_block_defs[g_water_blk_id].hardness_ticks  = 0xFFFFu;
        g_block_defs[g_water_blk_id].roughness_q8    = 20u;
        g_block_defs[g_water_blk_id].category        = VF_CAT_FLUID;
        g_block_defs[g_water_blk_id].max_stack_shift = 6u;
        g_block_defs[g_water_blk_id].flags           = VF_BLK_F_FLUID;

        g_lava_blk_id = (uint16_t)(g_block_def_count++);
        memset(&g_block_defs[g_lava_blk_id], 0, sizeof(vf_block_def_t));
        set_block_def_tex_all(g_lava_blk_id, VF_FLUID_TEX_LAVA);
        g_block_defs[g_lava_blk_id].hardness_ticks  = 0xFFFFu;
        g_block_defs[g_lava_blk_id].light_rgb[0]    = 255u;
        g_block_defs[g_lava_blk_id].light_rgb[1]    = 110u;
        g_block_defs[g_lava_blk_id].light_rgb[2]    = 20u;
        g_block_defs[g_lava_blk_id].light_radius    = 15u;
        g_block_defs[g_lava_blk_id].roughness_q8    = 140u;
        g_block_defs[g_lava_blk_id].category        = VF_CAT_FLUID;
        g_block_defs[g_lava_blk_id].max_stack_shift = 6u;
        g_block_defs[g_lava_blk_id].flags           = VF_BLK_F_FLUID | VF_BLK_F_EMITS_LIGHT;
    }
    /* Register 31 runtime 3/20 SHAPE blocks (layers 1090..1120) */
    g_shape_rt_start = (uint16_t)g_block_def_count;
    for (uint32_t s = 0u; s < VF_SHAPE_RT_COUNT && g_block_def_count < VF_MAX_BLOCK_DEFS; ++s) {
        uint16_t sid = (uint16_t)(g_block_def_count++);
        const vf_shape_rt_spec_t *sp = &VF_SHAPE_RT_SPECS[s];
        memset(&g_block_defs[sid], 0, sizeof(vf_block_def_t));
        set_block_def_tex_all(sid, (uint16_t)(VF_SHAPE_TEX_BASE + s));
        g_block_defs[sid].hardness_ticks  = sp->hardness;
        g_block_defs[sid].friction_q8     = (sp->sound_group == VF_SOUND_WOOL) ? 205u : 170u;
        g_block_defs[sid].roughness_q8    = (sp->sound_group == VF_SOUND_METAL) ? 55u
                                          : ((sp->sound_group == VF_SOUND_GLASS) ? 35u : 210u);
        g_block_defs[sid].sound_group     = sp->sound_group;
        g_block_defs[sid].orient_mode     = sp->shape_kind;
        g_block_defs[sid].category        = VF_CAT_SHAPE;
        g_block_defs[sid].max_stack_shift = 6u;
        g_block_defs[sid].flags           = VF_BLK_F_CUSTOM_MODEL
                                          | ((sp->sound_group == VF_SOUND_METAL) ? VF_BLK_F_METALLIC : 0u);
        /* Link slab -> full cube ID for slab-on-slab merge */
        if (sp->shape_kind == VF_SHAPE_SLAB && sp->full_cube_name) {
            uint16_t full_id = (strcmp(sp->full_cube_name, "cobblestone") == 0) ? VF_ST_COBBLE : VF_ST_STONE;
#ifdef VF_HAS_PANTRY_CUBES
            for (uint32_t k = 1u; k < VF_PANTRY_CUBE_COUNT; ++k) {
                if (VF_PANTRY_BLOCK_NAMES[k] && strcmp(VF_PANTRY_BLOCK_NAMES[k], sp->full_cube_name) == 0) {
                    full_id = (uint16_t)k;
                    break;
                }
            }
#endif
            g_block_defs[sid].next_state_id = full_id;
        }
    }
    /* Register 29 runtime 4/20 CONTAINER blocks (layers 1125..1178) */
    g_cont_rt_start = (uint16_t)g_block_def_count;
    for (uint32_t c = 0u; c < VF_CONT_RT_COUNT && g_block_def_count < VF_MAX_BLOCK_DEFS; ++c) {
        uint16_t cid = (uint16_t)(g_block_def_count++);
        const vf_cont_rt_spec_t *sp = &VF_CONT_RT_SPECS[c];
        memset(&g_block_defs[cid], 0, sizeof(vf_block_def_t));
        g_block_defs[cid].tex_faces[0]    = sp->tex_front;
        g_block_defs[cid].tex_faces[1]    = sp->tex_side;
        g_block_defs[cid].tex_faces[2]    = sp->tex_side;
        g_block_defs[cid].tex_faces[3]    = sp->tex_side;
        g_block_defs[cid].tex_faces[4]    = sp->tex_top;
        g_block_defs[cid].tex_faces[5]    = sp->tex_bottom;
        g_block_defs[cid].hardness_ticks  = sp->hardness;
        g_block_defs[cid].friction_q8     = 175u;
        g_block_defs[cid].roughness_q8    = (sp->sound_group == VF_SOUND_METAL) ? 65u : 200u;
        g_block_defs[cid].sound_group     = sp->sound_group;
        g_block_defs[cid].orient_mode     = sp->shape_kind;
        g_block_defs[cid].category        = VF_CAT_CONTAINER;
        g_block_defs[cid].max_stack_shift = (sp->cont_type == VF_CONT_SHULKER) ? 0u : 6u;
        if (sp->shape_kind != 0u) {
            g_block_defs[cid].flags = VF_BLK_F_CUSTOM_MODEL;
        } else {
            g_block_defs[cid].flags = VF_BLK_F_SOLID | VF_BLK_F_OPAQUE | VF_BLK_F_SHADOW_OPAQUE;
        }
        if (sp->cont_type == VF_CONT_BEACON) {
            g_block_defs[cid].flags |= VF_BLK_F_EMITS_LIGHT;
            g_block_defs[cid].light_rgb[0] = 200u;
            g_block_defs[cid].light_rgb[1] = 245u;
            g_block_defs[cid].light_rgb[2] = 255u;
            g_block_defs[cid].light_radius = 15u;
        } else if (sp->cont_type == VF_CONT_FURNACE || sp->cont_type == VF_CONT_BLAST || sp->cont_type == VF_CONT_SMOKER) {
            g_block_defs[cid].light_rgb[0] = 255u;
            g_block_defs[cid].light_rgb[1] = 175u;
            g_block_defs[cid].light_rgb[2] = 85u;
            g_block_defs[cid].light_radius = 13u;
        }
    }
    /* Register 31 runtime 5/20 FLORA & tree blocks (layers 1200..1246) */
    g_flora_rt_start = (uint16_t)g_block_def_count;
    for (uint32_t f = 0u; f < VF_FLORA_RT_COUNT && g_block_def_count < VF_MAX_BLOCK_DEFS; ++f) {
        uint16_t fid = (uint16_t)(g_block_def_count++);
        const vf_flora_rt_spec_t *sp = &VF_FLORA_RT_SPECS[f];
        memset(&g_block_defs[fid], 0, sizeof(vf_block_def_t));
        uint16_t side_tex = (sp->tex_side == 1u) ? g_tex[VF_ST_DIRT] : sp->tex_side;
        uint16_t bot_tex  = (sp->tex_bot  == 1u) ? g_tex[VF_ST_DIRT] : sp->tex_bot;
        g_block_defs[fid].tex_faces[0]    = side_tex;
        g_block_defs[fid].tex_faces[1]    = side_tex;
        g_block_defs[fid].tex_faces[2]    = side_tex;
        g_block_defs[fid].tex_faces[3]    = side_tex;
        g_block_defs[fid].tex_faces[4]    = sp->tex_top;
        g_block_defs[fid].tex_faces[5]    = bot_tex;
        g_block_defs[fid].hardness_ticks  = sp->hardness;
        g_block_defs[fid].friction_q8     = 200u;
        g_block_defs[fid].roughness_q8    = 230u;
        g_block_defs[fid].sound_group     = (sp->is_cube && sp->cat == VF_CAT_CUBE) ? VF_SOUND_WOOD : VF_SOUND_GRASS;
        g_block_defs[fid].category        = sp->cat;
        g_block_defs[fid].max_stack_shift = 6u;
        if (sp->is_cube) {
            g_block_defs[fid].flags = VF_BLK_F_SOLID | VF_BLK_F_OPAQUE | VF_BLK_F_SHADOW_OPAQUE;
        } else {
            g_block_defs[fid].flags = VF_BLK_F_CUSTOM_MODEL;
        }
        if (sp->emits_light) {
            g_block_defs[fid].flags |= VF_BLK_F_EMITS_LIGHT;
            g_block_defs[fid].light_rgb[0] = 255u;
            g_block_defs[fid].light_rgb[1] = 225u;
            g_block_defs[fid].light_rgb[2] = 110u;
            g_block_defs[fid].light_radius = 6u;
        }
        if (f == 1u)  g_flora_tallgrass_id   = fid;
        if (f == 12u) g_flora_vine_id        = fid;
        if (f == 15u) g_flora_farmland_id    = fid;
        if (f == 16u) g_flora_wheat_id       = fid;
        if (f == 17u) g_flora_carrots_id     = fid;
        if (f == 18u) g_flora_potatoes_id    = fid;
        if (f == 19u) g_flora_sugarcane_id   = fid;
        if (f == 20u) g_flora_cactus_id      = fid;
        if (f == 21u) g_flora_bamboo_id      = fid;
        if (f == 22u) g_flora_oak_sap_id     = fid;
        if (f == 23u) g_flora_birch_sap_id   = fid;
        if (f == 24u) g_flora_spruce_sap_id  = fid;
        if (f == 25u) g_flora_oak_leaf_id    = fid;
        if (f == 26u) g_flora_birch_leaf_id  = fid;
        if (f == 27u) g_flora_spruce_leaf_id = fid;
        if (f == 28u) g_flora_oak_log_id     = fid;
        if (f == 29u) g_flora_birch_log_id   = fid;
        if (f == 30u) g_flora_spruce_log_id  = fid;
    }
    /* Register 14 runtime 6/20 LIGHT blocks (layers 1248..1263) */
    g_light_rt_start = (uint16_t)g_block_def_count;
    for (uint32_t l = 0u; l < VF_LIGHT_RT_COUNT && g_block_def_count < VF_MAX_BLOCK_DEFS; ++l) {
        uint16_t lid = (uint16_t)(g_block_def_count++);
        const vf_light_rt_spec_t *sp = &VF_LIGHT_RT_SPECS[l];
        memset(&g_block_defs[lid], 0, sizeof(vf_block_def_t));
        g_block_defs[lid].tex_faces[0]    = sp->tex_front;
        g_block_defs[lid].tex_faces[1]    = sp->tex_side;
        g_block_defs[lid].tex_faces[2]    = sp->tex_side;
        g_block_defs[lid].tex_faces[3]    = sp->tex_side;
        g_block_defs[lid].tex_faces[4]    = sp->tex_top;
        g_block_defs[lid].tex_faces[5]    = sp->tex_side;
        g_block_defs[lid].hardness_ticks  = sp->hardness;
        g_block_defs[lid].friction_q8     = 190u;
        g_block_defs[lid].roughness_q8    = (sp->sound_group == VF_SOUND_GLASS) ? 80u : 185u;
        g_block_defs[lid].sound_group     = sp->sound_group;
        g_block_defs[lid].orient_mode     = sp->shape_kind;
        g_block_defs[lid].category        = VF_CAT_LIGHT;
        g_block_defs[lid].max_stack_shift = 6u;
        g_block_defs[lid].light_rgb[0]    = sp->r;
        g_block_defs[lid].light_rgb[1]    = sp->g;
        g_block_defs[lid].light_rgb[2]    = sp->b;
        g_block_defs[lid].light_radius    = sp->radius;
        if (sp->shape_kind != 0u) {
            g_block_defs[lid].flags = VF_BLK_F_CUSTOM_MODEL | VF_BLK_F_EMITS_LIGHT;
        } else {
            g_block_defs[lid].flags = VF_BLK_F_SOLID | VF_BLK_F_OPAQUE | VF_BLK_F_SHADOW_OPAQUE | VF_BLK_F_EMITS_LIGHT;
        }
        if (sp->shape_kind == VF_SHAPE_CANDLE) g_light_candle_id = lid;
    }
    /* Register 12 runtime 7/20 FLUID_BUCKET entries (layers 1264..1275) */
    g_bucket_rt_start = (uint16_t)g_block_def_count;
    for (uint32_t b = 0u; b < VF_BUCKET_RT_COUNT && g_block_def_count < VF_MAX_BLOCK_DEFS; ++b) {
        uint16_t bid = (uint16_t)(g_block_def_count++);
        const vf_bucket_rt_spec_t *sp = &VF_BUCKET_RT_SPECS[b];
        memset(&g_block_defs[bid], 0, sizeof(vf_block_def_t));
        set_block_def_tex_all(bid, sp->tex);
        g_block_defs[bid].hardness_ticks  = sp->is_block ? 15u : 1u;
        g_block_defs[bid].friction_q8     = 140u;
        g_block_defs[bid].roughness_q8    = sp->is_block ? 240u : 70u;
        g_block_defs[bid].sound_group     = sp->is_block ? VF_SOUND_SNOW : VF_SOUND_METAL;
        g_block_defs[bid].category        = VF_CAT_FLUID;
        g_block_defs[bid].max_stack_shift = sp->stack_shift;
        if (sp->is_block) {
            /* powder_snow: opaque cube visuals, NO VF_BLK_F_SOLID so player & items sink into it! */
            g_block_defs[bid].flags = VF_BLK_F_OPAQUE;
        } else {
            /* Bucket items: 2D item icon, shown in ЖИДКОСТИ tab via VF_BLK_F_FLUID */
            g_block_defs[bid].flags = VF_BLK_F_CUSTOM_MODEL | VF_BLK_F_FLUID;
        }
        if (b == 0u) g_powder_snow_id   = bid;
        if (b == 1u) g_bucket_empty_id  = bid;
        if (b == 2u) g_bucket_water_id  = bid;
        if (b == 3u) g_bucket_lava_id   = bid;
        if (b == 4u) g_bucket_snow_id   = bid;
        if (b == 5u) g_bucket_milk_id   = bid;
        if (b == 6u) g_bucket_mob_start = bid;
    }
    /* Register 7 runtime 9/20 TOOL_HARVEST items (layers 1280..1286) */
    g_tool_rt_start = (uint16_t)g_block_def_count;
    for (uint32_t t = 0u; t < VF_TOOL_RT_COUNT && g_block_def_count < VF_MAX_BLOCK_DEFS; ++t) {
        uint16_t tid = (uint16_t)(g_block_def_count++);
        const vf_tool_rt_spec_t *sp = &VF_TOOL_RT_SPECS[t];
        memset(&g_block_defs[tid], 0, sizeof(vf_block_def_t));
        set_block_def_tex_all(tid, sp->tex);
        g_block_defs[tid].hardness_ticks  = 1u;
        g_block_defs[tid].friction_q8     = 140u;
        g_block_defs[tid].roughness_q8    = 80u;
        g_block_defs[tid].sound_group     = VF_SOUND_METAL;
        g_block_defs[tid].category        = VF_CAT_TOOL;
        g_block_defs[tid].max_stack_shift = 0u; /* Stack size 1 (1 << 0) */
        g_block_defs[tid].flags           = VF_BLK_F_CUSTOM_MODEL;
        if (t == 0u) g_tool_pick_id   = tid;
        if (t == 1u) g_tool_axe_id    = tid;
        if (t == 2u) g_tool_shovel_id = tid;
        if (t == 3u) g_tool_hoe_id    = tid;
        if (t == 4u) g_tool_shears_id = tid;
        if (t == 5u) g_tool_brush_id  = tid;
        if (t == 6u) g_tool_flint_id  = tid;
    }
    for (uint32_t i = 1u; i < g_block_def_count; ++i) {
        if (g_block_defs[i].max_stack_shift == 0u && !is_shulker_block((uint16_t)i) &&
            !is_single_stack_bucket((uint16_t)i) && !is_tool_item((uint16_t)i)) {
            g_block_defs[i].max_stack_shift = 6u;
        }
    }
    /* Register 20 runtime 8A/20 REDSTONE blocks (layers 1296..1320) */
    g_rs_rt_start = (uint16_t)g_block_def_count;
    for (uint32_t r = 0u; r < VF_RS_RT_COUNT && g_block_def_count < VF_MAX_BLOCK_DEFS; ++r) {
        uint16_t rid = (uint16_t)(g_block_def_count++);
        const vf_rs_rt_spec_t *sp = &VF_RS_RT_SPECS[r];
        memset(&g_block_defs[rid], 0, sizeof(vf_block_def_t));
        set_block_def_tex_all(rid, sp->tex_off);
        if (sp->rs_kind == VF_RS_KIND_OBSERVER) {
            g_block_defs[rid].tex_faces[0] = sp->tex_off;
            g_block_defs[rid].tex_faces[1] = sp->tex_on;
            g_block_defs[rid].tex_faces[2] = 1309u;
            g_block_defs[rid].tex_faces[3] = 1309u;
            g_block_defs[rid].tex_faces[4] = 1309u;
            g_block_defs[rid].tex_faces[5] = 1309u;
        } else if (sp->rs_kind == VF_RS_KIND_DRUM) {
            g_block_defs[rid].tex_faces[4] = sp->tex_on;
            g_block_defs[rid].tex_faces[5] = sp->tex_off;
        }
        g_block_defs[rid].hardness_ticks  = sp->is_cube ? 45u : 8u;
        g_block_defs[rid].friction_q8     = 170u;
        g_block_defs[rid].roughness_q8    = 140u;
        g_block_defs[rid].sound_group     = VF_SOUND_STONE;
        g_block_defs[rid].category        = VF_CAT_REDSTONE;
        g_block_defs[rid].max_stack_shift = (sp->rs_kind == VF_RS_KIND_NONE) ? 0u : 6u;
        g_block_defs[rid].flags           = sp->is_cube ? (VF_BLK_F_SOLID | VF_BLK_F_OPAQUE | VF_BLK_F_SHADOW_OPAQUE)
                                                        : VF_BLK_F_CUSTOM_MODEL;
        if (sp->rs_kind == VF_RS_KIND_TORCH) {
            g_block_defs[rid].orient_mode = VF_SHAPE_TORCH;
            g_block_defs[rid].flags      |= VF_BLK_F_EMITS_LIGHT;
            g_block_defs[rid].light_rgb[0] = 255u;
            g_block_defs[rid].light_rgb[1] = 55u;
            g_block_defs[rid].light_rgb[2] = 45u;
            g_block_defs[rid].light_radius = 9u;
        }
    }
    build_block_harvest_lut();
}

const vf_block_def_t *vf_stone_get_block_def(uint16_t blk_id) {
    uint16_t id = VF_CELL_ID(blk_id);
    return &g_block_defs[(id < VF_MAX_BLOCK_DEFS) ? id : 0u];
}

int vf_stone_get_block_count(void) {
    return (int)g_block_def_count;
}

const char *vf_stone_get_block_name(uint16_t blk_id) {
    blk_id = VF_CELL_ID(blk_id);
    if (blk_id == VF_ST_TORCH) return "glowstone";
    if (g_shape_rt_start > 0u && blk_id >= g_shape_rt_start && blk_id < g_shape_rt_start + VF_SHAPE_RT_COUNT) {
        return VF_SHAPE_RT_SPECS[blk_id - g_shape_rt_start].name;
    }
    if (g_cont_rt_start > 0u && blk_id >= g_cont_rt_start && blk_id < g_cont_rt_start + VF_CONT_RT_COUNT) {
        return VF_CONT_RT_SPECS[blk_id - g_cont_rt_start].name;
    }
    if (g_flora_rt_start > 0u && blk_id >= g_flora_rt_start && blk_id < g_flora_rt_start + VF_FLORA_RT_COUNT) {
        return VF_FLORA_RT_SPECS[blk_id - g_flora_rt_start].name;
    }
    if (g_light_rt_start > 0u && blk_id >= g_light_rt_start && blk_id < g_light_rt_start + VF_LIGHT_RT_COUNT) {
        return VF_LIGHT_RT_SPECS[blk_id - g_light_rt_start].name;
    }
    if (g_bucket_rt_start > 0u && blk_id >= g_bucket_rt_start && blk_id < g_bucket_rt_start + VF_BUCKET_RT_COUNT) {
        return VF_BUCKET_RT_SPECS[blk_id - g_bucket_rt_start].name;
    }
    if (g_tool_rt_start > 0u && blk_id >= g_tool_rt_start && blk_id < g_tool_rt_start + VF_TOOL_RT_COUNT) {
        return VF_TOOL_RT_SPECS[blk_id - g_tool_rt_start].name;
    }
    if (g_rs_rt_start > 0u && blk_id >= g_rs_rt_start && blk_id < g_rs_rt_start + VF_RS_RT_COUNT) {
        return VF_RS_RT_SPECS[blk_id - g_rs_rt_start].name;
    }
    if (blk_id != 0u && blk_id == g_water_blk_id) return "ВОДА";
    if (blk_id != 0u && blk_id == g_lava_blk_id)  return "ЛАВА";
    if (g_grav_rt_start > 0u && blk_id >= g_grav_rt_start && blk_id < g_grav_rt_start + VF_GRAV_RT_COUNT) {
        return VF_GRAV_RT_NAMES[blk_id - g_grav_rt_start];
    }
#ifdef VF_HAS_PANTRY_CUBES
    if (blk_id < VF_PANTRY_CUBE_COUNT) return VF_PANTRY_BLOCK_NAMES[blk_id];
#endif
    static const char *const CORE_NAMES[VF_ST_COUNT] = {
        "air", "dirt", "cobblestone", "stone", "sand", "glowstone"
    };
    return (blk_id < VF_ST_COUNT) ? CORE_NAMES[blk_id] : "unknown";
}

int vf_stone_get_pantry_tex_count(void) {
#ifdef VF_HAS_PANTRY_CUBES
    return (int)VF_PANTRY_TEX_COUNT;
#else
    return 15;
#endif
}

const char *vf_stone_get_pantry_tex_path(int idx) {
#ifdef VF_HAS_PANTRY_CUBES
    if (idx >= 0 && (uint32_t)idx < VF_PANTRY_TEX_COUNT) return VF_PANTRY_TEX_PATHS[idx];
#else
    (void)idx;
#endif
    return NULL;
}


int32_t find_slot_body(uint16_t body_id, int32_t sx, int32_t sy, int32_t sz) {
    uint64_t key = pack_key(sx, sy, sz);
    uint32_t idx = hash_u64(key ^ ((uint64_t)body_id * 0x9e3779b97f4a7c15ULL));
    for (uint32_t p = 0; p < STONE_HASH_CAP; ++p) {
        int32_t s = g_hash[idx];
        if (s < 0) return -1;
        if (g_secs[s].body_id == body_id && g_secs[s].key == key) return s;
        idx = (idx + 1u) & (STONE_HASH_CAP - 1u);
    }
    return -1;
}

int32_t find_slot(int32_t sx, int32_t sy, int32_t sz) {
    return find_slot_body(0u, sx, sy, sz);
}

static void init_untouched_occ(stone_sec_t *sec) {
    uint64_t val = (sec->body_id == 0u && sec->sy < 0) ? ~0ULL : 0ULL;
    for (int i = 0; i < 64; ++i) sec->occ_mask[i] = val;
}

int32_t get_or_alloc_slot_body(uint16_t body_id, int32_t sx, int32_t sy, int32_t sz) {
    int32_t s = find_slot_body(body_id, sx, sy, sz);
    if (s >= 0) return s;
    if (g_sec_cnt >= STONE_MAX_SECTIONS) return -1;
    s = (int32_t)(g_sec_cnt++);
    uint64_t key = pack_key(sx, sy, sz);
    uint32_t idx = hash_u64(key ^ ((uint64_t)body_id * 0x9e3779b97f4a7c15ULL));
    while (g_hash[idx] >= 0) idx = (idx + 1u) & (STONE_HASH_CAP - 1u);
    g_hash[idx] = s;
    memset(&g_secs[s], 0, sizeof(stone_sec_t));
    g_secs[s].key     = key;
    g_secs[s].body_id = body_id;
    g_secs[s].sx      = sx;
    g_secs[s].sy      = sy;
    g_secs[s].sz      = sz;
    init_untouched_occ(&g_secs[s]);
    return s;
}

int32_t get_or_alloc_slot(int32_t sx, int32_t sy, int32_t sz) {
    return get_or_alloc_slot_body(0u, sx, sy, sz);
}

/* --- 2-bit / 4-bit / 16-bit Palette Block Storage --- */
uint16_t sec_read_blk(const stone_sec_t *sec, uint32_t idx) {
    if (sec->bits_per_blk == 0 || !sec->blk_data) {
        return (sec->body_id == 0u && sec->sy < 0) ? (uint16_t)VF_ST_STONE : (uint16_t)VF_ST_AIR;
    }
    if (sec->bits_per_blk == 2) {
        const uint32_t *w = (const uint32_t *)sec->blk_data;
        uint32_t pal_id = (w[idx >> 4u] >> ((idx & 15u) << 1u)) & 3u;
        return sec->palette[pal_id];
    }
    if (sec->bits_per_blk == 4) {
        const uint32_t *w = (const uint32_t *)sec->blk_data;
        uint32_t pal_id = (w[idx >> 3u] >> ((idx & 7u) << 2u)) & 15u;
        return sec->palette[pal_id];
    }
    if (sec->bits_per_blk == 8) {
        uint8_t pal_id = ((const uint8_t *)sec->blk_data)[idx];
        return sec->palette[pal_id];
    }
    return ((const uint16_t *)sec->blk_data)[idx];
}

static void sec_write_raw_idx(stone_sec_t *sec, uint32_t idx, uint32_t pal_id) {
    if (sec->bits_per_blk == 2) {
        uint32_t *w = (uint32_t *)sec->blk_data;
        uint32_t sh = (idx & 15u) << 1u;
        w[idx >> 4u] = (w[idx >> 4u] & ~(3u << sh)) | ((pal_id & 3u) << sh);
    } else if (sec->bits_per_blk == 4) {
        uint32_t *w = (uint32_t *)sec->blk_data;
        uint32_t sh = (idx & 7u) << 2u;
        w[idx >> 3u] = (w[idx >> 3u] & ~(15u << sh)) | ((pal_id & 15u) << sh);
    } else if (sec->bits_per_blk == 8) {
        ((uint8_t *)sec->blk_data)[idx] = (uint8_t)pal_id;
    } else if (sec->bits_per_blk == 16) {
        ((uint16_t *)sec->blk_data)[idx] = (uint16_t)pal_id;
    }
}

static void sec_upgrade_storage(stone_sec_t *sec, uint8_t new_bits) {
    uint16_t tmp[4096];
    for (uint32_t i = 0; i < 4096u; ++i) tmp[i] = sec_read_blk(sec, i);
    free(sec->blk_data);

    sec->bits_per_blk = new_bits;
    if (new_bits == 2) {
        sec->blk_data = calloc(256u, sizeof(uint32_t)); /* 1 KB */
    } else if (new_bits == 4) {
        sec->blk_data = calloc(512u, sizeof(uint32_t)); /* 2 KB */
    } else if (new_bits == 8) {
        sec->blk_data = calloc(4096u, sizeof(uint8_t));  /* 4 KB */
    } else {
        sec->blk_data = calloc(4096u, sizeof(uint16_t)); /* 8 KB */
    }

    for (uint32_t i = 0; i < 4096u; ++i) {
        uint16_t blk = tmp[i];
        if (new_bits == 16) {
            sec_write_raw_idx(sec, i, blk);
        } else {
            uint32_t pid = 0;
            for (uint32_t p = 0; p < sec->pal_len; ++p) {
                if (sec->palette[p] == blk) { pid = p; break; }
            }
            sec_write_raw_idx(sec, i, pid);
        }
    }
}

static void sec_set_lazy_bit(uint64_t **mask_ptr, uint32_t x, uint32_t y, uint32_t z, int val) {
    if (!*mask_ptr) {
        if (!val) return;
        *mask_ptr = (uint64_t *)calloc(64u, sizeof(uint64_t));
        if (!*mask_ptr) return;
    }
    uint32_t w = (y << 2u) | (z >> 2u);
    uint32_t b = ((z & 3u) << 4u) | x;
    if (val) (*mask_ptr)[w] |= (1ULL << b);
    else     (*mask_ptr)[w] &= ~(1ULL << b);
}

void sec_write_blk(stone_sec_t *sec, uint32_t x, uint32_t y, uint32_t z, uint16_t blk) {
    uint32_t idx = (y << 8u) | (z << 4u) | x;
    if (sec->bits_per_blk == 0) {
        sec->palette[0] = (sec->body_id == 0u && sec->sy < 0) ? (uint16_t)VF_ST_STONE : (uint16_t)VF_ST_AIR;
        sec->pal_len = 1;
        sec_upgrade_storage(sec, 2); /* Start compact at 2 bits/block (1 KB) */
    }

    /* Update 512-byte 1-bit world occupancy, gravity & support masks */
    uint32_t occ_word = (y << 2u) | (z >> 2u);
    uint32_t occ_bit  = ((z & 3u) << 4u) | x;
    uint16_t bid = VF_CELL_ID(blk);
    const vf_block_def_t *bdef = &g_block_defs[(bid < VF_MAX_BLOCK_DEFS) ? bid : 0u];
    uint32_t bflags = bdef->flags;
    if (bflags & VF_BLK_F_SOLID) sec->occ_mask[occ_word] |= (1ULL << occ_bit);
    else                         sec->occ_mask[occ_word] &= ~(1ULL << occ_bit);
    sec_set_lazy_bit(&sec->grav_mask, x, y, z, (bflags & VF_BLK_F_GRAVITY) != 0u);
    sec_set_lazy_bit(&sec->support_mask, x, y, z, (bflags & VF_BLK_F_NEEDS_SUPPORT) != 0u);
    uint8_t ctype = get_block_cont_type(bid);
    int is_lit_furn = ((ctype == VF_CONT_FURNACE || ctype == VF_CONT_BLAST || ctype == VF_CONT_SMOKER) && ((VF_CELL_META(blk) & 4u) != 0u));
    sec_set_lazy_bit(&sec->light_mask, x, y, z, (((bflags & VF_BLK_F_EMITS_LIGHT) != 0u && !(bflags & VF_BLK_F_FLUID)) || is_lit_furn));
    sec_set_lazy_bit(&sec->shape_mask, x, y, z, (bdef->category == VF_CAT_SHAPE || ((bdef->category == VF_CAT_CONTAINER || bdef->category == VF_CAT_LIGHT) && (bflags & VF_BLK_F_CUSTOM_MODEL) != 0u) || (bdef->category == VF_CAT_REDSTONE && bdef->orient_mode == VF_SHAPE_TORCH)));
    sec_set_lazy_bit(&sec->flora_mask, x, y, z, (bdef->category == VF_CAT_FLORA && ((bflags & VF_BLK_F_CUSTOM_MODEL) != 0u || bid == g_flora_cactus_id)));

    if (sec->bits_per_blk == 16) {
        sec_write_raw_idx(sec, idx, blk);
        return;
    }

    uint32_t pid = UINT32_MAX;
    for (uint32_t p = 0; p < sec->pal_len; ++p) {
        if (sec->palette[p] == blk) { pid = p; break; }
    }
    if (pid == UINT32_MAX) {
        if (sec->pal_len < 4 && sec->bits_per_blk == 2) {
            pid = sec->pal_len++;
            sec->palette[pid] = blk;
        } else if (sec->pal_len < 16) {
            pid = sec->pal_len++;
            sec->palette[pid] = blk;
            if (sec->bits_per_blk < 4) sec_upgrade_storage(sec, 4);
        } else if (sec->pal_len < 256) {
            pid = sec->pal_len++;
            sec->palette[pid] = blk;
            if (sec->bits_per_blk < 8) sec_upgrade_storage(sec, 8);
        } else {
            sec_upgrade_storage(sec, 16);
            sec_write_raw_idx(sec, idx, blk);
            return;
        }
    }
    sec_write_raw_idx(sec, idx, pid);
}


int world_has_grav_bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].grav_mask) return 0;
    uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
    return (int)((g_secs[s].grav_mask[(y << 2u) | (z >> 2u)] >> (((z & 3u) << 4u) | x)) & 1ULL);
}


int world_has_shape_bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].shape_mask) return 0;
    uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
    return (int)((g_secs[s].shape_mask[(y << 2u) | (z >> 2u)] >> (((z & 3u) << 4u) | x)) & 1ULL);
}

int world_has_flora_bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].flora_mask) return 0;
    uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
    return (int)((g_secs[s].flora_mask[(y << 2u) | (z >> 2u)] >> (((z & 3u) << 4u) | x)) & 1ULL);
}

int world_has_support_bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].support_mask) return 0;
    uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
    return (int)((g_secs[s].support_mask[(y << 2u) | (z >> 2u)] >> (((z & 3u) << 4u) | x)) & 1ULL);
}

/* 1-bit O(1) world solidity query for Swept AABB physics */
int is_world_solid_1bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = find_slot(sx, sy, sz);
    if (s >= 0) {
        uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
        uint64_t w = g_secs[s].occ_mask[(y << 2u) | (z >> 2u)];
        return (int)((w >> (((z & 3u) << 4u) | x)) & 1ULL);
    }
    return (wy < 0) ? 1 : 0;
}

uint16_t get_block_world(int32_t wx, int32_t wy, int32_t wz) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = find_slot(sx, sy, sz);
    if (s >= 0 && g_secs[s].blk_data) {
        uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
        return sec_read_blk(&g_secs[s], (y << 8u) | (z << 4u) | x);
    }
    return (wy < 0) ? (uint16_t)VF_ST_STONE : (uint16_t)VF_ST_AIR;
}

uint16_t get_light_world(int32_t wx, int32_t wy, int32_t wz) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = find_slot(sx, sy, sz);
    if (s >= 0 && g_secs[s].light_data) {
        uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
        return g_secs[s].light_data[(y << 8u) | (z << 4u) | x];
    }
    return (wy >= 0) ? 0xF000u : 0x0000u;
}


uint8_t get_fluid_world(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].fluid_lvl) return 0u;
    uint32_t idx = ((uint32_t)(wy & 15) << 8u) | ((uint32_t)(wz & 15) << 4u) | (uint32_t)(wx & 15);
    return g_secs[s].fluid_lvl[idx];
}

void wake_fluid_voxel(int32_t wx, int32_t wy, int32_t wz, int use_next) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].fluid_lvl) return;
    stone_sec_t *sec = &g_secs[s];
    uint32_t lx = (uint32_t)(wx & 15), ly = (uint32_t)(wy & 15), lz = (uint32_t)(wz & 15);
    uint32_t idx = (ly << 8u) | (lz << 4u) | lx;
    if (sec->fluid_lvl[idx] == 0u) return;
    if (!sec->active_fluid) sec->active_fluid = (uint64_t *)calloc(64u, sizeof(uint64_t));
    if (!sec->next_fluid)   sec->next_fluid   = (uint64_t *)calloc(64u, sizeof(uint64_t));
    uint64_t *dst = use_next ? sec->next_fluid : sec->active_fluid;
    if (!dst) return;
    uint32_t w = (ly << 2u) | (lz >> 2u);
    uint32_t b = ((lz & 3u) << 4u) | lx;
    dst[w] |= (1ULL << b);
}

void wake_fluid_neighbors6(int32_t wx, int32_t wy, int32_t wz, int use_next) {
    wake_fluid_voxel(wx, wy, wz, use_next);
    wake_fluid_voxel(wx + 1, wy, wz, use_next);
    wake_fluid_voxel(wx - 1, wy, wz, use_next);
    wake_fluid_voxel(wx, wy + 1, wz, use_next);
    wake_fluid_voxel(wx, wy - 1, wz, use_next);
    wake_fluid_voxel(wx, wy, wz + 1, use_next);
    wake_fluid_voxel(wx, wy, wz - 1, use_next);
}


void set_fluid_world(int32_t wx, int32_t wy, int32_t wz, uint8_t fval, int use_next) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = (fval != 0u) ? get_or_alloc_slot(sx, sy, sz) : find_slot(sx, sy, sz);
    if (s < 0) return;
    stone_sec_t *sec = &g_secs[s];
    if (!sec->fluid_lvl) {
        if (fval == 0u) return;
        sec->fluid_lvl = (uint8_t *)calloc(4096u, 1u);
        if (!sec->fluid_lvl) return;
    }
    uint32_t lx = (uint32_t)(wx & 15), ly = (uint32_t)(wy & 15), lz = (uint32_t)(wz & 15);
    uint32_t idx = (ly << 8u) | (lz << 4u) | lx;
    uint8_t prev_fval = sec->fluid_lvl[idx];
    if (prev_fval == fval) return;
    sec->fluid_lvl[idx] = fval;
    uint32_t prev_ty = VF_FLUID_TYPE(prev_fval);
    uint32_t new_ty  = VF_FLUID_TYPE(fval);
    if (prev_ty == VF_FLUID_LAVA && new_ty != VF_FLUID_LAVA) {
        if (sec->lava_count > 0u) {
            sec->lava_count--;
            sec->lava_sum_x -= lx;
            sec->lava_sum_y -= ly;
            sec->lava_sum_z -= lz;
        }
    } else if (prev_ty != VF_FLUID_LAVA && new_ty == VF_FLUID_LAVA) {
        sec->lava_count++;
        sec->lava_sum_x += lx;
        sec->lava_sum_y += ly;
        sec->lava_sum_z += lz;
    }
    if (VF_FLUID_TYPE(prev_fval) == VF_FLUID_WATER || VF_FLUID_TYPE(fval) == VF_FLUID_WATER) {
        update_farmland_moisture_area(wx, wy, wz);
    }
    sec->modified   = 1;
    sec->dirty_mesh = 1;
    if (lx == 0)  mark_dirty_neighbor(sx - 1, sy, sz);
    if (lx == 15) mark_dirty_neighbor(sx + 1, sy, sz);
    if (ly == 0)  mark_dirty_neighbor(sx, sy - 1, sz);
    if (ly == 15) mark_dirty_neighbor(sx, sy + 1, sz);
    if (lz == 0)  mark_dirty_neighbor(sx, sy, sz - 1);
    if (lz == 15) mark_dirty_neighbor(sx, sy, sz + 1);
    wake_fluid_neighbors6(wx, wy, wz, use_next);
}


void mark_dirty_neighbor(int32_t sx, int32_t sy, int32_t sz) {
    int32_t s = get_or_alloc_slot(sx, sy, sz);
    if (s >= 0) {
        g_secs[s].modified    = 1;
        g_secs[s].dirty_light = 1;
        g_secs[s].dirty_mesh  = 1;
    }
}

uint16_t get_block_body(uint16_t bid, int32_t lx, int32_t ly, int32_t lz) {
    if (bid == 0u) return get_block_world(lx, ly, lz);
    int32_t s = find_slot_body(bid, lx >> 4, ly >> 4, lz >> 4);
    if (s < 0) return VF_ST_AIR;
    uint32_t x = (uint32_t)(lx & 15), y = (uint32_t)(ly & 15), z = (uint32_t)(lz & 15);
    return sec_read_blk(&g_secs[s], (y << 8u) | (z << 4u) | x);
}

static void mark_dirty_neighbor_body(uint16_t bid, int32_t sx, int32_t sy, int32_t sz) {
    int32_t s = find_slot_body(bid, sx, sy, sz);
    if (s >= 0) {
        g_secs[s].modified    = 1;
        g_secs[s].dirty_light = 1;
        g_secs[s].dirty_mesh  = 1;
    }
}

void set_block_body(uint16_t bid, int32_t lx, int32_t ly, int32_t lz, uint16_t cell) {
    if (bid == 0u) { set_block_world(lx, ly, lz, cell); return; }
    int32_t sx = lx >> 4, sy = ly >> 4, sz = lz >> 4;
    int32_t s = get_or_alloc_slot_body(bid, sx, sy, sz);
    if (s < 0) return;
    uint32_t x = (uint32_t)(lx & 15), y = (uint32_t)(ly & 15), z = (uint32_t)(lz & 15);
    uint16_t old_cell = sec_read_blk(&g_secs[s], (y << 8u) | (z << 4u) | x);
    sec_write_blk(&g_secs[s], x, y, z, cell);
    g_secs[s].modified    = 1;
    g_secs[s].dirty_light = 1;
    g_secs[s].dirty_mesh  = 1;
    if (x == 0u)  mark_dirty_neighbor_body(bid, sx - 1, sy, sz);
    if (x == 15u) mark_dirty_neighbor_body(bid, sx + 1, sy, sz);
    if (y == 0u)  mark_dirty_neighbor_body(bid, sx, sy - 1, sz);
    if (y == 15u) mark_dirty_neighbor_body(bid, sx, sy + 1, sz);
    if (z == 0u)  mark_dirty_neighbor_body(bid, sx, sy, sz - 1);
    if (z == 15u) mark_dirty_neighbor_body(bid, sx, sy, sz + 1);
    vf_body_recompute_bounds(bid, lx, ly, lz, old_cell, cell);
    rs_sync_block_at_body(bid, lx, ly, lz, cell);
}

void set_block_world(int32_t wx, int32_t wy, int32_t wz, uint16_t blk) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = get_or_alloc_slot(sx, sy, sz);
    if (s < 0) return;

    uint32_t lx = (uint32_t)(wx & 15), ly = (uint32_t)(wy & 15), lz = (uint32_t)(wz & 15);
    sec_write_blk(&g_secs[s], lx, ly, lz, blk);
    if (blk != VF_ST_AIR && g_secs[s].fluid_lvl) {
        uint32_t fidx = (ly << 8u) | (lz << 4u) | lx;
        uint8_t cur_f = g_secs[s].fluid_lvl[fidx];
        if (cur_f != 0u && !(is_waterloggable_block(VF_CELL_ID(blk)) && VF_FLUID_TYPE(cur_f) == VF_FLUID_WATER)) {
            set_fluid_world(wx, wy, wz, 0u, 0);
        }
    }
    if (blk == VF_ST_AIR) {
        uint64_t bkey = pack_blk_key(wx, wy, wz);
        uint32_t didx = hash_u64(bkey) & (SP_DMG_CAP - 1u);
        for (uint32_t p = 0; p < 32u; ++p) {
            uint32_t dslot = (didx + p) & (SP_DMG_CAP - 1u);
            if (g_dmg_hp[dslot].used && g_dmg_hp[dslot].key == bkey) {
                g_dmg_hp[dslot].used = 0;
                break;
            }
        }
    }
    g_secs[s].modified    = 1;
    g_secs[s].dirty_light = 1;
    g_secs[s].dirty_mesh  = 1;
    g_dirty_disk = 1;
    g_occ_dirty = 1;

    if (lx == 0)  mark_dirty_neighbor(sx - 1, sy, sz);
    if (lx == 15) mark_dirty_neighbor(sx + 1, sy, sz);
    if (ly == 0)  mark_dirty_neighbor(sx, sy - 1, sz);
    if (ly == 15) mark_dirty_neighbor(sx, sy + 1, sz);
    if (lz == 0)  mark_dirty_neighbor(sx, sy, sz - 1);
    if (lz == 15) mark_dirty_neighbor(sx, sy, sz + 1);

    rs_sync_block_at(wx, wy, wz, blk);

    /* 1-bit O(1) neighbor triggers without reading neighbor block tables */
    if (blk == VF_ST_AIR) {
        if (world_has_grav_bit(wx, wy + 1, wz)) {
            enqueue_grav_check(wx, wy + 1, wz, 2u);
        }
        wake_fluid_neighbors6(wx, wy, wz, 0);
        static const int8_t SUP_D[5][3] = { {0,1,0}, {1,0,0}, {-1,0,0}, {0,0,1}, {0,0,-1} };
        for (int k = 0; k < 5; ++k) {
            int32_t tx = wx + SUP_D[k][0], ty = wy + SUP_D[k][1], tz = wz + SUP_D[k][2];
            if (world_has_support_bit(tx, ty, tz)) {
                set_block_world(tx, ty, tz, VF_ST_AIR);
                uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, g_tex[VF_ST_TORCH],
                                                (float)tx + 0.5f, (float)ty + 0.25f, (float)tz + 0.5f,
                                                0.0f, 2.2f, 0.0f,
                                                0.16f, 0.35f, 2.0f, 0.3f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
                if (bid != UINT32_MAX) g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.20f;
            }
        }
    }
}

float get_world_friction(int32_t wx, int32_t wy, int32_t wz) {
    uint16_t blk = VF_CELL_ID(get_block_world(wx, wy, wz));
    uint8_t fq8 = g_block_defs[(blk < VF_MAX_BLOCK_DEFS) ? blk : 0u].friction_q8;
    return (float)fq8 * (1.0f / 255.0f);
}

static float get_block_max_hp(uint16_t blk) {
    blk = VF_CELL_ID(blk);
    uint16_t ht = g_block_defs[(blk < VF_MAX_BLOCK_DEFS) ? blk : 0u].hardness_ticks;
    return (ht > 0u) ? (float)ht : 60.0f;
}

void on_world_impact(int32_t wx, int32_t wy, int32_t wz, float kinetic_energy) {
    uint16_t blk = get_block_world(wx, wy, wz);
    if (blk == VF_ST_AIR) return;
    float dmg = (kinetic_energy - 25.0f) * 0.15f;
    if (dmg <= 0.0f) return;

    uint64_t key = pack_blk_key(wx, wy, wz);
    uint32_t idx = hash_u64(key) & (SP_DMG_CAP - 1u);
    int32_t free_idx = -1;
    for (uint32_t p = 0; p < 32u; ++p) {
        uint32_t slot = (idx + p) & (SP_DMG_CAP - 1u);
        if (g_dmg_hp[slot].used && g_dmg_hp[slot].key == key) {
            g_dmg_hp[slot].hp -= dmg;
            g_dmg_hp[slot].cool_timer = 20.0f;
            if (g_dmg_hp[slot].hp <= 0.0f) {
                g_dmg_hp[slot].used = 0;
                set_block_world(wx, wy, wz, VF_ST_AIR);
            }
            return;
        }
        if (!g_dmg_hp[slot].used && free_idx < 0) free_idx = (int32_t)slot;
    }
    float mhp = get_block_max_hp(blk);
    float hp  = mhp - dmg;
    if (hp <= 0.0f) {
        set_block_world(wx, wy, wz, VF_ST_AIR);
    } else if (free_idx >= 0) {
        g_dmg_hp[free_idx].key        = key;
        g_dmg_hp[free_idx].wx         = wx;
        g_dmg_hp[free_idx].wy         = wy;
        g_dmg_hp[free_idx].wz         = wz;
        g_dmg_hp[free_idx].hp         = hp;
        g_dmg_hp[free_idx].max_hp     = mhp;
        g_dmg_hp[free_idx].cool_timer = 20.0f;
        g_dmg_hp[free_idx].used       = 1;
    }
}

void on_body_bake(uint32_t body_id, uint8_t kind, uint16_t tex_layer,
                         float px, float py, float pz, float rot_y) {
    (void)kind; (void)rot_y;
    int32_t wx = (int32_t)floorf(px);
    int32_t wy = (int32_t)floorf(py + 0.1f);
    int32_t wz = (int32_t)floorf(pz);
    uint16_t blk = g_phys.tiles[body_id >> 3u].item_id[body_id & 7u];
    if (blk == VF_ST_AIR || blk >= g_block_def_count) {
        blk = VF_ST_STONE;
        if (tex_layer == g_tex[VF_ST_DIRT])   blk = VF_ST_DIRT;
        if (tex_layer == g_tex[VF_ST_COBBLE]) blk = VF_ST_COBBLE;
        if (tex_layer == g_tex[VF_ST_SAND])   blk = VF_ST_SAND;
    }
    if (world_has_support_bit(wx, wy, wz)) {
        uint16_t drop_id = g_block_defs[blk].drop_item_id;
        if (drop_id == VF_ST_AIR || drop_id >= g_block_def_count) drop_id = blk;
        uint16_t dtex = g_block_defs[drop_id].tex_faces[0];
        uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, dtex,
                                        (float)wx + 0.5f, (float)wy + 0.25f, (float)wz + 0.5f,
                                        0.0f, 2.2f, 0.0f,
                                        0.20f, 0.40f, 5.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
        if (bid != UINT32_MAX) {
            g_phys.tiles[bid >> 3u].item_id[bid & 7u]    = drop_id;
            g_phys.tiles[bid >> 3u].item_count[bid & 7u] = 1u;
            g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.20f;
        }
    } else if (get_block_world(wx, wy, wz) == VF_ST_AIR) {
        set_block_world(wx, wy, wz, blk);
    }
}



uint16_t find_blk_by_name(const char *nm) {
    if (!nm) return 0u;
    for (uint32_t i = 1u; i < g_block_def_count; ++i) {
        const char *bn = vf_stone_get_block_name((uint16_t)i);
        if (bn && strcmp(bn, nm) == 0) return (uint16_t)i;
    }
    return 0u;
}


void upload_procedural_block(uint32_t layer, uint8_t r0, uint8_t g0, uint8_t b0, int var) {
    uint8_t rgba[16 * 16 * 4];
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + layer * 1442695041u;
            h = (h ^ (h >> 13)) * 1274126177u;
            int d = (int)((h >> 16) % (uint32_t)(var * 2 + 1)) - var;
            int r = (int)r0 + d, g = (int)g0 + d, b = (int)b0 + d;
            if (layer == 2 && ((y % 4 == 0) || ((x + (y / 4) * 3) % 6 == 0))) { r -= 26; g -= 26; b -= 26; }
            int i = (y * 16 + x) * 4;
            rgba[i + 0] = (uint8_t)(r < 0 ? 0 : (r > 255 ? 255 : r));
            rgba[i + 1] = (uint8_t)(g < 0 ? 0 : (g > 255 ? 255 : g));
            rgba[i + 2] = (uint8_t)(b < 0 ? 0 : (b > 255 ? 255 : b));
            rgba[i + 3] = 255;
        }
    }
    vf_vk_upload_sprite_rgba(layer, rgba, 16u, 16u);
}

/* ============================================================================
 * SSOT Block & Texture Metadata Builder (Law #3: zero hardcoded GLSL/UI IDs)
 * ============================================================================ */
static void finalize_block_defs_ssot(void) {
    for (uint32_t id = 1u; id < g_block_def_count; ++id) {
        vf_block_def_t *d = &g_block_defs[id];
        uint16_t t0 = d->tex_faces[0];

        /* 1. ui_box_mode (2 bits): 0=ICON, 1=BLOCK3D, 2=SLAB3D, 3=PLATE3D */
        uint8_t um = ((d->flags & VF_BLK_F_CUSTOM_MODEL) != 0u) ? VF_UIMODE_ICON : VF_UIMODE_BLOCK3D;
        if (d->category == VF_CAT_SHAPE) {
            uint8_t sk = d->orient_mode;
            if (sk == VF_SHAPE_SLAB)                             um = VF_UIMODE_SLAB3D;
            else if (sk == VF_SHAPE_CARPET || sk == VF_SHAPE_TRAPDOOR) um = VF_UIMODE_PLATE3D;
            else if (sk == VF_SHAPE_STAIRS || sk == VF_SHAPE_FENCE || sk == VF_SHAPE_WALL) um = VF_UIMODE_BLOCK3D;
            else                                                 um = VF_UIMODE_ICON;
        } else if (d->category == VF_CAT_REDSTONE) {
            uint8_t rk = is_rs_block((uint16_t)id) ? VF_RS_RT_SPECS[id - g_rs_rt_start].rs_kind : VF_RS_KIND_NONE;
            if (rk == VF_RS_KIND_BUS)                            um = VF_UIMODE_SLAB3D;
            else if (rk == VF_RS_KIND_MUX || rk == VF_RS_KIND_REG || rk == VF_RS_KIND_ALU ||
                     rk == VF_RS_KIND_PLATE || rk == VF_RS_KIND_BUTTON) um = VF_UIMODE_PLATE3D;
            else                                                 um = ((d->flags & VF_BLK_F_CUSTOM_MODEL) != 0u) ? VF_UIMODE_ICON : VF_UIMODE_BLOCK3D;
        } else if (d->category == VF_CAT_CONTAINER) {
            uint8_t sk = d->orient_mode;
            if (sk == VF_SHAPE_CHEST || sk == VF_SHAPE_STONECUTTER || sk == VF_SHAPE_BEACON) um = VF_UIMODE_BLOCK3D;
        }

        /* 2. light_profile (3 bits) + tex_meta_flags (selective emissive, uv_crop, is_lava) */
        uint8_t prof  = (d->flags & VF_BLK_F_METALLIC) ? VF_LIGHT_PROF_METAL : VF_LIGHT_PROF_STD;
        uint8_t mflag = 0u;
        if (d->category == VF_CAT_LIGHT) {
            uint8_t sk = d->orient_mode;
            if (sk == VF_SHAPE_TORCH)        mflag |= (uint8_t)((1u << 1u) | 1u); /* uv_crop=1(torch) + selective_emissive */
            else if (sk == VF_SHAPE_LANTERN) mflag |= (uint8_t)((2u << 1u) | 1u); /* uv_crop=2(lantern) + selective_emissive */
            else if (sk == VF_SHAPE_CANDLE)  mflag |= (uint8_t)((3u << 1u) | 1u); /* uv_crop=3(candle) + selective_emissive */
            else if (sk == VF_SHAPE_CAMPFIRE) mflag |= 1u;                         /* selective_emissive */
            /* Soft emissive: redstone torch, candle, campfire; Bright: torches, lanterns, glowstone, sea lantern, etc. */
            if (sk == VF_SHAPE_CANDLE || sk == VF_SHAPE_CAMPFIRE || (d->light_radius > 0u && d->light_radius <= 8u)) {
                prof = VF_LIGHT_PROF_EMISSIVE_SOFT;
            } else if (d->flags & VF_BLK_F_EMITS_LIGHT) {
                prof = VF_LIGHT_PROF_EMISSIVE_BRIGHT;
            }
        } else if (d->category == VF_CAT_FLUID && id == g_lava_blk_id) {
            prof  = VF_LIGHT_PROF_EMISSIVE_BRIGHT;
            mflag |= (1u << 3u); /* is_lava */
        } else if (d->category == VF_CAT_CONTAINER && d->orient_mode == VF_SHAPE_BEACON) {
            prof = VF_LIGHT_PROF_EMISSIVE_BRIGHT;
        } else if (d->category == VF_CAT_CONTAINER && d->orient_mode == VF_SHAPE_CHEST) {
            prof = VF_LIGHT_PROF_SOFT_WRAP;
        } else if (d->category == VF_CAT_FLORA &&
                   (id == g_flora_oak_leaf_id || id == g_flora_birch_leaf_id || id == g_flora_spruce_leaf_id)) {
            prof = VF_LIGHT_PROF_SOFT_WRAP;
        } else if ((d->flags & VF_BLK_F_EMITS_LIGHT) != 0u) {
            prof = (d->light_radius >= 12u) ? VF_LIGHT_PROF_EMISSIVE_BRIGHT : VF_LIGHT_PROF_EMISSIVE_SOFT;
        } else if (t0 == 14u) {
            prof = VF_LIGHT_PROF_EMISSIVE_BRIGHT;
        }
        d->ssot_flags = VF_BLK_PACK_SSOT(prof, um, mflag);
    }
}

void vf_stone_build_tex_meta(uint32_t out_meta[VF_TEX_META_LAYERS]) {
    if (!out_meta) return;
    memset(out_meta, 0, sizeof(uint32_t) * VF_TEX_META_LAYERS);

    /* 1. Project every block_def's SSOT profile & flags onto its 6 face texture layers */
    for (uint32_t id = 1u; id < g_block_def_count; ++id) {
        const vf_block_def_t *d = &g_block_defs[id];
        uint8_t  lp   = VF_BLK_LIGHT_PROF(d);
        uint8_t  tmf  = VF_BLK_TEX_META(d);
        uint32_t word = ((uint32_t)lp & VF_TEX_META_PROF_MASK)
                      | (((uint32_t)tmf & 1u) ? VF_TEX_META_SELECTIVE_EMISSIVE : 0u)
                      | ((((uint32_t)tmf >> 1u) & 3u) << VF_TEX_META_UV_CROP_SHIFT)
                      | (((uint32_t)tmf & 8u) ? VF_TEX_META_IS_LAVA : 0u);
        if (word == 0u) continue;
        for (int f = 0; f < 6; ++f) {
            uint16_t layer = d->tex_faces[f];
            if (layer < VF_TEX_META_LAYERS) {
                uint32_t prev = out_meta[layer];
                uint32_t p_prof = prev & VF_TEX_META_PROF_MASK;
                uint32_t n_prof = word & VF_TEX_META_PROF_MASK;
                uint32_t best_prof = (n_prof > p_prof) ? n_prof : p_prof;
                out_meta[layer] = (prev & ~VF_TEX_META_PROF_MASK) | (word & ~VF_TEX_META_PROF_MASK) | best_prof;
            }
        }
    }

    /* 2. Auxiliary multi-frame / sub-part layers not stored in tex_faces[0..5] */
    for (uint32_t l = VF_FLUID_TEX_LAVA_ANIM; l < VF_FLUID_TEX_LAVA_ANIM + 32u; ++l) {
        out_meta[l] = VF_LIGHT_PROF_EMISSIVE_BRIGHT | VF_TEX_META_IS_LAVA;
    }
    /* Chest latches (1179,1180) & interior cavities (1198,1199): soft wrap */
    out_meta[1179u] = (out_meta[1179u] & ~VF_TEX_META_PROF_MASK) | VF_LIGHT_PROF_SOFT_WRAP;
    out_meta[1180u] = (out_meta[1180u] & ~VF_TEX_META_PROF_MASK) | VF_LIGHT_PROF_SOFT_WRAP;
    out_meta[1198u] = (out_meta[1198u] & ~VF_TEX_META_PROF_MASK) | VF_LIGHT_PROF_SOFT_WRAP;
    out_meta[1199u] = (out_meta[1199u] & ~VF_TEX_META_PROF_MASK) | VF_LIGHT_PROF_SOFT_WRAP;
    /* Lit furnace fronts (1154,1158,1162) & active glow berries (1215): soft emissive */
    out_meta[1154u] = (out_meta[1154u] & ~VF_TEX_META_PROF_MASK) | VF_LIGHT_PROF_EMISSIVE_SOFT;
    out_meta[1158u] = (out_meta[1158u] & ~VF_TEX_META_PROF_MASK) | VF_LIGHT_PROF_EMISSIVE_SOFT;
    out_meta[1162u] = (out_meta[1162u] & ~VF_TEX_META_PROF_MASK) | VF_LIGHT_PROF_EMISSIVE_SOFT;
    out_meta[1215u] = (out_meta[1215u] & ~VF_TEX_META_PROF_MASK) | VF_LIGHT_PROF_EMISSIVE_SOFT;
    /* Redstone torch off/on (1298/1299): torch UV crop + selective emissive when lit */
    out_meta[1298u] |= VF_TEX_META_UV_TORCH;
    out_meta[1299u]  = (out_meta[1299u] & ~VF_TEX_META_PROF_MASK) | VF_LIGHT_PROF_EMISSIVE_SOFT
                     | VF_TEX_META_SELECTIVE_EMISSIVE | VF_TEX_META_UV_TORCH;
}

void vf_stone_sync_tex_meta(void) {
    uint32_t meta[VF_TEX_META_LAYERS];
    vf_stone_build_tex_meta(meta);
    vf_vk_upload_tex_meta(meta, VF_TEX_META_LAYERS);
}

void vf_stone_init(uint16_t dirt_tex, uint16_t cobble_tex, uint16_t stone_tex, const char *save_path) {
    if (save_path && save_path[0]) {
        snprintf(g_save_path, sizeof(g_save_path), "%s", save_path);
    }
    if (vf_vk_is_active()) {
        if (vf_vk_world_init(16u, 2048u) == 0 && dirt_tex == 0u && cobble_tex == 0u && stone_tex == 0u) {
            upload_procedural_block(0u, 128, 128, 132, 16);
            upload_procedural_block(1u, 134, 96, 67, 16);
            upload_procedural_block(2u, 114, 114, 118, 22);
            g_tex[VF_ST_STONE]  = 0;
            g_tex[VF_ST_DIRT]   = 1;
            g_tex[VF_ST_COBBLE] = 2;
        } else {
            g_tex[VF_ST_DIRT]   = dirt_tex;
            g_tex[VF_ST_COBBLE] = cobble_tex;
            g_tex[VF_ST_STONE]  = stone_tex;
        }
    } else {
        g_tex[VF_ST_DIRT]   = dirt_tex;
        g_tex[VF_ST_COBBLE] = cobble_tex;
        g_tex[VF_ST_STONE]  = stone_tex;
    }

    if (g_inited) return;
    g_secs = (stone_sec_t *)calloc(STONE_MAX_SECTIONS, sizeof(stone_sec_t));
    g_hash = (int32_t *)malloc(STONE_HASH_CAP * sizeof(int32_t));
    g_cmds = (vf_draw_indirect_cmd_t *)malloc(STONE_MAX_SECTIONS * sizeof(vf_draw_indirect_cmd_t));
    for (uint32_t i = 0; i < STONE_HASH_CAP; ++i) g_hash[i] = -1;
    g_sec_cnt = 0;
    g_face_cursor = 0;
    g_accum = 0.0f;

    memset(g_dmg_hp, 0, sizeof(g_dmg_hp));
    vf_cont_pool_init(&g_cont);
    vf_rs_init(&g_rs);
    vf_bb_pools_init(&g_bb_cards, &g_bb_drums);
    vf_body_init();
    g_open_drum = -1;
    g_bb_tex_uploaded = 0;
    memset(g_chest_anims, 0, sizeof(g_chest_anims));
    vf_fp_init(&g_footprints);
    vf_sapling_heap_init(&g_sapling_heap);
    g_flora_sec_cursor = 0u;
    init_block_defs();
    finalize_block_defs_ssot();
    vf_stone_sync_tex_meta();
    if (!g_dag) g_dag = vf_dag_create(0u);
    if (!g_mesh_arena_ready) {
        if (vf_arena_init(&g_mesh_arena, 16u * 1024u * 1024u) == 0) {
            g_mesh_arena_ready = 1;
        }
    }
    if (!g_worker_mesh_scratch) {
        g_worker_mesh_scratch = (vf_solid_face_t *)calloc(
            (size_t)VF_DAG_MAX_WORKERS * 24576u, sizeof(vf_solid_face_t));
    }
    vf_phys_init(&g_phys);
    vf_phys_set_box_collider(&g_phys, world_box_collides_shape);
    /* Body 0 = Player (walk mode with gravity by default, V toggles fly) */
    vf_phys_spawn(&g_phys, VF_BODY_PLAYER, 0u,
                  0.5f, 2.0f, 0.5f, 0.0f, 0.0f, 0.0f,
                  0.28f, 1.80f, 70.0f, 0.22f, 100.0f, VF_PHYS_FLAG_GRAVITY);

    memset(g_inv, 0, sizeof(g_inv));
    g_inv[0] = (vf_inv_slot_t){ VF_ST_DIRT,   64, 0 };
    g_inv[1] = (vf_inv_slot_t){ VF_ST_COBBLE, 64, 0 };
    g_inv[2] = (vf_inv_slot_t){ VF_ST_STONE,  64, 0 };
    g_inv[3] = (vf_inv_slot_t){ VF_ST_SAND,   64, 0 };
    g_inv[4] = (vf_inv_slot_t){ VF_ST_TORCH,  64, 0 };
    g_inv_cursor = (vf_inv_slot_t){ 0, 0, 0 };
    g_inited = 1;
    load_world_file();
    vf_cmd_init();
}


void vf_stone_set_extra_tex(uint16_t sand_tex, uint16_t torch_tex) {
    g_tex[VF_ST_SAND]  = sand_tex;
    g_tex[VF_ST_TORCH] = torch_tex;
    set_block_def_tex_all(VF_ST_SAND, sand_tex);
    set_block_def_tex_all(VF_ST_TORCH, torch_tex);
    vf_stone_sync_tex_meta();
}

/* ============================================================================
 * 9/20 TOOL_HARVEST — Public C11 API (Templates, Alloy Forge, Icon/Label/Dura)
 * ============================================================================ */
void vf_stone_upload_tool_template(int tool_class, int mat_slot, const uint8_t *rgba16) {
    if (!rgba16 || tool_class < 0 || tool_class >= (int)VF_TOOL_CLASS_COUNT) return;
    uint32_t cls = (uint32_t)tool_class;
    if (mat_slot < 0) {
        memcpy(g_tool_bank.wood_rgba[cls], rgba16, 16u * 16u * 4u);
        g_tool_bank.has_wood[cls] = 1u;
    } else if (mat_slot < (int)VF_TOOL_ORE_COUNT) {
        memcpy(g_tool_bank.ore_rgba[cls][mat_slot], rgba16, 16u * 16u * 4u);
        g_tool_bank.has_ore[cls][mat_slot] = 1u;
    }
    vf_tool_rebuild_head_mask(&g_tool_bank, cls);
    resynth_all_tool_icons();
}

void resynth_all_tool_icons(void) {
    uint8_t rgba16[16u * 16u * 4u];
    for (uint32_t tid = 1u; tid < VF_TOOL_POOL_CAP; ++tid) {
        if (!g_tool_pool.used[tid]) continue;
        uint32_t cls = g_tool_pool.tool_class[tid];
        if (cls >= VF_TOOL_CLASS_COUNT) continue;
        uint16_t layer = g_tool_pool.tex_layer[tid];
        if (layer == 0u) {
            layer = (uint16_t)(VF_TOOL_DYN_TEX_BASE + tid);
            g_tool_pool.tex_layer[tid] = layer;
        }
        vf_tool_synth_tex16(&g_tool_bank, cls, g_tool_pool.ores[tid], rgba16);
        vf_vk_upload_sprite_rgba(layer, rgba16, 16u, 16u);
        vf_ui_upload_icon_tex(layer, rgba16);
    }
}

uint8_t vf_stone_forge_tool(int tool_class, const uint16_t ores[8]) {
    if (!ores || tool_class < 0 || tool_class >= (int)VF_TOOL_CLASS_COUNT) return 0u;
    uint8_t tid = 0u;
    for (uint32_t k = 0u; k < VF_TOOL_POOL_CAP - 1u; ++k) {
        uint8_t cand = (uint8_t)(((uint32_t)(g_tool_next_alloc - 1u + k) % (VF_TOOL_POOL_CAP - 1u)) + 1u);
        if (!g_tool_pool.used[cand]) {
            tid = cand;
            g_tool_next_alloc = (uint8_t)((cand % (VF_TOOL_POOL_CAP - 1u)) + 1u);
            break;
        }
    }
    if (tid == 0u) return 0u;

    vf_tool_stats_t st;
    vf_tool_compute_stats(ores, &st);

    g_tool_pool.used[tid]           = 1u;
    g_tool_pool.tool_class[tid]     = (uint8_t)tool_class;
    g_tool_pool.ore_mask[tid]       = st.ore_mask;
    g_tool_pool.fireproof[tid]      = st.fireproof;
    g_tool_pool.indigo_val[tid]     = st.indigo_val; /* 1 */
    g_tool_pool.tex_layer[tid]      = (uint16_t)(VF_TOOL_DYN_TEX_BASE + (uint32_t)tid);
    memcpy(g_tool_pool.ores[tid], ores, sizeof(uint16_t) * VF_TOOL_ORE_COUNT);
    g_tool_pool.max_durability[tid] = st.max_durability;
    g_tool_pool.durability[tid]     = st.max_durability;
    g_tool_pool.iron_power[tid]     = st.iron_power;
    g_tool_pool.silver_power[tid]   = st.silver_power;
    g_tool_pool.speed_mult[tid]     = st.speed_mult;
    g_tool_pool.artifact_power[tid] = st.artifact_power;
    g_tool_pool.mana_eff[tid]       = st.mana_eff;

    uint8_t rgba16[16u * 16u * 4u];
    vf_tool_synth_tex16(&g_tool_bank, (uint32_t)tool_class, ores, rgba16);
    uint16_t layer = g_tool_pool.tex_layer[tid];
    vf_vk_upload_sprite_rgba(layer, rgba16, 16u, 16u);
    vf_ui_upload_icon_tex(layer, rgba16);
    return tid;
}

int vf_stone_forge_tool_to_inv(int tool_class, const uint16_t ores[8]) {
    if (g_tool_rt_start == 0u || tool_class < 0 || tool_class >= (int)VF_TOOL_CLASS_COUNT) return -1;
    uint8_t tid = vf_stone_forge_tool(tool_class, ores);
    if (tid == 0u) return -1;
    uint16_t item_id = (uint16_t)(g_tool_rt_start + (uint16_t)tool_class);
    /* Prefer empty hotbar slot first, then main inventory, then replace selected */
    for (int i = 0; i < 36; ++i) {
        if (g_inv[i].count == 0u || g_inv[i].item_id == VF_ST_AIR) {
            g_inv[i].item_id = item_id;
            g_inv[i].count   = 1u;
            g_inv[i].flags   = tid;
            g_dirty_disk = 1;
            return i;
        }
    }
    free_slot_aux(g_inv[g_selected].item_id, g_inv[g_selected].flags);
    g_inv[g_selected].item_id = item_id;
    g_inv[g_selected].count   = 1u;
    g_inv[g_selected].flags   = tid;
    g_dirty_disk = 1;
    return g_selected;
}

uint16_t vf_stone_get_tool_tex(uint16_t item_id, uint8_t flags) {
    if (is_alloy_tool_item(item_id) && flags > 0u && g_tool_pool.used[flags]) {
        return g_tool_pool.tex_layer[flags];
    }
    return (item_id < g_block_def_count) ? g_block_defs[item_id].tex_faces[0] : 0u;
}

int vf_stone_get_tool_dura(uint16_t item_id, uint8_t flags, uint32_t *out_cur, uint32_t *out_max) {
    if (!is_alloy_tool_item(item_id) || flags == 0u || !g_tool_pool.used[flags]) return 0;
    if (out_cur) *out_cur = g_tool_pool.durability[flags];
    if (out_max) *out_max = g_tool_pool.max_durability[flags];
    return 1;
}

void vf_stone_get_tool_label(uint16_t item_id, uint8_t flags, char *out_buf, int buf_sz) {
    if (!out_buf || buf_sz <= 0) return;
    const char *base = vf_stone_get_block_name(item_id);
    if (!base) base = "tool";
    if (!is_alloy_tool_item(item_id) || flags == 0u || !g_tool_pool.used[flags]) {
        snprintf(out_buf, (size_t)buf_sz, "%s", base);
        return;
    }
    uint8_t tid = flags;
    snprintf(out_buf, (size_t)buf_sz, "%s [%u/%u | Ж:%.1f С:%.1f СК:%.1f М:%.1f]",
             base,
             (unsigned)g_tool_pool.durability[tid],
             (unsigned)g_tool_pool.max_durability[tid],
             (double)g_tool_pool.iron_power[tid],
             (double)g_tool_pool.silver_power[tid],
             (double)g_tool_pool.speed_mult[tid],
             (double)g_tool_pool.artifact_power[tid]);
}

uint8_t vf_stone_get_block_harvest(uint16_t blk_id) {
    uint16_t id = VF_CELL_ID(blk_id);
    return (id < VF_MAX_BLOCK_DEFS) ? g_block_harvest[id] : 0u;
}

int vf_stone_is_tool_item(uint16_t item_id) {
    return is_tool_item(item_id);
}


