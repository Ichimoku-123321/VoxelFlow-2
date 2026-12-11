#ifndef VF_WORLD_INTERNAL_H
#define VF_WORLD_INTERNAL_H

#define _POSIX_C_SOURCE 200809L
#include "vf_ssot_ids.h"
#include "vf_stone_world.h"
#if defined(__has_include)
#  if __has_include("vf_pantry_cubes.h")
#    include "vf_pantry_cubes.h"
#    define VF_HAS_PANTRY_CUBES 1
#  endif
#endif
#include "vf_shape.h"
#include "vf_container.h"
#include "vf_flora.h"
#include "vf_tool.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Layer-1 (vf_world) constants & data structures */
#define STONE_MAX_SECTIONS 16384u
#define STONE_HASH_CAP     32768u
#define VF_CHEST_ANIM_MAX  16u

#define VF_GRAV_RT_COUNT   18u
#define VF_GRAV_TEX_BASE   1000u
#define VF_SHAPE_RT_COUNT  31u
#define VF_SHAPE_TEX_BASE  1090u
#define VF_CONT_RT_COUNT   29u
#define VF_FLORA_RT_COUNT  31u
#define VF_FLORA_TEX_BASE  1200u
#define VF_LIGHT_RT_COUNT  14u
#define VF_BUCKET_RT_COUNT 12u
#define VF_TOOL_RT_COUNT   7u

#define VF_FLUID_TEX_WATER      1020u
#define VF_FLUID_TEX_LAVA       1021u
#define VF_FLUID_TEX_WATER_ANIM 1024u
#define VF_FLUID_TEX_LAVA_ANIM  1056u
#define VF_FLUID_NONE      0u
#define VF_FLUID_WATER     1u
#define VF_FLUID_LAVA      2u
#define VF_FLUID_TYPE(f)   (((uint32_t)(f) >> 5u) & 3u)
#define VF_FLUID_FALL(f)   (((uint32_t)(f) >> 4u) & 1u)
#define VF_FLUID_LVL(f)    ((uint32_t)(f) & 7u)
#define VF_FLUID_PACK(ty, lvl, fl) ((uint8_t)((((ty) & 3u) << 5u) | (((fl) & 1u) << 4u) | ((lvl) & 7u)))

#define SP_DMG_CAP     4096u
#define VF_GRAV_Q_CAP  1024u
#define VF_GRAV_Q_MASK (VF_GRAV_Q_CAP - 1u)

#define VF_DROP_F_GRAVITY      (1u << 0u)
#define VF_DROP_F_BAKE_ON_REST (1u << 1u)

typedef struct stone_sec {
    uint64_t  key;
    uint16_t  body_id;
    uint16_t  _body_pad;
    int32_t   sx, sy, sz;
    uint64_t  occ_mask[64];
    uint64_t *grav_mask;
    uint64_t *support_mask;
    uint8_t  *fluid_lvl;
    uint64_t *light_mask;
    uint64_t *shape_mask;
    uint64_t *flora_mask;
    uint64_t  last_growth_tick;
    uint64_t *active_fluid;
    uint64_t *next_fluid;
    uint16_t  lava_count;
    uint16_t  _lava_pad;
    uint32_t  lava_sum_x;
    uint32_t  lava_sum_y;
    uint32_t  lava_sum_z;
    uint16_t  palette[256];
    uint16_t  pal_len;
    uint8_t   bits_per_blk;
    void     *blk_data;
    uint32_t  face_offset;
    uint32_t  face_count;
    uint32_t  face_cap;
    uint16_t *light_data;
    uint8_t   modified;
    uint8_t   dirty_light;
    uint8_t   dirty_mesh;
    uint8_t   meshed;
} stone_sec_t;

typedef struct vf_shape_rt_spec {
    const char *name;
    const char *full_cube_name;
    uint8_t     shape_kind;
    uint8_t     sound_group;
    uint16_t    hardness;
} vf_shape_rt_spec_t;

typedef struct vf_chest_anim {
    int32_t  wx, wy, wz;
    float    angle, prev_angle, vel, target;
    uint16_t lid_tex;
    uint16_t latch_tex;
    uint8_t  facing;
    uint8_t  conn4;
    uint8_t  render_mode;
    int8_t   partner_dx;
    int8_t   partner_dz;
    uint8_t  active;
} vf_chest_anim_t;

typedef struct vf_cont_rt_spec {
    const char *name;
    uint8_t     cont_type;
    uint8_t     shape_kind;
    uint8_t     sound_group;
    uint8_t     slot_count;
    uint16_t    hardness;
    uint16_t    tex_front;
    uint16_t    tex_side;
    uint16_t    tex_top;
    uint16_t    tex_bottom;
} vf_cont_rt_spec_t;

typedef struct vf_flora_rt_spec {
    const char *name;
    uint16_t    tex_side;
    uint16_t    tex_top;
    uint16_t    tex_bot;
    uint8_t     flora_kind;
    uint8_t     tint_id;
    uint8_t     max_stage;
    uint8_t     is_cube;
    uint8_t     cat;
    uint8_t     emits_light;
    uint16_t    hardness;
} vf_flora_rt_spec_t;

typedef struct vf_light_rt_spec {
    const char *name;
    uint16_t    tex_front;
    uint16_t    tex_side;
    uint16_t    tex_top;
    uint8_t     shape_kind;
    uint8_t     r, g, b;
    uint8_t     radius;
    uint8_t     flicker;
    uint8_t     sound_group;
    uint16_t    hardness;
} vf_light_rt_spec_t;

typedef struct vf_bucket_rt_spec {
    const char *name;
    uint16_t    tex;
    uint8_t     stack_shift;
    uint8_t     is_block;
} vf_bucket_rt_spec_t;

typedef struct vf_tool_rt_spec {
    const char *name;
    uint16_t    tex;
    uint8_t     harv_bit;
    uint8_t     is_alloy;
} vf_tool_rt_spec_t;

typedef struct vf_rs_rt_spec {
    const char *name;
    uint16_t    tex_off;
    uint16_t    tex_on;
    uint8_t     rs_kind;
    uint8_t     is_cube;
} vf_rs_rt_spec_t;

typedef struct dmg_slot {
    uint64_t key;
    int32_t  wx, wy, wz;
    float    hp;
    float    max_hp;
    float    cool_timer;
    uint8_t  used;
} dmg_slot_t;

typedef struct grav_q_entry { int32_t x, y, z; uint8_t delay; } grav_q_entry_t;

/* Upward notification hooks (registered exclusively by L5 vf_app) */
typedef struct vf_world_hooks {
    void (*on_block_changed)(uint16_t body_id, int32_t x, int32_t y, int32_t z, uint16_t cell);
    int  (*is_rs_powered)(uint16_t body_id, int32_t wx, int32_t wy, int32_t wz);
    void (*free_punch_card)(uint8_t card_id);

    void (*on_body_block_changed)(uint16_t body_id, int32_t lx, int32_t ly, int32_t lz,
                                  uint16_t old_cell, uint16_t new_cell);
    void (*spawn_dropped_item)(uint16_t item_id, uint16_t tex_layer,
                               uint8_t set_item_id, uint8_t set_item_count, uint8_t item_count,
                               float px, float py, float pz,
                               float vx, float vy, float vz,
                               float hw, float h, float mass, float bounce, float fric,
                               float rest_timer, uint32_t drop_flags);
    void (*get_player_pos)(float out3[3]);
    void (*get_cam_eye)(float out3[3]);

    void (*on_hinge_detach)(uint16_t rs_node_id);
    void (*on_hinge_attach)(uint16_t body_id, int32_t wx, int32_t wy, int32_t wz,
                            uint8_t meta_dir, uint16_t rs_node_id);

    int  (*is_vk_active)(void);
    void (*upload_sprite_rgba)(uint32_t layer, const uint8_t *rgba, uint32_t w, uint32_t h);
    void (*upload_ui_icon)(uint32_t layer, const uint8_t *rgba16);
    void (*upload_tex_meta)(const uint32_t *meta, uint32_t count);
} vf_world_hooks_t;

extern vf_world_hooks_t          g_vf_hooks;

/* L1 owned world & session globals */
extern stone_sec_t              *g_secs;
extern int32_t                  *g_hash;
extern uint32_t                  g_sec_cnt;
extern uint32_t                  g_face_cursor;
extern uint16_t                  g_tex[VF_ST_COUNT];
extern int                       g_inited;
extern int                       g_dirty_disk;
extern int                       g_occ_dirty;
extern char                      g_save_path[512];

extern vf_block_def_t            g_block_defs[VF_MAX_BLOCK_DEFS];
extern uint32_t                  g_block_def_count;
extern uint16_t                  g_water_blk_id;
extern uint16_t                  g_lava_blk_id;
extern uint16_t                  g_obsidian_blk_id;
extern uint16_t                  g_grav_rt_start;
extern const char *const         VF_GRAV_RT_NAMES[VF_GRAV_RT_COUNT];
extern uint16_t                  g_shape_rt_start;
extern const vf_shape_rt_spec_t  VF_SHAPE_RT_SPECS[VF_SHAPE_RT_COUNT];

extern vf_cont_pool_t            g_cont;
extern vf_chest_anim_t           g_chest_anims[VF_CHEST_ANIM_MAX];
extern uint16_t                  g_cont_rt_start;
extern const vf_cont_rt_spec_t   VF_CONT_RT_SPECS[VF_CONT_RT_COUNT];

extern uint16_t                  g_flora_rt_start;
extern uint16_t                  g_flora_farmland_id;
extern uint16_t                  g_flora_tallgrass_id;
extern uint16_t                  g_flora_oak_sap_id;
extern uint16_t                  g_flora_birch_sap_id;
extern uint16_t                  g_flora_spruce_sap_id;
extern uint16_t                  g_flora_oak_leaf_id;
extern uint16_t                  g_flora_birch_leaf_id;
extern uint16_t                  g_flora_spruce_leaf_id;
extern uint16_t                  g_flora_oak_log_id;
extern uint16_t                  g_flora_birch_log_id;
extern uint16_t                  g_flora_spruce_log_id;
extern uint16_t                  g_flora_wheat_id;
extern uint16_t                  g_flora_carrots_id;
extern uint16_t                  g_flora_potatoes_id;
extern uint16_t                  g_flora_sugarcane_id;
extern uint16_t                  g_flora_cactus_id;
extern uint16_t                  g_flora_bamboo_id;
extern uint16_t                  g_flora_vine_id;
extern const vf_flora_rt_spec_t  VF_FLORA_RT_SPECS[VF_FLORA_RT_COUNT];
extern vf_footprint_map_t        g_footprints;
extern vf_sapling_heap_t         g_sapling_heap;
extern uint32_t                  g_flora_sec_cursor;
extern vf_flora_inst_t           g_flora_insts[65536];

extern uint16_t                  g_light_rt_start;
extern uint16_t                  g_light_candle_id;
extern const vf_light_rt_spec_t  VF_LIGHT_RT_SPECS[VF_LIGHT_RT_COUNT];

extern uint16_t                  g_bucket_rt_start;
extern uint16_t                  g_powder_snow_id;
extern uint16_t                  g_bucket_empty_id;
extern uint16_t                  g_bucket_water_id;
extern uint16_t                  g_bucket_lava_id;
extern uint16_t                  g_bucket_snow_id;
extern uint16_t                  g_bucket_milk_id;
extern uint16_t                  g_bucket_mob_start;
extern int                       g_dyn_light_shift;
extern const vf_bucket_rt_spec_t VF_BUCKET_RT_SPECS[VF_BUCKET_RT_COUNT];

extern uint16_t                  g_tool_rt_start;
extern uint16_t                  g_tool_pick_id;
extern uint16_t                  g_tool_axe_id;
extern uint16_t                  g_tool_shovel_id;
extern uint16_t                  g_tool_hoe_id;
extern uint16_t                  g_tool_shears_id;
extern uint16_t                  g_tool_brush_id;
extern uint16_t                  g_tool_flint_id;
extern uint8_t                   g_block_harvest[VF_MAX_BLOCK_DEFS];
extern vf_tool_pool_t            g_tool_pool;
extern vf_tool_tmpl_bank_t       g_tool_bank;
extern uint8_t                   g_tool_next_alloc;
extern const vf_tool_rt_spec_t   VF_TOOL_RT_SPECS[VF_TOOL_RT_COUNT];

extern uint16_t                  g_rs_rt_start;
extern int                       g_open_drum;
extern int                       g_bb_tex_uploaded;
extern const vf_rs_rt_spec_t     VF_RS_RT_SPECS[VF_RS_RT_COUNT];

extern dmg_slot_t                g_dmg_hp[SP_DMG_CAP];
extern grav_q_entry_t            g_grav_q[VF_GRAV_Q_CAP];
extern uint32_t                  g_grav_head;
extern uint32_t                  g_grav_tail;
extern int32_t                   g_destroy_tex[10];

extern float                     g_accum;
extern int                       g_prev_jump_tick;
extern uint32_t                  g_space_tap_ticks;
extern uint64_t                  g_world_tick;
extern float                     g_time_u;
extern float                     g_time_scale;
extern double                    g_moon_sec;
extern float                     g_sky_clear[3];
extern float                     g_blur_amount;
extern int                       g_selected;
extern int                       g_creative_mode;
extern float                     g_mine_prog_ui;
extern vf_inv_slot_t             g_inv[36];
extern vf_inv_slot_t             g_inv_cursor;
extern int                       g_hit_valid;
extern int32_t                   g_hit_x, g_hit_y, g_hit_z;
extern int32_t                   g_hit_nx, g_hit_ny, g_hit_nz;
extern float                     g_hit_fx, g_hit_fy, g_hit_fz;
extern float                     g_cam_step_offset;
extern int                       g_player_sneaking;
extern float                     g_last_yaw, g_last_pitch;

/* Small shared inline predicates */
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
static inline int is_shulker_block(uint16_t bid) { return get_block_cont_type(bid) == VF_CONT_SHULKER; }
static inline int is_flora_rt_block(uint16_t bid) {
    return (g_flora_rt_start > 0u && bid >= g_flora_rt_start && bid < g_flora_rt_start + VF_FLORA_RT_COUNT);
}
static inline const vf_flora_rt_spec_t *get_flora_spec(uint16_t bid) {
    return is_flora_rt_block(bid) ? &VF_FLORA_RT_SPECS[bid - g_flora_rt_start] : NULL;
}
static inline int is_light_rt_block(uint16_t bid) {
    return (g_light_rt_start > 0u && bid >= g_light_rt_start && bid < g_light_rt_start + VF_LIGHT_RT_COUNT);
}
static inline const vf_light_rt_spec_t *get_light_spec(uint16_t bid) {
    return is_light_rt_block(bid) ? &VF_LIGHT_RT_SPECS[bid - g_light_rt_start] : NULL;
}
static inline int is_bucket_item(uint16_t bid) {
    return (g_bucket_empty_id > 0u && bid >= g_bucket_empty_id && bid < g_bucket_rt_start + VF_BUCKET_RT_COUNT);
}
static inline int is_single_stack_bucket(uint16_t bid) {
    return (g_bucket_water_id > 0u && bid >= g_bucket_water_id && bid < g_bucket_rt_start + VF_BUCKET_RT_COUNT);
}
static inline int is_mob_bucket_item(uint16_t bid) {
    return (g_bucket_mob_start > 0u && bid >= g_bucket_mob_start && bid < g_bucket_rt_start + VF_BUCKET_RT_COUNT);
}
static inline int is_waterloggable_block(uint16_t bid) {
    if (bid == 0u || bid >= g_block_def_count) return 0;
    const vf_block_def_t *d = &g_block_defs[bid];
    if (d->category == VF_CAT_SHAPE) return 1;
    if (d->category == VF_CAT_CONTAINER && (d->flags & VF_BLK_F_CUSTOM_MODEL)) return 1;
    if (d->category == VF_CAT_LIGHT && (d->orient_mode == VF_SHAPE_LANTERN || d->orient_mode == VF_SHAPE_CANDLE)) return 1;
    return 0;
}
static inline int is_tool_item(uint16_t bid) {
    return (g_tool_rt_start > 0u && bid >= g_tool_rt_start && bid < g_tool_rt_start + VF_TOOL_RT_COUNT);
}
static inline int is_alloy_tool_item(uint16_t bid) {
    return (g_tool_rt_start > 0u && bid >= g_tool_rt_start && bid < g_tool_rt_start + VF_TOOL_CLASS_COUNT);
}
static inline int is_punch_card_item(uint16_t bid) {
    return (g_rs_rt_start > 0u && bid == (uint16_t)(g_rs_rt_start + VF_RS_PUNCHCARD_IDX));
}
static inline int is_aux_flagged_item(uint16_t bid) {
    return is_shulker_block(bid) || is_alloy_tool_item(bid) || is_punch_card_item(bid);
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
    else if (is_punch_card_item(item_id)) {
        if (g_vf_hooks.free_punch_card) g_vf_hooks.free_punch_card(flags);
    }
}
static inline int is_rs_block(uint16_t bid) {
    return (g_rs_rt_start > 0u && bid >= g_rs_rt_start && bid < g_rs_rt_start + VF_RS_RT_COUNT);
}
static inline uint8_t rs_kind_for_block(uint16_t bid) {
    return is_rs_block(bid) ? VF_RS_RT_SPECS[bid - g_rs_rt_start].rs_kind : VF_RS_KIND_NONE;
}
static inline uint64_t pack_blk_key(int32_t x, int32_t y, int32_t z) {
    return (((uint64_t)(uint32_t)(x + 0x100000) & 0x1FFFFFULL) << 42u)
         | (((uint64_t)(uint32_t)(y + 0x100000) & 0x1FFFFFULL) << 21u)
         |  ((uint64_t)(uint32_t)(z + 0x100000) & 0x1FFFFFULL);
}
static inline uint64_t pack_key(int32_t sx, int32_t sy, int32_t sz) {
    uint64_t ux = (uint64_t)(sx & 0x1FFFFF);
    uint64_t uy = (uint64_t)(sy & 0x1FFFFF);
    uint64_t uz = (uint64_t)(sz & 0x1FFFFF);
    return (ux << 42) | (uy << 21) | uz;
}
static inline uint32_t hash_u64(uint64_t k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    return (uint32_t)(k & (STONE_HASH_CAP - 1u));
}

/* L1 vf_world internal functions */
void     set_block_def_tex_all(uint16_t blk, uint16_t tex);
void     init_block_defs(void);
void     vf_world_init_defs(void);
int32_t  find_slot_body(uint16_t body_id, int32_t sx, int32_t sy, int32_t sz);
int32_t  get_or_alloc_slot_body(uint16_t body_id, int32_t sx, int32_t sy, int32_t sz);
int32_t  find_slot(int32_t sx, int32_t sy, int32_t sz);
int32_t  get_or_alloc_slot(int32_t sx, int32_t sy, int32_t sz);
uint16_t sec_read_blk(const stone_sec_t *sec, uint32_t idx);
void     sec_write_blk(stone_sec_t *sec, uint32_t x, uint32_t y, uint32_t z, uint16_t blk);
int      world_has_grav_bit(int32_t wx, int32_t wy, int32_t wz);
int      world_has_shape_bit(int32_t wx, int32_t wy, int32_t wz);
int      world_has_flora_bit(int32_t wx, int32_t wy, int32_t wz);
int      world_has_support_bit(int32_t wx, int32_t wy, int32_t wz);
int      is_world_solid_1bit(int32_t wx, int32_t wy, int32_t wz);
uint16_t get_block_world(int32_t wx, int32_t wy, int32_t wz);
uint16_t get_light_world(int32_t wx, int32_t wy, int32_t wz);
uint8_t  get_fluid_world(int32_t wx, int32_t wy, int32_t wz);
void     wake_fluid_voxel(int32_t wx, int32_t wy, int32_t wz, int use_next);
void     wake_fluid_neighbors6(int32_t wx, int32_t wy, int32_t wz, int use_next);
void     set_fluid_world(int32_t wx, int32_t wy, int32_t wz, uint8_t fval, int use_next);
void     mark_dirty_neighbor(int32_t sx, int32_t sy, int32_t sz);
void     set_block_world(int32_t wx, int32_t wy, int32_t wz, uint16_t blk);
uint16_t get_block_body(uint16_t bid, int32_t lx, int32_t ly, int32_t lz);
void     set_block_body(uint16_t bid, int32_t lx, int32_t ly, int32_t lz, uint16_t cell);
float    get_world_friction(int32_t wx, int32_t wy, int32_t wz);
void     on_world_impact(int32_t wx, int32_t wy, int32_t wz, float kinetic_energy);
uint16_t find_blk_by_name(const char *nm);
void     upload_procedural_block(uint32_t layer, uint8_t r0, uint8_t g0, uint8_t b0, int var);
void     resynth_all_tool_icons(void);

uint8_t  get_shape_conn4(int32_t wx, int32_t wy, int32_t wz, uint8_t shape_kind);
uint8_t  get_stair_corner(int32_t wx, int32_t wy, int32_t wz, uint8_t meta);
int      world_box_collides_shape(float cx, float by, float cz, float hw, float h,
                                  int32_t out_hit[3], float *out_top_y);

void     enqueue_grav_check(int32_t wx, int32_t wy, int32_t wz, uint8_t delay);
uint8_t  vf_get_flora_light(int32_t wx, int32_t wy, int32_t wz);
int      is_farmland_hydrated(int32_t fx, int32_t fy, int32_t fz);
void     update_farmland_moisture_area(int32_t wx, int32_t wy, int32_t wz);
void     step_flora_simulation(void);
uint32_t build_flora_instances(vf_flora_inst_t *out, uint32_t max_cnts, const float cam[3]);
void     step_gravity_queue(void);
void     step_fluids(uint32_t target_type);

uint8_t  chest_is_lid_promoted(int32_t wx, int32_t wy, int32_t wz);
void     chest_cancel_anim_at(int32_t wx, int32_t wy, int32_t wz);
void     chest_promote_lid(int32_t wx, int32_t wy, int32_t wz, uint8_t facing, uint8_t conn4,
                           uint16_t lid_tex, uint16_t latch_tex, float target_angle,
                           uint8_t render_mode, int8_t pdx, int8_t pdz);
void     step_chest_anims(float dt);
void     cont_wake_nearby_hoppers(int32_t wx, int32_t wy, int32_t wz);
void     cont_on_mutated(uint16_t cid);
int      cont_try_hopper_pickup_item(int32_t wx, int32_t wy, int32_t wz,
                                     uint16_t item_id, uint8_t count, uint8_t flags, uint8_t *out_left);
void     step_containers(void);

uint8_t  inv_try_add_item(uint16_t item_id, uint8_t amount);
void     inv_add_item(uint16_t item_id, uint8_t amount);
void     drop_items_world(uint16_t item_id, uint8_t count);
uint8_t  get_item_stack_shift(uint16_t item_id);

#endif /* VF_WORLD_INTERNAL_H */
