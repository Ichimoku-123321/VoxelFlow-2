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

static inline void vf_cpu_relax(void) {
#if defined(__x86_64__) || defined(_M_X64)
    _mm_pause();
#elif defined(__aarch64__)
    __asm__ __volatile__("yield" ::: "memory");
#else
    atomic_signal_fence(memory_order_seq_cst);
#endif
}

static inline uint32_t vf_ctz64(uint64_t m) {
    return m ? (uint32_t)__builtin_ctzll(m) : 64u;
}

/* ============================================================================
 * 1. Lock-Free 64-Byte Aligned Frame Arena
 * ============================================================================ */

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

/* ============================================================================
 * 2. Chase-Lev Lock-Free Work-Stealing Deque
 * ============================================================================ */

typedef struct vf_dag_job {
    uint32_t         task_id;
    uint32_t         slice_start;
    uint32_t         slice_count;
    _Atomic int32_t *completion_counter;
} vf_dag_job_t;

typedef struct vf_work_deque {
    _Alignas(64) _Atomic int64_t top;
    _Alignas(64) _Atomic int64_t bottom;
    _Alignas(64) vf_dag_job_t    jobs[VF_DAG_DEQUE_CAP];
} vf_work_deque_t;

static void deque_init(vf_work_deque_t *dq) {
    memset(dq, 0, sizeof(*dq));
    atomic_init(&dq->top, 0);
    atomic_init(&dq->bottom, 0);
}

static bool deque_push(vf_work_deque_t *dq, vf_dag_job_t job) {
    int64_t b = atomic_load_explicit(&dq->bottom, memory_order_relaxed);
    int64_t t = atomic_load_explicit(&dq->top, memory_order_acquire);
    if (b - t >= (int64_t)VF_DAG_DEQUE_CAP - 1) return false;
    dq->jobs[b & (int64_t)(VF_DAG_DEQUE_CAP - 1u)] = job;
    atomic_thread_fence(memory_order_release);
    atomic_store_explicit(&dq->bottom, b + 1, memory_order_relaxed);
    return true;
}

static bool deque_pop(vf_work_deque_t *dq, vf_dag_job_t *out_job) {
    int64_t b = atomic_load_explicit(&dq->bottom, memory_order_relaxed) - 1;
    atomic_store_explicit(&dq->bottom, b, memory_order_relaxed);
    atomic_thread_fence(memory_order_seq_cst);
    int64_t t = atomic_load_explicit(&dq->top, memory_order_relaxed);
    if (t <= b) {
        *out_job = dq->jobs[b & (int64_t)(VF_DAG_DEQUE_CAP - 1u)];
        if (t == b) {
            if (!atomic_compare_exchange_strong_explicit(
                    &dq->top, &t, t + 1, memory_order_seq_cst, memory_order_relaxed)) {
                atomic_store_explicit(&dq->bottom, b + 1, memory_order_relaxed);
                return false;
            }
            atomic_store_explicit(&dq->bottom, b + 1, memory_order_relaxed);
        }
        return true;
    }
    atomic_store_explicit(&dq->bottom, b + 1, memory_order_relaxed);
    return false;
}

static bool deque_steal(vf_work_deque_t *dq, vf_dag_job_t *out_job) {
    int64_t t = atomic_load_explicit(&dq->top, memory_order_acquire);
    atomic_thread_fence(memory_order_seq_cst);
    int64_t b = atomic_load_explicit(&dq->bottom, memory_order_acquire);
    if (t < b) {
        *out_job = dq->jobs[t & (int64_t)(VF_DAG_DEQUE_CAP - 1u)];
        if (atomic_compare_exchange_strong_explicit(
                &dq->top, &t, t + 1, memory_order_seq_cst, memory_order_relaxed)) {
            return true;
        }
    }
    return false;
}

/* ============================================================================
 * 3. Task DAG Scheduler (Tarjan + Kahn + Pinned Workers)
 * ============================================================================ */

typedef struct vf_dag_node {
    vf_dag_task_desc_t desc;
    uint64_t           adj_mask;
    uint32_t           dependents[VF_DAG_MAX_NODES];
    uint32_t           num_dependents;
    uint32_t           initial_in_degree;
    _Alignas(64) _Atomic int32_t deps_remaining;
    _Alignas(64) _Atomic int32_t slices_remaining;
} vf_dag_node_t;

typedef struct vf_dag_worker {
    uint32_t           worker_id;
#if defined(VF_DAG_WIN32)
    HANDLE             thread_handle;
#else
    pthread_t          thread_handle;
#endif
    vf_dag_scheduler_t *sched;
    vf_work_deque_t     deque;
    _Alignas(64) _Atomic uint64_t jobs_executed;
    _Alignas(64) _Atomic uint64_t jobs_stolen;
} vf_dag_worker_t;

struct vf_dag_scheduler {
    vf_dag_worker_t  workers[VF_DAG_MAX_WORKERS];
    uint32_t         num_workers;
    vf_dag_node_t    nodes[VF_DAG_MAX_NODES];
    uint32_t         num_nodes;
    uint32_t         ready_roots[VF_DAG_MAX_NODES];
    uint32_t         num_ready_roots;
    bool             compiled;
    _Alignas(64) _Atomic int32_t  active_nodes;
    _Alignas(64) _Atomic bool     running;
    _Alignas(64) _Atomic uint64_t epoch;
};

static bool tarjan_dfs(const vf_dag_node_t *nodes, uint32_t n, uint32_t u, uint8_t *colors) {
    colors[u] = 1u; /* GRAY */
    uint64_t adj = nodes[u].adj_mask;
    while (adj) {
        uint32_t v = vf_ctz64(adj);
        adj &= (adj - 1ULL);
        if (v >= n) continue;
        if (colors[v] == 1u) return false; /* Cycle */
        if (colors[v] == 0u && !tarjan_dfs(nodes, n, v, colors)) return false;
    }
    colors[u] = 2u; /* BLACK */
    return true;
}

static void enqueue_node(vf_dag_scheduler_t *sched, uint32_t node_idx, uint32_t pusher_id) {
    vf_dag_node_t *node = &sched->nodes[node_idx];
    uint32_t total = node->desc.item_count;
    uint32_t grain = node->desc.grain_size ? node->desc.grain_size : 1u;
    if (total == 0u || !node->desc.kernel) {
        atomic_store_explicit(&node->slices_remaining, 0, memory_order_release);
        for (uint32_t d = 0; d < node->num_dependents; ++d) {
            uint32_t dep = node->dependents[d];
            if (atomic_fetch_sub_explicit(&sched->nodes[dep].deps_remaining, 1, memory_order_acq_rel) == 1) {
                enqueue_node(sched, dep, pusher_id);
            }
        }
        atomic_fetch_sub_explicit(&sched->active_nodes, 1, memory_order_acq_rel);
        return;
    }

    uint32_t num_slices = (total + grain - 1u) / grain;
    if (num_slices >= VF_DAG_DEQUE_CAP - 2u) {
        grain = (total + (VF_DAG_DEQUE_CAP - 3u)) / (VF_DAG_DEQUE_CAP - 2u);
        num_slices = (total + grain - 1u) / grain;
    }
    atomic_store_explicit(&node->slices_remaining, (int32_t)num_slices, memory_order_release);

    for (uint32_t s = 0; s < num_slices; ++s) {
        uint32_t start = s * grain;
        uint32_t count = (start + grain <= total) ? grain : (total - start);
        vf_dag_job_t job = {
            .task_id            = node_idx,
            .slice_start        = start,
            .slice_count        = count,
            .completion_counter = &node->slices_remaining
        };
        /* Round-robin distribute slices across workers for instant multi-core pickup */
        uint32_t target_w = (pusher_id + s) % sched->num_workers;
        if (!deque_push(&sched->workers[target_w].deque, job)) {
            /* Fallback: execute inline on pusher if deque full */
            node->desc.kernel(pusher_id, start, count, node->desc.user_data);
            if (atomic_fetch_sub_explicit(&node->slices_remaining, 1, memory_order_acq_rel) == 1) {
                for (uint32_t d = 0; d < node->num_dependents; ++d) {
                    uint32_t dep = node->dependents[d];
                    if (atomic_fetch_sub_explicit(&sched->nodes[dep].deps_remaining, 1, memory_order_acq_rel) == 1) {
                        enqueue_node(sched, dep, pusher_id);
                    }
                }
                atomic_fetch_sub_explicit(&sched->active_nodes, 1, memory_order_acq_rel);
            }
        }
    }
}

static void execute_job(vf_dag_scheduler_t *sched, uint32_t worker_id, const vf_dag_job_t *job) {
    vf_dag_node_t *node = &sched->nodes[job->task_id];
    node->desc.kernel(worker_id, job->slice_start, job->slice_count, node->desc.user_data);
    atomic_fetch_add_explicit(&sched->workers[worker_id].jobs_executed, 1ULL, memory_order_relaxed);

    if (atomic_fetch_sub_explicit(job->completion_counter, 1, memory_order_acq_rel) == 1) {
        for (uint32_t d = 0; d < node->num_dependents; ++d) {
            uint32_t dep = node->dependents[d];
            if (atomic_fetch_sub_explicit(&sched->nodes[dep].deps_remaining, 1, memory_order_acq_rel) == 1) {
                enqueue_node(sched, dep, worker_id);
            }
        }
        atomic_fetch_sub_explicit(&sched->active_nodes, 1, memory_order_acq_rel);
    }
}

static bool worker_step(vf_dag_scheduler_t *sched, uint32_t worker_id) {
    vf_dag_job_t job;
    if (deque_pop(&sched->workers[worker_id].deque, &job)) {
        execute_job(sched, worker_id, &job);
        return true;
    }
    uint32_t n = sched->num_workers;
    for (uint32_t i = 1; i < n; ++i) {
        uint32_t victim = (worker_id + i) % n;
        if (deque_steal(&sched->workers[victim].deque, &job)) {
            atomic_fetch_add_explicit(&sched->workers[worker_id].jobs_stolen, 1ULL, memory_order_relaxed);
            execute_job(sched, worker_id, &job);
            return true;
        }
    }
    return false;
}

#if defined(VF_DAG_WIN32)
static DWORD WINAPI worker_thread_main(LPVOID arg)
#else
static void *worker_thread_main(void *arg)
#endif
{
    vf_dag_worker_t *w = (vf_dag_worker_t *)arg;
    vf_dag_scheduler_t *sched = w->sched;
    uint64_t last_epoch = 0ULL;
    while (atomic_load_explicit(&sched->running, memory_order_acquire)) {
        uint64_t ep = atomic_load_explicit(&sched->epoch, memory_order_acquire);
        if (ep > last_epoch) {
            last_epoch = ep;
            while (atomic_load_explicit(&sched->active_nodes, memory_order_acquire) > 0) {
                if (!worker_step(sched, w->worker_id)) vf_cpu_relax();
            }
        } else {
            vf_cpu_relax();
        }
    }
    return 0;
}

vf_dag_scheduler_t *vf_dag_create(uint32_t requested_workers) {
    size_t sz = VF_ALIGN_UP(sizeof(vf_dag_scheduler_t), 64u);
    vf_dag_scheduler_t *sched = NULL;
#if defined(VF_DAG_WIN32)
    sched = (vf_dag_scheduler_t *)_aligned_malloc(sz, 64u);
#else
    void *ptr = NULL;
    if (posix_memalign(&ptr, 64u, sz) == 0) sched = (vf_dag_scheduler_t *)ptr;
#endif
    if (!sched) return NULL;
    memset(sched, 0, sz);

    if (requested_workers == 0u) {
#if defined(VF_DAG_WIN32)
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        requested_workers = (uint32_t)si.dwNumberOfProcessors;
#else
        long np = sysconf(_SC_NPROCESSORS_ONLN);
        requested_workers = (np > 0) ? (uint32_t)np : 4u;
#endif
    }
    if (requested_workers < 1u) requested_workers = 1u;
    if (requested_workers > VF_DAG_MAX_WORKERS) requested_workers = VF_DAG_MAX_WORKERS;

    sched->num_workers = requested_workers;
    atomic_init(&sched->active_nodes, 0);
    atomic_init(&sched->running, true);
    atomic_init(&sched->epoch, 0ULL);

    for (uint32_t w = 0; w < sched->num_workers; ++w) {
        vf_dag_worker_t *wk = &sched->workers[w];
        wk->worker_id = w;
        wk->sched = sched;
        deque_init(&wk->deque);
        atomic_init(&wk->jobs_executed, 0ULL);
        atomic_init(&wk->jobs_stolen, 0ULL);
        if (w > 0u) {
#if defined(VF_DAG_WIN32)
            wk->thread_handle = CreateThread(NULL, 0, worker_thread_main, wk, 0, NULL);
            if (wk->thread_handle) SetThreadAffinityMask(wk->thread_handle, (DWORD_PTR)(1ULL << (w & 63u)));
#else
            pthread_create(&wk->thread_handle, NULL, worker_thread_main, wk);
            cpu_set_t cs;
            CPU_ZERO(&cs);
            CPU_SET(w % CPU_SETSIZE, &cs);
            (void)pthread_setaffinity_np(wk->thread_handle, sizeof(cpu_set_t), &cs);
#endif
        }
    }
    return sched;
}

void vf_dag_destroy(vf_dag_scheduler_t *sched) {
    if (!sched) return;
    atomic_store_explicit(&sched->running, false, memory_order_release);
    for (uint32_t w = 1; w < sched->num_workers; ++w) {
#if defined(VF_DAG_WIN32)
        if (sched->workers[w].thread_handle) {
            WaitForSingleObject(sched->workers[w].thread_handle, INFINITE);
            CloseHandle(sched->workers[w].thread_handle);
        }
#else
        pthread_join(sched->workers[w].thread_handle, NULL);
#endif
    }
#if defined(VF_DAG_WIN32)
    _aligned_free(sched);
#else
    free(sched);
#endif
}

void vf_dag_reset_tasks(vf_dag_scheduler_t *sched) {
    if (!sched) return;
    sched->num_nodes = 0u;
    sched->num_ready_roots = 0u;
    sched->compiled = false;
}

int vf_dag_add_task(vf_dag_scheduler_t *sched, const vf_dag_task_desc_t *desc) {
    if (!sched || !desc || !desc->kernel || sched->num_nodes >= VF_DAG_MAX_NODES) return -1;
    uint32_t id = sched->num_nodes++;
    vf_dag_node_t *nd = &sched->nodes[id];
    memset(nd, 0, sizeof(*nd));
    nd->desc = *desc;
    atomic_init(&nd->deps_remaining, 0);
    atomic_init(&nd->slices_remaining, 0);
    sched->compiled = false;
    return (int)id;
}

int vf_dag_compile(vf_dag_scheduler_t *sched) {
    if (!sched) return -1;
    uint32_t n = sched->num_nodes;
    for (uint32_t i = 0; i < n; ++i) {
        sched->nodes[i].adj_mask = 0ULL;
        sched->nodes[i].num_dependents = 0u;
        sched->nodes[i].initial_in_degree = 0u;
    }

    /* Automatic RAW / WAW / WAR hazard edges via 256-bit masks */
    for (uint32_t u = 0; u < n; ++u) {
        for (uint32_t v = u + 1u; v < n; ++v) {
            const vf_mask256_t *wu = &sched->nodes[u].desc.write_mask;
            const vf_mask256_t *ru = &sched->nodes[u].desc.read_mask;
            const vf_mask256_t *wv = &sched->nodes[v].desc.write_mask;
            const vf_mask256_t *rv = &sched->nodes[v].desc.read_mask;
            bool hazard = vf_mask256_overlaps(wu, rv) ||
                          vf_mask256_overlaps(wu, wv) ||
                          vf_mask256_overlaps(ru, wv);
            if (hazard && (sched->nodes[u].adj_mask & (1ULL << v)) == 0ULL) {
                sched->nodes[u].adj_mask |= (1ULL << v);
                sched->nodes[u].dependents[sched->nodes[u].num_dependents++] = v;
                sched->nodes[v].initial_in_degree++;
            }
        }
    }

    uint8_t colors[VF_DAG_MAX_NODES];
    memset(colors, 0, sizeof(colors));
    for (uint32_t i = 0; i < n; ++i) {
        if (colors[i] == 0u && !tarjan_dfs(sched->nodes, n, i, colors)) return -1;
    }

    /* Kahn topological validation */
    uint32_t in_deg[VF_DAG_MAX_NODES], q[VF_DAG_MAX_NODES];
    uint32_t qh = 0u, qt = 0u, cnt = 0u;
    sched->num_ready_roots = 0u;
    for (uint32_t i = 0; i < n; ++i) {
        in_deg[i] = sched->nodes[i].initial_in_degree;
        if (in_deg[i] == 0u) {
            q[qt++] = i;
            sched->ready_roots[sched->num_ready_roots++] = i;
        }
    }
    while (qh < qt) {
        uint32_t u = q[qh++];
        cnt++;
        for (uint32_t k = 0; k < sched->nodes[u].num_dependents; ++k) {
            uint32_t v = sched->nodes[u].dependents[k];
            if (--in_deg[v] == 0u) q[qt++] = v;
        }
    }
    if (cnt != n) return -1;
    sched->compiled = true;
    return 0;
}

void vf_dag_execute(vf_dag_scheduler_t *sched) {
    if (!sched || sched->num_nodes == 0u) return;
    if (!sched->compiled && vf_dag_compile(sched) != 0) return;

    uint32_t n = sched->num_nodes;
    atomic_store_explicit(&sched->active_nodes, (int32_t)n, memory_order_release);
    for (uint32_t i = 0; i < n; ++i) {
        atomic_store_explicit(&sched->nodes[i].deps_remaining,
                              (int32_t)sched->nodes[i].initial_in_degree, memory_order_release);
    }
    for (uint32_t r = 0; r < sched->num_ready_roots; ++r) {
        enqueue_node(sched, sched->ready_roots[r], 0u);
    }

    atomic_fetch_add_explicit(&sched->epoch, 1ULL, memory_order_acq_rel);
    while (atomic_load_explicit(&sched->active_nodes, memory_order_acquire) > 0) {
        if (!worker_step(sched, 0u)) vf_cpu_relax();
    }
}

uint32_t vf_dag_worker_count(const vf_dag_scheduler_t *sched) {
    return sched ? sched->num_workers : 0u;
}

uint64_t vf_dag_total_stolen(const vf_dag_scheduler_t *sched) {
    if (!sched) return 0ULL;
    uint64_t tot = 0ULL;
    for (uint32_t w = 0; w < sched->num_workers; ++w) {
        tot += atomic_load_explicit(&sched->workers[w].jobs_stolen, memory_order_relaxed);
    }
    return tot;
}
