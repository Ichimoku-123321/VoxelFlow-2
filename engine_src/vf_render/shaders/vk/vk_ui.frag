#version 460

layout(push_constant) uniform Push {
    vec2 u_FbSize;
    uint u_HasSceneTex;
} pc;

layout(std140, set = 0, binding = 1) uniform UiClips {
    vec4 u_Clips[64];
};

layout(set = 0, binding = 2) uniform sampler2DArray u_UiTexArray;

layout(location = 0) in vec2 v_LocalPx;
layout(location = 1) in vec2 v_SizePx;
layout(location = 2) in vec4 v_Col;
layout(location = 3) in vec4 v_BorderCol;
layout(location = 4) in float v_Radius;
layout(location = 5) in float v_BorderPx;
layout(location = 6) flat in uint v_ClipId;
layout(location = 7) flat in uint v_Flags;

layout(location = 0) out vec4 FragColor;

float sd_rounded_box(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + vec2(r);
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

vec3 hsv2rgb(vec3 c) {
    vec4 K = vec4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    vec3 p = abs(fract(c.xxx + K.xyz) * 6.0 - K.www);
    return c.z * mix(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y);
}

void main() {
    if (v_ClipId > 0u && v_ClipId < 64u) {
        vec4 cr = u_Clips[v_ClipId];
        vec2 sc = vec2(gl_FragCoord.x, pc.u_FbSize.y - gl_FragCoord.y);
        if (sc.x < cr.x || sc.x > cr.z || sc.y < cr.y || sc.y > cr.w) {
            discard;
        }
    }

    if (v_Flags == 1u) {
        FragColor = v_Col;
        return;
    }

    if (v_Flags == 2u) {
        vec2 uv = (v_LocalPx / v_SizePx) * 2.0 - 1.0;
        uv.y = -uv.y;
        float r = length(uv);
        float hue_cur = v_Col.r;
        float sat_cur = v_Col.g;
        float val_cur = v_Col.b;
        if (r >= 0.65 && r <= 1.0) {
            float ang = atan(uv.y, uv.x);
            float h = fract(ang / 6.2831853);
            vec3 rgb = hsv2rgb(vec3(h, 1.0, 1.0));
            float aa_ring = smoothstep(0.65, 0.68, r) * (1.0 - smoothstep(0.96, 0.99, r));
            float ha = hue_cur * 6.2831853;
            vec2 hp = vec2(cos(ha), sin(ha)) * 0.82;
            float hd = length(uv - hp);
            if (hd < 0.09 && hd > 0.055) rgb = vec3(1.0);
            FragColor = vec4(rgb, aa_ring);
            return;
        }
        float dm = abs(uv.x) + abs(uv.y);
        if (dm <= 0.58) {
            float u = (uv.x + uv.y) / 1.12 + 0.5;
            float v = (uv.y - uv.x) / 1.12 + 0.5;
            float s = clamp(u, 0.0, 1.0);
            float val = clamp(v, 0.0, 1.0);
            vec3 rgb = hsv2rgb(vec3(hue_cur, s, val));
            float aa_d = 1.0 - smoothstep(0.54, 0.58, dm);
            vec2 mp = vec2((sat_cur - val_cur) * 0.56, (sat_cur + val_cur - 1.0) * 0.56);
            float md = length(uv - mp);
            if (md < 0.075 && md > 0.045) rgb = vec3(1.0);
            FragColor = vec4(rgb, aa_d);
            return;
        }
        discard;
    }

    if (v_Flags == 6u) {
        vec3 dcol = texture(u_UiTexArray, vec3(v_LocalPx / 64.0, 1.0)).rgb;
        FragColor = vec4(dcol * v_Col.rgb, v_Col.a);
        return;
    }

    if (v_Flags == 7u) {
        vec4 ic = texture(u_UiTexArray, vec3(v_LocalPx / v_SizePx, v_Radius));
        if (ic.a < 0.05) discard;
        FragColor = ic * v_Col;
        return;
    }

    if (v_Flags == 8u) {
        FragColor = v_Col;
        return;
    }

    if (v_Flags >= 9u && v_Flags <= 11u) {
        /* 3D isometric Minecraft block (9=full cube, 10=half slab, 11=thin plate) in 1 UI quad */
        float h_frac  = (v_Flags == 9u) ? 1.0 : ((v_Flags == 10u) ? 0.5 : 0.25);
        float y_shift = 1.0 - h_frac;
        vec2 p = (v_LocalPx / max(v_SizePx, vec2(1.0))) * 2.0 - 1.0;
        const float s  = 0.90;
        const float hx = s * 0.8660254;
        const float hy = s * 0.50;
        float x = p.x / hx;
        float y = p.y / hy - y_shift;

        float tex_top   = v_Radius;
        float tex_left  = v_BorderPx;
        float tex_right = floor(v_BorderCol.r * 255.0 + 0.5) + floor(v_BorderCol.g * 255.0 + 0.5) * 256.0;

        vec2  uv = vec2(0.0);
        float layer = -1.0;
        float shade = 1.0;

        float tu = 0.5 * ((y + 2.0) + x);
        float tv = 0.5 * ((y + 2.0) - x);
        if (tu >= 0.0 && tu <= 1.0 && tv >= 0.0 && tv <= 1.0) {
            uv = vec2(tu, tv);
            layer = tex_top;
            shade = 1.00;
        } else if (x <= 0.0) {
            float lu = x + 1.0;
            float lv = 0.5 * (y - x);
            if (lu >= 0.0 && lu <= 1.0 && lv >= 0.0 && lv <= h_frac) {
                uv = vec2(lu, lv + y_shift);
                layer = tex_left;
                shade = 0.80;
            }
        } else {
            float ru = x;
            float rv = 0.5 * (y + x);
            if (ru >= 0.0 && ru <= 1.0 && rv >= 0.0 && rv <= h_frac) {
                uv = vec2(ru, rv + y_shift);
                layer = tex_right;
                shade = 0.60;
            }
        }

        if (layer < 0.0) discard;
        vec4 ic = texture(u_UiTexArray, vec3(clamp(uv, 0.001, 0.999), layer));
        if (ic.a < 0.05) discard;
        FragColor = vec4(ic.rgb * shade * v_Col.rgb, ic.a * v_Col.a);
        return;
    }

    if (v_Flags == 4u || v_Flags == 5u) {
        float dl = v_LocalPx.x, dt = v_LocalPx.y;
        float dr = v_SizePx.x - v_LocalPx.x, db = v_SizePx.y - v_LocalPx.y;
        float dmin = min(min(dl, dt), min(dr, db));
        bool tl = (dt <= dr && dt < db && dt <= dl) || (dl < dr && dl <= db && dl < dt);
        float bw = clamp(v_BorderPx, 1.5, 4.0);
        if (v_Flags == 4u) {
            if (dmin < 1.0) { FragColor = vec4(v_BorderCol.rgb * 0.35, 1.0); return; }
            if (dmin < 1.0 + bw) {
                vec3 c = tl ? v_BorderCol.rgb * 0.45 : mix(v_BorderCol.rgb, vec3(1.0), 0.35);
                FragColor = vec4(c, 1.0); return;
            }
            FragColor = v_Col; return;
        } else {
            float fw = bw + 2.0;
            if (dmin < 1.0) { FragColor = vec4(v_BorderCol.rgb * 0.25, 1.0); return; }
            if (dmin < fw) {
                vec3 c = tl ? mix(v_BorderCol.rgb, vec3(1.0), 0.32) : v_BorderCol.rgb * 0.45;
                FragColor = vec4(c, 1.0); return;
            }
            FragColor = v_Col; return;
        }
    }

    vec2 half_sz = v_SizePx * 0.5;
    vec2 p = v_LocalPx - half_sz;
    float r = clamp(v_Radius, 0.0, min(half_sz.x, half_sz.y));
    float d = sd_rounded_box(p, half_sz, r);
    if (d > 0.5) discard;

    float aa = 1.0 - smoothstep(-0.5, 0.5, d);
    vec4 col = v_Col;
    if (v_BorderPx > 0.0) {
        float bm = smoothstep(-v_BorderPx - 0.5, -v_BorderPx + 0.5, d);
        col = mix(v_Col, v_BorderCol, bm);
    }
    FragColor = vec4(col.rgb, col.a * aa);
}
