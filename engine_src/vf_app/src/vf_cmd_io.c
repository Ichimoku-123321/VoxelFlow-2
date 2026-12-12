#define _POSIX_C_SOURCE 200809L
#include "vf_cmd.h"
#include "vf_app_internal.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/epoll.h>
#include <sys/eventfd.h>
#endif

extern char **environ;

#define VF_SOCK_MAX_CLIENTS 8
#define VF_PY_MAX_PROCS     4

typedef struct vf_sock_client_s {
    int    fd;
    char   lbuf[1024];
    size_t lpos;
} vf_sock_client_t;

typedef struct vf_py_proc_s {
    pid_t  pid;
    int    pipe_fd;
    char   lbuf[256];
    size_t lpos;
} vf_py_proc_t;

static vf_cmd_ring_t    g_cmd_ring;
static atomic_flag      g_cmd_push_lock = ATOMIC_FLAG_INIT;
static atomic_flag      g_sock_lock     = ATOMIC_FLAG_INIT;
static int              g_cmd_atexit_reg = 0;
static int              g_cmd_inited = 0;
static int              g_fifo_fd    = -1;
static int              g_sock_fd    = -1;
static int              g_wake_fd    = -1;
static int              g_ep_fd      = -1;
static int              g_out_fd     = -1;
static pthread_t        g_io_thread;
static int              g_io_running = 0;
static _Atomic int      g_io_stop    = 0;

static vf_sock_client_t g_clients[VF_SOCK_MAX_CLIENTS];
static vf_py_proc_t     g_py_procs[VF_PY_MAX_PROCS];

static _Thread_local int8_t g_tl_reply_slot    = -1;
static _Thread_local int    g_tl_reply_emitted = 0;

vf_cmd_ring_t *vf_cmd_ring_ptr(void) { return &g_cmd_ring; }

void vf_cmd_set_reply_slot(int8_t slot) {
    g_tl_reply_slot = slot;
    g_tl_reply_emitted = 0;
}

int vf_cmd_reply_emitted(void) { return g_tl_reply_emitted; }

static void sock_send_slot(int8_t slot, const char *buf, size_t len) {
    if (slot < 0 || slot >= VF_SOCK_MAX_CLIENTS || len == 0u) return;
    while (atomic_flag_test_and_set_explicit(&g_sock_lock, memory_order_acquire)) {}
    int fd = g_clients[slot].fd;
    if (fd >= 0) {
        ssize_t sr = send(fd, buf, len, MSG_NOSIGNAL);
        (void)sr;
    }
    atomic_flag_clear_explicit(&g_sock_lock, memory_order_release);
}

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
    vf_console_log_append(buf);
    if (g_tl_reply_slot >= 0) {
        sock_send_slot(g_tl_reply_slot, buf, len);
        g_tl_reply_emitted = 1;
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

int vf_cmd_exec_file_ex(const char *path, int depth, int8_t reply_slot) {
    if (!path || !*path || depth > 8) return -1;
    FILE *f = fopen(path, "r");
    if (!f && path[0] != '/') {
        char alt[512];
        snprintf(alt, sizeof(alt), "../%s", path);
        f = fopen(alt, "r");
    }
    if (!f) {
        vf_cmd_outf("[FAIL] run: cannot open %s\n", path);
        return -1;
    }
    char buf[1024];
    int rc = 0;
    while (fgets(buf, sizeof(buf), f)) {
        if (vf_cmd_parse_line_ex(buf, depth + 1, reply_slot) < 0) rc = -1;
    }
    fclose(f);
    return rc;
}

int vf_cmd_exec_file_depth(const char *path, int depth) {
    return vf_cmd_exec_file_ex(path, depth, -1);
}

int vf_cmd_exec_line(const char *line) { return vf_cmd_parse_line_ex(line, 0, -1); }
int vf_cmd_exec_file(const char *path) { return vf_cmd_exec_file_ex(path, 0, -1); }

static void py_reap_nonblock(void) {
    for (int i = 0; i < VF_PY_MAX_PROCS; ++i) {
        if (g_py_procs[i].pid > 0) {
            int st = 0;
            pid_t r = waitpid(g_py_procs[i].pid, &st, WNOHANG);
            if (r > 0) {
                g_py_procs[i].pid = 0;
                if (g_py_procs[i].pipe_fd >= 0) {
#ifdef __linux__
                    if (g_ep_fd >= 0) (void)epoll_ctl(g_ep_fd, EPOLL_CTL_DEL, g_py_procs[i].pipe_fd, NULL);
#endif
                    close(g_py_procs[i].pipe_fd);
                    g_py_procs[i].pipe_fd = -1;
                }
                g_py_procs[i].lpos = 0u;
            }
        }
    }
}

int vf_cmd_spawn_py(const char *script, char *const args[], int nargs) {
    if (!script || !*script) { vf_cmd_outf("ERR: py requires script name\n"); return -1; }
    size_t slen = strlen(script);
    if (slen == 0u || slen >= 64u) { vf_cmd_outf("ERR: py invalid script name\n"); return -1; }
    for (size_t i = 0u; i < slen; ++i) {
        unsigned char ch = (unsigned char)script[i];
        if (!isalnum(ch) && ch != '_' && ch != '-') {
            vf_cmd_outf("ERR: py script name '%s' contains forbidden chars\n", script);
            return -1;
        }
    }
    char path[256];
    snprintf(path, sizeof(path), "scripts/%s.py", script);
    if (access(path, R_OK) != 0) {
        snprintf(path, sizeof(path), "../scripts/%s.py", script);
        if (access(path, R_OK) != 0) {
            vf_cmd_outf("ERR: py script '%s' not found in scripts/\n", script);
            return -1;
        }
    }
    py_reap_nonblock();
    int slot = -1;
    for (int i = 0; i < VF_PY_MAX_PROCS; ++i) {
        if (g_py_procs[i].pid == 0 && g_py_procs[i].pipe_fd < 0) { slot = i; break; }
    }
    if (slot < 0) {
        vf_cmd_outf("ERR: py process limit (%d) reached\n", VF_PY_MAX_PROCS);
        return -1;
    }

    int pfd[2] = { -1, -1 };
    if (pipe(pfd) != 0) { vf_cmd_outf("ERR: py pipe failed\n"); return -1; }
    (void)fcntl(pfd[0], F_SETFL, O_NONBLOCK);
    (void)fcntl(pfd[0], F_SETFD, FD_CLOEXEC);
    (void)fcntl(pfd[1], F_SETFD, FD_CLOEXEC);

    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, pfd[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&fa, pfd[1], STDERR_FILENO);
    posix_spawn_file_actions_addclose(&fa, pfd[0]);
    posix_spawn_file_actions_addclose(&fa, pfd[1]);

    char *argv[20];
    int ac = 0;
    argv[ac++] = "python3";
    argv[ac++] = path;
    for (int i = 0; i < nargs && ac < 19; ++i) argv[ac++] = args[i];
    argv[ac] = NULL;

    char *envp[128];
    int ec = 0;
    static char s_sock_env[] = "VOXELFLOW_SOCK=" VF_CMD_SOCK_PATH;
    if (environ) {
        for (int i = 0; environ[i] && ec < 126; ++i) {
            if (strncmp(environ[i], "VOXELFLOW_SOCK=", 15u) != 0) envp[ec++] = environ[i];
        }
    }
    envp[ec++] = s_sock_env;
    envp[ec]   = NULL;

    pid_t pid = 0;
    int rc = posix_spawnp(&pid, "python3", &fa, NULL, argv, envp);
    posix_spawn_file_actions_destroy(&fa);
    close(pfd[1]);
    if (rc != 0) {
        close(pfd[0]);
        vf_cmd_outf("ERR: py spawn failed (%d)\n", rc);
        return -1;
    }
    g_py_procs[slot].pid     = pid;
    g_py_procs[slot].pipe_fd = pfd[0];
    g_py_procs[slot].lpos    = 0u;
#ifdef __linux__
    if (g_ep_fd >= 0) {
        struct epoll_event ev;
        memset(&ev, 0, sizeof(ev));
        ev.events = EPOLLIN | EPOLLHUP;
        ev.data.fd = pfd[0];
        (void)epoll_ctl(g_ep_fd, EPOLL_CTL_ADD, pfd[0], &ev);
    }
#endif
    vf_cmd_outf("OK: py '%s' started (pid=%d)\n", script, (int)pid);
    return 0;
}

#ifdef __linux__
static void close_sock_client(int slot) {
    while (atomic_flag_test_and_set_explicit(&g_sock_lock, memory_order_acquire)) {}
    int fd = g_clients[slot].fd;
    g_clients[slot].fd = -1;
    g_clients[slot].lpos = 0u;
    atomic_flag_clear_explicit(&g_sock_lock, memory_order_release);
    if (fd >= 0) {
        if (g_ep_fd >= 0) (void)epoll_ctl(g_ep_fd, EPOLL_CTL_DEL, fd, NULL);
        close(fd);
    }
}

static void handle_sock_accept(void) {
    for (;;) {
        int cfd = accept(g_sock_fd, NULL, NULL);
        if (cfd < 0) break;
        (void)fcntl(cfd, F_SETFL, O_NONBLOCK);
        (void)fcntl(cfd, F_SETFD, FD_CLOEXEC);
        int slot = -1;
        while (atomic_flag_test_and_set_explicit(&g_sock_lock, memory_order_acquire)) {}
        for (int i = 0; i < VF_SOCK_MAX_CLIENTS; ++i) {
            if (g_clients[i].fd < 0) { g_clients[i].fd = cfd; g_clients[i].lpos = 0u; slot = i; break; }
        }
        atomic_flag_clear_explicit(&g_sock_lock, memory_order_release);
        if (slot < 0) {
            close(cfd);
            continue;
        }
        struct epoll_event ev;
        memset(&ev, 0, sizeof(ev));
        ev.events = EPOLLIN | EPOLLHUP | EPOLLERR;
        ev.data.fd = cfd;
        (void)epoll_ctl(g_ep_fd, EPOLL_CTL_ADD, cfd, &ev);
    }
}

static void dispatch_sock_line(int slot, const char *line) {
    vf_cmd_set_reply_slot((int8_t)slot);
    uint32_t before = atomic_load_explicit(&g_cmd_ring.head, memory_order_relaxed);
    int rc = vf_cmd_parse_line_ex(line, 0, (int8_t)slot);
    uint32_t after = atomic_load_explicit(&g_cmd_ring.head, memory_order_relaxed);
    if (rc < 0) {
        if (!vf_cmd_reply_emitted()) vf_cmd_outf("ERR: invalid command\n");
    } else if (after == before) {
        /* Immediate IO-side command (pal, empty, py, run) finished without queuing */
        if (!vf_cmd_reply_emitted()) vf_cmd_outf("OK\n");
    }
    vf_cmd_set_reply_slot(-1);
}

static void *cmd_io_worker(void *arg) {
    (void)arg;
    char lbuf[4096];
    size_t lpos = 0u;
    struct epoll_event evs[16];
    while (!atomic_load_explicit(&g_io_stop, memory_order_acquire)) {
        int nfds = epoll_wait(g_ep_fd, evs, 16, 200);
        py_reap_nonblock();
        if (nfds < 0) {
            if (errno == EINTR) continue;
            break;
        }
        for (int i = 0; i < nfds; ++i) {
            int fd = evs[i].data.fd;
            if (fd == g_wake_fd) {
                uint64_t sink = 0u;
                ssize_t r = read(g_wake_fd, &sink, sizeof(sink));
                (void)r;
                break;
            }
            if (fd == g_sock_fd) {
                handle_sock_accept();
                continue;
            }
            if (fd == g_fifo_fd) {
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
                continue;
            }
            /* Check AF_UNIX clients */
            int handled = 0;
            for (int c = 0; c < VF_SOCK_MAX_CLIENTS; ++c) {
                if (g_clients[c].fd != fd) continue;
                handled = 1;
                char tmp[512];
                int closed = 0;
                for (;;) {
                    ssize_t n = recv(fd, tmp, sizeof(tmp), MSG_DONTWAIT);
                    if (n < 0) {
                        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                        closed = 1; break;
                    }
                    if (n == 0) { closed = 1; break; }
                    for (ssize_t k = 0; k < n; ++k) {
                        if (tmp[k] == '\n') {
                            g_clients[c].lbuf[g_clients[c].lpos] = '\0';
                            if (g_clients[c].lpos > 0u) dispatch_sock_line(c, g_clients[c].lbuf);
                            g_clients[c].lpos = 0u;
                        } else if (g_clients[c].lpos + 1u < sizeof(g_clients[c].lbuf)) {
                            g_clients[c].lbuf[g_clients[c].lpos++] = tmp[k];
                        }
                    }
                }
                if (closed || (evs[i].events & (EPOLLHUP | EPOLLERR))) close_sock_client(c);
                break;
            }
            if (handled) continue;
            /* Check python child stdout/stderr pipes */
            for (int p = 0; p < VF_PY_MAX_PROCS; ++p) {
                if (g_py_procs[p].pipe_fd != fd) continue;
                char tmp[256];
                int eof = 0;
                for (;;) {
                    ssize_t n = read(fd, tmp, sizeof(tmp));
                    if (n < 0) { if (errno != EAGAIN && errno != EWOULDBLOCK) eof = 1; break; }
                    if (n == 0) { eof = 1; break; }
                    for (ssize_t k = 0; k < n; ++k) {
                        if (tmp[k] == '\n') {
                            g_py_procs[p].lbuf[g_py_procs[p].lpos] = '\0';
                            if (g_py_procs[p].lpos > 0u) vf_cmd_outf("[PY] %s\n", g_py_procs[p].lbuf);
                            g_py_procs[p].lpos = 0u;
                        } else if (g_py_procs[p].lpos + 1u < sizeof(g_py_procs[p].lbuf)) {
                            g_py_procs[p].lbuf[g_py_procs[p].lpos++] = tmp[k];
                        }
                    }
                }
                if (eof) {
                    if (g_py_procs[p].lpos > 0u) {
                        g_py_procs[p].lbuf[g_py_procs[p].lpos] = '\0';
                        vf_cmd_outf("[PY] %s\n", g_py_procs[p].lbuf);
                        g_py_procs[p].lpos = 0u;
                    }
                    (void)epoll_ctl(g_ep_fd, EPOLL_CTL_DEL, fd, NULL);
                    close(fd);
                    g_py_procs[p].pipe_fd = -1;
                    py_reap_nonblock();
                }
                break;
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
    for (int i = 0; i < VF_SOCK_MAX_CLIENTS; ++i) { g_clients[i].fd = -1; g_clients[i].lpos = 0u; }
    for (int i = 0; i < VF_PY_MAX_PROCS; ++i)     { g_py_procs[i].pid = 0; g_py_procs[i].pipe_fd = -1; g_py_procs[i].lpos = 0u; }

#ifdef __linux__
    (void)mkfifo(VF_CMD_FIFO_PATH, 0666);
    g_fifo_fd = open(VF_CMD_FIFO_PATH, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    g_wake_fd = eventfd(0u, EFD_NONBLOCK | EFD_CLOEXEC);
    g_ep_fd   = epoll_create1(EPOLL_CLOEXEC);
    g_out_fd  = open(VF_CMD_OUT_PATH, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0666);

    /* Create AF_UNIX SOCK_STREAM server at /tmp/voxelflow.sock */
    g_sock_fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (g_sock_fd >= 0) {
        struct sockaddr_un addr;
        memset(&addr, 0, sizeof(addr));
        addr.sun_family = AF_UNIX;
        snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", VF_CMD_SOCK_PATH);
        (void)unlink(VF_CMD_SOCK_PATH);
        if (bind(g_sock_fd, (struct sockaddr *)&addr, sizeof(addr)) == 0 && listen(g_sock_fd, 8) == 0) {
            (void)chmod(VF_CMD_SOCK_PATH, 0666);
        } else {
            close(g_sock_fd);
            g_sock_fd = -1;
        }
    }

    if (g_wake_fd >= 0 && g_ep_fd >= 0) {
        struct epoll_event ev;
        memset(&ev, 0, sizeof(ev));
        ev.events = EPOLLIN; ev.data.fd = g_wake_fd;
        (void)epoll_ctl(g_ep_fd, EPOLL_CTL_ADD, g_wake_fd, &ev);
        if (g_fifo_fd >= 0) {
            ev.events = EPOLLIN; ev.data.fd = g_fifo_fd;
            (void)epoll_ctl(g_ep_fd, EPOLL_CTL_ADD, g_fifo_fd, &ev);
        }
        if (g_sock_fd >= 0) {
            ev.events = EPOLLIN; ev.data.fd = g_sock_fd;
            (void)epoll_ctl(g_ep_fd, EPOLL_CTL_ADD, g_sock_fd, &ev);
        }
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
    for (int i = 0; i < VF_SOCK_MAX_CLIENTS; ++i) {
        if (g_clients[i].fd >= 0) { close(g_clients[i].fd); g_clients[i].fd = -1; }
    }
    for (int i = 0; i < VF_PY_MAX_PROCS; ++i) {
        if (g_py_procs[i].pipe_fd >= 0) { close(g_py_procs[i].pipe_fd); g_py_procs[i].pipe_fd = -1; }
        if (g_py_procs[i].pid > 0) { (void)waitpid(g_py_procs[i].pid, NULL, WNOHANG); g_py_procs[i].pid = 0; }
    }
    if (g_sock_fd >= 0) { close(g_sock_fd); g_sock_fd = -1; (void)unlink(VF_CMD_SOCK_PATH); }
    if (g_ep_fd >= 0)   { close(g_ep_fd);   g_ep_fd   = -1; }
    if (g_wake_fd >= 0) { close(g_wake_fd); g_wake_fd = -1; }
    if (g_fifo_fd >= 0) { close(g_fifo_fd); g_fifo_fd = -1; }
    if (g_out_fd >= 0)  { close(g_out_fd);  g_out_fd  = -1; }
#endif
    g_cmd_inited = 0;
}
