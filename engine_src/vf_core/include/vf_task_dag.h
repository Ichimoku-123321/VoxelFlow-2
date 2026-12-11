#ifndef VF_TASK_DAG_H
#define VF_TASK_DAG_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * VoxelFlow Task DAG & Work-Stealing Scheduler (Extracted from MiniborOS & Spectrum)
 * - 256-bit AVX/word conflict masks (RAW/WAW/WAR hazard detection)
 * - Tarjan 3-color cycle check + Kahn topological wavefront sort
 * - Lock-free Chase-Lev work-stealing deques + CPU-pinned worker threads
 * - 64-byte aligned lock-free Frame Arena (zero-heap hot loop)
 * ============================================================================ */

#define VF_DAG_MAX_WORKERS  32u
#define VF_DAG_MAX_NODES    64u
#define VF_DAG_DEQUE_CAP    1024u /* Power of 2 */

typedef struct vf_mask256 {
    _Alignas(32) uint64_t words[4];
} vf_mask256_t;

static inline void vf_mask256_zero(vf_mask256_t *m) {
    m->words[0] = m->words[1] = m->words[2] = m->words[3] = 0ULL;
}

static inline void vf_mask256_set(vf_mask256_t *m, uint32_t bit) {
    if (bit < 256u) m->words[bit >> 6u] |= (1ULL << (bit & 63u));
}

static inline bool vf_mask256_overlaps(const vf_mask256_t *a, const vf_mask256_t *b) {
    return ((a->words[0] & b->words[0]) |
            (a->words[1] & b->words[1]) |
            (a->words[2] & b->words[2]) |
            (a->words[3] & b->words[3])) != 0ULL;
}

/* Linear 64-byte aligned bump arena (reset in 1 cycle at frame end) */
typedef struct vf_frame_arena {
    uint8_t *base;
    size_t   capacity;
    _Atomic size_t offset;
} vf_frame_arena_t;

int   vf_arena_init(vf_frame_arena_t *arena, size_t capacity_bytes);
void  vf_arena_destroy(vf_frame_arena_t *arena);
void *vf_arena_alloc(vf_frame_arena_t *arena, size_t size, size_t align);
void  vf_arena_reset(vf_frame_arena_t *arena);

typedef void (*vf_dag_kernel_fn)(uint32_t worker_id, uint32_t slice_start,
                                 uint32_t slice_count, void *user_data);

typedef struct vf_dag_task_desc {
    const char      *name;
    vf_dag_kernel_fn kernel;
    void            *user_data;
    vf_mask256_t     read_mask;
    vf_mask256_t     write_mask;
    uint32_t         item_count;  /* Total items to partition across workers */
    uint32_t         grain_size;  /* Items per parallel Chase-Lev job slice */
} vf_dag_task_desc_t;

typedef struct vf_dag_scheduler vf_dag_scheduler_t;

vf_dag_scheduler_t *vf_dag_create(uint32_t requested_workers);
void                vf_dag_destroy(vf_dag_scheduler_t *sched);

void vf_dag_reset_tasks(vf_dag_scheduler_t *sched);
int  vf_dag_add_task(vf_dag_scheduler_t *sched, const vf_dag_task_desc_t *desc);
int  vf_dag_compile(vf_dag_scheduler_t *sched);
void vf_dag_execute(vf_dag_scheduler_t *sched);

uint32_t vf_dag_worker_count(const vf_dag_scheduler_t *sched);
uint64_t vf_dag_total_stolen(const vf_dag_scheduler_t *sched);

#ifdef __cplusplus
}
#endif

#endif /* VF_TASK_DAG_H */
