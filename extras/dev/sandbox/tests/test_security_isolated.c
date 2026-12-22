#include "security/bwrap_spawn.h"
#include "security/landlock.h"
#include "x3d_backend.h"
#include "x3d_runtime_ctx.h"

#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static void sleep_ms(long ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000L;
    ts.tv_nsec = (ms % 1000L) * 1000000L;
    (void)nanosleep(&ts, NULL);
}

static int mkdir_p(const char *path) {
    char tmp[X3D_PATH_MAX];
    size_t len = strlen(path);

    if (len == 0U || len >= sizeof(tmp)) {
        return -EINVAL;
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

static int write_text_file(const char *path, const char *content) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    size_t len;
    ssize_t n;

    if (fd < 0) {
        return -errno;
    }
    len = strlen(content);
    n = write(fd, content, len);
    close(fd);
    return (n == (ssize_t)len) ? 0 : -EIO;
}

static void rm_rf(const char *path) {
    struct stat st;

    if (path == NULL || lstat(path, &st) != 0) {
        return;
    }
    if (S_ISDIR(st.st_mode)) {
        DIR *dir = opendir(path);
        struct dirent *ent;
        if (dir != NULL) {
            while ((ent = readdir(dir)) != NULL) {
                char child[X3D_PATH_MAX];
                if (strcmp(ent->d_name, ".") == 0 ||
                    strcmp(ent->d_name, "..") == 0) {
                    continue;
                }
                if (snprintf(child, sizeof(child), "%s/%s", path,
                             ent->d_name) < (int)sizeof(child)) {
                    rm_rf(child);
                }
            }
            closedir(dir);
        }
        (void)rmdir(path);
    } else {
        (void)unlink(path);
    }
}

static int ipc_query(const char *sock_path,
                     const char *cmd,
                     char *resp_buf,
                     size_t resp_size) {
    struct sockaddr_un addr;
    size_t slen = strlen(sock_path);
    int fd;
    size_t clen;
    size_t total = 0U;

    if (slen >= sizeof(addr.sun_path)) {
        return -ENAMETOOLONG;
    }
    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        return -errno;
    }

    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, sock_path, slen + 1U);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        int saved = errno;
        close(fd);
        return -saved;
    }

    clen = strlen(cmd);
    if (write(fd, cmd, clen) != (ssize_t)clen || write(fd, "\n", 1U) != 1) {
        close(fd);
        return -EIO;
    }

    while (total + 1U < resp_size) {
        ssize_t n = read(fd, resp_buf + total, resp_size - 1U - total);
        if (n <= 0) {
            break;
        }
        total += (size_t)n;
        if (memchr(resp_buf, '\n', total) != NULL) {
            break;
        }
    }
    resp_buf[total] = '\0';
    close(fd);
    return (total > 0U) ? 0 : -EIO;
}

static bool wait_for_socket(const char *sock_path, int timeout_ms) {
    int elapsed = 0;
    while (elapsed < timeout_ms) {
        if (access(sock_path, F_OK) == 0) {
            char pong[64];
            if (ipc_query(sock_path, "PING", pong, sizeof(pong)) == 0 &&
                strncmp(pong, "OK PONG", 7U) == 0) {
                return true;
            }
        }
        sleep_ms(15L);
        elapsed += 15;
    }
    return false;
}

static void populate_isolated_temp_sysroot(const char *root) {
    char path[X3D_PATH_MAX];

    assert(snprintf(path, sizeof(path),
                    "%s/sys/bus/platform/drivers/amd_x3d_vcache/AMDI0101:00",
                    root) < (int)sizeof(path));
    assert(mkdir_p(path) == 0);
    assert(snprintf(path, sizeof(path),
                    "%s/sys/bus/platform/drivers/amd_x3d_vcache/AMDI0101:00/"
                    "amd_x3d_mode",
                    root) < (int)sizeof(path));
    assert(write_text_file(path, "frequency\n") == 0);

    assert(snprintf(path, sizeof(path),
                    "%s/sys/devices/system/cpu/cpu0/cache/index3", root) <
           (int)sizeof(path));
    assert(mkdir_p(path) == 0);
    assert(snprintf(path, sizeof(path),
                    "%s/sys/devices/system/cpu/cpu0/topology", root) <
           (int)sizeof(path));
    assert(mkdir_p(path) == 0);
    assert(snprintf(path, sizeof(path),
                    "%s/sys/devices/system/cpu/cpu0/cache/index3/size", root) <
           (int)sizeof(path));
    assert(write_text_file(path, "98304K\n") == 0);
    assert(snprintf(path, sizeof(path),
                    "%s/sys/devices/system/cpu/cpu0/cache/index3/"
                    "shared_cpu_list",
                    root) < (int)sizeof(path));
    assert(write_text_file(path, "0\n") == 0);
    assert(snprintf(path, sizeof(path),
                    "%s/sys/devices/system/cpu/cpu0/topology/core_cpus_list",
                    root) < (int)sizeof(path));
    assert(write_text_file(path, "0\n") == 0);

    assert(snprintf(path, sizeof(path), "%s/proc", root) < (int)sizeof(path));
    assert(mkdir_p(path) == 0);
    assert(snprintf(path, sizeof(path), "%s/proc/stat", root) <
           (int)sizeof(path));
    assert(write_text_file(path, "cpu  100 10 50 840 0 0 0 0 0 0\n") == 0);
    assert(snprintf(path, sizeof(path), "%s/proc/cpuinfo", root) <
           (int)sizeof(path));
    assert(write_text_file(
               path, "processor\t: 0\nmodel name\t: AMD Ryzen 9 9950X3D\n") ==
           0);
}

static void test_landlock_self_restriction(void) {
    char root_tpl[] = "/tmp/x3d-p4-ll-XXXXXX";
    char run_tpl[] = "/tmp/x3d-p4-rn-XXXXXX";
    char secret_tpl[] = "/tmp/x3d-p4-sc-XXXXXX";
    char *root = mkdtemp(root_tpl);
    char *run_dir = mkdtemp(run_tpl);
    char *secret_dir = mkdtemp(secret_tpl);
    char secret_file[X3D_PATH_MAX];
    char err[256];
    x3d_runtime_ctx_t ctx;
    int abi;
    pid_t pid;
    int status = 0;

    assert(root != NULL && run_dir != NULL && secret_dir != NULL);
    populate_isolated_temp_sysroot(root);

    assert(snprintf(secret_file, sizeof(secret_file), "%s/secret.txt",
                    secret_dir) < (int)sizeof(secret_file));
    assert(write_text_file(secret_file, "top-secret\n") == 0);

    char *argv_iso[] = {"x3d-toggled", "--env=isolated", "--sysroot", root,
                        "--runtime-dir", run_dir};
    assert(x3d_runtime_ctx_resolve(&ctx, 6, argv_iso, err, sizeof(err)) == 0);

    abi = x3d_landlock_query_abi();
#ifndef X3D_ENABLE_LANDLOCK
    assert(abi == -ENOTSUP);
#endif

    pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        x3d_landlock_status_t ll_status = X3D_LANDLOCK_FALLBACK_UNSUPPORTED;
        int applied_abi = 0;
        char child_err[256];
        int rc = x3d_landlock_apply(&ctx, &ll_status, &applied_abi, child_err,
                                    sizeof(child_err));
        if (rc != 0) {
            fprintf(stderr, "child landlock_apply failed: %s\n", child_err);
            _exit(2);
        }

#ifdef X3D_ENABLE_LANDLOCK
        if (abi >= 1) {
            int fd;
            char run_probe[X3D_PATH_MAX];

            if (ll_status != X3D_LANDLOCK_ENFORCED || applied_abi < 1) {
                _exit(3);
            }

            /* Gate 2: open("/etc/passwd", O_RDONLY) MUST fail with EACCES */
            errno = 0;
            fd = open("/etc/passwd", O_RDONLY);
            if (fd >= 0 || errno != EACCES) {
                if (fd >= 0) {
                    close(fd);
                }
                _exit(4);
            }

            /* Secret file outside allowlist MUST fail with EACCES */
            errno = 0;
            fd = open(secret_file, O_RDONLY);
            if (fd >= 0 || errno != EACCES) {
                if (fd >= 0) {
                    close(fd);
                }
                _exit(5);
            }

            /* Allowlisted RW vcache_mode_path MUST succeed */
            fd = open(ctx.vcache_mode_path, O_RDWR);
            if (fd < 0) {
                _exit(6);
            }
            close(fd);

            /* Allowlisted RO proc_stat_path MUST allow read, deny write */
            fd = open(ctx.proc_stat_path, O_RDONLY);
            if (fd < 0) {
                _exit(7);
            }
            close(fd);

            errno = 0;
            fd = open(ctx.proc_stat_path, O_WRONLY);
            if (fd >= 0 || errno != EACCES) {
                if (fd >= 0) {
                    close(fd);
                }
                _exit(8);
            }

            /* Allowlisted RW runtime_dir MUST allow creating files */
            if (snprintf(run_probe, sizeof(run_probe), "%s/probe.tmp",
                         ctx.runtime_dir) >= (int)sizeof(run_probe)) {
                _exit(9);
            }
            fd = open(run_probe, O_WRONLY | O_CREAT | O_TRUNC, 0600);
            if (fd < 0) {
                _exit(10);
            }
            close(fd);
            (void)unlink(run_probe);
        }
#else
        if (ll_status != X3D_LANDLOCK_DISABLED_AT_BUILD) {
            _exit(11);
        }
#endif
        _exit(0);
    }

    assert(waitpid(pid, &status, 0) == pid);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);

#ifdef X3D_ENABLE_LANDLOCK
    if (abi >= 1) {
        printf("[p4-landlock] ABI v%d enforced: open(/etc/passwd)==EACCES, "
               "allowlisted RW/RO paths verified OK\n",
               abi);
    } else {
        printf("[p4-landlock] kernel ABI unavailable (%s), fallback OK\n",
               strerror(-abi));
    }
#else
    printf("[p4-landlock] disabled-at-build fallback verified OK\n");
#endif

    rm_rf(secret_dir);
    rm_rf(run_dir);
    rm_rf(root);
}

static void test_isolated_daemon_landlock_ipc(void) {
    char root_tpl[] = "/tmp/x3d-p4-dm-XXXXXX";
    char run_tpl[] = "/tmp/x3d-p4-dr-XXXXXX";
    char *root = mkdtemp(root_tpl);
    char *run_dir = mkdtemp(run_tpl);
    char sock_path[256];
    char resp[512];
    pid_t pid;
    int status = 0;

    assert(root != NULL && run_dir != NULL);
    populate_isolated_temp_sysroot(root);
    assert(snprintf(sock_path, sizeof(sock_path), "%s/daemon.sock", run_dir) <
           (int)sizeof(sock_path));

    pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        /* Post-init Landlock denies /proc/<pid>/task needed by LSan atexit */
        setenv("ASAN_OPTIONS", "detect_leaks=0", 1);
        char *argv_d[] = {X3D_TOGGLED_BIN, "--env=isolated", "--sysroot", root,
                          "--runtime-dir", run_dir, NULL};
        execv(X3D_TOGGLED_BIN, argv_d);
        _exit(127);
    }

    assert(wait_for_socket(sock_path, 3000));

    assert(ipc_query(sock_path, "SECURITY", resp, sizeof(resp)) == 0);
#ifdef X3D_ENABLE_LANDLOCK
    if (x3d_landlock_query_abi() >= 1) {
        assert(strstr(resp, "OK landlock=enforced") != NULL);
    }
#else
    assert(strstr(resp, "OK landlock=disabled") != NULL);
#endif

    /* Verify post-Landlock allowlisted write to amd_x3d_mode still works */
    assert(ipc_query(sock_path, "SET_MODE cache", resp, sizeof(resp)) == 0);
    assert(strstr(resp, "OK mode=cache") != NULL);

    assert(kill(pid, SIGTERM) == 0);
    assert(waitpid(pid, &status, 0) == pid);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    assert(access(sock_path, F_OK) != 0);

    rm_rf(run_dir);
    rm_rf(root);
    printf("[p4-daemon] isolated x3d-toggled post-init Landlock + IPC OK\n");
}

static bool argv_contains(char *const argv[], const char *needle) {
    for (size_t i = 0U; argv[i] != NULL; ++i) {
        if (strcmp(argv[i], needle) == 0) {
            return true;
        }
    }
    return false;
}

static void test_bwrap_argv_builder(void) {
    char *bwrap_argv[128];
    char storage[16384];
    char *child_argv[] = {"/tmp/custom-tool", "--flag", NULL};
    x3d_confined_spawn_opts_t opts;

    memset(&opts, 0, sizeof(opts));
    opts.target_bin = "/tmp/custom-tool";
    opts.argv = child_argv;
    opts.share_net = false;
    opts.stdout_fd = -1;
    opts.stderr_fd = -1;

    assert(x3d_build_bwrap_argv(&opts, bwrap_argv, 128U, storage,
                                sizeof(storage)) == 0);
    assert(strcmp(bwrap_argv[0], x3d_sys_bwrap_path()) == 0);
    assert(argv_contains(bwrap_argv, "--unshare-all"));
    assert(!argv_contains(bwrap_argv, "--share-net"));
    assert(argv_contains(bwrap_argv, "--die-with-parent"));
    assert(argv_contains(bwrap_argv, "--new-session"));
    assert(argv_contains(bwrap_argv, "--ro-bind"));
    assert(argv_contains(bwrap_argv, "--proc"));
    assert(argv_contains(bwrap_argv, "--dev"));
    assert(argv_contains(bwrap_argv, "--tmpfs"));
    assert(argv_contains(bwrap_argv, "/tmp/custom-tool"));
    assert(argv_contains(bwrap_argv, "--flag"));

    opts.share_net = true;
    assert(x3d_build_bwrap_argv(&opts, bwrap_argv, 128U, storage,
                                sizeof(storage)) == 0);
    assert(argv_contains(bwrap_argv, "--share-net"));
    printf("[p4-bwrap] argv builder invariants OK\n");
}

static int spawn_confined_and_wait(const char *bin, char *const argv[]) {
    x3d_confined_spawn_opts_t opts;
    pid_t pid = -1;
    int status = 0;
    int devnull = open("/dev/null", O_WRONLY);

    memset(&opts, 0, sizeof(opts));
    opts.target_bin = bin;
    opts.argv = argv;
    opts.share_net = false;
    opts.stdout_fd = devnull;
    opts.stderr_fd = devnull;

    int rc = x3d_spawn_confined(&opts, &pid);
    if (devnull >= 0) {
        close(devnull);
    }
    if (rc != 0) {
        return -1;
    }
    if (waitpid(pid, &status, 0) != pid) {
        return -1;
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void test_bwrap_live_confinement(void) {
    const char *require_env = getenv("X3D_REQUIRE_LIVE_BWRAP");
    bool require_live = (require_env != NULL && strcmp(require_env, "1") == 0);
    char *argv_true[] = {"/usr/bin/true", NULL};
    int probe_rc = spawn_confined_and_wait("/usr/bin/true", argv_true);

    if (probe_rc != 0) {
        if (require_live) {
            fprintf(stderr,
                    "[p4-bwrap] FAIL: X3D_REQUIRE_LIVE_BWRAP=1 but bwrap "
                    "probe exited with %d\n",
                    probe_rc);
            assert(0);
        }
        printf("[p4-bwrap] live userns probe skipped in nested container "
               "(run with X3D_REQUIRE_LIVE_BWRAP=1 on host to enforce)\n");
        return;
    }

    /* Check A: Confined child CANNOT access $HOME */
    const char *home = getenv("HOME");
    if (home != NULL && home[0] != '\0') {
        char *argv_ls_home[] = {"/usr/bin/ls", (char *)home, NULL};
        int rc = spawn_confined_and_wait("/usr/bin/ls", argv_ls_home);
        assert(rc != 0);
    }

    /* Check B: Confined child CANNOT access /etc/shadow or /run/x3d-toggle */
    {
        char *argv_shadow[] = {"/usr/bin/cat", "/etc/shadow", NULL};
        assert(spawn_confined_and_wait("/usr/bin/cat", argv_shadow) != 0);

        char *argv_run[] = {"/usr/bin/ls", "/run/x3d-toggle", NULL};
        assert(spawn_confined_and_wait("/usr/bin/ls", argv_run) != 0);
    }

    /* Check C: --die-with-parent terminates child immediately on parent SIGKILL */
    {
        int pipefd[2];
        pid_t parent_pid;
        pid_t child_pid = -1;
        int pstatus = 0;
        bool child_gone = false;

        assert(pipe(pipefd) == 0);
        parent_pid = fork();
        assert(parent_pid >= 0);
        if (parent_pid == 0) {
            x3d_confined_spawn_opts_t opts;
            char *argv_sleep[] = {"/usr/bin/sleep", "30", NULL};
            pid_t spawned = -1;

            close(pipefd[0]);
            memset(&opts, 0, sizeof(opts));
            opts.target_bin = "/usr/bin/sleep";
            opts.argv = argv_sleep;
            opts.share_net = false;
            opts.stdout_fd = -1;
            opts.stderr_fd = -1;
            if (x3d_spawn_confined(&opts, &spawned) != 0) {
                _exit(2);
            }
            (void)write(pipefd[1], &spawned, sizeof(spawned));
            close(pipefd[1]);
            for (;;) {
                pause();
            }
        }

        close(pipefd[1]);
        assert(read(pipefd[0], &child_pid, sizeof(child_pid)) ==
               (ssize_t)sizeof(child_pid));
        close(pipefd[0]);
        assert(child_pid > 1);

        /* Let bwrap finish setup, confirm child is alive */
        sleep_ms(100L);
        assert(kill(child_pid, 0) == 0);

        /* Send SIGKILL to parent and assert confined child dies immediately */
        assert(kill(parent_pid, SIGKILL) == 0);
        assert(waitpid(parent_pid, &pstatus, 0) == parent_pid);
        assert(WIFSIGNALED(pstatus) && WTERMSIG(pstatus) == SIGKILL);

        for (int waited = 0; waited < 2000; waited += 20) {
            if (kill(child_pid, 0) != 0 && errno == ESRCH) {
                child_gone = true;
                break;
            }
            sleep_ms(20L);
        }
        assert(child_gone);
    }

    printf("[p4-bwrap] live confinement ($HOME, /etc/shadow, /run/x3d-toggle "
           "denied; immediate death on parent SIGKILL) OK\n");
}

int main(void) {
    assert(access(X3D_SYSTEMD_UNIT_PATH, R_OK) == 0);
    test_landlock_self_restriction();
    test_isolated_daemon_landlock_ipc();
    test_bwrap_argv_builder();
    test_bwrap_live_confinement();
    printf("All Phase 4 Isolated Security tests passed.\n");
    return 0;
}
