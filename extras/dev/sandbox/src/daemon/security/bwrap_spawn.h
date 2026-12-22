#ifndef X3D_SECURITY_BWRAP_SPAWN_H
#define X3D_SECURITY_BWRAP_SPAWN_H

#include "libc.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct x3d_confined_spawn_opts {
    const char *target_bin;
    char *const *argv;
    char *const *envp;
    bool share_net;
    int stdout_fd;
    int stderr_fd;
} x3d_confined_spawn_opts_t;

int x3d_build_bwrap_argv(const x3d_confined_spawn_opts_t *opts,
                         char **argv_out,
                         size_t argv_cap,
                         char *storage,
                         size_t storage_cap);

int x3d_spawn_confined(const x3d_confined_spawn_opts_t *opts, pid_t *pid_out);

#ifdef __cplusplus
}
#endif

#endif /* X3D_SECURITY_BWRAP_SPAWN_H */
