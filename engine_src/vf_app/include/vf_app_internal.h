#ifndef VF_APP_INTERNAL_H
#define VF_APP_INTERNAL_H

#include "vf_render_internal.h"
#include "vf_cmd.h"

/* L5 owned persistence tags & app orchestrators */
#define STONE_SAVE_MAGIC_V1 0x56465331u /* 'VFS1' */
#define STONE_SAVE_MAGIC    0x56465332u /* 'VFS2' */
#define VF_TAG_RDST         0x54534452u /* 'RDST' */
#define VF_TAG_BABB         0x42424142u /* 'BABB' */
#define VF_TAG_FLUD         0x44554C46u /* 'FLUD' */
#define VF_TAG_TOOL         0x4C4F4F54u /* 'TOOL' */

void vf_app_register_hooks(void);
void load_world_file(void);


int vf_app_try_use_rmb(void);
extern uint8_t g_helm_lmb;
extern uint8_t g_helm_rmb_ticks;
void vf_cmd_reset_palette(void);
int  vf_cmd_parse_line_depth(const char *line, int depth);
int  vf_cmd_exec_file_depth(const char *path, int depth);


typedef struct vf_save_plyr_chunk {
    float         px, py, pz;
    int32_t       sel32;
    vf_inv_slot_t inv[36];
} vf_save_plyr_chunk_t;

typedef struct vf_save_cont_rec {
    uint16_t old_id, partner_id;
    uint16_t burn, burn_max, cook, cooldown;
    int32_t  wx, wy, wz;
    uint8_t  type, slot_count, flags, pad;
} vf_save_cont_rec_t;

typedef struct vf_save_rdst_rec {
    int32_t  wx, wy, wz;
    uint8_t  kind, facing, param, state;
    uint8_t  conn_mask, mirror, prev_clk, drum_id;
} vf_save_rdst_rec_t;

#endif /* VF_APP_INTERNAL_H */
