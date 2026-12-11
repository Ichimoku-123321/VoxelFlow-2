#include "vf_world_internal.h"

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
    if (g_vf_hooks.upload_sprite_rgba) g_vf_hooks.upload_sprite_rgba(layer, rgba, 16u, 16u);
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
    if (g_vf_hooks.upload_tex_meta) g_vf_hooks.upload_tex_meta(meta, VF_TEX_META_LAYERS);
}

void vf_world_init_defs(void) {
    init_block_defs();
    finalize_block_defs_ssot();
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
