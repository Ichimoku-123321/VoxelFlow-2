#version 460

layout(push_constant) uniform SkyPush {
    vec4 dir_size;
    vec4 tint;
} sp;

layout(set = 0, binding = 7) uniform sampler2D u_SkyTex;

layout(location = 0) in vec2 v_UV;
layout(location = 0) out vec4 FragColor;

void main() {
    vec4 tex = texture(u_SkyTex, v_UV);
    float lum = max(tex.r, max(tex.g, tex.b));
    float a = tex.a * smoothstep(0.02, 0.12, lum) * sp.tint.a;
    if (a < 0.01) discard;
    FragColor = vec4(tex.rgb * sp.tint.rgb, a);
}
