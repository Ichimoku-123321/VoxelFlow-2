#version 460 core

layout(std430, binding = 0) readonly buffer SolidFaces {
    uvec2 g_faces[];
};

layout(std430, binding = 1) readonly buffer SectionOrigins {
    ivec4 g_origins[];
};

uniform mat4 u_ViewProj;
uniform vec3 u_CamPos;

out vec2 v_UV;
flat out uint v_TexLayer;
out vec3 v_RGBLight;
out float v_SkyLight;
out float v_AO;
out vec3 v_WorldPos;
out float v_NormalShade;

/* 6 faces * 6 vertices (2 triangles) */
const vec3 FACE_NORMALS[6] = vec3[6](
    vec3( 0.0,  0.0,  1.0), /* +Z */
    vec3( 0.0,  0.0, -1.0), /* -Z */
    vec3( 1.0,  0.0,  0.0), /* +X */
    vec3(-1.0,  0.0,  0.0), /* -X */
    vec3( 0.0,  1.0,  0.0), /* +Y */
    vec3( 0.0, -1.0,  0.0)  /* -Y */
);

const vec3 QUAD_OFFSETS[6][6] = vec3[6][6](
    /* +Z */ vec3[6](vec3(0,0,1), vec3(1,0,1), vec3(1,1,1), vec3(0,0,1), vec3(1,1,1), vec3(0,1,1)),
    /* -Z */ vec3[6](vec3(1,0,0), vec3(0,0,0), vec3(0,1,0), vec3(1,0,0), vec3(0,1,0), vec3(1,1,0)),
    /* +X */ vec3[6](vec3(1,0,1), vec3(1,0,0), vec3(1,1,0), vec3(1,0,1), vec3(1,1,0), vec3(1,1,1)),
    /* -X */ vec3[6](vec3(0,0,0), vec3(0,0,1), vec3(0,1,1), vec3(0,0,0), vec3(0,1,1), vec3(0,1,0)),
    /* +Y */ vec3[6](vec3(0,1,1), vec3(1,1,1), vec3(1,1,0), vec3(0,1,1), vec3(1,1,0), vec3(0,1,0)),
    /* -Y */ vec3[6](vec3(0,0,0), vec3(1,0,0), vec3(1,0,1), vec3(0,0,0), vec3(1,0,1), vec3(0,0,1))
);

const vec2 QUAD_UVS[6] = vec2[6](
    vec2(0.0, 1.0), vec2(1.0, 1.0), vec2(1.0, 0.0),
    vec2(0.0, 1.0), vec2(1.0, 0.0), vec2(0.0, 0.0)
);

const float NORMAL_SHADE[6] = float[6](0.80, 0.80, 0.65, 0.65, 1.00, 0.50);

void main() {
    uint face_idx = uint(gl_VertexID) / 6u;
    uint corner   = uint(gl_VertexID) % 6u;
    uvec2 packed  = g_faces[face_idx];

    uint lo = packed.x;
    uint hi = packed.y;

    float bx = float(lo & 31u);
    float by = float((lo >> 5) & 31u);
    float bz = float((lo >> 10) & 31u);
    uint  nrm = (lo >> 15) & 7u;
    v_TexLayer = (lo >> 18) & 0x3FFFu;

    ivec3 sec_origin = g_origins[gl_BaseInstance].xyz;
    vec3 local_pos = vec3(bx, by, bz) + QUAD_OFFSETS[nrm][corner];
    vec3 world_pos = vec3(sec_origin) + local_pos;

    v_WorldPos    = world_pos;
    v_UV          = QUAD_UVS[corner];
    v_NormalShade = NORMAL_SHADE[nrm];

    /* Unpack R4G4B4 + Sky4 */
    v_RGBLight = vec3(
        float((hi >> 16) & 15u),
        float((hi >> 20) & 15u),
        float((hi >> 24) & 15u)
    ) / 15.0;
    v_SkyLight = float((hi >> 28) & 15u) / 15.0;

    uint ao_bits = (hi >> 8) & 0xFFu;
    v_AO = 0.65 + 0.35 * (float((ao_bits >> ((corner & 3u) * 2u)) & 3u) / 3.0);

    gl_Position = u_ViewProj * vec4(world_pos - u_CamPos, 1.0);
}
