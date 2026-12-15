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

static int run_capture(const char *bin,
                       char *const argv[],
                       char *out_buf,
                       size_t out_size,
                       int *exit_code_out) {
    int pipefd[2];
    pid_t pid;
    size_t total = 0U;
    int status = 0;

    if (pipe(pipefd) != 0) {
        return -errno;
    }

    pid = fork();
    if (pid < 0) {
        int saved = errno;
        close(pipefd[0]);
        close(pipefd[1]);
        return -saved;
    }

    if (pid == 0) {
        close(pipefd[0]);
        (void)dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);
        execv(bin, argv);
        _exit(127);
    }

    close(pipefd[1]);
    while (total + 1U < out_size) {
        ssize_t n = read(pipefd[0], out_buf + total, out_size - 1U - total);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (n == 0) {
            break;
        }
        total += (size_t)n;
    }
    out_buf[total] = '\0';
    close(pipefd[0]);

    if (waitpid(pid, &status, 0) != pid) {
        return -errno;
    }
    if (exit_code_out != NULL) {
        *exit_code_out = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    }
    return 0;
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
        sleep_ms(20L);
        elapsed += 20;
    }
    return false;
}

static void test_rpath_and_zero_dbus(void) {
    char out[16384];
    int code = -1;

    char *argv_daemon[] = {"/usr/bin/readelf", "-d", X3D_TOGGLED_BIN, NULL};
    assert(run_capture("/usr/bin/readelf", argv_daemon, out, sizeof(out),
                       &code) == 0);
    assert(code == 0);
    assert(strstr(out, "$ORIGIN:$ORIGIN/../lib") != NULL ||
           strstr(out, "$ORIGIN") != NULL);
    assert(strstr(out, "dbus") == NULL);

#ifdef X3D_UX_HOST_BIN
    char *argv_ux[] = {"/usr/bin/readelf", "-d", (char *)X3D_UX_HOST_BIN, NULL};
    assert(run_capture("/usr/bin/readelf", argv_ux, out, sizeof(out), &code) ==
           0);
    assert(code == 0);
    assert(strstr(out, "$ORIGIN:$ORIGIN/../lib") != NULL);
    assert(strstr(out, "libQt6") == NULL);
    assert(strstr(out, "libgtk") == NULL);
    assert(strstr(out, "libdbus") == NULL);
    printf("[p3-rpath] x3d-toggled and x3d-toggle-ux $ORIGIN RPATH & zero "
           "toolkit/IPC-bus linkage OK\n");
#endif
}

static void test_immutable_overlay_and_coexistence(void) {
    char xdg_tpl[] = "/tmp/x3d-p3-xdg-XXXXXX";
    char cfg_tpl[] = "/tmp/x3d-p3-cfg-XXXXXX";
    char plg_tpl[] = "/tmp/x3d-p3-plg-XXXXXX";
    char *xdg_dir = mkdtemp(xdg_tpl);
    char *cfg_dir = mkdtemp(cfg_tpl);
    char *plg_dir = mkdtemp(plg_tpl);
    char dev_sock[256];
    char resp[1024];
    char host_mode_before[X3D_MODE_MAX_LEN] = "";
    char host_mode_after[X3D_MODE_MAX_LEN] = "";
    bool has_host_mode = false;
    pid_t prod_pid = -1;
#ifdef X3D_ENABLE_WORKBENCH
    char prod_tpl[] = "/tmp/x3d-p3-prd-XXXXXX";
#endif
    char *prod_dir = NULL;
    char prod_sock[256] = "";

    assert(xdg_dir != NULL && cfg_dir != NULL && plg_dir != NULL);
    assert(snprintf(dev_sock, sizeof(dev_sock), "%s/x3d-toggle-dev/daemon.sock",
                    xdg_dir) < (int)sizeof(dev_sock));

    /* Capture host vcache mode before test (read-only) */
    {
        x3d_runtime_ctx_t host_ctx;
        x3d_backend_t host_be;
        char err[128];
        char *argv_h[] = {"x3d-toggled", "--env=immutable"};
        assert(x3d_runtime_ctx_resolve(&host_ctx, 2, argv_h, err,
                                       sizeof(err)) == 0);
        assert(x3d_backend_bind(&host_ctx, &host_be) == 0);
        if (host_be.sysfs_ops->read_mode(host_be.sysfs_impl, host_mode_before,
                                         sizeof(host_mode_before)) == 0) {
            has_host_mode = true;
        }
        x3d_backend_destroy(&host_be);
    }

#ifdef X3D_ENABLE_WORKBENCH
    /* Start a concurrent simulated production daemon on a separate socket */
    prod_dir = mkdtemp(prod_tpl);
    assert(prod_dir != NULL);
    assert(snprintf(prod_sock, sizeof(prod_sock), "%s/daemon.sock", prod_dir) <
           (int)sizeof(prod_sock));
    prod_pid = fork();
    assert(prod_pid >= 0);
    if (prod_pid == 0) {
        char *argv_p[] = {X3D_TOGGLED_BIN, "--env=workbench",
                          "--hardware=9950x3d", "--runtime-dir", prod_dir,
                          NULL};
        execv(X3D_TOGGLED_BIN, argv_p);
        _exit(127);
    }
    assert(wait_for_socket(prod_sock, 3000));
#endif

    /* Launch immutable dev daemon relying purely on XDG_RUNTIME_DIR */
    pid_t dev_pid = fork();
    assert(dev_pid >= 0);
    if (dev_pid == 0) {
        unsetenv("X3D_TOGGLE_RUNTIME_DIR");
        unsetenv("X3D_TOGGLE_CONFIG_DIR");
        unsetenv("X3D_TOGGLE_ENV");
        unsetenv("INVOCATION_ID");
        setenv("XDG_RUNTIME_DIR", xdg_dir, 1);
        setenv("XDG_CACHE_HOME", cfg_dir, 1);
        char *argv_d[] = {X3D_TOGGLED_BIN, "--env=immutable", NULL};
        execv(X3D_TOGGLED_BIN, argv_d);
        _exit(127);
    }
    assert(wait_for_socket(dev_sock, 3000));

    /* Verify immutable STATUS & telemetry-only write interception */
    assert(ipc_query(dev_sock, "STATUS", resp, sizeof(resp)) == 0);
    assert(strstr(resp, "OK env=immutable") != NULL);

    assert(ipc_query(dev_sock, "SET_MODE cache", resp, sizeof(resp)) == 0);
    assert(strstr(resp, "OK mode=") != NULL);

    if (has_host_mode) {
        x3d_runtime_ctx_t host_ctx;
        x3d_backend_t host_be;
        char err[128];
        char *argv_h[] = {"x3d-toggled", "--env=immutable"};
        assert(x3d_runtime_ctx_resolve(&host_ctx, 2, argv_h, err,
                                       sizeof(err)) == 0);
        assert(x3d_backend_bind(&host_ctx, &host_be) == 0);
        assert(host_be.sysfs_ops->read_mode(host_be.sysfs_impl, host_mode_after,
                                            sizeof(host_mode_after)) == 0);
        assert(strcmp(host_mode_before, host_mode_after) == 0);
        x3d_backend_destroy(&host_be);
    }

#ifdef X3D_UX_HOST_BIN
    /* Stage local overlay plugin symlinks in isolated temp plugin dir */
    {
        char src_qt[X3D_PATH_MAX];
        char dst_qt[X3D_PATH_MAX];
        char src_gtk[X3D_PATH_MAX];
        char dst_gtk[X3D_PATH_MAX];
        char plugin_arg[X3D_PATH_MAX];
        char expected_qt[X3D_PATH_MAX];
        char expected_sock[512];
        char out[4096];
        int code = -1;

        assert(snprintf(src_qt, sizeof(src_qt), "%s/libui_backend_qt6.so",
                        X3D_UX_PLUGIN_DIR) < (int)sizeof(src_qt));
        assert(snprintf(dst_qt, sizeof(dst_qt), "%s/libui_backend_qt6.so",
                        plg_dir) < (int)sizeof(dst_qt));
        assert(symlink(src_qt, dst_qt) == 0);

        assert(snprintf(plugin_arg, sizeof(plugin_arg), "--plugin-dir=%s",
                        plg_dir) < (int)sizeof(plugin_arg));
        assert(snprintf(expected_qt, sizeof(expected_qt),
                        "UX_LOADED_PLUGIN=%s", dst_qt) <
               (int)sizeof(expected_qt));
        assert(snprintf(expected_sock, sizeof(expected_sock),
                        "UX_IPC_SOCKET=%s", dev_sock) <
               (int)sizeof(expected_sock));

        /* Test Qt6 local overlay plugin + XDG_RUNTIME_DIR IPC */
        setenv("XDG_RUNTIME_DIR", xdg_dir, 1);
        setenv("XDG_CACHE_HOME", cfg_dir, 1);
        setenv("QT_QPA_PLATFORM", "offscreen", 1);
        unsetenv("X3D_TOGGLE_RUNTIME_DIR");

        char *argv_qt[] = {(char *)X3D_UX_HOST_BIN, "--env=immutable",
                           "--backend=qt6", plugin_arg, "--ipc-probe", NULL};
        assert(run_capture(X3D_UX_HOST_BIN, argv_qt, out, sizeof(out), &code) ==
               0);
        assert(code == 0);
        assert(strstr(out, "UX_ENV=immutable") != NULL);
        assert(strstr(out, "UX_BACKEND=qt6") != NULL);
        assert(strstr(out, expected_qt) != NULL);
        assert(strstr(out, expected_sock) != NULL);
        assert(strstr(out, "UX_IPC_STATUS=OK env=immutable") != NULL);
        printf("[p3-overlay] Qt6 local plugin + XDG_RUNTIME_DIR IPC OK\n");

        /* Test GTK4 local overlay plugin + XDG_RUNTIME_DIR IPC (broadway) */
        assert(snprintf(src_gtk, sizeof(src_gtk), "%s/libui_backend_gtk4.so",
                        X3D_UX_PLUGIN_DIR) < (int)sizeof(src_gtk));
        assert(snprintf(dst_gtk, sizeof(dst_gtk), "%s/libui_backend_gtk4.so",
                        plg_dir) < (int)sizeof(dst_gtk));
        if (access(src_gtk, R_OK) == 0 &&
            access("/usr/bin/gtk4-broadwayd", X_OK) == 0) {
            char bwd_tpl[] = "/tmp/x3d-p3-bwd-XXXXXX";
            char *bwd_dir = mkdtemp(bwd_tpl);
            char bwd_sock[256];
            char expected_gtk[X3D_PATH_MAX];
            char lsan_env[X3D_PATH_MAX];
            pid_t bwd_pid;

            assert(bwd_dir != NULL);
            assert(symlink(src_gtk, dst_gtk) == 0);
            assert(snprintf(bwd_sock, sizeof(bwd_sock), "%s/httpd.sock",
                            bwd_dir) < (int)sizeof(bwd_sock));
            assert(snprintf(expected_gtk, sizeof(expected_gtk),
                            "UX_LOADED_PLUGIN=%s", dst_gtk) <
                   (int)sizeof(expected_gtk));

            bwd_pid = fork();
            assert(bwd_pid >= 0);
            if (bwd_pid == 0) {
                char *argv_bwd[] = {"/usr/bin/gtk4-broadwayd", "-u", bwd_sock,
                                    ":62", NULL};
                execv("/usr/bin/gtk4-broadwayd", argv_bwd);
                _exit(127);
            }
            sleep_ms(120L);

            setenv("GDK_BACKEND", "broadway", 1);
            setenv("BROADWAY_DISPLAY", ":62", 1);
            if (access(X3D_UX_LSAN_SUPP, R_OK) == 0) {
                assert(snprintf(lsan_env, sizeof(lsan_env), "suppressions=%s",
                                X3D_UX_LSAN_SUPP) < (int)sizeof(lsan_env));
                setenv("LSAN_OPTIONS", lsan_env, 1);
            }

            char *argv_gtk[] = {(char *)X3D_UX_HOST_BIN, "--env=immutable",
                                "--backend=gtk4", plugin_arg, "--ipc-probe",
                                NULL};
            assert(run_capture(X3D_UX_HOST_BIN, argv_gtk, out, sizeof(out),
                               &code) == 0);
            assert(code == 0);
            assert(strstr(out, "UX_BACKEND=gtk4") != NULL);
            assert(strstr(out, expected_gtk) != NULL);
            assert(strstr(out, expected_sock) != NULL);
            assert(strstr(out, "UX_IPC_STATUS=OK env=immutable") != NULL);

            (void)kill(bwd_pid, SIGTERM);
            (void)waitpid(bwd_pid, NULL, 0);
            unsetenv("GDK_BACKEND");
            unsetenv("BROADWAY_DISPLAY");
            unsetenv("LSAN_OPTIONS");
            rm_rf(bwd_dir);
            printf("[p3-overlay] GTK4 local plugin + XDG_RUNTIME_DIR IPC OK\n");
        }
    }
#endif

    /* Verify concurrent simulated production daemon remained unaffected */
    if (prod_pid > 0) {
        int pstatus = 0;
        assert(ipc_query(prod_sock, "STATUS", resp, sizeof(resp)) == 0);
        assert(strstr(resp, "OK env=workbench") != NULL);
        assert(kill(prod_pid, SIGTERM) == 0);
        assert(waitpid(prod_pid, &pstatus, 0) == prod_pid);
        assert(WIFEXITED(pstatus) && WEXITSTATUS(pstatus) == 0);
        rm_rf(prod_dir);
    }

    /* Cleanly stop dev immutable daemon */
    {
        int dstatus = 0;
        assert(kill(dev_pid, SIGTERM) == 0);
        assert(waitpid(dev_pid, &dstatus, 0) == dev_pid);
        assert(WIFEXITED(dstatus) && WEXITSTATUS(dstatus) == 0);
        assert(access(dev_sock, F_OK) != 0);
    }

    rm_rf(plg_dir);
    rm_rf(cfg_dir);
    rm_rf(xdg_dir);
}

static void test_dev_immutable_script_check(void) {
#ifdef X3D_UX_HOST_BIN
    char xdg_tpl[] = "/tmp/x3d-p3-scr-XXXXXX";
    char *xdg_dir = mkdtemp(xdg_tpl);
    char out[4096];
    int code = -1;

    assert(xdg_dir != NULL);
    setenv("XDG_RUNTIME_DIR", xdg_dir, 1);
    setenv("XDG_CACHE_HOME", xdg_dir, 1);

    char *argv_scr[] = {(char *)X3D_DEV_IMMUTABLE_SCRIPT, "--check",
                        "--no-build", "--backend=qt6", NULL};
    assert(run_capture(X3D_DEV_IMMUTABLE_SCRIPT, argv_scr, out, sizeof(out),
                       &code) == 0);
    assert(code == 0);
    assert(strstr(out, "[dev-immutable] check PASS") != NULL);
    rm_rf(xdg_dir);
    printf("[p3-script] dev-immutable.sh --check --no-build OK\n");
#endif
}

int main(void) {
    test_rpath_and_zero_dbus();
    test_immutable_overlay_and_coexistence();
    test_dev_immutable_script_check();
    printf("All Phase 3 Immutable Overlay tests passed.\n");
    return 0;
}
