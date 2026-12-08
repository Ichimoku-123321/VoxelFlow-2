#ifndef VF_BABBAGE_H
#define VF_BABBAGE_H

/* ============================================================================
 * VoxelFlow 8B/20 REDSTONE — Babbage Analytical Drum, Punch-Card Pool & 8B Textures
 *  - Pure C11 DOD, zero OOP, zero heap allocations, all sizes powers of 2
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

/* 8B Procedural Texture Layer Map (1336..1351, 16 layers = 1 << 4) */
#define VF_RS8B_TEX_BASE       1336u
#define VF_RS8B_TEX_BUS_OFF    1336u
#define VF_RS8B_TEX_BUS_ON     1337u
#define VF_RS8B_TEX_MUX        1338u
#define VF_RS8B_TEX_REG        1339u
#define VF_RS8B_TEX_DRUM_SIDE  1340u
#define VF_RS8B_TEX_DRUM_TOP   1341u
#define VF_RS8B_TEX_PUNCHCARD  1342u
#define VF_RS8B_TEX_ALU_BASE   1344u /* 1344..1351: 8 ALU modes (+ - & | ^ < > =) */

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

/* 8 ALU block modes (1 << 3) */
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
    return (uint16_t)((VF_BB_OP_WAIT << 12u) | (uint16_t)(ticks ? ticks : 1u));
}
static inline uint16_t vf_bb_enc_wfe(uint8_t port_mask6) {
    return (uint16_t)((VF_BB_OP_WAIT << 12u) | (1u << 11u) | (uint16_t)(port_mask6 & 0x3Fu));
}

static inline uint8_t vf_alu_eval(uint8_t mode, uint8_t a, uint8_t b) {
    switch (mode & 7u) {
        case VF_ALU_ADD: return (uint8_t)((a + b) & 0xFFu);
        case VF_ALU_SUB: return (uint8_t)((a - b) & 0xFFu);
        case VF_ALU_AND: return (uint8_t)(a & b);
        case VF_ALU_OR:  return (uint8_t)(a | b);
        case VF_ALU_XOR: return (uint8_t)(a ^ b);
        case VF_ALU_SHL: return (uint8_t)((a << (b & 7u)) & 0xFFu);
        case VF_ALU_SHR: return (uint8_t)(a >> (b & 7u));
        case VF_ALU_CMP: return (uint8_t)((a == b ? 1u : 0u) | (a > b ? 2u : 0u) | (a < b ? 4u : 0u));
        default:         return 0u;
    }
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
    uint8_t  in_port[VF_BB_MAX_DRUMS][VF_BB_PORTS];  /* sampled inputs */
    uint8_t  out_port[VF_BB_MAX_DRUMS][VF_BB_PORTS]; /* latched outputs (persist during WAIT/WFE!) */
    uint16_t node_id[VF_BB_MAX_DRUMS];               /* linked redstone node */
    uint32_t total_steps[VF_BB_MAX_DRUMS];
} vf_drum_pool_t;

static inline void vf_bb_pools_init(vf_punchcard_pool_t *cp, vf_drum_pool_t *dp) {
    memset(cp, 0, sizeof(*cp));
    memset(dp, 0, sizeof(*dp));
    cp->next_alloc = 1u;
}

static inline uint8_t vf_bb_card_alloc(vf_punchcard_pool_t *cp, const char *label) {
    for (uint32_t k = 0u; k < VF_BB_CARD_POOL_CAP - 1u; ++k) {
        uint8_t cand = (uint8_t)(((uint32_t)(cp->next_alloc - 1u + k) % (VF_BB_CARD_POOL_CAP - 1u)) + 1u);
        if (!cp->used[cand]) {
            cp->used[cand] = 1u;
            memset(cp->code[cand], 0, sizeof(cp->code[cand]));
            memset(cp->label[cand], 0, sizeof(cp->label[cand]));
            if (label) {
                for (int i = 0; i < 15 && label[i]; ++i) cp->label[cand][i] = label[i];
            }
            cp->next_alloc = (uint8_t)((cand % (VF_BB_CARD_POOL_CAP - 1u)) + 1u);
            return cand;
        }
    }
    return 0u;
}

/* Built-in 5 presets (0: Counter 0..255, 1: Blinker 10t, 2: WFE Door 0% CPU, 3: N+E->S Adder, 4: Auto Comparator) */
static inline void vf_bb_card_load_preset(vf_punchcard_pool_t *cp, uint8_t cid, int preset) {
    if (cid == 0u || !cp->used[cid]) return;
    uint16_t *c = cp->code[cid];
    memset(c, 0, sizeof(cp->code[cid]));
    if (preset == 0) {
        /* 0..255 Counter -> Port S every 4 ticks */
        memcpy(cp->label[cid], "COUNTER_255", 12);
        c[0] = vf_bb_enc_ldi(0, 0);
        c[1] = vf_bb_enc_out(1, 0, 0, 0);          /* OUT S, R0 */
        c[2] = vf_bb_enc_alu(VF_BB_OP_ADD, 0, 0, 1, 1); /* ADD R0, R0, #1 */
        c[3] = vf_bb_enc_wait_ticks(4);
        c[4] = vf_bb_enc_jmp(1);
    } else if (preset == 1) {
        /* Blinker: 15 <-> 0 on S every 10 ticks */
        memcpy(cp->label[cid], "BLINK_10T", 10);
        c[0] = vf_bb_enc_out(1, 0, 1, 15);
        c[1] = vf_bb_enc_wait_ticks(10);
        c[2] = vf_bb_enc_out(1, 0, 1, 0);
        c[3] = vf_bb_enc_wait_ticks(10);
        c[4] = vf_bb_enc_jmp(0);
    } else if (preset == 2) {
        /* WFE Reactive Door: sleeps 0% CPU until Port N changes, mirrors N -> S */
        memcpy(cp->label[cid], "WFE_DOOR", 9);
        c[0] = vf_bb_enc_wfe(1u << 0u);            /* WFE mask = N */
        c[1] = vf_bb_enc_in(0, 0);                 /* IN R0, N */
        c[2] = vf_bb_enc_out(1, 0, 0, 0);          /* OUT S, R0 */
        c[3] = vf_bb_enc_jmp(0);
    } else if (preset == 3) {
        /* WFE Byte Adder: sleeps until N or E changes, writes (N + E) mod 256 to S */
        memcpy(cp->label[cid], "WFE_ADD_NE", 11);
        c[0] = vf_bb_enc_wfe((1u << 0u) | (1u << 2u));
        c[1] = vf_bb_enc_in(0, 0);
        c[2] = vf_bb_enc_in(1, 2);
        c[3] = vf_bb_enc_alu(VF_BB_OP_ADD, 2, 0, 0, 1);
        c[4] = vf_bb_enc_out(1, 2, 0, 0);
        c[5] = vf_bb_enc_jmp(0);
    } else {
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
    }
}

static inline uint8_t vf_bb_drum_alloc(vf_drum_pool_t *dp, uint16_t node_id) {
    for (uint8_t i = 0u; i < VF_BB_MAX_DRUMS; ++i) {
        if (!dp->used[i]) {
            dp->used[i]       = 1u;
            dp->card_id[i]    = 0u;
            dp->pc[i]         = 0u;
            dp->wait_ticks[i] = 0u;
            dp->wfe_mask[i]   = 0u;
            dp->paused[i]     = 0u;
            dp->node_id[i]    = node_id;
            dp->total_steps[i]= 0u;
            memset(dp->regs[i], 0, VF_BB_REGS);
            memset(dp->in_port[i], 0, VF_BB_PORTS);
            memset(dp->out_port[i], 0, VF_BB_PORTS);
            return i;
        }
    }
    return 0xFFu;
}

static inline void vf_bb_drum_reset(vf_drum_pool_t *dp, uint8_t d) {
    if (d >= VF_BB_MAX_DRUMS || !dp->used[d]) return;
    dp->pc[d]         = 0u;
    dp->wait_ticks[d] = 0u;
    dp->wfe_mask[d]   = 0u;
    dp->total_steps[d]= 0u;
    memset(dp->regs[d], 0, VF_BB_REGS);
    memset(dp->out_port[d], 0, VF_BB_PORTS);
}

/* Execute 1 instruction on drum d. Returns 1 if drum yielded (WAIT/WFE/no-card), 0 to keep stepping. */
static inline int vf_bb_drum_exec_one(const vf_punchcard_pool_t *cp, vf_drum_pool_t *dp,
                                      uint8_t d, int *out_changed)
{
    uint8_t cid = dp->card_id[d];
    if (cid == 0u || !cp->used[cid]) return 1;
    uint16_t ins = cp->code[cid][dp->pc[d] & VF_BB_CODE_MASK];
    dp->pc[d] = (uint8_t)((dp->pc[d] + 1u) & VF_BB_CODE_MASK);
    dp->total_steps[d]++;

    uint8_t op  = (uint8_t)(ins >> 12u);
    uint8_t rd  = (uint8_t)((ins >> 9u) & 7u);
    uint8_t ra  = (uint8_t)((ins >> 6u) & 7u);
    uint8_t imm = (uint8_t)((ins >> 5u) & 1u);
    uint8_t v5  = (uint8_t)(ins & 31u);
    uint8_t a6  = (uint8_t)(ins & 63u);
    uint8_t b   = imm ? v5 : dp->regs[d][v5 & 7u];

    switch (op) {
        case VF_BB_OP_NOP: break;
        case VF_BB_OP_LDI: dp->regs[d][rd] = (uint8_t)(ins & 0xFFu); break;
        case VF_BB_OP_IN: {
            uint8_t pt = (uint8_t)(ins & 7u);
            dp->regs[d][rd] = (pt < VF_BB_PORTS) ? dp->in_port[d][pt] : 0u;
            break;
        }
        case VF_BB_OP_OUT: {
            uint8_t pt = rd;
            uint8_t val = imm ? v5 : dp->regs[d][ra];
            if (pt < VF_BB_PORTS && dp->out_port[d][pt] != val) {
                dp->out_port[d][pt] = val;
                if (out_changed) *out_changed = 1;
            }
            break;
        }
        case VF_BB_OP_ADD: dp->regs[d][rd] = (uint8_t)((dp->regs[d][ra] + b) & 0xFFu); break;
        case VF_BB_OP_SUB: dp->regs[d][rd] = (uint8_t)((dp->regs[d][ra] - b) & 0xFFu); break;
        case VF_BB_OP_AND: dp->regs[d][rd] = (uint8_t)(dp->regs[d][ra] & b); break;
        case VF_BB_OP_OR:  dp->regs[d][rd] = (uint8_t)(dp->regs[d][ra] | b); break;
        case VF_BB_OP_XOR: dp->regs[d][rd] = (uint8_t)(dp->regs[d][ra] ^ b); break;
        case VF_BB_OP_SHL: dp->regs[d][rd] = (uint8_t)((dp->regs[d][ra] << (b & 7u)) & 0xFFu); break;
        case VF_BB_OP_SHR: dp->regs[d][rd] = (uint8_t)(dp->regs[d][ra] >> (b & 7u)); break;
        case VF_BB_OP_JMP: dp->pc[d] = a6; break;
        case VF_BB_OP_JZ:  if (dp->regs[d][rd] == 0u) dp->pc[d] = a6; break;
        case VF_BB_OP_JNZ: if (dp->regs[d][rd] != 0u) dp->pc[d] = a6; break;
        case VF_BB_OP_JLT: if (dp->regs[d][rd] < dp->regs[d][ra]) dp->pc[d] = a6; break;
        case VF_BB_OP_WAIT: {
            uint8_t mode = (uint8_t)((ins >> 11u) & 1u);
            uint8_t val8 = (uint8_t)(ins & 0xFFu);
            if (mode == 0u) {
                dp->wait_ticks[d] = val8 ? val8 : 1u;
            } else {
                dp->wfe_mask[d] = (uint8_t)(val8 & 0x3Fu);
            }
            return 1;
        }
        default: break;
    }
    return 0;
}

/* Step drum d for 1 tick (respects WFE 0% CPU sleep, timed WAIT, paused, and 16 ops/tick budget).
 * Returns 1 if any latched out_port[] changed. */
static inline int vf_bb_drum_step_tick(const vf_punchcard_pool_t *cp, vf_drum_pool_t *dp,
                                       uint8_t d, uint8_t changed_port_mask)
{
    if (d >= VF_BB_MAX_DRUMS || !dp->used[d] || dp->paused[d]) return 0;
    if (dp->card_id[d] == 0u) return 0;

    /* WFE sleep: 0% CPU until any masked port changes! */
    if (dp->wfe_mask[d] != 0u) {
        if ((changed_port_mask & dp->wfe_mask[d]) == 0u) return 0;
        dp->wfe_mask[d] = 0u;
    }
    /* Timed sleep */
    if (dp->wait_ticks[d] > 0u) {
        dp->wait_ticks[d]--;
        if (dp->wait_ticks[d] > 0u) return 0;
    }

    int out_changed = 0;
    for (uint32_t k = 0u; k < VF_BB_OPS_PER_TICK; ++k) {
        if (vf_bb_drum_exec_one(cp, dp, d, &out_changed)) break;
    }
    return out_changed;
}

/* ============================================================================
 * Procedural 16x16 Pixel-Art Generator for 8B Blocks (Zero External Assets Needed)
 *  - Colored pin terminals: White/Gray=A/D, Gold=SEL/CLK, Red=OUT
 *  - Crisp 3x5 glyphs on ALU top: + - & | ^ < > =
 * ============================================================================ */
static inline void vf_bb_put_px(uint8_t rgba[1024], int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (x < 0 || x >= 16 || y < 0 || y >= 16) return;
    int idx = (y * 16 + x) * 4;
    rgba[idx + 0] = r; rgba[idx + 1] = g; rgba[idx + 2] = b; rgba[idx + 3] = a;
}

static inline void vf_bb_fill_plate_base(uint8_t rgba[1024], uint8_t r0, uint8_t g0, uint8_t b0) {
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            int border = (x == 0 || x == 15 || y == 0 || y == 15);
            int noise = (((x * 37 + y * 17) & 7) - 3) * 3;
            int r = (int)r0 + (border ? -35 : noise);
            int g = (int)g0 + (border ? -35 : noise);
            int b = (int)b0 + (border ? -35 : noise);
            vf_bb_put_px(rgba, x, y,
                         (uint8_t)(r < 0 ? 0 : (r > 255 ? 255 : r)),
                         (uint8_t)(g < 0 ? 0 : (g > 255 ? 255 : g)),
                         (uint8_t)(b < 0 ? 0 : (b > 255 ? 255 : b)), 255u);
        }
    }
    /* Pin terminals: Top(N)=Red OUT, Bottom(S)=White A/D, Left(W)=Silver B, Right(E)=Gold SEL/CLK */
    for (int i = 6; i <= 9; ++i) {
        vf_bb_put_px(rgba, i, 1,  235, 35, 25, 255);  /* OUT (Red) */
        vf_bb_put_px(rgba, i, 2,  255, 70, 50, 255);
        vf_bb_put_px(rgba, i, 14, 225, 225, 230, 255);/* A/D (White) */
        vf_bb_put_px(rgba, 1, i,  165, 190, 225, 255);/* B (Steel-blue) */
        vf_bb_put_px(rgba, 14, i, 240, 195, 45, 255); /* SEL/CLK (Gold) */
    }
}

static inline void vf_bb_stamp_glyph3x5(uint8_t rgba[1024], int ox, int oy, uint8_t mode,
                                        uint8_t r, uint8_t g, uint8_t b)
{
    /* 3x5 bitmaps packed in 15 bits (row-major) for + - & | ^ < > = */
    static const uint16_t GLYPHS[8] = {
        0x0BA0u, /* + : 000 010 111 010 000 */
        0x01C0u, /* - : 000 000 111 000 000 */
        0x2D5Eu, /* & : 010 101 010 101 110 */
        0x2492u, /* | : 010 010 010 010 010 */
        0x2A00u, /* ^ : 010 101 000 000 000 */
        0x1514u, /* < : 001 010 100 010 001 */
        0x4494u, /* > : 100 010 001 010 100 */
        0x0E38u  /* = : 000 111 000 111 000 */
    };
    uint16_t bits = GLYPHS[mode & 7u];
    for (int row = 0; row < 5; ++row) {
        for (int col = 0; col < 3; ++col) {
            if ((bits >> (14 - (row * 3 + col))) & 1u) {
                vf_bb_put_px(rgba, ox + col, oy + row, r, g, b, 255u);
            }
        }
    }
}

static inline void vf_bb_gen_tex16(uint32_t layer, uint8_t rgba[1024]) {
    memset(rgba, 0, 1024u);
    if (layer == VF_RS8B_TEX_BUS_OFF || layer == VF_RS8B_TEX_BUS_ON) {
        int on = (layer == VF_RS8B_TEX_BUS_ON);
        for (int y = 0; y < 16; ++y) {
            for (int x = 0; x < 16; ++x) {
                int core = (x >= 5 && x <= 10);
                int rim  = (x == 4 || x == 11);
                if (core) {
                    uint8_t stripe = ((y & 3) == 0) ? 20u : 0u;
                    vf_bb_put_px(rgba, x, y,
                                 on ? (uint8_t)(235u + stripe) : (uint8_t)(110u + stripe),
                                 on ? 35u : 15u,
                                 on ? 20u : 15u, 255u);
                } else if (rim) {
                    vf_bb_put_px(rgba, x, y, 130, 136, 145, 255);
                }
            }
        }
    } else if (layer == VF_RS8B_TEX_MUX) {
        vf_bb_fill_plate_base(rgba, 128, 130, 138);
        /* Y-fork trace inside MUX */
        for (int i = 3; i <= 8; ++i) vf_bb_put_px(rgba, 7, i, 210, 40, 30, 255), vf_bb_put_px(rgba, 8, i, 210, 40, 30, 255);
        for (int i = 0; i < 4; ++i) {
            vf_bb_put_px(rgba, 7 - i, 9 + i, 210, 40, 30, 255);
            vf_bb_put_px(rgba, 8 + i, 9 + i, 240, 195, 45, 255);
        }
    } else if (layer == VF_RS8B_TEX_REG) {
        vf_bb_fill_plate_base(rgba, 118, 126, 142);
        /* 8-bit register cell window */
        for (int y = 5; y <= 10; ++y)
            for (int x = 4; x <= 11; ++x)
                vf_bb_put_px(rgba, x, y, (x == 4 || x == 11 || y == 5 || y == 10) ? 55 : 220,
                             (x == 4 || x == 11 || y == 5 || y == 10) ? 60 : 50,
                             (x == 4 || x == 11 || y == 5 || y == 10) ? 70 : 40, 255);
    } else if (layer == VF_RS8B_TEX_DRUM_SIDE || layer == VF_RS8B_TEX_DRUM_TOP) {
        /* Analytical Babbage Drum: dark iron chassis + perforated bronze/steel cylinder */
        for (int y = 0; y < 16; ++y) {
            for (int x = 0; x < 16; ++x) {
                int rim = (x <= 1 || x >= 14 || y <= 1 || y >= 14);
                if (rim) {
                    vf_bb_put_px(rgba, x, y, 64, 68, 76, 255);
                } else if (layer == VF_RS8B_TEX_DRUM_TOP) {
                    int hole = (((x - 2) % 3 == 1) && ((y - 2) % 3 == 1));
                    vf_bb_put_px(rgba, x, y, hole ? 32 : 196, hole ? 28 : 174, hole ? 24 : 128, 255);
                } else {
                    int band = (y >= 4 && y <= 11);
                    int hole = band && (((x + y) & 3) == 0);
                    vf_bb_put_px(rgba, x, y,
                                 band ? (hole ? 35 : 185) : 92,
                                 band ? (hole ? 30 : 152) : 96,
                                 band ? (hole ? 28 : 104) : 104, 255);
                }
            }
        }
        /* Status LED */
        vf_bb_put_px(rgba, 7, 2, 255, 50, 30, 255);
        vf_bb_put_px(rgba, 8, 2, 255, 50, 30, 255);
    } else if (layer == VF_RS8B_TEX_PUNCHCARD) {
        /* Cream punch card with punched binary holes */
        for (int y = 2; y <= 13; ++y) {
            for (int x = 1; x <= 14; ++x) {
                if (x == 1 && y == 2) continue; /* classic clipped top-left corner */
                int border = (x == 1 || x == 14 || y == 2 || y == 13);
                int hole = (!border && (y == 5 || y == 8 || y == 10) && ((x * 5 + y * 3) & 3) == 0);
                vf_bb_put_px(rgba, x, y,
                             hole ? 42 : (border ? 178 : 234),
                             hole ? 36 : (border ? 156 : 216),
                             hole ? 32 : (border ? 118 : 172), 255);
            }
        }
    } else if (layer >= VF_RS8B_TEX_ALU_BASE && layer < VF_RS8B_TEX_ALU_BASE + 8u) {
        vf_bb_fill_plate_base(rgba, 122, 122, 130);
        for (int y = 4; y <= 11; ++y)
            for (int x = 4; x <= 11; ++x)
                vf_bb_put_px(rgba, x, y, 42, 44, 52, 255);
        vf_bb_stamp_glyph3x5(rgba, 6, 5, (uint8_t)(layer - VF_RS8B_TEX_ALU_BASE), 255, 95, 55);
    }
}

#endif /* VF_BABBAGE_H */
