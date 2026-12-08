#define _POSIX_C_SOURCE 200809L
#include "vf_stone_world.h"
#if defined(__has_include)
#  if __has_include("vf_pantry_cubes.h")
#    include "vf_pantry_cubes.h"
#    define VF_HAS_PANTRY_CUBES 1
#  endif
#endif
#include "vf_phys_pool.h"
#include "vf_shape.h"
#include "vf_container.h"
#include "vf_flora.h"
#include "vf_tool.h"
#include "vf_redstone.h"
#include "vf_ui.h"
#include "vf_task_dag.h"
#include "vf_world_render.h"
#include "vf_vk_backend.h"
#include "vf_gl46.h"
#include "vf_render.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STONE_MAX_SECTIONS 16384u
#define STONE_HASH_CAP     32768u
#define STONE_SAVE_MAGIC_V1 0x56465331u /* 'VFS1' */
#define STONE_SAVE_MAGIC    0x56465332u /* 'VFS2' */

#define STATIC_FACE_LIMIT  VF_WORLD_MAX_FACES

typedef struct stone_sec {
    uint64_t  key;
    int32_t   sx, sy, sz;
    uint64_t  occ_mask[64]; /* 512B 1-bit occupancy grid: [y*4 + (z>>2)] bit ((z&3)*16 + x) */
    uint64_t *grav_mask;    /* Lazy 512B 1-bit gravity mask (sand/gravel) */
    uint64_t *support_mask; /* Lazy 512B 1-bit support-needed mask (torches) */
    uint8_t  *fluid_lvl;    /* Lazy 4KB: bits 5..6=type(1=water,2=lava), bit 4=falling, bits 0..2=level(0..7) */
    uint64_t *light_mask;   /* Lazy 512B 1-bit solid light emitter mask (glowstone, etc.) */
    uint64_t *shape_mask;   /* Lazy 512B 1-bit 3/20 SHAPE sub-voxel mask */
    uint64_t *flora_mask;   /* Lazy 512B 1-bit 5/20 FLORA GPU-instanced/growable mask */
    uint64_t  last_growth_tick; /* Last 600-tick flora growth pulse for this section */
    uint64_t *active_fluid; /* Lazy 512B 1-bit active fluid tick mask */
    uint64_t *next_fluid;   /* Lazy 512B double-buffered next-tick mask */
    uint16_t  palette[256];
    uint16_t  pal_len;
    uint8_t   bits_per_blk; /* 0 = pure, 2 = 1KB, 4 = 2KB, 8 = 4KB, 16 = 8KB */
    void     *blk_data;
    uint32_t  face_offset;
    uint32_t  face_count;
    uint32_t  face_cap;
    uint16_t *light_data;   /* 8 KB R4G4B4+Sky4 (allocated only for modified sections) */
    uint8_t   modified;
    uint8_t   dirty_light;
    uint8_t   dirty_mesh;
    uint8_t   meshed;
} stone_sec_t;

static stone_sec_t            *g_secs = NULL;
static int32_t                *g_hash = NULL;
static vf_draw_indirect_cmd_t *g_cmds = NULL;
static uint32_t                g_sec_cnt = 0;
static uint32_t                g_face_cursor = 0;
static uint16_t                g_tex[VF_ST_COUNT] = { 0, 1, 2, 0, 13, 14 };
static int                     g_inited = 0;
static int                     g_dirty_disk = 0;
static int                     g_occ_dirty = 1;
static char                    g_save_path[512] = "voxelflow_stone_world.bin";

/* Universal AoSoA<8> AVX1 Physics Pool (body 0 = player) */
static vf_phys_world_t g_phys;
static vf_dag_scheduler_t *g_dag = NULL;
static vf_frame_arena_t    g_mesh_arena;
static int                 g_mesh_arena_ready = 0;
static vf_solid_face_t    *g_worker_mesh_scratch = NULL;

#define VF_MAX_MESH_JOBS_PER_FRAME 2048u
typedef struct vf_mesh_job {
    int32_t          slot_idx;
    uint32_t         face_count;
    vf_solid_face_t *faces;
} vf_mesh_job_t;
static vf_mesh_job_t g_mesh_jobs[VF_MAX_MESH_JOBS_PER_FRAME];

/* Flat DOD block property table (O(1) lookup, read-only across worker threads) */
static vf_block_def_t g_block_defs[VF_MAX_BLOCK_DEFS];
static uint32_t g_block_def_count = VF_ST_COUNT;
static uint16_t g_water_blk_id    = 0u;
static uint16_t g_lava_blk_id     = 0u;
static uint16_t g_obsidian_blk_id = VF_ST_STONE;
#define VF_GRAV_RT_COUNT 18u
#define VF_GRAV_TEX_BASE 1000u
static uint16_t g_grav_rt_start   = 0u;
static const char *const VF_GRAV_RT_NAMES[VF_GRAV_RT_COUNT] = {
    "red_sand", "gravel",
    "white_concrete_powder", "orange_concrete_powder", "magenta_concrete_powder",
    "light_blue_concrete_powder", "yellow_concrete_powder", "lime_concrete_powder",
    "pink_concrete_powder", "gray_concrete_powder", "light_gray_concrete_powder",
    "cyan_concrete_powder", "purple_concrete_powder", "blue_concrete_powder",
    "brown_concrete_powder", "green_concrete_powder", "red_concrete_powder",
    "black_concrete_powder"
};

#define VF_SHAPE_RT_COUNT 31u
#define VF_SHAPE_TEX_BASE 1090u
static uint16_t g_shape_rt_start = 0u;
typedef struct vf_shape_rt_spec {
    const char *name;
    const char *full_cube_name;
    uint8_t     shape_kind;
    uint8_t     sound_group;
    uint16_t    hardness;
} vf_shape_rt_spec_t;

static const vf_shape_rt_spec_t VF_SHAPE_RT_SPECS[VF_SHAPE_RT_COUNT] = {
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

static vf_cont_pool_t g_cont;

/* Promote / Demote flat articulated chest lid bone pool (0 CPU when all chests closed) */
#define VF_CHEST_ANIM_MAX 16u
typedef struct vf_chest_anim {
    int32_t  wx, wy, wz;
    float    angle, prev_angle, vel, target;
    uint16_t lid_tex;
    uint16_t latch_tex;
    uint8_t  facing;
    uint8_t  conn4;
    uint8_t  render_mode; /* 0 = single, 1 = double master (renders full 30/16 lid + 1 latch), 2 = double slave (hides static lid only) */
    int8_t   partner_dx;
    int8_t   partner_dz;
    uint8_t  active;
} vf_chest_anim_t;
static vf_chest_anim_t g_chest_anims[VF_CHEST_ANIM_MAX];

static int32_t find_slot(int32_t sx, int32_t sy, int32_t sz);

static void chest_mark_sec_dirty(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s >= 0) g_secs[s].dirty_mesh = 1;
}

static uint8_t chest_is_lid_promoted(int32_t wx, int32_t wy, int32_t wz) {
    for (uint32_t i = 0u; i < VF_CHEST_ANIM_MAX; ++i) {
        if (g_chest_anims[i].active &&
            g_chest_anims[i].wx == wx && g_chest_anims[i].wy == wy && g_chest_anims[i].wz == wz) {
            return 1u;
        }
    }
    return 0u;
}

static void chest_cancel_anim_at(int32_t wx, int32_t wy, int32_t wz) {
    for (uint32_t i = 0u; i < VF_CHEST_ANIM_MAX; ++i) {
        if (g_chest_anims[i].active &&
            g_chest_anims[i].wx == wx && g_chest_anims[i].wy == wy && g_chest_anims[i].wz == wz) {
            g_chest_anims[i].active = 0u;
        }
    }
}

static void chest_promote_lid(int32_t wx, int32_t wy, int32_t wz, uint8_t facing, uint8_t conn4,
                              uint16_t lid_tex, uint16_t latch_tex, float target_angle,
                              uint8_t render_mode, int8_t pdx, int8_t pdz) {
    int32_t slot = -1;
    for (uint32_t i = 0u; i < VF_CHEST_ANIM_MAX; ++i) {
        if (g_chest_anims[i].active &&
            g_chest_anims[i].wx == wx && g_chest_anims[i].wy == wy && g_chest_anims[i].wz == wz) {
            g_chest_anims[i].target      = target_angle;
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

static void step_chest_anims(float dt) {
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
static uint16_t g_cont_rt_start = 0u;

typedef struct vf_cont_rt_spec {
    const char *name;
    uint8_t     cont_type;
    uint8_t     shape_kind;   /* 0 = opaque full cube, else VF_SHAPE_* */
    uint8_t     sound_group;
    uint8_t     slot_count;   /* 0 = stateless, 3/5/9/27 = persistent */
    uint16_t    hardness;
    uint16_t    tex_front;
    uint16_t    tex_side;
    uint16_t    tex_top;
    uint16_t    tex_bottom;
} vf_cont_rt_spec_t;

static const vf_cont_rt_spec_t VF_CONT_RT_SPECS[VF_CONT_RT_COUNT] = {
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

static inline uint8_t get_block_cont_type(uint16_t bid) {
    bid = VF_CELL_ID(bid);
    if (g_cont_rt_start > 0u && bid >= g_cont_rt_start && bid < g_cont_rt_start + VF_CONT_RT_COUNT) {
        return VF_CONT_RT_SPECS[bid - g_cont_rt_start].cont_type;
    }
    return VF_CONT_INVALID;
}

static inline uint8_t get_block_cont_slot_count(uint16_t bid) {
    bid = VF_CELL_ID(bid);
    if (g_cont_rt_start > 0u && bid >= g_cont_rt_start && bid < g_cont_rt_start + VF_CONT_RT_COUNT) {
        return VF_CONT_RT_SPECS[bid - g_cont_rt_start].slot_count;
    }
    return 0u;
}

static inline int is_shulker_block(uint16_t bid) {
    return get_block_cont_type(bid) == VF_CONT_SHULKER;
}

#define VF_FLUID_TEX_WATER      1020u
#define VF_FLUID_TEX_LAVA       1021u
#define VF_FLUID_TEX_WATER_ANIM 1024u /* 1024..1039 still, 1040..1055 flow */
#define VF_FLUID_TEX_LAVA_ANIM  1056u /* 1056..1071 still, 1072..1087 flow */
#define VF_FLUID_NONE      0u
#define VF_FLUID_WATER     1u
#define VF_FLUID_LAVA      2u
#define VF_FLUID_TYPE(f)   (((uint32_t)(f) >> 5u) & 3u)
#define VF_FLUID_FALL(f)   (((uint32_t)(f) >> 4u) & 1u)
#define VF_FLUID_LVL(f)    ((uint32_t)(f) & 7u)
#define VF_FLUID_PACK(ty, lvl, fl) ((uint8_t)((((ty) & 3u) << 5u) | (((fl) & 1u) << 4u) | ((lvl) & 7u)))

static void set_block_def_tex_all(uint16_t blk, uint16_t tex) {
    for (int f = 0; f < 6; ++f) g_block_defs[blk].tex_faces[f] = tex;
}


/* ============================================================================
 * 5/20 FLORA — 28 Flora Blocks + 3 Tree Log Helpers (Texture Layers 1200..1246)
 * ============================================================================ */
#define VF_FLORA_RT_COUNT 31u
#define VF_FLORA_TEX_BASE 1200u
static uint16_t g_flora_rt_start    = 0u;
static uint16_t g_flora_farmland_id = 0u;
static uint16_t g_flora_tallgrass_id = 0u;
static uint16_t g_flora_oak_sap_id   = 0u;
static uint16_t g_flora_birch_sap_id = 0u;
static uint16_t g_flora_spruce_sap_id = 0u;
static uint16_t g_flora_oak_leaf_id   = 0u;
static uint16_t g_flora_birch_leaf_id = 0u;
static uint16_t g_flora_spruce_leaf_id = 0u;
static uint16_t g_flora_oak_log_id    = 0u;
static uint16_t g_flora_birch_log_id  = 0u;
static uint16_t g_flora_spruce_log_id = 0u;
static uint16_t g_flora_wheat_id      = 0u;
static uint16_t g_flora_carrots_id    = 0u;
static uint16_t g_flora_potatoes_id   = 0u;
static uint16_t g_flora_sugarcane_id  = 0u;
static uint16_t g_flora_cactus_id     = 0u;
static uint16_t g_flora_bamboo_id     = 0u;
static uint16_t g_flora_vine_id       = 0u;

typedef struct vf_flora_rt_spec {
    const char *name;
    uint16_t    tex_side;
    uint16_t    tex_top;
    uint16_t    tex_bot;
    uint8_t     flora_kind;  /* VF_FLORA_KIND_* for non-solid, 0xFF for full cube */
    uint8_t     tint_id;     /* VF_FLORA_TINT_* */
    uint8_t     max_stage;   /* 0 = non-staged, 3 or 7 for crops */
    uint8_t     is_cube;     /* 1 = solid cube (farmland, cactus, leaves, logs) */
    uint8_t     cat;         /* VF_CAT_FLORA or VF_CAT_CUBE */
    uint8_t     emits_light;
    uint16_t    hardness;
} vf_flora_rt_spec_t;

static const vf_flora_rt_spec_t VF_FLORA_RT_SPECS[VF_FLORA_RT_COUNT] = {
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

static vf_footprint_map_t g_footprints;
static vf_sapling_heap_t  g_sapling_heap;
static uint32_t           g_flora_sec_cursor = 0u;
static vf_flora_inst_t    g_flora_insts[65536];

static inline int is_flora_rt_block(uint16_t bid) {
    return (g_flora_rt_start > 0u && bid >= g_flora_rt_start && bid < g_flora_rt_start + VF_FLORA_RT_COUNT);
}
static inline const vf_flora_rt_spec_t *get_flora_spec(uint16_t bid) {
    return is_flora_rt_block(bid) ? &VF_FLORA_RT_SPECS[bid - g_flora_rt_start] : NULL;
}


/* ============================================================================
 * 6/20 LIGHT — 14 Runtime Light Blocks (Texture Layers 1248..1263)
 *  - 3D Torches (floor + wall), Lanterns (floor + hanging), Candles (1..4 stack),
 *    Campfires (crossed logs + glowing fire), Sea Lantern, Shroomlight,
 *    Jack o'Lantern, Redstone Lamp, Ochre/Verdant Froglights
 * ============================================================================ */
#define VF_LIGHT_RT_COUNT 14u
static uint16_t g_light_rt_start  = 0u;
static uint16_t g_light_candle_id = 0u;

typedef struct vf_light_rt_spec {
    const char *name;
    uint16_t    tex_front;
    uint16_t    tex_side;
    uint16_t    tex_top;
    uint8_t     shape_kind; /* VF_SHAPE_TORCH/LANTERN/CANDLE/CAMPFIRE or 0 for full cube */
    uint8_t     r, g, b;
    uint8_t     radius;
    uint8_t     flicker;
    uint8_t     sound_group;
    uint16_t    hardness;
} vf_light_rt_spec_t;

static const vf_light_rt_spec_t VF_LIGHT_RT_SPECS[VF_LIGHT_RT_COUNT] = {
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

static inline int is_light_rt_block(uint16_t bid) {
    return (g_light_rt_start > 0u && bid >= g_light_rt_start && bid < g_light_rt_start + VF_LIGHT_RT_COUNT);
}
static inline const vf_light_rt_spec_t *get_light_spec(uint16_t bid) {
    return is_light_rt_block(bid) ? &VF_LIGHT_RT_SPECS[bid - g_light_rt_start] : NULL;
}


/* ============================================================================
 * 7/20 FLUID_BUCKET — Powder Snow + 11 Bucket Items (Texture Layers 1264..1275)
 *  - Pure DOD: zero objects, power-of-2 stack shifts, strict water-only waterlogging
 * ============================================================================ */
#define VF_BUCKET_RT_COUNT 12u
static uint16_t g_bucket_rt_start    = 0u;
static uint16_t g_powder_snow_id     = 0u;
static uint16_t g_bucket_empty_id    = 0u;
static uint16_t g_bucket_water_id    = 0u;
static uint16_t g_bucket_lava_id     = 0u;
static uint16_t g_bucket_snow_id     = 0u;
static uint16_t g_bucket_milk_id     = 0u;
static uint16_t g_bucket_mob_start   = 0u; /* 6 mob buckets: cod..tadpole */
static int      g_dyn_light_shift    = 4;  /* Power-of-2 dropped light cap: 1u << shift (4..128, default 16) */

typedef struct vf_bucket_rt_spec {
    const char *name;
    uint16_t    tex;
    uint8_t     stack_shift; /* 4 -> 16 (empty bucket), 0 -> 1 (full buckets), 6 -> 64 (powder_snow) */
    uint8_t     is_block;    /* 1 = powder_snow block, 0 = bucket item */
} vf_bucket_rt_spec_t;

static const vf_bucket_rt_spec_t VF_BUCKET_RT_SPECS[VF_BUCKET_RT_COUNT] = {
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

static inline int is_bucket_item(uint16_t bid) {
    return (g_bucket_empty_id > 0u && bid >= g_bucket_empty_id && bid < g_bucket_rt_start + VF_BUCKET_RT_COUNT);
}
static inline int is_single_stack_bucket(uint16_t bid) {
    return (g_bucket_water_id > 0u && bid >= g_bucket_water_id && bid < g_bucket_rt_start + VF_BUCKET_RT_COUNT);
}
static inline int is_mob_bucket_item(uint16_t bid) {
    return (g_bucket_mob_start > 0u && bid >= g_bucket_mob_start && bid < g_bucket_rt_start + VF_BUCKET_RT_COUNT);
}
/* Strict water-only waterlogging predicate (never allows lava inside chests/stairs/fences!) */
static inline int is_waterloggable_block(uint16_t bid) {
    if (bid == VF_ST_AIR || bid >= g_block_def_count) return 0;
    const vf_block_def_t *d = &g_block_defs[bid];
    if (d->category == VF_CAT_SHAPE) return 1;
    if (d->category == VF_CAT_CONTAINER && (d->flags & VF_BLK_F_CUSTOM_MODEL)) return 1;
    if (d->category == VF_CAT_LIGHT && (d->orient_mode == VF_SHAPE_LANTERN || d->orient_mode == VF_SHAPE_CANDLE)) return 1;
    return 0;
}


/* ============================================================================
 * 9/20 TOOL_HARVEST — 4 Alloy Tools + 3 Vanilla Utilities (Layers 1280..1286)
 *  - Dynamic forged tool icons live in layers 1536..1791 (256-slot SoA pool)
 *  - 1-byte per-block harvest LUT: bits 0..5 = tools, bit 6 = IRON, bit 7 = SILVER
 * ============================================================================ */
#define VF_TOOL_RT_COUNT 7u
static uint16_t g_tool_rt_start  = 0u;
static uint16_t g_tool_pick_id   = 0u;
static uint16_t g_tool_axe_id    = 0u;
static uint16_t g_tool_shovel_id = 0u;
static uint16_t g_tool_hoe_id    = 0u;
static uint16_t g_tool_shears_id = 0u;
static uint16_t g_tool_brush_id  = 0u;
static uint16_t g_tool_flint_id  = 0u;

static uint8_t             g_block_harvest[VF_MAX_BLOCK_DEFS];
static vf_tool_pool_t      g_tool_pool;
static vf_tool_tmpl_bank_t g_tool_bank;
static uint8_t             g_tool_next_alloc = 1u;

typedef struct vf_tool_rt_spec {
    const char *name;
    uint16_t    tex;
    uint8_t     harv_bit;
    uint8_t     is_alloy;
} vf_tool_rt_spec_t;

static const vf_tool_rt_spec_t VF_TOOL_RT_SPECS[VF_TOOL_RT_COUNT] = {
    { "pickaxe",         1280u, VF_HARV_PICKAXE, 1u },
    { "axe",             1281u, VF_HARV_AXE,     1u },
    { "shovel",          1282u, VF_HARV_SHOVEL,  1u },
    { "hoe",             1283u, VF_HARV_HOE,     1u },
    { "shears",          1284u, VF_HARV_SHEARS,  0u },
    { "brush",           1285u, VF_HARV_BRUSH,   0u },
    { "flint_and_steel", 1286u, 0u,              0u }
};

static inline int is_tool_item(uint16_t bid) {
    return (g_tool_rt_start > 0u && bid >= g_tool_rt_start && bid < g_tool_rt_start + VF_TOOL_RT_COUNT);
}
static inline int is_alloy_tool_item(uint16_t bid) {
    return (g_tool_rt_start > 0u && bid >= g_tool_rt_start && bid < g_tool_rt_start + VF_TOOL_CLASS_COUNT);
}
static inline uint8_t tool_class_from_item(uint16_t bid) {
    return is_alloy_tool_item(bid) ? (uint8_t)(bid - g_tool_rt_start) : 0u;
}
static inline uint8_t tool_harv_bit_from_item(uint16_t bid) {
    return is_tool_item(bid) ? VF_TOOL_RT_SPECS[bid - g_tool_rt_start].harv_bit : 0u;
}
static inline void tool_pool_free_id(uint8_t tid) {
    if (tid > 0u) g_tool_pool.used[tid] = 0u;
}
static inline void free_slot_aux(uint16_t item_id, uint8_t flags) {
    if (flags == 0u) return;
    if (is_shulker_block(item_id)) vf_shulker_bag_free(&g_cont, flags);
    else if (is_alloy_tool_item(item_id)) tool_pool_free_id(flags);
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


/* ============================================================================
 * 8A/20 REDSTONE — 20 Runtime Blocks (Layers 1296..1320) + Compiled DOD Graph
 * ============================================================================ */
#define VF_RS_RT_COUNT 26u
static uint16_t            g_rs_rt_start = 0u;
static vf_rs_world_t       g_rs;
static vf_punchcard_pool_t g_bb_cards;
static vf_drum_pool_t      g_bb_drums;
static int                 g_open_drum = -1;
static int                 g_bb_tex_uploaded = 0;

static void bb_ensure_procedural_textures(void) {
    if (g_bb_tex_uploaded) return;
    if (!vf_stone_is_gl_ok()) return;
    uint8_t rgba16[16u * 16u * 4u];
    for (uint32_t layer = VF_RS8B_TEX_BASE; layer < VF_RS8B_TEX_BASE + 16u; ++layer) {
        vf_bb_gen_tex16(layer, rgba16);
        vf_world_gl_upload_sprite_bc1(layer, rgba16, 16u, 16u);
        vf_ui_upload_icon_tex(layer, rgba16);
    }
    g_bb_tex_uploaded = 1;
}

typedef struct vf_rs_rt_spec {
    const char *name;
    uint16_t    tex_off;
    uint16_t    tex_on;
    uint8_t     rs_kind;
    uint8_t     is_cube; /* 1 = solid voxel cube, 0 = custom instanced model (zero dirty_mesh!) */
} vf_rs_rt_spec_t;

static const vf_rs_rt_spec_t VF_RS_RT_SPECS[VF_RS_RT_COUNT] = {
    { "redstone_wire",        1296u, 1296u, VF_RS_KIND_WIRE,          0u },
    { "redstone_block",       1297u, 1297u, VF_RS_KIND_BLOCK,         1u },
    { "redstone_torch",       1298u, 1299u, VF_RS_KIND_TORCH,         0u },
    { "repeater",             1300u, 1301u, VF_RS_KIND_REPEATER,      0u },
    { "comparator",           1302u, 1303u, VF_RS_KIND_COMPARATOR,    0u },
    { "lever",                1304u, 1304u, VF_RS_KIND_LEVER,         0u },
    { "stone_button",         1305u, 1305u, VF_RS_KIND_BUTTON,        0u },
    { "oak_button",           1306u, 1306u, VF_RS_KIND_BUTTON,        0u },
    { "stone_pressure_plate", 1305u, 1305u, VF_RS_KIND_PLATE,         0u },
    { "oak_pressure_plate",   1306u, 1306u, VF_RS_KIND_PLATE,         0u },
    { "observer",             1307u, 1308u, VF_RS_KIND_OBSERVER,      1u },
    { "piston",               1310u, 1312u, VF_RS_KIND_PISTON,        1u },
    { "sticky_piston",        1311u, 1312u, VF_RS_KIND_STICKY_PISTON, 1u },
    { "iron_door",            1313u, 1313u, VF_RS_KIND_DOOR,          0u },
    { "oak_door",             1325u, 1325u, VF_RS_KIND_DOOR,          0u },
    { "tnt",                  1314u, 1315u, VF_RS_KIND_TNT,           1u },
    { "daylight_detector",    1316u, 1316u, VF_RS_KIND_DAYLIGHT,      1u },
    { "target",               1317u, 1317u, VF_RS_KIND_TARGET,        1u },
    { "tripwire_hook",        1318u, 1318u, VF_RS_KIND_TRIPWIRE,      0u },
    { "note_block",           1319u, 1319u, VF_RS_KIND_NOTEBLOCK,     1u },
    { "redstone_bus",         VF_RS8B_TEX_BUS_OFF,  VF_RS8B_TEX_BUS_ON,   VF_RS_KIND_BUS,  0u },
    { "redstone_mux",         VF_RS8B_TEX_MUX,      VF_RS8B_TEX_MUX,      VF_RS_KIND_MUX,  0u },
    { "redstone_reg",         VF_RS8B_TEX_REG,      VF_RS8B_TEX_REG,      VF_RS_KIND_REG,  0u },
    { "redstone_alu",         VF_RS8B_TEX_ALU_BASE, VF_RS8B_TEX_ALU_BASE, VF_RS_KIND_ALU,  0u },
    { "babbage_drum",         VF_RS8B_TEX_DRUM_SIDE,VF_RS8B_TEX_DRUM_TOP, VF_RS_KIND_DRUM, 1u },
    { "punch_card",           VF_RS8B_TEX_PUNCHCARD,VF_RS8B_TEX_PUNCHCARD,VF_RS_KIND_NONE, 0u }
};

static inline int is_rs_block(uint16_t bid) {
    return (g_rs_rt_start > 0u && bid >= g_rs_rt_start && bid < g_rs_rt_start + VF_RS_RT_COUNT);
}

static inline uint8_t rs_kind_for_block(uint16_t bid) {
    if (is_rs_block(bid)) return VF_RS_RT_SPECS[bid - g_rs_rt_start].rs_kind;
    if (bid > 0u && bid < g_block_def_count) {
        const vf_block_def_t *d = &g_block_defs[bid];
        if (d->category == VF_CAT_CONTAINER) {
            uint8_t ct = get_block_cont_type(bid);
            if (ct == VF_CONT_HOPPER || ct == VF_CONT_DISPENSER) {
                return VF_RS_KIND_CONTAINER_IO;
            }
        }
        if (d->category == VF_CAT_LIGHT) {
            const char *nm = vf_stone_get_block_name(bid);
            if (nm && strstr(nm, "redstone_lamp") != NULL) return VF_RS_KIND_LAMP;
        }
        if (d->category == VF_CAT_SHAPE && d->orient_mode == VF_SHAPE_TRAPDOOR) {
            return VF_RS_KIND_DOOR;
        }
    }
    return VF_RS_KIND_NONE;
}

static void rs_sync_block_at(int32_t wx, int32_t wy, int32_t wz, uint16_t cell) {
    uint16_t bid  = VF_CELL_ID(cell);
    uint8_t  meta = VF_CELL_META(cell);
    uint8_t  rk   = rs_kind_for_block(bid);
    uint8_t  param = (rk == VF_RS_KIND_REPEATER) ? 1u : 0u;
    uint16_t prev_id = vf_rs_find(&g_rs, 0u, wx, wy, wz);
    if (prev_id != VF_RS_NONE && g_rs.kind[prev_id] == VF_RS_KIND_DRUM && rk != VF_RS_KIND_DRUM) {
        uint8_t d = g_rs.drum_id[prev_id];
        if (d < VF_BB_MAX_DRUMS) {
            vf_bb_card_free(&g_bb_cards, g_bb_drums.card_id[d]);
            vf_bb_drum_free(&g_bb_drums, d);
            memset(g_rs.drum_port_out[d], 0, VF_BB_PORTS);
            if (g_open_drum == (int)d) g_open_drum = -1;
        }
    }
    uint16_t nid = vf_rs_set_node(&g_rs, 0u, wx, wy, wz, rk, meta & 7u, param);
    if (nid != VF_RS_NONE && rk == VF_RS_KIND_DRUM && g_rs.drum_id[nid] == 0xFFu) {
        uint8_t d = vf_bb_drum_alloc(&g_bb_drums, nid);
        g_rs.drum_id[nid] = d;
        if (d < VF_BB_MAX_DRUMS) {
            uint8_t cid = vf_bb_card_alloc(&g_bb_cards, "COUNTER_255");
            if (cid > 0u) {
                vf_bb_card_load_preset(&g_bb_cards, cid, 0);
                g_bb_drums.card_id[d] = cid;
            }
        }
    }

    /* Notify adjacent Observers looking at (wx, wy, wz) -> 2-tick pulse 15 */
    for (int d = 0; d < 6; ++d) {
        uint16_t oid = vf_rs_find(&g_rs, 0u, wx + VF_RS_DX[d], wy + VF_RS_DY[d], wz + VF_RS_DZ[d]);
        if (oid != VF_RS_NONE && g_rs.kind[oid] == VF_RS_KIND_OBSERVER && g_rs.facing[oid] == (uint8_t)d) {
            g_rs.net_val[oid] = 15u;
            g_rs.state[oid]   = 15u;
            vf_rs_wake_island(&g_rs, g_rs.island_id[oid]);
            vf_rs_schedule(&g_rs, oid, g_rs.island_id[oid], 0u, 1u, 3u);
        }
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
        if (sp->rs_kind == VF_RS_KIND_PISTON || sp->rs_kind == VF_RS_KIND_STICKY_PISTON) {
            g_block_defs[rid].tex_faces[0] = sp->tex_on;
            g_block_defs[rid].tex_faces[1] = sp->tex_on;
            g_block_defs[rid].tex_faces[2] = sp->tex_on;
            g_block_defs[rid].tex_faces[3] = sp->tex_on;
            g_block_defs[rid].tex_faces[4] = sp->tex_off;
        } else if (sp->rs_kind == VF_RS_KIND_TNT) {
            g_block_defs[rid].tex_faces[4] = sp->tex_on;
            g_block_defs[rid].tex_faces[5] = sp->tex_on;
        } else if (sp->rs_kind == VF_RS_KIND_OBSERVER) {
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
        g_block_defs[rid].max_stack_shift = 6u;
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

/* Sparse HP table ONLY for damaged world blocks (0 bytes for intact blocks) */
#define SP_DMG_CAP 4096u
typedef struct dmg_slot {
    uint64_t key;
    int32_t  wx, wy, wz;
    float    hp;
    float    max_hp;
    float    cool_timer; /* 20s without damage -> cools down & restores full HP */
    uint8_t  used;
} dmg_slot_t;
static dmg_slot_t g_dmg_hp[SP_DMG_CAP];

#define VF_GRAV_Q_CAP  1024u
#define VF_GRAV_Q_MASK (VF_GRAV_Q_CAP - 1u)
typedef struct grav_q_entry { int32_t x, y, z; uint8_t delay; } grav_q_entry_t;
static grav_q_entry_t g_grav_q[VF_GRAV_Q_CAP];
static uint32_t g_grav_head = 0u, g_grav_tail = 0u;

static void enqueue_grav_check(int32_t wx, int32_t wy, int32_t wz, uint8_t delay) {
    uint32_t next = (g_grav_tail + 1u) & VF_GRAV_Q_MASK;
    if (next == g_grav_head) return;
    g_grav_q[g_grav_tail].x = wx;
    g_grav_q[g_grav_tail].y = wy;
    g_grav_q[g_grav_tail].z = wz;
    g_grav_q[g_grav_tail].delay = delay;
    g_grav_tail = next;
}
static int32_t    g_destroy_tex[10] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };

void vf_stone_set_destroy_stages(const int32_t stages10[10]) {
    if (!stages10) return;
    for (int i = 0; i < 10; ++i) g_destroy_tex[i] = stages10[i];
}

static uint64_t pack_blk_key(int32_t x, int32_t y, int32_t z) {
    uint64_t ux = (uint64_t)(x & 0x1FFFFF);
    uint64_t uy = (uint64_t)(y & 0x3FF);
    uint64_t uz = (uint64_t)(z & 0x1FFFFF);
    return (ux << 31) | (uy << 21) | uz | (1ULL << 63);
}
static float g_accum = 0.0f;
static int   g_prev_jump_tick = 0;
static uint32_t g_space_tap_ticks = 0u;
static uint64_t g_world_tick = 0ULL;
static float g_time_u = 0.08f;      /* [0,1): 0=sunrise, 1/3=noon(20m), 2/3=sunset(40m), 5/6=midnight(50m) */
static float g_time_scale = 1.0f;   /* 1.0 = real 40m day + 20m night (3600s cycle) */
static double g_moon_sec = 2100.0;  /* Decoupled moon orbit timer (3780s period) */
static float g_sky_clear[3] = { 0.35f, 0.56f, 0.85f };
static float g_blur_amount = 0.0f;
static int   g_selected = 0; /* active hotbar slot 0..8 */
static int   g_creative_mode = 0; /* Toggled via ~ (SDL_SCANCODE_GRAVE) */
static float g_mine_prog_ui  = 0.0f;
static vf_inv_slot_t g_inv[36];
static vf_inv_slot_t g_inv_cursor = { 0, 0, 0 };
static int   g_hit_valid = 0;
static int32_t g_hit_x = 0, g_hit_y = 0, g_hit_z = 0;
static int32_t g_hit_nx = 0, g_hit_ny = 0, g_hit_nz = 0;
static float g_hit_fx = 0.5f, g_hit_fy = 0.5f, g_hit_fz = 0.5f;
static float g_cam_step_offset = 0.0f;
static int   g_player_sneaking = 0;
static float g_last_yaw = 0.0f, g_last_pitch = 0.0f;

static uint64_t pack_key(int32_t sx, int32_t sy, int32_t sz) {
    uint64_t ux = (uint64_t)(sx & 0x1FFFFF);
    uint64_t uy = (uint64_t)(sy & 0x3FF);
    uint64_t uz = (uint64_t)(sz & 0x1FFFFF);
    return (ux << 31) | (uy << 21) | uz | (1ULL << 63);
}

static uint32_t hash_u64(uint64_t k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    return (uint32_t)(k & (STONE_HASH_CAP - 1u));
}

static int32_t find_slot(int32_t sx, int32_t sy, int32_t sz) {
    uint64_t key = pack_key(sx, sy, sz);
    uint32_t idx = hash_u64(key);
    for (uint32_t p = 0; p < STONE_HASH_CAP; ++p) {
        int32_t s = g_hash[idx];
        if (s < 0) return -1;
        if (g_secs[s].key == key) return s;
        idx = (idx + 1u) & (STONE_HASH_CAP - 1u);
    }
    return -1;
}

static void init_untouched_occ(stone_sec_t *sec) {
    uint64_t val = (sec->sy < 0) ? ~0ULL : 0ULL;
    for (int i = 0; i < 64; ++i) sec->occ_mask[i] = val;
}

static int32_t get_or_alloc_slot(int32_t sx, int32_t sy, int32_t sz) {
    int32_t s = find_slot(sx, sy, sz);
    if (s >= 0) return s;
    if (g_sec_cnt >= STONE_MAX_SECTIONS) return -1;
    s = (int32_t)(g_sec_cnt++);
    uint64_t key = pack_key(sx, sy, sz);
    uint32_t idx = hash_u64(key);
    while (g_hash[idx] >= 0) idx = (idx + 1u) & (STONE_HASH_CAP - 1u);
    g_hash[idx] = s;
    memset(&g_secs[s], 0, sizeof(stone_sec_t));
    g_secs[s].key = key;
    g_secs[s].sx  = sx;
    g_secs[s].sy  = sy;
    g_secs[s].sz  = sz;
    init_untouched_occ(&g_secs[s]);
    return s;
}

/* --- 2-bit / 4-bit / 16-bit Palette Block Storage --- */
static uint16_t sec_read_blk(const stone_sec_t *sec, uint32_t idx) {
    if (sec->bits_per_blk == 0 || !sec->blk_data) {
        return (sec->sy < 0) ? (uint16_t)VF_ST_STONE : (uint16_t)VF_ST_AIR;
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

static void sec_write_blk(stone_sec_t *sec, uint32_t x, uint32_t y, uint32_t z, uint16_t blk) {
    uint32_t idx = (y << 8u) | (z << 4u) | x;
    if (sec->bits_per_blk == 0) {
        sec->palette[0] = (sec->sy < 0) ? (uint16_t)VF_ST_STONE : (uint16_t)VF_ST_AIR;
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


static int world_has_grav_bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].grav_mask) return 0;
    uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
    return (int)((g_secs[s].grav_mask[(y << 2u) | (z >> 2u)] >> (((z & 3u) << 4u) | x)) & 1ULL);
}


static int world_has_shape_bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].shape_mask) return 0;
    uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
    return (int)((g_secs[s].shape_mask[(y << 2u) | (z >> 2u)] >> (((z & 3u) << 4u) | x)) & 1ULL);
}

static int world_has_flora_bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].flora_mask) return 0;
    uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
    return (int)((g_secs[s].flora_mask[(y << 2u) | (z >> 2u)] >> (((z & 3u) << 4u) | x)) & 1ULL);
}

static int world_has_support_bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].support_mask) return 0;
    uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
    return (int)((g_secs[s].support_mask[(y << 2u) | (z >> 2u)] >> (((z & 3u) << 4u) | x)) & 1ULL);
}

/* 1-bit O(1) world solidity query for Swept AABB physics */
static int is_world_solid_1bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = find_slot(sx, sy, sz);
    if (s >= 0) {
        uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
        uint64_t w = g_secs[s].occ_mask[(y << 2u) | (z >> 2u)];
        return (int)((w >> (((z & 3u) << 4u) | x)) & 1ULL);
    }
    return (wy < 0) ? 1 : 0;
}

static uint16_t get_block_world(int32_t wx, int32_t wy, int32_t wz) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = find_slot(sx, sy, sz);
    if (s >= 0 && g_secs[s].blk_data) {
        uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
        return sec_read_blk(&g_secs[s], (y << 8u) | (z << 4u) | x);
    }
    return (wy < 0) ? (uint16_t)VF_ST_STONE : (uint16_t)VF_ST_AIR;
}

static uint16_t get_light_world(int32_t wx, int32_t wy, int32_t wz) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = find_slot(sx, sy, sz);
    if (s >= 0 && g_secs[s].light_data) {
        uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
        return g_secs[s].light_data[(y << 8u) | (z << 4u) | x];
    }
    return (wy >= 0) ? 0xF000u : 0x0000u;
}

static void solve_section_light_cross(int32_t slot_idx) {
    stone_sec_t *sec = &g_secs[slot_idx];
    if (!sec->light_data) {
        sec->light_data = (uint16_t *)calloc(VF_CHUNK_VOXELS, sizeof(uint16_t));
        if (!sec->light_data) return;
    }

    static _Alignas(64) vf_light_section_t ls;
    vf_light_clear(&ls);

    int32_t bx0 = sec->sx * 16, by0 = sec->sy * 16, bz0 = sec->sz * 16;
    for (uint32_t y = 0; y < 16u; ++y) {
        for (uint32_t z = 0; z < 16u; ++z) {
            uint64_t w = sec->occ_mask[(y << 2u) | (z >> 2u)];
            ls.opaque_rows[y][z] = (uint16_t)((w >> ((z & 3u) << 4u)) & 0xFFFFu);
        }
    }

    /* Seed sky light from above & cross-chunk boundaries */
    for (uint32_t z = 0; z < 16u; ++z) {
        for (uint32_t x = 0; x < 16u; ++x) {
            uint16_t above = get_light_world(bx0 + (int32_t)x, by0 + 16, bz0 + (int32_t)z);
            uint8_t sky = (uint8_t)((above >> 12) & 15u);
            for (int y = 15; y >= 0; --y) {
                if ((ls.opaque_rows[y][z] >> x) & 1u) { sky = 0u; break; }
                if (sky > 0u) {
                    vf_light_add_emitter(&ls, x, (uint32_t)y, z, 0u, 0u, 0u, sky);
                }
            }
        }
    }

    /* Cross-chunk horizontal & bottom boundary seeding */
    for (uint32_t y = 0; y < 16u; ++y) {
        for (uint32_t a = 0; a < 16u; ++a) {
            static const int8_t BDIR[4][2] = { {-1,0}, {1,0}, {0,-1}, {0,1} };
            uint32_t bx[4] = { 0u, 15u, a, a };
            uint32_t bz[4] = { a, a, 0u, 15u };
            for (int d = 0; d < 4; ++d) {
                if ((ls.opaque_rows[y][bz[d]] >> bx[d]) & 1u) continue;
                uint16_t nb = get_light_world(bx0 + (int32_t)bx[d] + BDIR[d][0],
                                              by0 + (int32_t)y,
                                              bz0 + (int32_t)bz[d] + BDIR[d][1]);
                uint8_t r = (uint8_t)(nb & 15u), g = (uint8_t)((nb >> 4) & 15u);
                uint8_t b = (uint8_t)((nb >> 8) & 15u), sk = (uint8_t)((nb >> 12) & 15u);
                r = (r > 1u) ? (r - 1u) : 0u;
                g = (g > 1u) ? (g - 1u) : 0u;
                b = (b > 1u) ? (b - 1u) : 0u;
                sk = (sk > 1u) ? (sk - 1u) : 0u;
                if (r | g | b | sk) vf_light_add_emitter(&ls, bx[d], y, bz[d], r, g, b, sk);
            }
        }
    }

    vf_light_solve_floodfill(&ls);
    memcpy(sec->light_data, ls.cells, sizeof(ls.cells));
    sec->dirty_light = 0;
    sec->dirty_mesh  = 1;
}

/* --- Binary Greedy Meshing (w x h up to 16x16 per face) for SEC_MIXED --- */

static uint16_t get_oriented_face_tex(uint16_t cell, uint32_t dir) {
    uint16_t bid = VF_CELL_ID(cell);
    const vf_block_def_t *def = &g_block_defs[(bid < VF_MAX_BLOCK_DEFS) ? bid : 0u];
    if (bid != 0u && bid == g_flora_farmland_id && dir == 4u) {
        return (VF_CELL_META(cell) & 1u) ? 1217u : 1216u;
    }
    if (def->category != VF_CAT_CONTAINER) return def->tex_faces[dir];
    uint8_t ctype = get_block_cont_type(bid);
    uint8_t meta  = VF_CELL_META(cell);
    if (ctype == VF_CONT_FURNACE || ctype == VF_CONT_BLAST || ctype == VF_CONT_SMOKER) {
        uint32_t facing = meta & 3u;
        int lit = (meta >> 2u) & 1;
        if (dir == facing) return (uint16_t)(def->tex_faces[0] + (lit ? 1u : 0u));
        if (dir < 4u) return def->tex_faces[2];
        return def->tex_faces[dir];
    }
    if (ctype == VF_CONT_CHEST || ctype == VF_CONT_ENDER) {
        uint32_t facing = meta & 3u;
        if (dir == facing) return def->tex_faces[0];
        if (dir < 4u) return def->tex_faces[2];
        return def->tex_faces[dir];
    }
    if (ctype == VF_CONT_BARREL) {
        uint32_t facing = meta & 7u;
        if (facing > 5u) facing = 4u;
        uint32_t opp = facing ^ 1u;
        if (dir == facing) return def->tex_faces[4];
        if (dir == opp)    return def->tex_faces[5];
        return def->tex_faces[2];
    }
    if (ctype == VF_CONT_DISPENSER) {
        uint32_t facing = meta & 7u;
        if (facing > 5u) facing = 0u;
        if (dir == facing) return def->tex_faces[0];
        return (dir >= 4u) ? def->tex_faces[4] : def->tex_faces[2];
    }
    return def->tex_faces[dir];
}

static uint32_t greedy_mesh_mixed(const stone_sec_t *sec, vf_solid_face_t *out, uint32_t max_faces) {
    uint32_t fcnt = 0;
    int32_t bx0 = sec->sx * 16, by0 = sec->sy * 16, bz0 = sec->sz * 16;

    /* 6 directions: 0:+Z, 1:-Z, 2:+X, 3:-X, 4:+Y, 5:-Y */
    static const int8_t DN[6][3] = {
        {0,0,1}, {0,0,-1}, {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}
    };

    for (uint32_t dir = 0; dir < 6u; ++dir) {
        for (int slice = 0; slice < 16; ++slice) {
            uint16_t tex_grid[16][16];
            uint16_t mat_grid[16][16];
            uint16_t mask[16];
            memset(mask, 0, sizeof(mask));

            for (int v = 0; v < 16; ++v) {
                for (int u = 0; u < 16; ++u) {
                    int x = 0, y = 0, z = 0;
                    if (dir < 2u)      { x = u; y = v; z = slice; } /* +Z/-Z: u=X, v=Y */
                    else if (dir < 4u) { z = u; y = v; x = slice; } /* +X/-X: u=Z, v=Y */
                    else               { x = u; z = v; y = slice; } /* +Y/-Y: u=X, v=Z */

                    uint16_t cell = sec_read_blk(sec, ((uint32_t)y << 8u) | ((uint32_t)z << 4u) | (uint32_t)x);
                    uint16_t blk = VF_CELL_ID(cell);
                    const vf_block_def_t *def = &g_block_defs[(blk < VF_MAX_BLOCK_DEFS) ? blk : 0u];
                    if ((def->flags & VF_BLK_F_OPAQUE) == 0u) continue;

                    int nx = x + DN[dir][0], ny = y + DN[dir][1], nz = z + DN[dir][2];
                    int occ = ((uint32_t)nx < 16u && (uint32_t)ny < 16u && (uint32_t)nz < 16u)
                        ? (int)((sec->occ_mask[((uint32_t)ny << 2u) | ((uint32_t)nz >> 2u)] >> (((uint32_t)nz & 3u) << 4u | (uint32_t)nx)) & 1ULL)
                        : is_world_solid_1bit(bx0 + nx, by0 + ny, bz0 + nz);
                    if (!occ) {
                        mask[v] |= (uint16_t)(1u << (uint32_t)u);
                        tex_grid[v][u] = get_oriented_face_tex(cell, dir);
                        uint16_t r8 = def->roughness_q8 ? (uint16_t)def->roughness_q8 : 216u;
                        uint16_t m1 = (def->flags & VF_BLK_F_METALLIC) ? 256u : 0u;
                        uint16_t cmeta = (def->category == VF_CAT_CONTAINER || (blk != 0u && blk == g_flora_farmland_id)) ? (uint16_t)((VF_CELL_META(cell) + 1u) << 9u) : 0u;
                        mat_grid[v][u] = (uint16_t)(r8 | m1 | cmeta);
                    }
                }
            }

            /* Greedy 2D merge using __builtin_ctz over row bitmasks */
            for (int v = 0; v < 16; ++v) {
                while (mask[v]) {
                    int u = __builtin_ctz((unsigned int)mask[v]);
                    uint16_t t = tex_grid[v][u];
                    uint16_t m = mat_grid[v][u];

                    int w = 1;
                    while (u + w < 16 && ((mask[v] >> (u + w)) & 1) && tex_grid[v][u + w] == t && mat_grid[v][u + w] == m) {
                        w++;
                    }
                    uint16_t row_bits = (uint16_t)(((1u << w) - 1u) << u);

                    int h = 1;
                    while (v + h < 16) {
                        if ((mask[v + h] & row_bits) != row_bits) break;
                        int ok = 1;
                        for (int k = 0; k < w; ++k) {
                            if (tex_grid[v + h][u + k] != t || mat_grid[v + h][u + k] != m) { ok = 0; break; }
                        }
                        if (!ok) break;
                        h++;
                    }

                    for (int dy = 0; dy < h; ++dy) {
                        mask[v + dy] &= (uint16_t)~row_bits;
                    }

                    if (fcnt < max_faces) {
                        uint32_t px = 0, py = 0, pz = 0;
                        if (dir < 2u)      { px = (uint32_t)u; py = (uint32_t)v; pz = (uint32_t)slice; }
                        else if (dir < 4u) { pz = (uint32_t)u; py = (uint32_t)v; px = (uint32_t)slice; }
                        else               { px = (uint32_t)u; pz = (uint32_t)v; py = (uint32_t)slice; }
                        out[fcnt++] = vf_pack_solid_face(
                            px, py, pz, dir, t,
                            (uint32_t)(w - 1), (uint32_t)(h - 1), 0xFFu,
                            (uint32_t)m, 1u
                        );
                    }
                }
            }
        }
    }
    return fcnt;
}

/* Pure CPU worker kernel (zero GL calls, lock-free arena staging) */
static uint8_t get_fluid_world(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].fluid_lvl) return 0u;
    uint32_t idx = ((uint32_t)(wy & 15) << 8u) | ((uint32_t)(wz & 15) << 4u) | (uint32_t)(wx & 15);
    return g_secs[s].fluid_lvl[idx];
}

static void wake_fluid_voxel(int32_t wx, int32_t wy, int32_t wz, int use_next) {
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

static void wake_fluid_neighbors6(int32_t wx, int32_t wy, int32_t wz, int use_next) {
    wake_fluid_voxel(wx, wy, wz, use_next);
    wake_fluid_voxel(wx + 1, wy, wz, use_next);
    wake_fluid_voxel(wx - 1, wy, wz, use_next);
    wake_fluid_voxel(wx, wy + 1, wz, use_next);
    wake_fluid_voxel(wx, wy - 1, wz, use_next);
    wake_fluid_voxel(wx, wy, wz + 1, use_next);
    wake_fluid_voxel(wx, wy, wz - 1, use_next);
}

static void mark_dirty_neighbor(int32_t sx, int32_t sy, int32_t sz);
static void update_farmland_moisture_area(int32_t wx, int32_t wy, int32_t wz);

static void set_fluid_world(int32_t wx, int32_t wy, int32_t wz, uint8_t fval, int use_next) {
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

static inline vf_solid_face_t vf_pack_fluid_face(uint32_t x, uint32_t y, uint32_t z, uint32_t nrm,
                                                 uint32_t tex, uint32_t w, uint32_t h,
                                                 uint32_t rough8, uint32_t fl_fall, uint32_t fl_lvl) {
    uint32_t lo = (x & 31u) | ((y & 31u) << 5u) | ((z & 31u) << 10u) | ((nrm & 7u) << 15u) | ((tex & 0x3FFFu) << 18u);
    uint32_t hi = ((w - 1u) & 15u) | (((h - 1u) & 15u) << 4u) | (0xFFu << 8u)
                | ((rough8 & 0xFFu) << 16u) | ((fl_fall & 1u) << 24u) | ((fl_lvl & 7u) << 25u) | (2u << 28u);
    return (vf_solid_face_t)(((uint64_t)hi << 32u) | (uint64_t)lo);
}

static uint32_t mesh_section_fluids(const stone_sec_t *sec, vf_solid_face_t *out, uint32_t fcnt, uint32_t max_faces) {
    if (!sec->fluid_lvl) return fcnt;
    const uint8_t *fl = sec->fluid_lvl;
    int32_t bx0 = sec->sx * 16, by0 = sec->sy * 16, bz0 = sec->sz * 16;

    /* 1. Greedy-mesh +Y top faces of fluid voxels with identical (type, lvl, fall) */
    for (uint32_t y = 0; y < 16u && fcnt < max_faces; ++y) {
        uint8_t plane[256];
        for (uint32_t z = 0; z < 16u; ++z) {
            for (uint32_t x = 0; x < 16u; ++x) {
                uint8_t v = fl[(y << 8u) | (z << 4u) | x];
                if (v == 0u) { plane[(z << 4u) | x] = 0u; continue; }
                uint32_t ty = VF_FLUID_TYPE(v);
                uint8_t above = (y < 15u) ? fl[((y + 1u) << 8u) | (z << 4u) | x]
                                          : get_fluid_world(bx0 + (int32_t)x, by0 + 16, bz0 + (int32_t)z);
                plane[(z << 4u) | x] = (VF_FLUID_TYPE(above) == ty) ? 0u : v;
            }
        }
        for (uint32_t z = 0; z < 16u && fcnt < max_faces; ++z) {
            for (uint32_t x = 0; x < 16u && fcnt < max_faces; ) {
                uint8_t v = plane[(z << 4u) | x];
                if (v == 0u) { ++x; continue; }
                uint32_t w = 1u;
                while (x + w < 16u && plane[(z << 4u) | (x + w)] == v) ++w;
                uint32_t h = 1u;
                while (z + h < 16u) {
                    uint32_t k = 0u;
                    while (k < w && plane[((z + h) << 4u) | (x + k)] == v) ++k;
                    if (k < w) break;
                    ++h;
                }
                for (uint32_t dz = 0; dz < h; ++dz)
                    for (uint32_t dx = 0; dx < w; ++dx)
                        plane[((z + dz) << 4u) | (x + dx)] = 0u;
                uint32_t ty = VF_FLUID_TYPE(v);
                uint32_t tex = (ty == VF_FLUID_WATER) ? VF_FLUID_TEX_WATER_ANIM : VF_FLUID_TEX_LAVA_ANIM;
                uint32_t rgh = (ty == VF_FLUID_WATER) ? 20u : 140u;
                out[fcnt++] = vf_pack_fluid_face(x, y, z, 4u, tex, w, h, rgh, VF_FLUID_FALL(v), VF_FLUID_LVL(v));
                x += w;
            }
        }
    }

    /* 2. 1-bit culled side & bottom faces (only exposed to air/other fluid) */
    static const int8_t SD[5][3] = { {0,0,1}, {0,0,-1}, {1,0,0}, {-1,0,0}, {0,-1,0} };
    static const uint8_t SN[5]   = { 0u, 1u, 2u, 3u, 5u };
    for (uint32_t y = 0; y < 16u && fcnt < max_faces; ++y) {
        for (uint32_t z = 0; z < 16u && fcnt < max_faces; ++z) {
            for (uint32_t x = 0; x < 16u && fcnt < max_faces; ++x) {
                uint8_t v = fl[(y << 8u) | (z << 4u) | x];
                if (v == 0u) continue;
                uint32_t ty  = VF_FLUID_TYPE(v);
                uint32_t tex = (ty == VF_FLUID_WATER) ? VF_FLUID_TEX_WATER_ANIM : VF_FLUID_TEX_LAVA_ANIM;
                uint32_t rgh = (ty == VF_FLUID_WATER) ? 20u : 140u;
                uint32_t v_fall = VF_FLUID_FALL(v), v_lvl = VF_FLUID_LVL(v);
                for (int d = 0; d < 5 && fcnt < max_faces; ++d) {
                    int32_t nx = (int32_t)x + SD[d][0], ny = (int32_t)y + SD[d][1], nz = (int32_t)z + SD[d][2];
                    int32_t wx = bx0 + nx, wy = by0 + ny, wz = bz0 + nz;
                    if (is_world_solid_1bit(wx, wy, wz)) continue;
                    uint8_t nf = (nx >= 0 && nx < 16 && ny >= 0 && ny < 16 && nz >= 0 && nz < 16)
                                 ? fl[((uint32_t)ny << 8u) | ((uint32_t)nz << 4u) | (uint32_t)nx]
                                 : get_fluid_world(wx, wy, wz);
                    if (VF_FLUID_TYPE(nf) == ty) {
                        if (d == 4) continue; /* Bottom face hidden when same fluid is below */
                        uint32_t nf_fall = VF_FLUID_FALL(nf), nf_lvl = VF_FLUID_LVL(nf);
                        /* Only cull horizontal side face if neighbor is at least as tall (prevents step-down holes!) */
                        if (nf_fall || (!v_fall && nf_lvl <= v_lvl)) continue;
                    }
                    out[fcnt++] = vf_pack_fluid_face(x, y, z, SN[d], tex, 1u, 1u, rgh, v_fall, v_lvl);
                }
            }
        }
    }
    return fcnt;
}


static int shape_connects_to(uint8_t my_kind, int32_t wx, int32_t wy, int32_t wz) {
    if (is_world_solid_1bit(wx, wy, wz)) return 1;
    if (!world_has_shape_bit(wx, wy, wz)) return 0;
    uint16_t nb_id = VF_CELL_ID(get_block_world(wx, wy, wz));
    if (nb_id >= g_block_def_count) return 0;
    uint8_t nk = g_block_defs[nb_id].orient_mode;
    if (nk == my_kind) return 1;
    if ((my_kind == VF_SHAPE_WALL && nk == VF_SHAPE_PANE) ||
        (my_kind == VF_SHAPE_PANE && nk == VF_SHAPE_WALL)) return 1;
    return 0;
}

static uint8_t get_shape_conn4(int32_t wx, int32_t wy, int32_t wz, uint8_t shape_kind) {
    if (shape_kind == VF_SHAPE_CHEST) {
        uint16_t cid = vf_cont_hash_find(&g_cont, pack_blk_key(wx, wy, wz));
        if (cid >= VF_CONT_MAX) return 0u;
        uint16_t pid = g_cont.hdrs[cid].partner_id;
        if (pid == VF_CONT_NONE || pid >= VF_CONT_MAX) return 0u;
        int32_t dx = g_cont.wx[pid] - wx, dz = g_cont.wz[pid] - wz;
        if (dz ==  1) return VF_CONN_S;
        if (dz == -1) return VF_CONN_N;
        if (dx ==  1) return VF_CONN_E;
        if (dx == -1) return VF_CONN_W;
        return 0u;
    }
    if (shape_kind != VF_SHAPE_FENCE && shape_kind != VF_SHAPE_WALL && shape_kind != VF_SHAPE_PANE) return 0u;
    uint8_t c = 0u;
    if (shape_connects_to(shape_kind, wx, wy, wz + 1)) c |= VF_CONN_S;
    if (shape_connects_to(shape_kind, wx, wy, wz - 1)) c |= VF_CONN_N;
    if (shape_connects_to(shape_kind, wx + 1, wy, wz)) c |= VF_CONN_E;
    if (shape_connects_to(shape_kind, wx - 1, wy, wz)) c |= VF_CONN_W;
    return c;
}

static int get_stair_at(int32_t wx, int32_t wy, int32_t wz, uint8_t *out_facing, uint8_t *out_top) {
    if (!world_has_shape_bit(wx, wy, wz)) return 0;
    uint16_t cell = get_block_world(wx, wy, wz);
    uint16_t bid = VF_CELL_ID(cell);
    if (bid >= g_block_def_count || g_block_defs[bid].orient_mode != VF_SHAPE_STAIRS) return 0;
    uint8_t m = VF_CELL_META(cell);
    *out_facing = m & 3u;
    *out_top    = (m >> 2u) & 1u;
    return 1;
}

/* On-the-fly inner/outer stair corners (0 bits stored in world memory) */
static uint8_t get_stair_corner(int32_t wx, int32_t wy, int32_t wz, uint8_t meta) {
    static const int8_t  BACK_D[4][2] = { {0, 1}, {0, -1}, {1, 0}, {-1, 0} };
    static const uint8_t LEFT_F[4]    = { 3u, 2u, 0u, 1u };
    static const uint8_t RIGHT_F[4]   = { 2u, 3u, 1u, 0u };
    uint8_t f = meta & 3u;
    uint8_t top = (meta >> 2u) & 1u;
    uint8_t nf = 0u, nt = 0u;

    /* Check back neighbor -> outer corner */
    if (get_stair_at(wx + BACK_D[f][0], wy, wz + BACK_D[f][1], &nf, &nt) && nt == top) {
        if (nf == LEFT_F[f]) {
            uint8_t sf = 0u, st = 0u;
            if (!get_stair_at(wx + BACK_D[RIGHT_F[f]][0], wy, wz + BACK_D[RIGHT_F[f]][1], &sf, &st) || sf != f || st != top) {
                return VF_STAIR_OUTER_LEFT;
            }
        } else if (nf == RIGHT_F[f]) {
            uint8_t sf = 0u, st = 0u;
            if (!get_stair_at(wx + BACK_D[LEFT_F[f]][0], wy, wz + BACK_D[LEFT_F[f]][1], &sf, &st) || sf != f || st != top) {
                return VF_STAIR_OUTER_RIGHT;
            }
        }
    }
    /* Check front neighbor -> inner corner */
    if (get_stair_at(wx - BACK_D[f][0], wy, wz - BACK_D[f][1], &nf, &nt) && nt == top) {
        if (nf == LEFT_F[f]) {
            uint8_t sf = 0u, st = 0u;
            if (!get_stair_at(wx + BACK_D[LEFT_F[f]][0], wy, wz + BACK_D[LEFT_F[f]][1], &sf, &st) || sf != f || st != top) {
                return VF_STAIR_INNER_LEFT;
            }
        } else if (nf == RIGHT_F[f]) {
            uint8_t sf = 0u, st = 0u;
            if (!get_stair_at(wx + BACK_D[RIGHT_F[f]][0], wy, wz + BACK_D[RIGHT_F[f]][1], &sf, &st) || sf != f || st != top) {
                return VF_STAIR_INNER_RIGHT;
            }
        }
    }
    return VF_STAIR_STRAIGHT;
}

/* Exact sub-box world collider: checks full cubes (occ_mask) + 3/20 SHAPE sub-boxes (including y1=24 fences/walls) */
static int world_box_collides_shape(float cx, float by, float cz, float hw, float h,
                                    int32_t out_hit[3], float *out_top_y) {
    float x0 = cx - hw, x1 = cx + hw;
    float y0 = by,      y1 = by + h;
    float z0 = cz - hw, z1 = cz + hw;
    int32_t min_x = (int32_t)floorf(x0);
    int32_t max_x = (int32_t)floorf(x1 - 1e-4f);
    int32_t min_y = (int32_t)floorf(y0) - 1; /* -1 catches y1=24 (1.5-block) fences/walls below */
    int32_t max_y = (int32_t)floorf(y1 - 1e-4f);
    int32_t min_z = (int32_t)floorf(z0);
    int32_t max_z = (int32_t)floorf(z1 - 1e-4f);

    int hit = 0;
    float best_top = -1e30f;
    int32_t hx = 0, hy = 0, hz = 0;

    for (int32_t wy = min_y; wy <= max_y; ++wy) {
        for (int32_t wz = min_z; wz <= max_z; ++wz) {
            for (int32_t wx = min_x; wx <= max_x; ++wx) {
                if (is_world_solid_1bit(wx, wy, wz)) {
                    float fy0 = (float)wy, fy1 = (float)wy + 1.0f;
                    if (fy1 > y0 + 1e-4f && fy0 < y1 - 1e-4f) {
                        if (!hit || fy1 > best_top) {
                            best_top = fy1; hx = wx; hy = wy; hz = wz;
                        }
                        hit = 1;
                    }
                } else if (world_has_shape_bit(wx, wy, wz)) {
                    uint16_t cell = get_block_world(wx, wy, wz);
                    uint16_t bid  = VF_CELL_ID(cell);
                    if (bid >= g_block_def_count) continue;
                    uint8_t sk   = g_block_defs[bid].orient_mode;
                    uint8_t meta = VF_CELL_META(cell);
                    uint8_t conn = get_shape_conn4(wx, wy, wz, sk);
                    uint8_t corn = (sk == VF_SHAPE_STAIRS) ? get_stair_corner(wx, wy, wz, meta) : 0u;
                    vf_subbox_t boxes[5];
                    uint32_t nb = vf_shape_get_boxes(sk, meta, conn, corn, 1, boxes);
                    for (uint32_t i = 0u; i < nb; ++i) {
                        float bx0 = (float)wx + (float)boxes[i].x0 * 0.0625f;
                        float bx1 = (float)wx + (float)boxes[i].x1 * 0.0625f;
                        float by0 = (float)wy + (float)boxes[i].y0 * 0.0625f;
                        float by1 = (float)wy + (float)boxes[i].y1 * 0.0625f;
                        float bz0 = (float)wz + (float)boxes[i].z0 * 0.0625f;
                        float bz1 = (float)wz + (float)boxes[i].z1 * 0.0625f;
                        if (bx1 > x0 + 1e-4f && bx0 < x1 - 1e-4f &&
                            by1 > y0 + 1e-4f && by0 < y1 - 1e-4f &&
                            bz1 > z0 + 1e-4f && bz0 < z1 - 1e-4f) {
                            if (!hit || by1 > best_top) {
                                best_top = by1; hx = wx; hy = wy; hz = wz;
                            }
                            hit = 1;
                        }
                    }
                }
            }
        }
    }
    if (hit) {
        if (out_hit) { out_hit[0] = hx; out_hit[1] = hy; out_hit[2] = hz; }
        if (out_top_y) *out_top_y = best_top;
    }
    return hit;
}

static void emit_subbox_faces(const stone_sec_t *sec, int32_t bx0, int32_t by0, int32_t bz0,
                              uint32_t lx, uint32_t ly, uint32_t lz,
                              vf_subbox_t b, uint16_t cell, uint32_t skip_dir_mask,
                              vf_solid_face_t *out, uint32_t *fcnt, uint32_t max_faces)
{
    static const int8_t DN[6][3] = {
        {0,0,1}, {0,0,-1}, {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}
    };
    for (uint32_t dir = 0u; dir < 6u && *fcnt < max_faces; ++dir) {
        if (skip_dir_mask & (1u << dir)) continue;
        uint32_t u0 = 0u, v0 = 0u, du = 0u, dv = 0u, d16 = 0u;
        if (dir == 0u)      { u0 = b.x0; v0 = b.y0; du = b.x1 - b.x0; dv = b.y1 - b.y0; d16 = b.z1; }
        else if (dir == 1u) { u0 = b.x0; v0 = b.y0; du = b.x1 - b.x0; dv = b.y1 - b.y0; d16 = b.z0; }
        else if (dir == 2u) { u0 = b.z0; v0 = b.y0; du = b.z1 - b.z0; dv = b.y1 - b.y0; d16 = b.x1; }
        else if (dir == 3u) { u0 = b.z0; v0 = b.y0; du = b.z1 - b.z0; dv = b.y1 - b.y0; d16 = b.x0; }
        else if (dir == 4u) { u0 = b.x0; v0 = b.z0; du = b.x1 - b.x0; dv = b.z1 - b.z0; d16 = b.y1; }
        else                { u0 = b.x0; v0 = b.z0; du = b.x1 - b.x0; dv = b.z1 - b.z0; d16 = b.y0; }
        if (du == 0u || dv == 0u) continue;
        /* Cull flush boundary faces (depth == 16 on +N or depth == 0 on -N) against solid occ_mask */
        int on_boundary = (((dir & 1u) == 0u) && d16 == 16u) || (((dir & 1u) == 1u) && d16 == 0u);
        if (on_boundary) {
            int nx = (int)lx + DN[dir][0], ny = (int)ly + DN[dir][1], nz = (int)lz + DN[dir][2];
            int occ = ((uint32_t)nx < 16u && (uint32_t)ny < 16u && (uint32_t)nz < 16u)
                ? (int)((sec->occ_mask[((uint32_t)ny << 2u) | ((uint32_t)nz >> 2u)] >> ((((uint32_t)nz & 3u) << 4u) | (uint32_t)nx)) & 1ULL)
                : is_world_solid_1bit(bx0 + nx, by0 + ny, bz0 + nz);
            if (occ) continue;
        }
        out[(*fcnt)++] = vf_pack_shape_face(lx, ly, lz, dir, get_oriented_face_tex(cell, dir), u0, v0, du, dv, d16, 0xFFu);
    }
}

/* Tail pass for 3/20 SHAPE sub-voxels (pbr_tag == 3u) — appended after cubes & fluids for warp coherence */
static uint32_t mesh_section_shapes(const stone_sec_t *sec, vf_solid_face_t *out, uint32_t fcnt, uint32_t max_faces) {
    if (!sec->shape_mask) return fcnt;
    int32_t bx0 = sec->sx * 16, by0 = sec->sy * 16, bz0 = sec->sz * 16;

    for (uint32_t w = 0u; w < 64u && fcnt < max_faces; ++w) {
        uint64_t bits = sec->shape_mask[w];
        if (!bits) continue;
        uint32_t ly = w >> 2u;
        uint32_t z_base = (w & 3u) << 2u;
        while (bits && fcnt < max_faces) {
            uint32_t bit = (uint32_t)__builtin_ctzll(bits);
            bits &= bits - 1ULL;
            uint32_t lx = bit & 15u;
            uint32_t lz = z_base + (bit >> 4u);
            uint16_t cell = sec_read_blk(sec, (ly << 8u) | (lz << 4u) | lx);
            uint16_t bid  = VF_CELL_ID(cell);
            if (bid >= g_block_def_count) continue;
            const vf_block_def_t *def = &g_block_defs[bid];
            if (def->category != VF_CAT_SHAPE && !((def->category == VF_CAT_CONTAINER || def->category == VF_CAT_LIGHT) && (def->flags & VF_BLK_F_CUSTOM_MODEL) != 0u) && !(def->category == VF_CAT_REDSTONE && def->orient_mode == VF_SHAPE_TORCH)) continue;

            uint8_t sk   = def->orient_mode;
            uint8_t meta = VF_CELL_META(cell);
            int32_t wx = bx0 + (int32_t)lx, wy = by0 + (int32_t)ly, wz = bz0 + (int32_t)lz;
            uint8_t conn = get_shape_conn4(wx, wy, wz, sk);
            uint8_t corn = (sk == VF_SHAPE_STAIRS) ? get_stair_corner(wx, wy, wz, meta)
                         : ((sk == VF_SHAPE_CHEST) ? chest_is_lid_promoted(wx, wy, wz) : 0u);

            vf_subbox_t boxes[5];
            uint32_t nb = vf_shape_get_boxes(sk, meta, conn, corn, 0, boxes);

            if (sk == VF_SHAPE_STAIRS) {
                /* Zero-overdraw stair export: omit hidden y=8 seam on base & upper boxes, emit only exposed step deck */
                uint32_t facing = meta & 3u;
                int top = (meta >> 2u) & 1;
                uint32_t seam_dir_base = top ? (1u << 5u) : (1u << 4u);
                uint32_t seam_dir_step = top ? (1u << 4u) : (1u << 5u);
                uint32_t deck_dir      = top ? 5u : 4u;
                emit_subbox_faces(sec, bx0, by0, bz0, lx, ly, lz, boxes[0], cell, seam_dir_base, out, &fcnt, max_faces);
                for (uint32_t i = 1u; i < nb; ++i) {
                    emit_subbox_faces(sec, bx0, by0, bz0, lx, ly, lz, boxes[i], cell, seam_dir_step, out, &fcnt, max_faces);
                }
                /* Emit exposed half/quarters of the y=8 deck */
                vf_subbox_t decks[2];
                uint32_t nd = 0u;
                if (corn == VF_STAIR_STRAIGHT) {
                    decks[nd++] = vf_rot_box_horiz((vf_subbox_t){ 0, 8, 0, 16, 8, 8 }, facing);
                } else if (corn == VF_STAIR_OUTER_LEFT) {
                    decks[nd++] = vf_rot_box_horiz((vf_subbox_t){ 0, 8, 0, 16, 8, 8 }, facing);
                    decks[nd++] = vf_rot_box_horiz((vf_subbox_t){ 8, 8, 8, 16, 8, 16 }, facing);
                } else if (corn == VF_STAIR_OUTER_RIGHT) {
                    decks[nd++] = vf_rot_box_horiz((vf_subbox_t){ 0, 8, 0, 16, 8, 8 }, facing);
                    decks[nd++] = vf_rot_box_horiz((vf_subbox_t){ 0, 8, 8,  8, 8, 16 }, facing);
                } else if (corn == VF_STAIR_INNER_LEFT) {
                    decks[nd++] = vf_rot_box_horiz((vf_subbox_t){ 8, 8, 0, 16, 8, 8 }, facing);
                } else { /* VF_STAIR_INNER_RIGHT */
                    decks[nd++] = vf_rot_box_horiz((vf_subbox_t){ 0, 8, 0,  8, 8, 8 }, facing);
                }
                for (uint32_t i = 0u; i < nd && fcnt < max_faces; ++i) {
                    uint32_t du = (uint32_t)(decks[i].x1 - decks[i].x0);
                    uint32_t dv = (uint32_t)(decks[i].z1 - decks[i].z0);
                    out[fcnt++] = vf_pack_shape_face(lx, ly, lz, deck_dir, def->tex_faces[deck_dir],
                                                     decks[i].x0, decks[i].z0, du, dv, 8u, 0xFFu);
                }
            } else if (sk == VF_SHAPE_CHEST) {
                uint32_t seam_skip = ((conn & VF_CONN_S) ? (1u << 0u) : 0u)
                                   | ((conn & VF_CONN_N) ? (1u << 1u) : 0u)
                                   | ((conn & VF_CONN_E) ? (1u << 2u) : 0u)
                                   | ((conn & VF_CONN_W) ? (1u << 3u) : 0u);
                uint32_t base_skip = seam_skip | ((corn != 0u) ? (1u << 4u) : 0u);
                emit_subbox_faces(sec, bx0, by0, bz0, lx, ly, lz, boxes[0], cell, base_skip, out, &fcnt, max_faces);
                if (corn != 0u && fcnt < max_faces) {
                    /* Open chest base top: dark interior cavity texture (1198 normal, 1199 ender) */
                    uint16_t in_tex = (get_block_cont_type(bid) == VF_CONT_ENDER) ? 1199u : 1198u;
                    vf_subbox_t bb = boxes[0];
                    out[fcnt++] = vf_pack_shape_face(lx, ly, lz, 4u, in_tex,
                                                     bb.x0, bb.z0, (uint32_t)(bb.x1 - bb.x0), (uint32_t)(bb.z1 - bb.z0),
                                                     bb.y1, 0xFFu);
                }
                if (nb > 1u) {
                    /* Emit 3D protruding metallic latch (boxes[1]) using dedicated latch layer 1179/1180 */
                    uint16_t latch_tex = (get_block_cont_type(bid) == VF_CONT_ENDER) ? 1180u : 1179u;
                    vf_subbox_t lb = boxes[1];
                    for (uint32_t dir = 0u; dir < 6u && fcnt < max_faces; ++dir) {
                        if (seam_skip & (1u << dir)) continue;
                        uint32_t u0 = 0u, v0 = 0u, du = 0u, dv = 0u, d16 = 0u;
                        if (dir == 0u)      { u0 = lb.x0; v0 = lb.y0; du = lb.x1 - lb.x0; dv = lb.y1 - lb.y0; d16 = lb.z1; }
                        else if (dir == 1u) { u0 = lb.x0; v0 = lb.y0; du = lb.x1 - lb.x0; dv = lb.y1 - lb.y0; d16 = lb.z0; }
                        else if (dir == 2u) { u0 = lb.z0; v0 = lb.y0; du = lb.z1 - lb.z0; dv = lb.y1 - lb.y0; d16 = lb.x1; }
                        else if (dir == 3u) { u0 = lb.z0; v0 = lb.y0; du = lb.z1 - lb.z0; dv = lb.y1 - lb.y0; d16 = lb.x0; }
                        else if (dir == 4u) { u0 = lb.x0; v0 = lb.z0; du = lb.x1 - lb.x0; dv = lb.z1 - lb.z0; d16 = lb.y1; }
                        else                { u0 = lb.x0; v0 = lb.z0; du = lb.x1 - lb.x0; dv = lb.z1 - lb.z0; d16 = lb.y0; }
                        if (du == 0u || dv == 0u) continue;
                        out[fcnt++] = vf_pack_shape_face(lx, ly, lz, dir, latch_tex, u0, v0, du, dv, d16, 0xFFu);
                    }
                }
            } else {
                if (sk == VF_SHAPE_CAMPFIRE && nb == 5u) {
                    /* Logs (boxes 0..3) use campfire_log_lit; flame core (box 4) uses campfire_fire/soul_campfire_fire */
                    for (uint32_t i = 0u; i < 4u; ++i) {
                        emit_subbox_faces(sec, bx0, by0, bz0, lx, ly, lz, boxes[i], cell, 0u, out, &fcnt, max_faces);
                    }
                    vf_subbox_t fb = boxes[4];
                    uint16_t ftex = def->tex_faces[4];
                    for (uint32_t dir = 0u; dir < 6u && fcnt < max_faces; ++dir) {
                        uint32_t u0, v0, du, dv, d16;
                        if (dir < 2u)      { u0 = fb.x0; v0 = fb.y0; du = fb.x1 - fb.x0; dv = fb.y1 - fb.y0; d16 = (dir == 0u) ? fb.z1 : fb.z0; }
                        else if (dir < 4u) { u0 = fb.z0; v0 = fb.y0; du = fb.z1 - fb.z0; dv = fb.y1 - fb.y0; d16 = (dir == 2u) ? fb.x1 : fb.x0; }
                        else               { u0 = fb.x0; v0 = fb.z0; du = fb.x1 - fb.x0; dv = fb.z1 - fb.z0; d16 = (dir == 4u) ? fb.y1 : fb.y0; }
                        out[fcnt++] = vf_pack_shape_face(lx, ly, lz, dir, ftex, u0, v0, du, dv, d16, 0xFFu);
                    }
                } else {
                    for (uint32_t i = 0u; i < nb; ++i) {
                        emit_subbox_faces(sec, bx0, by0, bz0, lx, ly, lz, boxes[i], cell, 0u, out, &fcnt, max_faces);
                    }
                }
            }
        }
    }
    return fcnt;
}

static void mesh_job_kernel(uint32_t worker_id, uint32_t slice_start,
                            uint32_t slice_count, void *user_data) {
    (void)user_data;
    if (!g_worker_mesh_scratch) return;
    uint32_t wid = (worker_id < VF_DAG_MAX_WORKERS) ? worker_id : 0u;
    vf_solid_face_t *scratch = g_worker_mesh_scratch + (size_t)wid * 24576u;

    for (uint32_t i = 0; i < slice_count; ++i) {
        vf_mesh_job_t *job = &g_mesh_jobs[slice_start + i];
        const stone_sec_t *sec = &g_secs[job->slot_idx];
        uint32_t fcnt = 0;

        if (!sec->blk_data) {
            if (sec->sy == -1 && !sec->modified) {
                scratch[fcnt++] = vf_pack_solid_face(
                    0u, 15u, 0u, 4u, g_block_defs[VF_ST_STONE].tex_faces[4],
                    15u, 15u, 0xFFu, 0xFFFu, 15u
                );
            } else if (sec->sy < 0) {
                fcnt = greedy_mesh_mixed(sec, scratch, 24576u);
            }
        } else {
            fcnt = greedy_mesh_mixed(sec, scratch, 24576u);
        }
        if (sec->fluid_lvl) {
            fcnt = mesh_section_fluids(sec, scratch, fcnt, 24576u);
        }
        if (sec->shape_mask) {
            fcnt = mesh_section_shapes(sec, scratch, fcnt, 24576u);
        }

        job->face_count = 0;
        job->faces      = NULL;
        if (fcnt > 0 && g_mesh_arena_ready) {
            vf_solid_face_t *dst = (vf_solid_face_t *)vf_arena_alloc(
                &g_mesh_arena, (size_t)fcnt * sizeof(vf_solid_face_t), 64u);
            if (dst) {
                memcpy(dst, scratch, (size_t)fcnt * sizeof(vf_solid_face_t));
                job->face_count = fcnt;
                job->faces      = dst;
            }
        }
    }
}

static void upload_meshed_jobs_gl(uint32_t job_count) {
    vf_gl_state_t *gl = vf_world_get_gl_state();
    if (!gl || !gl->initialized) return;

    for (uint32_t i = 0; i < job_count; ++i) {
        vf_mesh_job_t *job = &g_mesh_jobs[i];
        stone_sec_t *sec = &g_secs[job->slot_idx];
        uint32_t fcnt = job->face_count;

        if (fcnt > 0 && job->faces) {
            if (fcnt <= sec->face_cap) {
                /* reuse GPU slice */
            } else if (g_face_cursor + fcnt <= STATIC_FACE_LIMIT) {
                sec->face_offset = g_face_cursor;
                sec->face_cap    = fcnt;
                g_face_cursor   += fcnt;
            } else {
                fcnt = 0;
            }
            if (fcnt > 0) {
                vf_gl_upload_section(gl, (uint32_t)job->slot_idx,
                                     sec->sx * 16, sec->sy * 16, sec->sz * 16,
                                     job->faces, sec->face_offset, fcnt);
            }
        }
        sec->face_count = fcnt;
        sec->dirty_mesh = 0;
        sec->meshed     = 1;
    }
}

static void mark_dirty_neighbor(int32_t sx, int32_t sy, int32_t sz) {
    int32_t s = get_or_alloc_slot(sx, sy, sz);
    if (s >= 0) {
        g_secs[s].modified    = 1;
        g_secs[s].dirty_light = 1;
        g_secs[s].dirty_mesh  = 1;
    }
}

static void set_block_world(int32_t wx, int32_t wy, int32_t wz, uint16_t blk) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = get_or_alloc_slot(sx, sy, sz);
    if (s < 0) return;

    uint32_t lx = (uint32_t)(wx & 15), ly = (uint32_t)(wy & 15), lz = (uint32_t)(wz & 15);
    sec_write_blk(&g_secs[s], lx, ly, lz, blk);
    if (blk != VF_ST_AIR && g_secs[s].fluid_lvl) {
        uint32_t fidx = (ly << 8u) | (lz << 4u) | lx;
        uint8_t cur_f = g_secs[s].fluid_lvl[fidx];
        if (cur_f != 0u && !(is_waterloggable_block(VF_CELL_ID(blk)) && VF_FLUID_TYPE(cur_f) == VF_FLUID_WATER)) {
            g_secs[s].fluid_lvl[fidx] = 0u;
            wake_fluid_neighbors6(wx, wy, wz, 0);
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

static float get_world_friction(int32_t wx, int32_t wy, int32_t wz) {
    uint16_t blk = VF_CELL_ID(get_block_world(wx, wy, wz));
    uint8_t fq8 = g_block_defs[(blk < VF_MAX_BLOCK_DEFS) ? blk : 0u].friction_q8;
    return (float)fq8 * (1.0f / 255.0f);
}

static float get_block_max_hp(uint16_t blk) {
    blk = VF_CELL_ID(blk);
    uint16_t ht = g_block_defs[(blk < VF_MAX_BLOCK_DEFS) ? blk : 0u].hardness_ticks;
    return (ht > 0u) ? (float)ht : 60.0f;
}

static void on_world_impact(int32_t wx, int32_t wy, int32_t wz, float kinetic_energy) {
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

static void on_body_bake(uint32_t body_id, uint8_t kind, uint16_t tex_layer,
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


static void inv_add_item(uint16_t item_id, uint8_t amount);

static uint16_t find_blk_by_name(const char *nm) {
    if (!nm) return 0u;
    for (uint32_t i = 1u; i < g_block_def_count; ++i) {
        const char *bn = vf_stone_get_block_name((uint16_t)i);
        if (bn && strcmp(bn, nm) == 0) return (uint16_t)i;
    }
    return 0u;
}

static void cont_wake_nearby_hoppers(int32_t wx, int32_t wy, int32_t wz) {
    static const int8_t D6[6][3] = { {0,-1,0}, {0,1,0}, {1,0,0}, {-1,0,0}, {0,0,1}, {0,0,-1} };
    for (int i = 0; i < 6; ++i) {
        uint16_t nid = vf_cont_hash_find(&g_cont, pack_blk_key(wx + D6[i][0], wy + D6[i][1], wz + D6[i][2]));
        if (nid < VF_CONT_MAX && g_cont.hdrs[nid].type == VF_CONT_HOPPER) {
            vf_cont_wake(&g_cont, nid);
        }
    }
}

static void cont_on_mutated(uint16_t cid) {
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
static int cont_try_hopper_pickup_item(int32_t wx, int32_t wy, int32_t wz,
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

static void step_containers(void) {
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
        g_phys.tiles[bid >> 3u].item_count[bid & 7u] = is_shulker_block(iid) ? flg : 1u;
        g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.25f;
    }
}

/* Extensible VFS3 TLV Save (backward compatible with VFS1/VFS2, skips unknown future tags) */
typedef struct vf_save_plyr_chunk {
    float         px, py, pz;
    int32_t       sel32;
    vf_inv_slot_t inv[36];
} vf_save_plyr_chunk_t;

typedef struct vf_save_cont_rec {
    uint16_t old_id, partner_id, burn, burn_max, cook, cooldown;
    int32_t  wx, wy, wz;
    uint8_t  type, slot_count, flags, pad;
} vf_save_cont_rec_t;

void vf_stone_save(void) {
    if (!g_inited || !g_dirty_disk) return;
    char tmp_path[528];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", g_save_path);
    FILE *f = fopen(tmp_path, "wb");
    if (!f) return;

    uint32_t hdr[2] = { VF_SAVE_MAGIC_V3, 3u };
    fwrite(hdr, sizeof(uint32_t), 2u, f);

    /* Chunk 1: PLYR */
    vf_save_plyr_chunk_t plyr;
    plyr.px = g_phys.tiles[0].px[0];
    plyr.py = g_phys.tiles[0].py[0];
    plyr.pz = g_phys.tiles[0].pz[0];
    plyr.sel32 = (int32_t)g_selected;
    memcpy(plyr.inv, g_inv, sizeof(g_inv));
    vf_tlv_write_chunk(f, VF_TAG_PLYR, &plyr, (uint32_t)sizeof(plyr));

    /* Chunk 2: SECS (patch length after streaming RLE sections) */
    uint32_t mod_cnt = 0u;
    for (uint32_t i = 0; i < g_sec_cnt; ++i) {
        if (g_secs[i].modified && g_secs[i].blk_data) mod_cnt++;
    }
    uint32_t sec_hdr[2] = { VF_TAG_SECS, 0u };
    long sec_hdr_pos = ftell(f);
    fwrite(sec_hdr, sizeof(uint32_t), 2u, f);
    long sec_body_start = ftell(f);
    fwrite(&mod_cnt, sizeof(uint32_t), 1u, f);
    uint16_t rle[8192];
    for (uint32_t i = 0; i < g_sec_cnt; ++i) {
        if (!g_secs[i].modified || !g_secs[i].blk_data) continue;
        int32_t coords[3] = { g_secs[i].sx, g_secs[i].sy, g_secs[i].sz };
        fwrite(coords, sizeof(int32_t), 3u, f);
        uint32_t rle_pairs = 0u, pos = 0u;
        while (pos < 4096u) {
            uint16_t val = sec_read_blk(&g_secs[i], pos);
            uint16_t run = 1u;
            while (pos + run < 4096u && sec_read_blk(&g_secs[i], pos + run) == val && run < 4096u) run++;
            rle[rle_pairs * 2u + 0u] = run;
            rle[rle_pairs * 2u + 1u] = val;
            rle_pairs++;
            pos += run;
        }
        fwrite(&rle_pairs, sizeof(uint32_t), 1u, f);
        fwrite(rle, sizeof(uint16_t), rle_pairs * 2u, f);
    }
    long sec_end = ftell(f);
    uint32_t sec_len = (uint32_t)(sec_end - sec_body_start);
    fseek(f, sec_hdr_pos + (long)sizeof(uint32_t), SEEK_SET);
    fwrite(&sec_len, sizeof(uint32_t), 1u, f);
    fseek(f, sec_end, SEEK_SET);

    /* Chunk 3: CONT (only active containers; masks/hash/tickers rebuilt on load) */
    uint32_t cont_cnt = 0u;
    for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) {
        if (g_cont.hdrs[i].flags & VF_CONT_F_USED) cont_cnt++;
    }
    if (cont_cnt > 0u) {
        uint32_t chdr[2] = { VF_TAG_CONT, 0u };
        long chdr_pos = ftell(f);
        fwrite(chdr, sizeof(uint32_t), 2u, f);
        long cbody_start = ftell(f);
        fwrite(&cont_cnt, sizeof(uint32_t), 1u, f);
        for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) {
            const vf_container_t *c = &g_cont.hdrs[i];
            if (!(c->flags & VF_CONT_F_USED)) continue;
            vf_save_cont_rec_t rec;
            memset(&rec, 0, sizeof(rec));
            rec.old_id     = (uint16_t)i;
            rec.partner_id = c->partner_id;
            rec.burn       = c->u.furn.burn;
            rec.burn_max   = c->u.furn.burn_max;
            rec.cook       = c->u.furn.cook;
            rec.cooldown   = c->u.hop.cooldown;
            rec.wx         = g_cont.wx[i];
            rec.wy         = g_cont.wy[i];
            rec.wz         = g_cont.wz[i];
            rec.type       = c->type;
            rec.slot_count = c->slot_count;
            rec.flags      = c->flags;
            fwrite(&rec, sizeof(rec), 1u, f);
            vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, (uint16_t)i);
            if (sl && c->slot_count > 0u) fwrite(sl, sizeof(vf_inv_slot_t), c->slot_count, f);
        }
        long cend = ftell(f);
        uint32_t clen = (uint32_t)(cend - cbody_start);
        fseek(f, chdr_pos + (long)sizeof(uint32_t), SEEK_SET);
        fwrite(&clen, sizeof(uint32_t), 1u, f);
        fseek(f, cend, SEEK_SET);
    }

    /* Chunk 4: ENDR (player Ender Chest 27 slots) */
    vf_tlv_write_chunk(f, VF_TAG_ENDR, g_cont.ender_inv, (uint32_t)sizeof(g_cont.ender_inv));

    /* Chunk 5: SHLK (active Shulker Bags) */
    uint32_t bag_cnt = 0u;
    for (uint32_t b = 1u; b < VF_SHULKER_BAG_CAP; ++b) if (g_cont.shulker_bags[b].used) bag_cnt++;
    if (bag_cnt > 0u) {
        uint32_t blen = (uint32_t)(sizeof(uint32_t) + bag_cnt * (1u + sizeof(vf_inv_slot_t) * 27u));
        uint32_t bhdr[2] = { VF_TAG_SHLK, blen };
        fwrite(bhdr, sizeof(uint32_t), 2u, f);
        fwrite(&bag_cnt, sizeof(uint32_t), 1u, f);
        for (uint32_t b = 1u; b < VF_SHULKER_BAG_CAP; ++b) {
            if (!g_cont.shulker_bags[b].used) continue;
            uint8_t bid8 = (uint8_t)b;
            fwrite(&bid8, 1u, 1u, f);
            fwrite(g_cont.shulker_bags[b].slots, sizeof(vf_inv_slot_t), 27u, f);
        }
    }

    /* Sentinel: END! */
    vf_tlv_write_chunk(f, VF_TAG_END, NULL, 0u);

    fclose(f);
    rename(tmp_path, g_save_path);
    g_dirty_disk = 0;
    printf("[VoxelFlow][Save] Saved VFS3 TLV (%u secs, %u conts, %u shulkers) -> %s\n",
           mod_cnt, cont_cnt, bag_cnt, g_save_path);
    fflush(stdout);
}

static void load_world_file(void) {
    FILE *f = fopen(g_save_path, "rb");
    if (!f) return;
    uint32_t hdr[2] = { 0, 0 };
    if (fread(hdr, sizeof(uint32_t), 2u, f) != 2u) { fclose(f); return; }

    if (hdr[0] == VF_SAVE_MAGIC_V3) {
        uint16_t rle[8192];
        uint16_t remap[VF_CONT_MAX];
        for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) remap[i] = VF_CONT_NONE;
        uint32_t thdr[2];
        while (fread(thdr, sizeof(uint32_t), 2u, f) == 2u) {
            uint32_t tag = thdr[0], len = thdr[1];
            long next_pos = ftell(f) + (long)len;
            if (tag == VF_TAG_END) break;
            if (tag == VF_TAG_PLYR && len >= sizeof(vf_save_plyr_chunk_t)) {
                vf_save_plyr_chunk_t plyr;
                if (fread(&plyr, sizeof(plyr), 1u, f) == 1u) {
                    g_phys.tiles[0].px[0] = plyr.px;
                    g_phys.tiles[0].py[0] = plyr.py;
                    g_phys.tiles[0].pz[0] = plyr.pz;
                    if (plyr.sel32 >= 0 && plyr.sel32 < 9) g_selected = plyr.sel32;
                    memcpy(g_inv, plyr.inv, sizeof(g_inv));
                }
            } else if (tag == VF_TAG_SECS && len >= sizeof(uint32_t)) {
                uint32_t mod_cnt = 0u;
                if (fread(&mod_cnt, sizeof(uint32_t), 1u, f) == 1u) {
                    for (uint32_t i = 0u; i < mod_cnt; ++i) {
                        int32_t coords[3];
                        uint32_t rle_pairs = 0u;
                        if (fread(coords, sizeof(int32_t), 3u, f) != 3u) break;
                        if (fread(&rle_pairs, sizeof(uint32_t), 1u, f) != 1u || rle_pairs > 4096u) break;
                        if (fread(rle, sizeof(uint16_t), rle_pairs * 2u, f) != rle_pairs * 2u) break;
                        int32_t s = get_or_alloc_slot(coords[0], coords[1], coords[2]);
                        if (s < 0) continue;
                        uint32_t pos = 0u;
                        for (uint32_t p = 0u; p < rle_pairs && pos < 4096u; ++p) {
                            uint16_t run = rle[p * 2u + 0u], val = rle[p * 2u + 1u];
                            for (uint16_t k = 0u; k < run && pos < 4096u; ++k) {
                                sec_write_blk(&g_secs[s], pos & 15u, (pos >> 8u) & 15u, (pos >> 4u) & 15u, val);
                                pos++;
                            }
                        }
                        g_secs[s].modified = 1;
                        g_secs[s].dirty_mesh = 1;
                    }
                }
            } else if (tag == VF_TAG_CONT && len >= sizeof(uint32_t)) {
                uint32_t cnt = 0u;
                if (fread(&cnt, sizeof(uint32_t), 1u, f) == 1u) {
                    uint16_t saved_partners[VF_CONT_MAX];
                    for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) saved_partners[i] = VF_CONT_NONE;
                    for (uint32_t i = 0u; i < cnt; ++i) {
                        vf_save_cont_rec_t rec;
                        if (fread(&rec, sizeof(rec), 1u, f) != 1u) break;
                        uint16_t nid = vf_cont_alloc(&g_cont, pack_blk_key(rec.wx, rec.wy, rec.wz),
                                                     rec.wx, rec.wy, rec.wz, rec.type, rec.slot_count,
                                                     rec.flags & VF_CONT_F_FACING_MASK);
                        if (nid < VF_CONT_MAX) {
                            g_cont.hdrs[nid].flags = (uint8_t)(rec.flags | VF_CONT_F_USED);
                            g_cont.hdrs[nid].u.furn.burn     = rec.burn;
                            g_cont.hdrs[nid].u.furn.burn_max = rec.burn_max;
                            g_cont.hdrs[nid].u.furn.cook     = rec.cook;
                            if (rec.type == VF_CONT_HOPPER) g_cont.hdrs[nid].u.hop.cooldown = rec.cooldown;
                            vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, nid);
                            if (sl && rec.slot_count > 0u) {
                                if (fread(sl, sizeof(vf_inv_slot_t), rec.slot_count, f) != rec.slot_count) break;
                            }
                            if (rec.old_id < VF_CONT_MAX) remap[rec.old_id] = nid;
                            saved_partners[nid] = rec.partner_id;
                            vf_cont_rebuild_masks(&g_cont, nid);
                            vf_cont_wake(&g_cont, nid);
                        } else if (rec.slot_count > 0u) {
                            fseek(f, (long)(rec.slot_count * sizeof(vf_inv_slot_t)), SEEK_CUR);
                        }
                    }
                    /* Remap double-chest partner_id via old_id -> new_id table */
                    for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) {
                        if (!(g_cont.hdrs[i].flags & VF_CONT_F_USED)) continue;
                        uint16_t old_p = saved_partners[i];
                        if (old_p < VF_CONT_MAX && remap[old_p] != VF_CONT_NONE) {
                            g_cont.hdrs[i].partner_id = remap[old_p];
                        }
                    }
                }
            } else if (tag == VF_TAG_ENDR && len >= sizeof(g_cont.ender_inv)) {
                if (fread(g_cont.ender_inv, sizeof(g_cont.ender_inv), 1u, f) != 1u) { /* ignore */ }
            } else if (tag == VF_TAG_SHLK && len >= sizeof(uint32_t)) {
                uint32_t bcnt = 0u;
                if (fread(&bcnt, sizeof(uint32_t), 1u, f) == 1u) {
                    for (uint32_t i = 0u; i < bcnt; ++i) {
                        uint8_t bid8 = 0u;
                        if (fread(&bid8, 1u, 1u, f) != 1u) break;
                        vf_inv_slot_t tmp[27];
                        if (fread(tmp, sizeof(vf_inv_slot_t), 27u, f) != 27u) break;
                        if (bid8 > 0u) {
                            g_cont.shulker_bags[bid8].used = 1u;
                            memcpy(g_cont.shulker_bags[bid8].slots, tmp, sizeof(tmp));
                        }
                    }
                }
            }
            /* Forward-compatible seek: cleanly skips any unknown future chunk or trailing bytes */
            fseek(f, next_pos, SEEK_SET);
        }
        fclose(f);
        return;
    }

    if (hdr[0] != STONE_SAVE_MAGIC && hdr[0] != STONE_SAVE_MAGIC_V1) {
        fclose(f);
        return;
    }
    float px = 0, py = 2, pz = 0;
    if (fread(&px, sizeof(float), 1, f) == 1 &&
        fread(&py, sizeof(float), 1, f) == 1 &&
        fread(&pz, sizeof(float), 1, f) == 1) {
        g_phys.tiles[0].px[0] = px;
        g_phys.tiles[0].py[0] = py;
        g_phys.tiles[0].pz[0] = pz;
    }
    if (hdr[0] == STONE_SAVE_MAGIC) {
        int32_t sel32 = 0;
        if (fread(&sel32, sizeof(int32_t), 1, f) == 1 && sel32 >= 0 && sel32 < 9) g_selected = sel32;
        if (fread(g_inv, sizeof(g_inv), 1, f) != 1) { /* keep defaults on short read */ }
    }

    uint16_t rle[8192];
    uint32_t mod_cnt = hdr[1];
    for (uint32_t i = 0; i < mod_cnt; ++i) {
        int32_t coords[3];
        uint32_t rle_pairs = 0;
        if (fread(coords, sizeof(int32_t), 3, f) != 3) break;
        if (fread(&rle_pairs, sizeof(uint32_t), 1, f) != 1 || rle_pairs > 4096u) break;
        if (fread(rle, sizeof(uint16_t), rle_pairs * 2u, f) != rle_pairs * 2u) break;

        int32_t s = get_or_alloc_slot(coords[0], coords[1], coords[2]);
        if (s < 0) continue;
        uint32_t pos = 0;
        for (uint32_t p = 0; p < rle_pairs && pos < 4096u; ++p) {
            uint16_t run = rle[p * 2u + 0u];
            uint16_t val = rle[p * 2u + 1u];
            for (uint16_t k = 0; k < run && pos < 4096u; ++k) {
                uint32_t x = pos & 15u, z = (pos >> 4u) & 15u, y = (pos >> 8u) & 15u;
                sec_write_blk(&g_secs[s], x, y, z, val);
                pos++;
            }
        }
        g_secs[s].modified   = 1;
        g_secs[s].dirty_mesh = 1;
    }
    fclose(f);
}

static void upload_procedural_block(uint32_t layer, uint8_t r0, uint8_t g0, uint8_t b0, int var) {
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
    vf_world_gl_upload_sprite_bc1(layer, rgba, 16u, 16u);
}


/* ============================================================================
 * 5/20 FLORA Simulation & GPU Instance Builder
 *  - Single light hook vf_get_flora_light() (fast sky+day/night stub -> 6/20 LIGHT)
 *  - Cached farmland moisture with honest 9x9 alternative-water-source recheck
 *  - Binary min-heap sapling scheduler (strict <= 1 tree/tick cap, lazy pop)
 *  - Time-sliced section growth (<= 2 sections/tick, 600-tick pulse, organic %)
 * ============================================================================ */
static uint8_t vf_get_flora_light(int32_t wx, int32_t wy, int32_t wz) {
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

static int is_farmland_hydrated(int32_t fx, int32_t fy, int32_t fz) {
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

static void update_farmland_moisture_area(int32_t wx, int32_t wy, int32_t wz) {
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

static void step_flora_simulation(void) {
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

static uint32_t build_flora_instances(vf_flora_inst_t *out, uint32_t max_cnts, const float cam[3]) {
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

void vf_stone_init(uint16_t dirt_tex, uint16_t cobble_tex, uint16_t stone_tex, const char *save_path) {
    if (save_path && save_path[0]) {
        snprintf(g_save_path, sizeof(g_save_path), "%s", save_path);
    }
    vf_gl_state_t *gl = vf_world_get_gl_state();
    if (!gl || !gl->initialized) {
        if (vf_world_gl_init(16u, 2048u) == 0) {
            upload_procedural_block(0u, 128, 128, 132, 16);
            upload_procedural_block(1u, 134, 96, 67, 16);
            upload_procedural_block(2u, 114, 114, 118, 22);
            g_tex[VF_ST_STONE]  = 0;
            g_tex[VF_ST_DIRT]   = 1;
            g_tex[VF_ST_COBBLE] = 2;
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
    g_open_drum = -1;
    g_bb_tex_uploaded = 0;
    memset(g_chest_anims, 0, sizeof(g_chest_anims));
    vf_fp_init(&g_footprints);
    vf_sapling_heap_init(&g_sapling_heap);
    g_flora_sec_cursor = 0u;
    init_block_defs();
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
}

static void get_cam_eye_interp(float out[3], float alpha) {
    const vf_phys_tile8_t *t = &g_phys.tiles[0];
    float px = t->prev_px[0] + (t->px[0] - t->prev_px[0]) * alpha;
    float py = t->prev_py[0] + (t->py[0] - t->prev_py[0]) * alpha;
    float pz = t->prev_pz[0] + (t->pz[0] - t->prev_pz[0]) * alpha;
    float def = t->deform[0];
    float eye_y = py + (g_player_sneaking ? 1.40f : 1.62f) * (1.0f + def) + g_cam_step_offset;

    /* Camera hitbox clamp (0.22m margin from solid walls/ceiling) */
    int32_t bx = (int32_t)floorf(px), by = (int32_t)floorf(eye_y), bz = (int32_t)floorf(pz);
    if (is_world_solid_1bit(bx, by, bz)) {
        eye_y = py + 1.40f;
    }
    out[0] = px; out[1] = eye_y; out[2] = pz;
}

static void get_cam_eye(float out[3]) {
    get_cam_eye_interp(out, 1.0f);
}

static void update_raycast(float yaw_deg, float pitch_deg) {
    float cam[3];
    get_cam_eye(cam);
    float yr = yaw_deg * 0.0174532925f, pr = pitch_deg * 0.0174532925f;
    float cp = cosf(pr);
    float dx = -sinf(yr) * cp, dy = -sinf(pr), dz = cosf(yr) * cp;

    g_hit_valid = 0;
    int holding_empty_bucket = (g_selected >= 0 && g_selected < 9 && g_inv[g_selected].count > 0 &&
                                g_bucket_empty_id > 0u && g_inv[g_selected].item_id == g_bucket_empty_id);
    int32_t prev_x = INT32_MIN, prev_y = INT32_MIN, prev_z = INT32_MIN;
    const float MAX_DIST = 8.0f;
    for (int step = 0; step <= 320; ++step) {
        float t = (float)step * 0.025f;
        int32_t bx = (int32_t)floorf(cam[0] + dx * t);
        int32_t by = (int32_t)floorf(cam[1] + dy * t);
        int32_t bz = (int32_t)floorf(cam[2] + dz * t);
        if (bx == prev_x && by == prev_y && bz == prev_z) continue;

        if (holding_empty_bucket && step > 0) {
            uint8_t fl = get_fluid_world(bx, by, bz);
            int is_src = (fl != 0u && VF_FLUID_LVL(fl) == 0u && VF_FLUID_FALL(fl) == 0u);
            int is_ps  = (g_powder_snow_id > 0u && VF_CELL_ID(get_block_world(bx, by, bz)) == g_powder_snow_id);
            if (is_src || is_ps) {
                g_hit_valid = 1;
                g_hit_x = bx; g_hit_y = by; g_hit_z = bz;
                g_hit_nx = prev_x - bx; g_hit_ny = prev_y - by; g_hit_nz = prev_z - bz;
                g_hit_fx = 0.5f; g_hit_fy = 0.5f; g_hit_fz = 0.5f;
                return;
            }
        }

        {
            uint16_t rcell = get_block_world(bx, by, bz);
            uint16_t rbid  = VF_CELL_ID(rcell);
            int hit_door_top = 0;
            if (rbid == VF_ST_AIR && by > 0) {
                uint16_t bbelow = VF_CELL_ID(get_block_world(bx, by - 1, bz));
                if (is_rs_block(bbelow) && VF_RS_RT_SPECS[bbelow - g_rs_rt_start].rs_kind == VF_RS_KIND_DOOR) {
                    rbid = bbelow;
                    hit_door_top = 1;
                }
            }
            if (step > 0 && is_rs_block(rbid) && !VF_RS_RT_SPECS[rbid - g_rs_rt_start].is_cube) {
                uint8_t rk = VF_RS_RT_SPECS[rbid - g_rs_rt_start].rs_kind;
                vf_subbox_t rbox = { 0, 0, 0, 16, 16, 16 };
                if (rk == VF_RS_KIND_WIRE)            rbox = (vf_subbox_t){ 0, 0, 0, 16, 2, 16 };
                else if (rk == VF_RS_KIND_PLATE)      rbox = (vf_subbox_t){ 1, 0, 1, 15, 2, 15 };
                else if (rk == VF_RS_KIND_BUTTON)     rbox = (vf_subbox_t){ 5, 0, 5, 11, 3, 11 };
                else if (rk == VF_RS_KIND_REPEATER || rk == VF_RS_KIND_COMPARATOR)
                                                      rbox = (vf_subbox_t){ 0, 0, 0, 16, 3, 16 };
                else if (rk == VF_RS_KIND_TORCH)      rbox = (vf_subbox_t){ 6, 0, 6, 10, 10, 10 };
                else if (rk == VF_RS_KIND_LEVER)      rbox = (vf_subbox_t){ 5, 0, 5, 11, 10, 11 };
                else if (rk == VF_RS_KIND_TRIPWIRE)   rbox = (vf_subbox_t){ 5, 1, 5, 11, 8, 11 };
                else if (rk == VF_RS_KIND_BUS) {
                    int has_up = (vf_rs_find(&g_rs, 0u, bx, by + 1, bz) != VF_RS_NONE);
                    rbox = has_up ? (vf_subbox_t){ 2, 0, 2, 14, 16, 14 }
                                  : (vf_subbox_t){ 2, 0, 2, 14, 7, 14 };
                }
                else if (rk == VF_RS_KIND_MUX || rk == VF_RS_KIND_REG || rk == VF_RS_KIND_ALU)
                                                      rbox = (vf_subbox_t){ 0, 0, 0, 16, 3, 16 };
                else if (rk == VF_RS_KIND_DOOR)       rbox = (vf_subbox_t){ 0, 0, 0, 16, 16, 16 };
                float ht = 0.0f;
                int32_t hnx = prev_x - bx, hny = prev_y - by, hnz = prev_z - bz;
                float hfx = 0.5f, hfy = 0.5f, hfz = 0.5f;
                if (vf_ray_hit_subboxes(cam[0], cam[1], cam[2], dx, dy, dz, bx, by, bz,
                                        &rbox, 1u, MAX_DIST, &ht, &hnx, &hny, &hnz, &hfx, &hfy, &hfz)) {
                    g_hit_valid = 1;
                    g_hit_x = bx; g_hit_y = hit_door_top ? (by - 1) : by; g_hit_z = bz;
                    g_hit_nx = hnx; g_hit_ny = hny; g_hit_nz = hnz;
                    g_hit_fx = hfx; g_hit_fy = hfy; g_hit_fz = hfz;
                    return;
                }
            }
        }
        if (world_has_shape_bit(bx, by, bz)) {
            uint16_t cell = get_block_world(bx, by, bz);
            uint16_t bid  = VF_CELL_ID(cell);
            if (bid < g_block_def_count) {
                uint8_t sk   = g_block_defs[bid].orient_mode;
                uint8_t meta = VF_CELL_META(cell);
                uint8_t conn = get_shape_conn4(bx, by, bz, sk);
                uint8_t corn = (sk == VF_SHAPE_STAIRS) ? get_stair_corner(bx, by, bz, meta) : 0u;
                vf_subbox_t boxes[5];
                uint32_t nb = vf_shape_get_boxes(sk, meta, conn, corn, 0, boxes);
                float ht = 0.0f;
                int32_t hnx = 0, hny = 0, hnz = 0;
                float hfx = 0.5f, hfy = 0.5f, hfz = 0.5f;
                if (vf_ray_hit_subboxes(cam[0], cam[1], cam[2], dx, dy, dz, bx, by, bz,
                                        boxes, nb, MAX_DIST, &ht, &hnx, &hny, &hnz, &hfx, &hfy, &hfz)) {
                    g_hit_valid = 1;
                    g_hit_x = bx; g_hit_y = by; g_hit_z = bz;
                    g_hit_nx = hnx; g_hit_ny = hny; g_hit_nz = hnz;
                    g_hit_fx = hfx; g_hit_fy = hfy; g_hit_fz = hfz;
                    return;
                }
            }
        } else if (step > 0 && (is_world_solid_1bit(bx, by, bz) || world_has_support_bit(bx, by, bz) || world_has_flora_bit(bx, by, bz) || (g_powder_snow_id > 0u && VF_CELL_ID(get_block_world(bx, by, bz)) == g_powder_snow_id))) {
            vf_subbox_t full = { 0, 0, 0, 16, 16, 16 };
            float ht = 0.0f;
            int32_t hnx = prev_x - bx, hny = prev_y - by, hnz = prev_z - bz;
            float hfx = 0.5f, hfy = 0.5f, hfz = 0.5f;
            (void)vf_ray_hit_subboxes(cam[0], cam[1], cam[2], dx, dy, dz, bx, by, bz,
                                      &full, 1u, MAX_DIST, &ht, &hnx, &hny, &hnz, &hfx, &hfy, &hfz);
            g_hit_valid = 1;
            g_hit_x = bx; g_hit_y = by; g_hit_z = bz;
            g_hit_nx = hnx; g_hit_ny = hny; g_hit_nz = hnz;
            g_hit_fx = hfx; g_hit_fy = hfy; g_hit_fz = hfz;
            return;
        }
        prev_x = bx; prev_y = by; prev_z = bz;
    }
}


static uint8_t inv_try_add_item(uint16_t item_id, uint8_t amount) {
    if (item_id == VF_ST_AIR || amount == 0) return 0u;
    uint8_t max_stk = (item_id < g_block_def_count) ? (uint8_t)(1u << g_block_defs[item_id].max_stack_shift) : 64u;
    if (max_stk == 0u) max_stk = 1u;
    for (int i = 0; i < 36 && amount > 0; ++i) {
        if (g_inv[i].item_id == item_id && g_inv[i].count < max_stk) {
            uint8_t space = (uint8_t)(max_stk - g_inv[i].count);
            uint8_t add = (amount < space) ? amount : space;
            g_inv[i].count += add;
            amount -= add;
        }
    }
    for (int i = 0; i < 36 && amount > 0; ++i) {
        if (g_inv[i].item_id == VF_ST_AIR || g_inv[i].count == 0) {
            uint8_t add = (amount < max_stk) ? amount : max_stk;
            g_inv[i].item_id = item_id;
            g_inv[i].count   = add;
            g_inv[i].flags   = 0u;
            amount -= add;
        }
    }
    return amount;
}

static void inv_add_item(uint16_t item_id, uint8_t amount) {
    (void)inv_try_add_item(item_id, amount);
}

void vf_stone_inv_get_all(vf_inv_slot_t out36[36], vf_inv_slot_t *out_cursor) {
    if (out36) memcpy(out36, g_inv, sizeof(g_inv));
    if (out_cursor) *out_cursor = g_inv_cursor;
}


static void drop_items_world(uint16_t item_id, uint8_t count) {
    if (item_id == VF_ST_AIR || item_id >= g_block_def_count || count == 0) return;
    float cam[3];
    get_cam_eye(cam);
    float yr = g_last_yaw * 0.0174532925f, pr = g_last_pitch * 0.0174532925f;
    float cp = cosf(pr);
    float dx = -sinf(yr) * cp, dy = -sinf(pr), dz = cosf(yr) * cp;
    uint16_t tex = g_block_defs[item_id].tex_faces[0];
    for (uint8_t k = 0; k < count; ++k) {
        float jx = ((float)((k * 73u) & 31u) / 31.0f - 0.5f) * 0.6f;
        float jz = ((float)((k * 137u) & 31u) / 31.0f - 0.5f) * 0.6f;
        uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex,
                                        cam[0] + dx * 0.7f, cam[1] - 0.2f + dy * 0.7f, cam[2] + dz * 0.7f,
                                        dx * 12.0f + jx, dy * 12.0f + 2.2f, dz * 12.0f + jz,
                                        0.22f, 0.44f, 5.0f, 0.45f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
        if (bid != UINT32_MAX) {
            g_phys.tiles[bid >> 3u].item_id[bid & 7u] = item_id;
            g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.50f;
        }
    }
}

void vf_stone_inv_clear_all(void) {
    for (int i = 0; i < 36; ++i) free_slot_aux(g_inv[i].item_id, g_inv[i].flags);
    free_slot_aux(g_inv_cursor.item_id, g_inv_cursor.flags);
    memset(g_inv, 0, sizeof(g_inv));
    g_inv_cursor = (vf_inv_slot_t){ 0, 0, 0 };
    g_dirty_disk = 1;
}

void vf_stone_inv_clear_cursor(void) {
    free_slot_aux(g_inv_cursor.item_id, g_inv_cursor.flags);
    g_inv_cursor = (vf_inv_slot_t){ 0, 0, 0 };
    g_dirty_disk = 1;
}

void vf_stone_inv_creative_click(uint16_t item_id, int shift_down, int rmb_click) {
    if (item_id == VF_ST_AIR || item_id >= g_block_def_count) return;
    if (shift_down) {
        for (int i = 0; i < 36; ++i) {
            if (g_inv[i].item_id == item_id && g_inv[i].count < 64u) {
                g_inv[i].count = 64u;
                g_dirty_disk = 1;
                return;
            }
        }
        for (int i = 0; i < 36; ++i) {
            if (g_inv[i].count == 0u) {
                g_inv[i].item_id = item_id;
                g_inv[i].count   = 64u;
                g_dirty_disk = 1;
                return;
            }
        }
        return;
    }
    uint8_t ccap = (is_shulker_block(item_id) || is_tool_item(item_id)) ? 1u : 64u;
    if (g_inv_cursor.count == 0u) {
        g_inv_cursor.item_id = item_id;
        g_inv_cursor.count   = rmb_click ? 1u : ccap;
        g_inv_cursor.flags   = 0u;
        } else if (g_inv_cursor.item_id == item_id) {
        uint16_t next = (uint16_t)(g_inv_cursor.count + (rmb_click ? 1u : 64u));
        g_inv_cursor.count = (next > 64u) ? 64u : next;
    } else {
        g_inv_cursor.item_id = 0u;
        g_inv_cursor.count   = 0u;
        }
    g_dirty_disk = 1;
}

void vf_stone_inv_handle_input(int hovered_slot, int inside_panel,
                               int lmb_down, int rmb_down,
                               int shift_down, int ctrl_down,
                               int q_edge, int key_1to9, float dt)
{
    static int prev_lmb = 0, prev_rmb = 0;
    static int drag_mode = 0; /* 0 = none, 1 = LMB distribute, 2 = RMB paint 1 */
    static uint8_t drag_visited[36];
    static int drag_slots[36];
    static int drag_cnt = 0;
    static vf_inv_slot_t drag_start_cur = {0,0,0};
    static uint8_t drag_orig_cnt[36];
    static float dbl_timer = 1.0f;
    static int dbl_last_slot = -1;

    dbl_timer += dt;
    int lmb_click = (lmb_down && !prev_lmb);
    int rmb_click = (rmb_down && !prev_rmb);
    prev_lmb = lmb_down;
    prev_rmb = rmb_down;

    /* 1. Click outside inventory drops held cursor stack */
    if (!inside_panel && (lmb_click || rmb_click) && g_inv_cursor.count > 0) {
        if (lmb_click) {
            drop_items_world(g_inv_cursor.item_id, g_inv_cursor.count);
            g_inv_cursor = (vf_inv_slot_t){0,0,0};
        } else {
            drop_items_world(g_inv_cursor.item_id, 1);
            g_inv_cursor.count--;
            if (g_inv_cursor.count == 0) g_inv_cursor.item_id = 0;
        }
        g_dirty_disk = 1;
        return;
    }

    /* 2. Keys 1..9 over hovered slot -> swap with hotbar[key_1to9] */
    if (key_1to9 >= 0 && key_1to9 < 9 && hovered_slot >= 0 && hovered_slot < 36 && hovered_slot != key_1to9) {
        vf_inv_slot_t tmp = g_inv[hovered_slot];
        g_inv[hovered_slot] = g_inv[key_1to9];
        g_inv[key_1to9] = tmp;
        g_dirty_disk = 1;
    }

    /* 3. Q / Ctrl+Q over hovered slot -> drop 1 or full stack */
    if (q_edge && hovered_slot >= 0 && hovered_slot < 36 && g_inv[hovered_slot].count > 0) {
        uint8_t n = ctrl_down ? g_inv[hovered_slot].count : 1;
        drop_items_world(g_inv[hovered_slot].item_id, n);
        g_inv[hovered_slot].count -= n;
        if (g_inv[hovered_slot].count == 0) g_inv[hovered_slot].item_id = 0;
        g_dirty_disk = 1;
    }

    /* 4. Shift + LMB -> move 1 stack, or Shift + Double-LMB -> move ALL stacks of same item */
    if (lmb_click && shift_down && hovered_slot >= 0 && hovered_slot < 36) {
        static float    shift_dbl_timer = 1.0f;
        static uint16_t shift_dbl_item  = 0u;
        static int      shift_dbl_half  = -1;
        int src_half = (hovered_slot < 9) ? 0 : 1;
        int dst_start = (src_half == 0) ? 9 : 0;
        int dst_end   = (src_half == 0) ? 36 : 9;
        uint16_t target_id = g_inv[hovered_slot].count > 0 ? g_inv[hovered_slot].item_id : g_inv_cursor.item_id;
        int is_mass = (dbl_timer < 0.35f && shift_dbl_half == src_half && shift_dbl_item != 0u &&
                       (target_id == 0u || target_id == shift_dbl_item));
        (void)shift_dbl_timer;
        if (is_mass) {
            uint16_t move_id = shift_dbl_item;
            int s_start = (src_half == 0) ? 0 : 9;
            int s_end   = (src_half == 0) ? 9 : 36;
            for (int si = s_start; si < s_end; ++si) {
                vf_inv_slot_t *src = &g_inv[si];
                if (src->count == 0 || src->item_id != move_id) continue;
                for (int pass = 0; pass < 2 && src->count > 0; ++pass) {
                    for (int di = dst_start; di < dst_end && src->count > 0; ++di) {
                        vf_inv_slot_t *dst = &g_inv[di];
                        if (pass == 0 && dst->item_id == src->item_id && dst->count < 64) {
                            uint8_t add = (src->count < (uint8_t)(64 - dst->count)) ? src->count : (uint8_t)(64 - dst->count);
                            dst->count += add;
                            src->count -= add;
                        } else if (pass == 1 && dst->count == 0) {
                            *dst = *src;
                            *src = (vf_inv_slot_t){0,0,0};
                        }
                    }
                }
                if (src->count == 0) src->item_id = 0;
            }
            dbl_timer = 1.0f;
            shift_dbl_item = 0u;
            g_dirty_disk = 1;
            return;
        }
        if (g_inv[hovered_slot].count > 0) {
            vf_inv_slot_t *src = &g_inv[hovered_slot];
            uint16_t moved_id = src->item_id;
            for (int pass = 0; pass < 2 && src->count > 0; ++pass) {
                for (int i = dst_start; i < dst_end && src->count > 0; ++i) {
                    vf_inv_slot_t *dst = &g_inv[i];
                    if (pass == 0 && dst->item_id == src->item_id && dst->count < 64) {
                        uint8_t add = (src->count < (uint8_t)(64 - dst->count)) ? src->count : (uint8_t)(64 - dst->count);
                        dst->count += add;
                        src->count -= add;
                    } else if (pass == 1 && dst->count == 0) {
                        *dst = *src;
                        *src = (vf_inv_slot_t){0,0,0};
                    }
                }
            }
            if (src->count == 0) src->item_id = 0;
            dbl_timer = 0.0f;
            shift_dbl_item = moved_id;
            shift_dbl_half = src_half;
            g_dirty_disk = 1;
            return;
        }
    }

    /* 5. Double-click LMB -> gather matching items into cursor up to 64 */
    if (lmb_click && hovered_slot >= 0 && hovered_slot < 36) {
        if (dbl_timer < 0.32f && dbl_last_slot == hovered_slot && g_inv_cursor.count > 0 && g_inv_cursor.count < 64) {
            for (int i = 0; i < 36 && g_inv_cursor.count < 64; ++i) {
                if (g_inv[i].item_id == g_inv_cursor.item_id && g_inv[i].count > 0) {
                    uint8_t need = (uint8_t)(64 - g_inv_cursor.count);
                    uint8_t take = (g_inv[i].count < need) ? g_inv[i].count : need;
                    g_inv_cursor.count += take;
                    g_inv[i].count -= take;
                    if (g_inv[i].count == 0) g_inv[i].item_id = 0;
                }
            }
            dbl_timer = 1.0f;
            g_dirty_disk = 1;
            return;
        }
        dbl_timer = 0.0f;
        dbl_last_slot = hovered_slot;
    }

    /* 6. Drag-distribute (LMB) & Drag-place-1 (RMB) */
    if (lmb_click && g_inv_cursor.count > 0 && hovered_slot >= 0) {
        drag_mode = 1;
        memset(drag_visited, 0, sizeof(drag_visited));
        drag_cnt = 0;
        drag_start_cur = g_inv_cursor;
        for (int i = 0; i < 36; ++i) drag_orig_cnt[i] = g_inv[i].count;
    } else if (rmb_click && g_inv_cursor.count > 0 && hovered_slot >= 0) {
        drag_mode = 2;
        memset(drag_visited, 0, sizeof(drag_visited));
    }

    if (drag_mode == 1 && lmb_down) {
        if (hovered_slot >= 0 && hovered_slot < 36 && !drag_visited[hovered_slot]) {
            vf_inv_slot_t *s = &g_inv[hovered_slot];
            if (s->count == 0 || s->item_id == drag_start_cur.item_id) {
                drag_visited[hovered_slot] = 1;
                drag_slots[drag_cnt++] = hovered_slot;
                if (drag_cnt > 1) {
                    uint8_t per = (uint8_t)(drag_start_cur.count / (uint8_t)drag_cnt);
                    if (per == 0) per = 1;
                    uint8_t left = drag_start_cur.count;
                    for (int k = 0; k < drag_cnt; ++k) {
                        int idx = drag_slots[k];
                        uint8_t space = (uint8_t)(64 - drag_orig_cnt[idx]);
                        uint8_t add = (per < space) ? per : space;
                        if (add > left) add = left;
                        g_inv[idx].item_id = drag_start_cur.item_id;
                        g_inv[idx].count = (uint8_t)(drag_orig_cnt[idx] + add);
                        left -= add;
                    }
                    g_inv_cursor.count = left;
                    if (left == 0) g_inv_cursor.item_id = 0;
                    g_dirty_disk = 1;
                }
            }
        }
        return;
    }

    if (drag_mode == 2 && rmb_down) {
        if (hovered_slot >= 0 && hovered_slot < 36 && !drag_visited[hovered_slot] && g_inv_cursor.count > 0) {
            vf_inv_slot_t *s = &g_inv[hovered_slot];
            if (s->count == 0 || (s->item_id == g_inv_cursor.item_id && s->count < 64)) {
                drag_visited[hovered_slot] = 1;
                s->item_id = g_inv_cursor.item_id;
                s->count++;
                g_inv_cursor.count--;
                if (g_inv_cursor.count == 0) g_inv_cursor.item_id = 0;
                g_dirty_disk = 1;
            }
        }
        return;
    }

    /* End of LMB drag with only 1 slot -> normal LMB click */
    if (drag_mode == 1 && !lmb_down) {
        if (drag_cnt == 1) vf_stone_inv_click(drag_slots[0], 0);
        drag_mode = 0;
        return;
    }
    if (drag_mode == 2 && !rmb_down) {
        drag_mode = 0;
        return;
    }

    /* Standard single clicks when cursor was empty */
    if (hovered_slot >= 0 && hovered_slot < 36) {
        if (lmb_click) vf_stone_inv_click(hovered_slot, 0);
        if (rmb_click) vf_stone_inv_click(hovered_slot, 1);
    }
}

void vf_stone_inv_click(int slot_idx, int right_click) {
    if (slot_idx < 0 || slot_idx >= 36) return;
    g_dirty_disk = 1;
    vf_inv_slot_t *s = &g_inv[slot_idx];
    if (!right_click) {
        if (g_inv_cursor.count == 0) {
            if (s->count > 0) { g_inv_cursor = *s; *s = (vf_inv_slot_t){0,0,0}; }
        } else if (s->count == 0) {
            *s = g_inv_cursor; g_inv_cursor = (vf_inv_slot_t){0,0,0};
        } else if (s->item_id == g_inv_cursor.item_id) {
            uint8_t space = (uint8_t)(64 - s->count);
            uint8_t move = (g_inv_cursor.count < space) ? g_inv_cursor.count : space;
            s->count += move;
            g_inv_cursor.count -= move;
            if (g_inv_cursor.count == 0) g_inv_cursor.item_id = 0;
        } else {
            vf_inv_slot_t tmp = *s; *s = g_inv_cursor; g_inv_cursor = tmp;
        }
    } else {
        if (g_inv_cursor.count == 0) {
            if (s->count > 0) {
                uint8_t half = (uint8_t)((s->count + 1) / 2);
                g_inv_cursor = (vf_inv_slot_t){ s->item_id, half, 0 };
                s->count -= half;
                if (s->count == 0) s->item_id = 0;
            }
        } else if (s->count == 0 || (s->item_id == g_inv_cursor.item_id && s->count < 64)) {
            s->item_id = g_inv_cursor.item_id;
            s->count++;
            g_inv_cursor.count--;
            if (g_inv_cursor.count == 0) g_inv_cursor.item_id = 0;
        }
    }
}

void vf_stone_scroll_slot(int delta) {
    g_dirty_disk = 1;
    g_selected = (g_selected + delta) % 9;
    if (g_selected < 0) g_selected += 9;
}

void vf_stone_cycle_slot_block(int delta) {
    if (!g_inited || g_block_def_count <= 1u) return;
    int step = (delta >= 0) ? 1 : -1;
    int cur = (int)g_inv[g_selected].item_id;
    int max_id = (int)g_block_def_count - 1;
    for (int tries = 0; tries < (int)g_block_def_count; ++tries) {
        cur += step;
        if (cur > max_id) cur = 1;
        if (cur < 1) cur = max_id;
        const vf_block_def_t *def = &g_block_defs[cur];
        if (def->base_block_id != 0u && def->base_block_id != (uint16_t)cur) continue;
        g_inv[g_selected].item_id = (uint16_t)cur;
        g_inv[g_selected].count   = 64u;
        g_dirty_disk = 1;
        fprintf(stdout, "[VoxelFlow][Cube] Slot %d -> #%d %s (tex=%u, rough=%u, metal=%u)\n",
                g_selected + 1, cur, vf_stone_get_block_name((uint16_t)cur),
                (unsigned)def->tex_faces[0], (unsigned)def->roughness_q8,
                (unsigned)((def->flags & VF_BLK_F_METALLIC) != 0u));
        fflush(stdout);
        return;
    }
}


/* Pure DOD AoSoA fluid & powder-snow physics pass (buoyancy + 4-neighbor flow current) */

static void rs_piston_try_push(uint16_t pid, int sticky, int extend) {
    if (g_rs.cooldown[pid] > 0u) return;
    int f = (g_rs.facing[pid] < 6u) ? (int)g_rs.facing[pid] : 0;
    int dx = VF_RS_DX[f], dy = VF_RS_DY[f], dz = VF_RS_DZ[f];
    int32_t bx = g_rs.wx[pid], by = g_rs.wy[pid], bz = g_rs.wz[pid];
    if (extend) {
        int cnt = 0;
        uint16_t cells[VF_RS_PISTON_MAX_PUSH];
        while (cnt < (int)VF_RS_PISTON_MAX_PUSH) {
            int32_t tx = bx + dx * (cnt + 1), ty = by + dy * (cnt + 1), tz = bz + dz * (cnt + 1);
            uint16_t c = get_block_world(tx, ty, tz);
            uint16_t id = VF_CELL_ID(c);
            if (id == VF_ST_AIR) break;
            if (id >= g_block_def_count || g_block_defs[id].hardness_ticks == 0xFFFFu) return;
            cells[cnt++] = c;
        }
        if (cnt == (int)VF_RS_PISTON_MAX_PUSH) {
            uint16_t end_c = get_block_world(bx + dx * (cnt + 1), by + dy * (cnt + 1), bz + dz * (cnt + 1));
            if (VF_CELL_ID(end_c) != VF_ST_AIR) return;
        }
        for (int i = cnt - 1; i >= 0; --i) {
            set_block_world(bx + dx * (i + 2), by + dy * (i + 2), bz + dz * (i + 2), cells[i]);
        }
        if (cnt > 0) set_block_world(bx + dx, by + dy, bz + dz, VF_ST_AIR);
        g_rs.cooldown[pid] = VF_RS_PISTON_CD;
    } else if (sticky) {
        int32_t sx = bx + dx * 2, sy = by + dy * 2, sz = bz + dz * 2;
        uint16_t c = get_block_world(sx, sy, sz);
        uint16_t id = VF_CELL_ID(c);
        if (id != VF_ST_AIR && id < g_block_def_count && g_block_defs[id].hardness_ticks != 0xFFFFu &&
            VF_CELL_ID(get_block_world(bx + dx, by + dy, bz + dz)) == VF_ST_AIR) {
            set_block_world(bx + dx, by + dy, bz + dz, c);
            set_block_world(sx, sy, sz, VF_ST_AIR);
            g_rs.cooldown[pid] = VF_RS_PISTON_CD;
        }
    }
}

static void rs_tnt_detonate(int32_t cx, int32_t cy, int32_t cz) {
    set_block_world(cx, cy, cz, VF_ST_AIR);
    for (int dz = -3; dz <= 3; ++dz) {
        for (int dy = -3; dy <= 3; ++dy) {
            for (int dx = -3; dx <= 3; ++dx) {
                if (dx * dx + dy * dy + dz * dz > 10) continue;
                int32_t x = cx + dx, y = cy + dy, z = cz + dz;
                uint16_t id = VF_CELL_ID(get_block_world(x, y, z));
                if (id == VF_ST_AIR || id >= g_block_def_count) continue;
                if (g_block_defs[id].hardness_ticks == 0xFFFFu) continue;
                set_block_world(x, y, z, VF_ST_AIR);
                if (((x ^ y ^ z) & 3) == 0) {
                    uint16_t tex = g_block_defs[id].tex_faces[0];
                    uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex,
                                                    (float)x + 0.5f, (float)y + 0.4f, (float)z + 0.5f,
                                                    (float)dx * 1.8f, 4.2f, (float)dz * 1.8f,
                                                    0.18f, 0.36f, 4.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
                    if (bid != UINT32_MAX) {
                        g_phys.tiles[bid >> 3u].item_id[bid & 7u] = id;
                        g_phys.tiles[bid >> 3u].item_count[bid & 7u] = 1u;
                        g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.25f;
                    }
                }
            }
        }
    }
}

static void rs_step_world(void) {
    bb_ensure_procedural_textures();
    if (g_rs.node_count == 0u) return;
    vf_rs_compile_dirty(&g_rs);
    int32_t pbx = (int32_t)floorf(g_phys.tiles[0].px[0]);
    int32_t pby = (int32_t)floorf(g_phys.tiles[0].py[0] + 0.05f);
    int32_t pbz = (int32_t)floorf(g_phys.tiles[0].pz[0]);

    /* Refresh external sensors (daylight, pressure plates, tripwire, comparator container read) */
    uint8_t sun_lvl = (g_time_u < 0.666f) ? (uint8_t)(15.0f * sinf(g_time_u * 4.712389f)) : 0u;
    if (sun_lvl > 15u) sun_lvl = 15u;

    for (uint16_t ui = 0u; ui < g_rs.used_node_count; ++ui) {
        uint16_t id = g_rs.used_nodes[ui];
        if (!g_rs.used[id]) continue;
        uint8_t k = g_rs.kind[id];
        if (k == VF_RS_KIND_DAYLIGHT) {
            if (g_rs.net_val[id] != sun_lvl) {
                g_rs.net_val[id] = sun_lvl;
                g_rs.state[id]   = sun_lvl;
                vf_rs_wake_island(&g_rs, g_rs.island_id[id]);
            }
        } else if (k == VF_RS_KIND_PLATE || k == VF_RS_KIND_TRIPWIRE) {
            uint8_t on = (g_rs.wx[id] == pbx && g_rs.wy[id] == pby && g_rs.wz[id] == pbz) ? 15u : 0u;
            if (g_rs.net_val[id] != on) {
                g_rs.net_val[id] = on;
                g_rs.state[id]   = on;
                vf_rs_wake_island(&g_rs, g_rs.island_id[id]);
            }
        } else if (k == VF_RS_KIND_COMPARATOR) {
            int f = (g_rs.facing[id] < 6u) ? (int)g_rs.facing[id] : 0;
            int32_t cx = g_rs.wx[id] - VF_RS_DX[f], cy = g_rs.wy[id] - VF_RS_DY[f], cz = g_rs.wz[id] - VF_RS_DZ[f];
            uint16_t cid = vf_cont_hash_find(&g_cont, pack_blk_key(cx, cy, cz));
            uint8_t lvl = 0u;
            if (cid < VF_CONT_MAX) {
                uint32_t non_empty = (uint32_t)__builtin_popcount(g_cont.hdrs[cid].non_empty_mask);
                uint32_t sc = g_cont.hdrs[cid].slot_count ? g_cont.hdrs[cid].slot_count : 1u;
                lvl = (uint8_t)((non_empty * 15u + sc - 1u) / sc);
                if (lvl > 15u) lvl = 15u;
            }
            if (g_rs.ext_input[id] != lvl) {
                g_rs.ext_input[id] = lvl;
                vf_rs_wake_island(&g_rs, g_rs.island_id[id]);
            }
        }
    }

    /* Step Babbage Analytical Drums (WFE 0% CPU sleep + per-drum 16 ops/tick budget) */
    for (uint8_t d = 0u; d < VF_BB_MAX_DRUMS; ++d) {
        if (!g_bb_drums.used[d]) continue;
        uint16_t nid = g_bb_drums.node_id[d];
        if (nid >= VF_RS_MAX_NODES || !g_rs.used[nid] || g_rs.kind[nid] != VF_RS_KIND_DRUM) continue;
        int32_t dx = g_rs.wx[nid], dy = g_rs.wy[nid], dz = g_rs.wz[nid];
        uint8_t changed_mask = 0u;
        for (int p = 0; p < 6; ++p) {
            uint16_t nb = vf_rs_find(&g_rs, g_rs.body_id[nid], dx + VF_RS_DX[p], dy + VF_RS_DY[p], dz + VF_RS_DZ[p]);
            uint8_t v = (nb != VF_RS_NONE) ? g_rs.visual_power[nb] : 0u;
            if (v != g_bb_drums.in_port[d][p]) {
                g_bb_drums.in_port[d][p] = v;
                changed_mask |= (uint8_t)(1u << p);
            }
        }
        if (vf_bb_drum_step_tick(&g_bb_cards, &g_bb_drums, d, changed_mask)) {
            uint8_t best_out = 0u;
            int any_ch = 0;
            for (int p = 0; p < 6; ++p) {
                uint8_t ov = g_bb_drums.out_port[d][p];
                if (ov > best_out) best_out = ov;
                if (g_rs.drum_port_out[d][p] != ov) {
                    g_rs.drum_port_out[d][p] = ov;
                    any_ch = 1;
                }
            }
            if (any_ch || g_rs.net_val[nid] != best_out) {
                g_rs.net_val[nid] = best_out;
                g_rs.state[nid]   = best_out;
                vf_rs_wake_island(&g_rs, g_rs.island_id[nid]);
            }
        }
    }
    vf_rs_step(&g_rs);

    /* Process rising/falling edge actuators */
    for (uint16_t ui = 0u; ui < g_rs.used_node_count; ++ui) {
        uint16_t id = g_rs.used_nodes[ui];
        if (!g_rs.used[id]) continue;
        uint8_t k  = g_rs.kind[id];
        int was_on = (g_rs.prev_state[id] > 0u);
        int is_on  = (g_rs.state[id] > 0u);
        if (k == VF_RS_KIND_PISTON || k == VF_RS_KIND_STICKY_PISTON) {
            if (is_on && !was_on)  rs_piston_try_push(id, k == VF_RS_KIND_STICKY_PISTON, 1);
            if (!is_on && was_on)  rs_piston_try_push(id, k == VF_RS_KIND_STICKY_PISTON, 0);
        } else if (k == VF_RS_KIND_TNT && is_on && !was_on) {
            rs_tnt_detonate(g_rs.wx[id], g_rs.wy[id], g_rs.wz[id]);
        } else if (k == VF_RS_KIND_CONTAINER_IO) {
            int p_now = (g_rs.visual_power[id] > 0u);
            if (p_now && !was_on) {
                g_rs.state[id] = 15u;
                uint16_t cid = vf_cont_hash_find(&g_cont, pack_blk_key(g_rs.wx[id], g_rs.wy[id], g_rs.wz[id]));
                if (cid < VF_CONT_MAX && g_cont.hdrs[cid].type == VF_CONT_DISPENSER) {
                    vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
                    for (uint32_t i = 0u; sl && i < g_cont.hdrs[cid].slot_count; ++i) {
                        if (sl[i].count == 0u || sl[i].item_id == 0u) continue;
                        uint16_t iid = sl[i].item_id;
                        uint16_t itex = vf_stone_get_tool_tex(iid, sl[i].flags);
                        uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, itex,
                                                        (float)g_rs.wx[id] + 0.5f, (float)g_rs.wy[id] + 1.1f, (float)g_rs.wz[id] + 0.5f,
                                                        0.0f, 3.8f, 0.0f,
                                                        0.18f, 0.36f, 4.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
                        if (bid != UINT32_MAX) {
                            g_phys.tiles[bid >> 3u].item_id[bid & 7u] = iid;
                            g_phys.tiles[bid >> 3u].item_count[bid & 7u] = 1u;
                            g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.25f;
                        }
                        sl[i].count--;
                        if (sl[i].count == 0u) sl[i] = (vf_inv_slot_t){0,0,0};
                        cont_on_mutated(cid);
                        break;
                    }
                }
            } else if (!p_now) {
                g_rs.state[id] = 0u;
            }
        }
    }
}

static void step_fluid_physics(int jump_up, int is_fly) {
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

void vf_stone_mine_hold(int lmb_down, float dt) {
    static int     mining_active = 0;
    static int32_t m_x = 0, m_y = 0, m_z = 0;
    static float   m_prog = 0.0f;
    static float   m_cd   = 0.0f;

    if (m_cd > 0.0f) m_cd -= dt;
    if (!lmb_down || !g_hit_valid) {
        if (mining_active) {
            uint64_t key = pack_blk_key(m_x, m_y, m_z);
            for (uint32_t i = 0; i < SP_DMG_CAP; ++i) {
                if (g_dmg_hp[i].used && g_dmg_hp[i].key == key) { g_dmg_hp[i].used = 0; break; }
            }
            mining_active = 0;
            m_prog = 0.0f;
        }
        g_mine_prog_ui = 0.0f;
        return;
    }
    if (m_cd > 0.0f) return;

    uint16_t blk = VF_CELL_ID(get_block_world(g_hit_x, g_hit_y, g_hit_z));
    if (blk == VF_ST_AIR || blk >= g_block_def_count) { g_mine_prog_ui = 0.0f; return; }
    const vf_block_def_t *def = &g_block_defs[blk];
    int is_fly = (g_phys.tiles[0].flags[0] & VF_BODY_FLAG_FLY) != 0;
    if (g_creative_mode || is_fly) {
        /* Creative (~) or Fly (V): instant break on click + 0.18s hold repeat */
        mining_active = 0;
        m_prog = 0.0f;
        g_mine_prog_ui = 0.0f;
        m_cd = 0.18f;
        vf_stone_break();
        return;
    }
    if (def->hardness_ticks == 0xFFFFu) { g_mine_prog_ui = 0.0f; return; }

    if (!mining_active || g_hit_x != m_x || g_hit_y != m_y || g_hit_z != m_z) {
        if (mining_active) {
            uint64_t old_k = pack_blk_key(m_x, m_y, m_z);
            for (uint32_t i = 0; i < SP_DMG_CAP; ++i) {
                if (g_dmg_hp[i].used && g_dmg_hp[i].key == old_k) { g_dmg_hp[i].used = 0; break; }
            }
        }
        mining_active = 1;
        m_x = g_hit_x; m_y = g_hit_y; m_z = g_hit_z;
        m_prog = 0.0f;
    }

    /* 9/20 TOOL_HARVEST — branchless 1-byte block harvest check & alloy DPS */
    uint8_t hmask = g_block_harvest[blk];
    uint8_t req_ore = (uint8_t)(hmask & (VF_HARV_REQ_IRON | VF_HARV_REQ_SILVER));
    vf_inv_slot_t *held = &g_inv[g_selected];
    uint8_t h_bit = (held->count > 0u) ? tool_harv_bit_from_item(held->item_id) : 0u;
    uint8_t t_ore_mask = 0u;
    float t_iron_pwr = VF_WOOD_BASE_POWER;
    float t_silv_pwr = VF_WOOD_BASE_POWER;
    float t_speed    = VF_WOOD_BASE_SPEED;
    if (held->count > 0u && is_alloy_tool_item(held->item_id) && held->flags > 0u && g_tool_pool.used[held->flags]) {
        uint8_t tid = held->flags;
        t_ore_mask = g_tool_pool.ore_mask[tid];
        t_iron_pwr = g_tool_pool.iron_power[tid];
        t_silv_pwr = g_tool_pool.silver_power[tid];
        t_speed    = g_tool_pool.speed_mult[tid];
    } else if (held->count > 0u && held->item_id == g_tool_shears_id && (hmask & VF_HARV_SHEARS)) {
        t_speed = 6.0f;
    }
    uint32_t can_harv   = ((t_ore_mask & req_ore) == req_ore);
    uint32_t cls_match  = ((hmask & h_bit) != 0u);
    uint32_t need_silv  = ((req_ore & VF_HARV_REQ_SILVER) != 0u);
    uint32_t need_iron  = ((req_ore & VF_HARV_REQ_IRON) != 0u);
    float eff_pwr = need_silv
                  ? (need_iron ? (t_iron_pwr < t_silv_pwr ? t_iron_pwr : t_silv_pwr) : t_silv_pwr)
                  : t_iron_pwr;
    float dps = (cls_match ? (eff_pwr * t_speed) : (0.5f * t_speed));
    if (!can_harv) dps *= 0.20f;
    if (dps < 0.10f) dps = 0.10f;
    float base_sec = (def->hardness_ticks > 0u) ? ((float)def->hardness_ticks * (1.0f / 64.0f)) : 0.05f;
    float break_sec = base_sec / dps;
    if (break_sec < 0.04f) break_sec = 0.04f;
    if (break_sec > 8.0f)  break_sec = 8.0f;
    m_prog += dt / break_sec;
    g_mine_prog_ui = (m_prog < 1.0f) ? m_prog : 1.0f;

    uint64_t key = pack_blk_key(m_x, m_y, m_z);
    int slot = -1;
    for (uint32_t i = 0; i < SP_DMG_CAP; ++i) {
        if (g_dmg_hp[i].used && g_dmg_hp[i].key == key) { slot = (int)i; break; }
        if (!g_dmg_hp[i].used && slot < 0) slot = (int)i;
    }

    if (m_prog >= 1.0f) {
        if (slot >= 0) g_dmg_hp[slot].used = 0;
        mining_active = 0;
        m_prog = 0.0f;
        g_mine_prog_ui = 0.0f;
        m_cd = 0.14f;
        vf_stone_break();
    } else if (slot >= 0) {
        g_dmg_hp[slot].key        = key;
        g_dmg_hp[slot].wx         = m_x;
        g_dmg_hp[slot].wy         = m_y;
        g_dmg_hp[slot].wz         = m_z;
        g_dmg_hp[slot].max_hp     = 1.0f;
        g_dmg_hp[slot].hp         = 1.0f - m_prog;
        g_dmg_hp[slot].cool_timer = 0.5f;
        g_dmg_hp[slot].used       = 1;
    }
}

void vf_stone_pick_block(void) {
    if (!g_hit_valid) return;
    uint16_t blk = VF_CELL_ID(get_block_world(g_hit_x, g_hit_y, g_hit_z));
    if (blk == VF_ST_AIR || blk >= g_block_def_count) return;
    const vf_block_def_t *def = &g_block_defs[blk];
    uint16_t base = (def->base_block_id != 0u && def->base_block_id < g_block_def_count) ? def->base_block_id : blk;
    for (int i = 0; i < 9; ++i) {
        if (g_inv[i].count > 0 && g_inv[i].item_id == base) {
            g_selected = i;
            g_dirty_disk = 1;
            return;
        }
    }
    free_slot_aux(g_inv[g_selected].item_id, g_inv[g_selected].flags);
    g_inv[g_selected].item_id = base;
    g_inv[g_selected].count   = is_shulker_block(base) ? 1u : 64u;
    g_inv[g_selected].flags   = 0u;
    if (is_shulker_block(base)) {
        uint16_t cid = vf_cont_hash_find(&g_cont, pack_blk_key(g_hit_x, g_hit_y, g_hit_z));
        if (cid < VF_CONT_MAX && g_cont.hdrs[cid].non_empty_mask != 0u) {
            uint8_t bag = vf_shulker_bag_alloc(&g_cont);
            vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
            if (bag && sl) {
                memcpy(g_cont.shulker_bags[bag].slots, sl, 27u * sizeof(vf_inv_slot_t));
                g_inv[g_selected].flags = bag;
            }
        }
    }
    g_dirty_disk = 1;
}

void vf_stone_break(void) {
    if (!g_hit_valid) return;
    uint16_t raw_cell = get_block_world(g_hit_x, g_hit_y, g_hit_z);
    uint16_t blk = VF_CELL_ID(raw_cell);
    if (blk != 0u && blk == g_flora_tallgrass_id) {
        int32_t py_other = (VF_CELL_META(raw_cell) & 1u) ? (g_hit_y - 1) : (g_hit_y + 1);
        if (VF_CELL_ID(get_block_world(g_hit_x, py_other, g_hit_z)) == g_flora_tallgrass_id) {
            set_block_world(g_hit_x, py_other, g_hit_z, VF_ST_AIR);
        }
    }
    uint8_t drop_shulker_bag = 0u;

    /* Clean up container pool entry before clearing voxel */
    uint16_t cid = vf_cont_hash_find(&g_cont, pack_blk_key(g_hit_x, g_hit_y, g_hit_z));
    if (cid < VF_CONT_MAX) {
        vf_container_t *c = &g_cont.hdrs[cid];
        uint16_t pid = c->partner_id;
        vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
        if (c->type == VF_CONT_SHULKER) {
            if (sl && c->non_empty_mask != 0u) {
                drop_shulker_bag = vf_shulker_bag_alloc(&g_cont);
                if (drop_shulker_bag != 0u) {
                    memcpy(g_cont.shulker_bags[drop_shulker_bag].slots, sl, 27u * sizeof(vf_inv_slot_t));
                }
            }
        } else if (sl) {
            /* Spill container contents as physics items */
            for (uint32_t i = 0u; i < c->slot_count; ++i) {
                if (sl[i].item_id == 0u || sl[i].count == 0u) continue;
                uint16_t dtex = g_block_defs[sl[i].item_id].tex_faces[0];
                uint32_t hh = ((uint32_t)g_hit_x * 73856093u ^ (uint32_t)i * 2654435761u ^ (uint32_t)g_world_tick);
                float sx = ((float)(hh & 255u) / 255.0f - 0.5f) * 3.0f;
                float sz = ((float)((hh >> 8) & 255u) / 255.0f - 0.5f) * 3.0f;
                uint32_t ib = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, dtex,
                                               (float)g_hit_x + 0.5f, (float)g_hit_y + 0.35f, (float)g_hit_z + 0.5f,
                                               sx, 3.2f, sz,
                                               0.18f, 0.36f, 4.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
                if (ib != UINT32_MAX) {
                    g_phys.tiles[ib >> 3u].item_id[ib & 7u]    = sl[i].item_id;
                    g_phys.tiles[ib >> 3u].item_count[ib & 7u] = is_shulker_block(sl[i].item_id) ? sl[i].flags : sl[i].count;
                    g_phys.tiles[ib >> 3u].rest_timer[ib & 7u] = 0.25f;
                }
            }
        }
        int32_t pwx = 0, pwy = 0, pwz = 0;
        if (pid != VF_CONT_NONE && pid < VF_CONT_MAX) {
            pwx = g_cont.wx[pid]; pwy = g_cont.wy[pid]; pwz = g_cont.wz[pid];
        }
        vf_cont_free(&g_cont, cid);
        if (pid != VF_CONT_NONE) {
            int32_t ps = find_slot(pwx >> 4, pwy >> 4, pwz >> 4);
            if (ps >= 0) g_secs[ps].dirty_mesh = 1;
        }
        cont_wake_nearby_hoppers(g_hit_x, g_hit_y, g_hit_z);
    }

    chest_cancel_anim_at(g_hit_x, g_hit_y, g_hit_z);
    set_block_world(g_hit_x, g_hit_y, g_hit_z, VF_ST_AIR);
    if (blk != VF_ST_AIR && blk < g_block_def_count) {
        vf_inv_slot_t *held = &g_inv[g_selected];
        uint8_t req_ore = (uint8_t)(g_block_harvest[blk] & (VF_HARV_REQ_IRON | VF_HARV_REQ_SILVER));
        uint8_t t_ore_mask = 0u;
        if (held->count > 0u && is_alloy_tool_item(held->item_id) && held->flags > 0u && g_tool_pool.used[held->flags]) {
            t_ore_mask = g_tool_pool.ore_mask[held->flags];
            if (!g_creative_mode) {
                uint8_t tid = held->flags;
                if (g_tool_pool.durability[tid] > 1u) {
                    g_tool_pool.durability[tid]--;
                } else {
                    tool_pool_free_id(tid);
                    held->item_id = VF_ST_AIR;
                    held->count   = 0u;
                    held->flags   = 0u;
                }
            }
        }
        int allow_drop = g_creative_mode || ((t_ore_mask & req_ore) == req_ore);
        if (allow_drop) {
            const vf_block_def_t *def = &g_block_defs[blk];
            uint16_t drop_id = def->drop_item_id;
            if (held->count > 0u && held->item_id == g_tool_shears_id && (g_block_harvest[blk] & VF_HARV_SHEARS)) {
                drop_id = (def->base_block_id != 0u && def->base_block_id < g_block_def_count) ? def->base_block_id : blk;
            }
            if (drop_id == 0u || drop_id >= g_block_def_count) {
                drop_id = (def->base_block_id != 0u && def->base_block_id < g_block_def_count) ? def->base_block_id : blk;
            }
            uint16_t tex = g_block_defs[drop_id].tex_faces[0];
            uint32_t h = ((uint32_t)g_hit_x * 73856093u ^ (uint32_t)g_hit_y * 19349663u ^ (uint32_t)g_hit_z * 83492791u) ^ ((uint32_t)g_world_tick * 2654435761u);
            float rx = ((float)((h & 255u)) / 255.0f - 0.5f) * 2.2f;
            float rz = ((float)(((h >> 8) & 255u)) / 255.0f - 0.5f) * 2.2f;
            uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex,
                                            (float)g_hit_x + 0.5f, (float)g_hit_y + 0.25f, (float)g_hit_z + 0.5f,
                                            rx, 3.4f, rz,
                                            0.20f, 0.40f, 5.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
            if (bid != UINT32_MAX) {
                g_phys.tiles[bid >> 3u].item_id[bid & 7u] = drop_id;
                g_phys.tiles[bid >> 3u].item_count[bid & 7u] = is_shulker_block(drop_id) ? drop_shulker_bag : 1u;
                g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.20f;
            }
        }
    }
}

void vf_stone_place(void) {
    if (!g_hit_valid) {
        if (g_selected >= 0 && g_selected < 9 && g_inv[g_selected].count > 0 &&
            g_bucket_milk_id > 0u && g_inv[g_selected].item_id == g_bucket_milk_id) {
            if (!g_creative_mode) { g_inv[g_selected].item_id = g_bucket_empty_id; g_inv[g_selected].count = 1u; }
        }
        return;
    }

    /* 0. RMB on any 4/20 CONTAINER opens its UI (unless Shift-sneaking to place against it) */
    if (!g_player_sneaking) {
        uint16_t hcell = get_block_world(g_hit_x, g_hit_y, g_hit_z);
        uint16_t hid   = VF_CELL_ID(hcell);
        uint8_t  hct   = get_block_cont_type(hid);
        if (hct != VF_CONT_INVALID) {
            g_cont.open_active = 1;
            g_cont.open_type   = hct;
            g_cont.open_wx     = g_hit_x;
            g_cont.open_wy     = g_hit_y;
            g_cont.open_wz     = g_hit_z;
            g_cont.open_cont_id = vf_cont_hash_find(&g_cont, pack_blk_key(g_hit_x, g_hit_y, g_hit_z));
            if (g_cont.open_cont_id == VF_CONT_NONE && get_block_cont_slot_count(hid) > 0u) {
                g_cont.open_cont_id = vf_cont_alloc(&g_cont, pack_blk_key(g_hit_x, g_hit_y, g_hit_z),
                                                    g_hit_x, g_hit_y, g_hit_z, hct,
                                                    get_block_cont_slot_count(hid), VF_CELL_META(hcell) & 7u);
            }
            if (hct == VF_CONT_CHEST || hct == VF_CONT_ENDER) {
                uint8_t cf = VF_CELL_META(hcell) & 3u;
                uint8_t cc = get_shape_conn4(g_hit_x, g_hit_y, g_hit_z, VF_SHAPE_CHEST);
                uint16_t ltex = (hct == VF_CONT_ENDER) ? 1146u : 1143u;
                uint16_t ktex = (hct == VF_CONT_ENDER) ? 1180u : 1179u;
                uint16_t pid = (hct == VF_CONT_CHEST && g_cont.open_cont_id < VF_CONT_MAX)
                             ? g_cont.hdrs[g_cont.open_cont_id].partner_id : VF_CONT_NONE;
                if (pid < VF_CONT_MAX) {
                    int32_t pwx = g_cont.wx[pid], pwy = g_cont.wy[pid], pwz = g_cont.wz[pid];
                    uint8_t pcc = get_shape_conn4(pwx, pwy, pwz, VF_SHAPE_CHEST);
                    int8_t dx = (int8_t)(pwx - g_hit_x);
                    int8_t dz = (int8_t)(pwz - g_hit_z);
                    /* One unified seamless double-chest lid on master + static hide on slave */
                    chest_promote_lid(g_hit_x, g_hit_y, g_hit_z, cf, cc, ltex, ktex, -1.48f, 1u, dx, dz);
                    chest_promote_lid(pwx, pwy, pwz, cf, pcc, ltex, ktex, -1.48f, 2u, (int8_t)-dx, (int8_t)-dz);
                } else {
                    chest_promote_lid(g_hit_x, g_hit_y, g_hit_z, cf, cc, ltex, ktex, -1.48f, 0u, 0, 0);
                }
            }
            memset(g_cont.temp_slots, 0, sizeof(g_cont.temp_slots));
            return;
        }
    }

    /* 1. RMB on an existing Trapdoor toggles open/closed without consuming held item */
    if (!g_player_sneaking && world_has_shape_bit(g_hit_x, g_hit_y, g_hit_z)) {
        uint16_t hcell = get_block_world(g_hit_x, g_hit_y, g_hit_z);
        uint16_t hid   = VF_CELL_ID(hcell);
        if (hid < g_block_def_count && g_block_defs[hid].category == VF_CAT_SHAPE &&
            g_block_defs[hid].orient_mode == VF_SHAPE_TRAPDOOR) {
            uint8_t nmeta = (uint8_t)(VF_CELL_META(hcell) ^ 4u);
            set_block_world(g_hit_x, g_hit_y, g_hit_z, VF_CELL_PACK(hid, nmeta));
            return;
        }
    }

    vf_inv_slot_t *act = &g_inv[g_selected];
    int has_held = (act->item_id != VF_ST_AIR && act->item_id < g_block_def_count && act->count > 0);

    /* 1r-shift. 8B Shift+RMB (works even with empty hand!): isolate bus face OR mirror MUX/REG/ALU */
    if (g_player_sneaking) {
        uint16_t rid = vf_rs_find(&g_rs, 0u, g_hit_x, g_hit_y, g_hit_z);
        if (rid != VF_RS_NONE) {
            uint8_t rk = g_rs.kind[rid];
            if (rk == VF_RS_KIND_BUS) {
                int face = 0;
                if (g_hit_nz < 0) face = 0;
                else if (g_hit_nz > 0) face = 1;
                else if (g_hit_nx > 0) face = 2;
                else if (g_hit_nx < 0) face = 3;
                else if (g_hit_ny > 0) face = 4;
                else if (g_hit_ny < 0) face = 5;
                g_rs.conn_mask[rid] ^= (uint8_t)(1u << face);
                g_rs.dirty_graph = 1u;
                return;
            } else if (rk == VF_RS_KIND_MUX || rk == VF_RS_KIND_REG || rk == VF_RS_KIND_ALU) {
                g_rs.mirror[rid] ^= 1u;
                g_rs.dirty_graph = 1u;
                return;
            }
        }
    }

    /* 1r-card. Holding punch_card on babbage_drum swaps physical card; never places as block */
    if (has_held && g_rs_rt_start > 0u && act->item_id == (uint16_t)(g_rs_rt_start + 25u)) {
        uint16_t rid = vf_rs_find(&g_rs, 0u, g_hit_x, g_hit_y, g_hit_z);
        if (rid != VF_RS_NONE && g_rs.kind[rid] == VF_RS_KIND_DRUM) {
            uint8_t d = g_rs.drum_id[rid];
            if (d < VF_BB_MAX_DRUMS && g_bb_drums.used[d]) {
                uint8_t old_cid = g_bb_drums.card_id[d];
                uint8_t new_cid = act->flags;
                if (new_cid == 0u) {
                    new_cid = vf_bb_card_alloc(&g_bb_cards, "CUSTOM");
                    if (new_cid > 0u) vf_bb_card_load_preset(&g_bb_cards, new_cid, 0);
                }
                g_bb_drums.card_id[d] = new_cid;
                vf_bb_drum_reset(&g_bb_drums, d);
                act->flags = old_cid;
                if (old_cid == 0u && !g_creative_mode) { act->count = 0u; act->item_id = VF_ST_AIR; }
            }
        }
        return;
    }

    /* 1r. 8A/8B REDSTONE RMB interactions (works with EMPTY HAND too!) */
    if (!g_player_sneaking) {
        uint16_t rid = vf_rs_find(&g_rs, 0u, g_hit_x, g_hit_y, g_hit_z);
        if (rid != VF_RS_NONE) {
            uint8_t rk = g_rs.kind[rid];
            if (rk == VF_RS_KIND_LEVER) {
                uint8_t nv = g_rs.net_val[rid] ? 0u : 15u;
                g_rs.net_val[rid] = nv;
                g_rs.state[rid]   = nv;
                vf_rs_wake_island(&g_rs, g_rs.island_id[rid]);
                return;
            } else if (rk == VF_RS_KIND_BUTTON) {
                uint16_t hbid = VF_CELL_ID(get_block_world(g_hit_x, g_hit_y, g_hit_z));
                const char *bnm = vf_stone_get_block_name(hbid);
                uint32_t dur = (bnm && strstr(bnm, "oak") != NULL) ? 30u : 20u;
                g_rs.net_val[rid] = 15u;
                g_rs.state[rid]   = 15u;
                vf_rs_wake_island(&g_rs, g_rs.island_id[rid]);
                vf_rs_schedule(&g_rs, rid, g_rs.island_id[rid], 0u, 1u, dur);
                return;
            } else if (rk == VF_RS_KIND_REPEATER) {
                g_rs.param[rid] = (uint8_t)((g_rs.param[rid] & 3u) + 1u);
                g_rs.dirty_graph = 1u;
                return;
            } else if (rk == VF_RS_KIND_COMPARATOR) {
                g_rs.param[rid] ^= 1u;
                g_rs.dirty_graph = 1u;
                return;
            } else if (rk == VF_RS_KIND_DOOR) {
                uint16_t hbid = VF_CELL_ID(get_block_world(g_hit_x, g_hit_y, g_hit_z));
                const char *dnm = vf_stone_get_block_name(hbid);
                if (dnm && strstr(dnm, "iron_door") == NULL) {
                    g_rs.param[rid] ^= 1u;
                    return;
                }
            } else if (rk == VF_RS_KIND_ALU) {
                g_rs.param[rid] = (uint8_t)((g_rs.param[rid] + 1u) & 7u);
                g_rs.dirty_graph = 1u;
                vf_rs_wake_island(&g_rs, g_rs.island_id[rid]);
                return;
            } else if (rk == VF_RS_KIND_DRUM) {
                uint8_t d = g_rs.drum_id[rid];
                if (d < VF_BB_MAX_DRUMS && g_bb_drums.used[d]) {
                    g_open_drum = (int)d;
                    return;
                }
            } else if (rk == VF_RS_KIND_NOTEBLOCK) {
                g_rs.param[rid] = (uint8_t)((g_rs.param[rid] + 1u) % 25u);
                return;
            }
        }
    }

    if (!has_held) return;

    uint16_t place_blk = act->item_id;
    const vf_block_def_t *pdef = &g_block_defs[place_blk];

    /* 1a. 9/20 TOOL_HARVEST RMB utility actions (never place tools as blocks!) */
    if (is_tool_item(place_blk)) {
        uint16_t hcell = get_block_world(g_hit_x, g_hit_y, g_hit_z);
        uint16_t hid   = VF_CELL_ID(hcell);
        const char *hnm = (hid < g_block_def_count) ? vf_stone_get_block_name(hid) : "";
        int spent = 0;
        if (place_blk == g_tool_hoe_id) {
            if (hid == VF_ST_DIRT || (hnm && (strstr(hnm, "grass_block") != NULL || strstr(hnm, "dirt") != NULL))) {
                uint16_t farm = find_blk_by_name("farmland");
                if (farm > 0u) { set_block_world(g_hit_x, g_hit_y, g_hit_z, farm); spent = 1; }
            }
        } else if (place_blk == g_tool_shovel_id) {
            if (hid == VF_ST_DIRT || (hnm && strstr(hnm, "grass_block") != NULL)) {
                uint16_t path = find_blk_by_name("dirt_path");
                if (path == 0u) path = find_blk_by_name("coarse_dirt");
                if (path > 0u) { set_block_world(g_hit_x, g_hit_y, g_hit_z, path); spent = 1; }
            }
        } else if (place_blk == g_tool_axe_id) {
            if (hid < g_block_def_count && g_block_defs[hid].prev_state_id != 0u) {
                set_block_world(g_hit_x, g_hit_y, g_hit_z, g_block_defs[hid].prev_state_id);
                spent = 1;
            }
        } else if (place_blk == g_tool_flint_id) {
            int32_t px = g_hit_x + g_hit_nx, py = g_hit_y + g_hit_ny, pz = g_hit_z + g_hit_nz;
            if (VF_CELL_ID(get_block_world(px, py, pz)) == VF_ST_AIR) {
                uint16_t fire_blk = find_blk_by_name("campfire");
                if (fire_blk == 0u) fire_blk = VF_ST_TORCH;
                set_block_world(px, py, pz, fire_blk);
                spent = 1;
            }
        } else if (place_blk == g_tool_brush_id) {
            if (g_block_harvest[hid] & VF_HARV_BRUSH) {
                uint32_t rh = ((uint32_t)g_hit_x * 73856093u ^ (uint32_t)g_hit_z * 83492791u ^ (uint32_t)g_world_tick);
                static const char *const FINDS[4] = { "coal_ore", "iron_ore", "lapis_ore", "gold_ore" };
                uint16_t fid = find_blk_by_name(FINDS[rh & 3u]);
                if (fid == 0u) fid = VF_ST_COBBLE;
                uint16_t ftex = g_block_defs[fid].tex_faces[0];
                uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, ftex,
                                                (float)g_hit_x + 0.5f, (float)g_hit_y + 1.05f, (float)g_hit_z + 0.5f,
                                                0.0f, 2.8f, 0.0f,
                                                0.18f, 0.36f, 4.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
                if (bid != UINT32_MAX) {
                    g_phys.tiles[bid >> 3u].item_id[bid & 7u] = fid;
                    g_phys.tiles[bid >> 3u].item_count[bid & 7u] = 1u;
                    g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.25f;
                }
                spent = 1;
            }
        } else if (place_blk == g_tool_shears_id) {
            if (g_block_harvest[hid] & VF_HARV_SHEARS) {
                vf_stone_break();
                spent = 1;
            }
        }
        if (spent && !g_creative_mode && is_alloy_tool_item(place_blk) && act->flags > 0u && g_tool_pool.used[act->flags]) {
            uint8_t tid = act->flags;
            if (g_tool_pool.durability[tid] > 1u) g_tool_pool.durability[tid]--;
            else { tool_pool_free_id(tid); act->item_id = VF_ST_AIR; act->count = 0u; act->flags = 0u; }
        }
        return;
    }

    /* 1b. 7/20 FLUID_BUCKET interactions (milk, empty bucket scoop, water/lava/snow/mob buckets) */
    if (is_bucket_item(place_blk)) {
        /* Milk bucket: drink anywhere (hook for 15/20 POTION status clear) */
        if (place_blk == g_bucket_milk_id) {
            if (!g_creative_mode) { act->item_id = g_bucket_empty_id; act->count = 1u; }
            return;
        }
        /* Empty bucket (stack up to 16): scoop ONLY sources (lvl==0) or powder_snow, never overwrite stack! */
        if (place_blk == g_bucket_empty_id) {
            uint8_t fl = get_fluid_world(g_hit_x, g_hit_y, g_hit_z);
            uint16_t filled_id = 0u;
            if (fl != 0u && VF_FLUID_LVL(fl) == 0u && VF_FLUID_FALL(fl) == 0u) {
                uint32_t fty = VF_FLUID_TYPE(fl);
                filled_id = (fty == VF_FLUID_LAVA) ? g_bucket_lava_id : g_bucket_water_id;
                set_fluid_world(g_hit_x, g_hit_y, g_hit_z, 0u, 0);
            } else if (g_powder_snow_id > 0u && VF_CELL_ID(get_block_world(g_hit_x, g_hit_y, g_hit_z)) == g_powder_snow_id) {
                filled_id = g_bucket_snow_id;
                set_block_world(g_hit_x, g_hit_y, g_hit_z, VF_ST_AIR);
            } else {
                return;
            }
            if (!g_creative_mode) {
                if (act->count <= 1u) {
                    act->item_id = filled_id;
                    act->count   = 1u;
                } else {
                    act->count--;
                    if (inv_try_add_item(filled_id, 1u) > 0u) {
                        /* Inventory full -> drop filled bucket in front of player */
                        uint32_t db = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, g_block_defs[filled_id].tex_faces[0],
                                                       g_phys.tiles[0].px[0], g_phys.tiles[0].py[0] + 1.1f, g_phys.tiles[0].pz[0],
                                                       0.0f, 2.2f, 0.0f,
                                                       0.18f, 0.36f, 4.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
                        if (db != UINT32_MAX) {
                            g_phys.tiles[db >> 3u].item_id[db & 7u]    = filled_id;
                            g_phys.tiles[db >> 3u].item_count[db & 7u] = 1u;
                            g_phys.tiles[db >> 3u].rest_timer[db & 7u] = 0.50f;
                        }
                    }
                }
            }
            return;
        }
        int32_t tx = g_hit_x + g_hit_nx, ty = g_hit_y + g_hit_ny, tz = g_hit_z + g_hit_nz;
        /* Water bucket & Mob buckets: allow waterlogging waterloggable hit block (incl. Shift+RMB on chest!) */
        if (place_blk == g_bucket_water_id || is_mob_bucket_item(place_blk)) {
            uint16_t hit_bid = VF_CELL_ID(get_block_world(g_hit_x, g_hit_y, g_hit_z));
            if (is_waterloggable_block(hit_bid)) {
                uint8_t cur_f = get_fluid_world(g_hit_x, g_hit_y, g_hit_z);
                if (VF_FLUID_TYPE(cur_f) != VF_FLUID_WATER || VF_FLUID_LVL(cur_f) != 0u) {
                    tx = g_hit_x; ty = g_hit_y; tz = g_hit_z;
                }
            }
            set_fluid_world(tx, ty, tz, VF_FLUID_PACK(VF_FLUID_WATER, 0u, 0u), 0);
            if (is_mob_bucket_item(place_blk)) {
                /* Visual swimming mob stub until 19/20 SPAWN_EGG connects full AI mob registry */
                uint32_t mb = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, g_block_defs[place_blk].tex_faces[0],
                                               (float)tx + 0.5f, (float)ty + 0.35f, (float)tz + 0.5f,
                                               0.6f, 0.8f, -0.4f,
                                               0.22f, 0.28f, 3.0f, 0.30f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
                if (mb != UINT32_MAX) {
                    g_phys.tiles[mb >> 3u].item_id[mb & 7u]    = 0u; /* non-pickupable swimming critter stub */
                    g_phys.tiles[mb >> 3u].item_count[mb & 7u] = 0u;
                }
            }
            if (!g_creative_mode) { act->item_id = g_bucket_empty_id; act->count = 1u; }
            return;
        }
        /* Lava bucket: STRICTLY no waterlogging (only pours into adjacent non-solid, non-shape cell) */
        if (place_blk == g_bucket_lava_id) {
            if (!is_world_solid_1bit(tx, ty, tz) && !world_has_shape_bit(tx, ty, tz)) {
                set_fluid_world(tx, ty, tz, VF_FLUID_PACK(VF_FLUID_LAVA, 0u, 0u), 0);
                if (!g_creative_mode) { act->item_id = g_bucket_empty_id; act->count = 1u; }
            }
            return;
        }
        /* Powder snow bucket: places powder_snow block */
        if (place_blk == g_bucket_snow_id && g_powder_snow_id > 0u) {
            if (VF_CELL_ID(get_block_world(tx, ty, tz)) == VF_ST_AIR) {
                set_block_world(tx, ty, tz, g_powder_snow_id);
                if (!g_creative_mode) { act->item_id = g_bucket_empty_id; act->count = 1u; }
            }
            return;
        }
        return;
    }

    /* 2. Slab-on-slab merge into full cube */
    if (pdef->category == VF_CAT_SHAPE && pdef->orient_mode == VF_SHAPE_SLAB && pdef->next_state_id != 0u) {
        uint16_t hcell = get_block_world(g_hit_x, g_hit_y, g_hit_z);
        if (VF_CELL_ID(hcell) == place_blk) {
            uint8_t htop = VF_CELL_META(hcell) & 1u;
            if ((g_hit_ny == 1 && !htop) || (g_hit_ny == -1 && htop)) {
                set_block_world(g_hit_x, g_hit_y, g_hit_z, pdef->next_state_id);
                if (!g_creative_mode) {
                    act->count--;
                    if (act->count == 0) act->item_id = VF_ST_AIR;
                }
                return;
            }
        }
    }

    int32_t px = g_hit_x + g_hit_nx, py = g_hit_y + g_hit_ny, pz = g_hit_z + g_hit_nz;
    float p_x = g_phys.tiles[0].px[0], p_y = g_phys.tiles[0].py[0], p_z = g_phys.tiles[0].pz[0];

    /* 3. Compute 4-bit shape metadata for 3/20 SHAPE blocks */
    uint8_t shape_meta = 0u;
    if (pdef->category == VF_CAT_SHAPE) {
        float yr = g_last_yaw * 0.0174532925f;
        float lx = -sinf(yr), lz = cosf(yr);
        uint8_t facing = (fabsf(lz) >= fabsf(lx)) ? ((lz >= 0.0f) ? 0u : 1u) : ((lx >= 0.0f) ? 2u : 3u);
        int top = (g_hit_ny == -1) || (g_hit_ny == 0 && g_hit_fy >= 0.5f);
        uint8_t sk = pdef->orient_mode;
        if (sk == VF_SHAPE_SLAB)          shape_meta = top ? 1u : 0u;
        else if (sk == VF_SHAPE_STAIRS)   shape_meta = (uint8_t)(facing | (top ? 4u : 0u));
        else if (sk == VF_SHAPE_TRAPDOOR) shape_meta = (uint8_t)(facing | (top ? 8u : 0u));

        /* Exact sub-box player AABB overlap test (allows placing carpets/slabs safely near feet) */
        vf_subbox_t boxes[5];
        uint32_t nb = vf_shape_get_boxes(sk, shape_meta, 0u, 0u, 1, boxes);
        for (uint32_t i = 0u; i < nb; ++i) {
            float bx0 = (float)px + (float)boxes[i].x0 * 0.0625f;
            float bx1 = (float)px + (float)boxes[i].x1 * 0.0625f;
            float by0 = (float)py + (float)boxes[i].y0 * 0.0625f;
            float by1 = (float)py + (float)boxes[i].y1 * 0.0625f;
            float bz0 = (float)pz + (float)boxes[i].z0 * 0.0625f;
            float bz1 = (float)pz + (float)boxes[i].z1 * 0.0625f;
            if (bx1 > p_x - 0.28f && bx0 < p_x + 0.28f &&
                by1 > p_y + 0.05f && by0 < p_y + 1.78f &&
                bz1 > p_z - 0.28f && bz0 < p_z + 0.28f) {
                return;
            }
        }
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, shape_meta));
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) act->item_id = VF_ST_AIR;
        }
        return;
    }

    /* 3b. 5/20 FLORA placement (non-solid flora skips player AABB block) */
    if (pdef->category == VF_CAT_FLORA && (pdef->flags & VF_BLK_F_CUSTOM_MODEL)) {
        uint8_t fmeta = 0u;
        if (place_blk == g_flora_vine_id) {
            if (g_hit_nz ==  1)      fmeta = 1u; /* attached to -Z wall */
            else if (g_hit_nz == -1) fmeta = 2u; /* attached to +Z wall */
            else if (g_hit_nx ==  1) fmeta = 4u; /* attached to -X wall */
            else if (g_hit_nx == -1) fmeta = 8u; /* attached to +X wall */
            else                     fmeta = 1u;
        }
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, fmeta));
        if (place_blk == g_flora_tallgrass_id && VF_CELL_ID(get_block_world(px, py + 1, pz)) == VF_ST_AIR) {
            set_block_world(px, py + 1, pz, VF_CELL_PACK(place_blk, 1u));
        }
        if (place_blk == g_flora_oak_sap_id || place_blk == g_flora_birch_sap_id || place_blk == g_flora_spruce_sap_id) {
            uint32_t sh = ((uint32_t)px * 73856093u) ^ ((uint32_t)py * 19349663u) ^ ((uint32_t)pz * 83492791u) ^ (uint32_t)g_world_tick;
            uint64_t delay = 1800ULL + (uint64_t)(sh % 2400u); /* 30..70s staggered organic growth */
            vf_sapling_heap_push(&g_sapling_heap, g_world_tick + delay, px, py, pz, place_blk);
        }
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) act->item_id = VF_ST_AIR;
        }
        return;
    }

    /* 3c. 6/20 LIGHT custom-model placement (torches wall/floor, lanterns hanging/floor, 1..4 candles, campfires) */
    if (pdef->category == VF_CAT_LIGHT && (pdef->flags & VF_BLK_F_CUSTOM_MODEL)) {
        uint8_t sk = pdef->orient_mode;
        if (sk == VF_SHAPE_CANDLE && place_blk == g_light_candle_id) {
            uint16_t hcell = get_block_world(g_hit_x, g_hit_y, g_hit_z);
            if (VF_CELL_ID(hcell) == g_light_candle_id) {
                uint8_t cur_m = VF_CELL_META(hcell) & 3u;
                if (cur_m < 3u) {
                    set_block_world(g_hit_x, g_hit_y, g_hit_z, VF_CELL_PACK(g_light_candle_id, (uint8_t)(cur_m + 1u)));
                    if (!g_creative_mode) {
                        act->count--;
                        if (act->count == 0) act->item_id = VF_ST_AIR;
                    }
                    return;
                }
            }
        }
        uint8_t lmeta = 0u;
        if (sk == VF_SHAPE_TORCH) {
            if (g_hit_ny == -1) return; /* Torches cannot hang from ceiling */
            if (g_hit_nz ==  1)      lmeta = 1u; /* mounted on -Z wall */
            else if (g_hit_nz == -1) lmeta = 2u; /* mounted on +Z wall */
            else if (g_hit_nx ==  1) lmeta = 3u; /* mounted on -X wall */
            else if (g_hit_nx == -1) lmeta = 4u; /* mounted on +X wall */
            else                     lmeta = 0u; /* floor */
        } else if (sk == VF_SHAPE_LANTERN) {
            lmeta = (g_hit_ny == -1) ? 1u : 0u; /* hanging from ceiling or standing on floor */
        }
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, lmeta));
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) act->item_id = VF_ST_AIR;
        }
        return;
    }

    /* 3d. 8A/8B REDSTONE directional placement (facing away from player; non-cube skips player AABB) */
    if (pdef->category == VF_CAT_REDSTONE) {
        float yr = g_last_yaw * 0.0174532925f;
        float lx = -sinf(yr), lz = cosf(yr);
        /* Facing LUT: 0:N(-Z), 1:S(+Z), 2:E(+X), 3:W(-X), 4:U(+Y), 5:D(-Y) */
        uint8_t rfacing = (fabsf(lz) >= fabsf(lx)) ? ((lz < 0.0f) ? 0u : 1u) : ((lx >= 0.0f) ? 2u : 3u);
        uint8_t rk = rs_kind_for_block(place_blk);
        if (rk == VF_RS_KIND_PISTON || rk == VF_RS_KIND_STICKY_PISTON || rk == VF_RS_KIND_OBSERVER) {
            if (g_last_pitch > 55.0f)       rfacing = 5u;
            else if (g_last_pitch < -55.0f) rfacing = 4u;
        } else if (rk == VF_RS_KIND_TORCH) {
            if (g_hit_ny == -1) return;
            if (g_hit_nz ==  1)      rfacing = 1u;
            else if (g_hit_nz == -1) rfacing = 2u;
            else if (g_hit_nx ==  1) rfacing = 3u;
            else if (g_hit_nx == -1) rfacing = 4u;
            else                     rfacing = 0u;
        }
        int is_cube = (pdef->flags & VF_BLK_F_SOLID) != 0u;
        if (is_cube) {
            if (px >= (int32_t)floorf(p_x - 0.28f) && px <= (int32_t)floorf(p_x + 0.28f) &&
                py >= (int32_t)floorf(p_y)         && py <= (int32_t)floorf(p_y + 1.78f) &&
                pz >= (int32_t)floorf(p_z - 0.28f) && pz <= (int32_t)floorf(p_z + 0.28f)) {
                return;
            }
        }
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, rfacing));
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) act->item_id = VF_ST_AIR;
        }
        return;
    }

    /* Full-cube player AABB overlap check */
    if (px >= (int32_t)floorf(p_x - 0.28f) && px <= (int32_t)floorf(p_x + 0.28f) &&
        py >= (int32_t)floorf(p_y)         && py <= (int32_t)floorf(p_y + 1.78f) &&
        pz >= (int32_t)floorf(p_z - 0.28f) && pz <= (int32_t)floorf(p_z + 0.28f)) {
        return;
    }
    if (pdef->orient_mode == VF_ORIENT_AXIS) {
        uint16_t base = pdef->base_block_id ? pdef->base_block_id : place_blk;
        uint16_t off = (g_hit_nx != 0) ? 1u : ((g_hit_nz != 0) ? 2u : 0u);
        if ((uint32_t)base + off < g_block_def_count) place_blk = (uint16_t)(base + off);
        pdef = &g_block_defs[place_blk];
    }
    if (pdef->flags & VF_BLK_F_FLUID) {
        uint32_t fty = (place_blk == g_lava_blk_id) ? VF_FLUID_LAVA : VF_FLUID_WATER;
        set_fluid_world(px, py, pz, VF_FLUID_PACK(fty, 0u, 0u), 0);
        return;
    }
    if (place_blk != 0u && place_blk == g_flora_farmland_id) {
        uint8_t moist = is_farmland_hydrated(px, py, pz) ? 1u : 0u;
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, moist));
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) act->item_id = VF_ST_AIR;
        }
        return;
    }
    /* 4/20 CONTAINER placement (facing + slab allocation + double chest pairing + shulker unpack) */
    if (pdef->category == VF_CAT_CONTAINER) {
        uint8_t ctype = get_block_cont_type(place_blk);
        uint8_t scnt  = get_block_cont_slot_count(place_blk);
        float yr = g_last_yaw * 0.0174532925f;
        float lx = -sinf(yr), lz = cosf(yr);
        /* Facing towards player (opposite of look vector) */
        uint8_t facing = (fabsf(lz) >= fabsf(lx)) ? ((lz >= 0.0f) ? 1u : 0u) : ((lx >= 0.0f) ? 3u : 2u);
        if (ctype == VF_CONT_BARREL || ctype == VF_CONT_DISPENSER || ctype == VF_CONT_SHULKER) {
            if (g_last_pitch > 55.0f)       facing = 4u; /* +Y */
            else if (g_last_pitch < -55.0f) facing = 5u; /* -Y */
        } else if (ctype == VF_CONT_HOPPER) {
            /* Hopper points into clicked face: 0:down, 1:+Z, 2:-Z, 3:+X, 4:-X */
            if (g_hit_ny != 0)      facing = 0u;
            else if (g_hit_nz == -1) facing = 1u;
            else if (g_hit_nz ==  1) facing = 2u;
            else if (g_hit_nx == -1) facing = 3u;
            else if (g_hit_nx ==  1) facing = 4u;
            else                     facing = 0u;
        }
        uint16_t cid = VF_CONT_NONE;
        if (scnt > 0u) {
            cid = vf_cont_alloc(&g_cont, pack_blk_key(px, py, pz), px, py, pz, ctype, scnt, facing);
            if (cid < VF_CONT_MAX) {
                /* Unpack Shulker Bag contents into placed Shulker Box */
                if (ctype == VF_CONT_SHULKER && act->flags != 0u && g_cont.shulker_bags[act->flags].used) {
                    vf_inv_slot_t *sl = vf_cont_slots_ptr(&g_cont, cid);
                    if (sl) {
                        memcpy(sl, g_cont.shulker_bags[act->flags].slots, 27u * sizeof(vf_inv_slot_t));
                        vf_cont_rebuild_masks(&g_cont, cid);
                    }
                    if (!g_creative_mode) {
                        vf_shulker_bag_free(&g_cont, act->flags);
                        act->flags = 0u;
                    }
                }
                /* Double Chest pairing (only if neighbor is same-facing unpaired chest) */
                if (ctype == VF_CONT_CHEST && !g_player_sneaking) {
                    int32_t sx1 = (facing < 2u) ? 1 : 0, sz1 = (facing < 2u) ? 0 : 1;
                    int32_t offs[2][2] = { {sx1, sz1}, {-sx1, -sz1} };
                    for (int k = 0; k < 2; ++k) {
                        int32_t nx = px + offs[k][0], nz = pz + offs[k][1];
                        uint16_t nid = vf_cont_hash_find(&g_cont, pack_blk_key(nx, py, nz));
                        if (nid < VF_CONT_MAX && g_cont.hdrs[nid].type == VF_CONT_CHEST &&
                            g_cont.hdrs[nid].partner_id == VF_CONT_NONE &&
                            (g_cont.hdrs[nid].flags & 3u) == (facing & 3u)) {
                            g_cont.hdrs[cid].partner_id = nid;
                            g_cont.hdrs[nid].partner_id = cid;
                            int32_t ns = find_slot(nx >> 4, py >> 4, nz >> 4);
                            if (ns >= 0) g_secs[ns].dirty_mesh = 1;
                            break;
                        }
                    }
                }
                if (ctype == VF_CONT_HOPPER) vf_cont_wake(&g_cont, cid);
                cont_wake_nearby_hoppers(px, py, pz);
            }
        }
        set_block_world(px, py, pz, VF_CELL_PACK(place_blk, facing));
        if (!g_creative_mode) {
            act->count--;
            if (act->count == 0) { act->item_id = VF_ST_AIR; act->flags = 0u; }
        }
        return;
    }
    if ((pdef->flags & VF_BLK_F_GRAVITY) && !is_world_solid_1bit(px, py - 1, pz)) {
        uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, pdef->tex_faces[0],
                         (float)px + 0.5f, (float)py, (float)pz + 0.5f,
                         0.0f, -0.2f, 0.0f,
                         0.48f, 0.96f, 20.0f, 0.05f, 0.9f, 50.0f, -1.0f,
                         VF_PHYS_FLAG_GRAVITY | VF_PHYS_FLAG_BAKE_ON_REST);
        if (bid != UINT32_MAX) g_phys.tiles[bid >> 3u].item_id[bid & 7u] = place_blk;
    } else {
        set_block_world(px, py, pz, place_blk);
    }
    if (!g_creative_mode) {
        act->count--;
        if (act->count == 0) act->item_id = VF_ST_AIR;
    }
}

void vf_stone_throw_item(float yaw_deg, float pitch_deg) {
    if (!g_inited) return;
    vf_inv_slot_t *act = &g_inv[g_selected];
    if (act->item_id == VF_ST_AIR || act->item_id >= g_block_def_count || act->count == 0) return;
    float cam[3];
    get_cam_eye(cam);
    float yr = yaw_deg * 0.0174532925f, pr = pitch_deg * 0.0174532925f;
    float cp = cosf(pr);
    float dx = -sinf(yr) * cp, dy = -sinf(pr), dz = cosf(yr) * cp;
    uint16_t tex = vf_stone_get_tool_tex(act->item_id, act->flags);
    uint32_t bid = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex,
                                    cam[0] + dx * 0.7f, cam[1] - 0.2f + dy * 0.7f, cam[2] + dz * 0.7f,
                                    dx * 16.0f, dy * 16.0f + 2.5f, dz * 16.0f,
                                    0.22f, 0.44f, 5.0f, 0.45f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
    if (bid != UINT32_MAX) {
        g_phys.tiles[bid >> 3u].item_id[bid & 7u] = act->item_id;
        g_phys.tiles[bid >> 3u].item_count[bid & 7u] = (is_shulker_block(act->item_id) || is_alloy_tool_item(act->item_id)) ? act->flags : 1u;
        g_phys.tiles[bid >> 3u].rest_timer[bid & 7u] = 0.40f; /* Q-throw pickup cooldown */
    }
    act->count--;
    if (act->count == 0) { act->item_id = VF_ST_AIR; act->flags = 0u; }
}

void vf_stone_select(int slot_1_to_9) {
    if (slot_1_to_9 >= 1 && slot_1_to_9 <= 9) { g_selected = slot_1_to_9 - 1; g_dirty_disk = 1; }
}

int vf_stone_get_selected(void) { return g_selected; }

static uint8_t get_item_stack_shift(uint16_t item_id) {
    if (item_id == VF_ST_AIR || item_id >= g_block_def_count) return 6u;
    uint8_t sh = (uint8_t)g_block_defs[item_id].max_stack_shift;
    return (sh <= 6u) ? sh : 6u;
}

static void step_gravity_queue(void) {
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

static void step_fluids(uint32_t target_type) {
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

void vf_stone_step(float frame_dt, float fwd, float strafe, int jump_up, int down, int fast,
                   int toggle_fly, float yaw_deg, float pitch_deg, int render_dist_chunks)
{
    if (!g_inited) return;
    if (frame_dt > 0.05f) frame_dt = 0.05f;



    if (toggle_fly) {
        g_phys.tiles[0].flags[0] ^= VF_BODY_FLAG_FLY;
        g_phys.tiles[0].vy[0] = 0.0f;
    }

    const float TICK_DT = 1.0f / 64.0f; /* Exact IEEE-754 2^-6 = 0.015625f */
    g_accum += frame_dt;

    float yr = yaw_deg * 0.0174532925f;
    float fx = -sinf(yr), fz = cosf(yr);
    float rx = -cosf(yr), rz = -sinf(yr);
    float mx = fx * fwd + rx * strafe;
    float mz = fz * fwd + rz * strafe;
    float mlen = sqrtf(mx * mx + mz * mz);
    if (mlen > 1.0f) { mx /= mlen; mz /= mlen; }

    while (g_accum >= TICK_DT) {
        g_world_tick++;
        float sim_dt = TICK_DT * g_time_scale;
        g_time_u += sim_dt / 3600.0f;
        g_time_u -= floorf(g_time_u);
        g_moon_sec += (double)sim_dt;
        if (g_moon_sec >= 3780.0) g_moon_sec -= 3780.0 * floor(g_moon_sec / 3780.0);

        if (g_space_tap_ticks > 0u) g_space_tap_ticks--;
        if (jump_up && !g_prev_jump_tick) {
            if (g_space_tap_ticks > 0u) {
                g_phys.tiles[0].flags[0] ^= VF_BODY_FLAG_FLY;
                g_phys.tiles[0].vy[0] = 0.0f;
                g_space_tap_ticks = 0u;
            } else {
                g_space_tap_ticks = 21u; /* 7 MC ticks * 3 = 21 ticks at 60 TPS (0.35s) */
            }
        }
        g_prev_jump_tick = jump_up;
        uint32_t fl = g_phys.tiles[0].flags[0];
        int is_fly = (fl & VF_BODY_FLAG_FLY) != 0;
        int sneaking = (!is_fly && down);
        g_player_sneaking = sneaking;
        int was_grounded = ((fl & VF_PHYS_FLAG_ONGROUND) != 0);
        float pre_px = g_phys.tiles[0].px[0], pre_py = g_phys.tiles[0].py[0], pre_pz = g_phys.tiles[0].pz[0];
        float spd = is_fly ? (fast ? 52.0f : 20.0f) : (sneaking ? 2.6f : (fast ? 12.0f : 7.0f));

        g_phys.tiles[0].vx[0] = mx * spd;
        g_phys.tiles[0].vz[0] = mz * spd;
        if (is_fly) {
            g_phys.tiles[0].vy[0] = ((float)jump_up - (float)down) * spd;
        } else if (jump_up && was_grounded) {
            g_phys.tiles[0].vy[0] = 8.4f;
            g_phys.tiles[0].flags[0] &= ~VF_PHYS_FLAG_ONGROUND;
        }

        vf_phys_integrate_auto(&g_phys, TICK_DT);
        vf_phys_collide_world_ex(&g_phys, TICK_DT, is_world_solid_1bit,
                                 get_world_friction, on_world_impact, on_body_bake);
        step_fluid_physics(jump_up, is_fly);
        rs_step_world();

        /* Shift-sneak edge clamp checked against real sub-boxes (not occ_mask!) */
        if (sneaking && was_grounded && !jump_up) {
            float cur_px = g_phys.tiles[0].px[0], cur_py = g_phys.tiles[0].py[0], cur_pz = g_phys.tiles[0].pz[0];
            float phw = g_phys.tiles[0].half_w[0];
            if (!world_box_collides_shape(cur_px, pre_py - 0.35f, pre_pz, phw, 0.36f, NULL, NULL)) {
                g_phys.tiles[0].px[0] = pre_px;
                g_phys.tiles[0].vx[0] = 0.0f;
            }
            if (!world_box_collides_shape(g_phys.tiles[0].px[0], pre_py - 0.35f, cur_pz, phw, 0.36f, NULL, NULL)) {
                g_phys.tiles[0].pz[0] = pre_pz;
                g_phys.tiles[0].vz[0] = 0.0f;
            }
            if (cur_py < pre_py - 0.01f &&
                world_box_collides_shape(g_phys.tiles[0].px[0], pre_py - 0.08f, g_phys.tiles[0].pz[0], phw, 0.10f, NULL, NULL)) {
                g_phys.tiles[0].py[0] = pre_py;
                g_phys.tiles[0].vy[0] = 0.0f;
                g_phys.tiles[0].flags[0] |= VF_PHYS_FLAG_ONGROUND;
            }
        }

        /* Smooth camera step-up offset decay (instant physics lift, silky camera) */
        if (g_phys.player_step_delta != 0.0f) {
            g_cam_step_offset -= g_phys.player_step_delta;
            g_phys.player_step_delta = 0.0f;
        }
        g_cam_step_offset *= 0.72f;
        if (fabsf(g_cam_step_offset) < 0.002f) g_cam_step_offset = 0.0f;
        step_gravity_queue();
        step_containers();
        step_chest_anims(TICK_DT);
        if ((g_world_tick & 15u) == 0u) step_fluids(VF_FLUID_WATER);
        if ((g_world_tick & 63u) == 0u) step_fluids(VF_FLUID_LAVA);
        step_flora_simulation();
        if ((g_world_tick % 3u) == 0u) {
            vf_fp_step(&g_footprints,
                       g_phys.tiles[0].px[0], g_phys.tiles[0].py[0], g_phys.tiles[0].pz[0],
                       g_phys.tiles[0].vx[0], g_phys.tiles[0].vz[0]);
            vf_gl_upload_footprints(g_footprints.rgba16f);
        }
        vf_phys_collide_bodies_ex(&g_phys, is_world_solid_1bit, get_item_stack_shift);
        /* Item pickup magnet + shrink (Minecraft-style, deletes even if inv full) */
        float plx = g_phys.tiles[0].px[0];
        float ply = g_phys.tiles[0].py[0] + 0.90f;
        float plz = g_phys.tiles[0].pz[0];
        for (uint32_t id = 1u; id < g_phys.body_count; ++id) {
            vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
            uint32_t ln = id & 7u;
            if (!(t->flags[ln] & VF_PHYS_FLAG_ACTIVE) || t->kind[ln] != VF_BODY_ITEM) continue;
            /* Push-model Hopper suction: item checks block at (ix, iy, iz) & (ix, iy-1, iz) */
            if (!(t->flags[ln] & VF_BODY_FLAG_PICKUP)) {
                int32_t ix = (int32_t)floorf(t->px[ln]);
                int32_t iy = (int32_t)floorf(t->py[ln]);
                int32_t iz = (int32_t)floorf(t->pz[ln]);
                uint16_t iid = t->item_id[ln];
                if (iid > 0u && iid < g_block_def_count) {
                    int is_sh = is_shulker_block(iid) || is_alloy_tool_item(iid);
                    uint8_t cnt = is_sh ? 1u : (t->item_count[ln] ? t->item_count[ln] : 1u);
                    uint8_t flg = is_sh ? t->item_count[ln] : 0u;
                    uint8_t left = cnt;
                    if (cont_try_hopper_pickup_item(ix, iy, iz, iid, cnt, flg, &left) ||
                        cont_try_hopper_pickup_item(ix, iy - 1, iz, iid, cnt, flg, &left)) {
                        if (left == 0u) {
                            t->flags[ln] &= ~VF_PHYS_FLAG_ACTIVE;
                            continue;
                        } else if (!is_sh) {
                            t->item_count[ln] = left;
                        }
                    }
                }
            }
            if (t->rest_timer[ln] > 0.0f) {
                t->rest_timer[ln] -= TICK_DT;
                continue;
            }
            float dx = plx - t->px[ln], dy = ply - t->py[ln], dz = plz - t->pz[ln];
            float d2 = dx * dx + dy * dy + dz * dz;
            if (!(t->flags[ln] & VF_BODY_FLAG_PICKUP)) {
                if (d2 < 2.2f * 2.2f) {
                    t->flags[ln] |= VF_BODY_FLAG_PICKUP | VF_BODY_FLAG_FLY;
                }
            }
            if (t->flags[ln] & VF_BODY_FLAG_PICKUP) {
                float k = 18.0f * TICK_DT;
                if (k > 1.0f) k = 1.0f;
                t->px[ln] += dx * k;
                t->py[ln] += dy * k;
                t->pz[ln] += dz * k;
                t->half_w[ln] *= 0.86f;
                t->half_h[ln] *= 0.86f;
                if (d2 < 0.45f * 0.45f) {
                    uint16_t item_id = t->item_id[ln];
                    if (item_id == VF_ST_AIR || item_id >= g_block_def_count) {
                        item_id = VF_ST_STONE;
                        if (t->tex_layer[ln] == g_tex[VF_ST_DIRT])        item_id = VF_ST_DIRT;
                        else if (t->tex_layer[ln] == g_tex[VF_ST_COBBLE]) item_id = VF_ST_COBBLE;
                        else if (t->tex_layer[ln] == g_tex[VF_ST_SAND])   item_id = VF_ST_SAND;
                        else if (t->tex_layer[ln] == g_tex[VF_ST_TORCH])  item_id = VF_ST_TORCH;
                    }
                    if (is_shulker_block(item_id) || is_alloy_tool_item(item_id)) {
                        for (int k = 0; k < 36; ++k) {
                            if (g_inv[k].count == 0u) {
                                g_inv[k].item_id = item_id;
                                g_inv[k].count   = 1u;
                                g_inv[k].flags   = t->item_count[ln]; /* restore shulker bag_id */
                                break;
                            }
                        }
                    } else {
                        uint8_t pcnt = t->item_count[ln] ? t->item_count[ln] : 1u;
                        inv_add_item(item_id, pcnt);
                    }
                    g_dirty_disk = 1;
                    t->flags[ln] &= ~VF_PHYS_FLAG_ACTIVE;
                }
            }
        }
        for (uint32_t i = 0; i < SP_DMG_CAP; ++i) {
            if (g_dmg_hp[i].used) {
                g_dmg_hp[i].cool_timer -= TICK_DT;
                if (g_dmg_hp[i].cool_timer <= 0.0f) g_dmg_hp[i].used = 0;
            }
        }
        g_accum -= TICK_DT;
    }

    g_last_yaw = yaw_deg;
    g_last_pitch = pitch_deg;
    update_raycast(yaw_deg, pitch_deg);

    int32_t pcx = (int32_t)floorf(g_phys.tiles[0].px[0] / 16.0f);
    int32_t pcz = (int32_t)floorf(g_phys.tiles[0].pz[0] / 16.0f);
    if (render_dist_chunks < 4) render_dist_chunks = 4;
    if (render_dist_chunks > 32) render_dist_chunks = 32;

    for (int32_t dz = -render_dist_chunks; dz <= render_dist_chunks; ++dz) {
        for (int32_t dx = -render_dist_chunks; dx <= render_dist_chunks; ++dx) {
            if (dx * dx + dz * dz <= render_dist_chunks * render_dist_chunks) {
                int32_t s = get_or_alloc_slot(pcx + dx, -1, pcz + dz);
                if (s >= 0 && !g_secs[s].meshed) g_secs[s].dirty_mesh = 1;
            }
        }
    }

    (void)solve_section_light_cross;
    uint32_t job_cnt = 0;
    for (uint32_t s = 0; s < g_sec_cnt && job_cnt < VF_MAX_MESH_JOBS_PER_FRAME; ++s) {
        if (g_secs[s].dirty_mesh) {
            g_mesh_jobs[job_cnt].slot_idx   = (int32_t)s;
            g_mesh_jobs[job_cnt].face_count = 0;
            g_mesh_jobs[job_cnt].faces      = NULL;
            job_cnt++;
        }
    }
    if (job_cnt > 0 && g_mesh_arena_ready) {
        vf_arena_reset(&g_mesh_arena);
        if (job_cnt == 1u || !g_dag) {
            mesh_job_kernel(0u, 0u, job_cnt, NULL);
        } else {
            vf_dag_reset_tasks(g_dag);
            vf_dag_task_desc_t tdesc;
            memset(&tdesc, 0, sizeof(tdesc));
            tdesc.name       = "greedy_mesh_sections";
            tdesc.kernel     = mesh_job_kernel;
            tdesc.user_data  = NULL;
            tdesc.item_count = job_cnt;
            tdesc.grain_size = 4u;
            vf_mask256_set(&tdesc.write_mask, 0u);
            if (vf_dag_add_task(g_dag, &tdesc) >= 0 && vf_dag_compile(g_dag) == 0) {
                vf_dag_execute(g_dag);
            } else {
                mesh_job_kernel(0u, 0u, job_cnt, NULL);
            }
        }
        vf_vk_wait_idle();
        upload_meshed_jobs_gl(job_cnt);
    }
}

static void mat4_mul(float out[16], const float a[16], const float b[16]) {
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 4; ++r) {
            out[c * 4 + r] = a[0 * 4 + r] * b[c * 4 + 0]
                           + a[1 * 4 + r] * b[c * 4 + 1]
                           + a[2 * 4 + r] * b[c * 4 + 2]
                           + a[3 * 4 + r] * b[c * 4 + 3];
        }
    }
}

static void mat4_perspective(float out[16], float fovy_rad, float aspect, float zn, float zf) {
    float f = 1.0f / tanf(fovy_rad * 0.5f);
    memset(out, 0, 64);
    out[0]  = f / aspect;
    out[5]  = f;
    out[10] = (zf + zn) / (zn - zf);
    out[11] = -1.0f;
    out[14] = (2.0f * zf * zn) / (zn - zf);
}

static void mat4_look_dir(float out[16], float ex, float ey, float ez, float dx, float dy, float dz) {
    float fx = dx, fy = dy, fz = dz;
    float fl = sqrtf(fx * fx + fy * fy + fz * fz);
    fx /= fl; fy /= fl; fz /= fl;
    float rx = -fz, ry = 0.0f, rz = fx;
    float rl = sqrtf(rx * rx + rz * rz);
    if (rl > 1e-6f) { rx /= rl; rz /= rl; } else { rx = 1.0f; rz = 0.0f; }
    float ux = ry * fz - rz * fy, uy = rz * fx - rx * fz, uz = rx * fy - ry * fx;

    out[0] = rx;  out[4] = ry;  out[8]  = rz;  out[12] = -(rx * ex + ry * ey + rz * ez);
    out[1] = ux;  out[5] = uy;  out[9]  = uz;  out[13] = -(ux * ex + uy * ey + uz * ez);
    out[2] = -fx; out[6] = -fy; out[10] = -fz; out[14] = (fx * ex + fy * ey + fz * ez);
    out[3] = 0.0f;out[7] = 0.0f;out[11] = 0.0f;out[15] = 1.0f;
}

/* Extract 6 normalized frustum planes from column-major ViewProj matrix */
static void extract_frustum(vf_frustum_planes_t *f, const float m[16]) {
    /* Left, Right, Bottom, Top, Near, Far */
    float raw[6][4] = {
        { m[3] + m[0], m[7] + m[4], m[11] + m[8],  m[15] + m[12] },
        { m[3] - m[0], m[7] - m[4], m[11] - m[8],  m[15] - m[12] },
        { m[3] + m[1], m[7] + m[5], m[11] + m[9],  m[15] + m[13] },
        { m[3] - m[1], m[7] - m[5], m[11] - m[9],  m[15] - m[13] },
        { m[3] + m[2], m[7] + m[6], m[11] + m[10], m[15] + m[14] },
        { m[3] - m[2], m[7] - m[6], m[11] - m[10], m[15] - m[14] }
    };
    for (int i = 0; i < 6; ++i) {
        float len = sqrtf(raw[i][0]*raw[i][0] + raw[i][1]*raw[i][1] + raw[i][2]*raw[i][2]);
        float inv = (len > 1e-6f) ? (1.0f / len) : 1.0f;
        for (int k = 0; k < 4; ++k) f->p[i][k] = raw[i][k] * inv;
    }
}

static uint32_t build_dynamic_instances(vf_dyn_instance_t *out, uint32_t max_cnt, float alpha) {
    uint32_t cnt = 0;
    for (uint32_t id = 1u; id < g_phys.body_count && cnt < max_cnt; ++id) {
        const vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
        uint32_t ln = id & 7u;
        if (!(t->flags[ln] & VF_PHYS_FLAG_ACTIVE)) continue;

        vf_dyn_instance_t *d = &out[cnt++];
        d->pos[0]    = t->prev_px[ln] + (t->px[ln] - t->prev_px[ln]) * alpha;
        d->pos[1]    = t->prev_py[ln] + (t->py[ln] - t->prev_py[ln]) * alpha;
        d->pos[2]    = t->prev_pz[ln] + (t->pz[ln] - t->prev_pz[ln]) * alpha;
        d->deform    = (t->kind[ln] == VF_BODY_ITEM) ? 0.0f : t->deform[ln];
        d->size[0]   = t->half_w[ln] * 2.0f;
        d->size[1]   = t->half_h[ln];
        d->size[2]   = t->half_w[ln] * 2.0f;
        d->rot_y     = t->rot_angle[ln];
        d->bend[0]   = t->bend_x[ln];
        d->bend[1]   = t->bend_z[ln];
        d->tex_layer = (uint32_t)t->tex_layer[ln];
        d->segs      = (t->kind[ln] == VF_BODY_ITEM) ? 1u : 4u;
    }
    for (uint32_t i = 0; i < SP_DMG_CAP && cnt < max_cnt; ++i) {
        if (!g_dmg_hp[i].used) continue;
        float ratio = 1.0f - (g_dmg_hp[i].hp / g_dmg_hp[i].max_hp);
        int stage = (int)(ratio * 10.0f);
        if (stage < 0) stage = 0;
        if (stage > 9) stage = 9;
        int32_t tex = g_destroy_tex[stage];
        if (tex < 0) continue;

        vf_dyn_instance_t *d = &out[cnt++];
        d->pos[0]    = (float)g_dmg_hp[i].wx + 0.5f;
        d->pos[1]    = (float)g_dmg_hp[i].wy - 0.002f;
        d->pos[2]    = (float)g_dmg_hp[i].wz + 0.5f;
        d->deform    = 0.0f;
        d->size[0]   = 1.004f;
        d->size[1]   = 1.004f;
        d->size[2]   = 1.004f;
        d->rot_y     = 0.0f;
        d->bend[0]   = 0.0f;
        d->bend[1]   = 0.0f;
        d->tex_layer = (uint32_t)tex;
        d->segs      = 1u;
    }
    /* Placed torches from sections with non-NULL support_mask (thin 0.14 x 0.65 x 0.14 sticks) */
    for (uint32_t s = 0; s < g_sec_cnt && cnt < max_cnt; ++s) {
        if (!g_secs[s].support_mask) continue;
        int32_t bx0 = g_secs[s].sx * 16, by0 = g_secs[s].sy * 16, bz0 = g_secs[s].sz * 16;
        for (int w = 0; w < 64 && cnt < max_cnt; ++w) {
            uint64_t mask = g_secs[s].support_mask[w];
            while (mask && cnt < max_cnt) {
                int bit = __builtin_ctzll(mask);
                mask &= mask - 1ULL;
                int y = w >> 2, z = ((w & 3) << 2) | (bit >> 4), x = bit & 15;
                vf_dyn_instance_t *d = &out[cnt++];
                d->pos[0] = (float)(bx0 + x) + 0.5f;
                d->pos[1] = (float)(by0 + y);
                d->pos[2] = (float)(bz0 + z) + 0.5f;
                d->deform = 0.0f;
                d->size[0] = 0.14f; d->size[1] = 0.65f; d->size[2] = 0.14f;
                d->rot_y = 0.0f; d->bend[0] = 0.0f; d->bend[1] = 0.0f;
                d->tex_layer = g_tex[VF_ST_TORCH];
                d->segs = 1u;
            }
        }
    }
    /* Promoted articulated chest lids + child metallic latches (segs == 0x80000000u hinged-bone mode) */
    for (uint32_t i = 0u; i < VF_CHEST_ANIM_MAX && cnt + 1u < max_cnt; ++i) {
        const vf_chest_anim_t *a = &g_chest_anims[i];
        if (!a->active || a->render_mode == 2u) continue;
        float pitch = a->prev_angle + (a->angle - a->prev_angle) * alpha;
        float yaw = 0.0f;
        float cx = (float)a->wx + 0.5f + ((a->render_mode == 1u) ? (float)a->partner_dx * 0.5f : 0.0f);
        float cz = (float)a->wz + 0.5f + ((a->render_mode == 1u) ? (float)a->partner_dz * 0.5f : 0.0f);
        float px = cx, py = (float)a->wy + 0.625f, pz = cz;
        float lid_w = (a->render_mode == 1u) ? 1.875f : 0.875f;

        if (a->facing == 0u)      { yaw = 0.0f;         pz = (float)a->wz + 0.0625f; }
        else if (a->facing == 1u) { yaw = 3.14159265f;  pz = (float)a->wz + 0.9375f; }
        else if (a->facing == 2u) { yaw = -1.57079633f; px = (float)a->wx + 0.0625f; }
        else                      { yaw = 1.57079633f;  px = (float)a->wx + 0.9375f; }

        /* Parent bone: unified lid (14/16 single or 30/16 double, h=4/16, depth=14/16) */
        vf_dyn_instance_t *lid = &out[cnt++];
        lid->pos[0]    = px; lid->pos[1] = py; lid->pos[2] = pz;
        lid->deform    = 0.0f;
        lid->size[0]   = lid_w; lid->size[1] = 0.25f; lid->size[2] = 0.875f;
        lid->rot_y     = yaw;
        lid->bend[0]   = pitch;
        lid->bend[1]   = 0.0f;
        lid->tex_layer = (uint32_t)a->lid_tex;
        lid->segs      = 0x80000000u;

        /* Child bone: single centered 3D metallic latch (2x4x1) at front edge z=+14/16 */
        vf_dyn_instance_t *lt = &out[cnt++];
        lt->pos[0]    = px; lt->pos[1] = py; lt->pos[2] = pz;
        lt->deform    = 0.875f;
        lt->size[0]   = 0.125f; lt->size[1] = 0.25f; lt->size[2] = 0.0625f;
        lt->rot_y     = yaw;
        lt->bend[0]   = pitch;
        lt->bend[1]   = -0.1875f;
        lt->tex_layer = (uint32_t)a->latch_tex;
        lt->segs      = 0x80000000u;
    }
    /* 8A/20 REDSTONE — zero dirty_mesh GPU instanced rendering driven by g_rs.visual_power[] */
    for (uint16_t ui = 0u; ui < g_rs.used_node_count && cnt < max_cnt; ++ui) {
        uint16_t id = g_rs.used_nodes[ui];
        if (!g_rs.used[id]) continue;
        uint8_t k = g_rs.kind[id];
        if (k == VF_RS_KIND_BLOCK || k == VF_RS_KIND_TORCH || k == VF_RS_KIND_OBSERVER ||
            k == VF_RS_KIND_TNT || k == VF_RS_KIND_DAYLIGHT || k == VF_RS_KIND_TARGET ||
            k == VF_RS_KIND_NOTEBLOCK || k == VF_RS_KIND_CONTAINER_IO || k == VF_RS_KIND_LAMP ||
            k == VF_RS_KIND_DRUM) {
            continue;
        }
        uint8_t pwr = g_rs.visual_power[id];
        int32_t rwx = g_rs.wx[id], rwy = g_rs.wy[id], rwz = g_rs.wz[id];
        uint16_t wbid = VF_CELL_ID(get_block_world(rwx, rwy, rwz));
        uint16_t btex = is_rs_block(wbid) ? VF_RS_RT_SPECS[wbid - g_rs_rt_start].tex_off : 1305u;
        float cx = (float)rwx + 0.5f;
        float cy = (float)rwy;
        float cz = (float)rwz + 0.5f;
        if (k == VF_RS_KIND_WIRE) {
            int conn_z = (vf_rs_find(&g_rs, 0u, rwx, rwy, rwz - 1) != VF_RS_NONE ||
                          vf_rs_find(&g_rs, 0u, rwx, rwy, rwz + 1) != VF_RS_NONE);
            int conn_x = (vf_rs_find(&g_rs, 0u, rwx - 1, rwy, rwz) != VF_RS_NONE ||
                          vf_rs_find(&g_rs, 0u, rwx + 1, rwy, rwz) != VF_RS_NONE);
            if (!conn_x && !conn_z) {
                vf_dyn_instance_t *d = &out[cnt++];
                memset(d, 0, sizeof(*d));
                d->segs = 1u;
                d->pos[0] = cx; d->pos[1] = cy + 0.008f; d->pos[2] = cz;
                d->size[0] = 0.96f; d->size[1] = 0.012f; d->size[2] = 0.96f;
                d->tex_layer = pwr > 0u ? 1322u : 1321u;
            } else {
                if (conn_z) {
                    vf_dyn_instance_t *d = &out[cnt++];
                    memset(d, 0, sizeof(*d));
                    d->segs = 1u;
                    d->pos[0] = cx; d->pos[1] = cy + 0.008f; d->pos[2] = cz;
                    d->size[0] = 0.98f; d->size[1] = 0.012f; d->size[2] = 0.98f;
                    d->tex_layer = pwr > 0u ? 1324u : 1323u;
                }
                if (conn_x && cnt < max_cnt) {
                    vf_dyn_instance_t *d = &out[cnt++];
                    memset(d, 0, sizeof(*d));
                    d->segs = 1u;
                    d->pos[0] = cx; d->pos[1] = cy + 0.011f; d->pos[2] = cz;
                    d->size[0] = 0.98f; d->size[1] = 0.012f; d->size[2] = 0.98f;
                    d->rot_y = 1.5707963f;
                    d->tex_layer = pwr > 0u ? 1324u : 1323u;
                }
            }
            continue;
        }
        vf_dyn_instance_t *d = &out[cnt++];
        memset(d, 0, sizeof(*d));
        d->segs = 1u;
        if (k == VF_RS_KIND_REPEATER) {
            d->pos[0] = cx; d->pos[1] = cy + 0.07f; d->pos[2] = cz;
            d->size[0] = 0.98f; d->size[1] = 0.14f; d->size[2] = 0.98f;
            d->tex_layer = pwr > 0u ? 1301u : 1330u;
        } else if (k == VF_RS_KIND_COMPARATOR) {
            d->pos[0] = cx; d->pos[1] = cy + 0.07f; d->pos[2] = cz;
            d->size[0] = 0.98f; d->size[1] = 0.14f; d->size[2] = 0.98f;
            d->tex_layer = pwr > 0u ? 1303u : 1331u;
        } else if (k == VF_RS_KIND_LEVER) {
            d->pos[0] = cx; d->pos[1] = cy + 0.24f; d->pos[2] = cz;
            d->size[0] = 0.20f; d->size[1] = 0.48f; d->size[2] = 0.20f;
            d->rot_y   = pwr > 0u ? 0.65f : -0.65f;
            d->tex_layer = 1304u;
        } else if (k == VF_RS_KIND_BUTTON) {
            d->pos[0] = cx; d->pos[1] = cy + (pwr > 0u ? 0.03f : 0.06f); d->pos[2] = cz;
            d->size[0] = 0.38f; d->size[1] = pwr > 0u ? 0.06f : 0.12f; d->size[2] = 0.26f;
            d->tex_layer = btex;
        } else if (k == VF_RS_KIND_PLATE) {
            d->pos[0] = cx; d->pos[1] = cy + (pwr > 0u ? 0.015f : 0.035f); d->pos[2] = cz;
            d->size[0] = 0.88f; d->size[1] = pwr > 0u ? 0.03f : 0.07f; d->size[2] = 0.88f;
            d->tex_layer = btex;
        } else if (k == VF_RS_KIND_DOOR) {
            if (!is_rs_block(wbid)) { cnt--; continue; }
            int open = (pwr > 0u) ^ (g_rs.param[id] & 1u);
            int is_oak = (btex == 1325u);
            d->pos[0] = cx + (open ? 0.41f : 0.0f); d->pos[1] = cy + 0.50f; d->pos[2] = cz;
            d->size[0] = open ? 0.18f : 0.98f; d->size[1] = 1.00f; d->size[2] = open ? 0.98f : 0.18f;
            d->tex_layer = is_oak ? 1328u : 1326u;
            if (cnt < max_cnt) {
                vf_dyn_instance_t *d2 = &out[cnt++];
                *d2 = *d;
                d2->pos[1] = cy + 1.50f;
                d2->tex_layer = is_oak ? 1329u : 1327u;
            }
        } else if (k == VF_RS_KIND_BUS) {
            uint16_t btl = pwr > 0u ? VF_RS8B_TEX_BUS_ON : VF_RS8B_TEX_BUS_OFF;
            /* Grounded armored conduit core (y=0.01..0.31, flush on floor — never floats!) */
            d->pos[0] = cx; d->pos[1] = cy + 0.16f; d->pos[2] = cz;
            d->size[0] = 0.30f; d->size[1] = 0.30f; d->size[2] = 0.30f;
            d->tex_layer = btl;
            uint8_t cm = g_rs.conn_mask[id];
            for (int dir = 0; dir < 6 && cnt < max_cnt; ++dir) {
                if ((cm & (1u << dir)) == 0u) continue;
                uint16_t nb = vf_rs_find(&g_rs, 0u, rwx + VF_RS_DX[dir], rwy + VF_RS_DY[dir], rwz + VF_RS_DZ[dir]);
                if (nb == VF_RS_NONE) continue;
                if (g_rs.kind[nb] == VF_RS_KIND_BUS && ((g_rs.conn_mask[nb] & (1u << VF_RS_OPP[dir])) == 0u)) continue;
                vf_dyn_instance_t *arm = &out[cnt++];
                memset(arm, 0, sizeof(*arm));
                arm->segs = 1u;
                if (dir == 4) { /* UP riser: seamless 0.16..1.00 */
                    arm->pos[0] = cx; arm->pos[1] = cy + 0.58f; arm->pos[2] = cz;
                    arm->size[0] = 0.22f; arm->size[1] = 0.84f; arm->size[2] = 0.22f;
                } else if (dir == 5) { /* DOWN riser: seamless 0.00..0.16 */
                    arm->pos[0] = cx; arm->pos[1] = cy + 0.08f; arm->pos[2] = cz;
                    arm->size[0] = 0.22f; arm->size[1] = 0.16f; arm->size[2] = 0.22f;
                } else {
                    arm->pos[0] = cx + (float)VF_RS_DX[dir] * 0.32f;
                    arm->pos[1] = cy + 0.16f;
                    arm->pos[2] = cz + (float)VF_RS_DZ[dir] * 0.32f;
                    arm->size[0] = VF_RS_DX[dir] ? 0.38f : 0.22f;
                    arm->size[1] = 0.22f;
                    arm->size[2] = VF_RS_DZ[dir] ? 0.38f : 0.22f;
                }
                arm->tex_layer = btl;
            }
        } else if (k == VF_RS_KIND_MUX || k == VF_RS_KIND_REG || k == VF_RS_KIND_ALU) {
            static const float F_YAW[4] = { 0.0f, 3.1415926f, -1.5707963f, 1.5707963f };
            d->pos[0] = cx; d->pos[1] = cy + 0.08f; d->pos[2] = cz;
            d->size[0] = 0.96f; d->size[1] = 0.16f; d->size[2] = 0.96f;
            d->rot_y   = F_YAW[g_rs.facing[id] & 3u];
            if (k == VF_RS_KIND_MUX)      d->tex_layer = VF_RS8B_TEX_MUX;
            else if (k == VF_RS_KIND_REG) d->tex_layer = VF_RS8B_TEX_REG;
            else                          d->tex_layer = (uint16_t)(VF_RS8B_TEX_ALU_BASE + (g_rs.param[id] & 7u));
        } else if (k == VF_RS_KIND_TRIPWIRE) {
            d->pos[0] = cx; d->pos[1] = cy + 0.22f; d->pos[2] = cz;
            d->size[0] = 0.24f; d->size[1] = 0.24f; d->size[2] = 0.24f;
            d->tex_layer = 1318u;
        } else if (k == VF_RS_KIND_PISTON || k == VF_RS_KIND_STICKY_PISTON) {
            if (pwr == 0u) { cnt--; continue; }
            int f = (g_rs.facing[id] < 6u) ? (int)g_rs.facing[id] : 0;
            d->pos[0] = cx + (float)VF_RS_DX[f] * 0.72f;
            d->pos[1] = cy + 0.5f + (float)VF_RS_DY[f] * 0.72f;
            d->pos[2] = cz + (float)VF_RS_DZ[f] * 0.72f;
            d->size[0] = 0.92f; d->size[1] = 0.24f; d->size[2] = 0.92f;
            d->tex_layer = (k == VF_RS_KIND_STICKY_PISTON) ? 1311u : 1310u;
        }
    }
    return cnt;
}


static float smoothstepf(float e0, float e1, float x) {
    float t = (x - e0) / (e1 - e0);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

static void lerpf3(float out[3], const float a[3], const float b[3], float t) {
    out[0] = a[0] + (b[0] - a[0]) * t;
    out[1] = a[1] + (b[1] - a[1]) * t;
    out[2] = a[2] + (b[2] - a[2]) * t;
}

static void norm3(float v[3]) {
    float l = sqrtf(v[0]*v[0] + v[1]*v[1] + v[2]*v[2]);
    if (l > 1e-6f) { v[0] /= l; v[1] /= l; v[2] /= l; }
}

static void compute_celestials(float sun_dir[3], float moon_dir[3],
                               float sky_col[3], float sun_col[3], float moon_col[3],
                               float ambient[3], float *out_sun_alpha, float *out_moon_alpha)
{
    const float PI = 3.14159265358979323846f;
    /* C^inf Mobius circle map: u=0 sunrise, u=1/3 noon(20m), u=2/3 sunset(40m), u=1 sunrise(60m) */
    float phase = PI * (g_time_u - (1.0f / 3.0f));
    float theta = 0.5f * PI + 2.0f * atan2f(sinf(phase), 1.73205081f * cosf(phase));
    sun_dir[0] = cosf(theta);
    sun_dir[1] = sinf(theta);
    sun_dir[2] = 0.18f;
    norm3(sun_dir);

    /* Decoupled Moon orbit: 3780s period, ~24 deg inclination */
    float phi = (float)(2.0 * (double)PI * (g_moon_sec / 3780.0));
    moon_dir[0] = cosf(phi) * 0.92f - 0.18f * sinf(phi);
    moon_dir[1] = sinf(phi) * 0.91f;
    moon_dir[2] = 0.41f * sinf(phi) + 0.35f * cosf(phi);
    norm3(moon_dir);

    float sy = sun_dir[1];
    const float NIGHT_SKY[3]  = { 0.008f, 0.012f, 0.028f };
    const float BLUE_SKY[3]   = { 0.045f, 0.105f, 0.250f };
    const float GOLD_SKY[3]   = { 0.550f, 0.330f, 0.210f };
    const float DAY_SKY[3]    = { 0.380f, 0.620f, 0.940f };

    /* Balanced Linear HDR: natural day, genuinely dark night, torches outshine sun up close */
    const float BLUE_SUN[3]   = { 0.160f, 0.280f, 0.550f };
    const float GOLD_SUN[3]   = { 2.150f, 0.950f, 0.350f };
    const float DAY_SUN[3]    = { 1.450f, 1.380f, 1.240f };

    const float NIGHT_AMB[3]  = { 0.005f, 0.008f, 0.018f };
    const float BLUE_AMB[3]   = { 0.030f, 0.055f, 0.120f };
    const float GOLD_AMB[3]   = { 0.140f, 0.100f, 0.080f };
    const float DAY_AMB[3]    = { 0.120f, 0.170f, 0.250f };

    if (sy < -0.18f) {
        memcpy(sky_col, NIGHT_SKY, 12);
        memset(sun_col, 0, 12);
        memcpy(ambient, NIGHT_AMB, 12);
    } else if (sy < 0.02f) {
        float t = smoothstepf(-0.18f, 0.02f, sy);
        lerpf3(sky_col, NIGHT_SKY, BLUE_SKY, t);
        lerpf3(sun_col, (const float[3]){0,0,0}, BLUE_SUN, t);
        lerpf3(ambient, NIGHT_AMB, BLUE_AMB, t);
    } else if (sy < 0.16f) {
        float t = smoothstepf(0.02f, 0.16f, sy);
        lerpf3(sky_col, BLUE_SKY, GOLD_SKY, t);
        lerpf3(sun_col, BLUE_SUN, GOLD_SUN, t);
        lerpf3(ambient, BLUE_AMB, GOLD_AMB, t);
    } else if (sy < 0.32f) {
        float t = smoothstepf(0.16f, 0.32f, sy);
        lerpf3(sky_col, GOLD_SKY, DAY_SKY, t);
        lerpf3(sun_col, GOLD_SUN, DAY_SUN, t);
        lerpf3(ambient, GOLD_AMB, DAY_AMB, t);
    } else {
        memcpy(sky_col, DAY_SKY, 12);
        memcpy(sun_col, DAY_SUN, 12);
        memcpy(ambient, DAY_AMB, 12);
    }

    *out_sun_alpha = smoothstepf(-0.12f, 0.05f, sy);

    float my = moon_dir[1];
    float moon_vis = smoothstepf(-0.08f, 0.10f, my);
    float night_boost = 1.0f - 0.55f * smoothstepf(0.0f, 0.35f, sy);
    float m_strength = moon_vis * night_boost;
    moon_col[0] = 0.045f * m_strength;
    moon_col[1] = 0.065f * m_strength;
    moon_col[2] = 0.115f * m_strength;
    *out_moon_alpha = moon_vis * (1.0f - 0.65f * smoothstepf(0.05f, 0.40f, sy));

    memcpy(g_sky_clear, sky_col, 12);
}

static int32_t g_occ_last_sx = 0x7FFFFFFF, g_occ_last_sy = 0x7FFFFFFF, g_occ_last_sz = 0x7FFFFFFF;

static void sync_occ_hierarchy_gpu(vf_gl_state_t *gl, const float cam[3]) {
    int32_t csx = ((int32_t)floorf(cam[0]) >> 4) - 8;
    int32_t csy = ((int32_t)floorf(cam[1]) >> 4) - 4;
    int32_t csz = ((int32_t)floorf(cam[2]) >> 4) - 8;
    if (!g_occ_dirty && csx == g_occ_last_sx && csy == g_occ_last_sy && csz == g_occ_last_sz) return;

    static uint32_t occ_words[262144];
    static uint32_t macro_words[64];
    memset(occ_words, 0, sizeof(occ_words));
    memset(macro_words, 0, sizeof(macro_words));

    for (int32_t sy = 0; sy < 8; ++sy) {
        int32_t wsy = csy + sy;
        for (int32_t sz = 0; sz < 16; ++sz) {
            int32_t wsz = csz + sz;
            for (int32_t sx = 0; sx < 16; ++sx) {
                int32_t wsx = csx + sx;
                int32_t slot = find_slot(wsx, wsy, wsz);
                int has_solid = 0;
                if (slot >= 0) {
                    const stone_sec_t *sec = &g_secs[slot];
                    for (int i = 0; i < 64; ++i) {
                        if (sec->occ_mask[i] != 0ULL) { has_solid = 1; break; }
                    }
                    if (has_solid) {
                        for (uint32_t y = 0; y < 16u; ++y) {
                            uint32_t wy = (uint32_t)sy * 16u + y;
                            for (uint32_t z = 0; z < 16u; ++z) {
                                uint32_t wz = (uint32_t)sz * 16u + z;
                                uint64_t row64 = sec->occ_mask[(y << 2u) | (z >> 2u)];
                                uint32_t row16 = (uint32_t)((row64 >> ((z & 3u) << 4u)) & 0xFFFFu);
                                if (row16) {
                                    uint32_t wx0 = (uint32_t)sx * 16u;
                                    uint32_t word_idx = ((wy * 256u + wz) * 256u + wx0) >> 5u;
                                    uint32_t shift = (wx0 & 16u);
                                    occ_words[word_idx] |= (row16 << shift);
                                }
                            }
                        }
                    }
                } else if (wsy < 0) {
                    has_solid = 1;
                    for (uint32_t y = 0; y < 16u; ++y) {
                        uint32_t wy = (uint32_t)sy * 16u + y;
                        for (uint32_t z = 0; z < 16u; ++z) {
                            uint32_t wz = (uint32_t)sz * 16u + z;
                            uint32_t wx0 = (uint32_t)sx * 16u;
                            uint32_t word_idx = ((wy * 256u + wz) * 256u + wx0) >> 5u;
                            occ_words[word_idx] |= (0xFFFFu << (wx0 & 16u));
                        }
                    }
                }
                if (has_solid) {
                    uint32_t mbit = (uint32_t)((sy * 16 + sz) * 16 + sx);
                    macro_words[mbit >> 5u] |= (1u << (mbit & 31u));
                }
            }
        }
    }
    int32_t origin[3] = { csx * 16, csy * 16, csz * 16 };
    vf_gl_upload_occ_hierarchy(gl, origin, occ_words, 262144u, macro_words, 64u);
    g_occ_last_sx = csx; g_occ_last_sy = csy; g_occ_last_sz = csz;
    g_occ_dirty = 0;
}

void vf_stone_draw(int fb_w, int fb_h, float yaw_deg, float pitch_deg, int render_dist_chunks) {
    vf_gl_state_t *gl = vf_world_get_gl_state();
    if (!gl || !gl->initialized || g_sec_cnt == 0 || fb_w <= 0 || fb_h <= 0) return;

    float alpha = g_accum * 64.0f;
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;

    float cam[3];
    get_cam_eye_interp(cam, alpha);
    float yr = yaw_deg * 0.0174532925f, pr = pitch_deg * 0.0174532925f;
    float cp = cosf(pr);
    float dx = -sinf(yr) * cp, dy = -sinf(pr), dz = cosf(yr) * cp;

    float proj[16], view[16], vp[16];
    mat4_perspective(proj, 1.3089969f, (float)fb_w / (float)fb_h, 0.1f, 1024.0f);
    mat4_look_dir(view, 0.0f, 0.0f, 0.0f, dx, dy, dz);
    mat4_mul(vp, proj, view);

    static int s_world_diag = 0;
    vf_frustum_planes_t frustum;
    extract_frustum(&frustum, vp);

    float dist_blk = (float)render_dist_chunks * 16.0f;
    float max_d2 = (dist_blk + 32.0f) * (dist_blk + 32.0f);
    uint32_t cmd_cnt = 0;

    for (uint32_t s = 0; s < g_sec_cnt; ++s) {
        if (!g_secs[s].meshed || g_secs[s].face_count == 0) continue;
        float rel_x = (float)(g_secs[s].sx * 16) - cam[0];
        float rel_y = (float)(g_secs[s].sy * 16) - cam[1];
        float rel_z = (float)(g_secs[s].sz * 16) - cam[2];
        float cx = rel_x + 8.0f, cy = rel_y + 8.0f, cz = rel_z + 8.0f;
        if (cx * cx + cy * cy + cz * cz > max_d2) continue;
        if (!vf_frustum_test_section(&frustum, rel_x, rel_y, rel_z)) continue;

        g_cmds[cmd_cnt++] = (vf_draw_indirect_cmd_t){
            .count         = g_secs[s].face_count * 6u,
            .instanceCount = 1u,
            .first         = g_secs[s].face_offset * 6u,
            .baseInstance  = s
        };
    }

    if (!s_world_diag) {
        s_world_diag = 1;
        printf("[VoxelFlow][World] first draw: fb=%dx%d g_sec_cnt=%u cmd_cnt=%u cam=(%.1f,%.1f,%.1f)\n",
                fb_w, fb_h, g_sec_cnt, cmd_cnt, cam[0], cam[1], cam[2]);
        fflush(stdout);
    }
    float sun_dir[3], moon_dir[3], sky_col[3], sun_col[3], moon_col[3], ambient[3];
    float sun_alpha = 0.0f, moon_alpha = 0.0f;
    compute_celestials(sun_dir, moon_dir, sky_col, sun_col, moon_col, ambient, &sun_alpha, &moon_alpha);
    vf_gl_begin_scene(gl, fb_w, fb_h, sky_col);

    float sun_tint[3] = {
        (sun_col[0] > 0.01f) ? (sun_col[0] > 1.0f ? 1.0f : sun_col[0]) : 1.0f,
        (sun_col[1] > 0.01f) ? (sun_col[1] > 1.0f ? 1.0f : sun_col[1]) : 0.7f,
        (sun_col[2] > 0.01f) ? (sun_col[2] > 1.0f ? 1.0f : sun_col[2]) : 0.4f
    };
    float moon_tint[3] = { 0.85f, 0.90f, 1.00f };
    vf_gl_draw_sky(gl, vp, sun_dir, sun_tint, sun_alpha, moon_dir, moon_tint, moon_alpha);

    sync_occ_hierarchy_gpu(gl, cam);
    static vf_gpu_light_t lights[VF_MAX_GPU_LIGHTS];
    uint32_t lcnt = 0u;
    if (sun_dir[1] > -0.18f && (sun_col[0] + sun_col[1] + sun_col[2]) > 0.005f) {
        memset(&lights[lcnt], 0, sizeof(vf_gpu_light_t));
        memcpy(lights[lcnt].pos, sun_dir, 12);
        memcpy(lights[lcnt].color, sun_col, 12);
        lights[lcnt].type = VF_LIGHT_SUN;
        lcnt++;
    }
    if (moon_dir[1] > -0.05f && (moon_col[0] + moon_col[1] + moon_col[2]) > 0.005f) {
        memset(&lights[lcnt], 0, sizeof(vf_gpu_light_t));
        memcpy(lights[lcnt].pos, moon_dir, 12);
        memcpy(lights[lcnt].color, moon_col, 12);
        lights[lcnt].type = VF_LIGHT_SUN;
        lcnt++;
    }
    /* Gather static placed torches (radius 15 blocks) */
    for (uint32_t sec_i = 0; sec_i < g_sec_cnt && lcnt < VF_MAX_GPU_LIGHTS; ++sec_i) {
        if (!g_secs[sec_i].support_mask) continue;
        int32_t bx0 = g_secs[sec_i].sx * 16, by0 = g_secs[sec_i].sy * 16, bz0 = g_secs[sec_i].sz * 16;
        for (int w = 0; w < 64 && lcnt < VF_MAX_GPU_LIGHTS; ++w) {
            uint64_t mask = g_secs[sec_i].support_mask[w];
            while (mask && lcnt < VF_MAX_GPU_LIGHTS) {
                int bit = __builtin_ctzll(mask);
                mask &= mask - 1ULL;
                int y = w >> 2, z = ((w & 3) << 2) | (bit >> 4), x = bit & 15;
                float lx = (float)(bx0 + x) + 0.5f, ly = (float)(by0 + y) + 0.65f, lz = (float)(bz0 + z) + 0.5f;
                float dx_c = lx - cam[0], dy_c = ly - cam[1], dz_c = lz - cam[2];
                if (dx_c*dx_c + dy_c*dy_c + dz_c*dz_c > (dist_blk + 16.0f)*(dist_blk + 16.0f)) continue;
                lights[lcnt++] = (vf_gpu_light_t){
                    .pos = { lx, ly, lz }, .radius = 16.0f,
                    .color = { 7.50f, 3.60f, 1.10f }, .type = VF_LIGHT_POINT,
                    .dir = {0,0,0}, .cos_outer = 0.0f
                };
            }
        }
    }
    /* 6/20 LIGHT: Gather colored, flickering lights from lazy 512B light_mask */
    float ltime = (float)g_world_tick * (1.0f / 60.0f) + alpha * (1.0f / 60.0f);
    for (uint32_t sec_i = 0; sec_i < g_sec_cnt && lcnt < VF_MAX_GPU_LIGHTS; ++sec_i) {
        if (!g_secs[sec_i].light_mask) continue;
        const stone_sec_t *lsec = &g_secs[sec_i];
        int32_t bx0 = lsec->sx * 16, by0 = lsec->sy * 16, bz0 = lsec->sz * 16;
        for (int w = 0; w < 64 && lcnt < VF_MAX_GPU_LIGHTS; ++w) {
            uint64_t mask = lsec->light_mask[w];
            while (mask && lcnt < VF_MAX_GPU_LIGHTS) {
                int bit = __builtin_ctzll(mask);
                mask &= mask - 1ULL;
                uint32_t ly_i = (uint32_t)(w >> 2), lz_i = (uint32_t)(((w & 3) << 2) | (bit >> 4)), lx_i = (uint32_t)(bit & 15);
                float lx = (float)(bx0 + (int32_t)lx_i) + 0.5f;
                float ly = (float)(by0 + (int32_t)ly_i) + 0.5f;
                float lz = (float)(bz0 + (int32_t)lz_i) + 0.5f;
                float dx_c = lx - cam[0], dy_c = ly - cam[1], dz_c = lz - cam[2];
                if (dx_c*dx_c + dy_c*dy_c + dz_c*dz_c > (dist_blk + 16.0f)*(dist_blk + 16.0f)) continue;

                uint16_t cell = sec_read_blk(lsec, (ly_i << 8u) | (lz_i << 4u) | lx_i);
                uint16_t bid  = VF_CELL_ID(cell);
                uint8_t  meta = VF_CELL_META(cell);
                const vf_block_def_t *ldef = (bid < g_block_def_count) ? &g_block_defs[bid] : &g_block_defs[VF_ST_TORCH];
                float lr = (ldef->light_radius > 0u) ? (float)ldef->light_radius : 16.0f;
                float cr = (float)(ldef->light_rgb[0] ? ldef->light_rgb[0] : 255u) / 255.0f;
                float cg = (float)(ldef->light_rgb[1] ? ldef->light_rgb[1] : 195u) / 255.0f;
                float cb = (float)(ldef->light_rgb[2] ? ldef->light_rgb[2] : 105u) / 255.0f;
                float intensity = 7.6f;

                const vf_light_rt_spec_t *lsp = get_light_spec(bid);
                if (lsp) {
                    if (lsp->shape_kind == VF_SHAPE_TORCH) {
                        ly = (float)(by0 + (int32_t)ly_i) + ((meta > 0u) ? 0.84f : 0.68f);
                        if (meta == 1u) lz -= 0.34f;
                        else if (meta == 2u) lz += 0.34f;
                        else if (meta == 3u) lx -= 0.34f;
                        else if (meta == 4u) lx += 0.34f;
                    } else if (lsp->shape_kind == VF_SHAPE_LANTERN) {
                        ly = (float)(by0 + (int32_t)ly_i) + ((meta & 1u) ? 0.32f : 0.28f);
                    } else if (lsp->shape_kind == VF_SHAPE_CANDLE) {
                        uint32_t ccnt = (meta & 3u) + 1u;
                        ly = (float)(by0 + (int32_t)ly_i) + 0.44f;
                        lr = 5.5f + (float)ccnt * 2.4f;
                        intensity = 3.2f + (float)ccnt * 1.35f;
                    } else if (lsp->shape_kind == VF_SHAPE_CAMPFIRE) {
                        ly = (float)(by0 + (int32_t)ly_i) + 0.56f;
                        intensity = 8.4f;
                    }
                    if (lsp->flicker) {
                        float ph = (float)(((uint32_t)(bx0 + (int32_t)lx_i) * 73u ^ (uint32_t)(bz0 + (int32_t)lz_i) * 31u) & 255u) * 0.1f;
                        float flk = 1.0f + 0.065f * sinf(ltime * 7.8f + ph) + 0.035f * cosf(ltime * 14.1f + ph * 1.7f);
                        intensity *= flk;
                    }
                } else if (bid == g_flora_rt_start + 14u) { /* firefly_bush */
                    float ph = (float)((lx_i * 19u + lz_i * 37u) & 63u);
                    intensity = 2.6f + 0.9f * sinf(ltime * 3.2f + ph);
                }
                lights[lcnt++] = (vf_gpu_light_t){
                    .pos = { lx, ly, lz }, .radius = lr,
                    .color = { cr * intensity, cg * intensity, cb * intensity }, .type = VF_LIGHT_POINT,
                    .dir = {0,0,0}, .cos_outer = 0.0f
                };
            }
        }
    }
    /* Dynamic Held Light: holding any glowing block in the active hotbar slot illuminates around player */
    if (lcnt < VF_MAX_GPU_LIGHTS && g_selected >= 0 && g_selected < 9) {
        uint16_t hid = g_inv[g_selected].item_id;
        if (g_inv[g_selected].count > 0 && hid > 0u && hid < g_block_def_count &&
            (g_block_defs[hid].flags & VF_BLK_F_EMITS_LIGHT)) {
            const vf_block_def_t *hdef = &g_block_defs[hid];
            float cr = (float)(hdef->light_rgb[0] ? hdef->light_rgb[0] : 255u) / 255.0f;
            float cg = (float)(hdef->light_rgb[1] ? hdef->light_rgb[1] : 200u) / 255.0f;
            float cb = (float)(hdef->light_rgb[2] ? hdef->light_rgb[2] : 115u) / 255.0f;
            float hrad = (hdef->light_radius > 0u) ? (float)hdef->light_radius : 14.0f;
            float hflk = 1.0f + 0.03f * sinf(ltime * 6.5f);
            lights[lcnt++] = (vf_gpu_light_t){
                .pos = { cam[0], cam[1] - 0.30f, cam[2] }, .radius = hrad,
                .color = { cr * 6.2f * hflk, cg * 6.2f * hflk, cb * 6.2f * hflk }, .type = VF_LIGHT_POINT,
                .dir = {0,0,0}, .cos_outer = 0.0f
            };
        }
    }
    /* Clustered Lava PointLights: max 1 centroid light per section with lava */
    for (uint32_t sec_i = 0; sec_i < g_sec_cnt && lcnt < VF_MAX_GPU_LIGHTS; ++sec_i) {
        if (!g_secs[sec_i].fluid_lvl) continue;
        const uint8_t *fl = g_secs[sec_i].fluid_lvl;
        int32_t bx0 = g_secs[sec_i].sx * 16, by0 = g_secs[sec_i].sy * 16, bz0 = g_secs[sec_i].sz * 16;
        float sx_sum = 0.0f, sy_sum = 0.0f, sz_sum = 0.0f;
        uint32_t l_cnt = 0u;
        for (uint32_t idx = 0; idx < 4096u; ++idx) {
            if (VF_FLUID_TYPE(fl[idx]) == VF_FLUID_LAVA) {
                sx_sum += (float)(bx0 + (int32_t)(idx & 15u)) + 0.5f;
                sz_sum += (float)(bz0 + (int32_t)((idx >> 4u) & 15u)) + 0.5f;
                sy_sum += (float)(by0 + (int32_t)(idx >> 8u)) + 0.75f;
                l_cnt++;
            }
        }
        if (l_cnt > 0u) {
            float inv = 1.0f / (float)l_cnt;
            float lx = sx_sum * inv, ly = sy_sum * inv, lz = sz_sum * inv;
            float dx_c = lx - cam[0], dy_c = ly - cam[1], dz_c = lz - cam[2];
            if (dx_c*dx_c + dy_c*dy_c + dz_c*dz_c <= (dist_blk + 16.0f)*(dist_blk + 16.0f)) {
                lights[lcnt++] = (vf_gpu_light_t){
                    .pos = { lx, ly, lz }, .radius = 18.0f,
                    .color = { 6.20f, 2.20f, 0.35f }, .type = VF_LIGHT_POINT,
                    .dir = {0,0,0}, .cos_outer = 0.0f
                };
            }
        }
    }
    /* 7/20 Fix: Gather ALL dropped glowing items, capped to nearest (1u << g_dyn_light_shift) bodies (zero malloc!) */
    {
        uint32_t cap = 1u << (uint32_t)((g_dyn_light_shift < 2) ? 2 : ((g_dyn_light_shift > 7) ? 7 : g_dyn_light_shift));
        uint32_t best_id[128];
        float    best_d2[128];
        uint32_t best_n = 0u;
        for (uint32_t id = 1u; id < g_phys.body_count; ++id) {
            const vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
            uint32_t ln = id & 7u;
            if (!(t->flags[ln] & VF_PHYS_FLAG_ACTIVE)) continue;
            uint16_t iid = t->item_id[ln];
            int glows = (iid > 0u && iid < g_block_def_count && (g_block_defs[iid].flags & VF_BLK_F_EMITS_LIGHT))
                     || (t->tex_layer[ln] == g_tex[VF_ST_TORCH]);
            if (!glows) continue;
            float dx_c = t->px[ln] - cam[0], dy_c = t->py[ln] - cam[1], dz_c = t->pz[ln] - cam[2];
            float d2 = dx_c * dx_c + dy_c * dy_c + dz_c * dz_c;
            if (d2 > (dist_blk + 12.0f) * (dist_blk + 12.0f)) continue;
            if (best_n < cap) {
                best_id[best_n] = id;
                best_d2[best_n] = d2;
                best_n++;
            } else {
                uint32_t wi = 0u;
                float wd = best_d2[0];
                for (uint32_t k = 1u; k < cap; ++k) {
                    if (best_d2[k] > wd) { wd = best_d2[k]; wi = k; }
                }
                if (d2 < wd) { best_id[wi] = id; best_d2[wi] = d2; }
            }
        }
        for (uint32_t k = 0u; k < best_n && lcnt < VF_MAX_GPU_LIGHTS; ++k) {
            uint32_t id = best_id[k];
            const vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
            uint32_t ln = id & 7u;
            uint16_t iid = t->item_id[ln];
            const vf_block_def_t *d = (iid > 0u && iid < g_block_def_count) ? &g_block_defs[iid] : &g_block_defs[VF_ST_TORCH];
            float cr = (float)(d->light_rgb[0] ? d->light_rgb[0] : 255u) / 255.0f;
            float cg = (float)(d->light_rgb[1] ? d->light_rgb[1] : 195u) / 255.0f;
            float cb = (float)(d->light_rgb[2] ? d->light_rgb[2] : 105u) / 255.0f;
            float rad = ((d->light_radius > 0u) ? (float)d->light_radius : 14.0f) * 0.78f;
            lights[lcnt++] = (vf_gpu_light_t){
                .pos = { t->px[ln], t->py[ln] + 0.30f, t->pz[ln] }, .radius = rad,
                .color = { cr * 6.0f, cg * 6.0f, cb * 6.0f }, .type = VF_LIGHT_POINT,
                .dir = {0,0,0}, .cos_outer = 0.0f
            };
        }
    }
    vf_gl_set_lights(gl, lights, lcnt, ambient);
    gl->frame_index++;

    float fog[3] = { sky_col[0], sky_col[1], sky_col[2] };
    if (cmd_cnt > 0) {
        float dir[3] = { dx, dy, dz };
        vf_gl_draw_solid(gl, g_cmds, cmd_cnt, vp, cam, cam, dir, fog, dist_blk);
    }

    uint32_t flora_cnt = build_flora_instances(g_flora_insts, 65536u, cam);
    if (flora_cnt > 0u) {
        float wind_time[4] = { 0.85f, 0.52f, (float)g_world_tick * (1.0f / 60.0f) + alpha * (1.0f / 60.0f), 1.0f };
        float benders[64];
        memset(benders, 0, sizeof(benders));
        /* Slot 0: Player feet (interpolated) */
        benders[0] = g_phys.tiles[0].prev_px[0] + (g_phys.tiles[0].px[0] - g_phys.tiles[0].prev_px[0]) * alpha;
        benders[1] = g_phys.tiles[0].prev_py[0] + (g_phys.tiles[0].py[0] - g_phys.tiles[0].prev_py[0]) * alpha;
        benders[2] = g_phys.tiles[0].prev_pz[0] + (g_phys.tiles[0].pz[0] - g_phys.tiles[0].prev_pz[0]) * alpha;
        benders[3] = 0.85f;
        /* Slots 1..15: Nearest active dynamic bodies within 24 blocks */
        uint32_t bcnt = 1u;
        for (uint32_t id = 1u; id < g_phys.body_count && bcnt < 16u; ++id) {
            const vf_phys_tile8_t *t = &g_phys.tiles[id >> 3u];
            uint32_t ln = id & 7u;
            if (!(t->flags[ln] & VF_PHYS_FLAG_ACTIVE)) continue;
            float bx = t->px[ln], by = t->py[ln], bz = t->pz[ln];
            float d2 = (bx - cam[0])*(bx - cam[0]) + (by - cam[1])*(by - cam[1]) + (bz - cam[2])*(bz - cam[2]);
            if (d2 > 24.0f * 24.0f) continue;
            benders[bcnt * 4u + 0u] = bx;
            benders[bcnt * 4u + 1u] = by;
            benders[bcnt * 4u + 2u] = bz;
            benders[bcnt * 4u + 3u] = (t->kind[ln] == VF_BODY_ITEM) ? 0.35f : 0.70f;
            bcnt++;
        }
        vf_gl_draw_flora(gl, g_flora_insts, flora_cnt, wind_time, benders, vp, cam, fog, dist_blk);
    }

    static vf_dyn_instance_t dyn_instances[4096];
    uint32_t dyn_cnt = build_dynamic_instances(dyn_instances, 4096u, alpha);
    if (dyn_cnt > 0) {
        vf_gl_draw_dynamic(gl, dyn_instances, dyn_cnt, vp, cam, fog, dist_blk);
    }
    if (g_hit_valid) {
        vf_gl_draw_block_outline(gl, vp, cam, g_hit_x, g_hit_y, g_hit_z);
    }
    vf_gl_end_scene_and_present(gl, fb_w, fb_h, g_blur_amount);
    { static int s_d = 0; if (!s_d) { s_d = 1; printf("[VoxelFlow][World] stone_draw finished!\n"); fflush(stdout); } }
}

void vf_stone_get_pos(float out3[3]) {
    if (out3) {
        out3[0] = g_phys.tiles[0].px[0];
        out3[1] = g_phys.tiles[0].py[0];
        out3[2] = g_phys.tiles[0].pz[0];
    }
}
int   vf_stone_get_sec_count(void)  { return (int)g_sec_cnt; }
int   vf_stone_is_gl_ok(void)       { vf_gl_state_t *gl = vf_world_get_gl_state(); return (gl && gl->initialized) ? 1 : 0; }
int   vf_stone_is_flying(void)      { return (g_phys.tiles[0].flags[0] & VF_BODY_FLAG_FLY) ? 1 : 0; }
void  vf_stone_toggle_creative(void){ g_creative_mode = !g_creative_mode; }
int   vf_stone_is_creative(void)    { return g_creative_mode; }
int   vf_stone_get_dyn_light_shift(void) { return g_dyn_light_shift; }
void  vf_stone_set_dyn_light_shift(int shift) { g_dyn_light_shift = (shift < 2) ? 2 : ((shift > 7) ? 7 : shift); }
float vf_stone_get_mine_progress(void) { return g_mine_prog_ui; }

void vf_stone_drop_all_blocks_burst(void) {
    if (!g_inited) return;
    float cam[3];
    get_cam_eye(cam);
    uint32_t spawned = 0u;
    for (uint32_t bid = 1u; bid < g_block_def_count; ++bid) {
        const vf_block_def_t *def = &g_block_defs[bid];
        if (def->base_block_id != 0u && def->base_block_id != (uint16_t)bid) continue;
        float ang = (float)spawned * 2.39996323f; /* Golden angle 360-deg spiral */
        float spd = 5.0f + (float)((spawned * 37u) & 63u) * (10.0f / 63.0f);
        float vy  = 3.5f + (float)((spawned * 19u) & 31u) * (8.5f / 31.0f);
        float vx  = cosf(ang) * spd;
        float vz  = sinf(ang) * spd;
        uint16_t tex = def->tex_faces[0];
        uint32_t id = vf_phys_spawn_ex(&g_phys, VF_BODY_ITEM, tex,
                                       cam[0] + cosf(ang) * 0.45f, cam[1] - 0.15f, cam[2] + sinf(ang) * 0.45f,
                                       vx, vy, vz,
                                       0.20f, 0.40f, 5.0f, 0.35f, 0.7f, 50.0f, -1.0f, VF_PHYS_FLAG_GRAVITY);
        if (id == UINT32_MAX) break;
        uint32_t sh = def->max_stack_shift ? (uint32_t)def->max_stack_shift : 6u;
        uint32_t cap = (sh > 6u) ? 64u : (1u << sh);
        g_phys.tiles[id >> 3u].item_id[id & 7u]    = (uint16_t)bid;
        g_phys.tiles[id >> 3u].item_count[id & 7u] = (uint8_t)cap;
        g_phys.tiles[id >> 3u].rest_timer[id & 7u] = 2.0f; /* Let fountain explode before magnet pickup */
        spawned++;
    }
    fprintf(stdout, "[VoxelFlow][CrashTest] Burst spawned %u full stacks (active bodies=%u/%u)\n",
            spawned, g_phys.body_count, (unsigned)VF_PHYS_MAX_BODIES);
    fflush(stdout);
}
int   vf_stone_get_body_count(void) { return (int)g_phys.body_count; }
float vf_stone_get_durability(void) { return g_phys.tiles[0].durability[0]; }

void vf_stone_upload_sky_textures(const uint8_t *sun_rgba32, const uint8_t *moon_rgba32) {
    vf_gl_state_t *gl = vf_world_get_gl_state();
    if (gl && gl->initialized) {
        vf_gl_upload_sky_textures(gl, sun_rgba32, moon_rgba32);
    }
}

void vf_stone_set_time_u(float u) {
    u -= floorf(u);
    if (u < 0.0f) u += 1.0f;
    g_time_u = u;
}

float vf_stone_get_time_u(void) { return g_time_u; }

void vf_stone_set_time_scale(float scale) {
    if (scale < 0.0f) scale = 0.0f;
    if (scale > 2000.0f) scale = 2000.0f;
    g_time_scale = scale;
}

float vf_stone_get_time_scale(void) { return g_time_scale; }

void vf_stone_get_sky_clear(float out3[3]) {
    if (!out3) return;
    float sun_dir[3], moon_dir[3], sky_col[3], sun_col[3], moon_col[3], ambient[3];
    float sa, ma;
    compute_celestials(sun_dir, moon_dir, sky_col, sun_col, moon_col, ambient, &sa, &ma);
    out3[0] = g_sky_clear[0];
    out3[1] = g_sky_clear[1];
    out3[2] = g_sky_clear[2];
}

void vf_stone_set_blur(float amount) {
    if (amount < 0.0f) amount = 0.0f;
    if (amount > 1.0f) amount = 1.0f;
    g_blur_amount = amount;
}

void vf_stone_set_extra_tex(uint16_t sand_tex, uint16_t torch_tex) {
    g_tex[VF_ST_SAND]  = sand_tex;
    g_tex[VF_ST_TORCH] = torch_tex;
    set_block_def_tex_all(VF_ST_SAND, sand_tex);
    set_block_def_tex_all(VF_ST_TORCH, torch_tex);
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
    vf_world_gl_upload_sprite_bc1(layer, rgba16, 16u, 16u);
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

/* ============================================================================
 * 8B/20 REDSTONE — Babbage Analytical Drum & Punch-Card UI Bridge
 * ============================================================================ */
int vf_stone_get_open_drum(void) { return g_open_drum; }
void vf_stone_close_drum(void)   { g_open_drum = -1; }

int vf_stone_drum_get_state(int drum_idx, uint8_t *out_pc, uint8_t *out_wait, uint8_t *out_wfe,
                            uint8_t *out_paused, uint8_t *out_card_id,
                            uint8_t out_regs8[8], uint8_t out_in6[6], uint8_t out_out6[6]) {
    if (drum_idx < 0 || drum_idx >= (int)VF_BB_MAX_DRUMS || !g_bb_drums.used[drum_idx]) return 0;
    if (out_pc)      *out_pc      = g_bb_drums.pc[drum_idx];
    if (out_wait)    *out_wait    = g_bb_drums.wait_ticks[drum_idx];
    if (out_wfe)     *out_wfe     = g_bb_drums.wfe_mask[drum_idx];
    if (out_paused)  *out_paused  = g_bb_drums.paused[drum_idx];
    if (out_card_id) *out_card_id = g_bb_drums.card_id[drum_idx];
    if (out_regs8)   memcpy(out_regs8, g_bb_drums.regs[drum_idx], 8u);
    if (out_in6)     memcpy(out_in6,   g_bb_drums.in_port[drum_idx], 6u);
    if (out_out6)    memcpy(out_out6,  g_bb_drums.out_port[drum_idx], 6u);
    return 1;
}

int vf_stone_drum_get_code(int drum_idx, uint16_t out_code64[64], char out_label[16]) {
    if (drum_idx < 0 || drum_idx >= (int)VF_BB_MAX_DRUMS || !g_bb_drums.used[drum_idx]) return 0;
    uint8_t cid = g_bb_drums.card_id[drum_idx];
    if (cid == 0u || !g_bb_cards.used[cid]) {
        if (out_code64) memset(out_code64, 0, sizeof(uint16_t) * 64u);
        if (out_label)  memcpy(out_label, "NO_CARD", 8u);
        return 0;
    }
    if (out_code64) memcpy(out_code64, g_bb_cards.code[cid], sizeof(uint16_t) * 64u);
    if (out_label)  memcpy(out_label,  g_bb_cards.label[cid], 16u);
    return 1;
}

/* action: 0=toggle pause, 1=single step, 2=reset, 3=load preset(arg0), 4=eject card to inv,
 *         5=insert fresh card, 6=cycle row(arg0) op, 7=cycle row(arg0) rd, 8=inc row(arg0) imm(arg1) */
void vf_stone_drum_ui_action(int drum_idx, int action, int arg0, int arg1) {
    if (drum_idx < 0 || drum_idx >= (int)VF_BB_MAX_DRUMS || !g_bb_drums.used[drum_idx]) return;
    uint8_t d = (uint8_t)drum_idx;
    if (action == 0) {
        g_bb_drums.paused[d] ^= 1u;
    } else if (action == 1) {
        int ch = 0;
        g_bb_drums.wfe_mask[d] = 0u;
        g_bb_drums.wait_ticks[d] = 0u;
        vf_bb_drum_exec_one(&g_bb_cards, &g_bb_drums, d, &ch);
    } else if (action == 2) {
        vf_bb_drum_reset(&g_bb_drums, d);
    } else if (action == 3) {
        uint8_t cid = g_bb_drums.card_id[d];
        if (cid == 0u) { cid = vf_bb_card_alloc(&g_bb_cards, "PRESET"); g_bb_drums.card_id[d] = cid; }
        if (cid > 0u) {
            vf_bb_card_load_preset(&g_bb_cards, cid, arg0);
            vf_bb_drum_reset(&g_bb_drums, d);
        }
    } else if (action == 4) {
        uint8_t cid = g_bb_drums.card_id[d];
        if (cid > 0u && g_rs_rt_start > 0u) {
            uint16_t card_item = (uint16_t)(g_rs_rt_start + 25u);
            for (int i = 0; i < 36; ++i) {
                if (g_inv[i].count == 0u || g_inv[i].item_id == VF_ST_AIR) {
                    g_inv[i].item_id = card_item;
                    g_inv[i].count   = 1u;
                    g_inv[i].flags   = cid;
                    g_bb_drums.card_id[d] = 0u;
                    vf_bb_drum_reset(&g_bb_drums, d);
                    break;
                }
            }
        }
    } else if (action == 5) {
        uint8_t cid = vf_bb_card_alloc(&g_bb_cards, "CUSTOM");
        if (cid > 0u) {
            g_bb_drums.card_id[d] = cid;
            vf_bb_drum_reset(&g_bb_drums, d);
        }
    } else if (action >= 6 && action <= 8) {
        uint8_t cid = g_bb_drums.card_id[d];
        if (cid == 0u || !g_bb_cards.used[cid] || arg0 < 0 || arg0 >= 64) return;
        uint16_t ins = g_bb_cards.code[cid][arg0];
        if (action == 6) {
            uint8_t op = (uint8_t)(((ins >> 12u) + 1u) & 15u);
            ins = (uint16_t)((ins & 0x0FFFu) | ((uint16_t)op << 12u));
        } else if (action == 7) {
            uint8_t rd = (uint8_t)(((ins >> 9u) + 1u) & 7u);
            ins = (uint16_t)((ins & 0xF1FFu) | ((uint16_t)rd << 9u));
        } else if (action == 8) {
            uint8_t lo = (uint8_t)((ins + (uint32_t)arg1) & 0xFFu);
            ins = (uint16_t)((ins & 0xFF00u) | lo);
        }
        g_bb_cards.code[cid][arg0] = ins;
    }
    if (action >= 1 && action <= 5) {
        uint16_t nid = g_bb_drums.node_id[d];
        if (nid < VF_RS_MAX_NODES && g_rs.used[nid] && g_rs.kind[nid] == VF_RS_KIND_DRUM) {
            uint8_t best_out = 0u;
            for (int p = 0; p < 6; ++p) {
                uint8_t ov = g_bb_drums.out_port[d][p];
                if (ov > best_out) best_out = ov;
                g_rs.drum_port_out[d][p] = ov;
            }
            g_rs.net_val[nid] = best_out;
            g_rs.state[nid]   = best_out;
            vf_rs_wake_island(&g_rs, g_rs.island_id[nid]);
        }
    }
}

int vf_stone_get_look_rs_hud(char *out_buf, int cap) {
    if (!out_buf || cap <= 1 || !g_hit_valid) { if (out_buf && cap > 0) out_buf[0] = '\0'; return 0; }
    uint16_t rid = vf_rs_find(&g_rs, 0u, g_hit_x, g_hit_y, g_hit_z);
    if (rid == VF_RS_NONE) { out_buf[0] = '\0'; return 0; }
    static const char *DIR4[4] = { "N", "S", "E", "W" };
    static const char *ALU8[8] = { "ADD+", "SUB-", "AND&", "OR|", "XOR^", "SHL<", "SHR>", "CMP=" };
    uint8_t rk = g_rs.kind[rid];
    uint8_t pwr = g_rs.visual_power[rid];
    uint8_t f = g_rs.facing[rid] & 3u;
    if (rk == VF_RS_KIND_BUS) {
        snprintf(out_buf, (size_t)cap, "ШИНА [SIG:%u]  MASK:0x%02X  |  Shift+ПКМ: грань", (unsigned)pwr, (unsigned)g_rs.conn_mask[rid]);
        return 1;
    } else if (rk == VF_RS_KIND_MUX) {
        snprintf(out_buf, (size_t)cap, "MUX [%s%s] OUT:%u  |  Shift+ПКМ: зеркало", DIR4[f], g_rs.mirror[rid] ? " MIR" : "", (unsigned)pwr);
        return 1;
    } else if (rk == VF_RS_KIND_REG) {
        snprintf(out_buf, (size_t)cap, "REG [%s%s] Q:%u  |  Shift+ПКМ: зеркало", DIR4[f], g_rs.mirror[rid] ? " MIR" : "", (unsigned)pwr);
        return 1;
    } else if (rk == VF_RS_KIND_ALU) {
        snprintf(out_buf, (size_t)cap, "ALU [%s %s%s] OUT:%u  |  ПКМ: режим", ALU8[g_rs.param[rid] & 7u], DIR4[f], g_rs.mirror[rid] ? " MIR" : "", (unsigned)pwr);
        return 1;
    } else if (rk == VF_RS_KIND_DRUM) {
        uint8_t d = g_rs.drum_id[rid];
        if (d < VF_BB_MAX_DRUMS && g_bb_drums.used[d]) {
            const char *st = g_bb_drums.paused[d] ? "PAUSE" : (g_bb_drums.wfe_mask[d] ? "WFE(0%)" : (g_bb_drums.wait_ticks[d] ? "WAIT" : "RUN"));
            snprintf(out_buf, (size_t)cap, "БАРАБАН #%u [%s PC:%02u] OUT N:%u S:%u E:%u W:%u  |  ПКМ: редактор",
                     (unsigned)d, st, (unsigned)g_bb_drums.pc[d],
                     (unsigned)g_bb_drums.out_port[d][0], (unsigned)g_bb_drums.out_port[d][1],
                     (unsigned)g_bb_drums.out_port[d][2], (unsigned)g_bb_drums.out_port[d][3]);
            return 1;
        }
    } else if (rk == VF_RS_KIND_WIRE) {
        snprintf(out_buf, (size_t)cap, "ПЫЛЬ [SIG:%u/15]", (unsigned)pwr);
        return 1;
    }
    out_buf[0] = '\0';
    return 0;
}
