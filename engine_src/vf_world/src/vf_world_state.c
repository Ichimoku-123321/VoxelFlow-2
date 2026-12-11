#include "vf_world_internal.h"

/* Layer-1 owned session state, SSOT redstone metadata & upward hook dispatch table */
vf_world_hooks_t g_vf_hooks;

uint16_t g_rs_rt_start = 0u;
int      g_open_drum = -1;
int      g_bb_tex_uploaded = 0;

const vf_rs_rt_spec_t VF_RS_RT_SPECS[VF_RS_RT_COUNT] = {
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
    { "daylight_detector",    1316u, 1316u, VF_RS_KIND_DAYLIGHT,      1u },
    { "target",               1317u, 1317u, VF_RS_KIND_TARGET,        1u },
    { "tripwire_hook",        1318u, 1318u, VF_RS_KIND_TRIPWIRE,      0u },
    { "redstone_bus",         VF_RS8B_TEX_BUS_OFF,  VF_RS8B_TEX_BUS_ON,   VF_RS_KIND_BUS,  0u },
    { "redstone_mux",         VF_RS8B_TEX_MUX,      VF_RS8B_TEX_MUX,      VF_RS_KIND_MUX,  0u },
    { "redstone_reg",         VF_RS8B_TEX_REG,      VF_RS8B_TEX_REG,      VF_RS_KIND_REG,  0u },
    { "redstone_alu",         VF_RS8B_TEX_ALU_BASE, VF_RS8B_TEX_ALU_BASE, VF_RS_KIND_ALU,  0u },
    { "babbage_drum",         VF_RS8B_TEX_DRUM_SIDE,VF_RS8B_TEX_DRUM_TOP, VF_RS_KIND_DRUM, 1u },
    { "punch_card",           VF_RS8B_TEX_PUNCHCARD,VF_RS8B_TEX_PUNCHCARD,VF_RS_KIND_NONE,   0u },
    { "subspace_anchor",      VF_RS8B_TEX_ANCHOR,   VF_RS8B_TEX_ANCHOR,   VF_RS_KIND_ANCHOR, 1u },
    { "hinge_360",            VF_RS8B_TEX_HINGE,    VF_RS8B_TEX_HINGE,    VF_RS_KIND_HINGE,  1u }
};

dmg_slot_t    g_dmg_hp[SP_DMG_CAP];
int32_t       g_destroy_tex[10] = { -1,-1,-1,-1,-1,-1,-1,-1,-1,-1 };

float         g_accum = 0.0f;
int           g_prev_jump_tick = 0;
uint32_t      g_space_tap_ticks = 0;
uint64_t      g_world_tick = 0;
float         g_time_u = 0.0f;
float         g_time_scale = 1.0f;
double        g_moon_sec = 0.0;
float         g_sky_clear[3] = { 0.48f, 0.70f, 0.96f };
float         g_blur_amount = 0.0f;
int           g_selected = 0;
int           g_creative_mode = 0;
float         g_mine_prog_ui = 0.0f;
vf_inv_slot_t g_inv[36];
vf_inv_slot_t g_inv_cursor;
int           g_hit_valid = 0;
int32_t       g_hit_x = 0, g_hit_y = 0, g_hit_z = 0;
int32_t       g_hit_nx = 0, g_hit_ny = 0, g_hit_nz = 0;
float         g_hit_fx = 0.0f, g_hit_fy = 0.0f, g_hit_fz = 0.0f;
float         g_cam_step_offset = 0.0f;
int           g_player_sneaking = 0;
float         g_last_yaw = 0.0f, g_last_pitch = 0.0f;

void vf_stone_set_destroy_stages(const int32_t stages10[10]) {
    if (!stages10) return;
    for (int i = 0; i < 10; ++i) g_destroy_tex[i] = stages10[i];
}

/* Layer-1 owned state getters/setters */
void  vf_stone_toggle_creative(void){ g_creative_mode = !g_creative_mode; }
int   vf_stone_is_creative(void)    { return g_creative_mode; }
int   vf_stone_get_dyn_light_shift(void) { return g_dyn_light_shift; }
void  vf_stone_set_dyn_light_shift(int shift) { g_dyn_light_shift = (shift < 2) ? 2 : ((shift > 7) ? 7 : shift); }
float vf_stone_get_mine_progress(void) { return g_mine_prog_ui; }
