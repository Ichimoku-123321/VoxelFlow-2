#ifndef VF_SSOT_IDS_H
#define VF_SSOT_IDS_H

/* L0 Zero-Dependency Compile-Time SSOT IDs & Bit Masks */

/* GPU Texture Metadata SSBO (binding 13) */
#define VF_TEX_META_LAYERS             2048u
#define VF_TEX_META_PROF_MASK          0x07u
#define VF_TEX_META_SELECTIVE_EMISSIVE (1u << 3u)
#define VF_TEX_META_UV_CROP_SHIFT      4u
#define VF_TEX_META_UV_CROP_MASK       (3u << 4u)
#define VF_TEX_META_UV_TORCH           (1u << 4u)
#define VF_TEX_META_UV_LANTERN         (2u << 4u)
#define VF_TEX_META_UV_CANDLE          (3u << 4u)
#define VF_TEX_META_IS_LAVA            (1u << 6u)

/* Redstone node kind IDs (shared by block registry & redstone solver) */
enum {
    VF_RS_KIND_NONE       = 0u,
    VF_RS_KIND_WIRE       = 1u,
    VF_RS_KIND_BLOCK      = 2u,
    VF_RS_KIND_TORCH      = 3u,
    VF_RS_KIND_REPEATER   = 4u,
    VF_RS_KIND_COMPARATOR = 5u,
    VF_RS_KIND_LEVER      = 6u,
    VF_RS_KIND_BUTTON     = 7u,
    VF_RS_KIND_PLATE      = 8u,
    VF_RS_KIND_OBSERVER   = 9u,
    VF_RS_KIND_DAYLIGHT   = 15u,
    VF_RS_KIND_TARGET     = 16u,
    VF_RS_KIND_TRIPWIRE   = 17u,
    VF_RS_KIND_BUS        = 20u,
    VF_RS_KIND_MUX        = 21u,
    VF_RS_KIND_REG        = 22u,
    VF_RS_KIND_ALU        = 23u,
    VF_RS_KIND_DRUM       = 24u,
    VF_RS_KIND_ANCHOR     = 25u,
    VF_RS_KIND_HINGE      = 26u,
    VF_RS_KIND_HELM       = 27u,
    VF_RS_KIND_IMU        = 28u,
    VF_RS_KIND_SLIDER     = 29u,
    VF_RS_KIND_COUPLER    = 30u,
    VF_RS_KIND_PROPELLER  = 31u,
    VF_RS_KIND_BALLOON    = 32u
};

/* Redstone / Babbage / 8D-1 / 8D-2 runtime registry & procedural texture layer IDs */
#define VF_RS_RT_COUNT        28u
#define VF_RS_PUNCHCARD_IDX   19u
#define VF_RS8B_TEX_BASE      1336u
#define VF_RS8B_TEX_BUS_OFF   1336u
#define VF_RS8B_TEX_BUS_ON    1337u
#define VF_RS8B_TEX_MUX       1338u
#define VF_RS8B_TEX_REG       1339u
#define VF_RS8B_TEX_DRUM_SIDE 1340u
#define VF_RS8B_TEX_DRUM_TOP  1341u
#define VF_RS8B_TEX_PUNCHCARD 1342u
#define VF_RS8B_TEX_ALU_BASE  1344u /* 1344..1351: 8 ALU modes (+ - & | ^ < > =) */
#define VF_RS8B_TEX_ANCHOR    1352u
#define VF_RS8B_TEX_HINGE     1353u
#define VF_RS8B_TEX_HELM      1354u
#define VF_RS8B_TEX_IMU       1355u
#define VF_RS8B_TEX_SLIDER    1356u
#define VF_RS8B_TEX_COUPLER   1357u
#define VF_RS8B_TEX_PROPELLER 1358u
#define VF_RS8B_TEX_BALLOON   1359u

/* Moved from vf_render.h */
enum {
    VF_LIGHT_PROF_STD             = 0u,
    VF_LIGHT_PROF_METAL           = 1u,
    VF_LIGHT_PROF_SOFT_WRAP       = 2u,
    VF_LIGHT_PROF_EMISSIVE_SOFT   = 3u,
    VF_LIGHT_PROF_EMISSIVE_BRIGHT = 4u
};
enum {
    VF_UIMODE_ICON    = 0u,
    VF_UIMODE_BLOCK3D = 1u,
    VF_UIMODE_SLAB3D  = 2u,
    VF_UIMODE_PLATE3D = 3u
};

#endif /* VF_SSOT_IDS_H */
