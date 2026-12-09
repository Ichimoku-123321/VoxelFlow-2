#version 460

layout(std430, set = 0, binding = 0) readonly buffer SolidFaces {
    uvec2 g_faces[];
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
/* SSOT per-layer texture metadata: bits 0..2=light_profile, bit 3=selective_emissive, bits 4..5=uv_crop, bit 6=is_lava */
layout(std430, set = 0, binding = 13) readonly buffer TexMeta {
    uint g_tex_meta[];
};
struct BodyXform {
    vec4 pos_scale;
    vec4 quat;
};
layout(std430, set = 0, binding = 14) readonly buffer BodyBuf {
    BodyXform g_bodies[];
};

vec3 qrot(vec4 q, vec3 v) {
    vec3 t = 2.0 * cross(q.xyz, v);
    return v + q.w * t + cross(q.xyz, t);
}

layout(location = 0) out vec2 v_UV;
layout(location = 1) flat out uint v_TexLayer;
layout(location = 2) out float v_AO;
layout(location = 3) out vec3 v_WorldPos;
layout(location = 4) out vec3 v_Normal;
layout(location = 5) flat out vec2 v_Mat;

const vec3 QUAD_OFFSETS[6][6] = vec3[6][6](
    vec3[6](vec3(0,0,1), vec3(1,0,1), vec3(1,1,1), vec3(0,0,1), vec3(1,1,1), vec3(0,1,1)),
    vec3[6](vec3(1,0,0), vec3(0,0,0), vec3(0,1,0), vec3(1,0,0), vec3(0,1,0), vec3(1,1,0)),
    vec3[6](vec3(1,0,1), vec3(1,0,0), vec3(1,1,0), vec3(1,0,1), vec3(1,1,0), vec3(1,1,1)),
    vec3[6](vec3(0,0,0), vec3(0,0,1), vec3(0,1,1), vec3(0,0,0), vec3(0,1,1), vec3(0,1,0)),
    vec3[6](vec3(0,1,1), vec3(1,1,1), vec3(1,1,0), vec3(0,1,1), vec3(1,1,0), vec3(0,1,0)),
    vec3[6](vec3(0,0,0), vec3(1,0,0), vec3(1,0,1), vec3(0,0,0), vec3(1,0,1), vec3(0,0,1))
);
const vec3 FACE_NORMALS[6] = vec3[6](
    vec3(0,0,1), vec3(0,0,-1), vec3(1,0,0), vec3(-1,0,0), vec3(0,1,0), vec3(0,-1,0)
);
const vec2 QUAD_UVS[6] = vec2[6](
    vec2(0,1), vec2(1,1), vec2(1,0), vec2(0,1), vec2(1,0), vec2(0,0)
);

void main() {
    uint face_idx = uint(gl_VertexIndex) / 6u;
    uint corner   = uint(gl_VertexIndex) % 6u;
    uvec2 pf      = g_faces[face_idx];
    uint lo = pf.x;
    uint hi = pf.y;
    vec3 bpos = vec3(float(lo & 31u), float((lo >> 5) & 31u), float((lo >> 10) & 31u));
    uint nrm  = (lo >> 15) & 7u;
    v_TexLayer = (lo >> 18) & 0x3FFFu;
    ivec3 sec_origin = g_origins[gl_BaseInstance].xyz;
    float fw = float((hi & 15u) + 1u);
    float fh = float(((hi >> 4) & 15u) + 1u);
    vec3 qscale = (nrm < 2u) ? vec3(fw, fh, 1.0) : (nrm < 4u) ? vec3(1.0, fh, fw) : vec3(fw, 1.0, fh);
    uint pbr_tag = (hi >> 28) & 15u;
    vec3 qoff = QUAD_OFFSETS[nrm][corner];
    vec3 world_pos = vec3(sec_origin) + bpos + qoff * qscale;
    v_Normal   = FACE_NORMALS[nrm];
    v_UV       = QUAD_UVS[corner] * vec2(fw, fh);
    uint ao_bits = (hi >> 8) & 0xFFu;
    v_AO = 0.65 + 0.35 * (float((ao_bits >> ((corner & 3u) * 2u)) & 3u) / 3.0);

    uint meta0 = g_tex_meta[v_TexLayer & 2047u];

    if (pbr_tag == 3u) {
        /* Sub-voxel face (3/20 SHAPE): u0(4)|v0(4)|du_m1(4)|dv_m1(4)|depth4(4)|ao(8)|3(4) */
        float u0 = float(hi & 15u) * 0.0625;
        float v0 = float((hi >> 4u) & 15u) * 0.0625;
        float du = float(((hi >> 8u) & 15u) + 1u) * 0.0625;
        float dv = float(((hi >> 12u) & 15u) + 1u) * 0.0625;
        uint  d4 = (hi >> 16u) & 15u;
        float dep = float(((nrm & 1u) == 0u) ? (d4 + 1u) : d4) * 0.0625;
        uint  sao = (hi >> 20u) & 0xFFu;
        v_AO = 0.65 + 0.35 * (float((sao >> ((corner & 3u) * 2u)) & 3u) / 3.0);

        vec3 lpos;
        if (nrm < 2u) {
            float lx = u0 + qoff.x * du;
            float ly = v0 + qoff.y * dv;
            lpos = vec3(lx, ly, dep);
            v_UV = vec2((nrm == 0u) ? lx : (1.0 - lx), 1.0 - ly);
        } else if (nrm < 4u) {
            float lz = u0 + qoff.z * du;
            float ly = v0 + qoff.y * dv;
            lpos = vec3(dep, ly, lz);
            v_UV = vec2((nrm == 2u) ? (1.0 - lz) : lz, 1.0 - ly);
        } else {
            float lx = u0 + qoff.x * du;
            float lz = v0 + qoff.z * dv;
            lpos = vec3(lx, dep, lz);
            v_UV = vec2(lx, lz);
        }
        world_pos = vec3(sec_origin) + bpos + lpos;
        /* SSOT UV crop mode (bits 4..5 of g_tex_meta): 1=torch, 2=lantern, 3=candle */
        uint crop_mode = (meta0 >> 4u) & 3u;
        if (crop_mode != 0u) {
            float q_u = (nrm < 2u) ? qoff.x : ((nrm < 4u) ? qoff.z : qoff.x);
            float q_v = (nrm < 4u) ? qoff.y : qoff.z;
            if (crop_mode == 1u) {
                if (nrm < 4u) v_UV = vec2(mix(7.0/16.0, 9.0/16.0, q_u), mix(1.0, 6.0/16.0, q_v));
                else          v_UV = vec2(mix(7.0/16.0, 9.0/16.0, q_u), mix(6.0/16.0, 8.0/16.0, q_v));
            } else if (crop_mode == 2u) {
                if (nrm < 4u) v_UV = vec2(mix(0.0, 6.0/16.0, q_u), mix(9.0/16.0, 2.0/16.0, q_v));
                else          v_UV = vec2(mix(0.0, 6.0/16.0, q_u), mix(9.0/16.0, 15.0/16.0, q_v));
            } else {
                if (nrm < 4u) v_UV = vec2(mix(0.0, 2.0/16.0, q_u), mix(14.0/16.0, 8.0/16.0, q_v));
                else          v_UV = vec2(mix(0.0, 2.0/16.0, q_u), mix(6.0/16.0, 8.0/16.0, q_v));
            }
        }
        v_Mat = vec2(0.82, 0.0);
    } else if (pbr_tag == 2u) {
        /* Fluid face: hi bits 25..27 = level (0..7), bit 24 = falling, bits 16..23 = roughness */
        uint fl_lvl  = (hi >> 25) & 7u;
        uint fl_fall = (hi >> 24) & 1u;
        uint gframe  = floatBitsToUint(u_AmbientFrame.w);
        float top_h  = (fl_fall == 1u) ? 1.0 : clamp(0.875 - float(fl_lvl) * 0.11, 0.10, 0.875);
        if (qoff.y > 0.5) {
            world_pos.y = float(sec_origin.y) + bpos.y + top_h;
        } else if (nrm < 4u) {
            v_UV.y *= top_h;
        }
        bool is_lava = ((meta0 & 64u) != 0u);
        bool is_flow = (fl_lvl > 0u || fl_fall == 1u);
        uint anim_f  = is_lava ? ((gframe >> 3u) & 15u) : ((gframe >> 2u) & 15u);
        v_TexLayer   = v_TexLayer + (is_flow ? 16u : 0u) + anim_f;
        float ftime  = float(gframe & 0xFFFFu);
        float spd    = is_lava ? (is_flow ? 0.006 : 0.0015) : (fl_fall == 1u ? 0.022 : (is_flow ? 0.012 : 0.002));
        if (nrm < 4u) v_UV.y -= ftime * spd;
        else          v_UV.y += ftime * spd;
        float rough  = clamp(float((hi >> 16) & 0xFFu) / 255.0, 0.08, 0.98);
        v_Mat = vec2(rough, 0.0);
    } else if (pbr_tag == 1u) {
        float rough = clamp(float((hi >> 16) & 0xFFu) / 255.0, 0.08, 0.98);
        float metal = float((hi >> 24) & 1u);
        v_Mat = vec2(rough, metal);
    } else {
        v_Mat = vec2(0.85, 0.0);
    }

    uint bid = uint(g_origins[gl_BaseInstance].w) & 63u;
    if (bid > 0u) {
        BodyXform bx = g_bodies[bid];
        world_pos = bx.pos_scale.xyz + qrot(bx.quat, world_pos * bx.pos_scale.w);
        v_Normal  = qrot(bx.quat, v_Normal);
    }

    uint prof = g_tex_meta[v_TexLayer & 2047u] & 7u;
    v_Mat.y = (prof != 0u) ? float(prof) : v_Mat.y;
    v_WorldPos = world_pos;

    vec4 clip = u_ViewProj * vec4(world_pos - u_CamPos.xyz, 1.0);
    clip.z = clip.z * 0.5 + clip.w * 0.5;
    gl_Position = clip;
}
