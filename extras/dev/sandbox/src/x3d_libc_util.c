#include "x3d_libc_util.h"

static void fmt_put(char *dst, size_t size, size_t *pos, char ch) {
    if (dst != NULL && size > 0U && *pos + 1U < size) {
        dst[*pos] = ch;
    }
    *pos += 1U;
}

static void fmt_emit_str(char *dst,
                         size_t size,
                         size_t *pos,
                         const char *s,
                         size_t width,
                         bool left_align,
                         char pad_ch) {
    const char *str = (s != NULL) ? s : "(null)";
    size_t len = strlen(str);
    size_t pad = (width > len) ? (width - len) : 0U;

    if (!left_align) {
        for (size_t i = 0U; i < pad; ++i) {
            fmt_put(dst, size, pos, pad_ch);
        }
    }
    for (size_t i = 0U; i < len; ++i) {
        fmt_put(dst, size, pos, str[i]);
    }
    if (left_align) {
        for (size_t i = 0U; i < pad; ++i) {
            fmt_put(dst, size, pos, ' ');
        }
    }
}

static void fmt_emit_uint(char *dst,
                          size_t size,
                          size_t *pos,
                          unsigned long long val,
                          unsigned int base,
                          bool upper,
                          size_t width,
                          bool left_align,
                          char pad_ch,
                          bool neg) {
    static const char kLower[] = "0123456789abcdef";
    static const char kUpper[] = "0123456789ABCDEF";
    const char *digits = upper ? kUpper : kLower;
    char rev[32];
    size_t n = 0U;
    size_t total_len;
    size_t pad;

    if (val == 0ULL) {
        rev[n++] = '0';
    } else {
        while (val != 0ULL && n < sizeof(rev)) {
            rev[n++] = digits[val % base];
            val /= base;
        }
    }

    total_len = n + (neg ? 1U : 0U);
    pad = (width > total_len) ? (width - total_len) : 0U;

    if (!left_align && pad_ch == ' ') {
        for (size_t i = 0U; i < pad; ++i) {
            fmt_put(dst, size, pos, ' ');
        }
    }
    if (neg) {
        fmt_put(dst, size, pos, '-');
    }
    if (!left_align && pad_ch == '0') {
        for (size_t i = 0U; i < pad; ++i) {
            fmt_put(dst, size, pos, '0');
        }
    }
    while (n > 0U) {
        fmt_put(dst, size, pos, rev[--n]);
    }
    if (left_align) {
        for (size_t i = 0U; i < pad; ++i) {
            fmt_put(dst, size, pos, ' ');
        }
    }
}

int x3d_vfmt(char *dst, size_t size, const char *fmt, va_list ap) {
    size_t pos = 0U;
    const char *p = (fmt != NULL) ? fmt : "";

    while (*p != '\0') {
        if (*p != '%') {
            fmt_put(dst, size, &pos, *p++);
            continue;
        }
        p++;
        if (*p == '%') {
            fmt_put(dst, size, &pos, '%');
            p++;
            continue;
        }

        bool left_align = false;
        char pad_ch = ' ';
        size_t width = 0U;
        int long_cnt = 0;

        while (*p == '-' || *p == '0') {
            if (*p == '-') {
                left_align = true;
            } else if (*p == '0' && !left_align) {
                pad_ch = '0';
            }
            p++;
        }
        while (isdigit((unsigned char)*p)) {
            width = width * 10U + (size_t)(*p - '0');
            p++;
        }
        while (*p == 'l') {
            long_cnt++;
            p++;
        }

        if (*p == 's') {
            const char *s = va_arg(ap, const char *);
            fmt_emit_str(dst, size, &pos, s, width, left_align, ' ');
            p++;
        } else if (*p == 'c') {
            char ch = (char)va_arg(ap, int);
            char tmp[2];
            tmp[0] = ch;
            tmp[1] = '\0';
            fmt_emit_str(dst, size, &pos, tmp, width, left_align, ' ');
            p++;
        } else if (*p == 'd' || *p == 'i') {
            long long sval;
            unsigned long long uval;
            bool neg = false;
            if (long_cnt >= 2) {
                sval = va_arg(ap, long long);
            } else if (long_cnt == 1) {
                sval = (long long)va_arg(ap, long);
            } else {
                sval = (long long)va_arg(ap, int);
            }
            if (sval < 0) {
                neg = true;
                uval = (unsigned long long)(-(sval + 1)) + 1ULL;
            } else {
                uval = (unsigned long long)sval;
            }
            fmt_emit_uint(dst, size, &pos, uval, 10U, false, width, left_align,
                          pad_ch, neg);
            p++;
        } else if (*p == 'u' || *p == 'x' || *p == 'X') {
            unsigned long long uval;
            unsigned int base = (*p == 'u') ? 10U : 16U;
            bool upper = (*p == 'X');
            if (long_cnt >= 2) {
                uval = va_arg(ap, unsigned long long);
            } else if (long_cnt == 1) {
                uval = (unsigned long long)va_arg(ap, unsigned long);
            } else {
                uval = (unsigned long long)va_arg(ap, unsigned int);
            }
            fmt_emit_uint(dst, size, &pos, uval, base, upper, width, left_align,
                          pad_ch, false);
            p++;
        } else if (*p != '\0') {
            fmt_put(dst, size, &pos, *p++);
        }
    }

    if (dst != NULL && size > 0U) {
        size_t term = (pos < size) ? pos : (size - 1U);
        dst[term] = '\0';
    }
    return (int)pos;
}

int x3d_fmt(char *dst, size_t size, const char *fmt, ...) {
    va_list ap;
    int rc;

    va_start(ap, fmt);
    rc = x3d_vfmt(dst, size, fmt, ap);
    va_end(ap);
    return rc;
}

void x3d_write_all(int fd, const char *buf, size_t len) {
    size_t sent = 0U;

    while (sent < len) {
        ssize_t n = write(fd, buf + sent, len - sent);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (n == 0) {
            break;
        }
        sent += (size_t)n;
    }
}

void x3d_fd_printf(int fd, const char *fmt, ...) {
    char buf[2048];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = x3d_vfmt(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0) {
        size_t len = ((size_t)n < sizeof(buf)) ? (size_t)n : (sizeof(buf) - 1U);
        x3d_write_all(fd, buf, len);
    }
}

int x3d_scan_dir(const char *dir_path, x3d_dir_cb cb, void *userdata) {
    char dbuf[4096];
    int dfd;

    if (dir_path == NULL || cb == NULL) {
        return -EINVAL;
    }

    dfd = open(dir_path, O_RDONLY | O_CLOEXEC);
    if (dfd < 0) {
        return -errno;
    }

    while (true) {
        int nread = libc_getdents64((unsigned int)dfd,
                                    (struct linux_dirent64 *)dbuf,
                                    (unsigned int)sizeof(dbuf));
        if (nread < 0) {
            int saved = errno;
            close(dfd);
            return -saved;
        }
        if (nread == 0) {
            break;
        }
        for (int bpos = 0; bpos < nread;) {
            const struct linux_dirent64 *d =
                (const struct linux_dirent64 *)(dbuf + bpos);
            if (d->d_reclen == 0U) {
                break;
            }
            if (strcmp(d->d_name, ".") != 0 && strcmp(d->d_name, "..") != 0) {
                int stop = cb(d->d_name, userdata);
                if (stop != 0) {
                    close(dfd);
                    return stop;
                }
            }
            bpos += (int)d->d_reclen;
        }
    }

    close(dfd);
    return 0;
}

int x3d_mkdtemp(char *tmpl) {
    static const char kAlpha[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    static uint64_t s_counter = 0ULL;
    size_t len;
    struct timespec ts;
    uint64_t seed;

    if (tmpl == NULL) {
        return -EINVAL;
    }
    len = strlen(tmpl);
    if (len < 6U || strcmp(tmpl + len - 6U, "XXXXXX") != 0) {
        return -EINVAL;
    }

    memset(&ts, 0, sizeof(ts));
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    seed = ((uint64_t)ts.tv_nsec ^ ((uint64_t)ts.tv_sec << 21) ^
            ((uint64_t)getpid() << 32) ^ (++s_counter * 2654435761ULL));

    for (unsigned int attempt = 0U; attempt < 256U; ++attempt) {
        uint64_t x = seed + (uint64_t)attempt * 0x9e3779b97f4a7c15ULL;
        for (size_t i = 0U; i < 6U; ++i) {
            x ^= (x >> 12);
            x ^= (x << 25);
            x ^= (x >> 27);
            tmpl[len - 6U + i] = kAlpha[(x * 0x2545F4914F6CDD1DULL) % 62U];
        }
        if (mkdir(tmpl, 0700) == 0) {
            return 0;
        }
        if (errno != EEXIST) {
            return -errno;
        }
    }
    return -EEXIST;
}

static int normalize_path_buf(const char *in, char *out, size_t out_size) {
    const char *p = in;
    size_t out_len = 0U;
    bool is_abs;

    if (in == NULL || out == NULL || out_size < 2U) {
        return -EINVAL;
    }
    is_abs = (in[0] == '/');
    if (is_abs) {
        out[out_len++] = '/';
        out[out_len] = '\0';
        while (*p == '/') {
            p++;
        }
    } else {
        out[0] = '\0';
    }

    while (*p != '\0') {
        const char *seg_start = p;
        size_t seg_len = 0U;

        while (*p != '\0' && *p != '/') {
            p++;
            seg_len++;
        }
        while (*p == '/') {
            p++;
        }

        if (seg_len == 0U || (seg_len == 1U && seg_start[0] == '.')) {
            continue;
        }
        if (seg_len == 2U && seg_start[0] == '.' && seg_start[1] == '.') {
            if (is_abs) {
                if (out_len > 1U) {
                    while (out_len > 1U && out[out_len - 1U] != '/') {
                        out_len--;
                    }
                    if (out_len > 1U && out[out_len - 1U] == '/') {
                        out_len--;
                    }
                    out[out_len] = '\0';
                }
            }
            continue;
        }

        if (out_len > 0U && out[out_len - 1U] != '/') {
            if (out_len + 1U >= out_size) {
                return -ENAMETOOLONG;
            }
            out[out_len++] = '/';
        }
        if (out_len + seg_len >= out_size) {
            return -ENAMETOOLONG;
        }
        memcpy(out + out_len, seg_start, seg_len);
        out_len += seg_len;
        out[out_len] = '\0';
    }

    if (out_len == 0U) {
        out[0] = is_abs ? '/' : '.';
        out[1] = '\0';
    }
    return 0;
}

int x3d_resolve_path(const char *path, char *out, size_t out_size) {
    char cur[PATH_MAX];
    char next[PATH_MAX];
    int rc;

    if (path == NULL || path[0] == '\0' || out == NULL || out_size < 2U) {
        return -EINVAL;
    }
    rc = normalize_path_buf(path, cur, sizeof(cur));
    if (rc != 0) {
        return rc;
    }

    for (unsigned int hops = 0U; hops < 16U; ++hops) {
        struct stat st;
        char link_buf[PATH_MAX];
        ssize_t n;

        if (lstat(cur, &st) != 0) {
            break;
        }
        if (!S_ISLNK(st.st_mode)) {
            break;
        }
        n = readlink(cur, link_buf, sizeof(link_buf) - 1U);
        if (n <= 0) {
            break;
        }
        link_buf[n] = '\0';

        if (link_buf[0] == '/') {
            rc = normalize_path_buf(link_buf, next, sizeof(next));
        } else {
            const char *slash = strrchr(cur, '/');
            char combined[PATH_MAX];
            size_t dir_len =
                (slash != NULL) ? (size_t)(slash - cur) : 0U;
            size_t l_len = (size_t)n;
            if (dir_len + 1U + l_len >= sizeof(combined)) {
                return -ENAMETOOLONG;
            }
            if (dir_len > 0U) {
                memcpy(combined, cur, dir_len);
                combined[dir_len] = '/';
                memcpy(combined + dir_len + 1U, link_buf, l_len + 1U);
            } else if (cur[0] == '/') {
                combined[0] = '/';
                memcpy(combined + 1U, link_buf, l_len + 1U);
            } else {
                memcpy(combined, link_buf, l_len + 1U);
            }
            rc = normalize_path_buf(combined, next, sizeof(next));
        }
        if (rc != 0) {
            return rc;
        }
        memcpy(cur, next, strlen(next) + 1U);
    }

    {
        size_t clen = strlen(cur);
        if (clen >= out_size) {
            return -ENAMETOOLONG;
        }
        memcpy(out, cur, clen + 1U);
    }
    return 0;
}

const char *x3d_strerror(int errnum) {
    switch (errnum) {
    case 0:
        return "Success";
    case EPERM:
        return "Operation not permitted";
    case ENOENT:
        return "No such file or directory";
    case ESRCH:
        return "No such process";
    case EINTR:
        return "Interrupted system call";
    case EIO:
        return "Input/output error";
    case E2BIG:
        return "Argument list too long";
    case EAGAIN:
        return "Resource temporarily unavailable";
    case ENOMEM:
        return "Cannot allocate memory";
    case EACCES:
        return "Permission denied";
    case EEXIST:
        return "File exists";
    case ENODEV:
        return "No such device";
    case EINVAL:
        return "Invalid argument";
    case ENAMETOOLONG:
        return "File name too long";
    case ENOSYS:
        return "Function not implemented";
    case EOPNOTSUPP:
        return "Operation not supported";
    case EPIPE:
        return "Broken pipe";
    case ECONNREFUSED:
        return "Connection refused";
    case ETIMEDOUT:
        return "Connection timed out";
    default:
        return "System error";
    }
}

const void *x3d_memchr(const void *buf, int ch, size_t len) {
    const unsigned char *p = (const unsigned char *)buf;
    unsigned char target = (unsigned char)ch;

    for (size_t i = 0U; i < len; ++i) {
        if (p[i] == target) {
            return (const void *)(p + i);
        }
    }
    return NULL;
}

void *x3d_zalloc(size_t size) {
    if (size == 0U) {
        return NULL;
    }
#if defined(SYSTEM_LIBC_BUILD) || defined(GUI_BUILD)
    void *ptr = malloc(size);
    if (ptr != NULL) {
        memset(ptr, 0, size);
    }
    return ptr;
#else
    return libc_mmap_anon(size);
#endif
}

void x3d_free(void *ptr, size_t size) {
    if (ptr == NULL) {
        return;
    }
#if defined(SYSTEM_LIBC_BUILD) || defined(GUI_BUILD)
    (void)size;
    free(ptr);
#else
    (void)libc_munmap_anon(ptr, size);
#endif
}
