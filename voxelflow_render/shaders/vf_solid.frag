#version 460 core

uniform sampler2DArray u_TexArray;
uniform vec3 u_CamPos;
uniform vec3 u_FlashPos;
uniform vec3 u_FlashDir;
uniform vec3 u_FogColor;
uniform float u_FogEnd;

in vec2 v_UV;
flat in uint v_TexLayer;
in vec3 v_RGBLight;
in float v_SkyLight;
in float v_AO;
in vec3 v_WorldPos;
in float v_NormalShade;

out vec4 FragColor;

void main() {
    vec4 albedo = texture(u_TexArray, vec3(v_UV, float(v_TexLayer)));
    if (albedo.a < 0.5) discard;

    /* Base colored flood-fill light + sky ambient */
    vec3 light = max(v_RGBLight, vec3(v_SkyLight * 0.85)) + vec3(0.04);

    /* Dynamic flashlight cone (no expensive per-torch raytracing!) */
    vec3 to_frag = v_WorldPos - u_FlashPos;
    float dist   = length(to_frag);
    if (dist < 24.0 && dist > 0.01) {
        vec3 dir = to_frag / dist;
        float spot = smoothstep(0.78, 0.96, dot(dir, normalize(u_FlashDir)));
        float atten = 1.0 / (1.0 + 0.08 * dist + 0.03 * dist * dist);
        light += vec3(1.0, 0.92, 0.78) * (spot * atten * 1.4);
    }

    vec3 color = albedo.rgb * light * (v_NormalShade * v_AO);

    /* Atmospheric fog (helps hide 10-12 chunk render distance cleanly) */
    float cam_dist = length(v_WorldPos - u_CamPos);
    float fog_f = clamp((cam_dist - u_FogEnd * 0.45) / max(u_FogEnd * 0.55, 1.0), 0.0, 1.0);
    color = mix(color, u_FogColor, fog_f);

    FragColor = vec4(color, 1.0);
}
