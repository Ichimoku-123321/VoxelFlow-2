#include "vf_render.h"
#include <math.h>

static inline uint32_t vf_ctz32(uint32_t x) {
#if defined(_MSC_VER)
    unsigned long idx = 0;
    _BitScanForward(&idx, x);
    return (uint32_t)idx;
#else
    return (uint32_t)__builtin_ctz(x);
#endif
}

uint32_t vf_mesh_solid_section(const vf_section_input_t *sec,
                               vf_solid_face_t *out_faces,
                               uint32_t max_faces,
                               uint64_t *out_anim_mask_64)
{
    uint32_t count = 0;
    uint64_t anim_mask = 0ULL;

    /* Bitmask culling along Z axis (bit z in opaque_x[y][x] for 1..16) */
    for (uint32_t y = 1; y <= 16; ++y) {
        for (uint32_t x = 1; x <= 16; ++x) {
            uint32_t col = sec->opaque_x[y][x];
            if (col == 0) continue;

            /* Visible +Z faces: col & ~(col >> 1) masked to interior 1..16 (bits 1..16) */
            uint32_t vis_pz = (col & ~(col >> 1)) & 0x1FFFEu;
            while (vis_pz && count < max_faces) {
                uint32_t z = vf_ctz32(vis_pz);
                vis_pz &= vis_pz - 1u;
                uint16_t tex = sec->block_tex[y][x][z] - 1u;
                uint16_t lgt = sec->light_cells[((y - 1u) << 8) | ((z - 1u) << 4) | (x - 1u)];
                out_faces[count++] = vf_pack_solid_face(
                    x - 1u, y - 1u, z - 1u, 0u, tex,
                    0u, 0u, 0xFFu, lgt & 0xFFFu, (lgt >> 12) & 15u);
                anim_mask |= (1ULL << (tex & 63u));
            }

            /* Visible -Z faces: col & ~(col << 1) */
            uint32_t vis_nz = (col & ~(col << 1)) & 0x1FFFEu;
            while (vis_nz && count < max_faces) {
                uint32_t z = vf_ctz32(vis_nz);
                vis_nz &= vis_nz - 1u;
                uint16_t tex = sec->block_tex[y][x][z] - 1u;
                uint16_t lgt = sec->light_cells[((y - 1u) << 8) | ((z - 1u) << 4) | (x - 1u)];
                out_faces[count++] = vf_pack_solid_face(
                    x - 1u, y - 1u, z - 1u, 1u, tex,
                    0u, 0u, 0xFFu, lgt & 0xFFFu, (lgt >> 12) & 15u);
                anim_mask |= (1ULL << (tex & 63u));
            }

            /* X and Y neighbor face culling via bitmask */
            uint32_t vis_px = (col & ~sec->opaque_x[y][x + 1u]) & 0x1FFFEu;
            while (vis_px && count < max_faces) {
                uint32_t z = vf_ctz32(vis_px);
                vis_px &= vis_px - 1u;
                uint16_t tex = sec->block_tex[y][x][z] - 1u;
                uint16_t lgt = sec->light_cells[((y - 1u) << 8) | ((z - 1u) << 4) | (x - 1u)];
                out_faces[count++] = vf_pack_solid_face(
                    x - 1u, y - 1u, z - 1u, 2u, tex,
                    0u, 0u, 0xFFu, lgt & 0xFFFu, (lgt >> 12) & 15u);
            }

            uint32_t vis_nx = (col & ~sec->opaque_x[y][x - 1u]) & 0x1FFFEu;
            while (vis_nx && count < max_faces) {
                uint32_t z = vf_ctz32(vis_nx);
                vis_nx &= vis_nx - 1u;
                uint16_t tex = sec->block_tex[y][x][z] - 1u;
                uint16_t lgt = sec->light_cells[((y - 1u) << 8) | ((z - 1u) << 4) | (x - 1u)];
                out_faces[count++] = vf_pack_solid_face(
                    x - 1u, y - 1u, z - 1u, 3u, tex,
                    0u, 0u, 0xFFu, lgt & 0xFFFu, (lgt >> 12) & 15u);
            }

            uint32_t vis_py = (col & ~sec->opaque_x[y + 1u][x]) & 0x1FFFEu;
            while (vis_py && count < max_faces) {
                uint32_t z = vf_ctz32(vis_py);
                vis_py &= vis_py - 1u;
                uint16_t tex = sec->block_tex[y][x][z] - 1u;
                uint16_t lgt = sec->light_cells[((y - 1u) << 8) | ((z - 1u) << 4) | (x - 1u)];
                out_faces[count++] = vf_pack_solid_face(
                    x - 1u, y - 1u, z - 1u, 4u, tex,
                    0u, 0u, 0xFFu, lgt & 0xFFFu, (lgt >> 12) & 15u);
            }

            uint32_t vis_ny = (col & ~sec->opaque_x[y - 1u][x]) & 0x1FFFEu;
            while (vis_ny && count < max_faces) {
                uint32_t z = vf_ctz32(vis_ny);
                vis_ny &= vis_ny - 1u;
                uint16_t tex = sec->block_tex[y][x][z] - 1u;
                uint16_t lgt = sec->light_cells[((y - 1u) << 8) | ((z - 1u) << 4) | (x - 1u)];
                out_faces[count++] = vf_pack_solid_face(
                    x - 1u, y - 1u, z - 1u, 5u, tex,
                    0u, 0u, 0xFFu, lgt & 0xFFFu, (lgt >> 12) & 15u);
            }
        }
    }

    if (out_anim_mask_64) *out_anim_mask_64 = anim_mask;
    return count;
}

void vf_pack_generic_quad(const float *in_pos_xyz_4,
                          const float *in_uv_4,
                          uint16_t tex_layer,
                          uint16_t light_ao,
                          vf_generic_vertex_t *out_4_verts)
{
    for (int i = 0; i < 4; ++i) {
        out_4_verts[i].x         = (int16_t)(in_pos_xyz_4[i * 3 + 0] * 1024.0f);
        out_4_verts[i].y         = (int16_t)(in_pos_xyz_4[i * 3 + 1] * 1024.0f);
        out_4_verts[i].z         = (int16_t)(in_pos_xyz_4[i * 3 + 2] * 1024.0f);
        out_4_verts[i].u         = (uint16_t)(in_uv_4[i * 2 + 0] * 65535.0f);
        out_4_verts[i].v         = (uint16_t)(in_uv_4[i * 2 + 1] * 65535.0f);
        out_4_verts[i].tex_layer = tex_layer;
        out_4_verts[i].light_ao  = light_ao;
    }
}

int vf_frustum_test_section(const vf_frustum_planes_t *f, float min_x, float min_y, float min_z) {
    float max_x = min_x + 16.0f, max_y = min_y + 16.0f, max_z = min_z + 16.0f;
    for (int i = 0; i < 6; ++i) {
        float px = (f->p[i][0] >= 0.0f) ? max_x : min_x;
        float py = (f->p[i][1] >= 0.0f) ? max_y : min_y;
        float pz = (f->p[i][2] >= 0.0f) ? max_z : min_z;
        if (f->p[i][0] * px + f->p[i][1] * py + f->p[i][2] * pz + f->p[i][3] < 0.0f) {
            return 0;
        }
    }
    return 1;
}
