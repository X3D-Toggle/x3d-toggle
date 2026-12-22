#ifndef X3D_SECURITY_LANDLOCK_H
#define X3D_SECURITY_LANDLOCK_H

#include "x3d_runtime_ctx.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum x3d_landlock_status {
    X3D_LANDLOCK_ENFORCED = 0,
    X3D_LANDLOCK_FALLBACK_UNSUPPORTED = 1,
    X3D_LANDLOCK_DISABLED_AT_BUILD = 2
} x3d_landlock_status_t;

int x3d_landlock_query_abi(void);

int x3d_landlock_apply(const x3d_runtime_ctx_t *ctx,
                       x3d_landlock_status_t *status_out,
                       int *abi_out,
                       char *err_buf,
                       size_t err_size);

const char *x3d_landlock_status_name(x3d_landlock_status_t status);

#ifdef __cplusplus
}
#endif

#endif /* X3D_SECURITY_LANDLOCK_H */
