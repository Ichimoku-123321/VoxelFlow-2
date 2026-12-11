#version 460

layout(set = 0, binding = 6) uniform sampler2DArray u_TexArray;
layout(std140, set = 0, binding = 9) uniform WorldUniforms {
    mat4  u_ViewProj;
    vec4  u_CamPos;
    vec4  u_FogColorEnd;
    ivec4 u_OccOriginCount;
    vec4  u_AmbientFrame;
};

layout(location = 0) in vec2 v_UV;
layout(location = 1) flat in uint v_TexLayer;
layout(location = 2) in float v_AO;
layout(location = 3) in vec3 v_WorldPos;
layout(location = 4) in vec3 v_Normal;
layout(location = 5) in vec3 v_Tint;
layout(location = 6) in float v_Dist;
layout(location = 7) in vec2 v_BladeEdge;

layout(location = 0) out vec4 o_Albedo;
layout(location = 1) out vec4 o_Normal;
layout(location = 2) out vec4 o_RelPos;

void main() {
    vec4 albedo = texture(u_TexArray, vec3(v_UV, float(v_TexLayer)));
    float alpha = albedo.a;

    /* Soft edge taper on Sub-UV grass slices prevents boxy mid-blade scissor cuts */
    if (v_BladeEdge.y > 0.5) {
        float edge_fade = smoothstep(0.0, 0.14, v_BladeEdge.x) * smoothstep(1.0, 0.86, v_BladeEdge.x);
        alpha *= edge_fade;
    }

    /* Distance-compensated alpha threshold stops mipmaps from thinning out distant fields */
    float cutoff = mix(0.45, 0.22, clamp(v_Dist / 42.0, 0.0, 1.0));
    if (alpha < cutoff) discard;

    vec3 N = normalize(v_Normal);
    float prof = (v_TexLayer == 1215u) ? 3.0 : 2.0; /* firefly_bush glows softly, grass/flowers get soft wrap */
    float packed_mat = prof * 2.0 + 0.84;
    o_Albedo = vec4(albedo.rgb * v_Tint, v_AO);
    o_Normal = vec4(N * 0.5 + 0.5, 1.0);
    o_RelPos = vec4(v_WorldPos - u_CamPos.xyz, packed_mat);
}
