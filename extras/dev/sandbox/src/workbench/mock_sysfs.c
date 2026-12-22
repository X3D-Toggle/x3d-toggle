#include "x3d_workbench.h"
#include "x3d_libc_util.h"

typedef struct mock_sysfs_impl {
    x3d_runtime_ctx_t ctx;
    const x3d_hw_profile_spec_t *spec;
    x3d_backend_t inner_linux;
    char root_dir[X3D_PATH_MAX];
    char current_mode[X3D_MODE_MAX_LEN];
    bool owns_root;
} mock_sysfs_impl_t;

static int join_path(char *dst,
                     size_t dst_size,
                     const char *base,
                     const char *rel) {
    size_t base_len;
    size_t rel_len;
    size_t pos = 0U;

    if (dst == NULL || dst_size == 0U || base == NULL || rel == NULL) {
        return -EINVAL;
    }

    base_len = strlen(base);
    while (base_len > 0U && base[base_len - 1U] == '/') {
        base_len--;
    }
    while (*rel == '/') {
        rel++;
    }
    rel_len = strlen(rel);

    if (base_len + 1U + rel_len >= dst_size) {
        return -ENAMETOOLONG;
    }
    if (base_len > 0U) {
        memcpy(dst + pos, base, base_len);
        pos += base_len;
        dst[pos++] = '/';
    }
    memcpy(dst + pos, rel, rel_len);
    pos += rel_len;
    dst[pos] = '\0';
    return 0;
}

static int mkdir_p(const char *path) {
    char tmp[X3D_PATH_MAX];
    size_t len;

    if (path == NULL || path[0] == '\0') {
        return -EINVAL;
    }
    len = strlen(path);
    if (len >= sizeof(tmp)) {
        return -ENAMETOOLONG;
    }
    memcpy(tmp, path, len + 1U);

    for (char *p = tmp + 1; *p != '\0'; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
                return -errno;
            }
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
        return -errno;
    }
    return 0;
}

static int mkdir_parent_of(const char *file_path) {
    char parent[X3D_PATH_MAX];
    const char *slash;
    size_t len;

    if (file_path == NULL) {
        return -EINVAL;
    }
    slash = strrchr(file_path, '/');
    if (slash == NULL || slash == file_path) {
        return 0;
    }
    len = (size_t)(slash - file_path);
    if (len >= sizeof(parent)) {
        return -ENAMETOOLONG;
    }
    memcpy(parent, file_path, len);
    parent[len] = '\0';
    return mkdir_p(parent);
}

static int write_text_file(const char *path, const char *content) {
    int rc;
    int fd;
    size_t len;

    rc = mkdir_parent_of(path);
    if (rc != 0) {
        return rc;
    }

    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        return -errno;
    }

    len = strlen(content);
    x3d_write_all(fd, content, len);
    if (close(fd) != 0) {
        return -errno;
    }
    return 0;
}

static void rm_rf_path(const char *path);

static int rm_rf_child_cb(const char *name, void *userdata) {
    const char *parent = (const char *)userdata;
    char child[X3D_PATH_MAX];

    if (join_path(child, sizeof(child), parent, name) == 0) {
        rm_rf_path(child);
    }
    return 0;
}

static void rm_rf_path(const char *path) {
    struct stat st;

    if (path == NULL || path[0] == '\0' || lstat(path, &st) != 0) {
        return;
    }
    if (S_ISDIR(st.st_mode)) {
        (void)x3d_scan_dir(path, rm_rf_child_cb, (void *)path);
        (void)rmdir(path);
    } else {
        (void)unlink(path);
    }
}

static int populate_proc_files(const x3d_runtime_ctx_t *bound_ctx,
                               const x3d_hw_profile_spec_t *spec) {
    int fd;
    int rc;
    char line[512];

    rc = mkdir_parent_of(bound_ctx->proc_stat_path);
    if (rc != 0) {
        return rc;
    }
    fd = open(bound_ctx->proc_stat_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        return -errno;
    }
    x3d_fd_printf(fd, "cpu  24500 120 8400 192000 310 0 180 0 0 0\n");
    for (uint32_t cpu = 0U; cpu < spec->logical_cpus; ++cpu) {
        int n = x3d_fmt(line, sizeof(line), "cpu%u %u 4 %u %u 10 0 6 0 0 0\n",
                        cpu, 750U + cpu * 11U, 250U + cpu * 3U,
                        6000U + cpu * 17U);
        if (n > 0) {
            x3d_write_all(fd, line, (size_t)n);
        }
    }
    if (close(fd) != 0) {
        return -errno;
    }

    rc = mkdir_parent_of(bound_ctx->proc_cpuinfo_path);
    if (rc != 0) {
        return rc;
    }
    fd = open(bound_ctx->proc_cpuinfo_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        return -errno;
    }
    for (uint32_t cpu = 0U; cpu < spec->logical_cpus; ++cpu) {
        uint32_t phys_core = cpu % spec->physical_cores;
        int n = x3d_fmt(line, sizeof(line),
                        "processor\t: %u\n"
                        "vendor_id\t: AuthenticAMD\n"
                        "cpu family\t: %u\n"
                        "model\t\t: %u\n"
                        "model name\t: %s\n"
                        "siblings\t: %u\n"
                        "core id\t\t: %u\n"
                        "cpu cores\t: %u\n"
                        "cache size\t: 1024 KB\n\n",
                        cpu, spec->cpu_family, spec->cpu_model,
                        spec->model_name, spec->logical_cpus, phys_core,
                        spec->physical_cores);
        if (n > 0) {
            size_t len =
                ((size_t)n < sizeof(line)) ? (size_t)n : (sizeof(line) - 1U);
            x3d_write_all(fd, line, len);
        }
    }
    if (close(fd) != 0) {
        return -errno;
    }

    return 0;
}

static int populate_fixture_tree(const x3d_runtime_ctx_t *bound_ctx,
                                 const x3d_hw_profile_spec_t *spec,
                                 uint32_t fault_mask) {
    uint32_t cores_per_ccd;
    char pkg_list[32];
    int rc;

    if (spec->ccd_count == 0U || spec->physical_cores == 0U ||
        spec->logical_cpus == 0U) {
        return -EINVAL;
    }
    cores_per_ccd = spec->physical_cores / spec->ccd_count;
    if (cores_per_ccd == 0U) {
        return -EINVAL;
    }

    if (spec->has_vcache_driver &&
        (fault_mask & X3D_FAULT_DRIVER_MISSING) == 0U) {
        rc = write_text_file(bound_ctx->vcache_mode_path, "frequency\n");
        if (rc != 0) {
            return rc;
        }
    }

    (void)x3d_fmt(pkg_list, sizeof(pkg_list), "0-%u\n",
                  spec->logical_cpus - 1U);

    for (uint32_t cpu = 0U; cpu < spec->logical_cpus; ++cpu) {
        uint32_t phys_core = cpu % spec->physical_cores;
        uint32_t smt_sib = (cpu < spec->physical_cores)
                               ? (cpu + spec->physical_cores)
                               : (cpu - spec->physical_cores);
        uint32_t lo = (cpu < smt_sib) ? cpu : smt_sib;
        uint32_t hi = (cpu < smt_sib) ? smt_sib : cpu;
        uint32_t ccd = phys_core / cores_per_ccd;
        uint32_t l3_kb = (ccd < 2U) ? spec->ccd_l3_kb[ccd] : spec->ccd_l3_kb[0];
        char cpu_seg[32];
        char cpu_dir[X3D_PATH_MAX];
        char file_path[X3D_PATH_MAX];
        char content[64];

        (void)x3d_fmt(cpu_seg, sizeof(cpu_seg), "cpu%u", cpu);
        rc = join_path(cpu_dir, sizeof(cpu_dir), bound_ctx->cpu_sysfs_dir,
                       cpu_seg);
        if (rc != 0) {
            return rc;
        }

        if (spec->logical_cpus > spec->physical_cores) {
            (void)x3d_fmt(content, sizeof(content), "%u,%u\n", lo, hi);
        } else {
            (void)x3d_fmt(content, sizeof(content), "%u\n", cpu);
        }
        rc = join_path(file_path, sizeof(file_path), cpu_dir,
                       "topology/core_cpus_list");
        if (rc != 0 || (rc = write_text_file(file_path, content)) != 0) {
            return rc;
        }

        rc = join_path(file_path, sizeof(file_path), cpu_dir,
                       "topology/package_cpus_list");
        if (rc != 0 || (rc = write_text_file(file_path, pkg_list)) != 0) {
            return rc;
        }

        rc = join_path(file_path, sizeof(file_path), cpu_dir,
                       "cache/index3/level");
        if (rc != 0 || (rc = write_text_file(file_path, "3\n")) != 0) {
            return rc;
        }

        (void)x3d_fmt(content, sizeof(content), "%uK\n", l3_kb);
        rc = join_path(file_path, sizeof(file_path), cpu_dir,
                       "cache/index3/size");
        if (rc != 0 || (rc = write_text_file(file_path, content)) != 0) {
            return rc;
        }

        if (spec->ccd_count == 1U) {
            (void)x3d_fmt(content, sizeof(content), "0-%u\n",
                          spec->logical_cpus - 1U);
        } else if (ccd == 0U) {
            (void)x3d_fmt(content, sizeof(content), "0-%u,%u-%u\n",
                          cores_per_ccd - 1U, spec->physical_cores,
                          spec->physical_cores + cores_per_ccd - 1U);
        } else {
            (void)x3d_fmt(content, sizeof(content), "%u-%u,%u-%u\n",
                          cores_per_ccd, spec->physical_cores - 1U,
                          spec->physical_cores + cores_per_ccd,
                          spec->logical_cpus - 1U);
        }
        rc = join_path(file_path, sizeof(file_path), cpu_dir,
                       "cache/index3/shared_cpu_list");
        if (rc != 0 || (rc = write_text_file(file_path, content)) != 0) {
            return rc;
        }
    }

    return populate_proc_files(bound_ctx, spec);
}

static int mock_sysfs_read_mode(void *impl, char *buf, size_t buf_len) {
    mock_sysfs_impl_t *self = (mock_sysfs_impl_t *)impl;
    const char *sym_mode;
    size_t len;

    if (self == NULL || buf == NULL || buf_len < 2U) {
        return -EINVAL;
    }
    if ((self->ctx.fault_mask & X3D_FAULT_DRIVER_MISSING) != 0U) {
        return -ENOENT;
    }
    if (self->spec->has_vcache_driver) {
        return self->inner_linux.sysfs_ops->read_mode(
            self->inner_linux.sysfs_impl, buf, buf_len);
    }
    if (self->spec->is_symmetric_x3d) {
        sym_mode = (self->spec->ccd_count >= 2U) ? "dual-vcache" : "vcache";
        len = strlen(sym_mode);
        if (len >= buf_len) {
            return -ENAMETOOLONG;
        }
        memcpy(buf, sym_mode, len + 1U);
        return 0;
    }
    return -ENOENT;
}

static int mock_sysfs_write_mode(void *impl, const char *mode) {
    mock_sysfs_impl_t *self = (mock_sysfs_impl_t *)impl;
    x3d_vcache_mode_t parsed;
    int rc;

    if (self == NULL || mode == NULL) {
        return -EINVAL;
    }
    parsed = x3d_vcache_mode_parse(mode);
    if (parsed != X3D_MODE_FREQUENCY && parsed != X3D_MODE_CACHE) {
        return -EINVAL;
    }
    if ((self->ctx.fault_mask & X3D_FAULT_EPERM) != 0U) {
        return -EPERM;
    }
    if ((self->ctx.fault_mask & X3D_FAULT_DRIVER_MISSING) != 0U) {
        return -ENOENT;
    }
    if (!self->spec->has_vcache_driver) {
        return -EOPNOTSUPP;
    }

    rc = self->inner_linux.sysfs_ops->write_mode(self->inner_linux.sysfs_impl,
                                                 mode);
    if (rc == 0) {
        size_t len = strlen(mode);
        if (len < sizeof(self->current_mode)) {
            memcpy(self->current_mode, mode, len + 1U);
        }
    }
    return rc;
}

static int mock_sysfs_read_topology(void *impl, x3d_topology_t *out_topo) {
    mock_sysfs_impl_t *self = (mock_sysfs_impl_t *)impl;

    if (self == NULL || out_topo == NULL) {
        return -EINVAL;
    }
    return self->inner_linux.sysfs_ops->read_topology(
        self->inner_linux.sysfs_impl, out_topo);
}

static int mock_sysfs_read_ccd_mask(void *impl,
                                    uint32_t ccd_id,
                                    uint64_t mask_out[4]) {
    mock_sysfs_impl_t *self = (mock_sysfs_impl_t *)impl;

    if (self == NULL || mask_out == NULL) {
        return -EINVAL;
    }
    return self->inner_linux.sysfs_ops->read_ccd_mask(
        self->inner_linux.sysfs_impl, ccd_id, mask_out);
}

static void mock_sysfs_destroy(void *impl) {
    mock_sysfs_impl_t *self = (mock_sysfs_impl_t *)impl;

    if (self == NULL) {
        return;
    }
    x3d_backend_destroy(&self->inner_linux);
    if (self->owns_root && self->root_dir[0] != '\0') {
        rm_rf_path(self->root_dir);
    }
    x3d_free(self, sizeof(*self));
}

static const x3d_sysfs_ops_t kMockSysfsOps = {
    .read_mode = mock_sysfs_read_mode,
    .write_mode = mock_sysfs_write_mode,
    .read_topology = mock_sysfs_read_topology,
    .read_ccd_mask = mock_sysfs_read_ccd_mask,
    .destroy = mock_sysfs_destroy,
};

const char *x3d_mock_sysfs_root(const void *impl) {
    const mock_sysfs_impl_t *self = (const mock_sysfs_impl_t *)impl;
    return (self != NULL) ? self->root_dir : NULL;
}

int x3d_mock_sysfs_current_mode(const void *impl, char *buf, size_t buf_len) {
    const mock_sysfs_impl_t *self = (const mock_sysfs_impl_t *)impl;
    size_t len;

    if (self == NULL || buf == NULL || buf_len < 2U) {
        return -EINVAL;
    }
    len = strlen(self->current_mode);
    if (len >= buf_len) {
        return -ENAMETOOLONG;
    }
    memcpy(buf, self->current_mode, len + 1U);
    return 0;
}

int x3d_mock_sysfs_create(const x3d_runtime_ctx_t *ctx,
                          const x3d_sysfs_ops_t **ops_out,
                          void **impl_out,
                          x3d_runtime_ctx_t *bound_ctx_out) {
    mock_sysfs_impl_t *self;
    x3d_runtime_ctx_t bound_ctx;
    x3d_runtime_ctx_t inner_ctx;
    const x3d_hw_profile_spec_t *spec;
    int rc;

    if (ctx == NULL || ops_out == NULL || impl_out == NULL) {
        return -EINVAL;
    }
    spec = x3d_hw_profile_get(ctx->workbench_profile);
    if (spec == NULL) {
        return -EINVAL;
    }

    self = (mock_sysfs_impl_t *)x3d_zalloc(sizeof(*self));
    if (self == NULL) {
        return -ENOMEM;
    }
    self->spec = spec;

    if (ctx->sysroot_overridden && ctx->sysroot[0] != '\0') {
        size_t len = strlen(ctx->sysroot);
        if (len >= sizeof(self->root_dir)) {
            x3d_free(self, sizeof(*self));
            return -ENAMETOOLONG;
        }
        memcpy(self->root_dir, ctx->sysroot, len + 1U);
        self->owns_root = false;
        rc = mkdir_p(self->root_dir);
        if (rc != 0) {
            x3d_free(self, sizeof(*self));
            return rc;
        }
    } else {
        char tpl[] = "/tmp/x3d-workbench-XXXXXX";
        rc = x3d_mkdtemp(tpl);
        if (rc != 0) {
            x3d_free(self, sizeof(*self));
            return rc;
        }
        memcpy(self->root_dir, tpl, strlen(tpl) + 1U);
        self->owns_root = true;
    }

    bound_ctx = *ctx;
    rc = x3d_runtime_ctx_rebind_sysroot(&bound_ctx, self->root_dir);
    if (rc != 0) {
        mock_sysfs_destroy(self);
        return rc;
    }

    rc = populate_fixture_tree(&bound_ctx, spec, ctx->fault_mask);
    if (rc != 0) {
        mock_sysfs_destroy(self);
        return rc;
    }

    rc = x3d_runtime_ctx_rebind_sysroot(&bound_ctx, self->root_dir);
    if (rc != 0) {
        mock_sysfs_destroy(self);
        return rc;
    }

    self->ctx = bound_ctx;

    if ((ctx->fault_mask & X3D_FAULT_DRIVER_MISSING) != 0U) {
        (void)x3d_fmt(self->current_mode, sizeof(self->current_mode), "%s",
                      "unknown");
    } else if (spec->has_vcache_driver) {
        (void)x3d_fmt(self->current_mode, sizeof(self->current_mode), "%s",
                      "frequency");
    } else if (spec->is_symmetric_x3d) {
        (void)x3d_fmt(self->current_mode, sizeof(self->current_mode), "%s",
                      (spec->ccd_count >= 2U) ? "dual-vcache" : "vcache");
    } else {
        (void)x3d_fmt(self->current_mode, sizeof(self->current_mode), "%s",
                      "unsupported");
    }

    inner_ctx = bound_ctx;
    inner_ctx.mode = X3D_ENV_ISOLATED;
    inner_ctx.allow_hw_write = true;
    rc = x3d_backend_bind_linux(&inner_ctx, &self->inner_linux);
    if (rc != 0) {
        mock_sysfs_destroy(self);
        return rc;
    }

    if (bound_ctx_out != NULL) {
        *bound_ctx_out = bound_ctx;
    }
    *ops_out = &kMockSysfsOps;
    *impl_out = self;
    return 0;
}
