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

    if (pbr_tag == 2u) {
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
        bool is_lava = (v_TexLayer >= 1056u);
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
    v_WorldPos = world_pos;

    vec4 clip = u_ViewProj * vec4(world_pos - u_CamPos.xyz, 1.0);
    clip.z = clip.z * 0.5 + clip.w * 0.5;
    gl_Position = clip;
}
