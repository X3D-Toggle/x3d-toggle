#include "x3d_runtime_ctx.h"
#include "x3d_libc_util.h"

#ifndef X3D_DEFAULT_BUILD_PLUGIN_DIR
#define X3D_DEFAULT_BUILD_PLUGIN_DIR "./plugins"
#endif

static const char *const kIsolatedRuntimeDir = "/run/x3d-toggle";
static const char *const kIsolatedPluginDir = "/usr/lib/x3d-toggle-ux/plugins";
static const char *const kIsolatedConfigDir = "/etc/x3d-toggle.d";

static const char *const kSysfsVcacheDriverRel =
    "/sys/bus/platform/drivers/amd_x3d_vcache";
static const char *const kSysfsCpuDirRel = "/sys/devices/system/cpu";
static const char *const kProcStatRel = "/proc/stat";
static const char *const kProcCpuinfoRel = "/proc/cpuinfo";
static const char *const kDefaultVcacheDevice = "AMDI0101:00";
static const char *const kVcacheModeFilename = "amd_x3d_mode";
static const char *const kDaemonSocketName = "daemon.sock";

static const x3d_hw_profile_spec_t kHwProfiles[] = {
    {
        .id = X3D_PROFILE_9950X3D,
        .name = "9950x3d",
        .alias = "dual-ccd-x3d",
        .model_name = "AMD Ryzen 9 9950X3D 16-Core Processor",
        .arch_label = "Zen 5 (AM5)",
        .cpu_family = 26U,
        .cpu_model = 68U,
        .physical_cores = 16U,
        .logical_cpus = 32U,
        .ccd_count = 2U,
        .ccd_l3_kb = {98304U, 32768U},
        .has_vcache_driver = true,
        .is_asymmetric_x3d = true,
        .is_symmetric_x3d = false,
        .stock_ppt_w = 200U,
        .stock_tdc_a = 160U,
        .stock_edc_a = 225U,
        .stock_mem_mhz = 2800U,
    },
    {
        .id = X3D_PROFILE_9950X3D2,
        .name = "9950x3d2",
        .alias = "dual-vcache-x3d",
        .model_name = "AMD Ryzen 9 9950X3D2 16-Core Processor",
        .arch_label = "Zen 5 Dual-V-Cache (AM5)",
        .cpu_family = 26U,
        .cpu_model = 68U,
        .physical_cores = 16U,
        .logical_cpus = 32U,
        .ccd_count = 2U,
        .ccd_l3_kb = {98304U, 98304U},
        .has_vcache_driver = false,
        .is_asymmetric_x3d = false,
        .is_symmetric_x3d = true,
        .stock_ppt_w = 200U,
        .stock_tdc_a = 160U,
        .stock_edc_a = 225U,
        .stock_mem_mhz = 2800U,
    },
    {
        .id = X3D_PROFILE_9900X3D,
        .name = "9900x3d",
        .alias = NULL,
        .model_name = "AMD Ryzen 9 9900X3D 12-Core Processor",
        .arch_label = "Zen 5 (AM5)",
        .cpu_family = 26U,
        .cpu_model = 68U,
        .physical_cores = 12U,
        .logical_cpus = 24U,
        .ccd_count = 2U,
        .ccd_l3_kb = {98304U, 32768U},
        .has_vcache_driver = true,
        .is_asymmetric_x3d = true,
        .is_symmetric_x3d = false,
        .stock_ppt_w = 162U,
        .stock_tdc_a = 120U,
        .stock_edc_a = 180U,
        .stock_mem_mhz = 2800U,
    },
    {
        .id = X3D_PROFILE_7950X3D,
        .name = "7950x3d",
        .alias = NULL,
        .model_name = "AMD Ryzen 9 7950X3D 16-Core Processor",
        .arch_label = "Zen 4 (AM5)",
        .cpu_family = 25U,
        .cpu_model = 97U,
        .physical_cores = 16U,
        .logical_cpus = 32U,
        .ccd_count = 2U,
        .ccd_l3_kb = {98304U, 32768U},
        .has_vcache_driver = true,
        .is_asymmetric_x3d = true,
        .is_symmetric_x3d = false,
        .stock_ppt_w = 162U,
        .stock_tdc_a = 120U,
        .stock_edc_a = 180U,
        .stock_mem_mhz = 2600U,
    },
    {
        .id = X3D_PROFILE_9800X3D,
        .name = "9800x3d",
        .alias = NULL,
        .model_name = "AMD Ryzen 7 9800X3D 8-Core Processor",
        .arch_label = "Zen 5 (AM5)",
        .cpu_family = 26U,
        .cpu_model = 68U,
        .physical_cores = 8U,
        .logical_cpus = 16U,
        .ccd_count = 1U,
        .ccd_l3_kb = {98304U, 0U},
        .has_vcache_driver = false,
        .is_asymmetric_x3d = false,
        .is_symmetric_x3d = true,
        .stock_ppt_w = 162U,
        .stock_tdc_a = 120U,
        .stock_edc_a = 180U,
        .stock_mem_mhz = 2800U,
    },
    {
        .id = X3D_PROFILE_7800X3D,
        .name = "7800x3d",
        .alias = "single-ccd-x3d",
        .model_name = "AMD Ryzen 7 7800X3D 8-Core Processor",
        .arch_label = "Zen 4 (AM5)",
        .cpu_family = 25U,
        .cpu_model = 97U,
        .physical_cores = 8U,
        .logical_cpus = 16U,
        .ccd_count = 1U,
        .ccd_l3_kb = {98304U, 0U},
        .has_vcache_driver = false,
        .is_asymmetric_x3d = false,
        .is_symmetric_x3d = true,
        .stock_ppt_w = 162U,
        .stock_tdc_a = 120U,
        .stock_edc_a = 180U,
        .stock_mem_mhz = 2600U,
    },
    {
        .id = X3D_PROFILE_5800X3D,
        .name = "5800x3d",
        .alias = NULL,
        .model_name = "AMD Ryzen 7 5800X3D 8-Core Processor",
        .arch_label = "Zen 3 (AM4)",
        .cpu_family = 25U,
        .cpu_model = 33U,
        .physical_cores = 8U,
        .logical_cpus = 16U,
        .ccd_count = 1U,
        .ccd_l3_kb = {98304U, 0U},
        .has_vcache_driver = false,
        .is_asymmetric_x3d = false,
        .is_symmetric_x3d = true,
        .stock_ppt_w = 142U,
        .stock_tdc_a = 95U,
        .stock_edc_a = 140U,
        .stock_mem_mhz = 1600U,
    },
    {
        .id = X3D_PROFILE_NON_X3D,
        .name = "non-x3d",
        .alias = "9700x",
        .model_name = "AMD Ryzen 7 9700X 8-Core Processor",
        .arch_label = "Zen 5 Non-X3D (AM5)",
        .cpu_family = 26U,
        .cpu_model = 68U,
        .physical_cores = 8U,
        .logical_cpus = 16U,
        .ccd_count = 1U,
        .ccd_l3_kb = {32768U, 0U},
        .has_vcache_driver = false,
        .is_asymmetric_x3d = false,
        .is_symmetric_x3d = false,
        .stock_ppt_w = 88U,
        .stock_tdc_a = 75U,
        .stock_edc_a = 150U,
        .stock_mem_mhz = 2800U,
    },
};

static const size_t kHwProfileCount =
    sizeof(kHwProfiles) / sizeof(kHwProfiles[0]);

static void set_err(char *err_buf, size_t err_size, const char *fmt, ...) {
    va_list ap;

    if (err_buf == NULL || err_size == 0U) {
        return;
    }
    va_start(ap, fmt);
    (void)x3d_vfmt(err_buf, err_size, fmt, ap);
    va_end(ap);
}

static int copy_str(char *dst, size_t dst_size, const char *src) {
    size_t len;

    if (dst == NULL || dst_size == 0U || src == NULL) {
        return -EINVAL;
    }
    len = strlen(src);
    if (len >= dst_size) {
        return -ENAMETOOLONG;
    }
    memcpy(dst, src, len + 1U);
    return 0;
}

static size_t strip_trailing_slashes_len(const char *path, bool keep_root) {
    size_t len = strlen(path);

    while (len > 0U && path[len - 1U] == '/') {
        if (keep_root && len == 1U) {
            break;
        }
        len--;
    }
    return len;
}

static int join_path(char *dst,
                     size_t dst_size,
                     const char *base,
                     const char *rel) {
    size_t base_len;
    size_t rel_len;
    size_t total;
    size_t pos = 0U;

    if (dst == NULL || dst_size == 0U || base == NULL || rel == NULL) {
        return -EINVAL;
    }

    base_len = strip_trailing_slashes_len(base, false);
    if (base_len == 0U) {
        return copy_str(dst, dst_size, rel);
    }

    while (*rel == '/') {
        rel++;
    }
    rel_len = strlen(rel);
    if (rel_len == 0U) {
        if (base_len >= dst_size) {
            return -ENAMETOOLONG;
        }
        memcpy(dst, base, base_len);
        dst[base_len] = '\0';
        return 0;
    }

    total = base_len + 1U + rel_len;
    if (total >= dst_size) {
        return -ENAMETOOLONG;
    }

    memcpy(dst + pos, base, base_len);
    pos += base_len;
    dst[pos++] = '/';
    memcpy(dst + pos, rel, rel_len);
    pos += rel_len;
    dst[pos] = '\0';
    return 0;
}

static int ascii_strcasecmp(const char *a, const char *b) {
    while (*a != '\0' && *b != '\0') {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) {
            return ca - cb;
        }
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static int parse_bool_str(const char *str, bool *out) {
    if (str == NULL || out == NULL || str[0] == '\0') {
        return -EINVAL;
    }
    if (strcmp(str, "1") == 0 || ascii_strcasecmp(str, "true") == 0 ||
        ascii_strcasecmp(str, "yes") == 0 || ascii_strcasecmp(str, "on") == 0) {
        *out = true;
        return 0;
    }
    if (strcmp(str, "0") == 0 || ascii_strcasecmp(str, "false") == 0 ||
        ascii_strcasecmp(str, "no") == 0 || ascii_strcasecmp(str, "off") == 0) {
        *out = false;
        return 0;
    }
    return -EINVAL;
}

static int parse_fault_list(const char *str, uint32_t *mask_inout) {
    const char *cursor;
    uint32_t acc = 0U;

    if (str == NULL || mask_inout == NULL || str[0] == '\0') {
        return -EINVAL;
    }

    cursor = str;
    while (true) {
        const char *comma = strchr(cursor, ',');
        size_t token_len =
            (comma != NULL) ? (size_t)(comma - cursor) : strlen(cursor);
        char token[64];
        uint32_t flag = X3D_FAULT_NONE;
        int rc;

        if (token_len == 0U || token_len >= sizeof(token)) {
            return -EINVAL;
        }
        memcpy(token, cursor, token_len);
        token[token_len] = '\0';

        rc = x3d_runtime_ctx_parse_fault(token, &flag);
        if (rc != 0) {
            return rc;
        }
        acc |= flag;

        if (comma == NULL) {
            break;
        }
        cursor = comma + 1;
    }

    *mask_inout |= acc;
    return 0;
}

static int build_tmp_uid_dir(char *dst, size_t dst_size, const char *prefix) {
    int n = x3d_fmt(dst, dst_size, "/tmp/%s-%lu", prefix,
                    (unsigned long)geteuid());
    if (n < 0 || (size_t)n >= dst_size) {
        return -ENAMETOOLONG;
    }
    return 0;
}

typedef struct vcache_scan_state {
    const char *driver_dir;
    char *out_path;
    size_t out_size;
    bool found;
} vcache_scan_state_t;

static int vcache_scan_cb(const char *name, void *userdata) {
    vcache_scan_state_t *st = (vcache_scan_state_t *)userdata;
    char candidate_dir[X3D_PATH_MAX];
    char candidate_mode[X3D_PATH_MAX];

    if (join_path(candidate_dir, sizeof(candidate_dir), st->driver_dir, name) !=
        0) {
        return 0;
    }
    if (join_path(candidate_mode, sizeof(candidate_mode), candidate_dir,
                  kVcacheModeFilename) != 0) {
        return 0;
    }
    if (access(candidate_mode, F_OK) == 0) {
        if (copy_str(st->out_path, st->out_size, candidate_mode) == 0) {
            st->found = true;
            return 1;
        }
    }
    return 0;
}

static int resolve_vcache_mode_path(const char *driver_dir,
                                    char *out_path,
                                    size_t out_size) {
    char candidate_dir[X3D_PATH_MAX];
    char candidate_mode[X3D_PATH_MAX];
    vcache_scan_state_t scan_st;
    int rc;

    rc = join_path(candidate_dir, sizeof(candidate_dir), driver_dir,
                   kDefaultVcacheDevice);
    if (rc != 0) {
        return rc;
    }
    rc = join_path(candidate_mode, sizeof(candidate_mode), candidate_dir,
                   kVcacheModeFilename);
    if (rc != 0) {
        return rc;
    }
    if (access(candidate_mode, F_OK) == 0) {
        return copy_str(out_path, out_size, candidate_mode);
    }

    scan_st.driver_dir = driver_dir;
    scan_st.out_path = out_path;
    scan_st.out_size = out_size;
    scan_st.found = false;
    (void)x3d_scan_dir(driver_dir, vcache_scan_cb, &scan_st);
    if (scan_st.found) {
        return 0;
    }

    return copy_str(out_path, out_size, candidate_mode);
}

int x3d_runtime_ctx_parse_env_mode(const char *str, x3d_env_mode_t *out) {
    if (str == NULL || out == NULL) {
        return -EINVAL;
    }
    if (ascii_strcasecmp(str, "isolated") == 0) {
        *out = X3D_ENV_ISOLATED;
        return 0;
    }
    if (ascii_strcasecmp(str, "immutable") == 0) {
        *out = X3D_ENV_IMMUTABLE;
        return 0;
    }
    if (ascii_strcasecmp(str, "workbench") == 0) {
        *out = X3D_ENV_WORKBENCH;
        return 0;
    }
    return -EINVAL;
}

int x3d_runtime_ctx_parse_profile(const char *str,
                                  x3d_workbench_profile_t *out) {
    if (str == NULL || out == NULL || str[0] == '\0') {
        return -EINVAL;
    }

    for (size_t i = 0U; i < kHwProfileCount; ++i) {
        if (ascii_strcasecmp(str, kHwProfiles[i].name) == 0) {
            *out = kHwProfiles[i].id;
            return 0;
        }
        if (kHwProfiles[i].alias != NULL &&
            ascii_strcasecmp(str, kHwProfiles[i].alias) == 0) {
            *out = kHwProfiles[i].id;
            return 0;
        }
    }

    if (ascii_strcasecmp(str, "ryzen-9-9950x3d") == 0) {
        *out = X3D_PROFILE_9950X3D;
        return 0;
    }
    if (ascii_strcasecmp(str, "ryzen-9-9950x3d2") == 0 ||
        ascii_strcasecmp(str, "dual-9950x3d2") == 0) {
        *out = X3D_PROFILE_9950X3D2;
        return 0;
    }
    if (ascii_strcasecmp(str, "ryzen-9-9900x3d") == 0) {
        *out = X3D_PROFILE_9900X3D;
        return 0;
    }
    if (ascii_strcasecmp(str, "ryzen-9-7950x3d") == 0) {
        *out = X3D_PROFILE_7950X3D;
        return 0;
    }
    if (ascii_strcasecmp(str, "ryzen-7-9800x3d") == 0) {
        *out = X3D_PROFILE_9800X3D;
        return 0;
    }
    if (ascii_strcasecmp(str, "ryzen-7-7800x3d") == 0) {
        *out = X3D_PROFILE_7800X3D;
        return 0;
    }
    if (ascii_strcasecmp(str, "ryzen-7-5800x3d") == 0) {
        *out = X3D_PROFILE_5800X3D;
        return 0;
    }
    if (ascii_strcasecmp(str, "generic-non-x3d") == 0) {
        *out = X3D_PROFILE_NON_X3D;
        return 0;
    }
    return -EINVAL;
}

int x3d_runtime_ctx_parse_fault(const char *str, uint32_t *out_flag) {
    if (str == NULL || out_flag == NULL) {
        return -EINVAL;
    }
    if (strcmp(str, "eperm") == 0) {
        *out_flag = X3D_FAULT_EPERM;
        return 0;
    }
    if (strcmp(str, "ebpf-drop") == 0) {
        *out_flag = X3D_FAULT_EBPF_DROP;
        return 0;
    }
    if (strcmp(str, "driver-missing") == 0) {
        *out_flag = X3D_FAULT_DRIVER_MISSING;
        return 0;
    }
    return -EINVAL;
}

const char *x3d_env_mode_name(x3d_env_mode_t mode) {
    switch (mode) {
    case X3D_ENV_ISOLATED:
        return "isolated";
    case X3D_ENV_IMMUTABLE:
        return "immutable";
    case X3D_ENV_WORKBENCH:
        return "workbench";
    default:
        return "unknown";
    }
}

const x3d_hw_profile_spec_t *x3d_hw_profile_get(
    x3d_workbench_profile_t profile) {
    for (size_t i = 0U; i < kHwProfileCount; ++i) {
        if (kHwProfiles[i].id == profile) {
            return &kHwProfiles[i];
        }
    }
    return NULL;
}

const x3d_hw_profile_spec_t *x3d_hw_profile_list(size_t *out_count) {
    if (out_count != NULL) {
        *out_count = kHwProfileCount;
    }
    return kHwProfiles;
}

const char *x3d_profile_name(x3d_workbench_profile_t profile) {
    const x3d_hw_profile_spec_t *spec = x3d_hw_profile_get(profile);
    return (spec != NULL) ? spec->name : "unknown";
}

const char *x3d_sys_bwrap_path(void) {
    return "/usr/bin/bwrap";
}

const char *x3d_sys_proc_mount(void) {
    return "/proc";
}

const char *x3d_sys_dev_mount(void) {
    return "/dev";
}

const char *x3d_sys_usr_dir(void) {
    return "/usr";
}

const char *x3d_sys_lib_dir(void) {
    return "/lib";
}

const char *x3d_sys_lib64_dir(void) {
    return "/lib64";
}

const char *x3d_sys_tmp_dir(void) {
    return "/tmp";
}

int x3d_runtime_ctx_rebind_sysroot(x3d_runtime_ctx_t *ctx,
                                   const char *sysroot) {
    char normalized[X3D_PATH_MAX];
    int rc;

    if (ctx == NULL) {
        return -EINVAL;
    }

    if (sysroot == NULL || sysroot[0] == '\0') {
        normalized[0] = '\0';
    } else {
        size_t len = strip_trailing_slashes_len(sysroot, false);
        if (len >= sizeof(normalized)) {
            return -ENAMETOOLONG;
        }
        memcpy(normalized, sysroot, len);
        normalized[len] = '\0';
    }

    rc = copy_str(ctx->sysroot, sizeof(ctx->sysroot), normalized);
    if (rc != 0) {
        return rc;
    }

    rc = join_path(ctx->vcache_driver_dir, sizeof(ctx->vcache_driver_dir),
                   ctx->sysroot, kSysfsVcacheDriverRel);
    if (rc != 0) {
        return rc;
    }

    rc = join_path(ctx->cpu_sysfs_dir, sizeof(ctx->cpu_sysfs_dir), ctx->sysroot,
                   kSysfsCpuDirRel);
    if (rc != 0) {
        return rc;
    }

    rc = join_path(ctx->proc_stat_path, sizeof(ctx->proc_stat_path),
                   ctx->sysroot, kProcStatRel);
    if (rc != 0) {
        return rc;
    }

    rc = join_path(ctx->proc_cpuinfo_path, sizeof(ctx->proc_cpuinfo_path),
                   ctx->sysroot, kProcCpuinfoRel);
    if (rc != 0) {
        return rc;
    }

    return resolve_vcache_mode_path(ctx->vcache_driver_dir,
                                    ctx->vcache_mode_path,
                                    sizeof(ctx->vcache_mode_path));
}

int x3d_runtime_ctx_set_runtime_dir(x3d_runtime_ctx_t *ctx,
                                    const char *runtime_dir) {
    size_t len;
    char normalized[X3D_PATH_MAX];
    int rc;

    if (ctx == NULL || runtime_dir == NULL || runtime_dir[0] == '\0') {
        return -EINVAL;
    }

    len = strip_trailing_slashes_len(runtime_dir, true);
    if (len == 0U || len >= sizeof(normalized)) {
        return (len == 0U) ? -EINVAL : -ENAMETOOLONG;
    }
    memcpy(normalized, runtime_dir, len);
    normalized[len] = '\0';

    rc = copy_str(ctx->runtime_dir, sizeof(ctx->runtime_dir), normalized);
    if (rc != 0) {
        return rc;
    }

    if (strcmp(ctx->runtime_dir, "/") == 0) {
        return join_path(ctx->ipc_socket_path, sizeof(ctx->ipc_socket_path), "",
                         "/daemon.sock");
    }
    return join_path(ctx->ipc_socket_path, sizeof(ctx->ipc_socket_path),
                     ctx->runtime_dir, kDaemonSocketName);
}

void x3d_runtime_ctx_init_defaults(x3d_runtime_ctx_t *ctx) {
    if (ctx == NULL) {
        return;
    }
    memset(ctx, 0, sizeof(*ctx));
    ctx->mode = X3D_ENV_IMMUTABLE;
    ctx->workbench_profile = X3D_PROFILE_9950X3D;
    ctx->fault_mask = X3D_FAULT_NONE;
    ctx->allow_hw_write = false;
    ctx->strict_lockdown = false;
}

static int match_opt_value(int argc,
                           char *const argv[],
                           int *idx,
                           const char *flag,
                           const char **out_val,
                           char *err_buf,
                           size_t err_size) {
    const char *arg = argv[*idx];
    size_t flag_len = strlen(flag);

    if (strcmp(arg, flag) == 0) {
        if (*idx + 1 >= argc) {
            set_err(err_buf, err_size, "missing value for option %s", flag);
            return -EINVAL;
        }
        *idx += 1;
        *out_val = argv[*idx];
        return 1;
    }
    if (strncmp(arg, flag, flag_len) == 0 && arg[flag_len] == '=') {
        *out_val = arg + flag_len + 1;
        return 1;
    }
    return 0;
}

static int apply_mode_defaults(x3d_runtime_ctx_t *ctx,
                               const char *runtime_override,
                               const char *plugin_override,
                               const char *config_override,
                               char *err_buf,
                               size_t err_size) {
    char default_runtime[X3D_PATH_MAX];
    char default_config[X3D_PATH_MAX];
    const char *xdg_runtime = getenv("XDG_RUNTIME_DIR");
    const char *xdg_cache = getenv("XDG_CACHE_HOME");
    const char *home = getenv("HOME");
    int rc;

    if (runtime_override != NULL) {
        rc = x3d_runtime_ctx_set_runtime_dir(ctx, runtime_override);
        if (rc != 0) {
            set_err(err_buf, err_size, "invalid runtime directory: %s",
                    runtime_override);
            return rc;
        }
    } else {
        if (ctx->mode == X3D_ENV_ISOLATED) {
            rc = copy_str(default_runtime, sizeof(default_runtime),
                          kIsolatedRuntimeDir);
        } else if (ctx->mode == X3D_ENV_IMMUTABLE) {
            if (xdg_runtime != NULL && xdg_runtime[0] != '\0') {
                rc = join_path(default_runtime, sizeof(default_runtime),
                               xdg_runtime, "x3d-toggle-dev");
            } else {
                rc = build_tmp_uid_dir(default_runtime, sizeof(default_runtime),
                                       "x3d-toggle-dev");
            }
        } else {
            if (xdg_runtime != NULL && xdg_runtime[0] != '\0') {
                rc = join_path(default_runtime, sizeof(default_runtime),
                               xdg_runtime, "x3d-toggle-workbench");
            } else {
                rc = build_tmp_uid_dir(default_runtime, sizeof(default_runtime),
                                       "x3d-toggle-workbench");
            }
        }
        if (rc != 0) {
            set_err(err_buf, err_size, "runtime directory path too long");
            return rc;
        }
        rc = x3d_runtime_ctx_set_runtime_dir(ctx, default_runtime);
        if (rc != 0) {
            set_err(err_buf, err_size, "failed to configure runtime directory");
            return rc;
        }
    }

    if (plugin_override != NULL) {
        rc = copy_str(ctx->plugin_dir, sizeof(ctx->plugin_dir),
                      plugin_override);
        if (rc != 0) {
            set_err(err_buf, err_size, "plugin directory path too long");
            return rc;
        }
    } else if (ctx->mode == X3D_ENV_ISOLATED) {
        rc = copy_str(ctx->plugin_dir, sizeof(ctx->plugin_dir),
                      kIsolatedPluginDir);
        if (rc != 0) {
            set_err(err_buf, err_size, "plugin directory path too long");
            return rc;
        }
    } else {
        rc = copy_str(ctx->plugin_dir, sizeof(ctx->plugin_dir),
                      X3D_DEFAULT_BUILD_PLUGIN_DIR);
        if (rc != 0) {
            set_err(err_buf, err_size, "plugin directory path too long");
            return rc;
        }
    }

    if (config_override != NULL) {
        rc = copy_str(ctx->config_dir, sizeof(ctx->config_dir), config_override);
        if (rc != 0) {
            set_err(err_buf, err_size, "config directory path too long");
            return rc;
        }
    } else if (ctx->mode == X3D_ENV_ISOLATED) {
        rc = copy_str(ctx->config_dir, sizeof(ctx->config_dir),
                      kIsolatedConfigDir);
        if (rc != 0) {
            set_err(err_buf, err_size, "config directory path too long");
            return rc;
        }
    } else if (ctx->mode == X3D_ENV_IMMUTABLE) {
        if (xdg_cache != NULL && xdg_cache[0] != '\0') {
            rc = join_path(default_config, sizeof(default_config), xdg_cache,
                           "x3d-toggle-dev/config");
        } else if (home != NULL && home[0] != '\0') {
            rc = join_path(default_config, sizeof(default_config), home,
                           ".cache/x3d-toggle-dev/config");
        } else {
            char tmp_base[X3D_PATH_MAX];
            rc = build_tmp_uid_dir(tmp_base, sizeof(tmp_base),
                                   "x3d-toggle-dev");
            if (rc == 0) {
                rc = join_path(default_config, sizeof(default_config), tmp_base,
                               "config");
            }
        }
        if (rc != 0) {
            set_err(err_buf, err_size, "config directory path too long");
            return rc;
        }
        rc = copy_str(ctx->config_dir, sizeof(ctx->config_dir), default_config);
        if (rc != 0) {
            set_err(err_buf, err_size, "config directory path too long");
            return rc;
        }
    } else {
        rc = join_path(default_config, sizeof(default_config), ctx->runtime_dir,
                       "config");
        if (rc != 0) {
            set_err(err_buf, err_size, "config directory path too long");
            return rc;
        }
        rc = copy_str(ctx->config_dir, sizeof(ctx->config_dir), default_config);
        if (rc != 0) {
            set_err(err_buf, err_size, "config directory path too long");
            return rc;
        }
    }

    return 0;
}

int x3d_runtime_ctx_resolve_opts(x3d_runtime_ctx_t *ctx,
                                 int argc,
                                 char *const argv[],
                                 bool ignore_unknown_args,
                                 char *err_buf,
                                 size_t err_size) {
    const char *env_val;
    const char *runtime_override = NULL;
    const char *plugin_override = NULL;
    const char *config_override = NULL;
    const char *sysroot_override = NULL;
    int rc;

    if (err_buf != NULL && err_size > 0U) {
        err_buf[0] = '\0';
    }
    if (ctx == NULL || (argc > 0 && argv == NULL)) {
        set_err(err_buf, err_size, "invalid null arguments to runtime resolver");
        return -EINVAL;
    }

    x3d_runtime_ctx_init_defaults(ctx);

    env_val = getenv("INVOCATION_ID");
    if (env_val != NULL && env_val[0] != '\0') {
        ctx->mode = X3D_ENV_ISOLATED;
    } else {
        ctx->mode = X3D_ENV_IMMUTABLE;
    }

    env_val = getenv("X3D_TOGGLE_ENV");
    if (env_val != NULL && env_val[0] != '\0') {
        rc = x3d_runtime_ctx_parse_env_mode(env_val, &ctx->mode);
        if (rc != 0) {
            set_err(err_buf, err_size, "invalid X3D_TOGGLE_ENV value: %s",
                    env_val);
            return rc;
        }
    }

    env_val = getenv("X3D_TOGGLE_RUNTIME_DIR");
    if (env_val != NULL && env_val[0] != '\0') {
        runtime_override = env_val;
        ctx->runtime_dir_overridden = true;
    }

    env_val = getenv("X3D_TOGGLE_PLUGIN_DIR");
    if (env_val != NULL && env_val[0] != '\0') {
        plugin_override = env_val;
        ctx->plugin_dir_overridden = true;
    }

    env_val = getenv("X3D_TOGGLE_CONFIG_DIR");
    if (env_val != NULL && env_val[0] != '\0') {
        config_override = env_val;
        ctx->config_dir_overridden = true;
    }

    env_val = getenv("X3D_TOGGLE_SYSROOT");
    if (env_val != NULL && env_val[0] != '\0') {
        sysroot_override = env_val;
        ctx->sysroot_overridden = true;
    }

    env_val = getenv("X3D_TOGGLE_ALLOW_HW_WRITE");
    if (env_val != NULL && env_val[0] != '\0') {
        rc = parse_bool_str(env_val, &ctx->allow_hw_write);
        if (rc != 0) {
            set_err(err_buf, err_size,
                    "invalid X3D_TOGGLE_ALLOW_HW_WRITE value: %s", env_val);
            return rc;
        }
    }

    env_val = getenv("X3D_TOGGLE_STRICT_LOCKDOWN");
    if (env_val != NULL && env_val[0] != '\0') {
        rc = parse_bool_str(env_val, &ctx->strict_lockdown);
        if (rc != 0) {
            set_err(err_buf, err_size,
                    "invalid X3D_TOGGLE_STRICT_LOCKDOWN value: %s", env_val);
            return rc;
        }
    }

    env_val = getenv("X3D_TOGGLE_WORKBENCH_PROFILE");
    if (env_val != NULL && env_val[0] != '\0') {
        rc = x3d_runtime_ctx_parse_profile(env_val, &ctx->workbench_profile);
        if (rc != 0) {
            set_err(err_buf, err_size,
                    "invalid X3D_TOGGLE_WORKBENCH_PROFILE value: %s", env_val);
            return rc;
        }
    }

    env_val = getenv("X3D_TOGGLE_HARDWARE");
    if (env_val != NULL && env_val[0] != '\0') {
        rc = x3d_runtime_ctx_parse_profile(env_val, &ctx->workbench_profile);
        if (rc != 0) {
            set_err(err_buf, err_size, "invalid X3D_TOGGLE_HARDWARE value: %s",
                    env_val);
            return rc;
        }
    }

    env_val = getenv("X3D_TOGGLE_INJECT_FAULT");
    if (env_val != NULL && env_val[0] != '\0') {
        rc = parse_fault_list(env_val, &ctx->fault_mask);
        if (rc != 0) {
            set_err(err_buf, err_size,
                    "invalid X3D_TOGGLE_INJECT_FAULT value: %s", env_val);
            return rc;
        }
    }

    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        const char *val = NULL;
        int matched;

        if (arg == NULL) {
            continue;
        }
        if (strcmp(arg, "--") == 0) {
            break;
        }

        matched = match_opt_value(argc, argv, &i, "--env", &val, err_buf,
                                  err_size);
        if (matched < 0) {
            return matched;
        }
        if (matched > 0) {
            rc = x3d_runtime_ctx_parse_env_mode(val, &ctx->mode);
            if (rc != 0) {
                set_err(err_buf, err_size, "invalid --env mode: %s", val);
                return rc;
            }
            continue;
        }

        matched = match_opt_value(argc, argv, &i, "--runtime-dir", &val,
                                  err_buf, err_size);
        if (matched < 0) {
            return matched;
        }
        if (matched > 0) {
            if (val[0] == '\0') {
                set_err(err_buf, err_size, "--runtime-dir cannot be empty");
                return -EINVAL;
            }
            runtime_override = val;
            ctx->runtime_dir_overridden = true;
            continue;
        }

        matched = match_opt_value(argc, argv, &i, "--plugin-dir", &val, err_buf,
                                  err_size);
        if (matched < 0) {
            return matched;
        }
        if (matched > 0) {
            if (val[0] == '\0') {
                set_err(err_buf, err_size, "--plugin-dir cannot be empty");
                return -EINVAL;
            }
            plugin_override = val;
            ctx->plugin_dir_overridden = true;
            continue;
        }

        matched = match_opt_value(argc, argv, &i, "--config-dir", &val, err_buf,
                                  err_size);
        if (matched < 0) {
            return matched;
        }
        if (matched > 0) {
            if (val[0] == '\0') {
                set_err(err_buf, err_size, "--config-dir cannot be empty");
                return -EINVAL;
            }
            config_override = val;
            ctx->config_dir_overridden = true;
            continue;
        }

        matched = match_opt_value(argc, argv, &i, "--sysroot", &val, err_buf,
                                  err_size);
        if (matched < 0) {
            return matched;
        }
        if (matched > 0) {
            sysroot_override = val;
            ctx->sysroot_overridden = true;
            continue;
        }

        matched = match_opt_value(argc, argv, &i, "--workbench-profile", &val,
                                  err_buf, err_size);
        if (matched < 0) {
            return matched;
        }
        if (matched > 0) {
            rc = x3d_runtime_ctx_parse_profile(val, &ctx->workbench_profile);
            if (rc != 0) {
                set_err(err_buf, err_size,
                        "invalid --workbench-profile value: %s", val);
                return rc;
            }
            continue;
        }

        matched = match_opt_value(argc, argv, &i, "--hardware", &val, err_buf,
                                  err_size);
        if (matched < 0) {
            return matched;
        }
        if (matched > 0) {
            rc = x3d_runtime_ctx_parse_profile(val, &ctx->workbench_profile);
            if (rc != 0) {
                set_err(err_buf, err_size, "invalid --hardware value: %s", val);
                return rc;
            }
            continue;
        }

        matched = match_opt_value(argc, argv, &i, "--inject-fault", &val,
                                  err_buf, err_size);
        if (matched < 0) {
            return matched;
        }
        if (matched > 0) {
            rc = parse_fault_list(val, &ctx->fault_mask);
            if (rc != 0) {
                set_err(err_buf, err_size, "invalid --inject-fault value: %s",
                        val);
                return rc;
            }
            continue;
        }

        if (strcmp(arg, "--allow-hw-write") == 0) {
            ctx->allow_hw_write = true;
            continue;
        }

        if (strcmp(arg, "--strict-lockdown") == 0) {
            ctx->strict_lockdown = true;
            continue;
        }

        if (!ignore_unknown_args) {
            set_err(err_buf, err_size, "unknown argument: %s", arg);
            return -EINVAL;
        }
    }

    rc = apply_mode_defaults(ctx, runtime_override, plugin_override,
                             config_override, err_buf, err_size);
    if (rc != 0) {
        return rc;
    }

    rc = x3d_runtime_ctx_rebind_sysroot(
        ctx, (sysroot_override != NULL) ? sysroot_override : "");
    if (rc != 0) {
        set_err(err_buf, err_size, "failed to resolve sysroot paths");
        return rc;
    }

    return 0;
}

int x3d_runtime_ctx_resolve(x3d_runtime_ctx_t *ctx,
                            int argc,
                            char *const argv[],
                            char *err_buf,
                            size_t err_size) {
    return x3d_runtime_ctx_resolve_opts(ctx, argc, argv, false, err_buf,
                                        err_size);
}
