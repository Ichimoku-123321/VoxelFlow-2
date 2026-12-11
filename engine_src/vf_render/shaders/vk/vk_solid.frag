#version 460

layout(set = 0, binding = 6) uniform sampler2DArray u_TexArray;
layout(std140, set = 0, binding = 9) uniform WorldUniforms {
    mat4  u_ViewProj;
    vec4  u_CamPos;
    vec4  u_FogColorEnd;
    ivec4 u_OccOriginCount;
    vec4  u_AmbientFrame;
};
/* SSOT per-layer texture metadata (bit 3 = selective_emissive) */
layout(std430, set = 0, binding = 13) readonly buffer TexMeta {
    uint g_tex_meta[];
};

layout(location = 0) in vec2 v_UV;
layout(location = 1) flat in uint v_TexLayer;
layout(location = 2) in float v_AO;
layout(location = 3) in vec3 v_WorldPos;
layout(location = 4) in vec3 v_Normal;
layout(location = 5) flat in vec2 v_Mat;

layout(location = 0) out vec4 o_Albedo;
layout(location = 1) out vec4 o_Normal;
layout(location = 2) out vec4 o_RelPos;

void main() {
    /* Direct REPEAT sampling (no fract) preserves continuous screen-space derivatives for mipmaps + anisotropy */
    vec4 albedo = texture(u_TexArray, vec3(v_UV, float(v_TexLayer)));
    if (albedo.a < 0.10) discard;
    vec3 N = normalize(v_Normal);
    float rough = clamp(v_Mat.x, 0.08, 0.98);
    float prof  = floor(v_Mat.y + 0.5);
    /* SSOT selective emissive (bit 3): flame/glass glows bright, wood/iron frame stays natural */
    uint meta = g_tex_meta[v_TexLayer & 2047u];
    if ((prof >= 2.5) && ((meta & 8u) != 0u)) {
        float luma = dot(albedo.rgb, vec3(0.299, 0.587, 0.114));
        if (luma < 0.36) prof = 2.0;
    }
    float packed_mat = prof * 2.0 + rough;
    if (v_AO < 0.0) {
        albedo.rgb *= -v_AO;
        o_Albedo = vec4(albedo.rgb, 1.0);
    } else {
        o_Albedo = vec4(albedo.rgb, v_AO);
    }
    o_Normal = vec4(N * 0.5 + 0.5, 1.0);
    o_RelPos = vec4(v_WorldPos - u_CamPos.xyz, packed_mat);
}
