#ifndef VF_STONE_WORLD_H
#define VF_STONE_WORLD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow Pure C11 DOD Engine (Stage 2 — Bitmask + Palette + AVX1 Physics)
 * - 1-bit world occupancy grid (512B/section) + 2/4/16-bit block palette
 * - Binary Greedy Meshing (w x h up to 16x16) for ALL mixed/built sections
 * - 6-plane Frustum Culling before Indirect Draw
 * - Universal AoSoA<8> AVX1 Physics Pool (Swept AABB 60 TPS)
 * - 48-byte flat vf_block_def_t registry (zero branchy OOP in hot loops)
 * ============================================================================ */

#define VF_MAX_BLOCK_DEFS 4096u

enum {
    VF_ST_AIR    = 0,
    VF_ST_DIRT   = 1,
    VF_ST_COBBLE = 2,
    VF_ST_STONE  = 3,
    VF_ST_SAND   = 4,
    VF_ST_TORCH  = 5,
    VF_ST_COUNT  = 6
};

enum {
    VF_BLK_F_SOLID         = 1u << 0,  /* Collides in occ_mask & raycast */
    VF_BLK_F_OPAQUE        = 1u << 1,  /* Culls neighbor voxel faces in greedy mesher */
    VF_BLK_F_GRAVITY       = 1u << 2,  /* Sets grav_mask bit (falls when unsupported) */
    VF_BLK_F_NEEDS_SUPPORT = 1u << 3,  /* Sets support_mask bit (pops when support broken) */
    VF_BLK_F_EMITS_LIGHT   = 1u << 4,  /* Emits VF_LIGHT_POINT */
    VF_BLK_F_CUSTOM_MODEL  = 1u << 5,  /* Rendered via custom/dynamic instance, not full cube */
    VF_BLK_F_TINT_BIOME    = 1u << 6,  /* Multiplies faces in tint_face_mask by biome color */
    VF_BLK_F_FLUID         = 1u << 7,  /* Translucent fluid pass + tick wave 1..8 */
    VF_BLK_F_SHADOW_OPAQUE = 1u << 8,  /* Blocks sunlight/torch 3D DDA shadow rays */
    VF_BLK_F_REQUIRES_TOOL = 1u << 9,  /* Drops nothing in survival without matching tool/tier */
    VF_BLK_F_METALLIC      = 1u << 10, /* Metallic PBR response for HDR Specular */
    VF_BLK_F_OXIDIZES      = 1u << 11  /* Random tick transitions to next_state_id */
};

enum {
    VF_TOOL_NONE    = 0u,
    VF_TOOL_PICKAXE = 1u << 0,
    VF_TOOL_AXE     = 1u << 1,
    VF_TOOL_SHOVEL  = 1u << 2,
    VF_TOOL_HOE     = 1u << 3,
    VF_TOOL_SHEARS  = 1u << 4,
    VF_TOOL_SWORD   = 1u << 5,
    VF_TOOL_BRUSH   = 1u << 5
};

enum {
    VF_ORIENT_NONE   = 0u,
    VF_ORIENT_AXIS   = 1u, /* 3 states: +0=Y, +1=X, +2=Z (logs, pillars, basalt) */
    VF_ORIENT_HORIZ4 = 2u, /* 4 states: N, S, E, W */
    VF_ORIENT_ALL6   = 3u  /* 6 states: N, S, E, W, U, D */
};

enum {
    VF_SOUND_STONE  = 0u,
    VF_SOUND_DIRT   = 1u,
    VF_SOUND_GRASS  = 2u,
    VF_SOUND_WOOD   = 3u,
    VF_SOUND_SAND   = 4u,
    VF_SOUND_GRAVEL = 5u,
    VF_SOUND_METAL  = 6u,
    VF_SOUND_GLASS  = 7u,
    VF_SOUND_WOOL   = 8u,
    VF_SOUND_SNOW   = 9u,
    VF_SOUND_SLIME  = 10u,
    VF_SOUND_NETHER = 11u,
    VF_SOUND_COPPER = 12u,
    VF_SOUND_AMETHYST = 13u,
    VF_SOUND_MOSS   = 14u,
    VF_SOUND_DEEPSLATE = 15u
};

enum {
    VF_CAT_AIR      = 0u,
    VF_CAT_CUBE     = 1u,
    VF_CAT_GRAVITY  = 2u,
    VF_CAT_SHAPE    = 3u,
    VF_CAT_CONTAINER = 4u,
    VF_CAT_FLORA    = 5u,
    VF_CAT_LIGHT    = 6u,
    VF_CAT_FLUID    = 7u,
    VF_CAT_REDSTONE = 8u,
    VF_CAT_TOOL     = 9u
};

typedef struct vf_block_def {
    uint16_t tex_faces[6];   /* 0:+Z, 1:-Z, 2:+X, 3:-X, 4:+Y(top), 5:-Y(bot) */
    uint16_t hardness_ticks; /* Break time in 60 TPS ticks (0xFFFF = unbreakable) */
    uint16_t blast_res;      /* Blast resistance * 10 */
    uint16_t drop_item_id;   /* Dropped item ID in survival (0 = none) */
    uint16_t next_state_id;  /* Oxidation / ageing next state (0 = none) */
    uint16_t prev_state_id;  /* Axe strip / scrape prev state (0 = none) */
    uint16_t base_block_id;  /* Canonical base block ID for multi-state variants */
    uint8_t  tool_mask;      /* VF_TOOL_* preferred tool bitmask */
    uint8_t  min_tier;       /* 0=hand, 1=wood, 2=stone, 3=iron, 4=diamond, 5=netherite */
    uint8_t  drop_min;       /* Minimum drop count */
    uint8_t  drop_max;       /* Maximum drop count */
    uint8_t  light_rgb[3];   /* Emitted RGB (0..255) */
    uint8_t  light_radius;   /* Attenuation radius in blocks */
    uint8_t  friction_q8;    /* Surface friction * 255 (e.g. 217 = 0.85, ice = 40) */
    uint8_t  roughness_q8;   /* PBR roughness * 255 (stone ~220, metal ~45, ice ~35) */
    uint8_t  tint_face_mask; /* 6-bit mask of faces multiplied by biome tint */
    uint8_t  sound_group;    /* VF_SOUND_* */
    uint8_t  orient_mode;    /* VF_ORIENT_* */
    uint8_t  category;       /* VF_CAT_* */
    uint16_t max_stack_shift; /* Power-of-2 stack cap: 1<<shift (0=1, 4=16, 6=64) */
    uint32_t flags;          /* VF_BLK_F_* bitflags */
    uint32_t ssot_flags;     /* byte0=light_profile, byte1=ui_box_mode, byte2=tex_meta_flags (compatible with 0u pad init) */
} vf_block_def_t;

#define VF_BLK_LIGHT_PROF(d)  ((uint8_t)((d)->ssot_flags & 0xFFu))
#define VF_BLK_UI_BOX_MODE(d) ((uint8_t)(((d)->ssot_flags >> 8u) & 0xFFu))
#define VF_BLK_TEX_META(d)    ((uint8_t)(((d)->ssot_flags >> 16u) & 0xFFu))
#define VF_BLK_PACK_SSOT(lp, um, tm) \
    (((uint32_t)(lp) & 0xFFu) | (((uint32_t)(um) & 0xFFu) << 8u) | (((uint32_t)(tm) & 0xFFu) << 16u))

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(vf_block_def_t) == 48, "vf_block_def_t must be 48 bytes");
#endif

const vf_block_def_t *vf_stone_get_block_def(uint16_t blk_id);
int         vf_stone_get_block_count(void);
const char *vf_stone_get_block_name(uint16_t blk_id);
int         vf_stone_get_pantry_tex_count(void);
const char *vf_stone_get_pantry_tex_path(int idx);
void        vf_stone_build_tex_meta(uint32_t out_meta[2048]);
void        vf_stone_sync_tex_meta(void);

void vf_stone_init(uint16_t dirt_tex, uint16_t cobble_tex, uint16_t stone_tex, const char *save_path);
void vf_stone_set_destroy_stages(const int32_t stages10[10]);
void vf_stone_set_extra_tex(uint16_t sand_tex, uint16_t torch_tex);
void vf_stone_save(void);
void vf_stone_step(float frame_dt, float fwd, float strafe, int jump_up, int down, int fast,
                   int toggle_fly, float yaw_deg, float pitch_deg, int render_dist_chunks);
void vf_stone_break(void);
void vf_stone_mine_hold(int lmb_down, float dt);
void vf_stone_place(void);
void vf_stone_pick_block(void);
void vf_stone_throw_item(float yaw_deg, float pitch_deg);
void vf_stone_select(int slot_1_to_9);

typedef struct vf_inv_slot {
    uint16_t item_id; /* 0 = empty, 1 = DIRT, 2 = COBBLE, 3 = STONE ... */
    uint8_t  count;   /* 0..64 */
    uint8_t  flags;
} vf_inv_slot_t;

void vf_stone_inv_get_all(vf_inv_slot_t out36[36], vf_inv_slot_t *out_cursor);
void vf_stone_inv_click(int slot_idx, int right_click);
void vf_stone_inv_creative_click(uint16_t item_id, int shift_down, int rmb_click);
void vf_stone_inv_clear_cursor(void);
void vf_stone_inv_clear_all(void);
void vf_stone_inv_handle_input(int hovered_slot, int inside_panel,
                               int lmb_down, int rmb_down,
                               int shift_down, int ctrl_down,
                               int q_edge, int key_1to9, float dt);
void vf_stone_scroll_slot(int delta);
void vf_stone_cycle_slot_block(int delta);

/* 4/20 CONTAINER UI & interaction bridge */
typedef struct vf_open_cont_info {
    int      active;
    uint8_t  type;
    uint8_t  slot_count;
    uint16_t furn_burn;
    uint16_t furn_burn_max;
    uint16_t furn_cook;
    uint16_t furn_cook_max;
    uint16_t cut_outputs[8];
    uint8_t  cut_count;
    char     title[48];
} vf_open_cont_info_t;

int  vf_stone_has_open_container(void);
void vf_stone_close_container(void);
void vf_stone_get_open_cont_info(vf_open_cont_info_t *out_info, vf_inv_slot_t *out_slots, int max_slots);
void vf_stone_cont_click(int cont_slot_idx, int right_click, int shift_down);
void vf_stone_cont_cut_click(int variant_idx);
void vf_stone_cont_fire_dispenser(void);

int  vf_stone_get_selected(void);
void vf_stone_draw(int fb_w, int fb_h, float yaw_deg, float pitch_deg, int render_dist_chunks);
void vf_stone_get_pos(float out3[3]);
int  vf_stone_get_sec_count(void);
int  vf_stone_is_gl_ok(void);
int  vf_stone_is_flying(void);
void vf_stone_toggle_creative(void);
int  vf_stone_is_creative(void);
int   vf_stone_get_dyn_light_shift(void);
void  vf_stone_set_dyn_light_shift(int shift);
float vf_stone_get_mine_progress(void);
void  vf_stone_drop_all_blocks_burst(void);
int  vf_stone_get_body_count(void);
float vf_stone_get_durability(void);

/* 9/20 TOOL_HARVEST — Alloy Tools & 1-Byte Block Harvest Table */
void     vf_stone_upload_tool_template(int tool_class, int mat_slot, const uint8_t *rgba16);
uint8_t  vf_stone_forge_tool(int tool_class, const uint16_t ores[8]);
int      vf_stone_forge_tool_to_inv(int tool_class, const uint16_t ores[8]);
uint16_t vf_stone_get_tool_tex(uint16_t item_id, uint8_t flags);
int      vf_stone_get_tool_dura(uint16_t item_id, uint8_t flags, uint32_t *out_cur, uint32_t *out_max);
void     vf_stone_get_tool_label(uint16_t item_id, uint8_t flags, char *out_buf, int buf_sz);
uint8_t  vf_stone_get_block_harvest(uint16_t blk_id);
int      vf_stone_is_tool_item(uint16_t item_id);

/* 8B/20 REDSTONE — Babbage Analytical Drum & Punch-Card UI Bridge */
int   vf_stone_get_open_drum(void);
void  vf_stone_close_drum(void);
int   vf_stone_drum_get_state(int drum_idx, uint8_t *out_pc, uint8_t *out_wait, uint8_t *out_wfe,
                              uint8_t *out_paused, uint8_t *out_card_id,
                              uint8_t out_regs8[8], uint8_t out_in6[6], uint8_t out_out6[6]);
int   vf_stone_drum_get_code(int drum_idx, uint16_t out_code64[64], char out_label[16]);
void  vf_stone_drum_ui_action(int drum_idx, int action, int arg0, int arg1);
int   vf_stone_get_look_rs_hud(char *out_buf, int cap);

/* Real Sun (40m day / 20m night C^inf smooth) & Decoupled Moon controls */
void  vf_stone_upload_sky_textures(const uint8_t *sun_rgba32, const uint8_t *moon_rgba32);
void  vf_stone_set_time_u(float u);
float vf_stone_get_time_u(void);
void  vf_stone_set_time_scale(float scale);
float vf_stone_get_time_scale(void);
void  vf_stone_get_sky_clear(float out3[3]);
void  vf_stone_set_blur(float amount);

#ifdef __cplusplus
}
#endif

#endif /* VF_STONE_WORLD_H */
