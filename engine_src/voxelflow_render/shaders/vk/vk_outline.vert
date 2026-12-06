#version 460

layout(push_constant) uniform OutPush {
    vec4 blk_pos;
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
    vec3 p = (EDGES[gl_VertexIndex] - 0.5) * 1.004 + 0.5 + op.blk_pos.xyz;
    vec4 clip = u_ViewProj * vec4(p - u_CamPos.xyz, 1.0);
    clip.z = clip.z * 0.5 + clip.w * 0.5;
    gl_Position = clip;
}
