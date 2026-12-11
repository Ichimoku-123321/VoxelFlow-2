#ifndef VF_LOG_H
#define VF_LOG_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum vf_log_level {
    VF_LOG_INFO  = 0,
    VF_LOG_WARN  = 1,
    VF_LOG_ERROR = 2,
    VF_LOG_FATAL = 3
} vf_log_level_t;

/* Install OS crash handler (SIGSEGV/SIGILL/SIGABRT on Linux, SEH on Windows) */
void vf_crash_handler_install(const char *log_path);

/* Emit a structured log entry with exact file, line, and function */
void vf_log_emit(vf_log_level_t level, const char *file, int line,
                 const char *func, const char *fmt, ...);

/* Retrieve last error string (for JNI / Java exception propagation) */
const char *vf_log_last_error(void);
void        vf_log_clear_error(void);

#define VF_LOGI(...) vf_log_emit(VF_LOG_INFO,  __FILE__, __LINE__, __func__, __VA_ARGS__)
#define VF_LOGW(...) vf_log_emit(VF_LOG_WARN,  __FILE__, __LINE__, __func__, __VA_ARGS__)
#define VF_LOGE(...) vf_log_emit(VF_LOG_ERROR, __FILE__, __LINE__, __func__, __VA_ARGS__)
#define VF_LOGF(...) vf_log_emit(VF_LOG_FATAL, __FILE__, __LINE__, __func__, __VA_ARGS__)

/* Fast invariant check: logs exact file:line and returns err_ret without crashing JVM unless fatal */
#define VF_CHECK(cond, err_ret, ...) \
    do { \
        if (!(cond)) { \
            vf_log_emit(VF_LOG_ERROR, __FILE__, __LINE__, __func__, __VA_ARGS__); \
            return (err_ret); \
        } \
    } while (0)

#ifdef __cplusplus
}
#endif

#endif /* VF_LOG_H */
