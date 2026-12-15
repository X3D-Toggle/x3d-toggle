#ifndef X3D_LIBC_UTIL_H
#define X3D_LIBC_UTIL_H

#include "libc.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef int (*x3d_dir_cb)(const char *name, void *userdata);

int x3d_vfmt(char *dst, size_t size, const char *fmt, va_list ap);
int x3d_fmt(char *dst, size_t size, const char *fmt, ...);

void x3d_write_all(int fd, const char *buf, size_t len);
void x3d_fd_printf(int fd, const char *fmt, ...);

int x3d_scan_dir(const char *dir_path, x3d_dir_cb cb, void *userdata);
int x3d_mkdtemp(char *tmpl);
int x3d_resolve_path(const char *path, char *out, size_t out_size);

const char *x3d_strerror(int errnum);
const void *x3d_memchr(const void *buf, int ch, size_t len);

void *x3d_zalloc(size_t size);
void x3d_free(void *ptr, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* X3D_LIBC_UTIL_H */
