#include "vf_render.h"
#include <string.h>

/* ============================================================================
 * Colored 3D Flood-Fill Light Solver (8 KB/section, Zero Heap Allocations)
 * ============================================================================ */

void vf_light_clear(vf_light_section_t *ls) {
    memset(ls->cells, 0, sizeof(ls->cells));
}

void vf_light_add_emitter(vf_light_section_t *ls, uint32_t x, uint32_t y, uint32_t z,
                          uint8_t r4, uint8_t g4, uint8_t b4, uint8_t sky4)
{
    if (x >= 16 || y >= 16 || z >= 16) return;
    uint32_t idx = (y << 8) | (z << 4) | x;
    uint16_t val = (uint16_t)((r4 & 15u) | ((g4 & 15u) << 4) | ((b4 & 15u) << 8) | ((sky4 & 15u) << 12));
    ls->cells[idx] = val;
}

void vf_light_solve_floodfill(vf_light_section_t *ls) {
    uint16_t queue[VF_LIGHT_QUEUE_CAP];
    uint32_t head = 0, tail = 0;

    for (uint32_t i = 0; i < VF_CHUNK_VOXELS; ++i) {
        if (ls->cells[i] != 0) {
            queue[tail] = (uint16_t)i;
            tail = (tail + 1u) & (VF_LIGHT_QUEUE_CAP - 1u);
        }
    }

    static const int8_t DX[6] = {  1, -1,  0,  0,  0,  0 };
    static const int8_t DY[6] = {  0,  0,  1, -1,  0,  0 };
    static const int8_t DZ[6] = {  0,  0,  0,  0,  1, -1 };

    while (head != tail) {
        uint32_t idx = queue[head];
        head = (head + 1u) & (VF_LIGHT_QUEUE_CAP - 1u);

        uint16_t c = ls->cells[idx];
        uint32_t r = (c & 15u), g = ((c >> 4) & 15u), b = ((c >> 8) & 15u), s = ((c >> 12) & 15u);
        if ((r | g | b | s) <= 1u) continue;

        uint32_t x = idx & 15u, z = (idx >> 4) & 15u, y = (idx >> 8) & 15u;

        uint32_t nr = (r > 1u) ? (r - 1u) : 0u;
        uint32_t ng = (g > 1u) ? (g - 1u) : 0u;
        uint32_t nb = (b > 1u) ? (b - 1u) : 0u;
        uint32_t ns = (s > 1u) ? (s - 1u) : 0u;

        for (int dir = 0; dir < 6; ++dir) {
            int nx = (int)x + DX[dir];
            int ny = (int)y + DY[dir];
            int nz = (int)z + DZ[dir];
            if ((uint32_t)nx >= 16u || (uint32_t)ny >= 16u || (uint32_t)nz >= 16u) continue;

            /* Skip opaque blocks */
            if ((ls->opaque_rows[ny][nz] >> nx) & 1u) continue;

            uint32_t nidx = ((uint32_t)ny << 8) | ((uint32_t)nz << 4) | (uint32_t)nx;
            uint16_t nc   = ls->cells[nidx];

            uint32_t cr = (nc & 15u), cg = ((nc >> 4) & 15u), cb = ((nc >> 8) & 15u), cs = ((nc >> 12) & 15u);
            uint32_t mr = (nr > cr) ? nr : cr;
            uint32_t mg = (ng > cg) ? ng : cg;
            uint32_t mb = (nb > cb) ? nb : cb;
            uint32_t ms = (ns > cs) ? ns : cs;

            uint16_t updated = (uint16_t)(mr | (mg << 4) | (mb << 8) | (ms << 12));
            if (updated != nc) {
                ls->cells[nidx] = updated;
                uint32_t next_tail = (tail + 1u) & (VF_LIGHT_QUEUE_CAP - 1u);
                if (next_tail != head) {
                    queue[tail] = (uint16_t)nidx;
                    tail = next_tail;
                }
            }
        }
    }
}

/* ============================================================================
 * Fast C11 BC1 (DXT1) 8:1 Texture Compressor (4x4 block -> 8 bytes)
 * ============================================================================ */

static inline uint16_t vf_rgb888_to_565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

size_t vf_compress_rgba_to_bc1(const uint8_t *rgba, uint32_t width, uint32_t height, uint8_t *out_bc1) {
    size_t written = 0;
    for (uint32_t by = 0; by < height; by += 4) {
        for (uint32_t bx = 0; bx < width; bx += 4) {
            uint8_t min_r = 255, min_g = 255, min_b = 255;
            uint8_t max_r = 0,   max_g = 0,   max_b = 0;
            int min_l = 1000000, max_l = -1;
            int has_alpha = 0;

            uint8_t blk_r[16], blk_g[16], blk_b[16], blk_a[16];
            for (uint32_t py = 0; py < 4; ++py) {
                for (uint32_t px = 0; px < 4; ++px) {
                    uint32_t i = ((by + py) * width + (bx + px)) * 4u;
                    uint8_t r = rgba[i + 0], g = rgba[i + 1], b = rgba[i + 2], a = rgba[i + 3];
                    uint32_t k = py * 4u + px;
                    blk_r[k] = r; blk_g[k] = g; blk_b[k] = b; blk_a[k] = a;
                    if (a < 128) { has_alpha = 1; continue; }

                    int luma = 77 * r + 150 * g + 29 * b;
                    if (luma < min_l) { min_l = luma; min_r = r; min_g = g; min_b = b; }
                    if (luma > max_l) { max_l = luma; max_r = r; max_g = g; max_b = b; }
                }
            }
            if (max_l < 0) { min_r = max_r = min_g = max_g = min_b = max_b = 0; min_l = max_l = 0; }

            uint16_t c0 = vf_rgb888_to_565(max_r, max_g, max_b);
            uint16_t c1 = vf_rgb888_to_565(min_r, min_g, min_b);
            uint32_t indices = 0;
            int span = max_l - min_l;

            if (has_alpha) {
                /* BC1 1-bit alpha mode: c0 <= c1 -> index 3 is transparent (0,0,0,0) */
                if (c0 > c1) { uint16_t tmp = c0; c0 = c1; c1 = tmp; }
                for (uint32_t k = 0; k < 16; ++k) {
                    uint8_t idx = 0;
                    if (blk_a[k] < 128) {
                        idx = 3;
                    } else if (span > 0 && c0 != c1) {
                        int luma = 77 * blk_r[k] + 150 * blk_g[k] + 29 * blk_b[k];
                        int t = ((luma - min_l) * 2 + (span >> 1)) / span;
                        /* c0=min, c1=max, 2=mid */
                        idx = (t <= 0) ? 0 : (t >= 2 ? 1 : 2);
                    }
                    indices |= ((uint32_t)idx) << (k * 2u);
                }
            } else {
                if (c0 < c1) { uint16_t tmp = c0; c0 = c1; c1 = tmp; }
                if (span > 0 && c0 != c1) {
                    for (uint32_t k = 0; k < 16; ++k) {
                        int luma = 77 * blk_r[k] + 150 * blk_g[k] + 29 * blk_b[k];
                        int t = ((luma - min_l) * 3 + (span >> 1)) / span;
                        if (t < 0) t = 0;
                        if (t > 3) t = 3;
                        static const uint8_t LUT[4] = { 1, 3, 2, 0 };
                        indices |= ((uint32_t)LUT[t]) << (k * 2u);
                    }
                }
            }

            out_bc1[written + 0] = (uint8_t)(c0 & 0xFFu);
            out_bc1[written + 1] = (uint8_t)(c0 >> 8);
            out_bc1[written + 2] = (uint8_t)(c1 & 0xFFu);
            out_bc1[written + 3] = (uint8_t)(c1 >> 8);
            out_bc1[written + 4] = (uint8_t)(indices & 0xFFu);
            out_bc1[written + 5] = (uint8_t)((indices >> 8) & 0xFFu);
            out_bc1[written + 6] = (uint8_t)((indices >> 16) & 0xFFu);
            out_bc1[written + 7] = (uint8_t)((indices >> 24) & 0xFFu);
            written += 8;
        }
    }
    return written;
}
