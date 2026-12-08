#version 460

/* 8-byte DOD Flora Block Instance (10,000 grass blocks = 80 KB VRAM) */
struct FloraInst {
    uint lo; /* lx(4) | ly(4) | lz(4) | kind(4) | tex_layer(14) | tint_id(2) */
    uint hi; /* sec_idx(16) | stage_meta(8) | flags(8) */
};

layout(std430, set = 0, binding = 1) readonly buffer SectionOrigins {
    ivec4 g_origins[];
};
layout(std140, set = 0, binding = 9) uniform WorldUniforms {
    mat4  u_ViewProj;
    vec4  u_CamPos;
    vec4  u_FogColorEnd;
    ivec4 u_OccOriginCount;
    vec4  u_AmbientFrame;
};
layout(std430, set = 0, binding = 10) readonly buffer FloraInstances {
    FloraInst g_flora[];
};
layout(std430, set = 0, binding = 11) readonly buffer FloraField {
    vec4 u_wind_time;    /* wind_x, wind_z, time_sec, gust_amp */
    vec4 u_benders[16];  /* xyz = world pos of feet/body, w = radius (0 = unused) */
};
layout(set = 0, binding = 12) uniform sampler2D u_FootprintTex;

layout(location = 0) out vec2 v_UV;
layout(location = 1) flat out uint v_TexLayer;
layout(location = 2) out float v_AO;
layout(location = 3) out vec3 v_WorldPos;
layout(location = 4) out vec3 v_Normal;
layout(location = 5) out vec3 v_Tint;
layout(location = 6) out float v_Dist;
layout(location = 7) out vec2 v_BladeEdge; /* x = local u in [0..1], y = 1.0 if Sub-UV sliced blade */

/* 2-segment quad template (12 verts per blade: 2 segments x 6 verts) */
const vec2 SEG_VERTS[6] = vec2[6](
    vec2(-0.5, 0.0), vec2(0.5, 0.0), vec2(0.5, 1.0),
    vec2(-0.5, 0.0), vec2(0.5, 1.0), vec2(-0.5, 1.0)
);

/* 5 overlapping Sub-UV windows for grass blades (avoids harsh mid-blade vertical cuts) */
const vec2 GRASS_U_RANGE[5] = vec2[5](
    vec2(0.00, 0.44),
    vec2(0.18, 0.62),
    vec2(0.38, 0.82),
    vec2(0.56, 1.00),
    vec2(0.10, 0.54)
);

uint hash_u32(uint x) {
    x ^= x >> 16u;
    x *= 0x7feb352du;
    x ^= x >> 15u;
    x *= 0x846ca68bu;
    x ^= x >> 16u;
    return x;
}

float hash_f(uint x) {
    return float(hash_u32(x) & 0xFFFFu) / 65535.0;
}

vec3 get_biome_tint(uint tint_id, float shade_var, float t_height) {
    if (tint_id == 0u) return vec3(1.0);
    /* Lush plains biome green (#79C05A) with subtle root-to-tip warmth & per-blade variation */
    vec3 base = (tint_id == 1u) ? vec3(0.475, 0.753, 0.353)
              : ((tint_id == 2u) ? vec3(0.380, 0.660, 0.300)
                                 : vec3(0.540, 0.780, 0.420));
    vec3 tip_boost = mix(vec3(0.76, 0.80, 0.74), vec3(1.12, 1.10, 0.96), t_height);
    return base * tip_boost * (0.90 + 0.22 * shade_var);
}

void main() {
    FloraInst inst = g_flora[gl_InstanceIndex];
    uint lx        = inst.lo & 15u;
    uint ly        = (inst.lo >> 4u) & 15u;
    uint lz        = (inst.lo >> 8u) & 15u;
    uint kind      = (inst.lo >> 12u) & 15u;
    uint tex_layer = (inst.lo >> 16u) & 0x3FFFu;
    uint tint_id   = (inst.lo >> 30u) & 3u;

    uint sec_idx    = inst.hi & 0xFFFFu;
    uint stage_meta = (inst.hi >> 16u) & 0xFFu;

    ivec3 orig = g_origins[sec_idx].xyz;
    vec3 blk_pos = vec3(orig) + vec3(float(lx), float(ly), float(lz));

    /* 5 blades max * 2 segments * 6 verts = 60 verts per instance */
    uint blade  = uint(gl_VertexIndex) / 12u;
    uint b_rem  = uint(gl_VertexIndex) % 12u;
    uint seg    = b_rem / 6u;
    uint corner = b_rem % 6u;

    vec3 to_cam = (blk_pos + vec3(0.5, 0.5, 0.5)) - u_CamPos.xyz;
    float dist  = length(to_cam);

    /* Distance cull (>58 blocks) -> degenerate triangle rejected before clipper */
    if (dist > 58.0) {
        gl_Position = vec4(0.0);
        return;
    }

    uint seed = hash_u32(uint(orig.x + int(lx)) * 73856093u ^
                         uint(orig.y + int(ly)) * 19349663u ^
                         uint(orig.z + int(lz)) * 83492791u ^
                         (blade * 2654435761u));

    /* Smooth LOD on grass: shrink extra blades 2..4 over 20..26 blocks, widen 0..1 to keep silhouette */
    float lod_extra = 1.0 - smoothstep(20.0, 26.0, dist);
    float far_fade  = 1.0 - smoothstep(50.0, 58.0, dist);

    vec3 root = blk_pos + vec3(0.5, 0.0, 0.5);
    float width = 0.88;
    float height = 0.92;
    float yaw = 0.0;
    vec2 u_rng = vec2(0.0, 1.0);
    float is_sub_uv = 0.0;
    float is_hanging = 0.0;
    float bend_scale = 1.0;

    if (kind == 0u) {
        /* VF_FLORA_GRASS: 5 Sub-UV sliced blades */
        if (blade >= 2u && lod_extra < 0.01) {
            gl_Position = vec4(0.0);
            return;
        }
        float ox = (hash_f(seed + 1u) - 0.5) * 0.56;
        float oz = (hash_f(seed + 2u) - 0.5) * 0.56;
        root = blk_pos + vec3(0.5 + ox, 0.0, 0.5 + oz);
        yaw = hash_f(seed + 3u) * 3.14159265;
        u_rng = GRASS_U_RANGE[blade];
        is_sub_uv = 1.0;
        float h_base = (stage_meta == 1u) ? 1.05 : 0.85; /* tall grass upper/lower slightly fuller */
        height = h_base * (0.78 + 0.36 * hash_f(seed + 4u)) * far_fade;
        width  = 0.44 * (0.85 + 0.30 * hash_f(seed + 5u));
        if (blade >= 2u) {
            height *= lod_extra;
            width  *= lod_extra;
        } else {
            width *= mix(1.32, 1.0, lod_extra);
        }
        bend_scale = 1.15;
    } else if (kind == 1u) {
        /* VF_FLORA_CROSS: flowers, saplings, mushrooms, sugar cane, firefly bush, bamboo */
        if (blade >= 2u) { gl_Position = vec4(0.0); return; }
        float ox = (hash_f(seed - blade * 2654435761u + 7u) - 0.5) * 0.24;
        float oz = (hash_f(seed - blade * 2654435761u + 8u) - 0.5) * 0.24;
        root = blk_pos + vec3(0.5 + ox, 0.0, 0.5 + oz);
        yaw = (blade == 0u) ? 0.78539816 : -0.78539816;
        width  = (stage_meta == 2u) ? 0.50 : 0.90; /* narrow for bamboo/mushrooms if flagged */
        height = 0.96 * far_fade;
        bend_scale = (stage_meta == 3u) ? 0.45 : 0.85; /* stiffer stems for saplings/cane */
    } else if (kind == 2u) {
        /* VF_FLORA_CROP: 4-plane Minecraft '#' grid */
        if (blade >= 4u) { gl_Position = vec4(0.0); return; }
        if (blade == 0u)      { root = blk_pos + vec3(0.25, -0.0625, 0.5); yaw = 1.57079633; }
        else if (blade == 1u) { root = blk_pos + vec3(0.75, -0.0625, 0.5); yaw = 1.57079633; }
        else if (blade == 2u) { root = blk_pos + vec3(0.5, -0.0625, 0.25); yaw = 0.0; }
        else                  { root = blk_pos + vec3(0.5, -0.0625, 0.75); yaw = 0.0; }
        width = 0.98;
        height = 0.96 * far_fade;
        bend_scale = 0.70;
    } else if (kind == 3u) {
        /* VF_FLORA_VINE: up to 4 wall-clinging planes (stage_meta bits 0..3 = S/N/E/W) */
        if (blade >= 4u || ((stage_meta & (1u << blade)) == 0u)) {
            gl_Position = vec4(0.0);
            return;
        }
        if (blade == 0u)      { root = blk_pos + vec3(0.5, 0.0, 0.94); yaw = 0.0; }
        else if (blade == 1u) { root = blk_pos + vec3(0.5, 0.0, 0.06); yaw = 3.14159265; }
        else if (blade == 2u) { root = blk_pos + vec3(0.94, 0.0, 0.5); yaw = 1.57079633; }
        else                  { root = blk_pos + vec3(0.06, 0.0, 0.5); yaw = -1.57079633; }
        width = 1.0;
        height = 1.0 * far_fade;
        bend_scale = 0.25;
    } else {
        /* VF_FLORA_HANGING (kind == 4u): pale hanging moss anchored at ceiling */
        if (blade >= 2u) { gl_Position = vec4(0.0); return; }
        root = blk_pos + vec3(0.5, 1.0, 0.5);
        yaw = (blade == 0u) ? 0.78539816 : -0.78539816;
        width = 0.92;
        height = 0.98 * far_fade;
        is_hanging = 1.0;
        bend_scale = 0.65;
    }

    vec2 sv = SEG_VERTS[corner];
    float t0 = float(seg) * 0.5;
    float t1 = t0 + 0.5;
    float t_v = mix(t0, t1, sv.y); /* 0 at bottom, 1 at top of quad */
    float flex = (is_hanging > 0.5) ? (1.0 - t_v) : t_v;
    float flex2 = flex * flex;

    /* 1. Wind wave + slow gusts */
    float time = u_wind_time.z;
    vec2 wdir = u_wind_time.xy;
    float phase = dot(root.xz, wdir) * 0.38 + time * 2.35 + hash_f(seed + 9u) * 1.4;
    float gust  = 0.65 + 0.45 * sin(dot(root.xz, vec2(0.11, -0.09)) + time * 0.75);
    vec2 wind_disp = wdir * (sin(phase) * 0.11 + 0.04 * cos(phase * 1.9)) * gust * bend_scale;

    /* 2. Toroidal 64x64 RGBA16F footprint trail (B = footY, prevents bleeding across floors/caves) */
    vec2 fp_uv = fract(root.xz / 16.0);
    vec4 fp = textureLod(u_FootprintTex, fp_uv, 0.0);
    vec2 trail_disp = vec2(0.0);
    if (fp.a > 0.01 && abs(root.y - fp.b) < 1.5 && is_hanging < 0.5) {
        trail_disp = fp.rg * 0.68 * bend_scale;
    }

    /* 3. Instant radial bend from player feet + active dynamic bodies (g_benders[16]) */
    vec2 inst_disp = vec2(0.0);
    if (is_hanging < 0.5) {
        for (uint b = 0u; b < 16u; ++b) {
            vec4 bnd = u_benders[b];
            if (bnd.w <= 0.01) break;
            float dy = root.y - bnd.y;
            if (dy > -0.6 && dy < 1.5) {
                vec2 d = root.xz - bnd.xz;
                float d2 = dot(d, d);
                float r = bnd.w;
                if (d2 < r * r) {
                    float dlen = sqrt(max(d2, 1e-5));
                    float push = smoothstep(r, 0.12, dlen);
                    vec2 dir = (dlen > 0.01) ? (d / dlen) : vec2(cos(yaw), sin(yaw));
                    inst_disp += dir * push * 0.78 * bend_scale;
                }
            }
        }
    }

    vec2 total_xz = wind_disp + trail_disp + inst_disp;
    float bend_len = length(total_xz);
    float max_bend = 0.85 * height;
    if (bend_len > max_bend && bend_len > 1e-4) {
        total_xz *= (max_bend / bend_len);
        bend_len = max_bend;
    }

    /* Arc-length preservation: bending sideways pulls tip downward cleanly */
    float y_drop = (is_hanging > 0.5) ? 0.0 : (height - sqrt(max(height * height - bend_len * bend_len * 0.72, 0.04)));

    float cy = cos(yaw), sy = sin(yaw);
    vec3 right = vec3(cy, 0.0, sy);
    vec3 face_n = vec3(-sy, 0.0, cy);

    float local_y = (is_hanging > 0.5) ? (-height * (1.0 - t_v)) : (height * t_v - y_drop * flex2);
    vec3 world_pos = root + right * (sv.x * width) + vec3(total_xz.x * flex2, local_y, total_xz.y * flex2);

    v_WorldPos  = world_pos;
    v_TexLayer  = tex_layer;
    v_AO        = mix(0.62, 1.0, flex); /* soft root contact AO */
    /* Upward-biased normal prevents harsh dark edges under low side sun */
    v_Normal    = normalize(mix(vec3(0.0, 1.0, 0.0), face_n, 0.35));
    v_Tint      = get_biome_tint(tint_id, hash_f(seed + 11u), flex);
    v_Dist      = dist;

    float u_local = sv.x + 0.5;
    v_UV = vec2(mix(u_rng.x, u_rng.y, u_local), 1.0 - t_v);
    v_BladeEdge = vec2(u_local, is_sub_uv);

    vec4 clip = u_ViewProj * vec4(world_pos - u_CamPos.xyz, 1.0);
    clip.z = clip.z * 0.5 + clip.w * 0.5;
    gl_Position = clip;
}
