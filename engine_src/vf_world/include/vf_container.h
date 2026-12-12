#ifndef VF_CONTAINER_H
#define VF_CONTAINER_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include "vf_stone_world.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow 4/20 CONTAINER — Pure C11 DOD Container Pool, 4 Slab Allocators,
 * Backward-Shift Spatial Hash, Sleeping Ticker List, Shulker Bag Pool & VFS3 TLV
 * ============================================================================ */

#define VF_CONT_MAX          4096u
#define VF_CONT_HASH_CAP     8192u   /* Power-of-2, load factor <= 0.5 */
#define VF_CONT_NONE         0xFFFFu

/* 4 Slab Pools by size class (O(1) intrusive free-list, zero fragmentation) */
#define VF_SLAB27_CAP        2048u   /* Chest / Barrel / Shulker (27 slots) */
#define VF_SLAB9_CAP         1024u   /* Dispenser / Dropper (9 slots) */
#define VF_SLAB5_CAP         2048u   /* Hopper / Brewing Stand (5 slots) */
#define VF_SLAB3_CAP         2048u   /* Furnace / Blast / Smoker (3 slots) */
#define VF_SHULKER_BAG_CAP   256u    /* 1..255 (8-bit bag_id inside vf_inv_slot_t.flags) */

enum {
    VF_CONT_INVALID     = 0u,
    VF_CONT_CHEST       = 1u,
    VF_CONT_ENDER       = 2u,
    VF_CONT_BARREL      = 3u,
    VF_CONT_SHULKER     = 4u,
    VF_CONT_CRAFTING    = 5u,
    VF_CONT_FURNACE     = 6u,
    VF_CONT_BLAST       = 7u,
    VF_CONT_SMOKER      = 8u,
    VF_CONT_STONECUTTER = 9u,
    VF_CONT_SMITHING    = 10u,
    VF_CONT_BREWING     = 11u,
    VF_CONT_BEACON      = 12u,
    VF_CONT_HOPPER      = 13u,
    VF_CONT_DISPENSER   = 14u
};

#define VF_CONT_F_FACING_MASK 0x07u  /* bits 0..2: 0:+Z, 1:-Z, 2:+X, 3:-X, 4:+Y, 5:-Y */
#define VF_CONT_F_LIT         0x08u  /* bit 3: furnace lit */
#define VF_CONT_F_USED        0x10u  /* bit 4: container slot is allocated */

typedef struct vf_container {
    uint64_t key;            /* 8B: pack_blk_key(wx, wy, wz) */
    uint32_t non_empty_mask; /* 4B: bits 0..26 */
    uint32_t non_full_mask;  /* 4B: bits 0..26 */
    uint16_t slot_offset;    /* 2B: slab index in its size-class pool */
    uint16_t partner_id;     /* 2B: 0xFFFF = unpaired */
    uint16_t ticker_idx;     /* 2B: 0xFFFF = sleeping (index in g_active_tickers) */
    union {
        struct { uint16_t burn, burn_max, cook; } furn;        /* 6B */
        struct { uint16_t cooldown, last_tick_lo, pad; } hop;  /* 6B */
    } u;
    uint8_t  type;           /* 1B: VF_CONT_* */
    uint8_t  slot_count;     /* 1B: 3, 5, 9, or 27 */
    uint8_t  flags;          /* 1B: facing(3) | lit(1) | used(1) */
    uint8_t  pad;            /* 1B */
} vf_container_t;

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(vf_container_t) == 32, "vf_container_t must be 32 bytes");
_Static_assert(sizeof(vf_inv_slot_t) == 4,   "vf_inv_slot_t must be 4 bytes");
#endif

typedef struct vf_cont_hash_entry {
    uint64_t key;
    uint16_t cont_id;
    uint16_t _pad;
    uint32_t _pad2;
} vf_cont_hash_entry_t;

typedef struct vf_shulker_bag {
    uint8_t       used;
    uint8_t       _pad[3];
    vf_inv_slot_t slots[27];
} vf_shulker_bag_t;

/* Global DOD Container Storage */
typedef struct vf_cont_pool {
    vf_container_t       hdrs[VF_CONT_MAX];
    int32_t              wx[VF_CONT_MAX];
    int32_t              wy[VF_CONT_MAX];
    int32_t              wz[VF_CONT_MAX];
    uint16_t             body_id[VF_CONT_MAX];
    uint16_t             free_hdr[VF_CONT_MAX];
    uint16_t             free_hdr_top;

    vf_cont_hash_entry_t hash[VF_CONT_HASH_CAP];

    /* 4 Size-Class Slab Pools with O(1) free-stacks */
    vf_inv_slot_t        slab27[VF_SLAB27_CAP][27];
    uint16_t             free27[VF_SLAB27_CAP];
    uint16_t             free27_top;

    vf_inv_slot_t        slab9[VF_SLAB9_CAP][9];
    uint16_t             free9[VF_SLAB9_CAP];
    uint16_t             free9_top;

    vf_inv_slot_t        slab5[VF_SLAB5_CAP][5];
    uint16_t             free5[VF_SLAB5_CAP];
    uint16_t             free5_top;

    vf_inv_slot_t        slab3[VF_SLAB3_CAP][3];
    uint16_t             free3[VF_SLAB3_CAP];
    uint16_t             free3_top;

    /* Dense active ticker list (O(1) swap-remove, sleeping containers = 0 CPU) */
    uint16_t             active_tickers[VF_CONT_MAX];
    uint16_t             active_ticker_count;

    /* Global player Ender Chest (27 slots) + Shulker Bag Pool (1..255) */
    vf_inv_slot_t        ender_inv[27];
    vf_shulker_bag_t     shulker_bags[VF_SHULKER_BAG_CAP];

    /* Active open container UI state */
    int                  open_active;
    uint8_t              open_type;
    uint16_t             open_cont_id;
    int32_t              open_wx, open_wy, open_wz;
    uint16_t             open_body_id;
    vf_inv_slot_t        temp_slots[10]; /* Crafting 9+1, Stonecutter 1, Smithing 3, Beacon 1 */
} vf_cont_pool_t;

static inline uint32_t vf_cont_hash_u64(uint64_t k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    return (uint32_t)(k & (VF_CONT_HASH_CAP - 1u));
}

static inline void vf_cont_pool_init(vf_cont_pool_t *cp) {
    memset(cp, 0, sizeof(*cp));
    for (uint32_t i = 0u; i < VF_CONT_MAX; ++i) {
        cp->hdrs[i].partner_id = VF_CONT_NONE;
        cp->hdrs[i].ticker_idx = VF_CONT_NONE;
        cp->free_hdr[i] = (uint16_t)(VF_CONT_MAX - 1u - i);
    }
    cp->free_hdr_top = VF_CONT_MAX;
    for (uint32_t i = 0u; i < VF_CONT_HASH_CAP; ++i) cp->hash[i].cont_id = VF_CONT_NONE;
    for (uint32_t i = 0u; i < VF_SLAB27_CAP; ++i) cp->free27[i] = (uint16_t)(VF_SLAB27_CAP - 1u - i);
    cp->free27_top = VF_SLAB27_CAP;
    for (uint32_t i = 0u; i < VF_SLAB9_CAP; ++i)  cp->free9[i]  = (uint16_t)(VF_SLAB9_CAP - 1u - i);
    cp->free9_top = VF_SLAB9_CAP;
    for (uint32_t i = 0u; i < VF_SLAB5_CAP; ++i)  cp->free5[i]  = (uint16_t)(VF_SLAB5_CAP - 1u - i);
    cp->free5_top = VF_SLAB5_CAP;
    for (uint32_t i = 0u; i < VF_SLAB3_CAP; ++i)  cp->free3[i]  = (uint16_t)(VF_SLAB3_CAP - 1u - i);
    cp->free3_top = VF_SLAB3_CAP;
    cp->open_cont_id = VF_CONT_NONE;
}

static inline vf_inv_slot_t *vf_cont_slots_ptr(vf_cont_pool_t *cp, uint16_t cid) {
    if (cid >= VF_CONT_MAX) return NULL;
    const vf_container_t *c = &cp->hdrs[cid];
    if (!(c->flags & VF_CONT_F_USED)) return NULL;
    if (c->slot_count == 27u) return (c->slot_offset < VF_SLAB27_CAP) ? cp->slab27[c->slot_offset] : NULL;
    if (c->slot_count == 9u)  return (c->slot_offset < VF_SLAB9_CAP)  ? cp->slab9[c->slot_offset]  : NULL;
    if (c->slot_count == 5u)  return (c->slot_offset < VF_SLAB5_CAP)  ? cp->slab5[c->slot_offset]  : NULL;
    if (c->slot_count == 3u)  return (c->slot_offset < VF_SLAB3_CAP)  ? cp->slab3[c->slot_offset]  : NULL;
    return NULL;
}

static inline uint16_t vf_cont_hash_find(const vf_cont_pool_t *cp, uint64_t key) {
    uint32_t idx = vf_cont_hash_u64(key);
    for (uint32_t p = 0u; p < VF_CONT_HASH_CAP; ++p) {
        if (cp->hash[idx].cont_id == VF_CONT_NONE) return VF_CONT_NONE;
        if (cp->hash[idx].key == key) return cp->hash[idx].cont_id;
        idx = (idx + 1u) & (VF_CONT_HASH_CAP - 1u);
    }
    return VF_CONT_NONE;
}

static inline void vf_cont_hash_insert(vf_cont_pool_t *cp, uint64_t key, uint16_t cid) {
    uint32_t idx = vf_cont_hash_u64(key);
    for (uint32_t p = 0u; p < VF_CONT_HASH_CAP; ++p) {
        if (cp->hash[idx].cont_id == VF_CONT_NONE || cp->hash[idx].key == key) {
            cp->hash[idx].key = key;
            cp->hash[idx].cont_id = cid;
            return;
        }
        idx = (idx + 1u) & (VF_CONT_HASH_CAP - 1u);
    }
}

/* Backward-shift deletion (no tombstones, preserves linear-probing invariants) */
static inline void vf_cont_hash_remove(vf_cont_pool_t *cp, uint64_t key) {
    uint32_t mask = VF_CONT_HASH_CAP - 1u;
    uint32_t idx = vf_cont_hash_u64(key);
    for (uint32_t p = 0u; p < VF_CONT_HASH_CAP; ++p) {
        if (cp->hash[idx].cont_id == VF_CONT_NONE) return;
        if (cp->hash[idx].key == key) break;
        idx = (idx + 1u) & mask;
    }
    if (cp->hash[idx].cont_id == VF_CONT_NONE) return;
    uint32_t cur = idx;
    for (;;) {
        uint32_t nxt = (cur + 1u) & mask;
        if (cp->hash[nxt].cont_id == VF_CONT_NONE) {
            cp->hash[cur].cont_id = VF_CONT_NONE;
            cp->hash[cur].key = 0ULL;
            return;
        }
        uint32_t home = vf_cont_hash_u64(cp->hash[nxt].key);
        /* Move nxt back to cur if home is cyclically <= cur (i.e. dist(home, nxt) > dist(home, cur)) */
        if (((nxt - home) & mask) > ((cur - home) & mask)) {
            cp->hash[cur] = cp->hash[nxt];
            cur = nxt;
        } else {
            /* Keep scanning forward for displaced entries */
            uint32_t scan = (nxt + 1u) & mask;
            int moved = 0;
            while (cp->hash[scan].cont_id != VF_CONT_NONE) {
                uint32_t shome = vf_cont_hash_u64(cp->hash[scan].key);
                if (((scan - shome) & mask) >= ((scan - cur) & mask)) {
                    cp->hash[cur] = cp->hash[scan];
                    cur = scan;
                    moved = 1;
                    break;
                }
                scan = (scan + 1u) & mask;
            }
            if (!moved) {
                cp->hash[cur].cont_id = VF_CONT_NONE;
                cp->hash[cur].key = 0ULL;
                return;
            }
        }
    }
}

static inline void vf_cont_wake(vf_cont_pool_t *cp, uint16_t cid) {
    if (cid >= VF_CONT_MAX) return;
    vf_container_t *c = &cp->hdrs[cid];
    if (!(c->flags & VF_CONT_F_USED)) return;
    if (c->type != VF_CONT_FURNACE && c->type != VF_CONT_BLAST &&
        c->type != VF_CONT_SMOKER  && c->type != VF_CONT_HOPPER) return;
    if (c->ticker_idx != VF_CONT_NONE) return;
    if (cp->active_ticker_count >= VF_CONT_MAX) return;
    uint16_t tidx = cp->active_ticker_count++;
    cp->active_tickers[tidx] = cid;
    c->ticker_idx = tidx;
}

static inline void vf_cont_sleep(vf_cont_pool_t *cp, uint16_t cid) {
    if (cid >= VF_CONT_MAX) return;
    vf_container_t *c = &cp->hdrs[cid];
    uint16_t tidx = c->ticker_idx;
    if (tidx == VF_CONT_NONE || tidx >= cp->active_ticker_count) return;
    uint16_t last_idx = (uint16_t)(cp->active_ticker_count - 1u);
    if (tidx != last_idx) {
        uint16_t moved_cid = cp->active_tickers[last_idx];
        cp->active_tickers[tidx] = moved_cid;
        cp->hdrs[moved_cid].ticker_idx = tidx;
    }
    cp->active_ticker_count--;
    c->ticker_idx = VF_CONT_NONE;
}

static inline void vf_cont_rebuild_masks(vf_cont_pool_t *cp, uint16_t cid) {
    if (cid >= VF_CONT_MAX) return;
    vf_container_t *c = &cp->hdrs[cid];
    vf_inv_slot_t *sl = vf_cont_slots_ptr(cp, cid);
    if (!sl) { c->non_empty_mask = 0u; c->non_full_mask = 0u; return; }
    uint32_t ne = 0u, nf = 0u;
    for (uint32_t i = 0u; i < c->slot_count; ++i) {
        if (sl[i].item_id != 0u && sl[i].count > 0u) {
            ne |= (1u << i);
            uint8_t cap = (sl[i].flags != 0u) ? 1u : 64u; /* Shulker boxes stack to 1 */
            if (sl[i].count < cap) nf |= (1u << i);
        } else {
            nf |= (1u << i);
        }
    }
    c->non_empty_mask = ne;
    c->non_full_mask  = nf;
}

static inline uint16_t vf_cont_alloc(vf_cont_pool_t *cp, uint64_t key, int32_t x, int32_t y, int32_t z,
                                     uint8_t type, uint8_t slot_count, uint8_t facing)
{
    if (cp->free_hdr_top == 0u) return VF_CONT_NONE;
    uint16_t soff = VF_CONT_NONE;
    if (slot_count == 27u) {
        if (cp->free27_top == 0u) return VF_CONT_NONE;
        soff = cp->free27[--cp->free27_top];
        memset(cp->slab27[soff], 0, sizeof(cp->slab27[soff]));
    } else if (slot_count == 9u) {
        if (cp->free9_top == 0u) return VF_CONT_NONE;
        soff = cp->free9[--cp->free9_top];
        memset(cp->slab9[soff], 0, sizeof(cp->slab9[soff]));
    } else if (slot_count == 5u) {
        if (cp->free5_top == 0u) return VF_CONT_NONE;
        soff = cp->free5[--cp->free5_top];
        memset(cp->slab5[soff], 0, sizeof(cp->slab5[soff]));
    } else if (slot_count == 3u) {
        if (cp->free3_top == 0u) return VF_CONT_NONE;
        soff = cp->free3[--cp->free3_top];
        memset(cp->slab3[soff], 0, sizeof(cp->slab3[soff]));
    } else {
        return VF_CONT_NONE;
    }

    uint16_t cid = cp->free_hdr[--cp->free_hdr_top];
    vf_container_t *c = &cp->hdrs[cid];
    memset(c, 0, sizeof(*c));
    c->key        = key;
    c->slot_offset = soff;
    c->partner_id = VF_CONT_NONE;
    c->ticker_idx = VF_CONT_NONE;
    c->type       = type;
    c->slot_count = slot_count;
    c->flags      = (uint8_t)((facing & VF_CONT_F_FACING_MASK) | VF_CONT_F_USED);
    cp->wx[cid]      = x;
    cp->wy[cid]      = y;
    cp->wz[cid]      = z;
    cp->body_id[cid] = 0u;
    vf_cont_rebuild_masks(cp, cid);
    vf_cont_hash_insert(cp, key, cid);
    return cid;
}

static inline void vf_cont_free(vf_cont_pool_t *cp, uint16_t cid) {
    if (cid >= VF_CONT_MAX) return;
    vf_container_t *c = &cp->hdrs[cid];
    if (!(c->flags & VF_CONT_F_USED)) return;
    vf_cont_sleep(cp, cid);
    vf_cont_hash_remove(cp, c->key);
    if (c->partner_id != VF_CONT_NONE && c->partner_id < VF_CONT_MAX) {
        cp->hdrs[c->partner_id].partner_id = VF_CONT_NONE;
    }
    if (c->slot_count == 27u && cp->free27_top < VF_SLAB27_CAP) cp->free27[cp->free27_top++] = c->slot_offset;
    else if (c->slot_count == 9u && cp->free9_top < VF_SLAB9_CAP) cp->free9[cp->free9_top++] = c->slot_offset;
    else if (c->slot_count == 5u && cp->free5_top < VF_SLAB5_CAP) cp->free5[cp->free5_top++] = c->slot_offset;
    else if (c->slot_count == 3u && cp->free3_top < VF_SLAB3_CAP) cp->free3[cp->free3_top++] = c->slot_offset;
    c->flags = 0u;
    cp->body_id[cid] = 0u;
    c->partner_id = VF_CONT_NONE;
    c->ticker_idx = VF_CONT_NONE;
    if (cp->free_hdr_top < VF_CONT_MAX) cp->free_hdr[cp->free_hdr_top++] = cid;
    if (cp->open_active && cp->open_cont_id == cid) {
        cp->open_active = 0;
        cp->open_cont_id = VF_CONT_NONE;
    }
}


static inline uint64_t vf_cont_pack_key(uint16_t bid, int32_t x, int32_t y, int32_t z) {
    uint64_t k = (((uint64_t)(uint32_t)(x + 0x100000) & 0x1FFFFFULL) << 42u)
               | (((uint64_t)(uint32_t)(y + 0x100000) & 0x1FFFFFULL) << 21u)
               |  ((uint64_t)(uint32_t)(z + 0x100000) & 0x1FFFFFULL);
    return bid ? (k ^ ((uint64_t)bid * 0x9e3779b97f4a7c15ULL)) : k;
}

static inline uint16_t vf_cont_find_body(const vf_cont_pool_t *cp, uint16_t bid,
                                         int32_t x, int32_t y, int32_t z) {
    return vf_cont_hash_find(cp, vf_cont_pack_key(bid, x, y, z));
}

static inline uint16_t vf_cont_alloc_body(vf_cont_pool_t *cp, uint16_t bid,
                                          int32_t x, int32_t y, int32_t z,
                                          uint8_t type, uint8_t slot_count, uint8_t facing) {
    uint16_t cid = vf_cont_alloc(cp, vf_cont_pack_key(bid, x, y, z), x, y, z, type, slot_count, facing);
    if (cid < VF_CONT_MAX) cp->body_id[cid] = bid;
    return cid;
}

static inline void vf_cont_free_body(vf_cont_pool_t *cp, uint16_t bid,
                                     int32_t x, int32_t y, int32_t z) {
    uint16_t cid = vf_cont_find_body(cp, bid, x, y, z);
    if (cid < VF_CONT_MAX) vf_cont_free(cp, cid);
}

/* Shulker Bag Pool (1..255; 0 = empty bag) with explicit clone & free */
static inline uint8_t vf_shulker_bag_alloc(vf_cont_pool_t *cp) {
    for (uint32_t i = 1u; i < VF_SHULKER_BAG_CAP; ++i) {
        if (!cp->shulker_bags[i].used) {
            cp->shulker_bags[i].used = 1u;
            memset(cp->shulker_bags[i].slots, 0, sizeof(cp->shulker_bags[i].slots));
            return (uint8_t)i;
        }
    }
    return 0u;
}

static inline uint8_t vf_shulker_bag_clone(vf_cont_pool_t *cp, uint8_t src_bag) {
    if (src_bag == 0u || !cp->shulker_bags[src_bag].used) return 0u;
    uint8_t dst = vf_shulker_bag_alloc(cp);
    if (dst == 0u) return 0u;
    memcpy(cp->shulker_bags[dst].slots, cp->shulker_bags[src_bag].slots, sizeof(cp->shulker_bags[dst].slots));
    return dst;
}

static inline void vf_shulker_bag_free(vf_cont_pool_t *cp, uint8_t bag_id) {
    if (bag_id == 0u) return;
    cp->shulker_bags[bag_id].used = 0u;
    memset(cp->shulker_bags[bag_id].slots, 0, sizeof(cp->shulker_bags[bag_id].slots));
}

/* VFS3 Extensible TLV Chunk Save Helpers (future-proof: unknown tags skipped via fseek) */
#define VF_SAVE_MAGIC_V3    0x56465333u /* 'VFS3' */
#define VF_TAG_PLYR         0x504C5952u /* 'PLYR' */
#define VF_TAG_SECS         0x53454353u /* 'SECS' */
#define VF_TAG_CONT         0x434F4E54u /* 'CONT' */
#define VF_TAG_ENDR         0x454E4452u /* 'ENDR' */
#define VF_TAG_SHLK         0x53484C4Bu /* 'SHLK' */
#define VF_TAG_END          0x454E4421u /* 'END!' */

static inline void vf_tlv_write_chunk(FILE *f, uint32_t tag, const void *data, uint32_t len) {
    uint32_t hdr[2] = { tag, len };
    fwrite(hdr, sizeof(uint32_t), 2u, f);
    if (len > 0u && data) fwrite(data, 1u, len, f);
}

#ifdef __cplusplus
}
#endif

#endif /* VF_CONTAINER_H */
