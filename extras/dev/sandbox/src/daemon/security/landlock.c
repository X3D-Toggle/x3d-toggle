#include "security/landlock.h"
#include "x3d_libc_util.h"

static void set_err(char *err_buf, size_t err_size, const char *fmt, ...) {
    va_list ap;

    if (err_buf == NULL || err_size == 0U) {
        return;
    }
    va_start(ap, fmt);
    (void)x3d_vfmt(err_buf, err_size, fmt, ap);
    va_end(ap);
}

const char *x3d_landlock_status_name(x3d_landlock_status_t status) {
    switch (status) {
    case X3D_LANDLOCK_ENFORCED:
        return "enforced";
    case X3D_LANDLOCK_FALLBACK_UNSUPPORTED:
        return "fallback";
    case X3D_LANDLOCK_DISABLED_AT_BUILD:
        return "disabled";
    default:
        return "unknown";
    }
}

#ifdef X3D_ENABLE_LANDLOCK

static uint64_t handled_fs_for_abi(int abi) {
    uint64_t mask = 0ULL;

    if (abi >= 1) {
        mask |= LIBC_LANDLOCK_ACCESS_FS_EXECUTE |
                LIBC_LANDLOCK_ACCESS_FS_WRITE_FILE |
                LIBC_LANDLOCK_ACCESS_FS_READ_FILE |
                LIBC_LANDLOCK_ACCESS_FS_READ_DIR |
                LIBC_LANDLOCK_ACCESS_FS_REMOVE_DIR |
                LIBC_LANDLOCK_ACCESS_FS_REMOVE_FILE |
                LIBC_LANDLOCK_ACCESS_FS_MAKE_CHAR |
                LIBC_LANDLOCK_ACCESS_FS_MAKE_DIR |
                LIBC_LANDLOCK_ACCESS_FS_MAKE_REG |
                LIBC_LANDLOCK_ACCESS_FS_MAKE_SOCK |
                LIBC_LANDLOCK_ACCESS_FS_MAKE_FIFO |
                LIBC_LANDLOCK_ACCESS_FS_MAKE_BLOCK |
                LIBC_LANDLOCK_ACCESS_FS_MAKE_SYM;
    }
    if (abi >= 2) {
        mask |= LIBC_LANDLOCK_ACCESS_FS_REFER;
    }
    if (abi >= 3) {
        mask |= LIBC_LANDLOCK_ACCESS_FS_TRUNCATE;
    }
    if (abi >= 5) {
        mask |= LIBC_LANDLOCK_ACCESS_FS_IOCTL_DEV;
    }
    return mask;
}

static uint64_t file_only_fs_mask(uint64_t handled_fs) {
    uint64_t mask = LIBC_LANDLOCK_ACCESS_FS_EXECUTE |
                    LIBC_LANDLOCK_ACCESS_FS_WRITE_FILE |
                    LIBC_LANDLOCK_ACCESS_FS_READ_FILE |
                    LIBC_LANDLOCK_ACCESS_FS_TRUNCATE |
                    LIBC_LANDLOCK_ACCESS_FS_IOCTL_DEV;
    return mask & handled_fs;
}

static int add_path_rule(int ruleset_fd,
                         const char *path,
                         uint64_t requested_rights,
                         uint64_t file_mask,
                         char *err_buf,
                         size_t err_size) {
    struct libc_landlock_path_beneath_attr rule;
    struct stat st;
    uint64_t allowed = requested_rights;
    int fd;

    if (path == NULL || path[0] == '\0') {
        return 0;
    }

    fd = open(path, O_PATH | O_CLOEXEC);
    if (fd < 0) {
        if (errno == ENOENT) {
            return 0;
        }
        int saved = errno;
        set_err(err_buf, err_size, "landlock open(%s) failed: %s", path,
                x3d_strerror(saved));
        return -saved;
    }

    if (fstat(fd, &st) != 0) {
        int saved = errno;
        close(fd);
        set_err(err_buf, err_size, "landlock fstat(%s) failed: %s", path,
                x3d_strerror(saved));
        return -saved;
    }

    if (!S_ISDIR(st.st_mode)) {
        allowed &= file_mask;
    }
    if (allowed == 0ULL) {
        close(fd);
        return 0;
    }

    memset(&rule, 0, sizeof(rule));
    rule.allowed_access = allowed;
    rule.parent_fd = fd;

    if (libc_landlock_add_rule(ruleset_fd, LIBC_LANDLOCK_RULE_PATH_BENEATH,
                               &rule, 0U) != 0) {
        int saved = errno;
        close(fd);
        set_err(err_buf, err_size, "landlock_add_rule(%s) failed: %s", path,
                x3d_strerror(saved));
        return -saved;
    }

    close(fd);
    return 0;
}

int x3d_landlock_query_abi(void) {
    int abi = libc_landlock_create_ruleset(NULL, 0U,
                                           LIBC_LANDLOCK_CREATE_RULESET_VERSION);
    if (abi < 0) {
        return -errno;
    }
    return abi;
}

int x3d_landlock_apply(const x3d_runtime_ctx_t *ctx,
                       x3d_landlock_status_t *status_out,
                       int *abi_out,
                       char *err_buf,
                       size_t err_size) {
    struct libc_landlock_ruleset_attr attr;
    uint64_t handled_fs;
    uint64_t file_mask;
    uint64_t rw_rights;
    uint64_t ro_rights;
    int abi;
    int ruleset_fd;
    int rc;

    if (err_buf != NULL && err_size > 0U) {
        err_buf[0] = '\0';
    }
    if (ctx == NULL) {
        set_err(err_buf, err_size, "null runtime context");
        return -EINVAL;
    }
    if (abi_out != NULL) {
        *abi_out = 0;
    }

    abi = x3d_landlock_query_abi();
    if (abi < 0) {
        int err = -abi;
        if (err == ENOSYS || err == EOPNOTSUPP) {
            x3d_fd_printf(FILENO_STDERR,
                          "[x3d-isolated] warning: kernel Landlock unavailable "
                          "(%s); strict_lockdown=%d\n",
                          x3d_strerror(err), ctx->strict_lockdown ? 1 : 0);
            if (ctx->strict_lockdown) {
                set_err(err_buf, err_size,
                        "Landlock unavailable and --strict-lockdown is set");
                return -err;
            }
            if (status_out != NULL) {
                *status_out = X3D_LANDLOCK_FALLBACK_UNSUPPORTED;
            }
            return 0;
        }
        set_err(err_buf, err_size, "landlock ABI query failed: %s",
                x3d_strerror(err));
        return -err;
    }

    handled_fs = handled_fs_for_abi(abi);
    file_mask = file_only_fs_mask(handled_fs);
    rw_rights = handled_fs & ~LIBC_LANDLOCK_ACCESS_FS_EXECUTE;
    ro_rights = (LIBC_LANDLOCK_ACCESS_FS_READ_FILE |
                 LIBC_LANDLOCK_ACCESS_FS_READ_DIR) &
                handled_fs;

    memset(&attr, 0, sizeof(attr));
    attr.handled_access_fs = handled_fs;

    ruleset_fd = libc_landlock_create_ruleset(&attr, sizeof(attr), 0U);
    if (ruleset_fd < 0) {
        int saved = errno;
        set_err(err_buf, err_size, "landlock_create_ruleset failed: %s",
                x3d_strerror(saved));
        return -saved;
    }

    rc = add_path_rule(ruleset_fd, ctx->vcache_driver_dir, rw_rights, file_mask,
                       err_buf, err_size);
    if (rc == 0) {
        rc = add_path_rule(ruleset_fd, ctx->vcache_mode_path, rw_rights,
                           file_mask, err_buf, err_size);
    }
    if (rc == 0) {
        rc = add_path_rule(ruleset_fd, ctx->runtime_dir, rw_rights, file_mask,
                           err_buf, err_size);
    }

    if (rc == 0) {
        rc = add_path_rule(ruleset_fd, ctx->cpu_sysfs_dir, ro_rights, file_mask,
                           err_buf, err_size);
    }
    if (rc == 0) {
        rc = add_path_rule(ruleset_fd, ctx->proc_stat_path, ro_rights,
                           file_mask, err_buf, err_size);
    }
    if (rc == 0) {
        rc = add_path_rule(ruleset_fd, ctx->proc_cpuinfo_path, ro_rights,
                           file_mask, err_buf, err_size);
    }

    if (rc != 0) {
        close(ruleset_fd);
        return rc;
    }

    if (prctl(PR_SET_NO_NEW_PRIVS, 1UL, 0UL, 0UL, 0UL) != 0) {
        int saved = errno;
        close(ruleset_fd);
        set_err(err_buf, err_size, "prctl(PR_SET_NO_NEW_PRIVS) failed: %s",
                x3d_strerror(saved));
        return -saved;
    }

    if (libc_landlock_restrict_self(ruleset_fd, 0U) != 0) {
        int saved = errno;
        close(ruleset_fd);
        set_err(err_buf, err_size, "landlock_restrict_self failed: %s",
                x3d_strerror(saved));
        return -saved;
    }

    close(ruleset_fd);
    if (status_out != NULL) {
        *status_out = X3D_LANDLOCK_ENFORCED;
    }
    if (abi_out != NULL) {
        *abi_out = abi;
    }
    return 0;
}

#else /* !X3D_ENABLE_LANDLOCK */

int x3d_landlock_query_abi(void) {
    return -ENOTSUP;
}

int x3d_landlock_apply(const x3d_runtime_ctx_t *ctx,
                       x3d_landlock_status_t *status_out,
                       int *abi_out,
                       char *err_buf,
                       size_t err_size) {
    if (err_buf != NULL && err_size > 0U) {
        err_buf[0] = '\0';
    }
    if (abi_out != NULL) {
        *abi_out = 0;
    }
    if (ctx == NULL) {
        set_err(err_buf, err_size, "null runtime context");
        return -EINVAL;
    }
    if (ctx->strict_lockdown) {
        set_err(err_buf, err_size,
                "Landlock disabled at build time and --strict-lockdown is set");
        return -ENOTSUP;
    }
    if (status_out != NULL) {
        *status_out = X3D_LANDLOCK_DISABLED_AT_BUILD;
    }
    return 0;
}

#endif /* X3D_ENABLE_LANDLOCK */
