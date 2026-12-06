#include "vf_sdf_svo.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

int main(void) {
    vf_svo_quad_t *quads = calloc(32768, sizeof(*quads));
    uint32_t icon[64u * 64u];

    vf_sdf_sword_params_t p1 = {
        .ores = { 90, 60, 20, 30, 0, 30, 26 },
        .length_scale = 1.0f, .width_scale = 1.0f, .guard_scale = 1.0f,
        .curve = 0.0f, .fuller_depth = 0.8f, .seed = 101u
    };

    struct timespec t0, t1;
    timespec_get(&t0, TIME_UTC);
    uint32_t qcnt = vf_sdf_bake_sword_surface(&p1, quads, 32768, icon);
    timespec_get(&t1, TIME_UTC);

    double ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    assert(qcnt > 500 && qcnt < 32768);
    printf("[PASS] Surface-Only SDF->VBO (0 bytes tree in RAM): %.2f ms | quads=%u (%.1f KB)\n",
           ms, qcnt, (double)(qcnt * sizeof(vf_svo_quad_t)) / 1024.0);

    free(quads);
    return 0;
}
