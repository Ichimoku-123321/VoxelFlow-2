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

#endif /* VF_APP_INTERNAL_H */
