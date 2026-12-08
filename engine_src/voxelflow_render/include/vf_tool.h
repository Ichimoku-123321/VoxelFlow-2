#ifndef VF_TOOL_H
#define VF_TOOL_H

#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * 9/20 TOOL_HARVEST — Pure C11 DOD Alloy Tools & 1-Byte Block Harvest Table
 *  - Everything in powers of 2: 8 ores (1<<3), 4 alloy classes (1<<2),
 *    256 alloy budget (1<<8), 256-slot SoA forged tool pool (1<<8).
 *  - Zero combat damage to mobs (tools are strictly for harvesting).
 *  - Zero if/else in hot harvest/alloy stat evaluation.
 * ============================================================================ */

#define VF_TOOL_ORE_COUNT     8u     /* 1 << 3 */
#define VF_TOOL_BUDGET        256u   /* 1 << 8 */
#define VF_TOOL_CLASS_COUNT   4u     /* 1 << 2: Pickaxe, Axe, Shovel, Hoe */
#define VF_TOOL_POOL_CAP      256u   /* 1 << 8: IDs 1..255 (fits in vf_inv_slot_t.flags) */
#define VF_TOOL_TEX_BASE      1280u  /* Static base icons: 1280..1286 (4 wood + 3 util) */
#define VF_TOOL_DYN_TEX_BASE  1536u  /* Dynamic forged tool layers: 1536..1791 (256 layers) */

enum {
    VF_TORE_IRON        = 0u, /* Block damage (normal) + REQ_IRON penetration */
    VF_TORE_DIAMOND     = 1u, /* Block breaking speed */
    VF_TORE_NETHERITE   = 2u, /* Flat durability + fireproof, cuts all other stats */
    VF_TORE_STONE       = 3u, /* Durability multiplier 1.0..5.0x (raw_dura = 0) */
    VF_TORE_SILVER      = 4u, /* Block damage (special) + REQ_SILVER penetration */
    VF_TORE_GOLD        = 5u, /* Magic / artifact power */
    VF_TORE_LAPIS       = 6u, /* Mana efficiency */
    VF_TORE_INDIGOSTONE = 7u  /* 8th ore: placeholder = 1 (not 0) */
};

enum {
    VF_TCLASS_PICKAXE = 0u,
    VF_TCLASS_AXE     = 1u,
    VF_TCLASS_SHOVEL  = 2u,
    VF_TCLASS_HOE     = 3u
};

/* Unified 1-byte (8-bit) block harvest entry:
 *   bits 0..3 : 4 base tool classes (PICKAXE, AXE, SHOVEL, HOE)
 *   bit  4    : SHEARS (leaves, wool, grass, vines, cobweb)
 *   bit  5    : BRUSH  (sand, gravel, suspicious blocks / reserved)
 *   bit  6    : REQ_IRON   (1/0 — requires Iron penetration)
 *   bit  7    : REQ_SILVER (1/0 — requires Silver penetration)
 */
enum {
    VF_HARV_PICKAXE    = 1u << 0,
    VF_HARV_AXE        = 1u << 1,
    VF_HARV_SHOVEL     = 1u << 2,
    VF_HARV_HOE        = 1u << 3,
    VF_HARV_SHEARS     = 1u << 4,
    VF_HARV_BRUSH      = 1u << 5,
    VF_HARV_REQ_IRON   = 1u << 6,
    VF_HARV_REQ_SILVER = 1u << 7
};

/* Wooden frame starting constants (not part of the 8-ore table) */
#define VF_WOOD_BASE_DURA   64.0f
#define VF_WOOD_BASE_POWER  1.0f
#define VF_WOOD_BASE_SPEED  1.0f
#define VF_ORE_TIER_THRESH  16u  /* >= 16/256 (~6.25%) unlocks REQ_IRON / REQ_SILVER bit */

typedef struct vf_tool_stats {
    uint32_t max_durability;
    float    raw_dura;
    float    stone_mult;
    float    iron_power;
    float    silver_power;
    float    speed_mult;
    float    artifact_power;
    float    mana_eff;
    uint8_t  ore_mask;      /* Bits 6..7: VF_HARV_REQ_IRON | VF_HARV_REQ_SILVER */
    uint8_t  fireproof;     /* 1 if Netherite >= 16 */
    uint8_t  indigo_val;    /* Always 1 (not 0) */
    uint8_t  _pad;
} vf_tool_stats_t;

/* Pure branchless alloy stat computation */
static inline void vf_tool_compute_stats(const uint16_t raw_ores[VF_TOOL_ORE_COUNT],
                                         vf_tool_stats_t *out)
{
    uint16_t c[VF_TOOL_ORE_COUNT];
    uint32_t rem = VF_TOOL_BUDGET;
    for (uint32_t i = 0u; i < VF_TOOL_ORE_COUNT; ++i) {
        uint32_t v = raw_ores[i];
        uint32_t over = (v > rem);
        uint32_t take = over ? rem : v;
        c[i] = (uint16_t)take;
        rem -= take;
    }

    const float inv256 = 1.0f / 256.0f;
    float w_iron   = (float)c[VF_TORE_IRON]      * inv256;
    float w_diam   = (float)c[VF_TORE_DIAMOND]   * inv256;
    float w_neth   = (float)c[VF_TORE_NETHERITE] * inv256;
    float w_stone  = (float)c[VF_TORE_STONE]     * inv256;
    float w_silver = (float)c[VF_TORE_SILVER]    * inv256;
    float w_gold   = (float)c[VF_TORE_GOLD]      * inv256;
    float w_lapis  = (float)c[VF_TORE_LAPIS]     * inv256;

    /* Netherite gives massive flat durability + fireproof, cuts all other stats */
    float neth_pen = 1.0f - 0.65f * w_neth;

    /* Stone adds 0 flat durability, multiplies (wood_base + metals) up to x5 */
    float raw_dura = VF_WOOD_BASE_DURA
                   + 192.0f  * w_iron
                   + 256.0f  * w_diam
                   + 4096.0f * w_neth
                   + 128.0f  * w_silver
                   + 64.0f   * w_gold
                   + 64.0f   * w_lapis;
    float stone_mult = 1.0f + 4.0f * w_stone;
    uint32_t max_dura = (uint32_t)(raw_dura * stone_mult + 0.5f);
    if (max_dura < 1u) max_dura = 1u;

    out->raw_dura       = raw_dura;
    out->stone_mult     = stone_mult;
    out->max_durability = max_dura;
    out->iron_power     = (VF_WOOD_BASE_POWER + 7.0f * w_iron)   * neth_pen;
    out->silver_power   = (VF_WOOD_BASE_POWER + 7.0f * w_silver) * neth_pen;
    out->speed_mult     = (VF_WOOD_BASE_SPEED + 9.0f * w_diam)   * neth_pen;
    out->artifact_power = (4.0f * w_gold)  * neth_pen;
    out->mana_eff       = (4.0f * w_lapis) * neth_pen;
    out->ore_mask       = (uint8_t)(((uint32_t)(c[VF_TORE_IRON]   >= VF_ORE_TIER_THRESH) << 6) |
                                    ((uint32_t)(c[VF_TORE_SILVER] >= VF_ORE_TIER_THRESH) << 7));
    out->fireproof      = (uint8_t)(c[VF_TORE_NETHERITE] >= VF_ORE_TIER_THRESH);
    out->indigo_val     = 1u; /* Constant 1 on purpose */
    out->_pad           = 0u;
}

/* Flat SoA forged tool pool (IDs 1..255; 0 = bare wooden frame / unused) */
typedef struct vf_tool_pool {
    uint8_t  used[VF_TOOL_POOL_CAP];
    uint8_t  tool_class[VF_TOOL_POOL_CAP];   /* 0..3: PICKAXE..HOE */
    uint8_t  ore_mask[VF_TOOL_POOL_CAP];     /* Bits 6..7: REQ_IRON | REQ_SILVER */
    uint8_t  fireproof[VF_TOOL_POOL_CAP];
    uint8_t  indigo_val[VF_TOOL_POOL_CAP];   /* Always 1 */
    uint16_t tex_layer[VF_TOOL_POOL_CAP];    /* VF_TOOL_DYN_TEX_BASE + id */
    uint16_t ores[VF_TOOL_POOL_CAP][VF_TOOL_ORE_COUNT];
    uint32_t durability[VF_TOOL_POOL_CAP];
    uint32_t max_durability[VF_TOOL_POOL_CAP];
    float    iron_power[VF_TOOL_POOL_CAP];
    float    silver_power[VF_TOOL_POOL_CAP];
    float    speed_mult[VF_TOOL_POOL_CAP];
    float    artifact_power[VF_TOOL_POOL_CAP];
    float    mana_eff[VF_TOOL_POOL_CAP];
} vf_tool_pool_t;

/* 16x16 vanilla template bank for proportional pixel-swapping synthesis:
 *   base_wood[4][1024]  : vanilla wooden_<class>.png (handle + fallback)
 *   ore_rgba[4][8][1024]: 16x16 RGBA per class & per ore (0..7)
 *   head_order[4][256]  : sorted pixel indices (0..255) belonging to the head
 *   head_count[4]       : number of head pixels for each tool class
 */
typedef struct vf_tool_tmpl_bank {
    uint8_t  wood_rgba[VF_TOOL_CLASS_COUNT][16u * 16u * 4u];
    uint8_t  ore_rgba[VF_TOOL_CLASS_COUNT][VF_TOOL_ORE_COUNT][16u * 16u * 4u];
    uint8_t  head_order[VF_TOOL_CLASS_COUNT][256u];
    uint16_t head_count[VF_TOOL_CLASS_COUNT];
    uint8_t  has_wood[VF_TOOL_CLASS_COUNT];
    uint8_t  has_ore[VF_TOOL_CLASS_COUNT][VF_TOOL_ORE_COUNT];
} vf_tool_tmpl_bank_t;

static inline void vf_tool_tint_luma_rgba16(const uint8_t *src_iron, uint8_t *dst,
                                            float r_mul, float g_mul, float b_mul,
                                            float r_add, float g_add, float b_add)
{
    for (uint32_t i = 0u; i < 256u; ++i) {
        uint8_t a = src_iron[i * 4u + 3u];
        if (a < 16u) {
            dst[i * 4u + 0u] = 0u;
            dst[i * 4u + 1u] = 0u;
            dst[i * 4u + 2u] = 0u;
            dst[i * 4u + 3u] = 0u;
            continue;
        }
        float lum = (0.299f * (float)src_iron[i * 4u + 0u]
                   + 0.587f * (float)src_iron[i * 4u + 1u]
                   + 0.114f * (float)src_iron[i * 4u + 2u]) * (1.0f / 255.0f);
        float rr = (lum * r_mul + r_add) * 255.0f;
        float gg = (lum * g_mul + g_add) * 255.0f;
        float bb = (lum * b_mul + b_add) * 255.0f;
        dst[i * 4u + 0u] = (uint8_t)(rr < 0.0f ? 0.0f : (rr > 255.0f ? 255.0f : rr));
        dst[i * 4u + 1u] = (uint8_t)(gg < 0.0f ? 0.0f : (gg > 255.0f ? 255.0f : gg));
        dst[i * 4u + 2u] = (uint8_t)(bb < 0.0f ? 0.0f : (bb > 255.0f ? 255.0f : bb));
        dst[i * 4u + 3u] = a;
    }
}

/* Auto-detect head pixels (pixels that differ between iron & diamond templates)
 * and sort them along the handle->tip axis (x + (15 - y)) for clean alloy zones. */
static inline void vf_tool_rebuild_head_mask(vf_tool_tmpl_bank_t *bank, uint32_t cls) {
    if (cls >= VF_TOOL_CLASS_COUNT) return;
    if (!bank->has_ore[cls][VF_TORE_IRON]) return;

    /* Synthesize missing vanilla ore palettes from iron luma */
    const uint8_t *iron = bank->ore_rgba[cls][VF_TORE_IRON];
    if (!bank->has_ore[cls][VF_TORE_SILVER]) {
        vf_tool_tint_luma_rgba16(iron, bank->ore_rgba[cls][VF_TORE_SILVER],
                                 0.96f, 1.00f, 1.08f, 0.08f, 0.10f, 0.14f);
        bank->has_ore[cls][VF_TORE_SILVER] = 1u;
    }
    if (!bank->has_ore[cls][VF_TORE_LAPIS]) {
        vf_tool_tint_luma_rgba16(iron, bank->ore_rgba[cls][VF_TORE_LAPIS],
                                 0.22f, 0.44f, 1.15f, 0.02f, 0.05f, 0.18f);
        bank->has_ore[cls][VF_TORE_LAPIS] = 1u;
    }
    if (!bank->has_ore[cls][VF_TORE_INDIGOSTONE]) {
        vf_tool_tint_luma_rgba16(iron, bank->ore_rgba[cls][VF_TORE_INDIGOSTONE],
                                 0.52f, 0.24f, 0.96f, 0.06f, 0.02f, 0.14f);
        bank->has_ore[cls][VF_TORE_INDIGOSTONE] = 1u;
    }

    const uint8_t *cmp = bank->has_ore[cls][VF_TORE_DIAMOND] ? bank->ore_rgba[cls][VF_TORE_DIAMOND]
                       : (bank->has_ore[cls][VF_TORE_GOLD]   ? bank->ore_rgba[cls][VF_TORE_GOLD] : bank->wood_rgba[cls]);

    uint8_t  pts[256u];
    uint16_t keys[256u];
    uint16_t cnt = 0u;
    for (uint32_t y = 0u; y < 16u; ++y) {
        for (uint32_t x = 0u; x < 16u; ++x) {
            uint32_t idx = (y << 4u) | x;
            uint32_t off = idx << 2u;
            if (iron[off + 3u] < 16u) continue;
            int dr = (int)iron[off + 0u] - (int)cmp[off + 0u];
            int dg = (int)iron[off + 1u] - (int)cmp[off + 1u];
            int db = (int)iron[off + 2u] - (int)cmp[off + 2u];
            int diff = (dr < 0 ? -dr : dr) + (dg < 0 ? -dg : dg) + (db < 0 ? -db : db);
            if (diff > 18) {
                pts[cnt]  = (uint8_t)idx;
                /* Sort from handle base (bottom-left) toward cutting tip (top-right) */
                keys[cnt] = (uint16_t)(((x + (15u - y)) << 8u) | (idx & 0xFFu));
                cnt++;
            }
        }
    }
    /* Insertion sort (<= 64 head pixels, runs once at startup) */
    for (uint16_t i = 1u; i < cnt; ++i) {
        uint8_t  p = pts[i];
        uint16_t k = keys[i];
        int j = (int)i - 1;
        while (j >= 0 && keys[j] > k) {
            pts[j + 1]  = pts[j];
            keys[j + 1] = keys[j];
            j--;
        }
        pts[j + 1]  = p;
        keys[j + 1] = k;
    }
    memcpy(bank->head_order[cls], pts, cnt);
    bank->head_count[cls] = cnt;
}

/* Synthesize a 16x16 RGBA texture by proportionally assigning head pixels
 * across the alloy's ore shares while keeping the wooden handle untouched. */
static inline void vf_tool_synth_tex16(const vf_tool_tmpl_bank_t *bank, uint32_t cls,
                                       const uint16_t ores[VF_TOOL_ORE_COUNT],
                                       uint8_t out_rgba[16u * 16u * 4u])
{
    if (cls >= VF_TOOL_CLASS_COUNT) cls = 0u;
    if (bank->has_wood[cls]) {
        memcpy(out_rgba, bank->wood_rgba[cls], 16u * 16u * 4u);
    } else if (bank->has_ore[cls][VF_TORE_IRON]) {
        memcpy(out_rgba, bank->ore_rgba[cls][VF_TORE_IRON], 16u * 16u * 4u);
    } else {
        memset(out_rgba, 0, 16u * 16u * 4u);
        return;
    }

    uint32_t total = 0u;
    for (uint32_t o = 0u; o < VF_TOOL_ORE_COUNT; ++o) total += ores[o];
    uint16_t hcnt = bank->head_count[cls];
    if (total == 0u || hcnt == 0u) return;

    /* Order ores from base/structural (stone, netherite, iron) to edge/accent (silver, gold, lapis, indigo, diamond) */
    static const uint8_t ZONE_ORDER[VF_TOOL_ORE_COUNT] = {
        VF_TORE_STONE, VF_TORE_NETHERITE, VF_TORE_IRON, VF_TORE_SILVER,
        VF_TORE_GOLD, VF_TORE_LAPIS, VF_TORE_INDIGOSTONE, VF_TORE_DIAMOND
    };

    uint32_t cum = 0u;
    uint32_t p_idx = 0u;
    for (uint32_t zi = 0u; zi < VF_TOOL_ORE_COUNT && p_idx < hcnt; ++zi) {
        uint8_t o = ZONE_ORDER[zi];
        if (ores[o] == 0u) continue;
        cum += ores[o];
        uint32_t end_p = (cum * (uint32_t)hcnt + (total >> 1u)) / total;
        if (end_p > hcnt) end_p = hcnt;
        if (zi == VF_TOOL_ORE_COUNT - 1u || cum == total) end_p = hcnt;
        const uint8_t *src = bank->has_ore[cls][o] ? bank->ore_rgba[cls][o] : bank->wood_rgba[cls];
        while (p_idx < end_p) {
            uint32_t off = (uint32_t)bank->head_order[cls][p_idx] << 2u;
            out_rgba[off + 0u] = src[off + 0u];
            out_rgba[off + 1u] = src[off + 1u];
            out_rgba[off + 2u] = src[off + 2u];
            out_rgba[off + 3u] = src[off + 3u];
            p_idx++;
        }
    }
}

#ifdef __cplusplus
}
#endif

#endif /* VF_TOOL_H */
