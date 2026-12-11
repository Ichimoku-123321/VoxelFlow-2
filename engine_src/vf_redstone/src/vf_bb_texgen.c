#include "vf_babbage.h"

static inline uint8_t vf_bb_clamp_u8(int v) {
    v &= ~(v >> 31);
    return (uint8_t)(v > 255 ? 255 : v);
}

static inline void vf_bb_put_px(uint8_t rgba[1024], int x, int y,
                                uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if ((unsigned)x >= 16u || (unsigned)y >= 16u) return;
    int idx = (y * 16 + x) * 4;
    rgba[idx + 0] = r; rgba[idx + 1] = g; rgba[idx + 2] = b; rgba[idx + 3] = a;
}

static inline void vf_bb_fill_plate_base(uint8_t rgba[1024], uint8_t r0, uint8_t g0, uint8_t b0) {
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            int border = (x == 0 || x == 15 || y == 0 || y == 15);
            int noise  = (((x * 37 + y * 17) & 7) - 3) * 3;
            int delta  = border ? -35 : noise;
            vf_bb_put_px(rgba, x, y,
                         vf_bb_clamp_u8((int)r0 + delta),
                         vf_bb_clamp_u8((int)g0 + delta),
                         vf_bb_clamp_u8((int)b0 + delta), 255u);
        }
    }
    /* Pin terminals: Top(N)=Red OUT, Bottom(S)=White A/D, Left(W)=Steel B, Right(E)=Gold SEL/CLK */
    for (int i = 6; i <= 9; ++i) {
        vf_bb_put_px(rgba, i, 1,  235, 35, 25, 255);
        vf_bb_put_px(rgba, i, 2,  255, 70, 50, 255);
        vf_bb_put_px(rgba, i, 14, 225, 225, 230, 255);
        vf_bb_put_px(rgba, 1, i,  165, 190, 225, 255);
        vf_bb_put_px(rgba, 14, i, 240, 195, 45, 255);
    }
}

static inline void vf_bb_stamp_glyph3x5(uint8_t rgba[1024], int ox, int oy, uint8_t mode,
                                        uint8_t r, uint8_t g, uint8_t b)
{
    /* 3x5 bitmaps as 5-digit octal literals (1 octal digit = 1 3-bit row) */
    static const uint16_t GLYPHS[8] = {
        002720u, /* + : 000 010 111 010 000 */
        000700u, /* - : 000 000 111 000 000 */
        025256u, /* & : 010 101 010 101 110 */
        022222u, /* | : 010 010 010 010 010 */
        025000u, /* ^ : 010 101 000 000 000 */
        012421u, /* < : 001 010 100 010 001 */
        042124u, /* > : 100 010 001 010 100 */
        007070u  /* = : 000 111 000 111 000 */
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

void vf_bb_gen_tex16(uint32_t layer, uint8_t rgba[1024]) {
    memset(rgba, 0, 1024u);
    if (layer == VF_RS8B_TEX_BUS_OFF || layer == VF_RS8B_TEX_BUS_ON) {
        int on = (layer == VF_RS8B_TEX_BUS_ON);
        for (int y = 0; y < 16; ++y) {
            uint8_t stripe = ((y & 3) == 0) ? 20u : 0u;
            for (int x = 0; x < 16; ++x) {
                if (x >= 5 && x <= 10) {
                    vf_bb_put_px(rgba, x, y,
                                 on ? (uint8_t)(235u + stripe) : (uint8_t)(110u + stripe),
                                 on ? 35u : 15u,
                                 on ? 20u : 15u, 255u);
                } else if (x == 4 || x == 11) {
                    vf_bb_put_px(rgba, x, y, 130, 136, 145, 255);
                }
            }
        }
    } else if (layer == VF_RS8B_TEX_MUX) {
        vf_bb_fill_plate_base(rgba, 128, 130, 138);
        for (int i = 3; i <= 8; ++i) {
            vf_bb_put_px(rgba, 7, i, 210, 40, 30, 255);
            vf_bb_put_px(rgba, 8, i, 210, 40, 30, 255);
        }
        for (int i = 0; i < 4; ++i) {
            vf_bb_put_px(rgba, 7 - i, 9 + i, 210, 40, 30, 255);
            vf_bb_put_px(rgba, 8 + i, 9 + i, 240, 195, 45, 255);
        }
    } else if (layer == VF_RS8B_TEX_REG) {
        vf_bb_fill_plate_base(rgba, 118, 126, 142);
        /* REG pin color sync: CLK (gold) on Left/W (side_drv), RST (steel-blue) on Right/E (c_drv) */
        for (int y = 6; y <= 9; ++y) {
            for (int x = 0; x <= 2; ++x)   vf_bb_put_px(rgba, x, y, 240, 195, 45, 255);
            for (int x = 13; x <= 15; ++x) vf_bb_put_px(rgba, x, y, 95, 165, 225, 255);
        }
        for (int y = 5; y <= 10; ++y) {
            for (int x = 4; x <= 11; ++x) {
                int rim = (x == 4 || x == 11 || y == 5 || y == 10);
                vf_bb_put_px(rgba, x, y, rim ? 55 : 220, rim ? 60 : 50, rim ? 70 : 40, 255);
            }
        }
    } else if (layer == VF_RS8B_TEX_DRUM_SIDE || layer == VF_RS8B_TEX_DRUM_TOP) {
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
        vf_bb_put_px(rgba, 7, 2, 255, 50, 30, 255);
        vf_bb_put_px(rgba, 8, 2, 255, 50, 30, 255);
    } else if (layer == VF_RS8B_TEX_PUNCHCARD) {
        for (int y = 2; y <= 13; ++y) {
            for (int x = 1; x <= 14; ++x) {
                if (x == 1 && y == 2) continue;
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

