#ifndef X3D_RUNTIME_CTX_H
#define X3D_RUNTIME_CTX_H

#include "libc.h"

#ifdef __cplusplus
extern "C" {
#endif

#define X3D_PATH_MAX 4096U

typedef enum x3d_env_mode {
    X3D_ENV_ISOLATED = 0,
    X3D_ENV_IMMUTABLE = 1,
    X3D_ENV_WORKBENCH = 2
} x3d_env_mode_t;

typedef enum x3d_workbench_profile {
    X3D_PROFILE_9950X3D = 0,
    X3D_PROFILE_9950X3D2 = 1,
    X3D_PROFILE_9900X3D = 2,
    X3D_PROFILE_7950X3D = 3,
    X3D_PROFILE_9800X3D = 4,
    X3D_PROFILE_7800X3D = 5,
    X3D_PROFILE_5800X3D = 6,
    X3D_PROFILE_NON_X3D = 7
} x3d_workbench_profile_t;

/* Backwards-compatible spec aliases */
#define X3D_PROFILE_DUAL_CCD_X3D X3D_PROFILE_9950X3D
#define X3D_PROFILE_DUAL_VCACHE_X3D X3D_PROFILE_9950X3D2
#define X3D_PROFILE_SINGLE_CCD_X3D X3D_PROFILE_7800X3D

enum {
    X3D_FAULT_NONE = 0U,
    X3D_FAULT_EPERM = (1U << 0),
    X3D_FAULT_EBPF_DROP = (1U << 1),
    X3D_FAULT_DRIVER_MISSING = (1U << 2)
};

typedef struct x3d_hw_profile_spec {
    x3d_workbench_profile_t id;
    const char *name;
    const char *alias;
    const char *model_name;
    const char *arch_label;
    uint32_t cpu_family;
    uint32_t cpu_model;
    uint32_t physical_cores;
    uint32_t logical_cpus;
    uint32_t ccd_count;
    uint32_t ccd_l3_kb[2];
    bool has_vcache_driver;
    bool is_asymmetric_x3d;
    bool is_symmetric_x3d;
    uint32_t stock_ppt_w;
    uint32_t stock_tdc_a;
    uint32_t stock_edc_a;
    uint32_t stock_mem_mhz;
} x3d_hw_profile_spec_t;

typedef struct x3d_runtime_ctx {
    x3d_env_mode_t mode;
    x3d_workbench_profile_t workbench_profile;
    uint32_t fault_mask;
    bool allow_hw_write;
    bool strict_lockdown;
    bool sysroot_overridden;
    bool runtime_dir_overridden;
    bool plugin_dir_overridden;
    bool config_dir_overridden;
    char sysroot[X3D_PATH_MAX];
    char vcache_driver_dir[X3D_PATH_MAX];
    char vcache_mode_path[X3D_PATH_MAX];
    char cpu_sysfs_dir[X3D_PATH_MAX];
    char proc_stat_path[X3D_PATH_MAX];
    char proc_cpuinfo_path[X3D_PATH_MAX];
    char runtime_dir[X3D_PATH_MAX];
    char ipc_socket_path[X3D_PATH_MAX];
    char plugin_dir[X3D_PATH_MAX];
    char config_dir[X3D_PATH_MAX];
} x3d_runtime_ctx_t;

void x3d_runtime_ctx_init_defaults(x3d_runtime_ctx_t *ctx);

int x3d_runtime_ctx_resolve(x3d_runtime_ctx_t *ctx,
                            int argc,
                            char *const argv[],
                            char *err_buf,
                            size_t err_size);

int x3d_runtime_ctx_resolve_opts(x3d_runtime_ctx_t *ctx,
                                 int argc,
                                 char *const argv[],
                                 bool ignore_unknown_args,
                                 char *err_buf,
                                 size_t err_size);

int x3d_runtime_ctx_rebind_sysroot(x3d_runtime_ctx_t *ctx,
                                   const char *sysroot);

int x3d_runtime_ctx_set_runtime_dir(x3d_runtime_ctx_t *ctx,
                                    const char *runtime_dir);

int x3d_runtime_ctx_parse_env_mode(const char *str, x3d_env_mode_t *out);

int x3d_runtime_ctx_parse_profile(const char *str,
                                  x3d_workbench_profile_t *out);

int x3d_runtime_ctx_parse_fault(const char *str, uint32_t *out_flag);

const char *x3d_env_mode_name(x3d_env_mode_t mode);

const char *x3d_profile_name(x3d_workbench_profile_t profile);

const x3d_hw_profile_spec_t *x3d_hw_profile_get(x3d_workbench_profile_t profile);

const x3d_hw_profile_spec_t *x3d_hw_profile_list(size_t *out_count);

const char *x3d_sys_bwrap_path(void);
const char *x3d_sys_proc_mount(void);
const char *x3d_sys_dev_mount(void);
const char *x3d_sys_usr_dir(void);
const char *x3d_sys_lib_dir(void);
const char *x3d_sys_lib64_dir(void);
const char *x3d_sys_tmp_dir(void);

#ifdef __cplusplus
}
#endif

#endif /* X3D_RUNTIME_CTX_H */
