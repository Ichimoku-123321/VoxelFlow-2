#ifndef VF_CMD_H
#define VF_CMD_H

/* ============================================================================
 * VoxelFlow — Raster-Vector Command Engine, Smart Coords, Console & Socket API
 *  - Strictly 64-byte (1 cache line) POD command packet (vf_cmd_t)
 *  - Lock-free SPSC ring buffer (4096 slots) with 64B cache-line separation
 *  - Non-blocking POSIX FIFO (/tmp/voxelflow.cmd) + AF_UNIX (/tmp/voxelflow.sock)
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
#define VF_CMD_SOCK_PATH  "/tmp/voxelflow.sock"
#define VF_CMD_OUT_PATH   "/tmp/voxelflow.out"

/* Smart coordinate mode encoding (packed into c0_mode / c1_mode) */
#define VF_CM_ABS          0x00u
#define VF_CM_AXIS_REL(a)  (1u << ((a) * 2u)) /* a in {0:X, 1:Y, 2:Z} */
#define VF_CM_LOCAL        0x80u /* ^L ^U ^F camera-local basis (no-mix) */
#define VF_CM_HIT          0x81u /* @hit */
#define VF_CM_PLACE        0x82u /* @place */

/* Console input event kinds, modifier masks & keys (FFM-safe integer constants) */
#define VF_CON_EV_TEXT        1
#define VF_CON_EV_KEY         2

#define VF_CON_MOD_SHIFT      1
#define VF_CON_MOD_CTRL       2
#define VF_CON_MOD_ALT        4

#define VF_CON_KEY_ENTER      1
#define VF_CON_KEY_BS         2
#define VF_CON_KEY_DEL        3
#define VF_CON_KEY_LEFT       4
#define VF_CON_KEY_RIGHT      5
#define VF_CON_KEY_HOME       6
#define VF_CON_KEY_END        7
#define VF_CON_KEY_UP         8
#define VF_CON_KEY_DOWN       9
#define VF_CON_KEY_TAB        10
#define VF_CON_KEY_ESC        11
#define VF_CON_KEY_SELECT_ALL 12

typedef enum vf_cmd_op {
    VF_CMD_NOP          = 0u,
    VF_CMD_SET          = 1u,  /* coord0, blk_id, meta */
    VF_CMD_BOX          = 2u,  /* coord0..coord1, blk_id, meta */
    VF_CMD_BOXH         = 3u,  /* hollow box: coord0..coord1, blk_id, meta */
    VF_CMD_LINE         = 4u,  /* 3D Bresenham: coord0 -> coord1, blk_id, meta */
    VF_CMD_RING         = 5u,  /* horizontal ring: center=coord0, x1=R, y1=thick, blk_id, meta */
    VF_CMD_CLEAR        = 6u,  /* box fill with VF_ST_AIR: coord0..coord1 */
    VF_CMD_TP           = 7u,  /* coord0 (f32 bits in x0/y0/z0 or smart f0); meta bit0=yaw/pitch in x1,y1 */
    VF_CMD_TIME         = 8u,  /* aux = float bits of time_u (0..1) */
    VF_CMD_MODE         = 9u,  /* meta: 0=survival, 1=creative, 2=fly_on, 3=fly_off */
    VF_CMD_RS           = 10u, /* coord0, blk_id=param, meta(bit0=mask,bit1=mir), x1=mask, y1=mir */
    VF_CMD_DRUM         = 11u, /* coord0, blk_id=preset */
    VF_CMD_DRUM_OP      = 12u, /* coord0, blk_id=row(0..63), aux=hex16 */
    VF_CMD_TICK         = 13u, /* aux = N redstone ticks (commits batch first) */
    VF_CMD_ASSERT_SIG   = 14u, /* coord0, aux = expected net_val (0..255) */
    VF_CMD_ASSERT_BLK   = 15u, /* coord0, blk_id = expected VF_CELL_ID */
    VF_CMD_BODY_DETACH  = 16u, /* coord0 = anchor pos */
    VF_CMD_BODY_DRYDOCK = 17u, /* blk_id = bid, meta = 0|1 */
    VF_CMD_BODY_ROT     = 18u, /* blk_id = bid, x0,y0,z0 = float bits (yaw,pitch,roll deg) */
    VF_CMD_BODY_SET     = 19u, /* aux = bid, x0,y0,z0, blk_id, meta */
    VF_CMD_ASSERT_BODY  = 20u, /* blk_id = bid, meta = 0:active|1:blocks|2:angle, aux = expected */
    VF_CMD_HELM         = 21u, /* coord0, aux=8-bit btn mask, meta=1->blk_id=body_id */
    VF_CMD_QUERY_POS    = 22u, /* query player position + yaw/pitch */
    VF_CMD_QUERY_HIT    = 23u, /* query crosshair hit voxel + body_id + normal */
    VF_CMD_QUERY_GET    = 24u, /* query block name/id/meta at coord0 */
    VF_CMD_QUERY_RS     = 25u, /* query redstone node power/state at coord0 */
    VF_CMD_BODY_LIST    = 26u, /* list active bodies */
    VF_CMD_HELP         = 27u  /* print command reference */
} vf_cmd_op_t;

typedef struct vf_cmd {
    uint8_t  op;         /* vf_cmd_op_t */
    uint8_t  meta;       /* 4-bit block meta or sub-flags */
    uint16_t blk_id;     /* block ID, param, preset, or row */
    int32_t  x0;
    int32_t  y0;
    int32_t  z0;
    int32_t  x1;
    int32_t  y1;
    int32_t  z1;
    uint32_t aux;        /* extra payload: count, hex opcode, expected val, float bits */
    float    f0[3];      /* smart-coord offsets for coord0 */
    float    f1[3];      /* smart-coord offsets for coord1 */
    uint8_t  c0_mode;    /* VF_CM_* encoding for coord0 */
    uint8_t  c1_mode;    /* VF_CM_* encoding for coord1 */
    int8_t   reply_slot; /* -1 = broadcast/none, 0..7 = AF_UNIX client slot */
    uint8_t  c_flags;    /* reserved flags */
    uint32_t pad0;
} vf_cmd_t;

_Static_assert(sizeof(vf_cmd_t) == 64u, "vf_cmd_t must be strictly 64 bytes (1 cache line)");

typedef struct vf_cmd_ring {
    _Alignas(64) _Atomic uint32_t head; /* Written by producer (IO thread / console / direct push) */
    _Alignas(64) _Atomic uint32_t tail; /* Written by consumer (main game tick) */
    _Alignas(64) vf_cmd_t         slots[VF_CMD_RING_CAP];
} vf_cmd_ring_t;

/* Public C / FFM API */
int      vf_cmd_init(void);
void     vf_cmd_shutdown(void);
int      vf_cmd_push_raw(const vf_cmd_t *cmd);
int      vf_cmd_exec_line(const char *line);
int      vf_cmd_exec_file(const char *path);
uint32_t vf_cmd_drain_tick(void);

/* In-game console FFM API (6 symbols total: 53 -> 55) */
int      vf_console_is_open(void);
void     vf_console_toggle(int open, char prefix_char);
void     vf_console_input_event(int kind, int key_or_codepoint, int mods);
void     vf_menu_draw_console(int fb_w, int fb_h);
uint32_t vf_console_copy_selection(char *out_buf, uint32_t cap, int cut);
void     vf_console_paste_text(const char *utf8_str);

/* Test / diagnostic helpers */
void     vf_cmd_reset_stats(void);
uint32_t vf_cmd_get_pass_count(void);
uint32_t vf_cmd_get_fail_count(void);
void     vf_console_log_append(const char *line);
uint32_t vf_console_get_log_count(void);
const char *vf_console_get_last_log(void);

/* Internal shared hooks (between vf_cmd_io.c, vf_cmd_parse.c, vf_cmd_exec.c, vf_cmd_query.c) */
vf_cmd_ring_t *vf_cmd_ring_ptr(void);
void           vf_cmd_outf(const char *fmt, ...);
void           vf_cmd_set_reply_slot(int8_t slot);
int            vf_cmd_reply_emitted(void);
int            vf_cmd_parse_line_ex(const char *line, int depth, int8_t reply_slot);
int            vf_cmd_exec_file_ex(const char *path, int depth, int8_t reply_slot);
int            vf_cmd_spawn_py(const char *script, char *const args[], int nargs);
int            vf_cmd_resolve_i32(int32_t x, int32_t y, int32_t z, const float f[3], uint8_t mode,
                                  int32_t *ox, int32_t *oy, int32_t *oz);
int            vf_cmd_resolve_f32(int32_t x, int32_t y, int32_t z, const float f[3], uint8_t mode,
                                  float *ox, float *oy, float *oz);
void           vf_cmd_exec_query(const vf_cmd_t *c);

#ifdef __cplusplus
}
#endif

#endif /* VF_CMD_H */
