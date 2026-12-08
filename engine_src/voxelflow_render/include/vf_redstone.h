#ifndef VF_REDSTONE_H
#define VF_REDSTONE_H

#include <stdint.h>
#include <string.h>
#include "vf_babbage.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * 8A/8B REDSTONE — Pure C11 DOD Compiled Event-Driven Redstone Engine
 *  - Powers of 2 everywhere, bit shifts, zero OOP, O(1) hash insert/erase.
 *  - body_id (0 = static world, >0 = 8D Aeronautics ship grid) + docking bridges.
 *  - 0-1 BFS attenuation: pure 8-bit bus (0..255) vs 4-bit clamped dust (0..15).
 *  - True per-island Kahn topological sort -> 0-tick MUX/ALU + cycle breaking.
 *  - O(1) 64-slot Timing Wheel + per-island token bucket (256 ops/tick).
 * ============================================================================ */

#define VF_RS_MAX_NODES       4096u  /* 1 << 12 */
#define VF_RS_NODE_MASK       4095u
#define VF_RS_MAX_NETS        4096u  /* 1 << 12 */
#define VF_RS_MAX_DRIVERS     16384u /* 1 << 14 */
#define VF_RS_MAX_OPS         4096u  /* 1 << 12 */
#define VF_RS_MAX_ISLANDS     256u   /* 1 << 8  */
#define VF_RS_MAX_BRIDGES     256u   /* 1 << 8  */
#define VF_RS_HASH_CAP        8192u  /* 1 << 13 */
#define VF_RS_HASH_MASK       8191u
#define VF_RS_WHEEL_SLOTS     64u    /* 1 << 6  */
#define VF_RS_WHEEL_MASK      63u
#define VF_RS_MAX_EVENTS      4096u  /* 1 << 12 */
#define VF_RS_ISLAND_BUDGET   256u   /* 1 << 8 ops/tick per island (anti-starvation) */
#define VF_RS_PISTON_CD       4u     /* 1 << 2 ticks min between piston strokes */
#define VF_RS_PISTON_MAX_PUSH 16u    /* 1 << 4 max blocks pushed per stroke */
#define VF_RS_NONE            0xFFFFu

#define VF_RS_OP_FLAG_8BIT        0x01u
#define VF_RS_OP_FLAG_CYCLE_BREAK 0x80u /* Kahn detected 0-tick combinational loop */

enum {
    VF_RS_KIND_NONE          = 0u,
    VF_RS_KIND_WIRE          = 1u,  /* Redstone dust (compiled into driver pairs) */
    VF_RS_KIND_BLOCK         = 2u,  /* Constant 15 source */
    VF_RS_KIND_TORCH         = 3u,  /* NOT gate (2-tick delay + burnout) */
    VF_RS_KIND_REPEATER      = 4u,  /* Diode + 2/4/6/8-tick delay + side lock */
    VF_RS_KIND_COMPARATOR    = 5u,  /* Container/rear read + compare/subtract */
    VF_RS_KIND_LEVER         = 6u,  /* Toggle 0 / 15 */
    VF_RS_KIND_BUTTON        = 7u,  /* Timed pulse 15 (20/30 ticks) */
    VF_RS_KIND_PLATE         = 8u,  /* Pressure plate (entity on top -> 15) */
    VF_RS_KIND_OBSERVER      = 9u,  /* Block change -> 2-tick pulse 15 */
    VF_RS_KIND_PISTON        = 10u, /* Push up to 16 blocks */
    VF_RS_KIND_STICKY_PISTON = 11u, /* Push/pull */
    VF_RS_KIND_LAMP          = 12u, /* Visual lamp */
    VF_RS_KIND_DOOR          = 13u, /* Door / gate / trapdoor actuator */
    VF_RS_KIND_TNT           = 14u, /* Ignites on rising edge */
    VF_RS_KIND_DAYLIGHT      = 15u, /* Reads sun time -> 0..15 */
    VF_RS_KIND_TARGET        = 16u, /* Target pulse */
    VF_RS_KIND_TRIPWIRE      = 17u, /* Tripwire hook */
    VF_RS_KIND_NOTEBLOCK     = 18u, /* Note block actuator */
    VF_RS_KIND_CONTAINER_IO  = 19u, /* Hopper lock / Dispenser / Dropper / Trapped chest */
    VF_RS_KIND_BUS           = 20u, /* 8B: 6-sided byte bus (0..255, dist=0, conn_mask) */
    VF_RS_KIND_MUX           = 21u, /* 8B: 0-tick combinational MUX (SEL ? B : A) */
    VF_RS_KIND_REG           = 22u, /* 8B: 1-byte edge-triggered Register (D, CLK, RST) */
    VF_RS_KIND_ALU           = 23u, /* 8B: 0-tick combinational 8-mode ALU (mod 256 + CMP) */
    VF_RS_KIND_DRUM          = 24u  /* 8B: Babbage Analytical Drum (6-port controller) */
};

enum {
    VF_RS_OP_NOP        = 0u,
    VF_RS_OP_CONST      = 1u,
    VF_RS_OP_BUF        = 2u,  /* dst = sink(src_a) */
    VF_RS_OP_NOT        = 3u,  /* dst = (sink(src_a) == 0) ? 15 : 0 */
    VF_RS_OP_REPEATER   = 4u,  /* delayed schedule unless side-locked */
    VF_RS_OP_CMP_CMP    = 5u,  /* dst = (A >= B) ? A : 0 */
    VF_RS_OP_CMP_SUB    = 6u,  /* dst = (A > B) ? (A - B) : 0 */
    VF_RS_OP_BRIDGE     = 7u,  /* cross-island / docking bridge copy */
    VF_RS_OP_MUX        = 8u,  /* 8B: 0-tick combinational MUX */
    VF_RS_OP_ALU        = 9u,  /* 8B: 0-tick combinational ALU */
    VF_RS_OP_REG        = 10u  /* 8B: edge-triggered sequential Register (breaks loops!) */
};

/* 8-byte compiled netlist instruction */
typedef struct vf_rs_op {
    uint8_t  op;     /* VF_RS_OP_* */
    uint8_t  flags;  /* bit 0: 8-bit, bits 1..3: delay/alu_mode, bit 7: cycle_break */
    uint16_t dst;    /* output net_id (or node_id) */
    uint16_t src_a;  /* primary node_id / net_id */
    uint16_t src_b;  /* secondary side node_id / net_id */
} vf_rs_op_t;

/* 4-byte compiled wire attenuation pair
 * _pad: bits 0..2 = drum port (0..5, 7 = non-drum), bit 7 = 4-bit wire clamp */
typedef struct vf_rs_drv_pair {
    uint16_t driver_net;
    uint8_t  dist;   /* 0..15 for dust, 0 for pure 8B byte buses */
    uint8_t  _pad;
} vf_rs_drv_pair_t;

/* 8-byte docking bridge (connects static world body_id=0 to 8D ship body_id>0) */
typedef struct vf_rs_bridge {
    uint16_t src_net;
    uint16_t dst_net;
    uint8_t  active;
    uint8_t  is_byte_bus;
    uint16_t _pad;
} vf_rs_bridge_t;

/* O(1) Timing Wheel event node */
typedef struct vf_rs_event {
    uint16_t net_id;
    uint16_t island_id;
    uint8_t  new_val;
    uint8_t  kind;     /* 0 = set net_val, 1 = auto-release ext_input, 2 = burnout revive */
    int16_t  next;
} vf_rs_event_t;

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(vf_rs_op_t) == 8,       "vf_rs_op_t must be 8 bytes");
_Static_assert(sizeof(vf_rs_drv_pair_t) == 4, "vf_rs_drv_pair_t must be 4 bytes");
_Static_assert(sizeof(vf_rs_bridge_t) == 8,   "vf_rs_bridge_t must be 8 bytes");
_Static_assert(sizeof(vf_rs_event_t) == 8,    "vf_rs_event_t must be 8 bytes");
#endif

/* 64-bit spatial key packing 12-bit body_id + 20-bit x + 12-bit y + 20-bit z */
static inline uint64_t vf_rs_pack_key(uint16_t body_id, int32_t x, int32_t y, int32_t z) {
    uint64_t kb = ((uint64_t)(body_id & 0xFFFu)) << 52;
    uint64_t kx = ((uint64_t)((uint32_t)(x + 524288) & 0xFFFFFu)) << 32;
    uint64_t ky = ((uint64_t)((uint32_t)(y + 2048)   & 0xFFFu))   << 20;
    uint64_t kz = ((uint64_t)((uint32_t)(z + 524288) & 0xFFFFFu));
    return kb | kx | ky | kz;
}

static inline uint32_t vf_rs_hash64(uint64_t k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    return (uint32_t)k & VF_RS_HASH_MASK;
}

typedef struct vf_rs_island {
    uint16_t op_start;
    uint16_t op_count;
    uint16_t node_start;    /* Slice into rs->used_nodes[] */
    uint16_t node_count;
    uint16_t budget_left;   /* Per-island token bucket (<= VF_RS_ISLAND_BUDGET) */
    uint8_t  throttled;     /* 1 if exceeded budget this tick */
    uint8_t  used;
} vf_rs_island_t;

/* Flat SoA Redstone World */
typedef struct vf_rs_world {
    /* Node SoA (4096 max nodes) */
    uint8_t  used[VF_RS_MAX_NODES];
    uint8_t  kind[VF_RS_MAX_NODES];
    uint8_t  facing[VF_RS_MAX_NODES];       /* 0:N(-Z), 1:S(+Z), 2:E(+X), 3:W(-X), 4:U(+Y), 5:D(-Y) */
    uint8_t  param[VF_RS_MAX_NODES];        /* Repeater delay(1..4), Comparator mode(0/1), Lever state, ALU mode */
    uint8_t  state[VF_RS_MAX_NODES];        /* Current actuator state / output power 0..255 */
    uint8_t  prev_state[VF_RS_MAX_NODES];   /* Previous tick state (rising/falling edge detection) */
    uint8_t  pending_val[VF_RS_MAX_NODES];  /* Latest scheduled target (prevents wheel event spam) */
    uint8_t  burnout_cnt[VF_RS_MAX_NODES];  /* 0-tick loop burnout counter */
    uint8_t  burnout_cd[VF_RS_MAX_NODES];   /* Cooldown active flag/ticks when burned out */
    uint8_t  cooldown[VF_RS_MAX_NODES];     /* Piston stroke cooldown */
    uint8_t  island_id[VF_RS_MAX_NODES];
    uint8_t  conn_mask[VF_RS_MAX_NODES];    /* 8B: 6-bit face mask for redstone_bus (0x3F = all) */
    uint8_t  mirror[VF_RS_MAX_NODES];       /* 8B: 1-bit L<->R pin mirror for MUX/REG/ALU */
    uint8_t  prev_clk[VF_RS_MAX_NODES];     /* 8B: previous CLK bit for REG rising-edge latch */
    uint8_t  drum_id[VF_RS_MAX_NODES];      /* 8B: 0..63 index into drum pool, 0xFF if none */
    uint16_t body_id[VF_RS_MAX_NODES];      /* 0 = static world, >0 = 8D Aeronautics ship */
    int32_t  wx[VF_RS_MAX_NODES];
    int32_t  wy[VF_RS_MAX_NODES];
    int32_t  wz[VF_RS_MAX_NODES];
    uint64_t key[VF_RS_MAX_NODES];

    /* Compiled driver list slice per node (covers BOTH sinks and visual dust!) */
    uint16_t drv_start[VF_RS_MAX_NODES];
    uint8_t  drv_count[VF_RS_MAX_NODES];
    uint8_t  side_drv_count[VF_RS_MAX_NODES]; /* Repeater lock / Comparator B / MUX B / REG CLK / ALU B */
    uint16_t side_drv_start[VF_RS_MAX_NODES];
    uint16_t c_drv_start[VF_RS_MAX_NODES];    /* 8B: 3rd pin (SEL for MUX / RST for REG) */
    uint8_t  c_drv_count[VF_RS_MAX_NODES];

    /* Flat net values & visual power cache (zero dirty_mesh!) */
    uint8_t  net_val[VF_RS_MAX_NETS];
    uint8_t  visual_power[VF_RS_MAX_NODES];
    uint8_t  ext_input[VF_RS_MAX_NODES];    /* Container fill / daylight / plate / lever / button */
    uint8_t  drum_port_out[64][6];          /* 8B: per-port N/S/E/W/U/D latched Drum outputs (384B) */
    uint16_t used_nodes[VF_RS_MAX_NODES];   /* Dense island-grouped active node IDs */
    uint16_t used_node_count;
    uint16_t node_count;
    uint16_t free_hint;

    /* Open-addressed spatial hash: key -> node_idx (VF_RS_NONE = empty) */
    uint64_t hash_key[VF_RS_HASH_CAP];
    uint16_t hash_val[VF_RS_HASH_CAP];

    /* Compiled flat driver pairs & netlist ops */
    vf_rs_drv_pair_t drivers[VF_RS_MAX_DRIVERS];
    uint32_t         driver_count;
    vf_rs_op_t       ops[VF_RS_MAX_OPS];
    uint32_t         op_count;

    /* Islands (256 max) + 4x64-bit active bitmask */
    vf_rs_island_t islands[VF_RS_MAX_ISLANDS];
    uint64_t       active_mask[4]; /* 256 bits: 1 = island needs eval this tick */
    uint16_t       island_count;
    uint8_t        dirty_graph;    /* Lazy recompile flag: max 1x/tick */
    uint8_t        _pad0;

    /* 8D Aeronautics docking bridges */
    vf_rs_bridge_t bridges[VF_RS_MAX_BRIDGES];
    uint16_t       bridge_count;

    /* O(1) 64-slot Timing Wheel */
    int16_t        wheel_head[VF_RS_WHEEL_SLOTS];
    vf_rs_event_t  events[VF_RS_MAX_EVENTS];
    int16_t        ev_free_head;
    uint32_t       tick;
} vf_rs_world_t;

static inline void vf_rs_init(vf_rs_world_t *rs) {
    memset(rs, 0, sizeof(*rs));
    for (uint32_t i = 0u; i < VF_RS_HASH_CAP; ++i) rs->hash_val[i] = VF_RS_NONE;
    for (uint32_t i = 0u; i < VF_RS_WHEEL_SLOTS; ++i) rs->wheel_head[i] = -1;
    for (uint32_t i = 0u; i + 1u < VF_RS_MAX_EVENTS; ++i) rs->events[i].next = (int16_t)(i + 1u);
    rs->events[VF_RS_MAX_EVENTS - 1u].next = -1;
    rs->ev_free_head = 0;
}

static inline uint16_t vf_rs_find(const vf_rs_world_t *rs, uint16_t body_id, int32_t x, int32_t y, int32_t z) {
    uint64_t k = vf_rs_pack_key(body_id, x, y, z);
    uint32_t h = vf_rs_hash64(k);
    for (uint32_t step = 0u; step < VF_RS_HASH_CAP; ++step) {
        uint32_t idx = (h + step) & VF_RS_HASH_MASK;
        uint16_t v = rs->hash_val[idx];
        if (v == VF_RS_NONE) return VF_RS_NONE;
        if (rs->hash_key[idx] == k && rs->used[v]) return v;
    }
    return VF_RS_NONE;
}

static inline void vf_rs_hash_insert(vf_rs_world_t *rs, uint64_t k, uint16_t id) {
    uint32_t h = vf_rs_hash64(k);
    for (uint32_t step = 0u; step < VF_RS_HASH_CAP; ++step) {
        uint32_t idx = (h + step) & VF_RS_HASH_MASK;
        if (rs->hash_val[idx] == VF_RS_NONE) {
            rs->hash_key[idx] = k;
            rs->hash_val[idx] = id;
            return;
        }
    }
}

/* O(1) backward-shift deletion: zero tombstones, zero full-table rebuilds */
static inline void vf_rs_hash_erase(vf_rs_world_t *rs, uint64_t k) {
    uint32_t h = vf_rs_hash64(k);
    uint32_t hole = VF_RS_HASH_CAP;
    for (uint32_t step = 0u; step < VF_RS_HASH_CAP; ++step) {
        uint32_t idx = (h + step) & VF_RS_HASH_MASK;
        if (rs->hash_val[idx] == VF_RS_NONE) return;
        if (rs->hash_key[idx] == k) { hole = idx; break; }
    }
    if (hole == VF_RS_HASH_CAP) return;

    for (uint32_t step = 1u; step < VF_RS_HASH_CAP; ++step) {
        uint32_t cur = (hole + step) & VF_RS_HASH_MASK;
        uint16_t v   = rs->hash_val[cur];
        if (v == VF_RS_NONE) break;
        uint32_t ideal     = vf_rs_hash64(rs->hash_key[cur]);
        uint32_t dist_cur  = (cur - ideal) & VF_RS_HASH_MASK;
        uint32_t dist_hole = (cur - hole)  & VF_RS_HASH_MASK;
        if (dist_cur >= dist_hole) {
            rs->hash_key[hole] = rs->hash_key[cur];
            rs->hash_val[hole] = v;
            hole = cur;
            step = 0u;
        }
    }
    rs->hash_val[hole] = VF_RS_NONE;
}

static inline void vf_rs_hash_rebuild(vf_rs_world_t *rs) {
    for (uint32_t i = 0u; i < VF_RS_HASH_CAP; ++i) rs->hash_val[i] = VF_RS_NONE;
    for (uint16_t id = 0u; id < VF_RS_MAX_NODES; ++id) {
        if (rs->used[id]) vf_rs_hash_insert(rs, rs->key[id], id);
    }
}

static inline void vf_rs_wake_island(vf_rs_world_t *rs, uint8_t isl) {
    rs->active_mask[isl >> 6u] |= (1ULL << (isl & 63u));
}

static inline int vf_rs_schedule(vf_rs_world_t *rs, uint16_t net_id, uint8_t isl,
                                 uint8_t new_val, uint8_t ev_kind, uint32_t delay_ticks)
{
    if (rs->ev_free_head < 0) return 0;
    if (delay_ticks == 0u) delay_ticks = 1u;
    if (delay_ticks >= VF_RS_WHEEL_SLOTS) delay_ticks = VF_RS_WHEEL_SLOTS - 1u;
    int16_t ei = rs->ev_free_head;
    rs->ev_free_head = rs->events[ei].next;
    uint32_t slot = (rs->tick + delay_ticks) & VF_RS_WHEEL_MASK;
    rs->events[ei].net_id    = net_id;
    rs->events[ei].island_id = isl;
    rs->events[ei].new_val   = new_val;
    rs->events[ei].kind      = ev_kind;
    rs->events[ei].next      = rs->wheel_head[slot];
    rs->wheel_head[slot]     = ei;
    return 1;
}

static inline uint16_t vf_rs_set_node(vf_rs_world_t *rs, uint16_t body_id, int32_t x, int32_t y, int32_t z,
                                      uint8_t kind, uint8_t facing, uint8_t param)
{
    uint16_t id = vf_rs_find(rs, body_id, x, y, z);
    if (kind == VF_RS_KIND_NONE) {
        if (id != VF_RS_NONE) {
            vf_rs_hash_erase(rs, rs->key[id]);
            rs->used[id]         = 0u;
            rs->net_val[id]      = 0u;
            rs->pending_val[id]  = 0u;
            rs->visual_power[id] = 0u;
            rs->state[id]        = 0u;
            rs->prev_state[id]   = 0u;
            rs->burnout_cd[id]   = 0u;
            if (rs->node_count > 0u) rs->node_count--;
            rs->dirty_graph = 1u;
        }
        return VF_RS_NONE;
    }

    int is_new = 0;
    if (id == VF_RS_NONE) {
        for (uint32_t k = 0u; k < VF_RS_MAX_NODES; ++k) {
            uint16_t cand = (uint16_t)((rs->free_hint + k) & VF_RS_NODE_MASK);
            if (!rs->used[cand]) {
                id = cand;
                rs->free_hint = (uint16_t)((cand + 1u) & VF_RS_NODE_MASK);
                break;
            }
        }
        if (id == VF_RS_NONE) return VF_RS_NONE;
        rs->used[id] = 1u;
        rs->node_count++;
        is_new = 1;
    }

    uint8_t init_pwr     = (uint8_t)(0u - (uint32_t)(kind == VF_RS_KIND_BLOCK || kind == VF_RS_KIND_TORCH)) & 15u;
    rs->kind[id]         = kind;
    rs->facing[id]       = facing & 7u;
    rs->param[id]        = param;
    rs->state[id]        = init_pwr;
    rs->prev_state[id]   = 0u;
    rs->net_val[id]      = init_pwr;
    rs->pending_val[id]  = init_pwr;
    rs->visual_power[id] = init_pwr;
    rs->ext_input[id]    = (uint8_t)(0u - (uint32_t)(kind == VF_RS_KIND_BLOCK)) & 15u;
    rs->burnout_cnt[id]  = 0u;
    rs->burnout_cd[id]   = 0u;
    rs->cooldown[id]     = 0u;
    rs->conn_mask[id]    = 0x3Fu;
    rs->mirror[id]       = 0u;
    rs->prev_clk[id]     = 0u;
    rs->drum_id[id]      = 0xFFu;
    rs->body_id[id]      = body_id;
    rs->wx[id]           = x;
    rs->wy[id]           = y;
    rs->wz[id]           = z;
    rs->key[id]          = vf_rs_pack_key(body_id, x, y, z);
    if (is_new) vf_rs_hash_insert(rs, rs->key[id], id);
    rs->dirty_graph = 1u;
    return id;
}

static inline int vf_rs_is_driver_kind(uint8_t k) {
    /* Bitmask over kinds 0..24: all except NONE(0), WIRE(1), PISTON(10), STICKY(11), LAMP(12), DOOR(13), TNT(14), NOTEBLOCK(18), BUS(20) */
    const uint32_t DRV_MASK =
        (1u << VF_RS_KIND_BLOCK) | (1u << VF_RS_KIND_TORCH) | (1u << VF_RS_KIND_REPEATER) |
        (1u << VF_RS_KIND_COMPARATOR) | (1u << VF_RS_KIND_LEVER) | (1u << VF_RS_KIND_BUTTON) |
        (1u << VF_RS_KIND_PLATE) | (1u << VF_RS_KIND_OBSERVER) | (1u << VF_RS_KIND_DAYLIGHT) |
        (1u << VF_RS_KIND_TARGET) | (1u << VF_RS_KIND_TRIPWIRE) | (1u << VF_RS_KIND_CONTAINER_IO) |
        (1u << VF_RS_KIND_MUX) | (1u << VF_RS_KIND_REG) | (1u << VF_RS_KIND_ALU) | (1u << VF_RS_KIND_DRUM);
    return (k < 32u) ? (int)((DRV_MASK >> k) & 1u) : 0;
}

/* Facing offset LUT: 0:N(-Z), 1:S(+Z), 2:E(+X), 3:W(-X), 4:U(+Y), 5:D(-Y) */
static const int8_t  VF_RS_DX[6]    = {  0,  0,  1, -1,  0,  0 };
static const int8_t  VF_RS_DY[6]    = {  0,  0,  0,  0,  1, -1 };
static const int8_t  VF_RS_DZ[6]    = { -1,  1,  0,  0,  0,  0 };
static const uint8_t VF_RS_OPP[6]   = { 1u, 0u, 3u, 2u, 5u, 4u };
static const uint8_t VF_RS_LEFT[4]  = { 3u, 2u, 0u, 1u };
static const uint8_t VF_RS_RIGHT[4] = { 2u, 3u, 1u, 0u };

/* Evaluate sink input power branchlessly from compiled (driver_net, dist, clamp/port) pairs */
static inline uint8_t vf_rs_eval_slice(const vf_rs_world_t *rs, uint16_t start, uint8_t count) {
    uint8_t best = 0u;
    const vf_rs_drv_pair_t *dp = &rs->drivers[start];
    for (uint8_t i = 0u; i < count; ++i) {
        uint16_t dn   = dp[i].driver_net;
        uint8_t  meta = dp[i]._pad;
        uint8_t  port = (uint8_t)(meta & 7u);
        uint8_t  v    = rs->net_val[dn];
        if (port < 6u) {
            uint8_t did = rs->drum_id[dn];
            uint8_t ok  = (uint8_t)(0u - (uint32_t)(did < 64u));
            uint8_t dv  = rs->drum_port_out[did & 63u][port];
            v = (uint8_t)((dv & ok) | (v & (uint8_t)~ok));
        }
        uint8_t clamp = (uint8_t)(0u - (uint32_t)(meta >> 7u));
        uint8_t v15   = (v > 15u) ? 15u : v;
        v             = (uint8_t)((v15 & clamp) | (v & (uint8_t)~clamp));
        uint8_t d     = dp[i].dist;
        uint8_t att   = (v > d) ? (uint8_t)(v - d) : 0u;
        best          = (att > best) ? att : best;
    }
    return best;
}

static inline uint8_t vf_rs_eval_slice_wire(const vf_rs_world_t *rs, uint16_t start, uint8_t count) {
    uint8_t v = vf_rs_eval_slice(rs, start, count);
    return (v > 15u) ? 15u : v;
}

/* Deduplicating driver-slot helper (prefers unclamped 8-bit bus over 4-bit clamped dust) */
static inline void vf_rs_add_drv_slot(uint16_t *arr_drv, uint8_t *arr_dst, uint8_t *arr_meta,
                                      uint8_t *cnt, uint8_t cap,
                                      uint16_t drv, uint8_t dist_code, uint8_t port3)
{
    uint8_t d4   = (uint8_t)(dist_code & 0x0Fu);
    uint8_t meta = (uint8_t)((dist_code & 0x80u) | (port3 & 7u));
    uint8_t n    = *cnt;
    for (uint8_t i = 0u; i < n; ++i) {
        if (arr_drv[i] == drv && (arr_meta[i] & 7u) == (port3 & 7u)) {
            uint8_t old_code = (uint8_t)((arr_meta[i] & 0x80u) | arr_dst[i]);
            if (dist_code < old_code) {
                arr_dst[i]  = d4;
                arr_meta[i] = meta;
            }
            return;
        }
    }
    if (n < cap) {
        arr_drv[n]  = drv;
        arr_dst[n]  = d4;
        arr_meta[n] = meta;
        *cnt        = (uint8_t)(n + 1u);
    }
}

/* Lazy Compiler:
 *  1. Partition active nodes into connected islands (<= 256), respecting BUS conn_mask.
 *  2. 0-1 BFS from each driver across BUS (cost 0, 8-bit) and WIRE (cost 1, 4-bit clamped).
 *  3. True per-island Kahn topological sort for 0-tick MUX/ALU + cycle-break + sequential ops.
 */
static inline void vf_rs_compile_dirty(vf_rs_world_t *rs) {
    if (!rs->dirty_graph) return;
    rs->dirty_graph     = 0u;
    rs->driver_count    = 0u;
    rs->op_count        = 0u;
    rs->island_count    = 0u;
    rs->used_node_count = 0u;
    memset(rs->islands, 0, sizeof(rs->islands));
    memset(rs->active_mask, 0, sizeof(rs->active_mask));

    static uint16_t s_q[VF_RS_MAX_NODES];
    static uint8_t  s_dist[VF_RS_MAX_NODES];
    static uint8_t  s_vis[VF_RS_MAX_NODES];
    static uint8_t  s_inq[VF_RS_MAX_NODES];
    static uint16_t s_tmp_drv[VF_RS_MAX_NODES][8];
    static uint8_t  s_tmp_dst[VF_RS_MAX_NODES][8];
    static uint8_t  s_tmp_meta[VF_RS_MAX_NODES][8];
    static uint8_t  s_tmp_cnt[VF_RS_MAX_NODES];
    static uint16_t s_b_drv[VF_RS_MAX_NODES][4];
    static uint8_t  s_b_dst[VF_RS_MAX_NODES][4];
    static uint8_t  s_b_meta[VF_RS_MAX_NODES][4];
    static uint8_t  s_b_cnt[VF_RS_MAX_NODES];
    static uint16_t s_c_drv[VF_RS_MAX_NODES][4];
    static uint8_t  s_c_dst[VF_RS_MAX_NODES][4];
    static uint8_t  s_c_meta[VF_RS_MAX_NODES][4];
    static uint8_t  s_c_cnt[VF_RS_MAX_NODES];

    /* Kahn topo-sort scratch */
    static int16_t  s_adj_head[VF_RS_MAX_NODES];
    static uint16_t s_adj_to[VF_RS_MAX_DRIVERS];
    static int16_t  s_adj_next[VF_RS_MAX_DRIVERS];
    static uint8_t  s_indeg[VF_RS_MAX_NODES];
    static uint8_t  s_comb_mark[VF_RS_MAX_NODES];

    memset(s_vis, 0, sizeof(s_vis));
    memset(s_tmp_cnt, 0, sizeof(s_tmp_cnt));
    memset(s_b_cnt, 0, sizeof(s_b_cnt));
    memset(s_c_cnt, 0, sizeof(s_c_cnt));
    memset(s_comb_mark, 0, sizeof(s_comb_mark));

    /* 1. Connected components -> islands + packed used_nodes[] (respects BUS conn_mask) */
    for (uint16_t root = 0u; root < VF_RS_MAX_NODES; ++root) {
        if (!rs->used[root] || s_vis[root]) continue;
        uint8_t isl = (uint8_t)(rs->island_count < VF_RS_MAX_ISLANDS ? rs->island_count++ : (VF_RS_MAX_ISLANDS - 1u));
        if (!rs->islands[isl].used) {
            rs->islands[isl].used        = 1u;
            rs->islands[isl].node_start  = rs->used_node_count;
            rs->islands[isl].node_count  = 0u;
            rs->islands[isl].budget_left = VF_RS_ISLAND_BUDGET;
        }
        uint32_t qh = 0u, qt = 0u;
        s_q[qt++] = root;
        s_vis[root] = 1u;
        rs->island_id[root] = isl;
        while (qh < qt) {
            uint16_t u = s_q[qh++];
            if (rs->used_node_count < VF_RS_MAX_NODES) {
                rs->used_nodes[rs->used_node_count++] = u;
                rs->islands[isl].node_count++;
            }
            uint16_t ub = rs->body_id[u];
            uint8_t  uk = rs->kind[u];
            int32_t  ux = rs->wx[u], uy = rs->wy[u], uz = rs->wz[u];
            for (int d = 0; d < 6; ++d) {
                if (uk == VF_RS_KIND_BUS && ((rs->conn_mask[u] & (1u << d)) == 0u)) continue;
                uint16_t v = vf_rs_find(rs, ub, ux + VF_RS_DX[d], uy + VF_RS_DY[d], uz + VF_RS_DZ[d]);
                if (v == VF_RS_NONE || s_vis[v]) continue;
                if (rs->kind[v] == VF_RS_KIND_BUS && ((rs->conn_mask[v] & (1u << VF_RS_OPP[d])) == 0u)) continue;
                s_vis[v] = 1u;
                rs->island_id[v] = isl;
                s_q[qt++] = v;
            }
            /* Diagonal step up/down for redstone wire */
            if (uk == VF_RS_KIND_WIRE) {
                for (int d = 0; d < 4; ++d) {
                    for (int dy = -1; dy <= 1; dy += 2) {
                        uint16_t v = vf_rs_find(rs, ub, ux + VF_RS_DX[d], uy + dy, uz + VF_RS_DZ[d]);
                        if (v != VF_RS_NONE && rs->kind[v] == VF_RS_KIND_WIRE && !s_vis[v]) {
                            s_vis[v] = 1u;
                            rs->island_id[v] = isl;
                            s_q[qt++] = v;
                        }
                    }
                }
            }
        }
        vf_rs_wake_island(rs, isl);
    }

    /* 2. 0-1 BFS from every driver -> populate (driver_net, dist, clamp/port)
     *    dist_code encoding: 0x00 = pure 8-bit bus/direct, 0x80..0x8F = 4-bit clamped dust dist 0..15 */
    for (uint16_t ui = 0u; ui < rs->used_node_count; ++ui) {
        uint16_t drv = rs->used_nodes[ui];
        int is_bridge_dst = 0;
        for (uint16_t b = 0u; b < rs->bridge_count; ++b) {
            if (rs->bridges[b].active && rs->bridges[b].dst_net == drv) { is_bridge_dst = 1; break; }
        }
        uint8_t k = rs->kind[drv];
        if (!vf_rs_is_driver_kind(k) && !is_bridge_dst) continue;
        if (is_bridge_dst) {
            uint8_t self_dc = (k == VF_RS_KIND_WIRE) ? 0x80u : 0x00u;
            vf_rs_add_drv_slot(s_tmp_drv[drv], s_tmp_dst[drv], s_tmp_meta[drv],
                               &s_tmp_cnt[drv], 8u, drv, self_dc, 7u);
        }

        uint16_t db = rs->body_id[drv];
        int32_t dx0 = rs->wx[drv], dy0 = rs->wy[drv], dz0 = rs->wz[drv];
        int is_drum  = (k == VF_RS_KIND_DRUM);
        int dir_only = (k == VF_RS_KIND_REPEATER || k == VF_RS_KIND_COMPARATOR || k == VF_RS_KIND_OBSERVER ||
                        k == VF_RS_KIND_MUX || k == VF_RS_KIND_REG || k == VF_RS_KIND_ALU);
        int f_out    = (rs->facing[drv] < 6u) ? (int)rs->facing[drv] : 0;
        int pass_cnt = is_drum ? 6 : 1;

        #define VF_RS_ROUTE_PIN(NB, APPROACH_DIR, DIST_CODE, PORT3) do { \
            uint8_t _nk = rs->kind[(NB)]; \
            uint8_t _in_side = VF_RS_OPP[(APPROACH_DIR)]; \
            if (_nk == VF_RS_KIND_MUX || _nk == VF_RS_KIND_REG || _nk == VF_RS_KIND_ALU) { \
                uint8_t _nf     = rs->facing[(NB)] & 3u; \
                uint8_t _b_side = rs->mirror[(NB)] ? VF_RS_RIGHT[_nf] : VF_RS_LEFT[_nf]; \
                uint8_t _c_side = rs->mirror[(NB)] ? VF_RS_LEFT[_nf]  : VF_RS_RIGHT[_nf]; \
                if (_in_side == VF_RS_OPP[_nf]) { \
                    vf_rs_add_drv_slot(s_tmp_drv[(NB)], s_tmp_dst[(NB)], s_tmp_meta[(NB)], &s_tmp_cnt[(NB)], 8u, drv, (DIST_CODE), (PORT3)); \
                } else if (_in_side == _b_side) { \
                    vf_rs_add_drv_slot(s_b_drv[(NB)], s_b_dst[(NB)], s_b_meta[(NB)], &s_b_cnt[(NB)], 4u, drv, (DIST_CODE), (PORT3)); \
                } else if (_in_side == _c_side) { \
                    vf_rs_add_drv_slot(s_c_drv[(NB)], s_c_dst[(NB)], s_c_meta[(NB)], &s_c_cnt[(NB)], 4u, drv, (DIST_CODE), (PORT3)); \
                } \
            } else if (_nk == VF_RS_KIND_REPEATER) { \
                uint8_t _nf = rs->facing[(NB)] & 3u; \
                if (_in_side == VF_RS_OPP[_nf]) { \
                    vf_rs_add_drv_slot(s_tmp_drv[(NB)], s_tmp_dst[(NB)], s_tmp_meta[(NB)], &s_tmp_cnt[(NB)], 8u, drv, (DIST_CODE), (PORT3)); \
                } else if ((_in_side == VF_RS_LEFT[_nf] || _in_side == VF_RS_RIGHT[_nf]) && \
                           (k == VF_RS_KIND_REPEATER || k == VF_RS_KIND_COMPARATOR)) { \
                    vf_rs_add_drv_slot(s_b_drv[(NB)], s_b_dst[(NB)], s_b_meta[(NB)], &s_b_cnt[(NB)], 4u, drv, (DIST_CODE), (PORT3)); \
                } \
            } else if (_nk == VF_RS_KIND_COMPARATOR) { \
                uint8_t _nf = rs->facing[(NB)] & 3u; \
                if (_in_side == VF_RS_OPP[_nf]) { \
                    vf_rs_add_drv_slot(s_tmp_drv[(NB)], s_tmp_dst[(NB)], s_tmp_meta[(NB)], &s_tmp_cnt[(NB)], 8u, drv, (DIST_CODE), (PORT3)); \
                } else if (_in_side == VF_RS_LEFT[_nf] || _in_side == VF_RS_RIGHT[_nf]) { \
                    vf_rs_add_drv_slot(s_b_drv[(NB)], s_b_dst[(NB)], s_b_meta[(NB)], &s_b_cnt[(NB)], 4u, drv, (DIST_CODE), (PORT3)); \
                } \
            } else { \
                vf_rs_add_drv_slot(s_tmp_drv[(NB)], s_tmp_dst[(NB)], s_tmp_meta[(NB)], &s_tmp_cnt[(NB)], 8u, drv, (DIST_CODE), (PORT3)); \
            } \
        } while (0)

        for (int ppass = 0; ppass < pass_cnt; ++ppass) {
            uint8_t  cur_port = is_drum ? (uint8_t)ppass : 7u;
            uint32_t qh = 0u, qt = 0u, q_cnt = 0u;
            memset(s_dist, 0xFF, sizeof(s_dist));
            memset(s_inq, 0, sizeof(s_inq));

            for (int d = 0; d < 6; ++d) {
                if (is_drum && d != ppass) continue;
                if (dir_only && d != f_out) continue;
                if (k == VF_RS_KIND_BUS && ((rs->conn_mask[drv] & (1u << d)) == 0u)) continue;
                uint16_t nb = vf_rs_find(rs, db, dx0 + VF_RS_DX[d], dy0 + VF_RS_DY[d], dz0 + VF_RS_DZ[d]);
                if (nb == VF_RS_NONE || nb == drv) continue;
                uint8_t nbk = rs->kind[nb];
                if (nbk == VF_RS_KIND_BUS && ((rs->conn_mask[nb] & (1u << VF_RS_OPP[d])) == 0u)) continue;

                uint8_t d0 = (nbk == VF_RS_KIND_WIRE) ? ((k == VF_RS_KIND_WIRE) ? 0x81u : 0x80u)
                                                      : ((k == VF_RS_KIND_WIRE) ? 0x80u : 0x00u);
                if (s_dist[nb] > d0) {
                    s_dist[nb] = d0;
                    VF_RS_ROUTE_PIN(nb, d, d0, cur_port);
                    if ((nbk == VF_RS_KIND_WIRE || nbk == VF_RS_KIND_BUS) && !s_inq[nb]) {
                        s_inq[nb] = 1u;
                        if (d0 == 0x00u) {
                            qh = (qh - 1u) & VF_RS_NODE_MASK;
                            s_q[qh] = nb;
                        } else {
                            s_q[qt] = nb;
                            qt = (qt + 1u) & VF_RS_NODE_MASK;
                        }
                        q_cnt++;
                    }
                }
            }

            while (q_cnt > 0u) {
                uint16_t u = s_q[qh];
                qh = (qh + 1u) & VF_RS_NODE_MASK;
                q_cnt--;
                s_inq[u] = 0u;

                uint8_t du = s_dist[u];
                uint8_t uk = rs->kind[u];
                uint8_t u_clamped = (uint8_t)(du & 0x80u);
                uint8_t u_d4      = (uint8_t)(du & 0x0Fu);
                if (uk == VF_RS_KIND_WIRE && u_d4 >= 15u) continue;

                uint16_t ub = rs->body_id[u];
                int32_t ux = rs->wx[u], uy = rs->wy[u], uz = rs->wz[u];

                for (int d = 0; d < 6; ++d) {
                    if (uk == VF_RS_KIND_BUS && ((rs->conn_mask[u] & (1u << d)) == 0u)) continue;
                    uint16_t nb = vf_rs_find(rs, ub, ux + VF_RS_DX[d], uy + VF_RS_DY[d], uz + VF_RS_DZ[d]);
                    if (nb == VF_RS_NONE || nb == drv) continue;
                    uint8_t nbk = rs->kind[nb];
                    if (nbk == VF_RS_KIND_BUS && ((rs->conn_mask[nb] & (1u << VF_RS_OPP[d])) == 0u)) continue;

                    uint8_t step_d;
                    if (nbk == VF_RS_KIND_WIRE) {
                        if (u_clamped == 0u) {
                            step_d = 0x80u; /* 8-bit bus saturates to 15 on dust entry */
                        } else {
                            if (u_d4 >= 15u) continue;
                            step_d = (uint8_t)(0x80u | (u_d4 + 1u));
                        }
                    } else {
                        step_d = du; /* BUS or sink preserves current attenuation/clamp */
                    }

                    if (s_dist[nb] > step_d) {
                        s_dist[nb] = step_d;
                        VF_RS_ROUTE_PIN(nb, d, step_d, cur_port);
                        if ((nbk == VF_RS_KIND_WIRE || nbk == VF_RS_KIND_BUS) && !s_inq[nb]) {
                            s_inq[nb] = 1u;
                            if (step_d == du) {
                                qh = (qh - 1u) & VF_RS_NODE_MASK;
                                s_q[qh] = nb;
                            } else {
                                s_q[qt] = nb;
                                qt = (qt + 1u) & VF_RS_NODE_MASK;
                            }
                            q_cnt++;
                        }
                    }
                }

                if (uk == VF_RS_KIND_BUS) continue;
                /* Diagonal wire step up/down */
                uint8_t diag_d = (uint8_t)(0x80u | (u_d4 + 1u));
                for (int d = 0; d < 4; ++d) {
                    for (int dy = -1; dy <= 1; dy += 2) {
                        uint16_t nb = vf_rs_find(rs, ub, ux + VF_RS_DX[d], uy + dy, uz + VF_RS_DZ[d]);
                        if (nb != VF_RS_NONE && nb != drv && rs->kind[nb] == VF_RS_KIND_WIRE && s_dist[nb] > diag_d) {
                            s_dist[nb] = diag_d;
                            vf_rs_add_drv_slot(s_tmp_drv[nb], s_tmp_dst[nb], s_tmp_meta[nb],
                                               &s_tmp_cnt[nb], 8u, drv, diag_d, cur_port);
                            if (!s_inq[nb]) {
                                s_inq[nb] = 1u;
                                s_q[qt] = nb;
                                qt = (qt + 1u) & VF_RS_NODE_MASK;
                                q_cnt++;
                            }
                        }
                    }
                }
            }
        }
        #undef VF_RS_ROUTE_PIN
    }

    /* Pack flat driver slices (A, B/side, C/sel) */
    for (uint16_t ui = 0u; ui < rs->used_node_count; ++ui) {
        uint16_t id = rs->used_nodes[ui];
        rs->drv_start[id] = (uint16_t)rs->driver_count;
        uint8_t cnt = s_tmp_cnt[id];
        if (rs->driver_count + cnt > VF_RS_MAX_DRIVERS) cnt = (uint8_t)(VF_RS_MAX_DRIVERS - rs->driver_count);
        for (uint8_t i = 0u; i < cnt; ++i) {
            rs->drivers[rs->driver_count++] = (vf_rs_drv_pair_t){ s_tmp_drv[id][i], s_tmp_dst[id][i], s_tmp_meta[id][i] };
        }
        rs->drv_count[id] = cnt;

        rs->side_drv_start[id] = (uint16_t)rs->driver_count;
        uint8_t bcnt = s_b_cnt[id];
        if (rs->driver_count + bcnt > VF_RS_MAX_DRIVERS) bcnt = (uint8_t)(VF_RS_MAX_DRIVERS - rs->driver_count);
        for (uint8_t i = 0u; i < bcnt; ++i) {
            rs->drivers[rs->driver_count++] = (vf_rs_drv_pair_t){ s_b_drv[id][i], s_b_dst[id][i], s_b_meta[id][i] };
        }
        rs->side_drv_count[id] = bcnt;

        rs->c_drv_start[id] = (uint16_t)rs->driver_count;
        uint8_t ccnt = s_c_cnt[id];
        if (rs->driver_count + ccnt > VF_RS_MAX_DRIVERS) ccnt = (uint8_t)(VF_RS_MAX_DRIVERS - rs->driver_count);
        for (uint8_t i = 0u; i < ccnt; ++i) {
            rs->drivers[rs->driver_count++] = (vf_rs_drv_pair_t){ s_c_drv[id][i], s_c_dst[id][i], s_c_meta[id][i] };
        }
        rs->c_drv_count[id] = ccnt;
    }

    /* 3. Per-island Kahn topological sort (combinational 0-tick first, cycle-break, then sequential) */
    for (uint16_t isl = 0u; isl < rs->island_count; ++isl) {
        rs->islands[isl].op_start = (uint16_t)rs->op_count;
        uint16_t nstart = rs->islands[isl].node_start;
        uint16_t ncnt   = rs->islands[isl].node_count;
        uint16_t op_cnt = 0u;
        uint32_t edge_cnt = 0u;

        /* Mark combinational nodes in this island */
        for (uint16_t i = 0u; i < ncnt; ++i) {
            uint16_t id = rs->used_nodes[nstart + i];
            uint8_t k = rs->kind[id];
            s_indeg[id]     = 0u;
            s_adj_head[id]  = -1;
            s_comb_mark[id] = (uint8_t)(k == VF_RS_KIND_MUX || k == VF_RS_KIND_ALU);
        }

        /* Build combinational DAG edges (MUX/ALU -> MUX/ALU within island) */
        for (uint16_t i = 0u; i < ncnt; ++i) {
            uint16_t id = rs->used_nodes[nstart + i];
            if (!s_comb_mark[id]) continue;
            uint16_t seen[16];
            uint8_t  seen_cnt = 0u;

            uint16_t starts[3] = { rs->drv_start[id], rs->side_drv_start[id], rs->c_drv_start[id] };
            uint8_t  counts[3] = { rs->drv_count[id], rs->side_drv_count[id], rs->c_drv_count[id] };
            for (int p = 0; p < 3; ++p) {
                for (uint8_t j = 0u; j < counts[p]; ++j) {
                    uint16_t pred = rs->drivers[starts[p] + j].driver_net;
                    if (!s_comb_mark[pred]) continue;
                    int dup = 0;
                    for (uint8_t s = 0u; s < seen_cnt; ++s) {
                        if (seen[s] == pred) { dup = 1; break; }
                    }
                    if (dup || seen_cnt >= 16u) continue;
                    seen[seen_cnt++] = pred;
                    s_indeg[id]++;
                    if (edge_cnt < VF_RS_MAX_DRIVERS) {
                        s_adj_to[edge_cnt]   = id;
                        s_adj_next[edge_cnt] = s_adj_head[pred];
                        s_adj_head[pred]     = (int16_t)edge_cnt;
                        edge_cnt++;
                    }
                }
            }
        }

        /* Kahn BFS: emit acyclic combinational ops in true topological order */
        uint32_t qh = 0u, qt = 0u;
        for (uint16_t i = 0u; i < ncnt; ++i) {
            uint16_t id = rs->used_nodes[nstart + i];
            if (s_comb_mark[id] && s_indeg[id] == 0u) s_q[qt++] = id;
        }
        while (qh < qt) {
            uint16_t u = s_q[qh++];
            s_comb_mark[u] = 2u;
            if (rs->op_count < VF_RS_MAX_OPS) {
                if (rs->kind[u] == VF_RS_KIND_MUX) {
                    rs->ops[rs->op_count++] = (vf_rs_op_t){ VF_RS_OP_MUX, VF_RS_OP_FLAG_8BIT, u, u, 0u };
                } else {
                    rs->ops[rs->op_count++] = (vf_rs_op_t){ VF_RS_OP_ALU, (uint8_t)(VF_RS_OP_FLAG_8BIT | ((rs->param[u] & 7u) << 1u)), u, u, 0u };
                }
                op_cnt++;
            }
            for (int16_t e = s_adj_head[u]; e >= 0; e = s_adj_next[e]) {
                uint16_t v = s_adj_to[e];
                if (s_indeg[v] > 0u && --s_indeg[v] == 0u) s_q[qt++] = v;
            }
        }

        /* Emit remaining combinational nodes (0-tick loops) with CYCLE_BREAK flag */
        for (uint16_t i = 0u; i < ncnt; ++i) {
            uint16_t id = rs->used_nodes[nstart + i];
            if (s_comb_mark[id] == 1u && rs->op_count < VF_RS_MAX_OPS) {
                if (rs->kind[id] == VF_RS_KIND_MUX) {
                    rs->ops[rs->op_count++] = (vf_rs_op_t){ VF_RS_OP_MUX, (uint8_t)(VF_RS_OP_FLAG_8BIT | VF_RS_OP_FLAG_CYCLE_BREAK), id, id, 0u };
                } else {
                    rs->ops[rs->op_count++] = (vf_rs_op_t){ VF_RS_OP_ALU, (uint8_t)(VF_RS_OP_FLAG_8BIT | VF_RS_OP_FLAG_CYCLE_BREAK | ((rs->param[id] & 7u) << 1u)), id, id, 0u };
                }
                op_cnt++;
            }
            s_comb_mark[id] = 0u;
        }

        /* Emit sequential / delayed ops AFTER combinational ops */
        for (uint16_t i = 0u; i < ncnt && rs->op_count < VF_RS_MAX_OPS; ++i) {
            uint16_t id = rs->used_nodes[nstart + i];
            uint8_t k = rs->kind[id];
            if (k == VF_RS_KIND_TORCH) {
                rs->ops[rs->op_count++] = (vf_rs_op_t){ VF_RS_OP_NOT, 0u, id, id, 0u };
                op_cnt++;
            } else if (k == VF_RS_KIND_REPEATER) {
                uint8_t dly = (rs->param[id] >= 1u && rs->param[id] <= 4u) ? rs->param[id] : 1u;
                rs->ops[rs->op_count++] = (vf_rs_op_t){ VF_RS_OP_REPEATER, (uint8_t)(dly << 1u), id, id, 0u };
                op_cnt++;
            } else if (k == VF_RS_KIND_COMPARATOR) {
                uint8_t op = (rs->param[id] & 1u) ? VF_RS_OP_CMP_SUB : VF_RS_OP_CMP_CMP;
                rs->ops[rs->op_count++] = (vf_rs_op_t){ op, 0u, id, id, 0u };
                op_cnt++;
            } else if (k == VF_RS_KIND_REG) {
                rs->ops[rs->op_count++] = (vf_rs_op_t){ VF_RS_OP_REG, VF_RS_OP_FLAG_8BIT, id, id, 0u };
                op_cnt++;
            }
        }
        rs->islands[isl].op_count = op_cnt;
    }
}

/* Step all active islands for 1 game tick */
static inline void vf_rs_step(vf_rs_world_t *rs) {
    vf_rs_compile_dirty(rs);
    rs->tick++;

    /* 1. Reset per-island token buckets */
    for (uint16_t i = 0u; i < rs->island_count; ++i) {
        rs->islands[i].budget_left = VF_RS_ISLAND_BUDGET;
        rs->islands[i].throttled   = 0u;
    }

    /* 2. Pop due events from O(1) Timing Wheel */
    uint32_t slot = rs->tick & VF_RS_WHEEL_MASK;
    int16_t cur = rs->wheel_head[slot];
    rs->wheel_head[slot] = -1;
    while (cur >= 0) {
        vf_rs_event_t ev = rs->events[cur];
        int16_t nxt = ev.next;
        rs->events[cur].next = rs->ev_free_head;
        rs->ev_free_head = cur;

        if (ev.net_id < VF_RS_MAX_NETS && rs->used[ev.net_id]) {
            uint8_t isl = (uint8_t)ev.island_id;
            if (ev.kind == 2u) {
                /* Burnout cooldown expired: revive gate */
                rs->burnout_cd[ev.net_id] = 0u;
                vf_rs_wake_island(rs, isl);
            } else if (rs->islands[isl].budget_left > 0u) {
                rs->islands[isl].budget_left--;
                if (ev.kind == 1u) {
                    rs->ext_input[ev.net_id]   = ev.new_val;
                    rs->pending_val[ev.net_id] = ev.new_val;
                }
                if (rs->net_val[ev.net_id] != ev.new_val) {
                    rs->net_val[ev.net_id] = ev.new_val;
                    rs->state[ev.net_id]   = ev.new_val;
                    vf_rs_wake_island(rs, isl);
                }
            } else {
                rs->islands[isl].throttled = 1u;
                vf_rs_schedule(rs, ev.net_id, isl, ev.new_val, ev.kind, 4u);
            }
        }
        cur = nxt;
    }

    /* 3. Apply docking bridges (8D Aeronautics cross-island links) */
    for (uint16_t b = 0u; b < rs->bridge_count; ++b) {
        if (!rs->bridges[b].active) continue;
        uint16_t s = rs->bridges[b].src_net, d = rs->bridges[b].dst_net;
        if (s < VF_RS_MAX_NETS && d < VF_RS_MAX_NETS && rs->used[s] && rs->used[d]) {
            uint8_t sk = rs->kind[s];
            uint8_t sv = (sk == VF_RS_KIND_WIRE || sk == VF_RS_KIND_BUS)
                       ? rs->state[s] : rs->net_val[s];
            if (!rs->bridges[b].is_byte_bus && sv > 15u) sv = 15u;
            if (rs->net_val[d] != sv) {
                rs->net_val[d]     = sv;
                rs->pending_val[d] = sv;
                vf_rs_wake_island(rs, rs->island_id[d]);
            }
        }
    }

    /* 4. Evaluate only ACTIVE islands via 4x64-bit active_mask (0% CPU for sleeping circuits!) */
    for (uint32_t w = 0u; w < 4u; ++w) {
        uint64_t mask = rs->active_mask[w];
        rs->active_mask[w] = 0ULL;
        while (mask) {
            uint32_t bit = (uint32_t)__builtin_ctzll(mask);
            mask &= (mask - 1ULL);
            uint8_t isl = (uint8_t)((w << 6u) | bit);
            if (isl >= rs->island_count) continue;
            vf_rs_island_t *is = &rs->islands[isl];
            uint16_t end = (uint16_t)(is->op_start + is->op_count);
            for (uint16_t oi = is->op_start; oi < end; ++oi) {
                if (is->budget_left == 0u) { is->throttled = 1u; break; }
                is->budget_left--;
                vf_rs_op_t op = rs->ops[oi];
                uint16_t dst = op.dst;
                if (rs->burnout_cd[dst] > 0u) continue;

                switch (op.op) {
                    case VF_RS_OP_NOT: {
                        uint8_t inp    = vf_rs_eval_slice(rs, rs->drv_start[dst], rs->drv_count[dst]);
                        uint8_t target = (uint8_t)(0u - (uint32_t)(inp == 0u)) & 15u;
                        if (target != rs->pending_val[dst]) {
                            rs->burnout_cnt[dst]++;
                            if (rs->burnout_cnt[dst] > 8u) {
                                rs->burnout_cd[dst]  = 32u;
                                rs->burnout_cnt[dst] = 0u;
                                rs->pending_val[dst] = 0u;
                                vf_rs_schedule(rs, dst, isl, 0u, 0u, 2u);
                                vf_rs_schedule(rs, dst, isl, 0u, 2u, 32u);
                            } else if (vf_rs_schedule(rs, dst, isl, target, 0u, 2u)) {
                                rs->pending_val[dst] = target;
                            }
                        }
                        break;
                    }
                    case VF_RS_OP_REPEATER: {
                        uint8_t locked = vf_rs_eval_slice(rs, rs->side_drv_start[dst], rs->side_drv_count[dst]);
                        if (locked == 0u) {
                            uint8_t inp    = vf_rs_eval_slice(rs, rs->drv_start[dst], rs->drv_count[dst]);
                            uint8_t target = (uint8_t)(0u - (uint32_t)(inp > 0u)) & 15u;
                            uint32_t dly   = (uint32_t)((op.flags >> 1u) & 7u) << 1u;
                            if (dly < 2u) dly = 2u;
                            if (target != rs->pending_val[dst]) {
                                if (vf_rs_schedule(rs, dst, isl, target, 0u, dly)) {
                                    rs->pending_val[dst] = target;
                                }
                            }
                        }
                        break;
                    }
                    case VF_RS_OP_CMP_CMP:
                    case VF_RS_OP_CMP_SUB: {
                        uint8_t rear   = vf_rs_eval_slice(rs, rs->drv_start[dst], rs->drv_count[dst]);
                        uint8_t ext    = rs->ext_input[dst];
                        uint8_t a      = (ext > rear) ? ext : rear;
                        uint8_t b      = vf_rs_eval_slice(rs, rs->side_drv_start[dst], rs->side_drv_count[dst]);
                        uint8_t is_sub = (uint8_t)(op.op == VF_RS_OP_CMP_SUB);
                        uint8_t m_cmp  = (uint8_t)(0u - (uint32_t)(a >= b));
                        uint8_t m_sub  = (uint8_t)(0u - (uint32_t)(a > b));
                        uint8_t r_cmp  = (uint8_t)(a & m_cmp);
                        uint8_t r_sub  = (uint8_t)((uint8_t)(a - b) & m_sub);
                        uint8_t ms     = (uint8_t)(0u - (uint32_t)is_sub);
                        uint8_t target = (uint8_t)((r_sub & ms) | (r_cmp & (uint8_t)~ms));
                        if (target != rs->pending_val[dst]) {
                            if (vf_rs_schedule(rs, dst, isl, target, 0u, 2u)) {
                                rs->pending_val[dst] = target;
                            }
                        }
                        break;
                    }
                    case VF_RS_OP_MUX:
                    case VF_RS_OP_ALU: {
                        uint8_t a = vf_rs_eval_slice(rs, rs->drv_start[dst], rs->drv_count[dst]);
                        uint8_t b = vf_rs_eval_slice(rs, rs->side_drv_start[dst], rs->side_drv_count[dst]);
                        uint8_t res;
                        if (op.op == VF_RS_OP_MUX) {
                            uint8_t sel = vf_rs_eval_slice(rs, rs->c_drv_start[dst], rs->c_drv_count[dst]);
                            uint8_t m   = (uint8_t)(0u - (uint32_t)(sel != 0u));
                            res         = (uint8_t)((b & m) | (a & (uint8_t)~m));
                        } else {
                            res = vf_alu_eval((uint8_t)((op.flags >> 1u) & 7u), a, b);
                        }
                        if (op.flags & VF_RS_OP_FLAG_CYCLE_BREAK) {
                            if (res != rs->pending_val[dst]) {
                                rs->burnout_cnt[dst]++;
                                if (rs->burnout_cnt[dst] > 8u) {
                                    rs->burnout_cd[dst]  = 32u;
                                    rs->burnout_cnt[dst] = 0u;
                                    rs->pending_val[dst] = 0u;
                                    vf_rs_schedule(rs, dst, isl, 0u, 0u, 1u);
                                    vf_rs_schedule(rs, dst, isl, 0u, 2u, 32u);
                                } else if (vf_rs_schedule(rs, dst, isl, res, 0u, 1u)) {
                                    rs->pending_val[dst] = res;
                                }
                            }
                        } else {
                            rs->net_val[dst]     = res;
                            rs->pending_val[dst] = res;
                            rs->state[dst]       = res;
                        }
                        break;
                    }
                    case VF_RS_OP_REG: {
                        uint8_t d_in   = vf_rs_eval_slice(rs, rs->drv_start[dst], rs->drv_count[dst]);
                        uint8_t clk    = (uint8_t)(vf_rs_eval_slice(rs, rs->side_drv_start[dst], rs->side_drv_count[dst]) > 0u);
                        uint8_t rst    = (uint8_t)(vf_rs_eval_slice(rs, rs->c_drv_start[dst], rs->c_drv_count[dst]) > 0u);
                        uint8_t rise   = (uint8_t)((rs->prev_clk[dst] ^ 1u) & clk);
                        rs->prev_clk[dst] = clk;
                        uint8_t do_upd = (uint8_t)(rst | rise);
                        uint8_t m_rst  = (uint8_t)(0u - (uint32_t)rst);
                        uint8_t target = (uint8_t)(d_in & (uint8_t)~m_rst);
                        if (do_upd && target != rs->pending_val[dst]) {
                            if (vf_rs_schedule(rs, dst, isl, target, 0u, 1u)) {
                                rs->pending_val[dst] = target;
                            }
                        }
                        break;
                    }
                    default: break;
                }
            }
        }
    }

    /* 5. Decay burnout counters & refresh visual_power[] over DENSE used_nodes[] only */
    const uint32_t ACTUATOR_MASK =
        (1u << VF_RS_KIND_LAMP) | (1u << VF_RS_KIND_DOOR) | (1u << VF_RS_KIND_PISTON) |
        (1u << VF_RS_KIND_STICKY_PISTON) | (1u << VF_RS_KIND_TNT) |
        (1u << VF_RS_KIND_NOTEBLOCK) | (1u << VF_RS_KIND_CONTAINER_IO);
    int decay_burn = ((rs->tick & 15u) == 0u);

    for (uint16_t ui = 0u; ui < rs->used_node_count; ++ui) {
        uint16_t id = rs->used_nodes[ui];
        if (decay_burn && rs->burnout_cnt[id] > 0u) rs->burnout_cnt[id]--;
        if (rs->cooldown[id] > 0u) rs->cooldown[id]--;
        rs->prev_state[id] = rs->state[id];
        uint8_t k = rs->kind[id];
        if (k == VF_RS_KIND_WIRE) {
            uint8_t p = vf_rs_eval_slice_wire(rs, rs->drv_start[id], rs->drv_count[id]);
            rs->visual_power[id] = p;
            rs->state[id]        = p;
        } else if (k == VF_RS_KIND_BUS) {
            uint8_t p = vf_rs_eval_slice(rs, rs->drv_start[id], rs->drv_count[id]);
            rs->visual_power[id] = p;
            rs->state[id]        = p;
        } else if (k < 32u && ((ACTUATOR_MASK >> k) & 1u)) {
            uint8_t p = vf_rs_eval_slice(rs, rs->drv_start[id], rs->drv_count[id]);
            rs->visual_power[id] = p;
            if (k != VF_RS_KIND_CONTAINER_IO) rs->state[id] = p;
        } else {
            rs->visual_power[id] = rs->net_val[id];
        }
    }
}

static inline uint8_t vf_rs_get_visual_power(const vf_rs_world_t *rs, uint16_t body_id,
                                             int32_t x, int32_t y, int32_t z)
{
    uint16_t id = vf_rs_find(rs, body_id, x, y, z);
    return (id != VF_RS_NONE) ? rs->visual_power[id] : 0u;
}

static inline int vf_rs_is_powered_at(const vf_rs_world_t *rs, uint16_t body_id,
                                      int32_t x, int32_t y, int32_t z)
{
    uint16_t id = vf_rs_find(rs, body_id, x, y, z);
    if (id != VF_RS_NONE && rs->visual_power[id] > 0u) return 1;
    for (int d = 0; d < 6; ++d) {
        uint16_t nb = vf_rs_find(rs, body_id, x + VF_RS_DX[d], y + VF_RS_DY[d], z + VF_RS_DZ[d]);
        if (nb != VF_RS_NONE && rs->visual_power[nb] > 0u) return 1;
    }
    return 0;
}

#ifdef __cplusplus
}
#endif

#endif /* VF_REDSTONE_H */
