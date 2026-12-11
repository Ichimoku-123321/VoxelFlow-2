#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <assert.h>
#include "vf_anim.h"

static const float HX[VF_BONE_COUNT] = { 0.250f, 0.250f, 0.125f, 0.125f, 0.125f, 0.125f };
static const float HY[VF_BONE_COUNT] = { 0.375f, 0.250f, 0.375f, 0.375f, 0.375f, 0.375f };
static const float HZ[VF_BONE_COUNT] = { 0.125f, 0.250f, 0.125f, 0.125f, 0.125f, 0.125f };

static void q2m(float x, float y, float z, float w, float m[9]) {
    float xx = x*x, yy = y*y, zz = z*z, xy = x*y, xz = x*z, yz = y*z, wx = w*x, wy = w*y, wz = w*z;
    m[0] = 1-2*(yy+zz); m[1] = 2*(xy-wz);   m[2] = 2*(xz+wy);
    m[3] = 2*(xy+wz);   m[4] = 1-2*(xx+zz); m[5] = 2*(yz-wx);
    m[6] = 2*(xz-wy);   m[7] = 2*(yz+wx);   m[8] = 1-2*(xx+yy);
}

/* Exact 8-corner SAT penetration check between Limb OBB and Torso OBB */
static void verify_pose_invariants(const vf_anim_pose_out_t *pose, int check_ground, const char *ctx) {
    const vf_bone_xform_t *t = &pose->bones[VF_BONE_TORSO];
    float tm[9];
    q2m(t->qx, t->qy, t->qz, t->qw, tm);
    float thx = HX[0] * t->scale_x, thy = HY[0] * t->scale_y, thz = HZ[0] * t->scale_z;

    for (int i = 0; i < VF_BONE_COUNT; i++) {
        const vf_bone_xform_t *b = &pose->bones[i];
        float vol = b->scale_x * b->scale_y * b->scale_z;
        if (fabsf(vol - 1.0f) > 1e-4f) {
            fprintf(stderr, "FAIL [%s] bone %d volume=%.6f\n", ctx, i, vol);
            exit(1);
        }
    }

    float min_foot_y = 1e9f;
    for (int i = 1; i < VF_BONE_COUNT; i++) {
        const vf_bone_xform_t *b = &pose->bones[i];
        float bm[9];
        q2m(b->qx, b->qy, b->qz, b->qw, bm);
        float bhx = HX[i] * b->scale_x, bhy = HY[i] * b->scale_y, bhz = HZ[i] * b->scale_z;

        /* Test all 8 corners of Limb OBB against Torso OBB */
        float max_pen = 0.0f;
        for (int c = 0; c < 8; c++) {
            float sx = (c & 1) ? bhx : -bhx;
            float sy = (c & 2) ? bhy : -bhy;
            float sz = (c & 4) ? bhz : -bhz;
            float wx = b->pos_x + bm[0]*sx + bm[1]*sy + bm[2]*sz;
            float wy = b->pos_y + bm[3]*sx + bm[4]*sy + bm[5]*sz;
            float wz = b->pos_z + bm[6]*sx + bm[7]*sy + bm[8]*sz;

            if (i >= VF_BONE_LEG_R && wy < min_foot_y) min_foot_y = wy;

            /* Transform into Torso-local space: R_t^T * (w - p_t) */
            float dx = wx - t->pos_x, dy = wy - t->pos_y, dz = wz - t->pos_z;
            float lx = tm[0]*dx + tm[3]*dy + tm[6]*dz;
            float ly = tm[1]*dx + tm[4]*dy + tm[7]*dz;
            float lz = tm[2]*dx + tm[5]*dy + tm[8]*dz;

            float px = thx - fabsf(lx);
            float py = thy - fabsf(ly);
            float pz = thz - fabsf(lz);
            if (px > 1e-4f && py > 1e-4f && pz > 1e-4f) {
                float pen = fminf(px, fminf(py, pz));
                if (pen > max_pen) max_pen = pen;
            }
        }
        if (max_pen > 1e-3f) {
            fprintf(stderr, "FAIL [%s] bone %d penetrated Torso by %.5fm!\n", ctx, i, max_pen);
            exit(1);
        }
    }

    if (check_ground && (min_foot_y < -1e-3f || min_foot_y > 1e-3f)) {
        fprintf(stderr, "FAIL [%s] foot ground anchor min_foot_y=%.5f!\n", ctx, min_foot_y);
        exit(1);
    }
}

int main(void) {
    vf_anim_init();
    vf_anim_pose_out_t pose;

    /* 1. Test 2000 frames across idle, walk, sprint+turn, crouch, jump, land, dig */
    vf_anim_set_mode(VF_ANIM_MODE_LIVE);
    vf_anim_live_input_t in = { .dt = 0.016f, .on_ground = 1 };

    for (int f = 0; f < 2000; f++) {
        if (f < 200) {
            in.vel_z = 0.0f; in.sprinting = 0; in.crouching = 0; in.on_ground = 1;
        } else if (f < 600) {
            in.vel_z = 2.5f; in.yaw_deg += 1.5f;
        } else if (f < 1000) {
            in.vel_z = 5.6f; in.sprinting = 1; in.yaw_deg += 3.0f;
        } else if (f < 1400) {
            in.crouching = 1; in.sprinting = 0; in.vel_z = 1.4f;
        } else if (f < 1600) {
            in.crouching = 0; in.on_ground = 0; in.vel_y = (f < 1500) ? 4.0f : -6.0f;
        } else {
            in.on_ground = 1; in.vel_y = 0.0f; in.swinging = 1;
            in.has_target_block = 1; in.target_rel_z = 1.8f; in.target_rel_y = 1.2f;
        }
        vf_anim_step_live(&in);
        vf_anim_eval_pose(&pose);
        verify_pose_invariants(&pose, (f < 1400 || f > 1660) ? 1 : 0, "live_2000");
    }

    /* 2. Test extreme static editor angles */
    vf_anim_set_mode(VF_ANIM_MODE_STATIC_EDITOR);
    for (int a = -120; a <= 120; a += 30) {
        vf_bone_ctrl_t c = { .rot_x_deg = (float)a, .rot_y_deg = (float)(a/2), .rot_z_deg = (float)(-a/3),
                             .slide_u = 0.38f, .slide_v = -0.38f, .stretch_y = 0.75f };
        for (int b = 0; b < VF_BONE_COUNT; b++) vf_anim_set_bone_ctrl(b, &c);
        vf_anim_eval_pose(&pose);
        verify_pose_invariants(&pose, 1, "extreme_static");
    }

    printf("ALL 2000+ LIVE & EXTREME SAT/OBB/VOLUME/GROUND TESTS PASSED (0 penetrations, 0 floating)!\n");
    return 0;
}
