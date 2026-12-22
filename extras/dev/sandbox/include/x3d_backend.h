#ifndef X3D_BACKEND_H
#define X3D_BACKEND_H

#include "x3d_runtime_ctx.h"

#ifdef __cplusplus
extern "C" {
#endif

#define X3D_MAX_CPUS 256U
#define X3D_MAX_CCDS 16U
#define X3D_MODE_MAX_LEN 32U

typedef enum x3d_vcache_mode {
    X3D_MODE_UNKNOWN = 0,
    X3D_MODE_FREQUENCY = 1,
    X3D_MODE_CACHE = 2,
    X3D_MODE_VCACHE = 3,
    X3D_MODE_DUAL_VCACHE = 4
} x3d_vcache_mode_t;

typedef struct x3d_cpu_info {
    uint32_t cpu_id;
    uint32_t core_id;
    uint32_t ccd_id;
    uint32_t l3_size_kb;
    bool is_vcache;
} x3d_cpu_info_t;

typedef struct x3d_topology {
    uint32_t logical_cpus;
    uint32_t physical_cores;
    uint32_t ccd_count;
    uint32_t vcache_ccd_count;
    uint64_t vcache_cpu_mask[4];
    uint64_t freq_cpu_mask[4];
    uint32_t max_l3_kb;
    uint32_t min_l3_kb;
    bool has_vcache_driver;
    bool is_asymmetric_x3d;
    bool is_symmetric_x3d;
    char cpu_model_name[128];
    x3d_cpu_info_t cpus[X3D_MAX_CPUS];
} x3d_topology_t;

typedef struct x3d_ebpf_event {
    uint64_t timestamp_ns;
    uint32_t pid;
    uint32_t target_ccd;
    uint32_t vcache_residency_pct;
    uint32_t freq_residency_pct;
    uint64_t mode_switch_latency_us;
    uint64_t dropped_events;
    char comm[32];
} x3d_ebpf_event_t;

typedef struct x3d_sysfs_ops {
    int (*read_mode)(void *impl, char *buf, size_t buf_len);
    int (*write_mode)(void *impl, const char *mode);
    int (*read_topology)(void *impl, x3d_topology_t *out_topo);
    int (*read_ccd_mask)(void *impl, uint32_t ccd_id, uint64_t mask_out[4]);
    void (*destroy)(void *impl);
} x3d_sysfs_ops_t;

typedef struct x3d_ebpf_ops {
    int (*init)(void *impl, const x3d_runtime_ctx_t *ctx);
    int (*attach)(void *impl);
    int (*poll_events)(void *impl,
                       x3d_ebpf_event_t *events,
                       size_t max_events,
                       int timeout_ms,
                       size_t *out_count);
    int (*update_map)(void *impl, uint32_t key, uint64_t value);
    void (*shutdown)(void *impl);
} x3d_ebpf_ops_t;

typedef struct x3d_backend {
    x3d_env_mode_t mode;
    const x3d_sysfs_ops_t *sysfs_ops;
    void *sysfs_impl;
    const x3d_ebpf_ops_t *ebpf_ops;
    void *ebpf_impl;
} x3d_backend_t;

typedef int (*x3d_backend_factory_fn)(const x3d_runtime_ctx_t *ctx,
                                      x3d_backend_t *out);

int x3d_backend_bind_linux(const x3d_runtime_ctx_t *ctx, x3d_backend_t *out);

void x3d_backend_register_workbench(x3d_backend_factory_fn factory);

int x3d_backend_bind(const x3d_runtime_ctx_t *ctx, x3d_backend_t *out);

void x3d_backend_destroy(x3d_backend_t *backend);

x3d_vcache_mode_t x3d_vcache_mode_parse(const char *str);

const char *x3d_vcache_mode_name(x3d_vcache_mode_t mode);

bool x3d_cpumask_test(const uint64_t mask[4], uint32_t cpu);

void x3d_cpumask_set(uint64_t mask[4], uint32_t cpu);

#ifdef __cplusplus
}
#endif

#endif /* X3D_BACKEND_H */
