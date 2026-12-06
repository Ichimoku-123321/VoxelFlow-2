#ifndef VF_RENDER_H
#define VF_RENDER_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow Render Core — Strategy A (Pure C11 DOD, OpenGL 4.6 AZDO Ready)
 * - 8-byte solid cube faces (SSBO Programmable Vertex Pulling)
 * - 12-byte packed Generic Pass vertices (from 32-byte BakedQuad)
 * - 8 KB/section RGB+Sky 3D Flood-Fill light (uint16_t per voxel)
 * - Fast on-the-fly BC1 (DXT1) 8:1 texture compression for GL_TEXTURE_2D_ARRAY
 * ============================================================================ */

#define VF_CHUNK_SIZE       16u
#define VF_CHUNK_VOXELS     4096u   /* 16 * 16 * 16 */
#define VF_LIGHT_QUEUE_CAP  8192u

/* 8-byte packed solid cube face (replaces 4 x 20B = 80B Sodium vertices -> 10x smaller) */
typedef uint64_t vf_solid_face_t;

/* Pack/unpack helpers for 8-byte face:
 * Low 32:  x:5 | y:5 | z:5 | normal:3 (0..5) | tex_layer:14 (up to 16384 textures)
 * High 32: w:4 | h:4 | ao:8 | rgb_light:12 (R4G4B4) | sky_light:4 */
static inline vf_solid_face_t vf_pack_solid_face(
    uint32_t x, uint32_t y, uint32_t z, uint32_t norm, uint32_t tex_layer,
    uint32_t w, uint32_t h, uint32_t ao, uint32_t rgb12, uint32_t sky4)
{
    uint32_t lo = (x & 31u)
                | ((y & 31u) << 5)
                | ((z & 31u) << 10)
                | ((norm & 7u) << 15)
                | ((tex_layer & 0x3FFFu) << 18);
    uint32_t hi = (w & 15u)
                | ((h & 15u) << 4)
                | ((ao & 0xFFu) << 8)
                | ((rgb12 & 0xFFFu) << 16)
                | ((sky4 & 15u) << 28);
    return ((uint64_t)hi << 32) | (uint64_t)lo;
}

/* 12-byte packed vertex for non-cubic Generic Pass (Create pipes, stairs, etc.) */
#pragma pack(push, 1)
typedef struct vf_generic_vertex {
    int16_t  x, y, z;       /* Fixed-point 1/1024 block within section */
    uint16_t u, v;          /* Normalized uint16 UV (0..65535) */
    uint16_t tex_layer;     /* GL_TEXTURE_2D_ARRAY layer index */
    uint16_t light_ao;      /* R4G4B4 + Sky4 */
} vf_generic_vertex_t;      /* 14 bytes (or 12 bytes without separate layer) -> >2x smaller than 32B */
#pragma pack(pop)

/* Padded 18x18x18 section input for branchless bitmask meshing (16^3 + 1-block neighbor border) */
typedef struct vf_section_input {
    _Alignas(64) uint16_t block_tex[18][18][18];   /* 0 = air/transparent, >0 = tex_layer + 1 */
    _Alignas(64) uint32_t opaque_x[18][18];        /* Bit z = 1 if opaque at [y][x][z] */
    _Alignas(64) uint16_t light_cells[VF_CHUNK_VOXELS]; /* R4|G4|B4|Sky4 */
} vf_section_input_t;

/* 8 KB colored light grid per 16x16x16 section */
typedef struct vf_light_section {
    _Alignas(64) uint16_t cells[VF_CHUNK_VOXELS];  /* [y*256 + z*16 + x]: R:4|G:4|B:4|Sky:4 */
    _Alignas(64) uint16_t opaque_rows[16][16];     /* 16-bit row mask along X */
} vf_light_section_t;

typedef struct vf_frustum_planes {
    float p[6][4]; /* ax + by + cz + d >= 0 */
} vf_frustum_planes_t;

/* Branchless bitmask solid face mesher -> writes packed 8-byte faces, returns face count */
uint32_t vf_mesh_solid_section(const vf_section_input_t *sec,
                               vf_solid_face_t *out_faces,
                               uint32_t max_faces,
                               uint64_t *out_anim_mask_64);

/* Compress 32-byte vanilla BakedQuad vertices (pos xyz + uv + color) into compact Generic Pass */
void vf_pack_generic_quad(const float *in_pos_xyz_4,
                          const float *in_uv_4,
                          uint16_t tex_layer,
                          uint16_t light_ao,
                          vf_generic_vertex_t *out_4_verts);

/* Fast AABB vs 6-plane frustum test for 16x16x16 section (returns 1 if visible) */
int vf_frustum_test_section(const vf_frustum_planes_t *f, float min_x, float min_y, float min_z);

/* Colored 3D Flood-Fill light solver (no heap allocations) */
void vf_light_clear(vf_light_section_t *ls);
void vf_light_add_emitter(vf_light_section_t *ls, uint32_t x, uint32_t y, uint32_t z,
                          uint8_t r4, uint8_t g4, uint8_t b4, uint8_t sky4);
void vf_light_solve_floodfill(vf_light_section_t *ls);

/* Fast C11 BC1 (DXT1) 8:1 RGBA8 -> BC1 texture compressor (width & height multiples of 4) */
size_t vf_compress_rgba_to_bc1(const uint8_t *rgba, uint32_t width, uint32_t height, uint8_t *out_bc1);

#ifdef __cplusplus
}
#endif

#endif /* VF_RENDER_H */
