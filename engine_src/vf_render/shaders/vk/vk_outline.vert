#version 460

layout(push_constant) uniform OutPush {
    vec4 box_min;
    vec4 box_size;
} op;

layout(std140, set = 0, binding = 9) uniform WorldUniforms {
    mat4  u_ViewProj;
    vec4  u_CamPos;
    vec4  u_FogColorEnd;
    ivec4 u_OccOriginCount;
    vec4  u_AmbientFrame;
};

const vec3 EDGES[24] = vec3[24](
    vec3(0,0,0), vec3(1,0,0), vec3(1,0,0), vec3(1,0,1), vec3(1,0,1), vec3(0,0,1), vec3(0,0,1), vec3(0,0,0),
    vec3(0,1,0), vec3(1,1,0), vec3(1,1,0), vec3(1,1,1), vec3(1,1,1), vec3(0,1,1), vec3(0,1,1), vec3(0,1,0),
    vec3(0,0,0), vec3(0,1,0), vec3(1,0,0), vec3(1,1,0), vec3(1,0,1), vec3(1,1,1), vec3(0,0,1), vec3(0,1,1)
);

void main() {
    vec3 sz = op.box_size.xyz;
    vec3 p = op.box_min.xyz + sz * 0.5 + (EDGES[gl_VertexIndex] - 0.5) * (sz + vec3(0.004));
    vec4 clip = u_ViewProj * vec4(p - u_CamPos.xyz, 1.0);
    clip.z = clip.z * 0.5 + clip.w * 0.5;
    gl_Position = clip;
}
