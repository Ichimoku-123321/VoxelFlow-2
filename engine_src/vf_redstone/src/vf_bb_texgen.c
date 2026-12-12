#include "vf_babbage.h"
#include <math.h>

#if (defined(__GNUC__) || defined(__clang__)) && (defined(__x86_64__) || defined(_M_X64))
#  include <immintrin.h>
#  define VF_TEXGEN_HAS_X86_AVX1 1
#else
#  define VF_TEXGEN_HAS_X86_AVX1 0
#endif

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

/* Scalar reference for HELM (brass wheel on dark oak) and IMU (gyroscope navigator) */
static void vf_bb_gen_helm_scalar(uint8_t rgba[1024]) {
    for (int y = 0; y < 16; ++y) {
        float dy = (float)y - 7.5f;
        int groove = (y == 4 || y == 11);
        for (int x = 0; x < 16; ++x) {
            float dx = (float)x - 7.5f;
            float r2 = dx * dx + dy * dy;
            float adx = fabsf(dx), ady = fabsf(dy);
            float ad1 = fabsf(dx - dy), ad2 = fabsf(dx + dy);
            float r = groove ? 68.0f : 86.0f;
            float g = groove ? 42.0f : 54.0f;
            float b = groove ? 24.0f : 32.0f;
            int spoke = (r2 <= 42.25f) && (adx <= 0.75f || ady <= 0.75f || ad1 <= 0.75f || ad2 <= 0.75f);
            if (spoke)                        { r = 196.0f; g = 154.0f; b = 58.0f; }
            if (r2 >= 18.0f && r2 <= 30.25f)  { r = 226.0f; g = 184.0f; b = 72.0f; }
            if (r2 <= 4.5f)                   { r = 242.0f; g = 204.0f; b = 88.0f; }
            if (r2 <= 1.25f)                  { r = 58.0f;  g = 62.0f;  b = 70.0f; }
            if (x == 0 || x == 15 || y == 0 || y == 15) { r = 54.0f; g = 34.0f; b = 20.0f; }
            vf_bb_put_px(rgba, x, y, (uint8_t)r, (uint8_t)g, (uint8_t)b, 255u);
        }
    }
}

static void vf_bb_gen_imu_scalar(uint8_t rgba[1024]) {
    for (int y = 0; y < 16; ++y) {
        float dy = (float)y - 7.5f;
        for (int x = 0; x < 16; ++x) {
            float dx = (float)x - 7.5f;
            float r2 = dx * dx + dy * dy;
            float adx = fabsf(dx), ady = fabsf(dy);
            float r = 68.0f, g = 78.0f, b = 92.0f;
            if (r2 <= 34.0f) {
                if (dy < 0.0f) { r = 22.0f; g = 34.0f; b = 52.0f; }
                else           { r = 28.0f; g = 48.0f; b = 58.0f; }
            }
            if (r2 >= 25.0f && r2 <= 34.0f)   { r = 208.0f; g = 170.0f; b = 68.0f; }
            if (r2 <= 24.5f && (adx <= 0.75f || ady <= 0.75f)) { r = 64.0f; g = 224.0f; b = 248.0f; }
            if (r2 <= 1.5f)                   { r = 255.0f; g = 110.0f; b = 48.0f; }
            if (x == 0 || x == 15 || y == 0 || y == 15) { r = 46.0f; g = 54.0f; b = 66.0f; }
            vf_bb_put_px(rgba, x, y, (uint8_t)r, (uint8_t)g, (uint8_t)b, 255u);
        }
    }
}

#if VF_TEXGEN_HAS_X86_AVX1
/* Pack 8 pixels (r,g,b in 0..255 float, a=255) -> 32 bytes RGBA using strictly 1st-gen AVX1 + SSE2 */
__attribute__((target("avx")))
static inline void vf_avx1_store_rgba8(uint8_t *dst, __m256 vr, __m256 vg, __m256 vb) {
    __m256i ri = _mm256_cvtps_epi32(vr);
    __m256i gi = _mm256_cvtps_epi32(vg);
    __m256i bi = _mm256_cvtps_epi32(vb);
    __m128i alpha = _mm_set1_epi32((int)0xFF000000u);

    __m128i r0 = _mm256_castsi256_si128(ri);
    __m128i g0 = _mm_slli_epi32(_mm256_castsi256_si128(gi), 8);
    __m128i b0 = _mm_slli_epi32(_mm256_castsi256_si128(bi), 16);
    __m128i p0 = _mm_or_si128(_mm_or_si128(r0, g0), _mm_or_si128(b0, alpha));

    __m128i r1 = _mm256_extractf128_si256(ri, 1);
    __m128i g1 = _mm_slli_epi32(_mm256_extractf128_si256(gi, 1), 8);
    __m128i b1 = _mm_slli_epi32(_mm256_extractf128_si256(bi, 1), 16);
    __m128i p1 = _mm_or_si128(_mm_or_si128(r1, g1), _mm_or_si128(b1, alpha));

    _mm_storeu_si128((__m128i *)(dst + 0),  p0);
    _mm_storeu_si128((__m128i *)(dst + 16), p1);
}

__attribute__((target("avx")))
static void vf_bb_gen_helm_avx1(uint8_t rgba[1024]) {
    const __m256 abs_mask = _mm256_castsi256_ps(_mm256_set1_epi32(0x7FFFFFFF));
    const __m256 c_075 = _mm256_set1_ps(0.75f);
    const __m256 c_4225 = _mm256_set1_ps(42.25f);
    const __m256 c_180 = _mm256_set1_ps(18.0f);
    const __m256 c_3025 = _mm256_set1_ps(30.25f);
    const __m256 c_45 = _mm256_set1_ps(4.5f);
    const __m256 c_125 = _mm256_set1_ps(1.25f);
    const __m256 x_lo = _mm256_setr_ps(-7.5f, -6.5f, -5.5f, -4.5f, -3.5f, -2.5f, -1.5f, -0.5f);
    const __m256 x_hi = _mm256_setr_ps( 0.5f,  1.5f,  2.5f,  3.5f,  4.5f,  5.5f,  6.5f,  7.5f);
    const __m256 bdr_lo = _mm256_cmp_ps(x_lo, _mm256_set1_ps(-7.5f), _CMP_EQ_OQ);
    const __m256 bdr_hi = _mm256_cmp_ps(x_hi, _mm256_set1_ps( 7.5f), _CMP_EQ_OQ);

    for (int y = 0; y < 16; ++y) {
        __m256 dy = _mm256_set1_ps((float)y - 7.5f);
        __m256 ady = _mm256_and_ps(dy, abs_mask);
        __m256 dy2 = _mm256_mul_ps(dy, dy);
        int groove = (y == 4 || y == 11);
        int ybdr   = (y == 0 || y == 15);
        __m256 m_ybdr = ybdr ? _mm256_cmp_ps(dy, dy, _CMP_EQ_OQ) : _mm256_setzero_ps();

        for (int half = 0; half < 2; ++half) {
            __m256 dx  = half ? x_hi : x_lo;
            __m256 adx = _mm256_and_ps(dx, abs_mask);
            __m256 r2  = _mm256_add_ps(_mm256_mul_ps(dx, dx), dy2);
            __m256 ad1 = _mm256_and_ps(_mm256_sub_ps(dx, dy), abs_mask);
            __m256 ad2 = _mm256_and_ps(_mm256_add_ps(dx, dy), abs_mask);

            __m256 r = _mm256_set1_ps(groove ? 68.0f : 86.0f);
            __m256 g = _mm256_set1_ps(groove ? 42.0f : 54.0f);
            __m256 b = _mm256_set1_ps(groove ? 24.0f : 32.0f);

            __m256 m_axis = _mm256_or_ps(_mm256_cmp_ps(adx, c_075, _CMP_LE_OQ),
                                         _mm256_cmp_ps(ady, c_075, _CMP_LE_OQ));
            __m256 m_diag = _mm256_or_ps(_mm256_cmp_ps(ad1, c_075, _CMP_LE_OQ),
                                         _mm256_cmp_ps(ad2, c_075, _CMP_LE_OQ));
            __m256 m_spk  = _mm256_and_ps(_mm256_cmp_ps(r2, c_4225, _CMP_LE_OQ),
                                          _mm256_or_ps(m_axis, m_diag));
            r = _mm256_blendv_ps(r, _mm256_set1_ps(196.0f), m_spk);
            g = _mm256_blendv_ps(g, _mm256_set1_ps(154.0f), m_spk);
            b = _mm256_blendv_ps(b, _mm256_set1_ps(58.0f),  m_spk);

            __m256 m_rim = _mm256_and_ps(_mm256_cmp_ps(r2, c_180, _CMP_GE_OQ),
                                         _mm256_cmp_ps(r2, c_3025, _CMP_LE_OQ));
            r = _mm256_blendv_ps(r, _mm256_set1_ps(226.0f), m_rim);
            g = _mm256_blendv_ps(g, _mm256_set1_ps(184.0f), m_rim);
            b = _mm256_blendv_ps(b, _mm256_set1_ps(72.0f),  m_rim);

            __m256 m_hub = _mm256_cmp_ps(r2, c_45, _CMP_LE_OQ);
            r = _mm256_blendv_ps(r, _mm256_set1_ps(242.0f), m_hub);
            g = _mm256_blendv_ps(g, _mm256_set1_ps(204.0f), m_hub);
            b = _mm256_blendv_ps(b, _mm256_set1_ps(88.0f),  m_hub);

            __m256 m_blt = _mm256_cmp_ps(r2, c_125, _CMP_LE_OQ);
            r = _mm256_blendv_ps(r, _mm256_set1_ps(58.0f), m_blt);
            g = _mm256_blendv_ps(g, _mm256_set1_ps(62.0f), m_blt);
            b = _mm256_blendv_ps(b, _mm256_set1_ps(70.0f), m_blt);

            __m256 m_bdr = _mm256_or_ps(m_ybdr, half ? bdr_hi : bdr_lo);
            r = _mm256_blendv_ps(r, _mm256_set1_ps(54.0f), m_bdr);
            g = _mm256_blendv_ps(g, _mm256_set1_ps(34.0f), m_bdr);
            b = _mm256_blendv_ps(b, _mm256_set1_ps(20.0f), m_bdr);

            vf_avx1_store_rgba8(rgba + (y * 16 + half * 8) * 4, r, g, b);
        }
    }
}

__attribute__((target("avx")))
static void vf_bb_gen_imu_avx1(uint8_t rgba[1024]) {
    const __m256 abs_mask = _mm256_castsi256_ps(_mm256_set1_epi32(0x7FFFFFFF));
    const __m256 c_075 = _mm256_set1_ps(0.75f);
    const __m256 c_340 = _mm256_set1_ps(34.0f);
    const __m256 c_250 = _mm256_set1_ps(25.0f);
    const __m256 c_245 = _mm256_set1_ps(24.5f);
    const __m256 c_150 = _mm256_set1_ps(1.5f);
    const __m256 x_lo = _mm256_setr_ps(-7.5f, -6.5f, -5.5f, -4.5f, -3.5f, -2.5f, -1.5f, -0.5f);
    const __m256 x_hi = _mm256_setr_ps( 0.5f,  1.5f,  2.5f,  3.5f,  4.5f,  5.5f,  6.5f,  7.5f);
    const __m256 bdr_lo = _mm256_cmp_ps(x_lo, _mm256_set1_ps(-7.5f), _CMP_EQ_OQ);
    const __m256 bdr_hi = _mm256_cmp_ps(x_hi, _mm256_set1_ps( 7.5f), _CMP_EQ_OQ);

    for (int y = 0; y < 16; ++y) {
        float dy_s = (float)y - 7.5f;
        __m256 dy  = _mm256_set1_ps(dy_s);
        __m256 ady = _mm256_and_ps(dy, abs_mask);
        __m256 dy2 = _mm256_mul_ps(dy, dy);
        int ybdr   = (y == 0 || y == 15);
        __m256 m_ybdr = ybdr ? _mm256_cmp_ps(dy, dy, _CMP_EQ_OQ) : _mm256_setzero_ps();
        __m256 dr = _mm256_set1_ps((dy_s < 0.0f) ? 22.0f : 28.0f);
        __m256 dg = _mm256_set1_ps((dy_s < 0.0f) ? 34.0f : 48.0f);
        __m256 db = _mm256_set1_ps((dy_s < 0.0f) ? 52.0f : 58.0f);

        for (int half = 0; half < 2; ++half) {
            __m256 dx  = half ? x_hi : x_lo;
            __m256 adx = _mm256_and_ps(dx, abs_mask);
            __m256 r2  = _mm256_add_ps(_mm256_mul_ps(dx, dx), dy2);

            __m256 r = _mm256_set1_ps(68.0f);
            __m256 g = _mm256_set1_ps(78.0f);
            __m256 b = _mm256_set1_ps(92.0f);

            __m256 m_dial = _mm256_cmp_ps(r2, c_340, _CMP_LE_OQ);
            r = _mm256_blendv_ps(r, dr, m_dial);
            g = _mm256_blendv_ps(g, dg, m_dial);
            b = _mm256_blendv_ps(b, db, m_dial);

            __m256 m_ring = _mm256_and_ps(_mm256_cmp_ps(r2, c_250, _CMP_GE_OQ), m_dial);
            r = _mm256_blendv_ps(r, _mm256_set1_ps(208.0f), m_ring);
            g = _mm256_blendv_ps(g, _mm256_set1_ps(170.0f), m_ring);
            b = _mm256_blendv_ps(b, _mm256_set1_ps(68.0f),  m_ring);

            __m256 m_cross = _mm256_and_ps(_mm256_cmp_ps(r2, c_245, _CMP_LE_OQ),
                                           _mm256_or_ps(_mm256_cmp_ps(adx, c_075, _CMP_LE_OQ),
                                                        _mm256_cmp_ps(ady, c_075, _CMP_LE_OQ)));
            r = _mm256_blendv_ps(r, _mm256_set1_ps(64.0f),  m_cross);
            g = _mm256_blendv_ps(g, _mm256_set1_ps(224.0f), m_cross);
            b = _mm256_blendv_ps(b, _mm256_set1_ps(248.0f), m_cross);

            __m256 m_pip = _mm256_cmp_ps(r2, c_150, _CMP_LE_OQ);
            r = _mm256_blendv_ps(r, _mm256_set1_ps(255.0f), m_pip);
            g = _mm256_blendv_ps(g, _mm256_set1_ps(110.0f), m_pip);
            b = _mm256_blendv_ps(b, _mm256_set1_ps(48.0f),  m_pip);

            __m256 m_bdr = _mm256_or_ps(m_ybdr, half ? bdr_hi : bdr_lo);
            r = _mm256_blendv_ps(r, _mm256_set1_ps(46.0f), m_bdr);
            g = _mm256_blendv_ps(g, _mm256_set1_ps(54.0f), m_bdr);
            b = _mm256_blendv_ps(b, _mm256_set1_ps(66.0f), m_bdr);

            vf_avx1_store_rgba8(rgba + (y * 16 + half * 8) * 4, r, g, b);
        }
    }
}
#endif

static inline uint32_t vf_bb_pack_rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a) { return r | (g << 8) | (b << 16) | (a << 24); }
static uint32_t vf_bb_act_px_scalar(uint32_t kind, int x, int y) {
    float dx = (float)x - 7.5f, dy = (float)y - 7.5f;
    float r2 = dx * dx + dy * dy;
    int rim = (x == 0 || x == 15 || y == 0 || y == 15);
    if (kind == 0u) { /* SLIDER: steel frame, dual rails, amber piston rod */
        if (rim) return vf_bb_pack_rgba(52, 56, 66, 255);
        if (x == 3 || x == 4 || x == 11 || x == 12) return vf_bb_pack_rgba(145, 152, 164, 255);
        if (x == 7 || x == 8) return ((y & 2) ? vf_bb_pack_rgba(225, 158, 42, 255) : vf_bb_pack_rgba(195, 128, 32, 255));
        return vf_bb_pack_rgba(84, 90, 102, 255);
    }
    if (kind == 1u) { /* COUPLER: dark magnetic collar + cyan coil ring + 4 copper pins */
        if (rim) return vf_bb_pack_rgba(44, 48, 56, 255);
        if (((x == 7 || x == 8) && (y <= 2 || y >= 13)) || ((y == 7 || y == 8) && (x <= 2 || x >= 13)))
            return vf_bb_pack_rgba(218, 134, 62, 255);
        if (r2 >= 18.0f && r2 <= 34.0f) return vf_bb_pack_rgba(58, 188, 224, 255);
        if (r2 <= 6.25f) return vf_bb_pack_rgba(228, 76, 52, 255);
        return vf_bb_pack_rgba(74, 80, 92, 255);
    }
    if (kind == 2u) { /* PROPELLER: turbine housing + 4 diagonal brass blades + hub */
        if (rim) return vf_bb_pack_rgba(48, 52, 60, 255);
        if (r2 <= 5.5f) return vf_bb_pack_rgba(182, 190, 202, 255);
        float ad = fabsf(fabsf(dx) - fabsf(dy));
        if (ad <= 1.25f && r2 <= 46.0f) return vf_bb_pack_rgba(206, 154, 66, 255);
        if (r2 >= 46.0f) return vf_bb_pack_rgba(76, 82, 94, 255);
        return vf_bb_pack_rgba(36, 40, 48, 255);
    }
    /* BALLOON: vertical envelope gores (cream + terracotta) + brass valve */
    if (y == 0 || y == 15) return vf_bb_pack_rgba(148, 112, 58, 255);
    if (r2 <= 5.5f) return vf_bb_pack_rgba(214, 174, 72, 255);
    if ((x & 3) == 0) return vf_bb_pack_rgba(116, 78, 54, 255);
    return ((x & 4) ? vf_bb_pack_rgba(228, 212, 182, 255) : vf_bb_pack_rgba(188, 76, 56, 255));
}

static void vf_bb_gen_act_scalar(uint32_t kind, uint8_t rgba[1024]) {
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            uint32_t c = vf_bb_act_px_scalar(kind, x, y);
            memcpy(&rgba[(y * 16 + x) * 4], &c, 4u);
        }
    }
}

#if VF_TEXGEN_HAS_X86_AVX1
__attribute__((target("avx")))
static void vf_bb_gen_act_avx1(uint32_t kind, uint8_t rgba[1024]) {
    const __m256 v_half = _mm256_set1_ps(7.5f);
    const __m256 v_sign = _mm256_set1_ps(-0.0f);
    const __m256 v_x0   = _mm256_setr_ps(0.f, 1.f, 2.f, 3.f, 4.f, 5.f, 6.f, 7.f);
    const __m256 v_x8   = _mm256_setr_ps(8.f, 9.f, 10.f, 11.f, 12.f, 13.f, 14.f, 15.f);
    const __m256 v_c55  = _mm256_set1_ps(5.5f);
    const __m256 v_c625 = _mm256_set1_ps(6.25f);
    const __m256 v_c18  = _mm256_set1_ps(18.0f);
    const __m256 v_c34  = _mm256_set1_ps(34.0f);
    const __m256 v_c46  = _mm256_set1_ps(46.0f);
    const __m256 v_c125 = _mm256_set1_ps(1.25f);
    for (int y = 0; y < 16; ++y) {
        __m256 vy  = _mm256_sub_ps(_mm256_set1_ps((float)y), v_half);
        __m256 vy2 = _mm256_mul_ps(vy, vy);
        __m256 avy = _mm256_andnot_ps(v_sign, vy);
        for (int half = 0; half < 2; ++half) {
            int xb = half * 8;
            __m256 vx  = _mm256_sub_ps(half ? v_x8 : v_x0, v_half);
            __m256 r2  = _mm256_add_ps(_mm256_mul_ps(vx, vx), vy2);
            __m256 avx = _mm256_andnot_ps(v_sign, vx);
            __m256 ad  = _mm256_andnot_ps(v_sign, _mm256_sub_ps(avx, avy));
            int m55  = _mm256_movemask_ps(_mm256_cmp_ps(r2, v_c55,  _CMP_LE_OQ));
            int m625 = _mm256_movemask_ps(_mm256_cmp_ps(r2, v_c625, _CMP_LE_OQ));
            int m_rn = _mm256_movemask_ps(_mm256_and_ps(_mm256_cmp_ps(r2, v_c18, _CMP_GE_OQ),
                                                        _mm256_cmp_ps(r2, v_c34, _CMP_LE_OQ)));
            int m46l = _mm256_movemask_ps(_mm256_cmp_ps(r2, v_c46,  _CMP_LE_OQ));
            int m46g = _mm256_movemask_ps(_mm256_cmp_ps(r2, v_c46,  _CMP_GE_OQ));
            int m_bl = _mm256_movemask_ps(_mm256_cmp_ps(ad, v_c125, _CMP_LE_OQ));
            for (int lane = 0; lane < 8; ++lane) {
                int x = xb + lane, rim = (x == 0 || x == 15 || y == 0 || y == 15);
                uint32_t c;
                if (kind == 0u) {
                    if (rim) c = vf_bb_pack_rgba(52, 56, 66, 255);
                    else if (x == 3 || x == 4 || x == 11 || x == 12) c = vf_bb_pack_rgba(145, 152, 164, 255);
                    else if (x == 7 || x == 8) c = (y & 2) ? vf_bb_pack_rgba(225, 158, 42, 255) : vf_bb_pack_rgba(195, 128, 32, 255);
                    else c = vf_bb_pack_rgba(84, 90, 102, 255);
                } else if (kind == 1u) {
                    if (rim) c = vf_bb_pack_rgba(44, 48, 56, 255);
                    else if (((x == 7 || x == 8) && (y <= 2 || y >= 13)) || ((y == 7 || y == 8) && (x <= 2 || x >= 13)))
                        c = vf_bb_pack_rgba(218, 134, 62, 255);
                    else if ((m_rn >> lane) & 1) c = vf_bb_pack_rgba(58, 188, 224, 255);
                    else if ((m625 >> lane) & 1) c = vf_bb_pack_rgba(228, 76, 52, 255);
                    else c = vf_bb_pack_rgba(74, 80, 92, 255);
                } else if (kind == 2u) {
                    if (rim) c = vf_bb_pack_rgba(48, 52, 60, 255);
                    else if ((m55 >> lane) & 1) c = vf_bb_pack_rgba(182, 190, 202, 255);
                    else if (((m_bl & m46l) >> lane) & 1) c = vf_bb_pack_rgba(206, 154, 66, 255);
                    else if ((m46g >> lane) & 1) c = vf_bb_pack_rgba(76, 82, 94, 255);
                    else c = vf_bb_pack_rgba(36, 40, 48, 255);
                } else {
                    if (y == 0 || y == 15) c = vf_bb_pack_rgba(148, 112, 58, 255);
                    else if ((m55 >> lane) & 1) c = vf_bb_pack_rgba(214, 174, 72, 255);
                    else if ((x & 3) == 0) c = vf_bb_pack_rgba(116, 78, 54, 255);
                    else c = (x & 4) ? vf_bb_pack_rgba(228, 212, 182, 255) : vf_bb_pack_rgba(188, 76, 56, 255);
                }
                memcpy(&rgba[(y * 16 + x) * 4], &c, 4u);
            }
        }
    }
}
#endif

static void vf_bb_gen_tex16_impl(uint32_t layer, uint8_t rgba[1024], int allow_avx1) {
    memset(rgba, 0, 1024u);
    if (layer == VF_RS8B_TEX_HELM) {
#if VF_TEXGEN_HAS_X86_AVX1
        if (allow_avx1 && __builtin_cpu_supports("avx")) { vf_bb_gen_helm_avx1(rgba); return; }
#else
        (void)allow_avx1;
#endif
        vf_bb_gen_helm_scalar(rgba);
        return;
    }
    if (layer == VF_RS8B_TEX_IMU) {
#if VF_TEXGEN_HAS_X86_AVX1
        if (allow_avx1 && __builtin_cpu_supports("avx")) { vf_bb_gen_imu_avx1(rgba); return; }
#else
        (void)allow_avx1;
#endif
        vf_bb_gen_imu_scalar(rgba);
        return;
    }
    if (layer >= VF_RS8B_TEX_SLIDER && layer <= VF_RS8B_TEX_BALLOON) {
        uint32_t ak = layer - VF_RS8B_TEX_SLIDER;
#if VF_TEXGEN_HAS_X86_AVX1
        if (allow_avx1 && __builtin_cpu_supports("avx")) { vf_bb_gen_act_avx1(ak, rgba); return; }
#endif
        vf_bb_gen_act_scalar(ak, rgba);
        return;
    }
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
                } else { vf_bb_put_px(rgba, x, y, 52, 56, 64, 255); }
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

void vf_bb_gen_tex16(uint32_t layer, uint8_t rgba[1024]) {
    vf_bb_gen_tex16_impl(layer, rgba, 1);
}

void vf_bb_gen_tex16_scalar(uint32_t layer, uint8_t rgba[1024]) {
    vf_bb_gen_tex16_impl(layer, rgba, 0);
}
