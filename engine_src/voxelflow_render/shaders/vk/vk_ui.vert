#version 460

struct UiQuad {
    vec4 rect;
    uint col_rgba;
    uint border_rgba;
    float radius;
    float border_px;
    uint clip_id;
    uint flags;
    uint _pad0;
    uint _pad1;
};

layout(push_constant) uniform Push {
    vec2 u_FbSize;
    uint u_HasSceneTex;
} pc;

layout(std430, set = 0, binding = 0) readonly buffer UiQuads {
    UiQuad g_quads[];
};

layout(location = 0) out vec2 v_LocalPx;
layout(location = 1) out vec2 v_SizePx;
layout(location = 2) out vec4 v_Col;
layout(location = 3) out vec4 v_BorderCol;
layout(location = 4) out float v_Radius;
layout(location = 5) out float v_BorderPx;
layout(location = 6) flat out uint v_ClipId;
layout(location = 7) flat out uint v_Flags;

const vec2 CORNERS[6] = vec2[6](
    vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(1.0, 1.0),
    vec2(0.0, 0.0), vec2(1.0, 1.0), vec2(0.0, 1.0)
);

vec4 unpack_rgba(uint c) {
    return vec4(
        float(c & 255u),
        float((c >> 8u) & 255u),
        float((c >> 16u) & 255u),
        float((c >> 24u) & 255u)
    ) / 255.0;
}

void main() {
    uint qid = uint(gl_VertexIndex) / 6u;
    uint cid = uint(gl_VertexIndex) % 6u;
    UiQuad q = g_quads[qid];
    vec2 c = CORNERS[cid];
    vec2 px = q.rect.xy + c * q.rect.zw;
    vec2 ndc = (px / max(pc.u_FbSize, vec2(1.0))) * 2.0 - 1.0;
    gl_Position = vec4(ndc.x, ndc.y, 0.0, 1.0);
    v_LocalPx   = c * q.rect.zw;
    v_SizePx    = q.rect.zw;
    v_Col       = unpack_rgba(q.col_rgba);
    v_BorderCol = unpack_rgba(q.border_rgba);
    v_Radius    = q.radius;
    v_BorderPx  = q.border_px;
    v_ClipId    = q.clip_id;
    v_Flags     = q.flags;
}
