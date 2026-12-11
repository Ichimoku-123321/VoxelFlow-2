#if !defined(_WIN32)
#  ifndef _GNU_SOURCE
#    define _GNU_SOURCE
#  endif
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#endif

#include "vf_task_dag.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32) || defined(_WIN64)
#  define VF_DAG_WIN32 1
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  define VF_DAG_POSIX 1
#  include <pthread.h>
#  include <sched.h>
#  include <unistd.h>
#  if defined(__x86_64__) || defined(_M_X64)
#    include <immintrin.h>
#  endif
#endif

#define VF_ALIGN_UP(v, a) (((size_t)(v) + ((size_t)(a) - 1u)) & ~((size_t)(a) - 1u))

int vf_arena_init(vf_frame_arena_t *arena, size_t capacity_bytes) {
    if (!arena || capacity_bytes == 0u) return -1;
    size_t cap = VF_ALIGN_UP(capacity_bytes, 64u);
#if defined(VF_DAG_WIN32)
    arena->base = (uint8_t *)_aligned_malloc(cap, 64u);
#else
    void *ptr = NULL;
    if (posix_memalign(&ptr, 64u, cap) != 0) ptr = NULL;
    arena->base = (uint8_t *)ptr;
#endif
    if (!arena->base) return -1;
    arena->capacity = cap;
    atomic_init(&arena->offset, 0u);
    return 0;
}

void vf_arena_destroy(vf_frame_arena_t *arena) {
    if (!arena || !arena->base) return;
#if defined(VF_DAG_WIN32)
    _aligned_free(arena->base);
#else
    free(arena->base);
#endif
    arena->base = NULL;
    arena->capacity = 0u;
}

void *vf_arena_alloc(vf_frame_arena_t *arena, size_t size, size_t align) {
    if (!arena || !arena->base || size == 0u) return NULL;
    if (align < 64u) align = 64u;
    size_t aligned_size = VF_ALIGN_UP(size, align);
    size_t cur = atomic_load_explicit(&arena->offset, memory_order_relaxed);
    size_t start, end_pos;
    do {
        start = VF_ALIGN_UP(cur, align);
        end_pos = start + aligned_size;
        if (end_pos > arena->capacity) return NULL;
    } while (!atomic_compare_exchange_weak_explicit(
        &arena->offset, &cur, end_pos, memory_order_acq_rel, memory_order_relaxed));
    return arena->base + start;
}

void vf_arena_reset(vf_frame_arena_t *arena) {
    if (!arena) return;
    atomic_store_explicit(&arena->offset, 0u, memory_order_release);
}
