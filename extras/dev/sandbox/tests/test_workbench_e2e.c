#include "x3d_backend.h"
#include "x3d_runtime_ctx.h"
#include "x3d_workbench.h"

#include <assert.h>
#include <errno.h>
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

static void clear_test_env(void) {
    unsetenv("X3D_TOGGLE_ENV");
    unsetenv("X3D_TOGGLE_RUNTIME_DIR");
    unsetenv("X3D_TOGGLE_PLUGIN_DIR");
    unsetenv("X3D_TOGGLE_CONFIG_DIR");
    unsetenv("X3D_TOGGLE_SYSROOT");
    unsetenv("X3D_TOGGLE_ALLOW_HW_WRITE");
    unsetenv("X3D_TOGGLE_STRICT_LOCKDOWN");
    unsetenv("X3D_TOGGLE_WORKBENCH_PROFILE");
    unsetenv("X3D_TOGGLE_HARDWARE");
    unsetenv("X3D_TOGGLE_INJECT_FAULT");
    unsetenv("INVOCATION_ID");
}

static void sleep_ms(long ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000L;
    ts.tv_nsec = (ms % 1000L) * 1000000L;
    (void)nanosleep(&ts, NULL);
}

static uint32_t mask_popcount(const uint64_t mask[4]) {
    uint32_t count = 0U;
    for (size_t i = 0U; i < 4U; ++i) {
        uint64_t v = mask[i];
        while (v != 0ULL) {
            v &= (v - 1ULL);
            count++;
        }
    }
    return count;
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

static void test_all_hardware_profiles_matrix(void) {
    size_t hw_count = 0U;
    const x3d_hw_profile_spec_t *hw_list = x3d_hw_profile_list(&hw_count);

    assert(hw_count == 8U);

    for (size_t i = 0U; i < hw_count; ++i) {
        const x3d_hw_profile_spec_t *spec = &hw_list[i];
        x3d_runtime_ctx_t ctx;
        x3d_backend_t backend;
        x3d_topology_t topo;
        x3d_ebpf_event_t ev_before;
        x3d_ebpf_event_t ev_after;
        size_t ev_count = 0U;
        char mode_buf[X3D_MODE_MAX_LEN];
        char err[256];
        char saved_root[X3D_PATH_MAX];
        char *argv_wb[] = {"x3d-toggled", "--env=workbench", "--hardware",
                           (char *)spec->name};

        clear_test_env();
        assert(x3d_runtime_ctx_resolve(&ctx, 4, argv_wb, err, sizeof(err)) ==
               0);
        assert(ctx.mode == X3D_ENV_WORKBENCH);
        assert(ctx.workbench_profile == spec->id);

        assert(x3d_backend_bind(&ctx, &backend) == 0);
        const char *wb_root = x3d_workbench_sysroot(&backend);
        assert(wb_root != NULL && wb_root[0] != '\0');
        assert(access(wb_root, F_OK) == 0);
        assert(strlen(wb_root) < sizeof(saved_root));
        memcpy(saved_root, wb_root, strlen(wb_root) + 1U);

        assert(backend.sysfs_ops->read_topology(backend.sysfs_impl, &topo) ==
               0);
        assert(topo.logical_cpus == spec->logical_cpus);
        assert(topo.physical_cores == spec->physical_cores);
        assert(topo.ccd_count == spec->ccd_count);
        assert(topo.has_vcache_driver == spec->has_vcache_driver);
        assert(topo.is_asymmetric_x3d == spec->is_asymmetric_x3d);
        assert(topo.is_symmetric_x3d == spec->is_symmetric_x3d);
        assert(strcmp(topo.cpu_model_name, spec->model_name) == 0);

        uint32_t expected_vc_ccds = 0U;
        for (uint32_t c = 0U; c < spec->ccd_count; ++c) {
            if (spec->ccd_l3_kb[c] >= 65536U) {
                expected_vc_ccds++;
            }
        }
        assert(topo.vcache_ccd_count == expected_vc_ccds);

        assert(backend.ebpf_ops->init(backend.ebpf_impl, &ctx) == 0);
        assert(backend.ebpf_ops->update_map(backend.ebpf_impl, 0U, 5ULL) == 0);
        assert(backend.ebpf_ops->attach(backend.ebpf_impl) == 0);
        assert(backend.ebpf_ops->poll_events(backend.ebpf_impl, &ev_before, 1U,
                                             100, &ev_count) == 0);
        assert(ev_count == 1U);
        assert(ev_before.timestamp_ns > 0ULL);
        assert(ev_before.dropped_events == 0ULL);

        if (spec->id == X3D_PROFILE_9950X3D2) {
            /* Dual 3D V-Cache: BOTH CCDs have 96MB L3, all 32 threads V-Cache */
            assert(topo.ccd_count == 2U);
            assert(topo.vcache_ccd_count == 2U);
            assert(topo.max_l3_kb == 98304U && topo.min_l3_kb == 98304U);
            assert(mask_popcount(topo.vcache_cpu_mask) == 32U);
            assert(mask_popcount(topo.freq_cpu_mask) == 0U);
            assert(backend.sysfs_ops->read_mode(backend.sysfs_impl, mode_buf,
                                                sizeof(mode_buf)) == 0);
            assert(strcmp(mode_buf, "dual-vcache") == 0);
            assert(backend.sysfs_ops->write_mode(backend.sysfs_impl, "cache") ==
                   -EOPNOTSUPP);
            assert(ev_before.vcache_residency_pct == 100U);
            assert(ev_before.freq_residency_pct == 0U);
        } else if (spec->is_asymmetric_x3d) {
            assert(topo.max_l3_kb == 98304U && topo.min_l3_kb == 32768U);
            assert(backend.sysfs_ops->read_mode(backend.sysfs_impl, mode_buf,
                                                sizeof(mode_buf)) == 0);
            assert(strcmp(mode_buf, "frequency") == 0);
            assert(ev_before.vcache_residency_pct < 50U);

            assert(backend.sysfs_ops->write_mode(backend.sysfs_impl, "cache") ==
                   0);
            assert(backend.sysfs_ops->read_mode(backend.sysfs_impl, mode_buf,
                                                sizeof(mode_buf)) == 0);
            assert(strcmp(mode_buf, "cache") == 0);

            assert(backend.ebpf_ops->poll_events(backend.ebpf_impl, &ev_after,
                                                 1U, 100, &ev_count) == 0);
            assert(ev_count == 1U);
            assert(ev_after.vcache_residency_pct >= 80U);
            assert(ev_after.target_ccd == 0U);
        } else if (spec->is_symmetric_x3d) {
            /* Single-CCD X3D (9800X3D, 7800X3D, 5800X3D) */
            assert(topo.ccd_count == 1U);
            assert(topo.vcache_ccd_count == 1U);
            assert(mask_popcount(topo.vcache_cpu_mask) == spec->logical_cpus);
            assert(backend.sysfs_ops->read_mode(backend.sysfs_impl, mode_buf,
                                                sizeof(mode_buf)) == 0);
            assert(strcmp(mode_buf, "vcache") == 0);
            assert(backend.sysfs_ops->write_mode(backend.sysfs_impl, "cache") ==
                   -EOPNOTSUPP);
            assert(ev_before.vcache_residency_pct == 100U);
        } else {
            /* non-x3d */
            assert(topo.vcache_ccd_count == 0U);
            assert(topo.max_l3_kb == 32768U);
            assert(mask_popcount(topo.vcache_cpu_mask) == 0U);
            assert(mask_popcount(topo.freq_cpu_mask) == spec->logical_cpus);
            assert(backend.sysfs_ops->read_mode(backend.sysfs_impl, mode_buf,
                                                sizeof(mode_buf)) == -ENOENT);
            assert(backend.sysfs_ops->write_mode(backend.sysfs_impl, "cache") ==
                   -EOPNOTSUPP);
            assert(ev_before.vcache_residency_pct == 0U);
            assert(ev_before.freq_residency_pct == 100U);
        }

        /* Verify CCD masks */
        for (uint32_t c = 0U; c < spec->ccd_count; ++c) {
            uint64_t ccd_mask[4] = {0ULL, 0ULL, 0ULL, 0ULL};
            assert(backend.sysfs_ops->read_ccd_mask(backend.sysfs_impl, c,
                                                    ccd_mask) == 0);
            assert(mask_popcount(ccd_mask) ==
                   spec->logical_cpus / spec->ccd_count);
        }

        printf("[wb-matrix] %-8s (%s): %uC/%uT ccds=%u vcache_ccds=%u "
               "l3=%u/%uK OK\n",
               spec->name, spec->arch_label, topo.physical_cores,
               topo.logical_cpus, topo.ccd_count, topo.vcache_ccd_count,
               topo.max_l3_kb, topo.min_l3_kb);

        x3d_backend_destroy(&backend);
        assert(access(saved_root, F_OK) != 0);
    }
}

static void test_fault_injection_matrix(void) {
    x3d_runtime_ctx_t ctx;
    x3d_backend_t backend;
    x3d_topology_t topo;
    x3d_ebpf_event_t ev1;
    x3d_ebpf_event_t ev2;
    size_t count = 0U;
    char mode_buf[X3D_MODE_MAX_LEN];
    char err[256];

    /* 1. eperm fault */
    clear_test_env();
    char *argv_eperm[] = {"x3d-toggled", "--env=workbench",
                          "--hardware=9950x3d", "--inject-fault=eperm"};
    assert(x3d_runtime_ctx_resolve(&ctx, 4, argv_eperm, err, sizeof(err)) == 0);
    assert(x3d_backend_bind(&ctx, &backend) == 0);
    assert(backend.sysfs_ops->write_mode(backend.sysfs_impl, "cache") ==
           -EPERM);
    assert(backend.sysfs_ops->read_mode(backend.sysfs_impl, mode_buf,
                                        sizeof(mode_buf)) == 0);
    assert(strcmp(mode_buf, "frequency") == 0);
    x3d_backend_destroy(&backend);

    /* 2. ebpf-drop fault */
    clear_test_env();
    char *argv_drop[] = {"x3d-toggled", "--env=workbench", "--hardware=9950x3d",
                         "--inject-fault=ebpf-drop"};
    assert(x3d_runtime_ctx_resolve(&ctx, 4, argv_drop, err, sizeof(err)) == 0);
    assert(x3d_backend_bind(&ctx, &backend) == 0);
    assert(backend.ebpf_ops->init(backend.ebpf_impl, &ctx) == 0);
    assert(backend.ebpf_ops->attach(backend.ebpf_impl) == 0);
    assert(backend.ebpf_ops->poll_events(backend.ebpf_impl, &ev1, 1U, 0,
                                         &count) == 0);
    assert(count == 1U && ev1.dropped_events > 0ULL);
    assert(backend.ebpf_ops->poll_events(backend.ebpf_impl, &ev2, 1U, 0,
                                         &count) == 0);
    assert(count == 1U && ev2.dropped_events > ev1.dropped_events);
    x3d_backend_destroy(&backend);

    /* 3. driver-missing fault */
    clear_test_env();
    char *argv_nodrv[] = {"x3d-toggled", "--env=workbench",
                          "--hardware=9950x3d",
                          "--inject-fault=driver-missing"};
    assert(x3d_runtime_ctx_resolve(&ctx, 4, argv_nodrv, err, sizeof(err)) == 0);
    assert(x3d_backend_bind(&ctx, &backend) == 0);
    assert(backend.sysfs_ops->read_topology(backend.sysfs_impl, &topo) == 0);
    assert(!topo.has_vcache_driver);
    assert(topo.is_asymmetric_x3d);
    assert(backend.sysfs_ops->read_mode(backend.sysfs_impl, mode_buf,
                                        sizeof(mode_buf)) == -ENOENT);
    assert(backend.sysfs_ops->write_mode(backend.sysfs_impl, "cache") ==
           -ENOENT);
    x3d_backend_destroy(&backend);
}

static pid_t spawn_daemon(char *const argv[]) {
    pid_t pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        execv(X3D_TOGGLED_BIN, argv);
        _exit(127);
    }
    return pid;
}

static void stop_daemon_and_assert_clean(pid_t pid,
                                         const char *sock_path,
                                         const char *run_dir) {
    int status = 0;

    assert(kill(pid, SIGTERM) == 0);
    assert(waitpid(pid, &status, 0) == pid);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    assert(access(sock_path, F_OK) != 0);
    (void)rmdir(run_dir);
}

static void test_daemon_ipc_e2e(void) {
    char resp[1024];
    int status = 0;

    /* 1. --list-hardware exits 0 */
    {
        char *argv_list[] = {X3D_TOGGLED_BIN, "--list-hardware", NULL};
        pid_t pid = spawn_daemon(argv_list);
        assert(waitpid(pid, &status, 0) == pid);
        assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }

    /* 2. Live workbench daemon on 9950x3d */
    {
        char run_tpl[] = "/tmp/x3d-e2e-XXXXXX";
        char *run_dir = mkdtemp(run_tpl);
        char sock_path[256];
        char *argv_d[] = {X3D_TOGGLED_BIN, "--env=workbench",
                          "--hardware=9950x3d", "--runtime-dir", run_dir, NULL};

        assert(run_dir != NULL);
        assert(snprintf(sock_path, sizeof(sock_path), "%s/daemon.sock",
                        run_dir) < (int)sizeof(sock_path));

        pid_t pid = spawn_daemon(argv_d);
        assert(wait_for_socket(sock_path, 3000));

        assert(ipc_query(sock_path, "STATUS", resp, sizeof(resp)) == 0);
        assert(strstr(resp, "env=workbench") != NULL);
        assert(strstr(resp, "profile=9950x3d") != NULL);
        assert(strstr(resp, "mode=frequency") != NULL);
        assert(strstr(resp, "ccds=2") != NULL);
        assert(strstr(resp, "vcache_ccds=1") != NULL);

        assert(ipc_query(sock_path, "TOPOLOGY", resp, sizeof(resp)) == 0);
        assert(strstr(resp, "logical_cpus=32") != NULL);
        assert(strstr(resp, "ppt=200") != NULL);

        assert(ipc_query(sock_path, "TELEMETRY", resp, sizeof(resp)) == 0);
        assert(strstr(resp, "OK ts=") != NULL);
        assert(strstr(resp, "comm=wb-9950x3d") != NULL);

        assert(ipc_query(sock_path, "SET_MODE cache", resp, sizeof(resp)) == 0);
        assert(strstr(resp, "OK mode=cache") != NULL);

        assert(ipc_query(sock_path, "STATUS", resp, sizeof(resp)) == 0);
        assert(strstr(resp, "mode=cache") != NULL);

        assert(ipc_query(sock_path, "LIST_HARDWARE", resp, sizeof(resp)) == 0);
        assert(strstr(resp, "9950x3d") != NULL);
        assert(strstr(resp, "9950x3d2") != NULL);
        assert(strstr(resp, "5800x3d") != NULL);
        assert(strstr(resp, "7800x3d") != NULL);

        stop_daemon_and_assert_clean(pid, sock_path, run_dir);
    }

    /* 3. Live workbench daemon on 9950x3d2 (dual 3D V-Cache) */
    {
        char run_tpl[] = "/tmp/x3d-e2e-XXXXXX";
        char *run_dir = mkdtemp(run_tpl);
        char sock_path[256];
        char *argv_d[] = {X3D_TOGGLED_BIN, "--env=workbench",
                          "--hardware=9950x3d2", "--runtime-dir", run_dir,
                          NULL};

        assert(run_dir != NULL);
        assert(snprintf(sock_path, sizeof(sock_path), "%s/daemon.sock",
                        run_dir) < (int)sizeof(sock_path));

        pid_t pid = spawn_daemon(argv_d);
        assert(wait_for_socket(sock_path, 3000));

        assert(ipc_query(sock_path, "STATUS", resp, sizeof(resp)) == 0);
        assert(strstr(resp, "profile=9950x3d2") != NULL);
        assert(strstr(resp, "mode=dual-vcache") != NULL);
        assert(strstr(resp, "ccds=2") != NULL);
        assert(strstr(resp, "vcache_ccds=2") != NULL);
        assert(strstr(resp, "symmetric=1") != NULL);
        assert(strstr(resp, "asymmetric=0") != NULL);

        assert(ipc_query(sock_path, "SET_MODE cache", resp, sizeof(resp)) == 0);
        assert(strstr(resp, "ERR EOPNOTSUPP") != NULL);

        stop_daemon_and_assert_clean(pid, sock_path, run_dir);
    }

    /* 4. Live workbench daemon on 5800x3d */
    {
        char run_tpl[] = "/tmp/x3d-e2e-XXXXXX";
        char *run_dir = mkdtemp(run_tpl);
        char sock_path[256];
        char *argv_d[] = {X3D_TOGGLED_BIN, "--env=workbench",
                          "--hardware=5800x3d", "--runtime-dir", run_dir, NULL};

        assert(run_dir != NULL);
        assert(snprintf(sock_path, sizeof(sock_path), "%s/daemon.sock",
                        run_dir) < (int)sizeof(sock_path));

        pid_t pid = spawn_daemon(argv_d);
        assert(wait_for_socket(sock_path, 3000));

        assert(ipc_query(sock_path, "STATUS", resp, sizeof(resp)) == 0);
        assert(strstr(resp, "profile=5800x3d") != NULL);
        assert(strstr(resp, "mode=vcache") != NULL);
        assert(strstr(resp, "ccds=1") != NULL);
        assert(strstr(resp, "vcache_ccds=1") != NULL);
        assert(strstr(resp, "5800X3D") != NULL);

        stop_daemon_and_assert_clean(pid, sock_path, run_dir);
    }

    /* 5. Live workbench daemon with injected faults (eperm + ebpf-drop) */
    {
        char run_tpl[] = "/tmp/x3d-e2e-XXXXXX";
        char *run_dir = mkdtemp(run_tpl);
        char sock_path[256];
        char *argv_d[] = {X3D_TOGGLED_BIN,
                          "--env=workbench",
                          "--hardware=9950x3d",
                          "--inject-fault=eperm,ebpf-drop",
                          "--runtime-dir",
                          run_dir,
                          NULL};

        assert(run_dir != NULL);
        assert(snprintf(sock_path, sizeof(sock_path), "%s/daemon.sock",
                        run_dir) < (int)sizeof(sock_path));

        pid_t pid = spawn_daemon(argv_d);
        assert(wait_for_socket(sock_path, 3000));

        assert(ipc_query(sock_path, "SET_MODE cache", resp, sizeof(resp)) == 0);
        assert(strstr(resp, "ERR EPERM") != NULL);

        assert(ipc_query(sock_path, "TELEMETRY", resp, sizeof(resp)) == 0);
        assert(strstr(resp, "dropped=0 ") == NULL);

        stop_daemon_and_assert_clean(pid, sock_path, run_dir);
    }
}

static void test_ui_host_smoke(void) {
#ifdef X3D_UX_HOST_BIN
    pid_t pid = fork();
    int status = 0;

    assert(pid >= 0);
    if (pid == 0) {
        char plugin_arg[X3D_PATH_MAX];
        char *argv_ui[5];

        setenv("QT_QPA_PLATFORM", "offscreen", 1);
        (void)snprintf(plugin_arg, sizeof(plugin_arg), "--plugin-dir=%s",
                       X3D_UX_PLUGIN_DIR);
        argv_ui[0] = (char *)X3D_UX_HOST_BIN;
        argv_ui[1] = "--backend=qt6";
        argv_ui[2] = plugin_arg;
        argv_ui[3] = "--parity-check";
        argv_ui[4] = NULL;
        execv(X3D_UX_HOST_BIN, argv_ui);
        _exit(127);
    }
    assert(waitpid(pid, &status, 0) == pid);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    printf("[ui-smoke] x3d-toggle-ux --backend=qt6 --parity-check OK\n");
#else
    printf("[ui-smoke] skipped (x3d-toggle-ux not built yet)\n");
#endif
}

int main(void) {
    test_all_hardware_profiles_matrix();
    test_fault_injection_matrix();
    test_daemon_ipc_e2e();
    test_ui_host_smoke();
    printf("All Phase 2 Workbench E2E tests passed.\n");
    return 0;
}
