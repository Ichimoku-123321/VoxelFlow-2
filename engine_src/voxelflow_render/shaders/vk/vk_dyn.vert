#version 460

struct DynInstance {
    vec3 pos;
    float deform;
    vec3 size;
    float rot_y;
    vec2 bend;
    uint tex_layer;
    uint segs;
};

layout(std430, set = 0, binding = 3) readonly buffer DynInstances {
    DynInstance g_dyn[];
};
layout(std140, set = 0, binding = 9) uniform WorldUniforms {
    mat4  u_ViewProj;
    vec4  u_CamPos;
    vec4  u_FogColorEnd;
    ivec4 u_OccOriginCount;
    vec4  u_AmbientFrame;
};
/* SSOT per-layer texture metadata (bits 0..2 = light_profile) */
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
    DynInstance inst = g_dyn[gl_InstanceIndex];
    bool is_hinge = ((inst.segs & 0x80000000u) != 0u);
    uint bid = (inst.segs >> 24u) & 63u;
    uint segs = is_hinge ? 1u : max(inst.segs & 0xFFu, 1u);
    uint seg  = uint(gl_VertexIndex) / 36u;
    uint rem  = uint(gl_VertexIndex) % 36u;
    uint nrm  = rem / 6u;
    uint corner = rem % 6u;
    if (seg >= segs) { gl_Position = vec4(0.0, 0.0, 2.0, 1.0); return; }
    float t0 = float(seg) / float(segs);
    float t1 = float(seg + 1u) / float(segs);
    vec3 local = QUAD_OFFSETS[nrm][corner];
    vec3 world_pos;
    vec3 rn = FACE_NORMALS[nrm];
    if (is_hinge) {
        /* Articulated hinged bone: pivot at local (x=0, y=0, z=0), pitch=bend.x, child_y=bend.y, child_z=deform */
        vec3 bp = vec3((local.x - 0.5) * inst.size.x,
                       local.y * inst.size.y + inst.bend.y,
                       local.z * inst.size.z + inst.deform);
        float cp = cos(inst.bend.x), sp = sin(inst.bend.x);
        vec3 pp = vec3(bp.x, bp.y * cp - bp.z * sp, bp.y * sp + bp.z * cp);
        vec3 pn = vec3(rn.x, rn.y * cp - rn.z * sp, rn.y * sp + rn.z * cp);
        float cy = cos(inst.rot_y), sy_r = sin(inst.rot_y);
        vec3 rp = vec3(pp.x * cy - pp.z * sy_r, pp.y, pp.x * sy_r + pp.z * cy);
        world_pos = inst.pos + rp;
        v_Normal  = vec3(pn.x * cy - pn.z * sy_r, pn.y, pn.x * sy_r + pn.z * cy);
    } else {
        float t = mix(t0, t1, local.y);
        float sy = clamp(1.0 + inst.deform, 0.5, 1.5);
        float sxz = inversesqrt(sy);
        vec3 p = vec3((local.x - 0.5) * inst.size.x * sxz, t * inst.size.y * sy, (local.z - 0.5) * inst.size.z * sxz);
        float c = cos(inst.rot_y), s = sin(inst.rot_y);
        vec3 rp = vec3(p.x * c - p.z * s, p.y, p.x * s + p.z * c);
        rp.x += inst.bend.x * (t * t);
        rp.z += inst.bend.y * (t * t);
        world_pos = inst.pos + rp;
        v_Normal  = vec3(rn.x * c - rn.z * s, rn.y, rn.x * s + rn.z * c);
    }
    if (bid > 0u) {
        BodyXform bx = g_bodies[bid];
        world_pos = bx.pos_scale.xyz + qrot(bx.quat, world_pos * bx.pos_scale.w);
        v_Normal  = qrot(bx.quat, v_Normal);
    }
    v_WorldPos = world_pos;
    v_TexLayer = inst.tex_layer;
    if ((inst.segs & 0x10000u) != 0u) {
        float atten = mix(1.0, 0.35, float((inst.segs >> 8u) & 15u) / 15.0);
        v_AO = -atten;
    } else {
        v_AO = 1.0;
    }
    v_Mat = vec2(0.75, float(g_tex_meta[inst.tex_layer & 2047u] & 7u));
    vec2 uv = QUAD_UVS[corner];
    if (nrm < 4u) uv.y = mix(1.0 - t0, 1.0 - t1, local.y);
    v_UV = uv;
    vec4 clip = u_ViewProj * vec4(world_pos - u_CamPos.xyz, 1.0);
    clip.z = clip.z * 0.5 + clip.w * 0.5;
    gl_Position = clip;
}
