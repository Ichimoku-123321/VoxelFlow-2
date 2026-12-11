#ifndef VF_NET_H
#define VF_NET_H

#include "vf_combat.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Compact Bit-Packed Netcode & Time-Shift Controller (20 TPS Minecraft Sync)
 * 16 bytes per player input packet + server rewind & real-time time-scale.
 * ============================================================================ */

#pragma pack(push, 1)
typedef struct vf_net_input_packet {
    uint32_t entity_id;     /* 4B: Dense handle in AoSoA */
    uint32_t client_tick;   /* 4B: Client tick for Server Rewind */
    uint16_t flags_low;     /* 2B: BLOCKING, SPRINTING, WALKING, CROUCH_C, FALL_QTE, INSURED_ATK */
    uint8_t  move_dir;      /* 1B: VF_DIR_* (0..8) */
    uint8_t  block_sector;  /* 1B: 0..7 quantized mouse sector */
    int16_t  q_xyz[3];      /* 6B: Snapped unit quat xyz * 32767 (qw reconstructed from sign) */
    uint8_t  action_bits;   /* 1B: bit0=LMB attack, bit1=RMB block, bit2=QTE_C */
    uint8_t  _pad;
} vf_net_input_packet_t;    /* 20 bytes total on wire */
#pragma pack(pop)

typedef struct vf_net_clock {
    float    base_tps;         /* 20.0f (Minecraft native) */
    float    time_scale;       /* 1.0f = normal, <1.0 = slow-mo, >1.0 = fast-forward */
    uint32_t max_rewind_ticks; /* Clamped to VF_HISTORY_TICKS - 1 (e.g. 10 ticks = 500ms) */
} vf_net_clock_t;

void vf_net_clock_init(vf_net_clock_t *clk, float base_tps, uint32_t max_rewind_ms);
void vf_net_clock_set_timescale(vf_net_clock_t *clk, float scale);

/* Apply incoming bit-packed client packet to AoSoA entity state */
int vf_net_apply_input(vf_combat_world_t *world, const vf_net_input_packet_t *pkt);

/* Step world using clock time_scale (dt = (1.0f / base_tps) * time_scale) */
void vf_net_tick(vf_combat_world_t *world, const vf_net_clock_t *clk);

/* Compute safe clamped rewind tick for lag compensation */
uint32_t vf_net_safe_rewind_tick(const vf_combat_world_t *world,
                                 const vf_net_clock_t *clk,
                                 uint32_t client_tick);

#ifdef __cplusplus
}
#endif

#endif /* VF_NET_H */
