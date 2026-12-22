#ifndef X3D_WORKBENCH_H
#define X3D_WORKBENCH_H

#include "x3d_backend.h"

#ifdef __cplusplus
extern "C" {
#endif

int x3d_workbench_bind(const x3d_runtime_ctx_t *ctx, x3d_backend_t *out);

const char *x3d_workbench_sysroot(const x3d_backend_t *backend);

int x3d_mock_sysfs_create(const x3d_runtime_ctx_t *ctx,
                          const x3d_sysfs_ops_t **ops_out,
                          void **impl_out,
                          x3d_runtime_ctx_t *bound_ctx_out);

const char *x3d_mock_sysfs_root(const void *impl);

int x3d_mock_sysfs_current_mode(const void *impl, char *buf, size_t buf_len);

int x3d_mock_ebpf_create(const x3d_runtime_ctx_t *ctx,
                         const void *sysfs_impl,
                         const x3d_ebpf_ops_t **ops_out,
                         void **impl_out);

#ifdef __cplusplus
}
#endif

#endif /* X3D_WORKBENCH_H */
