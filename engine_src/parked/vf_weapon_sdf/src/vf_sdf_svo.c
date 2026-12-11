#include "vf_sdf_svo.h"
#include <math.h>
#include <string.h>

/* Pure non-mixed ore base colors (0xAABBGGRR little-endian RGBA) */
static const uint32_t VF_ORE_COLORS[10] = {
    0x00000000u, /* 0: Empty */
    0xFF9EA5B0u, /* 1: Iron (cool steel) */
    0xFFF0D850u, /* 2: Diamond (cyan-blue crystal edge) */
    0xFF3A3442u, /* 3: Netherite (dark obsidian-graphite) */
    0xFF7A7E84u, /* 4: Stone (matte slate) */
    0xFFF4F6FAu, /* 5: Silver (bright moon-white) */
    0xFF38C4F5u, /* 6: Gold (warm rich gold) */
    0xFFD8581Eu, /* 7: Lapis (deep royal blue) */
    0xFF28201Cu, /* 8: Hilt grip core */
    0xFF82004Bu  /* 9: Pure Indigo center pixel (#4B0082) */
};

uint32_t vf_ore_palette_rgba(uint8_t material, uint8_t shade) {
    if (material > 9u) material = 1u;
    uint32_t c = VF_ORE_COLORS[material];
    if (c == 0u) return 0u;
    uint32_t r = (c & 0xFFu);
    uint32_t g = (c >> 8) & 0xFFu;
    uint32_t b = (c >> 16) & 0xFFu;
    uint32_t s = (uint32_t)shade;
    r = (r * s) >> 8;
    g = (g * s) >> 8;
    b = (b * s) >> 8;
    return 0xFF000000u | (b << 16) | (g << 8) | r;
}

static inline float sd_box(float px, float py, float pz, float bx, float by, float bz) {
    float dx = fabsf(px) - bx;
    float dy = fabsf(py) - by;
    float dz = fabsf(pz) - bz;
    float ox = fmaxf(dx, 0.0f), oy = fmaxf(dy, 0.0f), oz = fmaxf(dz, 0.0f);
    return sqrtf(ox * ox + oy * oy + oz * oz) + fminf(fmaxf(dx, fmaxf(dy, dz)), 0.0f);
}

static inline float smin(float a, float b, float k) {
    float h = fmaxf(k - fabsf(a - b), 0.0f) / k;
    return fminf(a, b) - h * h * k * 0.25f;
}

static inline uint32_t hash3(int32_t x, int32_t y, int32_t z, uint32_t seed) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)z * 2147483647u + seed;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

typedef struct sdf_eval_res {
    float   dist;
    uint8_t material;
    uint8_t shade;
} sdf_eval_res_t;

static sdf_eval_res_t eval_sword_sdf(float vx, float vy, float vz,
                                     const vf_sdf_sword_params_t *p,
                                     float sum_ores, int need_material)
{
    float x = (vx - 31.5f) / 64.0f;
    float y = vy / 64.0f;
    float z = (vz - 7.5f) / 64.0f;

    float len   = 1.80f * (p->length_scale > 0.4f ? p->length_scale : 1.0f);
    float w_mul = (p->width_scale > 0.4f ? p->width_scale : 1.0f);
    float g_mul = (p->guard_scale > 0.4f ? p->guard_scale : 1.0f);

    float iron_w  = (float)p->ores[0] / sum_ores;
    float diam_w  = (float)p->ores[1] / sum_ores;
    float neth_w  = (float)p->ores[2] / sum_ores;
    float stone_w = (float)p->ores[3] / sum_ores;
    float silv_w  = (float)p->ores[4] / sum_ores;
    float gold_w  = (float)p->ores[5] / sum_ores;
    float lapis_w = (float)p->ores[6] / sum_ores;

    float d_pommel = sqrtf(x * x + (y - 0.10f) * (y - 0.10f) + z * z) - 0.056f;
    float d_grip   = sd_box(x, y - 0.25f, z, 0.030f, 0.14f, 0.026f);

    float guard_hw = (0.20f + stone_w * 0.09f) * g_mul;
    float gx = fminf(fabsf(x) / fmaxf(guard_hw, 0.01f), 1.2f);
    float arc_y = 0.39f + 0.075f * (gx * gx);
    float boss_bump = 0.022f * expf(-gx * gx * 18.0f);
    float tip_knob  = (gx > 0.84f && gx <= 1.02f) ? 0.012f : 0.0f;
    float guard_hh  = 0.020f * (1.0f - 0.50f * fminf(gx, 1.0f)) + boss_bump + tip_knob;
    float d_guard   = sd_box(x, y - arc_y, z, guard_hw, guard_hh, 0.036f);

    float t_blade = (y - 0.41f) / fmaxf(len - 0.41f, 0.2f);
    float t_clamp = (t_blade < 0.0f) ? 0.0f : (t_blade > 1.0f ? 1.0f : t_blade);
    float bx_off  = p->curve * t_clamp * t_clamp;
    float half_w  = (0.082f + iron_w * 0.042f) * w_mul * (1.0f - 0.88f * powf(t_clamp, 2.3f));
    float half_t  = 0.028f + neth_w * 0.012f;

    float cx = x - bx_off;
    float edge_bevel = fabsf(cx) / fmaxf(half_w, 0.012f) + fabsf(z) / fmaxf(half_t, 0.01f);
    float d_blade_raw = (edge_bevel - 1.0f) * fminf(half_w, half_t);
    float d_blade_cap = sd_box(cx, y - (0.41f + (len - 0.41f) * 0.5f), z, half_w * 1.15f, (len - 0.41f) * 0.5f, half_t * 1.15f);
    float d_blade = fmaxf(d_blade_raw, d_blade_cap);

    float fuller_k = fmaxf(p->fuller_depth, diam_w);
    if (fuller_k > 0.05f && t_blade > 0.06f && t_blade < 0.72f) {
        float d_fuller = sd_box(cx, y - (0.41f + (len - 0.41f) * 0.39f), fabsf(z) - half_t * 0.85f,
                                half_w * 0.20f, (len - 0.41f) * 0.31f, 0.015f * fuller_k);
        d_blade = fmaxf(d_blade, -d_fuller);
    }

    float d_hilt = smin(d_pommel, d_grip, 0.02f);
    float d_body = smin(d_guard, d_blade, 0.025f);
    float d_min  = smin(d_hilt, d_body, 0.018f);

    sdf_eval_res_t res = { d_min, 0, 220 };
    if (!need_material || d_min > 0.0f) return res;

    uint32_t h = hash3((int32_t)vx, (int32_t)vy, (int32_t)vz, p->seed);
    uint8_t shade = (uint8_t)(205u + (h & 31u));

    if (d_hilt < d_body - 0.008f) {
        if (d_pommel < d_grip) {
            if (lapis_w > 0.05f && fabsf(z) > 0.018f) res.material = 7u;
            else if (gold_w > 0.05f)                  res.material = 6u;
            else                                      res.material = (neth_w > stone_w) ? 3u : 4u;
        } else {
            float spiral = fmodf(vy * 0.45f + vx * 0.25f, 3.0f);
            if (lapis_w > 0.02f && (spiral < 0.6f + lapis_w * 1.8f)) {
                res.material = 7u;
                res.shade = 245u;
            } else if (gold_w > 0.10f && (vy < 10.0f || vy > 22.0f)) {
                res.material = 6u;
            } else {
                res.material = 8u;
            }
        }
    } else if (d_guard < d_blade + 0.004f && y < 0.47f) {
        int is_emblem = (gx < 0.16f && fabsf(z) > 0.016f);
        if (is_emblem && gold_w > 0.03f) {
            res.material = (lapis_w > 0.08f && fabsf(x) < 0.018f) ? 7u : 6u;
        } else if (gold_w > 0.04f && (gx > 0.72f || fabsf(y - arc_y) > guard_hh * 0.55f)) {
            res.material = 6u;
        } else if (stone_w >= 0.08f) {
            res.material = 4u;
        } else {
            res.material = (neth_w > iron_w) ? 3u : 1u;
        }
    } else {
        float norm_x = fabsf(cx) / fmaxf(half_w, 0.012f);
        float rib_wave = sinf(t_clamp * 28.0f - norm_x * 6.5f) * 0.16f + sinf(t_clamp * 13.0f + norm_x * 3.0f) * 0.08f;
        float spine_reach = (0.18f + neth_w * 0.55f) * (1.0f - 0.65f * t_clamp) + rib_wave;
        float edge_noise = (float)(h & 15u) * 0.006f;
        int on_edge = (norm_x > (0.76f - diam_w * 0.12f - silv_w * 0.10f - edge_noise)) && (t_clamp < 0.94f);

        if (on_edge && (diam_w > 0.02f || silv_w > 0.02f)) {
            if (diam_w > 0.02f && silv_w > 0.02f) {
                res.material = (((h >> 4) & 1023u) < (uint32_t)(diam_w / (diam_w + silv_w) * 1024.0f)) ? 2u : 5u;
            } else {
                res.material = (diam_w >= silv_w) ? 2u : 5u;
            }
            res.shade = 248u;
        } else if (neth_w > 0.03f && norm_x < spine_reach && t_clamp < 0.82f) {
            res.material = 3u;
        } else if (gold_w > 0.06f && t_clamp < 0.14f && norm_x < 0.45f) {
            res.material = 6u;
        } else if (iron_w > 0.02f) {
            res.material = 1u;
        } else if (silv_w > 0.05f) {
            res.material = 5u;
        } else if (neth_w > 0.05f) {
            res.material = 3u;
        } else {
            res.material = 4u;
        }
        if (((int32_t)(vx * 0.7f + vy * 0.3f) & 3) == 0) shade = (uint8_t)(shade - 16u);
    }

    res.shade = shade;
    return res;
}


/* Logistic map 2D orbit: x_{n+1} = r * x_n * (1 - x_n) without discontinuous fmod jumps */
static inline float logistic_orbit_pattern(float ax, float ay, float r2d, float r_base, int iters) {
    float ang = atan2f(ay, ax);
    /* Continuous initial seed in (0.05..0.95) with 4-fold & 8-fold symmetry */
    float x = 0.5f + 0.42f * cosf(ang * 4.0f) * cosf(r2d * 14.0f);
    /* r sweeps smoothly across Feigenbaum chaos window from center to rim */
    float r = r_base - 0.65f * fminf(r2d * 2.2f, 1.0f);
    if (r < 2.85f) r = 2.85f;
    if (r > 3.99f) r = 3.99f;

    float prev = x;
    float orbit_sum = 0.0f;
    for (int i = 0; i < iters; ++i) {
        prev = x;
        x = r * x * (1.0f - x);
        if (i >= 2) orbit_sum += fabsf(x - prev);
    }
    return orbit_sum / (float)(iters > 2 ? (iters - 2) : 1);
}

/* Regular N-gon SDF (N = 4 -> 8 -> 16 -> 32 -> 64 circle) */
static inline float sd_ngon(float x, float y, float radius, float n_sides) {
    float a = atan2f(x, y);
    float sector = 6.28318530718f / n_sides;
    float d = cosf(floorf(0.5f + a / sector) * sector - a) * sqrtf(x * x + y * y);
    return d - radius;
}

static sdf_eval_res_t eval_shield_sdf(float vx, float vy, float vz,
                                      const vf_sdf_sword_params_t *p,
                                      float sum_ores, int need_material)
{
    float x = (vx - 31.5f) / 64.0f;
    float y = (vy - 64.0f) / 64.0f;
    float z = (vz - 7.5f) / 64.0f;

    float iron_w  = (float)p->ores[0] / sum_ores;
    float diam_w  = (float)p->ores[1] / sum_ores;
    float neth_w  = (float)p->ores[2] / sum_ores;
    float stone_w = (float)p->ores[3] / sum_ores;
    float silv_w  = (float)p->ores[4] / sum_ores;
    float gold_w  = (float)p->ores[5] / sum_ores;
    float lapis_w = (float)p->ores[6] / sum_ores;

    /* Square base -> 8 -> 16 -> 32 -> 64 (circle) using absolute ore count out of 256 (smooth progression!) */
    float round_abs = (float)(p->ores[1] + p->ores[5] + p->ores[6] + p->ores[4]) / 200.0f;
    float round_k   = fminf(1.0f, round_abs);
    int   step_pow  = (int)floorf(round_k * 4.99f); /* 0..4 */
    float n_sides   = (float)(4 << step_pow);       /* 4 (square), 8, 16, 32, 64 (circle) */

    float rad_x = 0.38f + ((float)p->ores[3] / 256.0f) * 0.10f;
    float d_2d  = sd_ngon(x, y, rad_x, n_sides);

    /* Curved 3D shield plate */
    float r2d     = sqrtf(x * x + y * y);
    float z_curve = -0.045f * fminf((r2d / fmaxf(rad_x, 0.1f)), 1.2f);
    float plate_t = 0.024f + neth_w * 0.010f;
    float d_plate = fmaxf(d_2d, fabsf(z - z_curve) - plate_t);

    /* Back handle / grip on -Z side (with Lapis & Gold) */
    float d_grip_bar = sd_box(x, y, z + 0.055f, 0.022f, 0.15f, 0.016f);
    float d_grip_top = sd_box(x, y - 0.13f, z + 0.032f, 0.022f, 0.020f, 0.028f);
    float d_grip_bot = sd_box(x, y + 0.13f, z + 0.032f, 0.022f, 0.020f, 0.028f);
    float d_handle   = fminf(d_grip_bar, fminf(d_grip_top, d_grip_bot));

    /* Central front crystal boss */
    float d_boss = sqrtf(x * x + y * y + (z - 0.022f) * (z - 0.022f)) - 0.125f;

    float d_min = fminf(d_plate, fminf(d_handle, d_boss));
    sdf_eval_res_t res = { d_min, 0, 220 };
    if (!need_material || d_min > 0.0f) return res;

    uint32_t h = hash3((int32_t)vx, (int32_t)vy, (int32_t)vz, p->seed);
    uint8_t shade = (uint8_t)(208u + (h & 27u));

    float chaos_r = 3.25f + 0.72f * fminf(1.0f, diam_w * 1.4f + gold_w * 0.7f);
    int   iters   = 6 + (int)((diam_w + gold_w + lapis_w) * 16.0f);

    if (d_handle < d_plate - 0.002f) {
        if (fabsf(y) > 0.10f && gold_w > 0.01f) res.material = 6u;
        else if ((((int32_t)vy) & 3) == 0 || lapis_w > 0.02f) { res.material = 7u; res.shade = 245u; }
        else res.material = 8u;
        return res;
    }

    int is_front = (z - z_curve) >= 0.0f;

    if (is_front) {
        /* 0. Single-pixel Indigo core hole right in the dead center! */
        if (fabsf(vx - 31.5f) < 0.6f && fabsf(vy - 64.0f) < 0.6f) {
            res.material = 9u;
            res.shade = 255u;
            return res;
        }
        /* 1. Central Gold circle with Lapis condensing/growing onto the front core */
        else if (r2d < 0.122f) {
            float ang = atan2f(y, x);
            float crystal_tendril = 0.024f * sinf(ang * 6.0f) + 0.012f * cosf(ang * 12.0f);
            float lapis_abs = (float)p->ores[6] / 128.0f;
            float lapis_reach = lapis_abs * 0.125f + crystal_tendril * fminf(1.0f, lapis_abs * 3.0f);
            if (r2d > 0.105f && neth_w > 0.02f) {
                res.material = 3u;
            } else if (p->ores[6] > 0u && r2d < lapis_reach) {
                res.material = 7u; /* Lapis condensing around the Indigo core */
                res.shade = 248u;
            } else {
                res.material = (gold_w > 0.01f) ? 6u : ((p->ores[6] > 0u) ? 7u : 5u);
                res.shade = 245u;
            }
        }
        /* 2. Angle-grinder style segmented Diamond/Silver teeth on very outer rim */
        else if (d_2d > -0.020f && (diam_w > 0.01f || silv_w > 0.01f) && (cosf(atan2f(y, x) * 16.0f) > -0.15f)) {
            res.material = (diam_w >= silv_w) ? 2u : 5u;
            res.shade = 248u;
        }
        /* 3. Netherite front structural ring & outer frame */
        else if (neth_w > 0.02f && (fabsf(r2d - 0.23f) < 0.024f || d_2d > -0.062f)) {
            res.material = 3u;
        }
        /* 4. Smooth symmetric Logistic Orbit fractal rays from center crystal to diamond walls */
        else {
            float lapis_creep = ((float)p->ores[6] / 256.0f) * 0.22f;
            float lv = logistic_orbit_pattern(fabsf(x), fabsf(y), r2d, chaos_r, iters);
            if (p->ores[6] > 20u && r2d < (0.122f + lapis_creep * (0.6f + 0.4f * sinf(atan2f(y, x) * 8.0f)))) {
                res.material = 7u; /* Lapis condensing inward onto the front plate */
                res.shade = 240u;
            } else if (lv > 0.34f && diam_w > 0.08f) {
                res.material = 2u; /* Diamond fractal branches */
                res.shade = 245u;
            } else if (lv > 0.16f && lv <= 0.24f && gold_w > 0.03f) {
                res.material = 6u; /* Gold filigree */
            } else if (stone_w >= iron_w && stone_w >= neth_w) {
                res.material = 4u;
            } else {
                res.material = (iron_w >= neth_w) ? 1u : 3u;
            }
        }
    } else {
        /* Back face (-Z): full symmetric Logistic Orbit fractal texture */
        float lv = logistic_orbit_pattern(fabsf(x) + 0.05f, fabsf(y) + 0.05f, r2d, chaos_r, iters);
        if (lv > 0.26f && (diam_w > 0.01f || lapis_w > 0.01f)) {
            res.material = (lapis_w >= diam_w) ? 7u : 2u;
        } else if (lv > 0.17f && lv <= 0.26f && gold_w > 0.01f) {
            res.material = 6u;
        } else if (lv < 0.10f && neth_w > 0.02f) {
            res.material = 3u;
        } else {
            res.material = (stone_w > iron_w) ? 4u : 1u;
        }
    }

    res.shade = shade;
    return res;
}


static sdf_eval_res_t eval_spear_sdf(float vx, float vy, float vz,
                                     const vf_sdf_sword_params_t *p,
                                     float sum_ores, int need_material)
{
    /* Spear space: 256 voxels tall = 4.60 blocks (1 voxel = 0.018 blocks) */
    float x = (vx - 31.5f) * 0.018f;
    float y = vy * 0.018f; /* 0.0 .. 4.608 */
    float z = (vz - 7.5f) * 0.018f;

    float iron_w  = (float)p->ores[0] / sum_ores;
    float diam_w  = (float)p->ores[1] / sum_ores;
    float neth_w  = (float)p->ores[2] / sum_ores;
    float stone_w = (float)p->ores[3] / sum_ores;
    float silv_w  = (float)p->ores[4] / sum_ores;
    float gold_w  = (float)p->ores[5] / sum_ores;
    float lapis_w = (float)p->ores[6] / sum_ores;

    /* 1. Counterweight butt-cap (0.04 .. 0.40 m): Stone + Silver */
    float r_xz = sqrtf(x * x + z * z);
    float butt_r = (y < 0.22f) ? (0.025f + (y - 0.04f) * 0.34f) : (0.086f - (y - 0.22f) * 0.24f);
    float d_butt = (y >= 0.04f && y <= 0.40f) ? (r_xz - fmaxf(butt_r, 0.022f)) : 1.0f;

    /* 2. Thick, grippable shaft (0.34 .. 3.40 m): ~5-6 voxels across */
    float shaft_r = 0.044f + neth_w * 0.010f;
    float d_shaft = (y >= 0.34f && y <= 3.40f) ? (r_xz - shaft_r) : 1.0f;

    /* 3. Silver-gated crossguard / partisan wings (ONLY when Silver > 0) */
    float d_wings = 1.0f;
    if (p->ores[4] > 0u) {
        float wing_hw = 0.11f + silv_w * 0.18f;
        float wx = fabsf(x) / fmaxf(wing_hw, 0.01f);
        float wing_y = 3.34f + 0.13f * (wx * wx);
        float wing_hh = 0.032f * (1.0f - 0.42f * fminf(wx, 1.0f));
        d_wings = sd_box(x, y - wing_y, z, wing_hw, wing_hh, 0.030f);
    }

    /* 4. Broad leaf/arrow-shaped spearhead (3.35 .. 4.58 m) */
    float t_head = (y - 3.35f) / (4.58f - 3.35f);
    float tc = (t_head < 0.0f) ? 0.0f : (t_head > 1.0f ? 1.0f : t_head);
    float max_hw = 0.135f + iron_w * 0.085f;
    float head_hw;
    if (tc < 0.16f) {
        /* Flare from shaft socket to broad spearhead shoulders */
        float k = tc / 0.16f;
        head_hw = shaft_r * 1.10f + (max_hw - shaft_r * 1.10f) * sinf(k * 1.570796f);
    } else {
        /* Smooth taper to a guaranteed >= 1-voxel sharp tip */
        float k = (tc - 0.16f) / 0.84f;
        head_hw = max_hw * powf(1.0f - k, 0.88f);
        head_hw = fmaxf(head_hw, 0.019f);
    }
    float head_ht = (0.036f + neth_w * 0.014f) * (1.0f - 0.55f * tc);
    head_ht = fmaxf(head_ht, 0.018f);

    float edge_bevel = fabsf(x) / fmaxf(head_hw, 0.018f) + fabsf(z) / fmaxf(head_ht, 0.018f);
    float d_head_raw = (edge_bevel - 1.0f) * fminf(head_hw, head_ht);
    float d_head_cap = sd_box(x, y - 3.965f, z, head_hw * 1.20f, 0.615f, head_ht * 1.20f);
    float d_head = fmaxf(d_head_raw, d_head_cap);

    float d_min = fminf(fminf(d_butt, d_shaft), fminf(d_wings, d_head));
    sdf_eval_res_t res = { d_min, 0, 224 };
    if (!need_material || d_min > 0.0f) return res;

    uint32_t h = hash3((int32_t)vx, (int32_t)vy, (int32_t)vz, p->seed);
    uint8_t shade = (uint8_t)(214u + (h & 23u));

    if (d_butt <= d_shaft && y < 0.39f) {
        /* Stone & Silver counterweight */
        float ang = atan2f(z, x);
        if ((p->ores[4] > 0u && (fabsf(sinf(ang * 4.0f)) > 0.74f || y < 0.11f || fabsf(y - 0.22f) < 0.025f))) {
            res.material = 5u; /* Silver ribs & pommel tip */
            res.shade = 248u;
        } else {
            res.material = 4u; /* Stone counterweight body */
        }
    } else if (p->ores[4] > 0u && d_wings <= d_shaft && d_wings <= d_head && y > 3.24f && y < 3.58f && fabsf(x) > shaft_r * 0.9f) {
        /* Silver-gated crossguard with optional Gold collar accent */
        if (gold_w > 0.03f && fabsf(x) < shaft_r + 0.035f) res.material = 6u;
        else                                                res.material = 5u;
    } else if (d_head <= d_shaft && y >= 3.35f) {
        /* Very tip: 1-2 crisp pixels of pure Indigo (#4B0082)! */
        if (y >= 4.51f && fabsf(x) < 0.026f) {
            res.material = 9u;
            res.shade = 255u;
            return res;
        }
        float norm_x = fabsf(x) / fmaxf(head_hw, 0.018f);
        float spine_reach = (0.20f + neth_w * 0.40f) * (1.0f - 0.50f * tc);
        int on_edge = (norm_x > (0.72f - diam_w * 0.12f)) && (tc < 0.93f);

        if (on_edge && (diam_w > 0.02f || silv_w > 0.02f)) {
            res.material = (diam_w >= silv_w) ? 2u : 5u;
            res.shade = 248u;
        } else if (neth_w > 0.03f && norm_x < spine_reach && tc < 0.86f) {
            res.material = 3u;
        } else if (gold_w > 0.04f && tc < 0.12f) {
            res.material = 6u;
        } else if (iron_w > 0.02f) {
            res.material = 1u;
        } else {
            res.material = (silv_w > 0.05f) ? 5u : 4u;
        }
    } else {
        /* Clean, readable shaft: smooth Netherite takeover + crisp Gold rings + Lapis spiral */
        int is_gold_ring = (gold_w > 0.02f) && (fmodf(y, 0.72f) < 0.052f || y > 3.27f);
        float spiral = fmodf(vy * 0.22f + atan2f(z, x) * 1.91f + 6.28f, 4.0f);
        int is_lapis_spiral = (lapis_w > 0.02f) && (spiral < 0.70f + lapis_w * 1.6f);

        /* Smooth Netherite coverage expanding from grip center (y = 1.75m) outward */
        float neth_fill = fminf(1.0f, (float)p->ores[2] / 40.0f);
        float dist_from_grip = fabsf(y - 1.75f) / 1.65f;
        int is_neth = (p->ores[2] > 0u) && (dist_from_grip <= neth_fill * 1.05f);

        if (is_gold_ring) {
            res.material = 6u;
            res.shade = 245u;
        } else if (is_lapis_spiral) {
            res.material = 7u;
            res.shade = 245u;
        } else if (is_neth) {
            res.material = 3u; /* Solid Netherite shaft */
        } else {
            res.material = (stone_w > iron_w) ? 8u : 1u;
        }
    }

    res.shade = shade;
    return res;
}


static sdf_eval_res_t eval_axe_sdf(float vx, float vy, float vz,
                                   const vf_sdf_sword_params_t *p,
                                   float sum_ores, int need_material)
{
    /* Axe space: 64 x 128 x 16 (1 voxel = 1/64 block, 2.0m tall) */
    float x = (vx - 31.5f) / 64.0f;
    float y = vy / 64.0f;
    float z = (vz - 7.5f) / 64.0f;

    float iron_w  = (float)p->ores[0] / sum_ores;
    float diam_w  = (float)p->ores[1] / sum_ores;
    float neth_w  = (float)p->ores[2] / sum_ores;
    float stone_w = (float)p->ores[3] / sum_ores;
    float silv_w  = (float)p->ores[4] / sum_ores;
    float gold_w  = (float)p->ores[5] / sum_ores;
    float lapis_w = (float)p->ores[6] / sum_ores;

    /* Stormbreaker-inspired two-handed haft slightly offset to -X so +X blade has room */
    float haft_cx = -0.055f + 0.024f * sinf(y * 2.2f);
    float dx_h = x - haft_cx;
    float r_haft = sqrtf(dx_h * dx_h + z * z);

    /* 1. Continuous SDF pommel butt & Indigo crystal tip (y = 0.06 .. 0.24m) */
    float yc_p = (y < 0.06f) ? 0.06f : (y > 0.24f ? 0.24f : y);
    float pommel_r = (yc_p < 0.14f)
        ? (0.024f + (yc_p - 0.06f) * 0.52f)
        : (0.066f - (yc_p - 0.14f) * 0.22f);
    float d_pommel = fmaxf(r_haft - fmaxf(pommel_r, 0.022f), fabsf(y - 0.15f) - 0.09f);

    /* 2. Continuous SDF two-handed haft (y = 0.18 .. 1.92m), thickens toward the head */
    float t_top = (y - 1.05f) / 0.85f;
    t_top = (t_top < 0.0f) ? 0.0f : (t_top > 1.0f ? 1.0f : t_top);
    float haft_r = 0.042f + 0.016f * (t_top * t_top * (3.0f - 2.0f * t_top)) + neth_w * 0.008f;
    float d_haft = fmaxf(r_haft - haft_r, fabsf(y - 1.05f) - 0.87f);

    /* 3. Single-edged bearded axe blade on +X side (y = 1.22 .. 1.88m) */
    float blade_reach = fminf(0.45f - haft_cx, 0.30f + iron_w * 0.15f);
    float u = (x - haft_cx) / fmaxf(blade_reach, 0.05f);
    float uc = (u < 0.0f) ? 0.0f : (u > 1.0f ? 1.0f : u);

    float y_top = 1.70f + 0.17f * powf(uc, 0.85f);
    float y_bot = 1.46f - 0.23f * powf(uc, 0.85f);
    float y_mid = 0.5f * (y_top + y_bot);
    float y_hh  = 0.5f * (y_top - y_bot);

    /* Curved front cutting edge */
    float edge_arc = 1.0f - 0.18f * powf((y - 1.56f) / 0.34f, 2.0f);
    float x_front = haft_cx + blade_reach * edge_arc;

    /* Wedge thickness: thick at spine (u=0), razor bevel at edge (u=1) */
    float half_z = 0.052f * (1.0f - 0.65f * uc);
    half_z = fmaxf(half_z, 0.018f);

    float d_blade_x = fmaxf(haft_cx - x, x - x_front);
    float d_blade_y = fabsf(y - y_mid) - y_hh;
    float d_blade_z = fabsf(z) - half_z;
    float d_blade = (x >= haft_cx - 0.02f)
        ? fmaxf(d_blade_x, fmaxf(d_blade_y, d_blade_z))
        : 1.0f;

    /* 4. Heavy faceted hammer poll counterweight on -X side (y = 1.46 .. 1.72m) */
    float poll_w = 0.15f + stone_w * 0.07f;
    float d_poll = sd_box(x - (haft_cx - poll_w * 0.5f), y - 1.59f, z, poll_w * 0.5f, 0.125f, 0.056f);

    float d_min = fminf(fminf(d_pommel, d_haft), fminf(d_blade, d_poll));
    sdf_eval_res_t res = { d_min, 0, 224 };
    if (!need_material || d_min > 0.0f) return res;

    uint32_t h = hash3((int32_t)vx, (int32_t)vy, (int32_t)vz, p->seed);
    uint8_t shade = (uint8_t)(214u + (h & 23u));

    /* Bottom tip of the haft: 1-2 pure Indigo pixels (#4B0082) */
    if (y <= 0.095f && r_haft <= 0.032f) {
        res.material = 9u;
        res.shade = 255u;
        return res;
    }

    /* Silver cross-straps binding the head to the haft */
    int in_bind_zone = (fabsf(dx_h) < haft_r + 0.045f) && (y >= 1.38f && y <= 1.80f);
    float strap1 = fabsf((y - 1.59f) - dx_h * 1.45f);
    float strap2 = fabsf((y - 1.59f) + dx_h * 1.45f);
    if (p->ores[4] > 0u && in_bind_zone && (strap1 < 0.026f || strap2 < 0.026f)) {
        res.material = 5u;
        res.shade = 248u;
        return res;
    }

    if (d_poll <= d_haft && d_poll <= d_blade && x < haft_cx - haft_r * 0.7f) {
        /* Stone counterweight poll with Silver outer face rim */
        if (p->ores[4] > 0u && x < haft_cx - poll_w + 0.032f) {
            res.material = 5u;
            res.shade = 246u;
        } else {
            res.material = 4u;
        }
    } else if (d_blade <= d_haft && x > haft_cx + haft_r * 0.6f) {
        /* Single-edged axe blade */
        float edge_thresh = 0.80f - diam_w * 0.12f;
        int on_edge = (u > edge_thresh);
        float rune_dist = fabsf(u - 0.52f) * 1.1f + fabsf(y - 1.58f) * 0.9f;

        if (on_edge && (diam_w > 0.02f || silv_w > 0.02f)) {
            res.material = (diam_w >= silv_w) ? 2u : 5u;
            res.shade = 248u;
        } else if (gold_w > 0.03f && rune_dist < 0.12f + gold_w * 0.08f && fabsf(u - 0.52f) > 0.03f) {
            res.material = 6u;
            res.shade = 246u;
        } else if (lapis_w > 0.03f && rune_dist < 0.07f) {
            res.material = 7u;
            res.shade = 248u;
        } else if (neth_w > 0.03f && u < 0.25f + neth_w * 0.22f) {
            res.material = 3u;
        } else {
            res.material = (iron_w > 0.02f) ? 1u : 4u;
        }
    } else if (d_pommel <= d_haft && y < 0.23f) {
        /* Stone pommel around the bottom Indigo crystal */
        if (gold_w > 0.03f && y >= 0.19f) {
            res.material = 6u;
        } else {
            res.material = (stone_w > 0.02f || p->ores[3] > 0u) ? 4u : 8u;
        }
    } else {
        /* Heavy two-handed haft: Gold collars + Lapis vein from Indigo + smooth Netherite from head down */
        int is_gold_collar = (gold_w > 0.02f) && (fabsf(y - 1.32f) < 0.032f || fabsf(y - 0.25f) < 0.028f);
        float spiral = fmodf(vy * 0.18f + atan2f(z, dx_h) * 1.91f + 6.28f, 4.0f);
        int is_lapis_vein = (lapis_w > 0.02f) && (spiral < 0.65f + lapis_w * 1.4f);

        float neth_fill = fminf(1.0f, (float)p->ores[2] / 40.0f);
        float dist_from_head = (1.70f - y) / 1.55f;
        int is_neth = (p->ores[2] > 0u) && (dist_from_head <= neth_fill * 1.05f);

        if (is_gold_collar) {
            res.material = 6u;
            res.shade = 246u;
        } else if (is_lapis_vein) {
            res.material = 7u;
            res.shade = 245u;
        } else if (is_neth) {
            res.material = 3u;
        } else {
            res.material = 8u; /* Oak/Wood haft */
        }
    }

    res.shade = shade;
    return res;
}


static sdf_eval_res_t eval_katana_sdf(float vx, float vy, float vz,
                                      const vf_sdf_sword_params_t *p,
                                      float sum_ores, int need_material)
{
    /* Katana space: 64 x 128 x 16 (1 voxel = 1/64 block, ~1.92m tall) */
    float x = (vx - 31.5f) / 64.0f;
    float y = vy / 64.0f;
    float z = (vz - 7.5f) / 64.0f;

    float iron_w  = (float)p->ores[0] / sum_ores;
    float diam_w  = (float)p->ores[1] / sum_ores;
    float neth_w  = (float)p->ores[2] / sum_ores;
    float stone_w = (float)p->ores[3] / sum_ores;
    float silv_w  = (float)p->ores[4] / sum_ores;
    float gold_w  = (float)p->ores[5] / sum_ores;
    float lapis_w = (float)p->ores[6] / sum_ores;

    /* Classic katana sori (graceful backward curve toward -X, same height) */
    float t_all = (y - 0.08f) / 1.82f;
    float tc_all = (t_all < 0.0f) ? 0.0f : (t_all > 1.0f ? 1.0f : t_all);
    float sori_x = -0.14f * (tc_all * tc_all) + 0.05f;
    float lx = x - sori_x;

    /* 1. Tsuka (two-handed grip, y = 0.08 .. 0.48m) - thicker & more solid */
    float d_tsuka = fmaxf(
        fmaxf(fabsf(lx) - 0.042f, fabsf(z) - 0.032f),
        fabsf(y - 0.28f) - 0.20f
    );

    /* 2. Tsuba (compact round/oval guard, y = 0.47 .. 0.51m) */
    float tsuba_r = 0.085f + gold_w * 0.020f;
    float r_tsuba = sqrtf((lx * lx) / (tsuba_r * tsuba_r) + (z * z) / ((tsuba_r * 0.72f) * (tsuba_r * 0.72f)));
    float d_tsuba = fmaxf((r_tsuba - 1.0f) * tsuba_r, fabsf(y - 0.49f) - 0.022f);

    /* 3. Nagasa (wider profile from spine to edge + thicker Z, same 1.90m height) */
    float t_b = (y - 0.49f) / (1.90f - 0.49f);
    float tb = (t_b < 0.0f) ? 0.0f : (t_b > 1.0f ? 1.0f : t_b);

    float width_total = 0.115f + iron_w * 0.025f;
    if (tb > 0.84f) {
        float tk = (tb - 0.84f) / 0.16f;
        width_total *= (1.0f - 0.72f * (tk * tk));
        width_total = fmaxf(width_total, 0.026f);
    }
    float x_back  = -width_total * 0.46f;
    float x_front =  width_total * 0.54f;
    float u_blade = (lx - x_back) / fmaxf(x_front - x_back, 0.024f); /* 0=back(mune), 1=front(ha) */

    /* Thicker spine (~5 voxels in Z), tapering to sharp 1-voxel edge */
    float half_z = 0.038f * (1.0f - 0.58f * (u_blade > 0.0f ? u_blade : 0.0f));
    half_z = fmaxf(half_z, 0.017f);

    int in_cutout_y = (fabsf(y - 0.74f) < 0.022f) || (fabsf(y - 1.02f) < 0.022f) ||
                      (fabsf(y - 1.30f) < 0.022f) || (fabsf(y - 1.56f) < 0.022f);
    int in_fuller_band = (u_blade > 0.34f && u_blade < 0.52f && tb > 0.08f && tb < 0.80f);
    if (in_fuller_band && in_cutout_y) {
        half_z = 0.010f; /* 1-voxel recessed cutout revealing inner core */
    } else if (in_fuller_band) {
        half_z *= 0.80f;
    }

    float d_bx = fmaxf(x_back - lx, lx - x_front);
    float d_by = fabsf(y - 1.195f) - 0.705f;
    float d_bz = fabsf(z) - half_z;
    float d_blade = fmaxf(d_bx, fmaxf(d_by, d_bz));

    float d_min = fminf(fminf(d_tsuka, d_tsuba), d_blade);
    sdf_eval_res_t res = { d_min, 0, 224 };
    if (!need_material || d_min > 0.0f) return res;

    uint32_t h = hash3((int32_t)vx, (int32_t)vy, (int32_t)vz, p->seed);
    uint8_t shade = (uint8_t)(214u + (h & 23u));

    if (d_tsuba <= d_tsuka && d_tsuba <= d_blade && y >= 0.46f && y <= 0.52f) {
        if (gold_w > 0.02f) {
            res.material = (r_tsuba > 0.78f && neth_w > 0.02f) ? 3u : 6u;
        } else {
            res.material = (neth_w > 0.02f) ? 3u : 1u;
        }
    } else if (d_tsuka <= d_blade && y < 0.48f) {
        /* Stone purely in the handle, with Gold/Netherite spine on the back leading to the back stripe */
        if (y < 0.12f || y > 0.44f) {
            res.material = (gold_w > 0.02f) ? 6u : 3u;
        } else if (lx < -0.022f && (neth_w > 0.02f || gold_w > 0.02f)) {
            res.material = (((int)vy & 3) == 0 && gold_w > 0.02f) ? 6u : 3u;
        } else {
            res.material = (p->ores[3] > 0u || stone_w > 0.01f) ? 4u : 8u;
        }
    } else {
        if (tb < 0.045f) {
            res.material = (gold_w > 0.02f) ? 6u : 3u;
            res.shade = 246u;
            return res;
        }

        /* Razor-thin 1-voxel Indigo stripe down the center of the Netherite back spine (vz == 7 only!) */
        if (lx <= x_back + 0.017f && (int)vz == 7 && y >= 0.68f && y <= 1.18f) {
            res.material = 9u;
            res.shade = 255u;
            return res;
        }

        /* Cutout windows revealing inner Lapis/Gold core */
        if (in_fuller_band && in_cutout_y) {
            res.material = (lapis_w > 0.02f || p->ores[6] > 0u) ? 7u : 6u;
            res.shade = 248u;
            return res;
        }

        /* 1-pixel Diamond front edge from the very tip, checkerboarded with Silver */
        int on_front_1px = (lx >= x_front - 0.018f);
        if (on_front_1px && (diam_w > 0.01f || silv_w > 0.01f)) {
            if (p->ores[1] > 0u && p->ores[4] > 0u) {
                int checker = (((int)vy + (int)vz) & 1);
                res.material = checker ? 2u : 5u;
            } else {
                res.material = (p->ores[1] > 0u) ? 2u : 5u;
            }
            res.shade = 250u;
            return res;
        }

        /* Back spine: full Netherite */
        if (u_blade < 0.34f && (p->ores[2] > 0u || neth_w > 0.01f)) {
            res.material = 3u;
        } else if (p->ores[4] > 0u && u_blade >= 0.52f && u_blade <= 0.68f && !in_cutout_y) {
            res.material = 5u;
        } else {
            res.material = (iron_w > 0.01f || p->ores[0] > 0u) ? 1u : 4u;
        }
    }

    res.shade = shade;
    return res;
}


static sdf_eval_res_t eval_hammer_sdf(float vx, float vy, float vz,
                                      const vf_sdf_sword_params_t *p,
                                      float sum_ores, int need_material)
{
    /* Hammer space: 64 x 128 x 32 (1 voxel = 1/64 block, 2.0m tall, ~0.5m deep) */
    float x = (vx - 31.5f) / 64.0f;
    float y = vy / 64.0f;
    float z = (vz - 15.5f) / 64.0f;

    float iron_w  = (float)p->ores[0] / sum_ores;
    float diam_w  = (float)p->ores[1] / sum_ores;
    float neth_w  = (float)p->ores[2] / sum_ores;
    float stone_w = (float)p->ores[3] / sum_ores;
    float silv_w  = (float)p->ores[4] / sum_ores;
    float gold_w  = (float)p->ores[5] / sum_ores;
    float lapis_w = (float)p->ores[6] / sum_ores;

    float r_xz = sqrtf(x * x + z * z);

    /* 1. Heavy two-handed shaft (y = 0.06 .. 1.80m) + tapered crown spike (1.80 .. 1.95m) */
    float shaft_r = 0.048f + neth_w * 0.008f;
    if (y > 1.80f) {
        float tk = (y - 1.80f) / 0.15f;
        shaft_r = fmaxf(0.020f, shaft_r * (1.0f - 0.65f * tk));
    }
    float d_shaft = fmaxf(r_xz - shaft_r, fabsf(y - 1.005f) - 0.945f);

    /* Heavy pommel cap at bottom (y = 0.06 .. 0.22m) */
    float pommel_r = (y < 0.14f) ? (0.040f + (y - 0.06f) * 0.45f) : (0.076f - (y - 0.14f) * 0.25f);
    float d_pommel = fmaxf(r_xz - fmaxf(pommel_r, 0.036f), fabsf(y - 0.14f) - 0.08f);

    /* 2. Massive sculpted Mjolnir-style warhead (~player-head sized) */
    float hx = 0.26f + iron_w * 0.05f;
    float hy = 0.17f + stone_w * 0.02f;
    float hz = 0.17f + stone_w * 0.02f;
    float yc = y - 1.60f;
    float ax = fabsf(x), ay = fabsf(yc), az = fabsf(z);

    /* Main chamfered monolith */
    float d_box = sd_box(x, yc, z, hx, hy, hz);
    float bevel_yz = (ay + az - (hy + hz - 0.068f)) * 0.7071f;
    float bevel_xy = (ax + ay - (hx + hy - 0.065f)) * 0.7071f;
    float d_head_base = fmaxf(d_box, fmaxf(bevel_yz, bevel_xy));

    /* Stepped heavy anvil striker plates protruding slightly at +/-X */
    float d_strikers = sd_box(ax - (hx - 0.015f), yc, z, 0.035f, hy * 0.80f, hz * 0.80f);
    float d_head = fminf(d_head_base, d_strikers);

    /* Recessed 3D side panels on +/-Z faces (carve 1.5 voxels inward inside the frame) */
    int in_side_panel = (ax < hx - 0.085f) && (ay < hy - 0.058f) && (az > hz - 0.036f);
    if (in_side_panel) {
        /* Leave raised Gold/Lapis emblem in the very center of the recessed panel */
        float r_emblem = sqrtf(x * x + yc * yc);
        if (r_emblem > 0.062f) {
            d_head = fmaxf(d_head, az - (hz - 0.026f));
        }
    }

    float d_min = fminf(fminf(d_shaft, d_pommel), d_head);
    sdf_eval_res_t res = { d_min, 0, 224 };
    if (!need_material || d_min > 0.0f) return res;

    uint32_t h = hash3((int32_t)vx, (int32_t)vy, (int32_t)vz, p->seed);
    uint8_t shade = (uint8_t)(208u + (h & 27u));

    /* Top finial spike above the hammerhead: crisp 1-2 pure Indigo pixels (#4B0082) */
    if (y >= 1.90f && r_xz <= 0.026f) {
        res.material = 9u;
        res.shade = 255u;
        return res;
    }

    if (d_head <= d_shaft && d_head <= d_pommel) {
        float r_emblem = sqrtf(x * x + yc * yc);
        /* Raised striker face (+/-X) */
        if (ax > hx - 0.038f) {
            /* 4 heavy Diamond corner studs on the striker face + Iron/Netherite anvil */
            int is_stud = (diam_w > 0.02f) && (ay > hy * 0.42f && ay < hy * 0.72f) && (az > hz * 0.42f && az < hz * 0.72f);
            int is_cross = (neth_w > 0.02f) && (ay < 0.024f || az < 0.024f);
            if (is_stud) {
                res.material = 2u;
                res.shade = 250u;
            } else if (is_cross) {
                res.material = 3u;
            } else {
                res.material = (iron_w > 0.02f || p->ores[0] > 0u) ? 1u : 4u;
            }
        } else if (ax > hx - 0.075f && ax <= hx - 0.038f) {
            /* Heavy dark Netherite collar framing the strikers */
            res.material = (silv_w > 0.04f && (ay > hy * 0.65f || az > hz * 0.65f)) ? 5u : 3u;
        } else if (in_side_panel) {
            /* Recessed side panel: Gold hexagon/ring emblem + glowing Lapis core on dark Stone */
            if (lapis_w > 0.02f && r_emblem < 0.038f) {
                res.material = 7u;
                res.shade = 250u;
            } else if (gold_w > 0.02f && r_emblem >= 0.038f && r_emblem <= 0.068f) {
                res.material = 6u;
                res.shade = 248u;
            } else if (silv_w > 0.02f && fabsf(ax - 0.11f) < 0.018f && ay < 0.05f) {
                res.material = 5u;
            } else {
                res.material = 4u; /* Dark Stone recessed plate */
            }
        } else if (bevel_yz > -0.026f || bevel_xy > -0.026f) {
            /* Heavy forged Netherite outer frame & chamfered ribs */
            res.material = (neth_w > 0.01f || p->ores[2] > 0u) ? 3u : 1u;
        } else {
            res.material = (stone_w > iron_w) ? 4u : 3u;
        }
    } else if (d_pommel <= d_shaft && y < 0.22f) {
        if (gold_w > 0.02f && y >= 0.18f) res.material = 6u;
        else if (silv_w > 0.02f && y < 0.10f) res.material = 5u;
        else res.material = (stone_w > 0.02f) ? 4u : 3u;
    } else {
        /* Heavy two-handed shaft: Gold/Silver grip rings + subtle Lapis + Netherite */
        int is_gold_collar = (gold_w > 0.02f) && (fabsf(y - 1.38f) < 0.032f || fabsf(y - 0.24f) < 0.028f);
        int is_silv_grip   = (silv_w > 0.02f) && (y > 0.34f && y < 0.90f) && (fmodf(y, 0.14f) < 0.025f);
        float spiral = fmodf(vy * 0.20f + atan2f(z, x) * 1.91f + 6.28f, 4.0f);
        int is_lapis = (lapis_w > 0.02f) && (spiral < 0.55f + lapis_w * 1.2f);
        float neth_fill = fminf(1.0f, (float)p->ores[2] / 40.0f);
        float dist_from_head = (1.42f - y) / 1.25f;
        int is_neth = (p->ores[2] > 0u) && (dist_from_head <= neth_fill * 1.05f);

        if (is_gold_collar) {
            res.material = 6u;
            res.shade = 246u;
        } else if (is_silv_grip) {
            res.material = 5u;
            res.shade = 244u;
        } else if (is_lapis) {
            res.material = 7u;
            res.shade = 245u;
        } else if (is_neth) {
            res.material = 3u;
        } else {
            res.material = 8u;
        }
    }

    res.shade = shade;
    return res;
}
static inline sdf_eval_res_t eval_weapon_sdf(uint8_t cls, float x, float y, float z,
                                             const vf_sdf_sword_params_t *p,
                                             float sum_ores, int need_material)
{
    if (cls == 1u) return eval_shield_sdf(x, y, z, p, sum_ores, need_material);
    if (cls == 2u) return eval_spear_sdf(x, y, z, p, sum_ores, need_material);
    if (cls == 3u) return eval_axe_sdf(x, y, z, p, sum_ores, need_material);
    if (cls == 4u) return eval_katana_sdf(x, y, z, p, sum_ores, need_material);
    if (cls == 5u) return eval_hammer_sdf(x, y, z, p, sum_ores, need_material);
    return eval_sword_sdf(x, y, z, p, sum_ores, need_material);
}

typedef struct surf_ctx {
    uint8_t weapon_class;
    const vf_sdf_sword_params_t *p;
    float         sum_ores;
    vf_svo_quad_t *quads;
    uint32_t      max_quads;
    uint32_t      qcnt;
    uint8_t       icon_mat[64][64];
    uint8_t       icon_shade[64][64];
    int8_t        icon_z[64][64];
} surf_ctx_t;

static void traverse_surface_only(surf_ctx_t *ctx, uint32_t ox, uint32_t oy, uint32_t oz, uint32_t size) {
    uint32_t max_y = (ctx->weapon_class == 2u) ? 256u : 128u;
    if (ox >= VF_SVO_GRID_X || oy >= max_y || oz >= VF_SVO_GRID_Z) return;

    float cx = (float)ox + (float)size * 0.5f - 0.5f;
    float cy = (float)oy + (float)size * 0.5f - 0.5f;
    float cz = (float)oz + (float)size * 0.5f - 0.5f;

    if (size == 1u) {
        sdf_eval_res_t c = eval_weapon_sdf(ctx->weapon_class, cx, cy, cz, ctx->p, ctx->sum_ores, 1);
        if (c.dist > 0.0f) return;

        /* Record 2D icon slice: frontal for Shield, 45-deg diagonal for Sword/others */
        int32_t px, py;
        if (ctx->weapon_class == 1u) {
            px = (int32_t)lroundf(31.5f + ((float)ox - 31.5f) * 0.62f);
            py = 63 - (int32_t)lroundf(31.5f + ((float)oy - 64.0f) * 0.62f);
        } else if (ctx->weapon_class == 2u) {
            float along = (float)oy * 0.43f;
            float across = (float)ox - 31.5f;
            float u = (along / 0.88f + across / 0.72f) * 0.5f;
            float v = (along / 0.88f - across / 0.72f) * 0.5f;
            px = (int32_t)lroundf(u);
            py = 63 - (int32_t)lroundf(v);
        } else if (ctx->weapon_class == 5u) {
            float along = (float)oy * 0.42f;
            float across = ((float)ox - 31.5f) * 0.50f;
            float u = (along + across) * 0.68f + 12.0f;
            float v = (along - across) * 0.68f + 12.0f;
            px = (int32_t)lroundf(u);
            py = 63 - (int32_t)lroundf(v);
        } else if (ctx->weapon_class == 4u) {
            float along = (float)oy * 0.44f;
            float across = ((float)ox - 31.5f) * 0.58f;
            float u = (along + across) * 0.72f + 10.0f;
            float v = (along - across) * 0.72f + 10.0f;
            px = (int32_t)lroundf(u);
            py = 63 - (int32_t)lroundf(v);
        } else if (ctx->weapon_class == 3u) {
            float along = (float)oy * 0.42f;
            float across = ((float)ox - 31.5f) * 0.52f;
            float u = (along + across) * 0.68f + 12.0f;
            float v = (along - across) * 0.68f + 12.0f;
            px = (int32_t)lroundf(u);
            py = 63 - (int32_t)lroundf(v);
        } else {
            float along = (float)oy - 2.0f;
            float across = (float)ox - 31.5f;
            float u = (along / 0.82f + across / 0.72f) * 0.5f;
            float v = (along / 0.82f - across / 0.72f) * 0.5f;
            px = (int32_t)lroundf(u);
            py = 63 - (int32_t)lroundf(v);
        }
        if (px >= 0 && px < 64 && py >= 0 && py < 64 && (int8_t)oz > ctx->icon_z[py][px]) {
            ctx->icon_z[py][px]     = (int8_t)oz;
            ctx->icon_mat[py][px]   = c.material;
            ctx->icon_shade[py][px] = c.shade;
        }

        /* Check 6 neighbors via fast SDF dist (only emit boundary quads!) */
        static const int dx[6] = { 1, -1, 0,  0, 0,  0 };
        static const int dy[6] = { 0,  0, 1, -1, 0,  0 };
        static const int dz[6] = { 0,  0, 0,  0, 1, -1 };
        for (int f = 0; f < 6; ++f) {
            int nx = (int)ox + dx[f], ny = (int)oy + dy[f], nz = (int)oz + dz[f];
            int is_air = (nx < 0 || ny < 0 || nz < 0 ||
                          nx >= (int)VF_SVO_GRID_X || ny >= (int)max_y || nz >= (int)VF_SVO_GRID_Z);
            if (!is_air) {
                is_air = (eval_weapon_sdf(ctx->weapon_class, (float)nx, (float)ny, (float)nz, ctx->p, ctx->sum_ores, 0).dist > 0.0f);
            }
            if (is_air && ctx->qcnt < ctx->max_quads) {
                ctx->quads[ctx->qcnt++] = (vf_svo_quad_t){
                    .x = (uint8_t)ox, .y = (uint8_t)oy, .z = (uint8_t)oz,
                    .w = 1, .h = 1, .face = (uint8_t)f,
                    .material = c.material, .shade = c.shade
                };
            }
        }
        return;
    }

    /* Surface-Only Pruning: prune BOTH outer air (d > +half_diag) AND deep solid interior (d < -half_diag)! */
    float half_diag = ((float)size * 0.5f * 1.73205f) / 64.0f + 0.04f;
    float d = eval_weapon_sdf(ctx->weapon_class, cx, cy, cz, ctx->p, ctx->sum_ores, 0).dist;
    if (fabsf(d) > half_diag) return;

    uint32_t half = size >> 1;
    for (uint32_t oct = 0; oct < 8u; ++oct) {
        traverse_surface_only(ctx,
                              ox + ((oct & 1u) ? half : 0u),
                              oy + ((oct & 2u) ? half : 0u),
                              oz + ((oct & 4u) ? half : 0u),
                              half);
    }
}

uint32_t vf_sdf_bake_sword_surface(const vf_sdf_sword_params_t *p,
                                   vf_svo_quad_t *out_quads, uint32_t max_quads,
                                   uint32_t *out_icon_64x64)
{
    return vf_sdf_bake_weapon_surface(0u, p, out_quads, max_quads, out_icon_64x64);
}

uint32_t vf_sdf_bake_weapon_surface(uint8_t weapon_class, const vf_sdf_sword_params_t *p,
                                    vf_svo_quad_t *out_quads, uint32_t max_quads,
                                    uint32_t *out_icon_64x64)
{
    surf_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    memset(ctx.icon_z, -1, sizeof(ctx.icon_z));

    float sum = 0.0f;
    for (int i = 0; i < 7; ++i) sum += (float)p->ores[i];
    if (sum < 1.0f) sum = 1.0f;

    ctx.weapon_class = weapon_class;
    ctx.p            = p;
    ctx.sum_ores  = sum;
    ctx.quads     = out_quads;
    ctx.max_quads = max_quads;

    traverse_surface_only(&ctx, 0u, 0u, 0u, (weapon_class == 2u) ? 256u : 128u);

    if (out_icon_64x64) {
        memset(out_icon_64x64, 0, sizeof(uint32_t) * 64u * 64u);
        for (int py = 0; py < 64; ++py) {
            for (int px = 0; px < 64; ++px) {
                uint8_t mat = ctx.icon_mat[py][px];
                if (mat != 0u) {
                    uint32_t s = (uint32_t)ctx.icon_shade[py][px] + (uint32_t)ctx.icon_z[py][px] * 2u;
                    if (s > 255u) s = 255u;
                    out_icon_64x64[py * 64 + px] = vf_ore_palette_rgba(mat, (uint8_t)s);
                }
            }
        }
        /* Crisp 1-pixel dark outline */
        uint32_t tmp[64u * 64u];
        memcpy(tmp, out_icon_64x64, sizeof(tmp));
        for (int py = 1; py < 63; ++py) {
            for (int px = 1; px < 63; ++px) {
                if (tmp[py * 64 + px] != 0u) continue;
                if (tmp[py * 64 + px - 1] || tmp[py * 64 + px + 1] ||
                    tmp[(py - 1) * 64 + px] || tmp[(py + 1) * 64 + px]) {
                    out_icon_64x64[py * 64 + px] = 0xFF101014u;
                }
            }
        }
    }

    return ctx.qcnt;
}
