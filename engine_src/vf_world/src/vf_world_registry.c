#include "vf_world_internal.h"

void set_block_def_tex_all(uint16_t blk, uint16_t tex) {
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


void init_block_defs(void) {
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

