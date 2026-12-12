#include "vf_physics_internal.h"

#if (defined(__x86_64__) || defined(_M_X64) || defined(__i386__)) && (defined(__GNUC__) || defined(__clang__))
#include <immintrin.h>
#define VF_AERO_HAS_X86_AVX1 1
#else
#define VF_AERO_HAS_X86_AVX1 0
#endif

/* ============================================================================
 * VoxelFlow 8D-2 — Aerodynamic Actuators (propeller & lift_balloon)
 *  - Pure C11 DOD, aligned 512-slot SoA pool, zero heap allocs
 *  - Rebuilt ONLY on g_rs.topo_gen change (0 scans in steady ticks)
 *  - Multi-gen SIMD (Scalar + 1st-gen AVX1 with CPUID guard) for 8-wide propellers
 * ============================================================================ */

#define VF_AERO_MAX          512u
#define VF_BALLOON_HOVER_CAP 3500.0f

typedef struct vf_aero_pool {
    uint32_t last_topo_gen;
    uint16_t count;
    uint16_t balloon_cnt_per_body[VF_BODY_MAX];
    uint16_t body_id[VF_AERO_MAX];
    uint16_t rs_nid[VF_AERO_MAX];
    uint8_t  kind[VF_AERO_MAX];
    uint8_t  facing[VF_AERO_MAX];
    _Alignas(64) float lx[VF_AERO_MAX];
    _Alignas(64) float ly[VF_AERO_MAX];
    _Alignas(64) float lz[VF_AERO_MAX];
    _Alignas(64) float dx[VF_AERO_MAX];
    _Alignas(64) float dy[VF_AERO_MAX];
    _Alignas(64) float dz[VF_AERO_MAX];
    _Alignas(64) float spin_phase[VF_AERO_MAX];
} vf_aero_pool_t;

static vf_aero_pool_t g_aero;

void vf_subspace_aero_init(void) {
    memset(&g_aero, 0, sizeof(g_aero));
    g_aero.last_topo_gen = 0xFFFFFFFFu;
}

static void vf_aero_rebuild_from_rs(void) {
    g_aero.count = 0u;
    memset(g_aero.balloon_cnt_per_body, 0, sizeof(g_aero.balloon_cnt_per_body));

    for (uint16_t ui = 0u; ui < g_rs.used_node_count; ++ui) {
        uint16_t nid = g_rs.used_nodes[ui];
        if (nid >= VF_RS_MAX_NODES || !g_rs.used[nid]) continue;
        uint8_t k = g_rs.kind[nid];
        if (k != VF_RS_KIND_PROPELLER && k != VF_RS_KIND_BALLOON) continue;
        uint16_t bid = g_rs.body_id[nid];
        if (bid == 0u || bid >= VF_BODY_MAX) continue;
        if (g_aero.count >= VF_AERO_MAX) break;

        uint16_t slot = g_aero.count++;
        g_aero.body_id[slot]    = bid;
        g_aero.rs_nid[slot]     = nid;
        g_aero.kind[slot]       = k;
        g_aero.facing[slot]     = (uint8_t)(g_rs.facing[nid] % 6u);
        g_aero.lx[slot]         = (float)g_rs.wx[nid] + 0.5f;
        g_aero.ly[slot]         = (float)g_rs.wy[nid] + 0.5f;
        g_aero.lz[slot]         = (float)g_rs.wz[nid] + 0.5f;
        float dv[3];
        vf_rs_facing_vec3(g_aero.facing[slot], dv);
        g_aero.dx[slot]         = dv[0];
        g_aero.dy[slot]         = dv[1];
        g_aero.dz[slot]         = dv[2];
        g_aero.spin_phase[slot] = 0.0f;

        if (k == VF_RS_KIND_BALLOON) g_aero.balloon_cnt_per_body[bid]++;
    }
    g_aero.last_topo_gen = g_rs.topo_gen;
}

void vf_subspace_aero_eval_propellers_scalar(uint32_t n,
    const float *rx, const float *ry, const float *rz,
    const float *dx, const float *dy, const float *dz, const float *thrust,
    float *fx, float *fy, float *fz, float *tx, float *ty, float *tz)
{
    for (uint32_t i = 0u; i < n; ++i) {
        float f  = thrust[i];
        float vx = dx[i] * f;
        float vy = dy[i] * f;
        float vz = dz[i] * f;
        fx[i] = vx;
        fy[i] = vy;
        fz[i] = vz;
        tx[i] = ry[i] * vz - rz[i] * vy;
        ty[i] = rz[i] * vx - rx[i] * vz;
        tz[i] = rx[i] * vy - ry[i] * vx;
    }
}

#if VF_AERO_HAS_X86_AVX1
__attribute__((target("avx")))
static void vf_subspace_aero_eval_propellers_avx1(uint32_t n,
    const float *rx, const float *ry, const float *rz,
    const float *dx, const float *dy, const float *dz, const float *thrust,
    float *fx, float *fy, float *fz, float *tx, float *ty, float *tz)
{
    uint32_t i = 0u;
    for (; i + 8u <= n; i += 8u) {
        __m256 vf  = _mm256_loadu_ps(thrust + i);
        __m256 vfx = _mm256_mul_ps(_mm256_loadu_ps(dx + i), vf);
        __m256 vfy = _mm256_mul_ps(_mm256_loadu_ps(dy + i), vf);
        __m256 vfz = _mm256_mul_ps(_mm256_loadu_ps(dz + i), vf);
        _mm256_storeu_ps(fx + i, vfx);
        _mm256_storeu_ps(fy + i, vfy);
        _mm256_storeu_ps(fz + i, vfz);

        __m256 vrx = _mm256_loadu_ps(rx + i);
        __m256 vry = _mm256_loadu_ps(ry + i);
        __m256 vrz = _mm256_loadu_ps(rz + i);
        _mm256_storeu_ps(tx + i, _mm256_sub_ps(_mm256_mul_ps(vry, vfz), _mm256_mul_ps(vrz, vfy)));
        _mm256_storeu_ps(ty + i, _mm256_sub_ps(_mm256_mul_ps(vrz, vfx), _mm256_mul_ps(vrx, vfz)));
        _mm256_storeu_ps(tz + i, _mm256_sub_ps(_mm256_mul_ps(vrx, vfy), _mm256_mul_ps(vry, vfx)));
    }
    if (i < n) {
        vf_subspace_aero_eval_propellers_scalar(n - i,
            rx + i, ry + i, rz + i, dx + i, dy + i, dz + i, thrust + i,
            fx + i, fy + i, fz + i, tx + i, ty + i, tz + i);
    }
}
#endif

void vf_subspace_aero_eval_propellers(uint32_t n,
    const float *rx, const float *ry, const float *rz,
    const float *dx, const float *dy, const float *dz, const float *thrust,
    float *fx, float *fy, float *fz, float *tx, float *ty, float *tz)
{
#if VF_AERO_HAS_X86_AVX1
    if (__builtin_cpu_supports("avx")) {
        vf_subspace_aero_eval_propellers_avx1(n, rx, ry, rz, dx, dy, dz, thrust, fx, fy, fz, tx, ty, tz);
        return;
    }
#endif
    vf_subspace_aero_eval_propellers_scalar(n, rx, ry, rz, dx, dy, dz, thrust, fx, fy, fz, tx, ty, tz);
}

static float wrap_phase_tau(float a) {
    while (a < 0.0f) a += VF_TAU_F;
    while (a >= VF_TAU_F) a -= VF_TAU_F;
    return a;
}

void vf_subspace_step_aero(float dt) {
    if (g_rs.dirty_graph) vf_rs_compile_dirty(&g_rs);
    if (g_aero.last_topo_gen != g_rs.topo_gen) vf_aero_rebuild_from_rs();
    if (g_aero.count == 0u) return;

    static _Alignas(64) float s_rx[VF_AERO_MAX], s_ry[VF_AERO_MAX], s_rz[VF_AERO_MAX];
    static _Alignas(64) float s_dx[VF_AERO_MAX], s_dy[VF_AERO_MAX], s_dz[VF_AERO_MAX];
    static _Alignas(64) float s_th[VF_AERO_MAX];
    static _Alignas(64) float s_fx[VF_AERO_MAX], s_fy[VF_AERO_MAX], s_fz[VF_AERO_MAX];
    static _Alignas(64) float s_tx[VF_AERO_MAX], s_ty[VF_AERO_MAX], s_tz[VF_AERO_MAX];
    static uint16_t s_pbid[VF_AERO_MAX];
    uint32_t np = 0u;

    for (uint16_t k = 0u; k < g_aero.count; ++k) {
        uint16_t bid = g_aero.body_id[k];
        if (bid == 0u || bid >= VF_BODY_MAX || !g_bodies.used[bid]) continue;
        uint8_t fl = g_bodies.flags[bid];
        if (!(fl & VF_BODY_F_ACTIVE)) continue;
        if (fl & (VF_BODY_F_CHILD | VF_BODY_F_DRYDOCK | VF_BODY_F_LOCKED | VF_BODY_F_COUPLED)) continue;

        uint16_t nid = g_aero.rs_nid[k];
        if (nid >= VF_RS_MAX_NODES || !g_rs.used[nid]) continue;
        int8_t s = (int8_t)g_rs.visual_power[nid];

        if (g_aero.kind[k] == VF_RS_KIND_PROPELLER) {
            if (s == 0) continue;
            g_aero.spin_phase[k] = wrap_phase_tau(g_aero.spin_phase[k] + (float)s * (0.25f * dt));
            s_rx[np]   = g_aero.lx[k] - g_bodies.com[bid][0];
            s_ry[np]   = g_aero.ly[k] - g_bodies.com[bid][1];
            s_rz[np]   = g_aero.lz[k] - g_bodies.com[bid][2];
            s_dx[np]   = g_aero.dx[k];
            s_dy[np]   = g_aero.dy[k];
            s_dz[np]   = g_aero.dz[k];
            s_th[np]   = (float)s * (4000.0f / 127.0f);
            s_pbid[np] = bid;
            np++;
        } else { /* VF_RS_KIND_BALLOON */
            uint16_t bcnt = g_aero.balloon_cnt_per_body[bid];
            if (bcnt == 0u) continue;
            float hover = (g_bodies.mass[bid] * 9.81f) / (float)bcnt;
            if (hover > VF_BALLOON_HOVER_CAP) hover = VF_BALLOON_HOVER_CAP;

            float fy;
            if (s == 0) {
                float damp = g_bodies.vel[bid][1] * 450.0f;
                float lim  = hover * 0.5f;
                if (damp < -lim) damp = -lim;
                if (damp >  lim) damp =  lim;
                fy = hover - damp;
            } else {
                fy = hover + (float)s * (2500.0f / 127.0f);
                if (fy < 0.0f) fy = 0.0f;
            }

            float r_loc[3] = {
                g_aero.lx[k] - g_bodies.com[bid][0],
                g_aero.ly[k] - g_bodies.com[bid][1],
                g_aero.lz[k] - g_bodies.com[bid][2]
            };
            float r_w[3];
            vf_quat_rot_vec3(r_w, g_bodies.quat[bid], r_loc);
            /* tau_w = r_w x (0, fy, 0) = (-r_w.z * fy, 0, +r_w.x * fy) */
            g_bodies.force_acc[bid][1]  += fy;
            g_bodies.torque_acc[bid][0] += -r_w[2] * fy;
            g_bodies.torque_acc[bid][2] +=  r_w[0] * fy;
        }
    }

    if (np > 0u) {
        vf_subspace_aero_eval_propellers(np, s_rx, s_ry, s_rz, s_dx, s_dy, s_dz, s_th,
                                         s_fx, s_fy, s_fz, s_tx, s_ty, s_tz);
        for (uint32_t i = 0u; i < np; ++i) {
            uint16_t bid = s_pbid[i];
            float f_loc[3] = { s_fx[i], s_fy[i], s_fz[i] };
            float t_loc[3] = { s_tx[i], s_ty[i], s_tz[i] };
            float f_w[3], t_w[3];
            vf_quat_rot_vec3(f_w, g_bodies.quat[bid], f_loc);
            vf_quat_rot_vec3(t_w, g_bodies.quat[bid], t_loc);
            for (int c = 0; c < 3; ++c) {
                g_bodies.force_acc[bid][c]  += f_w[c];
                g_bodies.torque_acc[bid][c] += t_w[c];
            }
        }
    }
}
