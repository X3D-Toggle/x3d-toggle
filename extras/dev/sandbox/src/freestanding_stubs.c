#include "error.h"
#include "x3d_libc_util.h"

const char *journal_strerror(int err) {
    return x3d_strerror(err);
}

void journal_error(error_code code, ...) {
    x3d_fd_printf(FILENO_STDERR, "[x3d-freestanding] error code=%d\n",
                  (int)code);
}

void journal_syslog(int prio, const char *summary, const char *ctx) {
    x3d_fd_printf(FILENO_STDERR, "[x3d-syslog:%d] %s: %s\n", prio,
                  (summary != NULL) ? summary : "",
                  (ctx != NULL) ? ctx : "");
}

int printf_vsn(char *buf, size_t size, const char *fmt, va_list args) {
    return x3d_vfmt(buf, size, fmt, args);
}
