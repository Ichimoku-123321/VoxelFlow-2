#ifndef VF_REDSTONE_INTERNAL_H
#define VF_REDSTONE_INTERNAL_H

#include "vf_world_internal.h"
#include "vf_redstone.h"
#include "vf_babbage.h"

/* L2 owned redstone & Babbage VM state */
extern vf_rs_world_t       g_rs;
extern vf_punchcard_pool_t g_bb_cards;
extern vf_drum_pool_t      g_bb_drums;
extern uint16_t            g_seated_helm_nid;

void bb_ensure_procedural_textures(void);
void rs_sync_block_at_body(uint16_t body_id, int32_t wx, int32_t wy, int32_t wz, uint16_t cell);
void rs_sync_block_at(int32_t wx, int32_t wy, int32_t wz, uint16_t cell);
void rs_step_world(void);

#endif /* VF_REDSTONE_INTERNAL_H */
