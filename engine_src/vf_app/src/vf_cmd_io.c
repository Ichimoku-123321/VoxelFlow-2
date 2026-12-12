#define _POSIX_C_SOURCE 200809L
#include "vf_cmd.h"
#include "vf_app_internal.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/epoll.h>
#include <sys/eventfd.h>
#endif

static vf_cmd_ring_t g_cmd_ring;

static atomic_flag   g_cmd_push_lock = ATOMIC_FLAG_INIT;
static int           g_cmd_atexit_reg = 0;
static int           g_cmd_inited = 0;
static int           g_fifo_fd    = -1;
static int           g_wake_fd    = -1;
static int           g_ep_fd      = -1;
static int           g_out_fd     = -1;
static pthread_t     g_io_thread;
static int           g_io_running = 0;
static _Atomic int   g_io_stop    = 0;

vf_cmd_ring_t *vf_cmd_ring_ptr(void) { return &g_cmd_ring; }

void vf_cmd_outf(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    size_t len = (size_t)((n < (int)sizeof(buf)) ? n : (int)sizeof(buf) - 1);
    (void)fwrite(buf, 1u, len, stdout);
    fflush(stdout);
    if (g_out_fd >= 0) {
        ssize_t wr = write(g_out_fd, buf, len);
        (void)wr;
    }
}

int vf_cmd_push_raw(const vf_cmd_t *cmd) {
    if (!cmd) return -1;
    while (atomic_flag_test_and_set_explicit(&g_cmd_push_lock, memory_order_acquire)) {}
    uint32_t head = atomic_load_explicit(&g_cmd_ring.head, memory_order_relaxed);
    uint32_t tail = atomic_load_explicit(&g_cmd_ring.tail, memory_order_acquire);
    if ((head - tail) >= VF_CMD_RING_CAP) {
        atomic_flag_clear_explicit(&g_cmd_push_lock, memory_order_release);
        return -1;
    }
    g_cmd_ring.slots[head & VF_CMD_RING_MASK] = *cmd;
    atomic_store_explicit(&g_cmd_ring.head, head + 1u, memory_order_release);
    atomic_flag_clear_explicit(&g_cmd_push_lock, memory_order_release);
    return 0;
}

int vf_cmd_exec_file_depth(const char *path, int depth) {
    if (!path || !*path || depth > 8) return -1;
    FILE *f = fopen(path, "r");
    if (!f) {
        vf_cmd_outf("[FAIL] run: cannot open %s\n", path);
        return -1;
    }
    char buf[1024];
    int rc = 0;
    while (fgets(buf, sizeof(buf), f)) {
        if (vf_cmd_parse_line_depth(buf, depth + 1) < 0) rc = -1;
    }
    fclose(f);
    return rc;
}

int vf_cmd_exec_line(const char *line) { return vf_cmd_parse_line_depth(line, 0); }
int vf_cmd_exec_file(const char *path) { return vf_cmd_exec_file_depth(path, 0); }

#ifdef __linux__
static void *cmd_io_worker(void *arg) {
    (void)arg;
    char lbuf[4096];
    size_t lpos = 0u;
    struct epoll_event evs[4];
    while (!atomic_load_explicit(&g_io_stop, memory_order_acquire)) {
        int nfds = epoll_wait(g_ep_fd, evs, 4, -1);
        if (nfds < 0) {
            if (errno == EINTR) continue;
            break;
        }
        for (int i = 0; i < nfds; ++i) {
            if (evs[i].data.fd == g_wake_fd) {
                uint64_t sink = 0u;
                ssize_t r = read(g_wake_fd, &sink, sizeof(sink));
                (void)r;
                break;
            }
            if (evs[i].data.fd == g_fifo_fd) {
                if (evs[i].events & (EPOLLERR | EPOLLHUP)) continue;
                char tmp[1024];
                for (;;) {
                    ssize_t n = read(g_fifo_fd, tmp, sizeof(tmp));
                    if (n <= 0) break;
                    for (ssize_t k = 0; k < n; ++k) {
                        if (tmp[k] == '\n') {
                            lbuf[lpos] = '\0';
                            if (lpos > 0u) (void)vf_cmd_exec_line(lbuf);
                            lpos = 0u;
                        } else if (lpos + 1u < sizeof(lbuf)) {
                            lbuf[lpos++] = tmp[k];
                        }
                    }
                }
            }
        }
    }
    return NULL;
}
#endif

int vf_cmd_init(void) {
    if (g_cmd_inited) return 0;
    atomic_init(&g_cmd_ring.head, 0u);
    atomic_init(&g_cmd_ring.tail, 0u);
    vf_cmd_reset_palette();
    atomic_store_explicit(&g_io_stop, 0, memory_order_release);

#ifdef __linux__
    if (mkfifo(VF_CMD_FIFO_PATH, 0666) != 0 && errno != EEXIST) {
        g_cmd_inited = 1;
        return 0;
    }
    g_fifo_fd = open(VF_CMD_FIFO_PATH, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    g_wake_fd = eventfd(0u, EFD_NONBLOCK | EFD_CLOEXEC);
    g_ep_fd   = epoll_create1(EPOLL_CLOEXEC);
    g_out_fd  = open(VF_CMD_OUT_PATH, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0666);
    if (g_fifo_fd >= 0 && g_wake_fd >= 0 && g_ep_fd >= 0) {
        struct epoll_event ev;
        memset(&ev, 0, sizeof(ev));
        ev.events = EPOLLIN; ev.data.fd = g_fifo_fd;
        (void)epoll_ctl(g_ep_fd, EPOLL_CTL_ADD, g_fifo_fd, &ev);
        ev.events = EPOLLIN; ev.data.fd = g_wake_fd;
        (void)epoll_ctl(g_ep_fd, EPOLL_CTL_ADD, g_wake_fd, &ev);
        if (pthread_create(&g_io_thread, NULL, cmd_io_worker, NULL) == 0) {
            g_io_running = 1;
        }
    }
#endif
    if (!g_cmd_atexit_reg) {
        atexit(vf_cmd_shutdown);
        g_cmd_atexit_reg = 1;
    }
    g_cmd_inited = 1;
    return 0;
}

void vf_cmd_shutdown(void) {
    if (!g_cmd_inited) return;
    atomic_store_explicit(&g_io_stop, 1, memory_order_release);
#ifdef __linux__
    if (g_wake_fd >= 0) { uint64_t one = 1u; ssize_t wr = write(g_wake_fd, &one, sizeof(one)); (void)wr; }
    if (g_io_running) { pthread_join(g_io_thread, NULL); g_io_running = 0; }
    if (g_ep_fd >= 0) { close(g_ep_fd); g_ep_fd = -1; } if (g_wake_fd >= 0) { close(g_wake_fd); g_wake_fd = -1; }
    if (g_fifo_fd >= 0) { close(g_fifo_fd); g_fifo_fd = -1; } if (g_out_fd >= 0) { close(g_out_fd); g_out_fd = -1; }
#endif
    g_cmd_inited = 0;
}
