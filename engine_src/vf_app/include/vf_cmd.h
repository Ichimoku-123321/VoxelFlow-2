#ifndef VF_CMD_H
#define VF_CMD_H

/* ============================================================================
 * VoxelFlow — Raster-Vector Command Engine (Pure C11 DOD)
 *  - Strictly 32-byte POD command packet (vf_cmd_t)
 *  - Lock-free SPSC ring buffer (4096 slots) with 64B cache-line separation
 *  - Non-blocking POSIX FIFO (/tmp/voxelflow.cmd) + epoll_wait (0% idle CPU)
 *  - Zero heap allocations in tick, Deferred Dirty-Commit via sec_write_blk()
 * ============================================================================ */

#include <stdint.h>
#include <stddef.h>
#include <stdatomic.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VF_CMD_RING_CAP   4096u
#define VF_CMD_RING_MASK  (VF_CMD_RING_CAP - 1u)
#define VF_CMD_FIFO_PATH  "/tmp/voxelflow.cmd"
#define VF_CMD_OUT_PATH   "/tmp/voxelflow.out"

typedef enum vf_cmd_op {
    VF_CMD_NOP        = 0u,
    VF_CMD_SET        = 1u,  /* x0,y0,z0, blk_id, meta */
    VF_CMD_BOX        = 2u,  /* x0..x1, y0..y1, z0..z1, blk_id, meta */
    VF_CMD_BOXH       = 3u,  /* hollow box: x0..x1, y0..y1, z0..z1, blk_id, meta */
    VF_CMD_LINE       = 4u,  /* 3D Bresenham: (x0,y0,z0) -> (x1,y1,z1), blk_id, meta */
    VF_CMD_RING       = 5u,  /* horizontal ring: center(x0,y0,z0), x1=R, y1=thick, blk_id, meta */
    VF_CMD_CLEAR      = 6u,  /* box fill with VF_ST_AIR: x0..x1, y0..y1, z0..z1 */
    VF_CMD_TP         = 7u,  /* x0,y0,z0 = float bits (px,py,pz); meta bit0=yaw/pitch in x1,y1 */
    VF_CMD_TIME       = 8u,  /* aux = float bits of time_u (0..1) */
    VF_CMD_MODE       = 9u,  /* meta: 0=survival, 1=creative, 2=fly_on, 3=fly_off */
    VF_CMD_RS         = 10u, /* x0,y0,z0, blk_id=param, meta(bit0=mask,bit1=mir), x1=mask, y1=mir */
    VF_CMD_DRUM       = 11u, /* x0,y0,z0, blk_id=preset */
    VF_CMD_DRUM_OP    = 12u, /* x0,y0,z0, blk_id=row(0..63), aux=hex16 */
    VF_CMD_TICK       = 13u, /* aux = N redstone ticks (commits batch first) */
    VF_CMD_ASSERT_SIG = 14u, /* x0,y0,z0, aux = expected net_val (0..255) */
    VF_CMD_ASSERT_BLK   = 15u, /* x0,y0,z0, blk_id = expected VF_CELL_ID */
    VF_CMD_BODY_DETACH  = 16u, /* x0,y0,z0 = anchor pos */
    VF_CMD_BODY_DRYDOCK = 17u, /* blk_id = bid, meta = 0|1 */
    VF_CMD_BODY_ROT     = 18u, /* blk_id = bid, x0,y0,z0 = float bits (yaw,pitch,roll deg) */
    VF_CMD_BODY_SET     = 19u, /* aux = bid, x0,y0,z0, blk_id, meta */
    VF_CMD_ASSERT_BODY  = 20u, /* blk_id = bid, meta = 0:active|1:blocks|2:angle, aux = expected */
    VF_CMD_HELM         = 21u  /* x0,y0,z0, aux=8-bit btn mask, meta=1->blk_id=body_id */
} vf_cmd_op_t;

typedef struct vf_cmd {
    uint8_t  op;      /* vf_cmd_op_t */
    uint8_t  meta;    /* 4-bit block meta or sub-flags */
    uint16_t blk_id;  /* block ID, param, preset, or row */
    int32_t  x0;
    int32_t  y0;
    int32_t  z0;
    int32_t  x1;
    int32_t  y1;
    int32_t  z1;
    uint32_t aux;     /* extra payload: count, hex opcode, expected val, float bits */
} vf_cmd_t;

_Static_assert(sizeof(vf_cmd_t) == 32u, "vf_cmd_t must be strictly 32 bytes");

typedef struct vf_cmd_ring {
    _Alignas(64) _Atomic uint32_t head; /* Written by producer (FIFO thread / direct push) */
    _Alignas(64) _Atomic uint32_t tail; /* Written by consumer (main game tick) */
    _Alignas(64) vf_cmd_t         slots[VF_CMD_RING_CAP];
} vf_cmd_ring_t;

/* Public C API */
int      vf_cmd_init(void);
void     vf_cmd_shutdown(void);
int      vf_cmd_push_raw(const vf_cmd_t *cmd);
int      vf_cmd_exec_line(const char *line);
int      vf_cmd_exec_file(const char *path);
uint32_t vf_cmd_drain_tick(void);

/* Test / diagnostic helpers */
void     vf_cmd_reset_stats(void);
uint32_t vf_cmd_get_pass_count(void);
uint32_t vf_cmd_get_fail_count(void);

/* Internal shared hooks (between vf_cmd_io.c and vf_cmd_exec.c) */
vf_cmd_ring_t *vf_cmd_ring_ptr(void);
void           vf_cmd_outf(const char *fmt, ...);

#ifdef __cplusplus
}
#endif

#endif /* VF_CMD_H */
