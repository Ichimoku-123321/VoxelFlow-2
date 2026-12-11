#include "vf_world_internal.h"

stone_sec_t            *g_secs = NULL;
int32_t                *g_hash = NULL;
uint32_t                g_sec_cnt = 0;
uint32_t                g_face_cursor = 0;
uint16_t                g_tex[VF_ST_COUNT] = { 0 };
int                     g_inited = 0;
int                     g_dirty_disk = 0;
int                     g_occ_dirty = 1;
char                    g_save_path[512] = "world.vfs";



int32_t find_slot_body(uint16_t body_id, int32_t sx, int32_t sy, int32_t sz) {
    uint64_t key = pack_key(sx, sy, sz);
    uint32_t idx = hash_u64(key ^ ((uint64_t)body_id * 0x9e3779b97f4a7c15ULL));
    for (uint32_t p = 0; p < STONE_HASH_CAP; ++p) {
        int32_t s = g_hash[idx];
        if (s < 0) return -1;
        if (g_secs[s].body_id == body_id && g_secs[s].key == key) return s;
        idx = (idx + 1u) & (STONE_HASH_CAP - 1u);
    }
    return -1;
}

int32_t find_slot(int32_t sx, int32_t sy, int32_t sz) {
    return find_slot_body(0u, sx, sy, sz);
}

static void init_untouched_occ(stone_sec_t *sec) {
    uint64_t val = (sec->body_id == 0u && sec->sy < 0) ? ~0ULL : 0ULL;
    for (int i = 0; i < 64; ++i) sec->occ_mask[i] = val;
}

int32_t get_or_alloc_slot_body(uint16_t body_id, int32_t sx, int32_t sy, int32_t sz) {
    int32_t s = find_slot_body(body_id, sx, sy, sz);
    if (s >= 0) return s;
    if (g_sec_cnt >= STONE_MAX_SECTIONS) return -1;
    s = (int32_t)(g_sec_cnt++);
    uint64_t key = pack_key(sx, sy, sz);
    uint32_t idx = hash_u64(key ^ ((uint64_t)body_id * 0x9e3779b97f4a7c15ULL));
    while (g_hash[idx] >= 0) idx = (idx + 1u) & (STONE_HASH_CAP - 1u);
    g_hash[idx] = s;
    memset(&g_secs[s], 0, sizeof(stone_sec_t));
    g_secs[s].key     = key;
    g_secs[s].body_id = body_id;
    g_secs[s].sx      = sx;
    g_secs[s].sy      = sy;
    g_secs[s].sz      = sz;
    init_untouched_occ(&g_secs[s]);
    return s;
}

int32_t get_or_alloc_slot(int32_t sx, int32_t sy, int32_t sz) {
    return get_or_alloc_slot_body(0u, sx, sy, sz);
}

/* --- 2-bit / 4-bit / 16-bit Palette Block Storage --- */
uint16_t sec_read_blk(const stone_sec_t *sec, uint32_t idx) {
    if (sec->bits_per_blk == 0 || !sec->blk_data) {
        return (sec->body_id == 0u && sec->sy < 0) ? (uint16_t)VF_ST_STONE : (uint16_t)VF_ST_AIR;
    }
    if (sec->bits_per_blk == 2) {
        const uint32_t *w = (const uint32_t *)sec->blk_data;
        uint32_t pal_id = (w[idx >> 4u] >> ((idx & 15u) << 1u)) & 3u;
        return sec->palette[pal_id];
    }
    if (sec->bits_per_blk == 4) {
        const uint32_t *w = (const uint32_t *)sec->blk_data;
        uint32_t pal_id = (w[idx >> 3u] >> ((idx & 7u) << 2u)) & 15u;
        return sec->palette[pal_id];
    }
    if (sec->bits_per_blk == 8) {
        uint8_t pal_id = ((const uint8_t *)sec->blk_data)[idx];
        return sec->palette[pal_id];
    }
    return ((const uint16_t *)sec->blk_data)[idx];
}

static void sec_write_raw_idx(stone_sec_t *sec, uint32_t idx, uint32_t pal_id) {
    if (sec->bits_per_blk == 2) {
        uint32_t *w = (uint32_t *)sec->blk_data;
        uint32_t sh = (idx & 15u) << 1u;
        w[idx >> 4u] = (w[idx >> 4u] & ~(3u << sh)) | ((pal_id & 3u) << sh);
    } else if (sec->bits_per_blk == 4) {
        uint32_t *w = (uint32_t *)sec->blk_data;
        uint32_t sh = (idx & 7u) << 2u;
        w[idx >> 3u] = (w[idx >> 3u] & ~(15u << sh)) | ((pal_id & 15u) << sh);
    } else if (sec->bits_per_blk == 8) {
        ((uint8_t *)sec->blk_data)[idx] = (uint8_t)pal_id;
    } else if (sec->bits_per_blk == 16) {
        ((uint16_t *)sec->blk_data)[idx] = (uint16_t)pal_id;
    }
}

static void sec_upgrade_storage(stone_sec_t *sec, uint8_t new_bits) {
    uint16_t tmp[4096];
    for (uint32_t i = 0; i < 4096u; ++i) tmp[i] = sec_read_blk(sec, i);
    free(sec->blk_data);

    sec->bits_per_blk = new_bits;
    if (new_bits == 2) {
        sec->blk_data = calloc(256u, sizeof(uint32_t)); /* 1 KB */
    } else if (new_bits == 4) {
        sec->blk_data = calloc(512u, sizeof(uint32_t)); /* 2 KB */
    } else if (new_bits == 8) {
        sec->blk_data = calloc(4096u, sizeof(uint8_t));  /* 4 KB */
    } else {
        sec->blk_data = calloc(4096u, sizeof(uint16_t)); /* 8 KB */
    }

    for (uint32_t i = 0; i < 4096u; ++i) {
        uint16_t blk = tmp[i];
        if (new_bits == 16) {
            sec_write_raw_idx(sec, i, blk);
        } else {
            uint32_t pid = 0;
            for (uint32_t p = 0; p < sec->pal_len; ++p) {
                if (sec->palette[p] == blk) { pid = p; break; }
            }
            sec_write_raw_idx(sec, i, pid);
        }
    }
}

static void sec_set_lazy_bit(uint64_t **mask_ptr, uint32_t x, uint32_t y, uint32_t z, int val) {
    if (!*mask_ptr) {
        if (!val) return;
        *mask_ptr = (uint64_t *)calloc(64u, sizeof(uint64_t));
        if (!*mask_ptr) return;
    }
    uint32_t w = (y << 2u) | (z >> 2u);
    uint32_t b = ((z & 3u) << 4u) | x;
    if (val) (*mask_ptr)[w] |= (1ULL << b);
    else     (*mask_ptr)[w] &= ~(1ULL << b);
}

void sec_write_blk(stone_sec_t *sec, uint32_t x, uint32_t y, uint32_t z, uint16_t blk) {
    uint32_t idx = (y << 8u) | (z << 4u) | x;
    if (sec->bits_per_blk == 0) {
        sec->palette[0] = (sec->body_id == 0u && sec->sy < 0) ? (uint16_t)VF_ST_STONE : (uint16_t)VF_ST_AIR;
        sec->pal_len = 1;
        sec_upgrade_storage(sec, 2); /* Start compact at 2 bits/block (1 KB) */
    }

    /* Update 512-byte 1-bit world occupancy, gravity & support masks */
    uint32_t occ_word = (y << 2u) | (z >> 2u);
    uint32_t occ_bit  = ((z & 3u) << 4u) | x;
    uint16_t bid = VF_CELL_ID(blk);
    const vf_block_def_t *bdef = &g_block_defs[(bid < VF_MAX_BLOCK_DEFS) ? bid : 0u];
    uint32_t bflags = bdef->flags;
    if (bflags & VF_BLK_F_SOLID) sec->occ_mask[occ_word] |= (1ULL << occ_bit);
    else                         sec->occ_mask[occ_word] &= ~(1ULL << occ_bit);
    sec_set_lazy_bit(&sec->grav_mask, x, y, z, (bflags & VF_BLK_F_GRAVITY) != 0u);
    sec_set_lazy_bit(&sec->support_mask, x, y, z, (bflags & VF_BLK_F_NEEDS_SUPPORT) != 0u);
    uint8_t ctype = get_block_cont_type(bid);
    int is_lit_furn = ((ctype == VF_CONT_FURNACE || ctype == VF_CONT_BLAST || ctype == VF_CONT_SMOKER) && ((VF_CELL_META(blk) & 4u) != 0u));
    sec_set_lazy_bit(&sec->light_mask, x, y, z, (((bflags & VF_BLK_F_EMITS_LIGHT) != 0u && !(bflags & VF_BLK_F_FLUID)) || is_lit_furn));
    sec_set_lazy_bit(&sec->shape_mask, x, y, z, (bdef->category == VF_CAT_SHAPE || ((bdef->category == VF_CAT_CONTAINER || bdef->category == VF_CAT_LIGHT) && (bflags & VF_BLK_F_CUSTOM_MODEL) != 0u) || (bdef->category == VF_CAT_REDSTONE && bdef->orient_mode == VF_SHAPE_TORCH)));
    sec_set_lazy_bit(&sec->flora_mask, x, y, z, (bdef->category == VF_CAT_FLORA && ((bflags & VF_BLK_F_CUSTOM_MODEL) != 0u || bid == g_flora_cactus_id)));

    if (sec->bits_per_blk == 16) {
        sec_write_raw_idx(sec, idx, blk);
        return;
    }

    uint32_t pid = UINT32_MAX;
    for (uint32_t p = 0; p < sec->pal_len; ++p) {
        if (sec->palette[p] == blk) { pid = p; break; }
    }
    if (pid == UINT32_MAX) {
        if (sec->pal_len < 4 && sec->bits_per_blk == 2) {
            pid = sec->pal_len++;
            sec->palette[pid] = blk;
        } else if (sec->pal_len < 16) {
            pid = sec->pal_len++;
            sec->palette[pid] = blk;
            if (sec->bits_per_blk < 4) sec_upgrade_storage(sec, 4);
        } else if (sec->pal_len < 256) {
            pid = sec->pal_len++;
            sec->palette[pid] = blk;
            if (sec->bits_per_blk < 8) sec_upgrade_storage(sec, 8);
        } else {
            sec_upgrade_storage(sec, 16);
            sec_write_raw_idx(sec, idx, blk);
            return;
        }
    }
    sec_write_raw_idx(sec, idx, pid);
}


int world_has_grav_bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].grav_mask) return 0;
    uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
    return (int)((g_secs[s].grav_mask[(y << 2u) | (z >> 2u)] >> (((z & 3u) << 4u) | x)) & 1ULL);
}


int world_has_shape_bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].shape_mask) return 0;
    uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
    return (int)((g_secs[s].shape_mask[(y << 2u) | (z >> 2u)] >> (((z & 3u) << 4u) | x)) & 1ULL);
}

int world_has_flora_bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].flora_mask) return 0;
    uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
    return (int)((g_secs[s].flora_mask[(y << 2u) | (z >> 2u)] >> (((z & 3u) << 4u) | x)) & 1ULL);
}

int world_has_support_bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].support_mask) return 0;
    uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
    return (int)((g_secs[s].support_mask[(y << 2u) | (z >> 2u)] >> (((z & 3u) << 4u) | x)) & 1ULL);
}

/* 1-bit O(1) world solidity query for Swept AABB physics */
int is_world_solid_1bit(int32_t wx, int32_t wy, int32_t wz) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = find_slot(sx, sy, sz);
    if (s >= 0) {
        uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
        uint64_t w = g_secs[s].occ_mask[(y << 2u) | (z >> 2u)];
        return (int)((w >> (((z & 3u) << 4u) | x)) & 1ULL);
    }
    return (wy < 0) ? 1 : 0;
}

uint16_t get_block_world(int32_t wx, int32_t wy, int32_t wz) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = find_slot(sx, sy, sz);
    if (s >= 0 && g_secs[s].blk_data) {
        uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
        return sec_read_blk(&g_secs[s], (y << 8u) | (z << 4u) | x);
    }
    return (wy < 0) ? (uint16_t)VF_ST_STONE : (uint16_t)VF_ST_AIR;
}

uint16_t get_light_world(int32_t wx, int32_t wy, int32_t wz) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = find_slot(sx, sy, sz);
    if (s >= 0 && g_secs[s].light_data) {
        uint32_t x = (uint32_t)(wx & 15), y = (uint32_t)(wy & 15), z = (uint32_t)(wz & 15);
        return g_secs[s].light_data[(y << 8u) | (z << 4u) | x];
    }
    return (wy >= 0) ? 0xF000u : 0x0000u;
}


uint8_t get_fluid_world(int32_t wx, int32_t wy, int32_t wz) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].fluid_lvl) return 0u;
    uint32_t idx = ((uint32_t)(wy & 15) << 8u) | ((uint32_t)(wz & 15) << 4u) | (uint32_t)(wx & 15);
    return g_secs[s].fluid_lvl[idx];
}

void wake_fluid_voxel(int32_t wx, int32_t wy, int32_t wz, int use_next) {
    int32_t s = find_slot(wx >> 4, wy >> 4, wz >> 4);
    if (s < 0 || !g_secs[s].fluid_lvl) return;
    stone_sec_t *sec = &g_secs[s];
    uint32_t lx = (uint32_t)(wx & 15), ly = (uint32_t)(wy & 15), lz = (uint32_t)(wz & 15);
    uint32_t idx = (ly << 8u) | (lz << 4u) | lx;
    if (sec->fluid_lvl[idx] == 0u) return;
    if (!sec->active_fluid) sec->active_fluid = (uint64_t *)calloc(64u, sizeof(uint64_t));
    if (!sec->next_fluid)   sec->next_fluid   = (uint64_t *)calloc(64u, sizeof(uint64_t));
    uint64_t *dst = use_next ? sec->next_fluid : sec->active_fluid;
    if (!dst) return;
    uint32_t w = (ly << 2u) | (lz >> 2u);
    uint32_t b = ((lz & 3u) << 4u) | lx;
    dst[w] |= (1ULL << b);
}

void wake_fluid_neighbors6(int32_t wx, int32_t wy, int32_t wz, int use_next) {
    wake_fluid_voxel(wx, wy, wz, use_next);
    wake_fluid_voxel(wx + 1, wy, wz, use_next);
    wake_fluid_voxel(wx - 1, wy, wz, use_next);
    wake_fluid_voxel(wx, wy + 1, wz, use_next);
    wake_fluid_voxel(wx, wy - 1, wz, use_next);
    wake_fluid_voxel(wx, wy, wz + 1, use_next);
    wake_fluid_voxel(wx, wy, wz - 1, use_next);
}


void set_fluid_world(int32_t wx, int32_t wy, int32_t wz, uint8_t fval, int use_next) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = (fval != 0u) ? get_or_alloc_slot(sx, sy, sz) : find_slot(sx, sy, sz);
    if (s < 0) return;
    stone_sec_t *sec = &g_secs[s];
    if (!sec->fluid_lvl) {
        if (fval == 0u) return;
        sec->fluid_lvl = (uint8_t *)calloc(4096u, 1u);
        if (!sec->fluid_lvl) return;
    }
    uint32_t lx = (uint32_t)(wx & 15), ly = (uint32_t)(wy & 15), lz = (uint32_t)(wz & 15);
    uint32_t idx = (ly << 8u) | (lz << 4u) | lx;
    uint8_t prev_fval = sec->fluid_lvl[idx];
    if (prev_fval == fval) return;
    sec->fluid_lvl[idx] = fval;
    uint32_t prev_ty = VF_FLUID_TYPE(prev_fval);
    uint32_t new_ty  = VF_FLUID_TYPE(fval);
    if (prev_ty == VF_FLUID_LAVA && new_ty != VF_FLUID_LAVA) {
        if (sec->lava_count > 0u) {
            sec->lava_count--;
            sec->lava_sum_x -= lx;
            sec->lava_sum_y -= ly;
            sec->lava_sum_z -= lz;
        }
    } else if (prev_ty != VF_FLUID_LAVA && new_ty == VF_FLUID_LAVA) {
        sec->lava_count++;
        sec->lava_sum_x += lx;
        sec->lava_sum_y += ly;
        sec->lava_sum_z += lz;
    }
    if (VF_FLUID_TYPE(prev_fval) == VF_FLUID_WATER || VF_FLUID_TYPE(fval) == VF_FLUID_WATER) {
        update_farmland_moisture_area(wx, wy, wz);
    }
    sec->modified   = 1;
    sec->dirty_mesh = 1;
    if (lx == 0)  mark_dirty_neighbor(sx - 1, sy, sz);
    if (lx == 15) mark_dirty_neighbor(sx + 1, sy, sz);
    if (ly == 0)  mark_dirty_neighbor(sx, sy - 1, sz);
    if (ly == 15) mark_dirty_neighbor(sx, sy + 1, sz);
    if (lz == 0)  mark_dirty_neighbor(sx, sy, sz - 1);
    if (lz == 15) mark_dirty_neighbor(sx, sy, sz + 1);
    wake_fluid_neighbors6(wx, wy, wz, use_next);
}


void mark_dirty_neighbor(int32_t sx, int32_t sy, int32_t sz) {
    int32_t s = get_or_alloc_slot(sx, sy, sz);
    if (s >= 0) {
        g_secs[s].modified    = 1;
        g_secs[s].dirty_light = 1;
        g_secs[s].dirty_mesh  = 1;
    }
}

uint16_t get_block_body(uint16_t bid, int32_t lx, int32_t ly, int32_t lz) {
    if (bid == 0u) return get_block_world(lx, ly, lz);
    int32_t s = find_slot_body(bid, lx >> 4, ly >> 4, lz >> 4);
    if (s < 0) return VF_ST_AIR;
    uint32_t x = (uint32_t)(lx & 15), y = (uint32_t)(ly & 15), z = (uint32_t)(lz & 15);
    return sec_read_blk(&g_secs[s], (y << 8u) | (z << 4u) | x);
}

static void mark_dirty_neighbor_body(uint16_t bid, int32_t sx, int32_t sy, int32_t sz) {
    int32_t s = find_slot_body(bid, sx, sy, sz);
    if (s >= 0) {
        g_secs[s].modified    = 1;
        g_secs[s].dirty_light = 1;
        g_secs[s].dirty_mesh  = 1;
    }
}

void set_block_body(uint16_t bid, int32_t lx, int32_t ly, int32_t lz, uint16_t cell) {
    if (bid == 0u) { set_block_world(lx, ly, lz, cell); return; }
    int32_t sx = lx >> 4, sy = ly >> 4, sz = lz >> 4;
    int32_t s = get_or_alloc_slot_body(bid, sx, sy, sz);
    if (s < 0) return;
    uint32_t x = (uint32_t)(lx & 15), y = (uint32_t)(ly & 15), z = (uint32_t)(lz & 15);
    uint16_t old_cell = sec_read_blk(&g_secs[s], (y << 8u) | (z << 4u) | x);
    sec_write_blk(&g_secs[s], x, y, z, cell);
    g_secs[s].modified    = 1;
    g_secs[s].dirty_light = 1;
    g_secs[s].dirty_mesh  = 1;
    if (x == 0u)  mark_dirty_neighbor_body(bid, sx - 1, sy, sz);
    if (x == 15u) mark_dirty_neighbor_body(bid, sx + 1, sy, sz);
    if (y == 0u)  mark_dirty_neighbor_body(bid, sx, sy - 1, sz);
    if (y == 15u) mark_dirty_neighbor_body(bid, sx, sy + 1, sz);
    if (z == 0u)  mark_dirty_neighbor_body(bid, sx, sy, sz - 1);
    if (z == 15u) mark_dirty_neighbor_body(bid, sx, sy, sz + 1);
    if (g_vf_hooks.on_body_block_changed) g_vf_hooks.on_body_block_changed(bid, lx, ly, lz, old_cell, cell);
    if (g_vf_hooks.on_block_changed)      g_vf_hooks.on_block_changed(bid, lx, ly, lz, cell);
}

void set_block_world(int32_t wx, int32_t wy, int32_t wz, uint16_t blk) {
    int32_t sx = wx >> 4, sy = wy >> 4, sz = wz >> 4;
    int32_t s = get_or_alloc_slot(sx, sy, sz);
    if (s < 0) return;

    uint32_t lx = (uint32_t)(wx & 15), ly = (uint32_t)(wy & 15), lz = (uint32_t)(wz & 15);
    sec_write_blk(&g_secs[s], lx, ly, lz, blk);
    if (blk != VF_ST_AIR && g_secs[s].fluid_lvl) {
        uint32_t fidx = (ly << 8u) | (lz << 4u) | lx;
        uint8_t cur_f = g_secs[s].fluid_lvl[fidx];
        if (cur_f != 0u && !(is_waterloggable_block(VF_CELL_ID(blk)) && VF_FLUID_TYPE(cur_f) == VF_FLUID_WATER)) {
            set_fluid_world(wx, wy, wz, 0u, 0);
        }
    }
    if (blk == VF_ST_AIR) {
        uint64_t bkey = pack_blk_key(wx, wy, wz);
        uint32_t didx = hash_u64(bkey) & (SP_DMG_CAP - 1u);
        for (uint32_t p = 0; p < 32u; ++p) {
            uint32_t dslot = (didx + p) & (SP_DMG_CAP - 1u);
            if (g_dmg_hp[dslot].used && g_dmg_hp[dslot].key == bkey) {
                g_dmg_hp[dslot].used = 0;
                break;
            }
        }
    }
    g_secs[s].modified    = 1;
    g_secs[s].dirty_light = 1;
    g_secs[s].dirty_mesh  = 1;
    g_dirty_disk = 1;
    g_occ_dirty = 1;

    if (lx == 0)  mark_dirty_neighbor(sx - 1, sy, sz);
    if (lx == 15) mark_dirty_neighbor(sx + 1, sy, sz);
    if (ly == 0)  mark_dirty_neighbor(sx, sy - 1, sz);
    if (ly == 15) mark_dirty_neighbor(sx, sy + 1, sz);
    if (lz == 0)  mark_dirty_neighbor(sx, sy, sz - 1);
    if (lz == 15) mark_dirty_neighbor(sx, sy, sz + 1);

    if (g_vf_hooks.on_block_changed) g_vf_hooks.on_block_changed(0u, wx, wy, wz, blk);

    /* 1-bit O(1) neighbor triggers without reading neighbor block tables */
    if (blk == VF_ST_AIR) {
        if (world_has_grav_bit(wx, wy + 1, wz)) {
            enqueue_grav_check(wx, wy + 1, wz, 2u);
        }
        wake_fluid_neighbors6(wx, wy, wz, 0);
        static const int8_t SUP_D[5][3] = { {0,1,0}, {1,0,0}, {-1,0,0}, {0,0,1}, {0,0,-1} };
        for (int k = 0; k < 5; ++k) {
            int32_t tx = wx + SUP_D[k][0], ty = wy + SUP_D[k][1], tz = wz + SUP_D[k][2];
            if (world_has_support_bit(tx, ty, tz)) {
                set_block_world(tx, ty, tz, VF_ST_AIR);
                if (g_vf_hooks.spawn_dropped_item) {
                    g_vf_hooks.spawn_dropped_item(0u, g_tex[VF_ST_TORCH], 0u, 0u, 0u,
                                                  (float)tx + 0.5f, (float)ty + 0.25f, (float)tz + 0.5f,
                                                  0.0f, 2.2f, 0.0f,
                                                  0.16f, 0.35f, 2.0f, 0.3f, 0.7f, 0.20f, VF_DROP_F_GRAVITY);
                }
            }
        }
    }
}

