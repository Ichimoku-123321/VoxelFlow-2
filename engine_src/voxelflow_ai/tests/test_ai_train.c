#include "vf_ai.h"
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <time.h>

int main(void) {
    assert(sizeof(vf_ai_brain_t) <= 20480);

    vf_ai_brain_t *brain = aligned_alloc(64, sizeof(*brain));
    if (vf_ai_load_weights(brain, "vf_ai_weights.bin") == 0) {
        printf("[INFO] Loaded existing vf_ai_weights.bin — continuing fine-tuning in 3D!\n");
    } else {
        vf_ai_init_random(brain, 2026);
    }

    vf_ai_train_config_t cfg = {
        .generations          = 100,
        .population_size      = 32,
        .threads              = 8,
        .ticks_per_bout       = 200,
        .sigma                = 0.04f,
        .learning_rate        = 0.015f,
        .weights_out_path     = "vf_ai_weights.bin",
        .telemetry_jsonl_path = "vf_ai_telemetry.jsonl"
    };

    struct timespec t0, t1;
    timespec_get(&t0, TIME_UTC);
    float best_fit = vf_ai_train_es(brain, &cfg);
    timespec_get(&t1, TIME_UTC);

    double ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("[PASS] VoxelFlow 3D Micro-AI (%.2f KB, 8 threads, %u gens): %.2f ms | best_avg50=%.2f\n",
           (double)sizeof(vf_ai_brain_t) / 1024.0, cfg.generations, ms, best_fit);

    free(brain);
    return 0;
}
