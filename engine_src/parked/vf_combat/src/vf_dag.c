#include "vf_dag.h"
#include "vf_log.h"
#include <string.h>

static inline uint32_t vf_ctz64(uint64_t x) {
#if defined(_MSC_VER)
    unsigned long idx = 0;
    _BitScanForward64(&idx, x);
    return (uint32_t)idx;
#else
    return (uint32_t)__builtin_ctzll(x);
#endif
}

static inline uint32_t vf_popcnt64(uint64_t x) {
#if defined(_MSC_VER)
    return (uint32_t)__popcnt64(x);
#else
    return (uint32_t)__builtin_popcountll(x);
#endif
}

void vf_dag_init(vf_dag_t *dag) {
    memset(dag, 0, sizeof(*dag));
}

int vf_dag_add_edge(vf_dag_t *dag, uint32_t from_node, uint32_t to_node) {
    VF_CHECK(from_node < VF_DAG_MAX_NODES && to_node < VF_DAG_MAX_NODES, -1,
             "DAG node out of range: %u -> %u", from_node, to_node);
    if (from_node == to_node) {
        VF_LOGE("Self-cycle detected on node %u", from_node);
        return -1;
    }
    dag->edges[from_node] |= (1ULL << to_node);
    dag->active_mask      |= (1ULL << from_node) | (1ULL << to_node);
    return 0;
}

int vf_dag_sort(const vf_dag_t *dag,
                uint8_t *out_order, uint32_t *out_len,
                uint64_t *out_cycle_mask)
{
    uint8_t  in_deg[VF_DAG_MAX_NODES];
    uint64_t remaining = dag->active_mask;
    uint64_t ready     = 0ULL;

    /* Compute in-degrees using column bitmask popcounts */
    uint64_t scan = remaining;
    while (scan) {
        uint32_t v = vf_ctz64(scan);
        scan &= scan - 1ULL;

        uint64_t col_bit = (1ULL << v);
        uint32_t deg = 0;
        uint64_t srcs = remaining;
        while (srcs) {
            uint32_t u = vf_ctz64(srcs);
            srcs &= srcs - 1ULL;
            deg += (uint32_t)((dag->edges[u] & col_bit) != 0ULL);
        }
        in_deg[v] = (uint8_t)deg;
        if (deg == 0) ready |= col_bit;
    }

    uint32_t count = 0;
    while (ready) {
        uint32_t u = vf_ctz64(ready);
        ready     &= ready - 1ULL;
        remaining &= ~(1ULL << u);
        out_order[count++] = (uint8_t)u;

        uint64_t adj = dag->edges[u] & remaining;
        while (adj) {
            uint32_t v = vf_ctz64(adj);
            adj &= adj - 1ULL;
            if (--in_deg[v] == 0) {
                ready |= (1ULL << v);
            }
        }
    }

    *out_len = count;
    if (remaining != 0ULL) {
        if (out_cycle_mask) *out_cycle_mask = remaining;
        VF_LOGE("Cycle detected in tick DAG! Remaining nodes bitmask=0x%016llx (%u nodes)",
                (unsigned long long)remaining, vf_popcnt64(remaining));
        return -1;
    }

    if (out_cycle_mask) *out_cycle_mask = 0ULL;
    return 0;
}
