#ifndef VF_DAG_H
#define VF_DAG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Bitmask DAG Cycle Detector & Topological Sorter (Kahn's Algorithm, <= 64 nodes)
 * Zero heap allocations; uses 64-bit bitmasks + CTZ/popcount.
 * Prevents A -> B -> C -> A deadlocks inside a single tick.
 * ============================================================================ */

#define VF_DAG_MAX_NODES 64u

typedef struct vf_dag {
    uint64_t edges[VF_DAG_MAX_NODES]; /* edges[u] bit v = 1 means u must run BEFORE v */
    uint64_t active_mask;             /* Bitmask of registered node IDs (0..63) */
} vf_dag_t;

void vf_dag_init(vf_dag_t *dag);
int  vf_dag_add_edge(vf_dag_t *dag, uint32_t from_node, uint32_t to_node);

/* Returns 0 if acyclic (writes execution order to out_order[0..*out_len-1]).
 * Returns -1 if a cycle is detected (writes bitmask of cyclic nodes to *out_cycle_mask). */
int  vf_dag_sort(const vf_dag_t *dag,
                 uint8_t *out_order, uint32_t *out_len,
                 uint64_t *out_cycle_mask);

#ifdef __cplusplus
}
#endif

#endif /* VF_DAG_H */
