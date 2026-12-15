#include "security/bwrap_spawn.h"
#include "x3d_libc_util.h"
#include "x3d_runtime_ctx.h"

#define X3D_BWRAP_MAX_ARGS 128U
#define X3D_BWRAP_STORAGE_CAP 16384U

static int push_arg(char **argv_out,
                    size_t argv_cap,
                    size_t *argc_io,
                    char *storage,
                    size_t storage_cap,
                    size_t *used_io,
                    const char *str) {
    size_t len;

    if (str == NULL) {
        return -EINVAL;
    }
    if (*argc_io + 1U >= argv_cap) {
        return -E2BIG;
    }
    len = strlen(str);
    if (*used_io + len + 1U > storage_cap) {
        return -ENAMETOOLONG;
    }

    memcpy(storage + *used_io, str, len + 1U);
    argv_out[*argc_io] = storage + *used_io;
    *used_io += len + 1U;
    *argc_io += 1U;
    return 0;
}

static int push_lib_mount(const char *lib_dir,
                          char **argv_out,
                          size_t argv_cap,
                          size_t *argc_io,
                          char *storage,
                          size_t storage_cap,
                          size_t *used_io) {
    struct stat st;
    int rc;

    if (lstat(lib_dir, &st) != 0) {
        return 0;
    }

    if (S_ISLNK(st.st_mode)) {
        char link_target[X3D_PATH_MAX];
        ssize_t n = readlink(lib_dir, link_target, sizeof(link_target) - 1U);
        if (n <= 0) {
            return 0;
        }
        link_target[n] = '\0';

        rc = push_arg(argv_out, argv_cap, argc_io, storage, storage_cap,
                      used_io, "--symlink");
        if (rc != 0) {
            return rc;
        }
        rc = push_arg(argv_out, argv_cap, argc_io, storage, storage_cap,
                      used_io, link_target);
        if (rc != 0) {
            return rc;
        }
        return push_arg(argv_out, argv_cap, argc_io, storage, storage_cap,
                        used_io, lib_dir);
    }

    if (S_ISDIR(st.st_mode)) {
        rc = push_arg(argv_out, argv_cap, argc_io, storage, storage_cap,
                      used_io, "--ro-bind");
        if (rc != 0) {
            return rc;
        }
        rc = push_arg(argv_out, argv_cap, argc_io, storage, storage_cap,
                      used_io, lib_dir);
        if (rc != 0) {
            return rc;
        }
        return push_arg(argv_out, argv_cap, argc_io, storage, storage_cap,
                        used_io, lib_dir);
    }

    return 0;
}

static bool path_is_under_dir(const char *path, const char *dir) {
    size_t dir_len = strlen(dir);
    return strncmp(path, dir, dir_len) == 0 && path[dir_len] == '/';
}

int x3d_build_bwrap_argv(const x3d_confined_spawn_opts_t *opts,
                         char **argv_out,
                         size_t argv_cap,
                         char *storage,
                         size_t storage_cap) {
    size_t argc = 0U;
    size_t used = 0U;
    char resolved_buf[X3D_PATH_MAX];
    const char *target_path;
    const char *usr_dir = x3d_sys_usr_dir();
    int rc;

    if (opts == NULL || opts->target_bin == NULL ||
        opts->target_bin[0] == '\0' || argv_out == NULL || argv_cap < 24U ||
        storage == NULL || storage_cap == 0U) {
        return -EINVAL;
    }

    if (x3d_resolve_path(opts->target_bin, resolved_buf,
                         sizeof(resolved_buf)) == 0) {
        target_path = resolved_buf;
    } else {
        target_path = opts->target_bin;
    }

    rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                  x3d_sys_bwrap_path());
    if (rc != 0) {
        return rc;
    }

    rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                  "--unshare-all");
    if (rc != 0) {
        return rc;
    }

    if (opts->share_net) {
        rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                      "--share-net");
        if (rc != 0) {
            return rc;
        }
    }

    rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                  "--die-with-parent");
    if (rc != 0) {
        return rc;
    }

    rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                  "--new-session");
    if (rc != 0) {
        return rc;
    }

    rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                  "--ro-bind");
    if (rc != 0) {
        return rc;
    }
    rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                  usr_dir);
    if (rc != 0) {
        return rc;
    }
    rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                  usr_dir);
    if (rc != 0) {
        return rc;
    }

    rc = push_lib_mount(x3d_sys_lib_dir(), argv_out, argv_cap, &argc, storage,
                        storage_cap, &used);
    if (rc != 0) {
        return rc;
    }

    rc = push_lib_mount(x3d_sys_lib64_dir(), argv_out, argv_cap, &argc, storage,
                        storage_cap, &used);
    if (rc != 0) {
        return rc;
    }

    rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                  "--proc");
    if (rc != 0) {
        return rc;
    }
    rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                  x3d_sys_proc_mount());
    if (rc != 0) {
        return rc;
    }

    rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                  "--dev");
    if (rc != 0) {
        return rc;
    }
    rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                  x3d_sys_dev_mount());
    if (rc != 0) {
        return rc;
    }

    rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                  "--tmpfs");
    if (rc != 0) {
        return rc;
    }
    rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                  x3d_sys_tmp_dir());
    if (rc != 0) {
        return rc;
    }

    if (!path_is_under_dir(target_path, usr_dir)) {
        rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                      "--ro-bind");
        if (rc != 0) {
            return rc;
        }
        rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                      target_path);
        if (rc != 0) {
            return rc;
        }
        rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                      target_path);
        if (rc != 0) {
            return rc;
        }
    }

    rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used, "--");
    if (rc != 0) {
        return rc;
    }

    rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap, &used,
                  target_path);
    if (rc != 0) {
        return rc;
    }

    if (opts->argv != NULL) {
        for (size_t i = 1U; opts->argv[i] != NULL; ++i) {
            rc = push_arg(argv_out, argv_cap, &argc, storage, storage_cap,
                          &used, opts->argv[i]);
            if (rc != 0) {
                return rc;
            }
        }
    }

    argv_out[argc] = NULL;
    return 0;
}

int x3d_spawn_confined(const x3d_confined_spawn_opts_t *opts, pid_t *pid_out) {
    char *bwrap_argv[X3D_BWRAP_MAX_ARGS];
    char storage[X3D_BWRAP_STORAGE_CAP];
    static char env_path[] = "PATH=/usr/bin:/bin";
    static char env_lc[] = "LC_ALL=C";
    char *const default_envp[] = {env_path, env_lc, NULL};
    char *const *child_envp;
    const char *bwrap_bin = x3d_sys_bwrap_path();
    pid_t pid;
    int rc;

    if (opts == NULL || opts->target_bin == NULL || pid_out == NULL) {
        return -EINVAL;
    }
    if (access(bwrap_bin, X_OK) != 0) {
        return -errno;
    }

    rc = x3d_build_bwrap_argv(opts, bwrap_argv, X3D_BWRAP_MAX_ARGS, storage,
                              sizeof(storage));
    if (rc != 0) {
        return rc;
    }

    child_envp = (opts->envp != NULL) ? opts->envp : default_envp;

    pid = fork();
    if (pid < 0) {
        return (pid < -1) ? (int)pid : -errno;
    }
    if (pid == 0) {
        if (opts->stdout_fd >= 0) {
            (void)dup2(opts->stdout_fd, FILENO_STDOUT);
            if (opts->stdout_fd > FILENO_STDERR) {
                close(opts->stdout_fd);
            }
        }
        if (opts->stderr_fd >= 0) {
            (void)dup2(opts->stderr_fd, FILENO_STDERR);
            if (opts->stderr_fd > FILENO_STDERR &&
                opts->stderr_fd != opts->stdout_fd) {
                close(opts->stderr_fd);
            }
        }
        execve(bwrap_bin, bwrap_argv, child_envp);
        _exit(127);
    }

    *pid_out = pid;
    return 0;
}
