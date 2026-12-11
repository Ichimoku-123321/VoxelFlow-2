#include "vf_world_internal.h"

void vf_stone_upload_tool_template(int tool_class, int mat_slot, const uint8_t *rgba16) {
    if (!rgba16 || tool_class < 0 || tool_class >= (int)VF_TOOL_CLASS_COUNT) return;
    uint32_t cls = (uint32_t)tool_class;
    if (mat_slot < 0) {
        memcpy(g_tool_bank.wood_rgba[cls], rgba16, 16u * 16u * 4u);
        g_tool_bank.has_wood[cls] = 1u;
    } else if (mat_slot < (int)VF_TOOL_ORE_COUNT) {
        memcpy(g_tool_bank.ore_rgba[cls][mat_slot], rgba16, 16u * 16u * 4u);
        g_tool_bank.has_ore[cls][mat_slot] = 1u;
    }
    vf_tool_rebuild_head_mask(&g_tool_bank, cls);
    resynth_all_tool_icons();
}

void resynth_all_tool_icons(void) {
    uint8_t rgba16[16u * 16u * 4u];
    for (uint32_t tid = 1u; tid < VF_TOOL_POOL_CAP; ++tid) {
        if (!g_tool_pool.used[tid]) continue;
        uint32_t cls = g_tool_pool.tool_class[tid];
        if (cls >= VF_TOOL_CLASS_COUNT) continue;
        uint16_t layer = g_tool_pool.tex_layer[tid];
        if (layer == 0u) {
            layer = (uint16_t)(VF_TOOL_DYN_TEX_BASE + tid);
            g_tool_pool.tex_layer[tid] = layer;
        }
        vf_tool_synth_tex16(&g_tool_bank, cls, g_tool_pool.ores[tid], rgba16);
        if (g_vf_hooks.upload_sprite_rgba) g_vf_hooks.upload_sprite_rgba(layer, rgba16, 16u, 16u);
        if (g_vf_hooks.upload_ui_icon)     g_vf_hooks.upload_ui_icon(layer, rgba16);
    }
}

uint8_t vf_stone_forge_tool(int tool_class, const uint16_t ores[8]) {
    if (!ores || tool_class < 0 || tool_class >= (int)VF_TOOL_CLASS_COUNT) return 0u;
    uint8_t tid = 0u;
    for (uint32_t k = 0u; k < VF_TOOL_POOL_CAP - 1u; ++k) {
        uint8_t cand = (uint8_t)(((uint32_t)(g_tool_next_alloc - 1u + k) % (VF_TOOL_POOL_CAP - 1u)) + 1u);
        if (!g_tool_pool.used[cand]) {
            tid = cand;
            g_tool_next_alloc = (uint8_t)((cand % (VF_TOOL_POOL_CAP - 1u)) + 1u);
            break;
        }
    }
    if (tid == 0u) return 0u;

    vf_tool_stats_t st;
    vf_tool_compute_stats(ores, &st);

    g_tool_pool.used[tid]           = 1u;
    g_tool_pool.tool_class[tid]     = (uint8_t)tool_class;
    g_tool_pool.ore_mask[tid]       = st.ore_mask;
    g_tool_pool.fireproof[tid]      = st.fireproof;
    g_tool_pool.indigo_val[tid]     = st.indigo_val; /* 1 */
    g_tool_pool.tex_layer[tid]      = (uint16_t)(VF_TOOL_DYN_TEX_BASE + (uint32_t)tid);
    memcpy(g_tool_pool.ores[tid], ores, sizeof(uint16_t) * VF_TOOL_ORE_COUNT);
    g_tool_pool.max_durability[tid] = st.max_durability;
    g_tool_pool.durability[tid]     = st.max_durability;
    g_tool_pool.iron_power[tid]     = st.iron_power;
    g_tool_pool.silver_power[tid]   = st.silver_power;
    g_tool_pool.speed_mult[tid]     = st.speed_mult;
    g_tool_pool.artifact_power[tid] = st.artifact_power;
    g_tool_pool.mana_eff[tid]       = st.mana_eff;

    uint8_t rgba16[16u * 16u * 4u];
    vf_tool_synth_tex16(&g_tool_bank, (uint32_t)tool_class, ores, rgba16);
    uint16_t layer = g_tool_pool.tex_layer[tid];
    if (g_vf_hooks.upload_sprite_rgba) g_vf_hooks.upload_sprite_rgba(layer, rgba16, 16u, 16u);
    if (g_vf_hooks.upload_ui_icon)     g_vf_hooks.upload_ui_icon(layer, rgba16);
    return tid;
}

int vf_stone_forge_tool_to_inv(int tool_class, const uint16_t ores[8]) {
    if (g_tool_rt_start == 0u || tool_class < 0 || tool_class >= (int)VF_TOOL_CLASS_COUNT) return -1;
    uint8_t tid = vf_stone_forge_tool(tool_class, ores);
    if (tid == 0u) return -1;
    uint16_t item_id = (uint16_t)(g_tool_rt_start + (uint16_t)tool_class);
    /* Prefer empty hotbar slot first, then main inventory, then replace selected */
    for (int i = 0; i < 36; ++i) {
        if (g_inv[i].count == 0u || g_inv[i].item_id == VF_ST_AIR) {
            g_inv[i].item_id = item_id;
            g_inv[i].count   = 1u;
            g_inv[i].flags   = tid;
            g_dirty_disk = 1;
            return i;
        }
    }
    free_slot_aux(g_inv[g_selected].item_id, g_inv[g_selected].flags);
    g_inv[g_selected].item_id = item_id;
    g_inv[g_selected].count   = 1u;
    g_inv[g_selected].flags   = tid;
    g_dirty_disk = 1;
    return g_selected;
}

uint16_t vf_stone_get_tool_tex(uint16_t item_id, uint8_t flags) {
    if (is_alloy_tool_item(item_id) && flags > 0u && g_tool_pool.used[flags]) {
        return g_tool_pool.tex_layer[flags];
    }
    return (item_id < g_block_def_count) ? g_block_defs[item_id].tex_faces[0] : 0u;
}

int vf_stone_get_tool_dura(uint16_t item_id, uint8_t flags, uint32_t *out_cur, uint32_t *out_max) {
    if (!is_alloy_tool_item(item_id) || flags == 0u || !g_tool_pool.used[flags]) return 0;
    if (out_cur) *out_cur = g_tool_pool.durability[flags];
    if (out_max) *out_max = g_tool_pool.max_durability[flags];
    return 1;
}

void vf_stone_get_tool_label(uint16_t item_id, uint8_t flags, char *out_buf, int buf_sz) {
    if (!out_buf || buf_sz <= 0) return;
    const char *base = vf_stone_get_block_name(item_id);
    if (!base) base = "tool";
    if (!is_alloy_tool_item(item_id) || flags == 0u || !g_tool_pool.used[flags]) {
        snprintf(out_buf, (size_t)buf_sz, "%s", base);
        return;
    }
    uint8_t tid = flags;
    snprintf(out_buf, (size_t)buf_sz, "%s [%u/%u | Ж:%.1f С:%.1f СК:%.1f М:%.1f]",
             base,
             (unsigned)g_tool_pool.durability[tid],
             (unsigned)g_tool_pool.max_durability[tid],
             (double)g_tool_pool.iron_power[tid],
             (double)g_tool_pool.silver_power[tid],
             (double)g_tool_pool.speed_mult[tid],
             (double)g_tool_pool.artifact_power[tid]);
}

uint8_t vf_stone_get_block_harvest(uint16_t blk_id) {
    uint16_t id = VF_CELL_ID(blk_id);
    return (id < VF_MAX_BLOCK_DEFS) ? g_block_harvest[id] : 0u;
}

int vf_stone_is_tool_item(uint16_t item_id) {
    return is_tool_item(item_id);
}


