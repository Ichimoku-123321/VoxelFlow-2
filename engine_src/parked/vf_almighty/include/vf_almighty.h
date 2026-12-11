#ifndef VF_ALMIGHTY_H
#define VF_ALMIGHTY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow "Almighty" (A-Life Macro Director) — Pure C11 AoSoA<8>
 * - 64x64 macro cells (4096 cells = 512 AoSoA<8> tiles, 1 cell = 25 chunks)
 * - Branchless 2D cellular automaton (ocean = 0 multiplication, no branches)
 * - O(N) Squad center-of-mass "Prime" (0..100%) + KPI aggregation
 * - Dynamic AI reaction_ticks, loot/breakage levers, lightning & faction clash
 * ============================================================================ */

#define VF_MACRO_W          64u
#define VF_MACRO_H          64u
#define VF_MACRO_CELLS      (VF_MACRO_W * VF_MACRO_H)   /* 4096 */
#define VF_MACRO_TILES      (VF_MACRO_CELLS >> 3)       /* 512 AoSoA<8> tiles */
#define VF_MAX_SQUAD        32u

enum {
    VF_FAC_NONE     = 0,
    VF_FAC_INFECTED = 1,
    VF_FAC_DEMON    = 2,
    VF_FAC_FAUNA    = 3
};

typedef struct vf_macro_tile {
    _Alignas(32) float   horde_count[8];
    _Alignas(32) float   nest_power[8];
    _Alignas(32) float   noise_heat[8];   /* Create factory & airship noise */
    _Alignas(32) float   walkable[8];     /* 1.0f = land, 0.0f = ocean (branchless mask) */
    uint8_t              faction_id[8];   /* VF_FAC_* */
    uint8_t              _pad[24];
} vf_macro_tile_t;

typedef struct vf_squad_telemetry {
    float    pos_x[VF_MAX_SQUAD];
    float    pos_z[VF_MAX_SQUAD];
    float    player_kpi[VF_MAX_SQUAD];   /* Individual efficiency/power score */
    float    prime_pct[VF_MAX_SQUAD];    /* Output: 0..100% based on distance to center */
    uint32_t count;

    /* Computed center of mass */
    float    center_x;
    float    center_z;

    /* Almighty output levers */
    float    total_squad_power;
    float    tension;                    /* 0.0 .. 1.0 */
    uint8_t  ai_reaction_ticks;          /* Dynamic AI lag (10 = slow .. 1 = godlike) */
    float    loot_mult;                  /* 0.35 .. 1.50 */
    float    gear_break_chance;          /* 0.001 .. 0.15 */

    /* Targeted lightning / anomaly strike */
    int      lightning_pending;
    uint32_t lightning_cell_x;
    uint32_t lightning_cell_z;
} vf_squad_telemetry_t;

typedef struct vf_almighty_world {
    vf_macro_tile_t      tiles[VF_MACRO_TILES];
    vf_macro_tile_t      scratch[VF_MACRO_TILES]; /* Double-buffered CA step */
    vf_squad_telemetry_t squad;
    uint32_t             macro_tick;
    uint32_t             rng_state;
} vf_almighty_world_t;

void vf_almighty_init(vf_almighty_world_t *aw, uint32_t seed);

/* Helper to set a macro cell (cx, cz in 0..63) */
void vf_almighty_set_cell(vf_almighty_world_t *aw, uint32_t cx, uint32_t cz,
                          uint8_t faction_id, float horde, float nest,
                          float noise, int is_land);

void vf_almighty_get_cell(const vf_almighty_world_t *aw, uint32_t cx, uint32_t cz,
                          uint8_t *out_fac, float *out_horde);

/* O(N) Squad Prime (0..100%) + KPI aggregation -> updates Almighty levers */
void vf_almighty_update_squad(vf_almighty_world_t *aw);

/* Branchless 2D Cellular Automaton step (intended every 120s in-game) */
void vf_almighty_step_automaton(vf_almighty_world_t *aw);

#ifdef __cplusplus
}
#endif

#endif /* VF_ALMIGHTY_H */
