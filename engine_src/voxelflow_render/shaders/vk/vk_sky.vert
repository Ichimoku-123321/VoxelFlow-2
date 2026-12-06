#version 460

layout(push_constant) uniform SkyPush {
    vec4 dir_size;
    vec4 tint;
} sp;

layout(std140, set = 0, binding = 9) uniform WorldUniforms {
    mat4  u_ViewProj;
    vec4  u_CamPos;
    vec4  u_FogColorEnd;
    ivec4 u_OccOriginCount;
    vec4  u_AmbientFrame;
};

layout(location = 0) out vec2 v_UV;

const vec2 CORNERS[6] = vec2[6](
    vec2(-1.0, -1.0), vec2( 1.0, -1.0), vec2( 1.0,  1.0),
    vec2(-1.0, -1.0), vec2( 1.0,  1.0), vec2(-1.0,  1.0)
);
const vec2 UVS[6] = vec2[6](
    vec2(0.0, 1.0), vec2(1.0, 1.0), vec2(1.0, 0.0),
    vec2(0.0, 1.0), vec2(1.0, 0.0), vec2(0.0, 0.0)
);

void main() {
    vec3 fwd = normalize(sp.dir_size.xyz);
    vec3 ref = (abs(fwd.y) < 0.99) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 right = normalize(cross(ref, fwd));
    vec3 up    = cross(fwd, right);
    vec2 c = CORNERS[gl_VertexIndex];
    vec3 pos = fwd * 100.0 + (right * c.x + up * c.y) * sp.dir_size.w;
    v_UV = UVS[gl_VertexIndex];
    vec4 clip = u_ViewProj * vec4(pos, 1.0);
    clip.z = clip.z * 0.5 + clip.w * 0.5;
    gl_Position = clip;
}
