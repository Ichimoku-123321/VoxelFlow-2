#define _POSIX_C_SOURCE 200809L
#include "vf_log.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>

#if defined(_WIN32)
#  include <windows.h>
#else
#  include <signal.h>
#  include <execinfo.h>
#  include <unistd.h>
#  include <fcntl.h>
#endif

static char g_last_error[512] = {0};
static char g_crash_log_path[256] = "voxelflow_crash.log";

const char *vf_log_last_error(void) {
    return g_last_error;
}

void vf_log_clear_error(void) {
    g_last_error[0] = '\0';
}

void vf_log_emit(vf_log_level_t level, const char *file, int line,
                 const char *func, const char *fmt, ...)
{
    static const char *LVL_STR[4] = { "INFO", "WARN", "ERROR", "FATAL" };
    char msg[384];

    va_list args;
    va_start(args, fmt);
    vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    if (level >= VF_LOG_ERROR) {
        snprintf(g_last_error, sizeof(g_last_error), "[%s] %s:%d (%s): %s",
                 LVL_STR[level & 3], file, line, func, msg);
    }

    FILE *out = (level >= VF_LOG_WARN) ? stderr : stdout;
    fprintf(out, "[VoxelFlow][%s] %s:%d (%s) -> %s\n",
            LVL_STR[level & 3], file, line, func, msg);
    fflush(out);

    if (level == VF_LOG_FATAL) {
        FILE *f = fopen(g_crash_log_path, "a");
        if (f) {
            fprintf(f, "[FATAL] %s:%d (%s) -> %s\n", file, line, func, msg);
            fclose(f);
        }
        abort();
    }
}

#if defined(_WIN32)
static LONG WINAPI vf_win_seh_handler(EXCEPTION_POINTERS *info) {
    FILE *f = fopen(g_crash_log_path, "a");
    if (f) {
        fprintf(f, "[CRASH] Windows SEH Exception 0x%08lX at 0x%p\n",
                info->ExceptionRecord->ExceptionCode,
                info->ExceptionRecord->ExceptionAddress);
        fclose(f);
    }
    fprintf(stderr, "[VoxelFlow][CRASH] Exception 0x%08lX at 0x%p (saved to %s)\n",
            info->ExceptionRecord->ExceptionCode,
            info->ExceptionRecord->ExceptionAddress,
            g_crash_log_path);
    return EXCEPTION_CONTINUE_SEARCH;
}
#else
static void vf_posix_signal_handler(int sig) {
    int fd = open(g_crash_log_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    const char *hdr = "\n[VoxelFlow][CRASH] Fatal Signal Caught (Backtrace):\n";
    if (fd >= 0) {
        ssize_t unused = write(fd, hdr, strlen(hdr));
        (void)unused;
        void *bt[32];
        int n = backtrace(bt, 32);
        backtrace_symbols_fd(bt, n, fd);
        close(fd);
    }
    ssize_t unused2 = write(STDERR_FILENO, hdr, strlen(hdr));
    (void)unused2;
    void *bt[32];
    int n = backtrace(bt, 32);
    backtrace_symbols_fd(bt, n, STDERR_FILENO);

    signal(sig, SIG_DFL);
    raise(sig);
}
#endif

void vf_crash_handler_install(const char *log_path) {
    if (log_path && log_path[0]) {
        snprintf(g_crash_log_path, sizeof(g_crash_log_path), "%s", log_path);
    }
#if defined(_WIN32)
    SetUnhandledExceptionFilter(vf_win_seh_handler);
#else
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = vf_posix_signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESETHAND;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGILL,  &sa, NULL);
    sigaction(SIGABRT, &sa, NULL);
#endif
}
