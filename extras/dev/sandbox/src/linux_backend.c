#include "x3d_backend.h"
#include "x3d_libc_util.h"
#ifdef X3D_ENABLE_WORKBENCH
#include "x3d_workbench.h"
#endif

#define X3D_EBPF_MAP_SLOTS 64U

typedef struct linux_sysfs_impl {
    x3d_runtime_ctx_t ctx;
    bool telemetry_only;
    bool has_intercepted_mode;
    char intercepted_mode[X3D_MODE_MAX_LEN];
    uint64_t intercepted_write_count;
    bool topo_cached;
    uint32_t ccd_count;
    uint64_t ccd_masks[X3D_MAX_CCDS][4];
} linux_sysfs_impl_t;

typedef struct linux_ebpf_impl {
    x3d_runtime_ctx_t ctx;
    bool initialized;
    bool attached;
    uint64_t prev_total_jiffies;
    uint64_t prev_idle_jiffies;
    uint64_t map_values[X3D_EBPF_MAP_SLOTS];
} linux_ebpf_impl_t;

static x3d_backend_factory_fn g_workbench_factory = NULL;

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

static int read_small_file(const char *path, char *buf, size_t buf_len) {
    int fd;
    size_t total = 0U;

    if (path == NULL || buf == NULL || buf_len < 2U) {
        return -EINVAL;
    }

    fd = open(path, O_RDONLY);
    if (fd < 0) {
        return -errno;
    }

    while (total + 1U < buf_len) {
        ssize_t n = read(fd, buf + total, buf_len - 1U - total);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            int saved = errno;
            close(fd);
            return -saved;
        }
        if (n == 0) {
            break;
        }
        total += (size_t)n;
    }
    close(fd);

    buf[total] = '\0';
    while (total > 0U && isspace((unsigned char)buf[total - 1U])) {
        buf[--total] = '\0';
    }
    return 0;
}

static void parse_cpuinfo_model_name(const char *path,
                                     char *out,
                                     size_t out_size) {
    char buf[4096];
    const char *p;

    if (path == NULL || out == NULL || out_size == 0U) {
        return;
    }
    out[0] = '\0';

    if (read_small_file(path, buf, sizeof(buf)) != 0) {
        return;
    }

    p = buf;
    while (*p != '\0') {
        const char *nl = strchr(p, '\n');
        size_t line_len = (nl != NULL) ? (size_t)(nl - p) : strlen(p);
        if (line_len >= 10U && strncmp(p, "model name", 10U) == 0) {
            const char *colon =
                (const char *)x3d_memchr(p, ':', line_len);
            if (colon != NULL) {
                const char *start = colon + 1;
                const char *end = p + line_len;
                size_t len;
                while (start < end && (*start == ' ' || *start == '\t')) {
                    start++;
                }
                while (end > start && isspace((unsigned char)end[-1])) {
                    end--;
                }
                len = (size_t)(end - start);
                if (len >= out_size) {
                    len = out_size - 1U;
                }
                memcpy(out, start, len);
                out[len] = '\0';
                return;
            }
        }
        if (nl == NULL) {
            break;
        }
        p = nl + 1;
    }
}

static bool cpumask_equal(const uint64_t a[4], const uint64_t b[4]) {
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
}

static bool cpumask_empty(const uint64_t mask[4]) {
    return (mask[0] | mask[1] | mask[2] | mask[3]) == 0ULL;
}

static uint32_t cpumask_popcount(const uint64_t mask[4]) {
    uint32_t count = 0U;

    for (size_t w = 0U; w < 4U; ++w) {
        uint64_t v = mask[w];
        while (v != 0ULL) {
            v &= (v - 1ULL);
            count++;
        }
    }
    return count;
}

static int parse_cpu_list(const char *str,
                          uint64_t mask_out[4],
                          uint32_t *min_cpu_out) {
    const char *p = str;
    uint32_t min_cpu = X3D_MAX_CPUS;
    bool any = false;

    if (str == NULL || mask_out == NULL) {
        return -EINVAL;
    }
    memset(mask_out, 0, sizeof(uint64_t) * 4U);

    while (*p != '\0') {
        char *end = NULL;
        unsigned long long lo;
        unsigned long long hi;

        while (*p == ' ' || *p == '\t' || *p == ',') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        if (!isdigit((unsigned char)*p)) {
            return -EINVAL;
        }
        lo = strtoull(p, &end, 10);
        if (end == p) {
            return -EINVAL;
        }
        hi = lo;
        p = end;
        if (*p == '-') {
            p++;
            if (!isdigit((unsigned char)*p)) {
                return -EINVAL;
            }
            hi = strtoull(p, &end, 10);
            if (end == p || hi < lo) {
                return -EINVAL;
            }
            p = end;
        }
        for (unsigned long long cpu = lo; cpu <= hi; ++cpu) {
            if (cpu < X3D_MAX_CPUS) {
                x3d_cpumask_set(mask_out, (uint32_t)cpu);
                if ((uint32_t)cpu < min_cpu) {
                    min_cpu = (uint32_t)cpu;
                }
                any = true;
            }
        }
        if (*p == ',') {
            p++;
        }
    }

    if (!any) {
        return -EINVAL;
    }
    if (min_cpu_out != NULL) {
        *min_cpu_out = min_cpu;
    }
    return 0;
}

static uint32_t parse_cache_size_kb(const char *str) {
    char *end = NULL;
    unsigned long long val;

    if (str == NULL || !isdigit((unsigned char)str[0])) {
        return 0U;
    }
    val = strtoull(str, &end, 10);
    if (end == str) {
        return 0U;
    }
    if (*end == 'K' || *end == 'k') {
        return (uint32_t)val;
    }
    if (*end == 'M' || *end == 'm') {
        return (uint32_t)(val * 1024ULL);
    }
    if (*end == 'G' || *end == 'g') {
        return (uint32_t)(val * 1024ULL * 1024ULL);
    }
    return (uint32_t)(val / 1024ULL);
}

static bool parse_cpu_dir_name(const char *name, uint32_t *cpu_id_out) {
    unsigned long long val;
    const char *p;

    if (name == NULL || strncmp(name, "cpu", 3U) != 0) {
        return false;
    }
    p = name + 3;
    if (*p == '\0') {
        return false;
    }
    for (const char *q = p; *q != '\0'; ++q) {
        if (!isdigit((unsigned char)*q)) {
            return false;
        }
    }
    val = strtoull(p, NULL, 10);
    if (val >= X3D_MAX_CPUS) {
        return false;
    }
    *cpu_id_out = (uint32_t)val;
    return true;
}

typedef struct cpu_collect_state {
    uint32_t cpu_ids[X3D_MAX_CPUS];
    uint32_t count;
} cpu_collect_state_t;

static int collect_cpu_dir_cb(const char *name, void *userdata) {
    cpu_collect_state_t *st = (cpu_collect_state_t *)userdata;
    uint32_t cid = 0U;

    if (parse_cpu_dir_name(name, &cid) && st->count < X3D_MAX_CPUS) {
        st->cpu_ids[st->count++] = cid;
    }
    return 0;
}

static int linux_read_mode(void *impl, char *buf, size_t buf_len) {
    linux_sysfs_impl_t *self = (linux_sysfs_impl_t *)impl;

    if (self == NULL || buf == NULL || buf_len < 2U) {
        return -EINVAL;
    }
    return read_small_file(self->ctx.vcache_mode_path, buf, buf_len);
}

static int linux_write_mode(void *impl, const char *mode) {
    linux_sysfs_impl_t *self = (linux_sysfs_impl_t *)impl;
    x3d_vcache_mode_t parsed;
    size_t len;
    int fd;
    size_t written = 0U;

    if (self == NULL || mode == NULL) {
        return -EINVAL;
    }
    parsed = x3d_vcache_mode_parse(mode);
    if (parsed != X3D_MODE_FREQUENCY && parsed != X3D_MODE_CACHE) {
        return -EINVAL;
    }

    if (self->telemetry_only) {
        len = strlen(mode);
        if (len >= sizeof(self->intercepted_mode)) {
            return -EINVAL;
        }
        memcpy(self->intercepted_mode, mode, len + 1U);
        self->has_intercepted_mode = true;
        self->intercepted_write_count++;
        x3d_fd_printf(
            FILENO_STDERR,
            "[x3d-immutable] telemetry-only: intercepted write_mode(\"%s\") "
            "for %s (no kernel state mutated)\n",
            mode, self->ctx.vcache_mode_path);
        return 0;
    }

    fd = open(self->ctx.vcache_mode_path, O_WRONLY | O_TRUNC);
    if (fd < 0 && errno == EINVAL) {
        fd = open(self->ctx.vcache_mode_path, O_WRONLY);
    }
    if (fd < 0) {
        return -errno;
    }

    len = strlen(mode);
    while (written < len) {
        ssize_t n = write(fd, mode + written, len - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            int saved = errno;
            close(fd);
            return -saved;
        }
        written += (size_t)n;
    }

    if (close(fd) != 0) {
        return -errno;
    }
    return 0;
}

static int linux_read_topology(void *impl, x3d_topology_t *out_topo) {
    linux_sysfs_impl_t *self = (linux_sysfs_impl_t *)impl;
    cpu_collect_state_t collected;
    uint64_t core_seen_mask[4] = {0ULL, 0ULL, 0ULL, 0ULL};
    uint64_t ccd_masks[X3D_MAX_CCDS][4];
    uint32_t ccd_l3_kb[X3D_MAX_CCDS];
    uint32_t ccd_count = 0U;
    uint32_t vcache_ccd_bits = 0U;
    int scan_rc;

    if (self == NULL || out_topo == NULL) {
        return -EINVAL;
    }

    memset(out_topo, 0, sizeof(*out_topo));
    memset(&collected, 0, sizeof(collected));
    memset(ccd_masks, 0, sizeof(ccd_masks));
    memset(ccd_l3_kb, 0, sizeof(ccd_l3_kb));

    out_topo->has_vcache_driver = (access(self->ctx.vcache_mode_path, F_OK) == 0);
    parse_cpuinfo_model_name(self->ctx.proc_cpuinfo_path,
                             out_topo->cpu_model_name,
                             sizeof(out_topo->cpu_model_name));

    scan_rc = x3d_scan_dir(self->ctx.cpu_sysfs_dir, collect_cpu_dir_cb,
                           &collected);
    if (scan_rc < 0) {
        return scan_rc;
    }

    for (uint32_t i = 1U; i < collected.count; ++i) {
        uint32_t key = collected.cpu_ids[i];
        uint32_t j = i;
        while (j > 0U && collected.cpu_ids[j - 1U] > key) {
            collected.cpu_ids[j] = collected.cpu_ids[j - 1U];
            j--;
        }
        collected.cpu_ids[j] = key;
    }

    for (uint32_t i = 0U; i < collected.count; ++i) {
        uint32_t cid = collected.cpu_ids[i];
        char cpu_seg[32];
        char cpu_dir[X3D_PATH_MAX];
        char attr_path[X3D_PATH_MAX];
        char val_buf[256];
        x3d_cpu_info_t *info = &out_topo->cpus[i];
        uint64_t tmp_mask[4] = {0ULL, 0ULL, 0ULL, 0ULL};
        uint32_t min_cpu = cid;
        bool has_shared = false;

        info->cpu_id = cid;
        info->core_id = cid;
        info->ccd_id = 0U;
        info->l3_size_kb = 0U;
        info->is_vcache = false;

        (void)x3d_fmt(cpu_seg, sizeof(cpu_seg), "cpu%u", cid);
        if (join_path(cpu_dir, sizeof(cpu_dir), self->ctx.cpu_sysfs_dir,
                      cpu_seg) != 0) {
            continue;
        }

        if (join_path(attr_path, sizeof(attr_path), cpu_dir,
                      "cache/index3/size") == 0 &&
            read_small_file(attr_path, val_buf, sizeof(val_buf)) == 0) {
            info->l3_size_kb = parse_cache_size_kb(val_buf);
        }

        if (join_path(attr_path, sizeof(attr_path), cpu_dir,
                      "topology/core_cpus_list") == 0 &&
            read_small_file(attr_path, val_buf, sizeof(val_buf)) == 0 &&
            parse_cpu_list(val_buf, tmp_mask, &min_cpu) == 0) {
            info->core_id = min_cpu;
        } else if (join_path(attr_path, sizeof(attr_path), cpu_dir,
                             "topology/thread_siblings_list") == 0 &&
                   read_small_file(attr_path, val_buf, sizeof(val_buf)) == 0 &&
                   parse_cpu_list(val_buf, tmp_mask, &min_cpu) == 0) {
            info->core_id = min_cpu;
        }
        x3d_cpumask_set(core_seen_mask, info->core_id);

        if (join_path(attr_path, sizeof(attr_path), cpu_dir,
                      "cache/index3/shared_cpu_list") == 0 &&
            read_small_file(attr_path, val_buf, sizeof(val_buf)) == 0 &&
            parse_cpu_list(val_buf, tmp_mask, NULL) == 0) {
            has_shared = !cpumask_empty(tmp_mask);
        }

        if (has_shared) {
            uint32_t found = ccd_count;
            for (uint32_t c = 0U; c < ccd_count; ++c) {
                if (cpumask_equal(ccd_masks[c], tmp_mask)) {
                    found = c;
                    break;
                }
            }
            if (found == ccd_count && ccd_count < X3D_MAX_CCDS) {
                memcpy(ccd_masks[ccd_count], tmp_mask, sizeof(tmp_mask));
                ccd_l3_kb[ccd_count] = info->l3_size_kb;
                found = ccd_count++;
            }
            info->ccd_id = (found < X3D_MAX_CCDS) ? found : 0U;
        } else {
            uint32_t found = ccd_count;
            for (uint32_t c = 0U; c < ccd_count; ++c) {
                if (ccd_l3_kb[c] == info->l3_size_kb) {
                    found = c;
                    break;
                }
            }
            if (found == ccd_count && ccd_count < X3D_MAX_CCDS) {
                ccd_l3_kb[ccd_count] = info->l3_size_kb;
                found = ccd_count++;
            }
            if (found < X3D_MAX_CCDS) {
                x3d_cpumask_set(ccd_masks[found], cid);
                info->ccd_id = found;
            }
        }

        if (info->l3_size_kb > 0U) {
            if (out_topo->max_l3_kb == 0U ||
                info->l3_size_kb > out_topo->max_l3_kb) {
                out_topo->max_l3_kb = info->l3_size_kb;
            }
            if (out_topo->min_l3_kb == 0U ||
                info->l3_size_kb < out_topo->min_l3_kb) {
                out_topo->min_l3_kb = info->l3_size_kb;
            }
        }
    }

    out_topo->logical_cpus = collected.count;
    out_topo->physical_cores = cpumask_popcount(core_seen_mask);
    out_topo->ccd_count = ccd_count;

    if (out_topo->max_l3_kb > out_topo->min_l3_kb && out_topo->min_l3_kb > 0U) {
        out_topo->is_asymmetric_x3d = true;
        out_topo->is_symmetric_x3d = false;
    } else if (out_topo->max_l3_kb >= 65536U) {
        out_topo->is_asymmetric_x3d = false;
        out_topo->is_symmetric_x3d = true;
    }

    for (uint32_t i = 0U; i < collected.count; ++i) {
        x3d_cpu_info_t *info = &out_topo->cpus[i];
        bool is_vc = false;

        if (out_topo->is_asymmetric_x3d) {
            is_vc = (info->l3_size_kb == out_topo->max_l3_kb);
        } else if (out_topo->is_symmetric_x3d) {
            is_vc = (info->l3_size_kb >= 65536U);
        }

        info->is_vcache = is_vc;
        if (is_vc) {
            x3d_cpumask_set(out_topo->vcache_cpu_mask, info->cpu_id);
            if (info->ccd_id < X3D_MAX_CCDS) {
                vcache_ccd_bits |= (1U << info->ccd_id);
            }
        } else {
            x3d_cpumask_set(out_topo->freq_cpu_mask, info->cpu_id);
        }
    }

    {
        uint32_t bits = vcache_ccd_bits;
        uint32_t vc_ccds = 0U;
        while (bits != 0U) {
            bits &= (bits - 1U);
            vc_ccds++;
        }
        out_topo->vcache_ccd_count = vc_ccds;
    }

    self->ccd_count = ccd_count;
    memcpy(self->ccd_masks, ccd_masks, sizeof(ccd_masks));
    self->topo_cached = true;
    return 0;
}

static int linux_read_ccd_mask(void *impl,
                               uint32_t ccd_id,
                               uint64_t mask_out[4]) {
    linux_sysfs_impl_t *self = (linux_sysfs_impl_t *)impl;

    if (self == NULL || mask_out == NULL) {
        return -EINVAL;
    }
    if (!self->topo_cached) {
        x3d_topology_t tmp;
        int rc = linux_read_topology(self, &tmp);
        if (rc != 0) {
            return rc;
        }
    }
    if (ccd_id >= self->ccd_count) {
        return -ENOENT;
    }
    memcpy(mask_out, self->ccd_masks[ccd_id], sizeof(uint64_t) * 4U);
    return 0;
}

static void linux_sysfs_destroy(void *impl) {
    x3d_free(impl, sizeof(linux_sysfs_impl_t));
}

static int read_proc_stat_jiffies(const char *path,
                                  uint64_t *total_out,
                                  uint64_t *idle_out) {
    char buf[512];
    uint64_t fields[8];
    const char *p;
    int rc;
    int count = 0;

    rc = read_small_file(path, buf, sizeof(buf));
    if (rc != 0) {
        return rc;
    }
    if (strncmp(buf, "cpu", 3U) != 0 || !isspace((unsigned char)buf[3])) {
        return -EIO;
    }

    memset(fields, 0, sizeof(fields));
    p = buf + 3;
    while (count < 8 && *p != '\0' && *p != '\n') {
        char *end = NULL;
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (!isdigit((unsigned char)*p)) {
            break;
        }
        fields[count] = (uint64_t)strtoull(p, &end, 10);
        if (end == p) {
            break;
        }
        p = end;
        count++;
    }
    if (count < 4) {
        return -EIO;
    }

    *total_out = fields[0] + fields[1] + fields[2] + fields[3] + fields[4] +
                 fields[5] + fields[6] + fields[7];
    *idle_out = fields[3] + fields[4];
    return 0;
}

static int linux_ebpf_init(void *impl, const x3d_runtime_ctx_t *ctx) {
    linux_ebpf_impl_t *self = (linux_ebpf_impl_t *)impl;

    if (self == NULL || ctx == NULL) {
        return -EINVAL;
    }
    if (access(ctx->proc_stat_path, R_OK) != 0) {
        return -errno;
    }
    self->ctx = *ctx;
    self->initialized = true;
    self->attached = false;
    return 0;
}

static int linux_ebpf_attach(void *impl) {
    linux_ebpf_impl_t *self = (linux_ebpf_impl_t *)impl;
    int rc;

    if (self == NULL || !self->initialized) {
        return -EINVAL;
    }
    rc = read_proc_stat_jiffies(self->ctx.proc_stat_path,
                                &self->prev_total_jiffies,
                                &self->prev_idle_jiffies);
    if (rc != 0) {
        return rc;
    }
    self->attached = true;
    return 0;
}

static int linux_ebpf_poll_events(void *impl,
                                  x3d_ebpf_event_t *events,
                                  size_t max_events,
                                  int timeout_ms,
                                  size_t *out_count) {
    linux_ebpf_impl_t *self = (linux_ebpf_impl_t *)impl;
    uint64_t cur_total = 0ULL;
    uint64_t cur_idle = 0ULL;
    uint32_t busy_pct = 0U;
    struct timespec now;
    int rc;

    if (self == NULL || events == NULL || max_events == 0U ||
        out_count == NULL) {
        return -EINVAL;
    }
    if (!self->attached) {
        return -EINVAL;
    }

    if (timeout_ms > 0) {
        struct timespec req;
        req.tv_sec = timeout_ms / 1000;
        req.tv_nsec = (long)(timeout_ms % 1000) * 1000000L;
        (void)nanosleep(&req, NULL);
    }

    rc = read_proc_stat_jiffies(self->ctx.proc_stat_path, &cur_total,
                                &cur_idle);
    if (rc != 0) {
        *out_count = 0U;
        return rc;
    }

    if (cur_total > self->prev_total_jiffies) {
        uint64_t d_total = cur_total - self->prev_total_jiffies;
        uint64_t d_idle = (cur_idle >= self->prev_idle_jiffies)
                              ? (cur_idle - self->prev_idle_jiffies)
                              : 0ULL;
        uint64_t d_busy = (d_total > d_idle) ? (d_total - d_idle) : 0ULL;
        busy_pct = (uint32_t)((d_busy * 100ULL) / d_total);
        if (busy_pct > 100U) {
            busy_pct = 100U;
        }
    } else if (cur_total > 0ULL && cur_total >= cur_idle) {
        busy_pct = (uint32_t)(((cur_total - cur_idle) * 100ULL) / cur_total);
        if (busy_pct > 100U) {
            busy_pct = 100U;
        }
    }

    self->prev_total_jiffies = cur_total;
    self->prev_idle_jiffies = cur_idle;

    memset(&events[0], 0, sizeof(events[0]));
    if (clock_gettime(CLOCK_MONOTONIC, &now) == 0) {
        events[0].timestamp_ns =
            (uint64_t)now.tv_sec * 1000000000ULL + (uint64_t)now.tv_nsec;
    }
    events[0].pid = (uint32_t)getpid();
    events[0].target_ccd = 0U;
    events[0].vcache_residency_pct = busy_pct;
    events[0].freq_residency_pct = 100U - busy_pct;
    events[0].mode_switch_latency_us = 0ULL;
    events[0].dropped_events = 0ULL;
    (void)x3d_fmt(events[0].comm, sizeof(events[0].comm), "%s",
                  "linux-proc-stat");

    *out_count = 1U;
    return 0;
}

static int linux_ebpf_update_map(void *impl, uint32_t key, uint64_t value) {
    linux_ebpf_impl_t *self = (linux_ebpf_impl_t *)impl;

    if (self == NULL || key >= X3D_EBPF_MAP_SLOTS) {
        return -EINVAL;
    }
    self->map_values[key] = value;
    return 0;
}

static void linux_ebpf_shutdown(void *impl) {
    x3d_free(impl, sizeof(linux_ebpf_impl_t));
}

static const x3d_sysfs_ops_t kLinuxSysfsOps = {
    .read_mode = linux_read_mode,
    .write_mode = linux_write_mode,
    .read_topology = linux_read_topology,
    .read_ccd_mask = linux_read_ccd_mask,
    .destroy = linux_sysfs_destroy,
};

static const x3d_ebpf_ops_t kLinuxEbpfOps = {
    .init = linux_ebpf_init,
    .attach = linux_ebpf_attach,
    .poll_events = linux_ebpf_poll_events,
    .update_map = linux_ebpf_update_map,
    .shutdown = linux_ebpf_shutdown,
};

x3d_vcache_mode_t x3d_vcache_mode_parse(const char *str) {
    if (str == NULL) {
        return X3D_MODE_UNKNOWN;
    }
    if (strcmp(str, "frequency") == 0) {
        return X3D_MODE_FREQUENCY;
    }
    if (strcmp(str, "cache") == 0) {
        return X3D_MODE_CACHE;
    }
    if (strcmp(str, "vcache") == 0) {
        return X3D_MODE_VCACHE;
    }
    if (strcmp(str, "dual-vcache") == 0) {
        return X3D_MODE_DUAL_VCACHE;
    }
    return X3D_MODE_UNKNOWN;
}

const char *x3d_vcache_mode_name(x3d_vcache_mode_t mode) {
    switch (mode) {
    case X3D_MODE_FREQUENCY:
        return "frequency";
    case X3D_MODE_CACHE:
        return "cache";
    case X3D_MODE_VCACHE:
        return "vcache";
    case X3D_MODE_DUAL_VCACHE:
        return "dual-vcache";
    case X3D_MODE_UNKNOWN:
    default:
        return "unknown";
    }
}

bool x3d_cpumask_test(const uint64_t mask[4], uint32_t cpu) {
    if (mask == NULL || cpu >= X3D_MAX_CPUS) {
        return false;
    }
    return (mask[cpu / 64U] & (1ULL << (cpu % 64U))) != 0ULL;
}

void x3d_cpumask_set(uint64_t mask[4], uint32_t cpu) {
    if (mask == NULL || cpu >= X3D_MAX_CPUS) {
        return;
    }
    mask[cpu / 64U] |= (1ULL << (cpu % 64U));
}

int x3d_backend_bind_linux(const x3d_runtime_ctx_t *ctx, x3d_backend_t *out) {
    linux_sysfs_impl_t *sysfs_impl;
    linux_ebpf_impl_t *ebpf_impl;

    if (ctx == NULL || out == NULL) {
        return -EINVAL;
    }

    sysfs_impl = (linux_sysfs_impl_t *)x3d_zalloc(sizeof(*sysfs_impl));
    if (sysfs_impl == NULL) {
        return -ENOMEM;
    }
    ebpf_impl = (linux_ebpf_impl_t *)x3d_zalloc(sizeof(*ebpf_impl));
    if (ebpf_impl == NULL) {
        x3d_free(sysfs_impl, sizeof(*sysfs_impl));
        return -ENOMEM;
    }

    sysfs_impl->ctx = *ctx;
    sysfs_impl->telemetry_only =
        (ctx->mode == X3D_ENV_IMMUTABLE && !ctx->allow_hw_write);

    ebpf_impl->ctx = *ctx;

    memset(out, 0, sizeof(*out));
    out->mode = ctx->mode;
    out->sysfs_ops = &kLinuxSysfsOps;
    out->sysfs_impl = sysfs_impl;
    out->ebpf_ops = &kLinuxEbpfOps;
    out->ebpf_impl = ebpf_impl;
    return 0;
}

void x3d_backend_register_workbench(x3d_backend_factory_fn factory) {
    g_workbench_factory = factory;
}

int x3d_backend_bind(const x3d_runtime_ctx_t *ctx, x3d_backend_t *out) {
    if (ctx == NULL || out == NULL) {
        return -EINVAL;
    }

    switch (ctx->mode) {
    case X3D_ENV_ISOLATED:
    case X3D_ENV_IMMUTABLE:
        return x3d_backend_bind_linux(ctx, out);
    case X3D_ENV_WORKBENCH:
#ifdef X3D_ENABLE_WORKBENCH
        if (g_workbench_factory != NULL) {
            return g_workbench_factory(ctx, out);
        }
        return x3d_workbench_bind(ctx, out);
#else
        return -ENOTSUP;
#endif
    default:
        return -EINVAL;
    }
}

void x3d_backend_destroy(x3d_backend_t *backend) {
    if (backend == NULL) {
        return;
    }
    if (backend->ebpf_ops != NULL && backend->ebpf_ops->shutdown != NULL &&
        backend->ebpf_impl != NULL) {
        backend->ebpf_ops->shutdown(backend->ebpf_impl);
    }
    if (backend->sysfs_ops != NULL && backend->sysfs_ops->destroy != NULL &&
        backend->sysfs_impl != NULL) {
        backend->sysfs_ops->destroy(backend->sysfs_impl);
    }
    memset(backend, 0, sizeof(*backend));
}
