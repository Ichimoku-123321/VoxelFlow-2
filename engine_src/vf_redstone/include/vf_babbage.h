#ifndef VF_BABBAGE_H
#define VF_BABBAGE_H

/* ============================================================================
 * VoxelFlow 8B/20 REDSTONE — Babbage Analytical Drum, Punch-Card Pool & 8B Textures
 *  - Pure C11 DOD, zero OOP, zero heap allocations, branchless ALU & VM core
 *  - 16-opcode, 16-bit ISA (64 instructions = 128B = 2 L1 cache lines)
 *  - 8x 8-bit registers (R0..R7), 6 latched I/O ports (N/S/E/W/U/D)
 *  - WFE (Wait-For-Event) 6-bit port mask -> 0% CPU while sleeping
 *  - Per-Drum execution budget (16 ops/tick) prevents island starvation
 *  - 256-slot SoA Punch-Card pool (card_id fits in vf_inv_slot_t.flags)
 * ============================================================================ */

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define VF_BB_CODE_LEN         64u   /* 1 << 6 instructions per punch card (128 bytes) */
#define VF_BB_CODE_MASK        63u
#define VF_BB_CARD_POOL_CAP    256u  /* 1 << 8 physical punch cards (IDs 1..255) */
#define VF_BB_MAX_DRUMS        64u   /* 1 << 6 active analytical drums */
#define VF_BB_OPS_PER_TICK     16u   /* 1 << 4 max instructions/tick per drum */
#define VF_BB_REGS             8u    /* 1 << 3 registers R0..R7 */
#define VF_BB_PORTS            6u    /* 0:N(-Z), 1:S(+Z), 2:E(+X), 3:W(-X), 4:U(+Y), 5:D(-Y) */
#define VF_BB_PORT_STRIDE      8u    /* 1 << 3 power-of-2 SoA stride (<< 3, zero mul-by-6) */

/* 8B Procedural Texture Layer Map (1336..1351, 16 layers = 1 << 4) */
#include "vf_ssot_ids.h"

/* Exactly 16 opcodes (4-bit: 0..15) */
enum {
    VF_BB_OP_NOP  = 0u,  /* 0x0000: safe unpunched row */
    VF_BB_OP_LDI  = 1u,  /* [op:4][rd:3][0:1][imm8:8]         R[rd] = imm8 (0..255) */
    VF_BB_OP_IN   = 2u,  /* [op:4][rd:3][0:6][port3:3]        R[rd] = in_port[port3] */
    VF_BB_OP_OUT  = 3u,  /* [op:4][port3:3][ra:3][imm:1][v:5] out_port[port3] = imm ? v : R[ra] */
    VF_BB_OP_ADD  = 4u,  /* [op:4][rd:3][ra:3][imm:1][v:5]    R[rd] = (R[ra] + b) & 0xFF (MOV = ADD rd,ra,#0) */
    VF_BB_OP_SUB  = 5u,  /* [op:4][rd:3][ra:3][imm:1][v:5]    R[rd] = (R[ra] - b) & 0xFF */
    VF_BB_OP_AND  = 6u,  /* [op:4][rd:3][ra:3][imm:1][v:5]    R[rd] = R[ra] & b */
    VF_BB_OP_OR   = 7u,  /* [op:4][rd:3][ra:3][imm:1][v:5]    R[rd] = R[ra] | b */
    VF_BB_OP_XOR  = 8u,  /* [op:4][rd:3][ra:3][imm:1][v:5]    R[rd] = R[ra] ^ b */
    VF_BB_OP_SHL  = 9u,  /* [op:4][rd:3][ra:3][imm:1][v:5]    R[rd] = (R[ra] << (b&7)) & 0xFF */
    VF_BB_OP_SHR  = 10u, /* [op:4][rd:3][ra:3][imm:1][v:5]    R[rd] = R[ra] >> (b&7) */
    VF_BB_OP_JMP  = 11u, /* [op:4][0:6][addr6:6]              PC = addr6 */
    VF_BB_OP_JZ   = 12u, /* [op:4][rd:3][0:3][addr6:6]        if (R[rd] == 0) PC = addr6 */
    VF_BB_OP_JNZ  = 13u, /* [op:4][rd:3][0:3][addr6:6]        if (R[rd] != 0) PC = addr6 */
    VF_BB_OP_JLT  = 14u, /* [op:4][rd:3][ra:3][addr6:6]       if (R[rd] < R[ra]) PC = addr6 */
    VF_BB_OP_WAIT = 15u  /* [op:4][mode:1][0:3][val8:8]       mode=0: sleep val8 ticks; mode=1: WFE mask */
};

/* 8 ALU block modes (1 << 3) — indices 0..6 match VF_BB_OP_ADD..VF_BB_OP_SHR */
enum {
    VF_ALU_ADD = 0u,
    VF_ALU_SUB = 1u,
    VF_ALU_AND = 2u,
    VF_ALU_OR  = 3u,
    VF_ALU_XOR = 4u,
    VF_ALU_SHL = 5u,
    VF_ALU_SHR = 6u,
    VF_ALU_CMP = 7u /* bit0=(A==B), bit1=(A>B), bit2=(A<B) */
};

/* Instruction encoders */
static inline uint16_t vf_bb_enc_nop(void) { return 0x0000u; }
static inline uint16_t vf_bb_enc_ldi(uint8_t rd, uint8_t imm8) {
    return (uint16_t)((VF_BB_OP_LDI << 12u) | ((rd & 7u) << 9u) | (uint16_t)imm8);
}
static inline uint16_t vf_bb_enc_in(uint8_t rd, uint8_t port3) {
    return (uint16_t)((VF_BB_OP_IN << 12u) | ((rd & 7u) << 9u) | (port3 & 7u));
}
static inline uint16_t vf_bb_enc_out(uint8_t port3, uint8_t ra, uint8_t is_imm, uint8_t imm5) {
    return (uint16_t)((VF_BB_OP_OUT << 12u) | ((port3 & 7u) << 9u) | ((ra & 7u) << 6u) |
                      ((is_imm & 1u) << 5u) | (imm5 & 31u));
}
static inline uint16_t vf_bb_enc_alu(uint8_t op, uint8_t rd, uint8_t ra, uint8_t is_imm, uint8_t rb_or_imm5) {
    return (uint16_t)(((op & 15u) << 12u) | ((rd & 7u) << 9u) | ((ra & 7u) << 6u) |
                      ((is_imm & 1u) << 5u) | (rb_or_imm5 & 31u));
}
static inline uint16_t vf_bb_enc_jmp(uint8_t addr6) {
    return (uint16_t)((VF_BB_OP_JMP << 12u) | (addr6 & 63u));
}
static inline uint16_t vf_bb_enc_jcond(uint8_t op, uint8_t rd, uint8_t ra, uint8_t addr6) {
    return (uint16_t)(((op & 15u) << 12u) | ((rd & 7u) << 9u) | ((ra & 7u) << 6u) | (addr6 & 63u));
}
static inline uint16_t vf_bb_enc_wait_ticks(uint8_t ticks) {
    uint8_t t = (uint8_t)(ticks + (uint8_t)(ticks == 0u));
    return (uint16_t)((VF_BB_OP_WAIT << 12u) | (uint16_t)t);
}
static inline uint16_t vf_bb_enc_wfe(uint8_t port_mask6) {
    return (uint16_t)((VF_BB_OP_WAIT << 12u) | (1u << 11u) | (uint16_t)(port_mask6 & 0x3Fu));
}

/* 100% branchless 8-bit ALU (zero switch/jump-table mispredicts) */
static inline uint8_t vf_alu_eval(uint8_t mode, uint8_t a, uint8_t b) {
    uint8_t sh  = (uint8_t)(b & 7u);
    uint8_t cmp = (uint8_t)(((uint32_t)(a == b)) |
                            ((uint32_t)(a > b) << 1u) |
                            ((uint32_t)(a < b) << 2u));
    const uint8_t res[8] = {
        (uint8_t)(a + b),
        (uint8_t)(a - b),
        (uint8_t)(a & b),
        (uint8_t)(a | b),
        (uint8_t)(a ^ b),
        (uint8_t)((uint32_t)a << sh),
        (uint8_t)(a >> sh),
        cmp
    };
    return res[mode & 7u];
}

/* 256-slot SoA Punch-Card Pool (IDs 1..255; 0 = empty/no card) */
typedef struct vf_punchcard_pool {
    uint8_t  used[VF_BB_CARD_POOL_CAP];
    uint16_t code[VF_BB_CARD_POOL_CAP][VF_BB_CODE_LEN]; /* 128B per card */
    char     label[VF_BB_CARD_POOL_CAP][16];
    uint8_t  next_alloc;
} vf_punchcard_pool_t;

/* 64-slot SoA Analytical Drum Instance Pool */
typedef struct vf_drum_pool {
    uint8_t  used[VF_BB_MAX_DRUMS];
    uint8_t  card_id[VF_BB_MAX_DRUMS];               /* 0 = no card inserted, 1..255 = punch card */
    uint8_t  pc[VF_BB_MAX_DRUMS];                    /* 0..63 */
    uint8_t  wait_ticks[VF_BB_MAX_DRUMS];            /* >0: timed sleep */
    uint8_t  wfe_mask[VF_BB_MAX_DRUMS];              /* >0: sleeping on 6-bit port mask (0% CPU!) */
    uint8_t  paused[VF_BB_MAX_DRUMS];                /* 1 = debugger paused */
    uint8_t  regs[VF_BB_MAX_DRUMS][VF_BB_REGS];      /* R0..R7 */
    uint8_t  in_port[VF_BB_MAX_DRUMS][VF_BB_PORT_STRIDE];  /* sampled inputs (stride 8 = 1<<3) */
    uint8_t  out_port[VF_BB_MAX_DRUMS][VF_BB_PORT_STRIDE]; /* latched outputs (stride 8 = 1<<3) */
    uint16_t node_id[VF_BB_MAX_DRUMS];               /* linked redstone node */
    uint32_t total_steps[VF_BB_MAX_DRUMS];
} vf_drum_pool_t;

static inline void vf_bb_pools_init(vf_punchcard_pool_t *cp, vf_drum_pool_t *dp) {
    memset(cp, 0, sizeof(*cp));
    memset(dp, 0, sizeof(*dp));
    cp->next_alloc = 1u;
}

static inline uint8_t vf_bb_card_alloc(vf_punchcard_pool_t *cp, const char *label) {
    uint8_t cand = cp->next_alloc;
    cand = (uint8_t)(cand + (uint8_t)(cand == 0u));
    for (uint32_t k = 0u; k < VF_BB_CARD_POOL_CAP - 1u; ++k) {
        if (!cp->used[cand]) {
            cp->used[cand] = 1u;
            memset(cp->code[cand], 0, sizeof(cp->code[cand]));
            memset(cp->label[cand], 0, sizeof(cp->label[cand]));
            if (label) {
                for (int i = 0; i < 15 && label[i]; ++i) cp->label[cand][i] = label[i];
            }
            uint8_t nxt = (uint8_t)(cand + 1u);
            cp->next_alloc = (uint8_t)(nxt + (uint8_t)(nxt == 0u));
            return cand;
        }
        cand = (uint8_t)(cand + 1u);
        cand = (uint8_t)(cand + (uint8_t)(cand == 0u));
    }
    return 0u;
}

static inline void vf_bb_card_free(vf_punchcard_pool_t *cp, uint8_t cid) {
    if (cid == 0u) return;
    cp->used[cid]  = 0u;
    cp->next_alloc = cid;
}

/* Built-in 5 presets (0: Counter 0..255, 1: Blinker 10t, 2: WFE Door 0% CPU, 3: N+E->S Adder, 4: Threshold 200) */
static inline void vf_bb_card_load_preset(vf_punchcard_pool_t *cp, uint8_t cid, int preset) {
    if (cid == 0u || !cp->used[cid]) return;
    uint16_t *c = cp->code[cid];
    memset(c, 0, sizeof(cp->code[cid]));
    memset(cp->label[cid], 0, sizeof(cp->label[cid]));

    switch (preset) {
        case 0:
            /* 0..255 Counter -> Port S every 4 ticks */
            memcpy(cp->label[cid], "COUNTER_255", 12);
            c[0] = vf_bb_enc_ldi(0, 0);
            c[1] = vf_bb_enc_out(1, 0, 0, 0);               /* OUT S, R0 */
            c[2] = vf_bb_enc_alu(VF_BB_OP_ADD, 0, 0, 1, 1); /* ADD R0, R0, #1 */
            c[3] = vf_bb_enc_wait_ticks(4);
            c[4] = vf_bb_enc_jmp(1);
            break;
        case 1:
            /* Blinker: 15 <-> 0 on S every 10 ticks */
            memcpy(cp->label[cid], "BLINK_10T", 10);
            c[0] = vf_bb_enc_out(1, 0, 1, 15);
            c[1] = vf_bb_enc_wait_ticks(10);
            c[2] = vf_bb_enc_out(1, 0, 1, 0);
            c[3] = vf_bb_enc_wait_ticks(10);
            c[4] = vf_bb_enc_jmp(0);
            break;
        case 2:
            /* WFE Reactive Door: sleeps 0% CPU until Port N changes, mirrors N -> S */
            memcpy(cp->label[cid], "WFE_DOOR", 9);
            c[0] = vf_bb_enc_wfe(1u << 0u);                 /* WFE mask = N */
            c[1] = vf_bb_enc_in(0, 0);                      /* IN R0, N */
            c[2] = vf_bb_enc_out(1, 0, 0, 0);               /* OUT S, R0 */
            c[3] = vf_bb_enc_jmp(0);
            break;
        case 3:
            /* WFE Byte Adder: sleeps until N or E changes, writes (N + E) mod 256 to S */
            memcpy(cp->label[cid], "WFE_ADD_NE", 11);
            c[0] = vf_bb_enc_wfe((1u << 0u) | (1u << 2u));
            c[1] = vf_bb_enc_in(0, 0);
            c[2] = vf_bb_enc_in(1, 2);
            c[3] = vf_bb_enc_alu(VF_BB_OP_ADD, 2, 0, 0, 1);
            c[4] = vf_bb_enc_out(1, 2, 0, 0);
            c[5] = vf_bb_enc_jmp(0);
            break;
        default:
            /* Threshold Alarm: WFE on N, if N < 200 -> S=0 else S=255 */
            memcpy(cp->label[cid], "THRESH_200", 11);
            c[0] = vf_bb_enc_ldi(1, 200);
            c[1] = vf_bb_enc_wfe(1u << 0u);
            c[2] = vf_bb_enc_in(0, 0);
            c[3] = vf_bb_enc_jcond(VF_BB_OP_JLT, 0, 1, 6);
            c[4] = vf_bb_enc_ldi(2, 255);
            c[5] = vf_bb_enc_jmp(7);
            c[6] = vf_bb_enc_ldi(2, 0);
            c[7] = vf_bb_enc_out(1, 2, 0, 0);
            c[8] = vf_bb_enc_jmp(1);
            break;
    }
}

static inline uint8_t vf_bb_drum_alloc(vf_drum_pool_t *dp, uint16_t node_id) {
    for (uint8_t i = 0u; i < VF_BB_MAX_DRUMS; ++i) {
        if (!dp->used[i]) {
            dp->used[i]        = 1u;
            dp->card_id[i]     = 0u;
            dp->pc[i]          = 0u;
            dp->wait_ticks[i]  = 0u;
            dp->wfe_mask[i]    = 0u;
            dp->paused[i]      = 0u;
            dp->node_id[i]     = node_id;
            dp->total_steps[i] = 0u;
            memset(dp->regs[i], 0, VF_BB_REGS);
            memset(dp->in_port[i], 0, VF_BB_PORT_STRIDE);
            memset(dp->out_port[i], 0, VF_BB_PORT_STRIDE);
            return i;
        }
    }
    return 0xFFu;
}

static inline void vf_bb_drum_free(vf_drum_pool_t *dp, uint8_t d) {
    if (d >= VF_BB_MAX_DRUMS) return;
    dp->used[d]       = 0u;
    dp->card_id[d]    = 0u;
    dp->wait_ticks[d] = 0u;
    dp->wfe_mask[d]   = 0u;
    dp->paused[d]     = 0u;
}

static inline void vf_bb_drum_reset(vf_drum_pool_t *dp, uint8_t d) {
    if (d >= VF_BB_MAX_DRUMS || !dp->used[d]) return;
    dp->pc[d]          = 0u;
    dp->wait_ticks[d]  = 0u;
    dp->wfe_mask[d]    = 0u;
    dp->total_steps[d] = 0u;
    memset(dp->regs[d], 0, VF_BB_REGS);
    memset(dp->out_port[d], 0, VF_BB_PORT_STRIDE);
}

/* Hot inner op step: register-resident pointers, branchless ALU/JCC/IN/OUT/WAIT.
 * Returns 1 if drum yielded (WAIT/WFE), 0 to keep stepping. */
static inline int vf_bb_exec_op_fast(const uint16_t *code, uint8_t *regs,
                                     const uint8_t *in_p, uint8_t *out_p,
                                     uint8_t *io_pc, uint8_t *out_wait,
                                     uint8_t *out_wfe, int *out_changed)
{
    uint8_t  pc  = (uint8_t)(*io_pc & VF_BB_CODE_MASK);
    uint16_t ins = code[pc];
    pc = (uint8_t)((pc + 1u) & VF_BB_CODE_MASK);

    uint8_t op  = (uint8_t)(ins >> 12u);
    uint8_t rd  = (uint8_t)((ins >> 9u) & 7u);
    uint8_t ra  = (uint8_t)((ins >> 6u) & 7u);
    uint8_t imm = (uint8_t)((ins >> 5u) & 1u);
    uint8_t v5  = (uint8_t)(ins & 31u);
    uint8_t a6  = (uint8_t)(ins & 63u);

    /* Branchless ALU fast path: opcodes 4..10 map 1:1 to VF_ALU_ADD..VF_ALU_SHR (0..6) */
    uint8_t alu_op = (uint8_t)(op - VF_BB_OP_ADD);
    if (alu_op <= (uint8_t)(VF_BB_OP_SHR - VF_BB_OP_ADD)) {
        uint8_t m_imm = (uint8_t)(0u - (uint32_t)imm);
        uint8_t b     = (uint8_t)((v5 & m_imm) | (regs[v5 & 7u] & (uint8_t)~m_imm));
        regs[rd]      = vf_alu_eval(alu_op, regs[ra], b);
        *io_pc        = pc;
        return 0;
    }

    switch (op) {
        case VF_BB_OP_NOP:
            break;
        case VF_BB_OP_LDI:
            regs[rd] = (uint8_t)(ins & 0xFFu);
            break;
        case VF_BB_OP_IN: {
            uint8_t pt      = (uint8_t)(ins & 7u);
            uint8_t valid   = (uint8_t)(0u - (uint32_t)(pt < VF_BB_PORTS));
            uint8_t safe_pt = (uint8_t)(pt & valid);
            regs[rd]        = (uint8_t)(in_p[safe_pt] & valid);
            break;
        }
        case VF_BB_OP_OUT: {
            uint8_t pt      = rd;
            uint8_t m_imm   = (uint8_t)(0u - (uint32_t)imm);
            uint8_t val     = (uint8_t)((v5 & m_imm) | (regs[ra] & (uint8_t)~m_imm));
            uint8_t valid   = (uint8_t)(0u - (uint32_t)(pt < VF_BB_PORTS));
            uint8_t safe_pt = (uint8_t)(pt & valid);
            uint8_t old     = out_p[safe_pt];
            uint8_t nv      = (uint8_t)((val & valid) | (old & (uint8_t)~valid));
            out_p[safe_pt]  = nv;
            *out_changed   |= (old != nv);
            break;
        }
        case VF_BB_OP_JMP:
            pc = a6;
            break;
        case VF_BB_OP_JZ: {
            uint8_t m = (uint8_t)(0u - (uint32_t)(regs[rd] == 0u));
            pc = (uint8_t)((pc & (uint8_t)~m) | (a6 & m));
            break;
        }
        case VF_BB_OP_JNZ: {
            uint8_t m = (uint8_t)(0u - (uint32_t)(regs[rd] != 0u));
            pc = (uint8_t)((pc & (uint8_t)~m) | (a6 & m));
            break;
        }
        case VF_BB_OP_JLT: {
            uint8_t m = (uint8_t)(0u - (uint32_t)(regs[rd] < regs[ra]));
            pc = (uint8_t)((pc & (uint8_t)~m) | (a6 & m));
            break;
        }
        case VF_BB_OP_WAIT: {
            uint8_t mode  = (uint8_t)((ins >> 11u) & 1u);
            uint8_t val8  = (uint8_t)(ins & 0xFFu);
            uint8_t m_wfe = (uint8_t)(0u - (uint32_t)mode);
            uint8_t ticks = (uint8_t)(val8 + (uint8_t)(val8 == 0u));
            *out_wait     = (uint8_t)(ticks & (uint8_t)~m_wfe);
            *out_wfe      = (uint8_t)((val8 & 0x3Fu) & m_wfe);
            *io_pc        = pc;
            return 1;
        }
        default:
            break;
    }
    *io_pc = pc;
    return 0;
}

/* Execute 1 instruction on drum d (debugger single-step). Returns 1 if yielded/inactive. */
static inline int vf_bb_drum_exec_one(const vf_punchcard_pool_t *cp, vf_drum_pool_t *dp,
                                      uint8_t d, int *out_changed)
{
    if (d >= VF_BB_MAX_DRUMS || !dp->used[d]) return 1;
    uint8_t cid = dp->card_id[d];
    if (cid == 0u || !cp->used[cid]) return 1;

    int local_changed = 0;
    uint8_t pc = dp->pc[d];
    int yielded = vf_bb_exec_op_fast(cp->code[cid], dp->regs[d],
                                     dp->in_port[d], dp->out_port[d],
                                     &pc, &dp->wait_ticks[d], &dp->wfe_mask[d],
                                     &local_changed);
    dp->pc[d] = pc;
    dp->total_steps[d]++;
    if (out_changed) *out_changed |= local_changed;
    return yielded;
}

/* Step drum d for 1 tick (WFE 0% CPU sleep, timed WAIT, paused, 16 ops/tick budget).
 * Returns 1 if any latched out_port[] changed. */
static inline int vf_bb_drum_step_tick(const vf_punchcard_pool_t *cp, vf_drum_pool_t *dp,
                                       uint8_t d, uint8_t changed_port_mask)
{
    if (d >= VF_BB_MAX_DRUMS) return 0;
    uint8_t cid = dp->card_id[d];
    if (((uint8_t)(!dp->used[d]) | dp->paused[d] | (uint8_t)(cid == 0u)) != 0u) return 0;
    if (!cp->used[cid]) return 0;

    /* WFE sleep: 0% CPU until any masked port changes */
    uint8_t wfe = dp->wfe_mask[d];
    if (wfe != 0u) {
        if ((changed_port_mask & wfe) == 0u) return 0;
        dp->wfe_mask[d] = 0u;
    }
    /* Timed sleep */
    uint8_t wt = dp->wait_ticks[d];
    if (wt > 0u) {
        wt--;
        dp->wait_ticks[d] = wt;
        if (wt > 0u) return 0;
    }

    const uint16_t *code  = cp->code[cid];
    uint8_t        *regs  = dp->regs[d];
    const uint8_t  *in_p  = dp->in_port[d];
    uint8_t        *out_p = dp->out_port[d];
    uint8_t         pc    = dp->pc[d];
    uint32_t        steps = 0u;
    int             out_changed = 0;

    for (uint32_t k = 0u; k < VF_BB_OPS_PER_TICK; ++k) {
        steps++;
        if (vf_bb_exec_op_fast(code, regs, in_p, out_p, &pc,
                               &dp->wait_ticks[d], &dp->wfe_mask[d],
                               &out_changed)) {
            break;
        }
    }
    dp->pc[d]           = pc;
    dp->total_steps[d] += steps;
    return out_changed;
}

/* ============================================================================
 * Procedural 16x16 Pixel-Art Generator for 8B Blocks (Cold Startup Path)
 *  - Colored pin terminals: White/Gray=A/D, Steel=B, Gold=SEL/CLK, Red=OUT
 *  - Verified 3x5 octal glyphs on ALU top: + - & | ^ < > =
 * ============================================================================ */
void vf_bb_gen_tex16(uint32_t layer, uint8_t rgba[1024]);
void vf_bb_gen_tex16_scalar(uint32_t layer, uint8_t rgba[1024]);

#endif /* VF_BABBAGE_H */
