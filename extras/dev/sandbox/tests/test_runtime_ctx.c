#include "x3d_backend.h"
#include "x3d_runtime_ctx.h"

#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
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
    unsetenv("XDG_RUNTIME_DIR");
    unsetenv("XDG_CACHE_HOME");
}

static int mkdir_p(const char *path) {
    char tmp[X3D_PATH_MAX];
    size_t len;

    len = strlen(path);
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

    if (lstat(path, &st) != 0) {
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

static void test_mode_precedence(void) {
    x3d_runtime_ctx_t ctx;
    char err[256];
    char *argv_empty[] = {"x3d-toggled"};
    char *argv_cli_imm[] = {"x3d-toggled", "--env=immutable"};
    char *argv_cli_iso_sep[] = {"x3d-toggled", "--env", "isolated"};

    clear_test_env();
    assert(x3d_runtime_ctx_resolve(&ctx, 1, argv_empty, err, sizeof(err)) == 0);
    assert(ctx.mode == X3D_ENV_IMMUTABLE);
    assert(strcmp(x3d_env_mode_name(ctx.mode), "immutable") == 0);

    clear_test_env();
    setenv("INVOCATION_ID", "systemd-invocation-1234", 1);
    assert(x3d_runtime_ctx_resolve(&ctx, 1, argv_empty, err, sizeof(err)) == 0);
    assert(ctx.mode == X3D_ENV_ISOLATED);
    assert(strcmp(ctx.runtime_dir, "/run/x3d-toggle") == 0);
    assert(strcmp(ctx.ipc_socket_path, "/run/x3d-toggle/daemon.sock") == 0);
    assert(strcmp(ctx.plugin_dir, "/usr/lib/x3d-toggle-ux/plugins") == 0);
    assert(strcmp(ctx.config_dir, "/etc/x3d-toggle.d") == 0);

    setenv("X3D_TOGGLE_ENV", "workbench", 1);
    assert(x3d_runtime_ctx_resolve(&ctx, 1, argv_empty, err, sizeof(err)) == 0);
    assert(ctx.mode == X3D_ENV_WORKBENCH);

    assert(x3d_runtime_ctx_resolve(&ctx, 2, argv_cli_imm, err, sizeof(err)) ==
           0);
    assert(ctx.mode == X3D_ENV_IMMUTABLE);

    assert(x3d_runtime_ctx_resolve(&ctx, 3, argv_cli_iso_sep, err,
                                   sizeof(err)) == 0);
    assert(ctx.mode == X3D_ENV_ISOLATED);
}

static void test_path_overrides_and_rebind(void) {
    x3d_runtime_ctx_t ctx;
    char err[256];
    char *argv_empty[] = {"x3d-toggled"};
    char *argv_overrides[] = {
        "x3d-toggled",
        "--env=immutable",
        "--runtime-dir=/tmp/cli-run/",
        "--plugin-dir",
        "/tmp/cli-plugins",
        "--config-dir=/tmp/cli-cfg",
        "--sysroot=/tmp/cli-sysroot///",
    };

    clear_test_env();
    setenv("XDG_RUNTIME_DIR", "/tmp/xdg-run", 1);
    setenv("XDG_CACHE_HOME", "/tmp/xdg-cache", 1);
    assert(x3d_runtime_ctx_resolve(&ctx, 1, argv_empty, err, sizeof(err)) == 0);
    assert(ctx.mode == X3D_ENV_IMMUTABLE);
    assert(strcmp(ctx.runtime_dir, "/tmp/xdg-run/x3d-toggle-dev") == 0);
    assert(strcmp(ctx.ipc_socket_path,
                  "/tmp/xdg-run/x3d-toggle-dev/daemon.sock") == 0);
    assert(strcmp(ctx.config_dir, "/tmp/xdg-cache/x3d-toggle-dev/config") == 0);
    assert(!ctx.runtime_dir_overridden);

    setenv("X3D_TOGGLE_RUNTIME_DIR", "/tmp/env-run", 1);
    setenv("X3D_TOGGLE_PLUGIN_DIR", "/tmp/env-plugins", 1);
    setenv("X3D_TOGGLE_CONFIG_DIR", "/tmp/env-cfg", 1);
    setenv("X3D_TOGGLE_SYSROOT", "/tmp/env-sysroot", 1);
    assert(x3d_runtime_ctx_resolve(&ctx, 1, argv_empty, err, sizeof(err)) == 0);
    assert(ctx.runtime_dir_overridden);
    assert(ctx.plugin_dir_overridden);
    assert(ctx.config_dir_overridden);
    assert(ctx.sysroot_overridden);
    assert(strcmp(ctx.runtime_dir, "/tmp/env-run") == 0);
    assert(strcmp(ctx.ipc_socket_path, "/tmp/env-run/daemon.sock") == 0);
    assert(strcmp(ctx.plugin_dir, "/tmp/env-plugins") == 0);
    assert(strcmp(ctx.config_dir, "/tmp/env-cfg") == 0);
    assert(strcmp(ctx.sysroot, "/tmp/env-sysroot") == 0);
    assert(strcmp(ctx.cpu_sysfs_dir,
                  "/tmp/env-sysroot/sys/devices/system/cpu") == 0);
    assert(strcmp(ctx.proc_stat_path, "/tmp/env-sysroot/proc/stat") == 0);
    assert(strcmp(ctx.proc_cpuinfo_path, "/tmp/env-sysroot/proc/cpuinfo") == 0);

    assert(x3d_runtime_ctx_resolve(&ctx, 7, argv_overrides, err, sizeof(err)) ==
           0);
    assert(strcmp(ctx.runtime_dir, "/tmp/cli-run") == 0);
    assert(strcmp(ctx.ipc_socket_path, "/tmp/cli-run/daemon.sock") == 0);
    assert(strcmp(ctx.plugin_dir, "/tmp/cli-plugins") == 0);
    assert(strcmp(ctx.config_dir, "/tmp/cli-cfg") == 0);
    assert(strcmp(ctx.sysroot, "/tmp/cli-sysroot") == 0);
    assert(strcmp(ctx.vcache_driver_dir,
                  "/tmp/cli-sysroot/sys/bus/platform/drivers/amd_x3d_vcache") ==
           0);
    assert(strcmp(ctx.vcache_mode_path,
                  "/tmp/cli-sysroot/sys/bus/platform/drivers/amd_x3d_vcache/"
                  "AMDI0101:00/amd_x3d_mode") == 0);

    assert(x3d_runtime_ctx_rebind_sysroot(&ctx, "/") == 0);
    assert(strcmp(ctx.sysroot, "") == 0);
    assert(strcmp(ctx.cpu_sysfs_dir, "/sys/devices/system/cpu") == 0);
    assert(strcmp(ctx.proc_stat_path, "/proc/stat") == 0);
    assert(strcmp(ctx.proc_cpuinfo_path, "/proc/cpuinfo") == 0);

    assert(x3d_runtime_ctx_set_runtime_dir(&ctx, "/tmp/rebound-run///") == 0);
    assert(strcmp(ctx.runtime_dir, "/tmp/rebound-run") == 0);
    assert(strcmp(ctx.ipc_socket_path, "/tmp/rebound-run/daemon.sock") == 0);
}

static void test_hardware_catalog_profiles_and_faults(void) {
    x3d_runtime_ctx_t ctx;
    char err[256];
    size_t hw_count = 0U;
    const x3d_hw_profile_spec_t *hw_list = x3d_hw_profile_list(&hw_count);
    x3d_workbench_profile_t parsed = X3D_PROFILE_9950X3D;

    assert(hw_list != NULL);
    assert(hw_count == 8U);

    /* Canonical + alias + case-insensitive parsing */
    assert(x3d_runtime_ctx_parse_profile("9950x3d", &parsed) == 0 &&
           parsed == X3D_PROFILE_9950X3D);
    assert(x3d_runtime_ctx_parse_profile("dual-ccd-x3d", &parsed) == 0 &&
           parsed == X3D_PROFILE_9950X3D);
    assert(x3d_runtime_ctx_parse_profile("9950X3D2", &parsed) == 0 &&
           parsed == X3D_PROFILE_9950X3D2);
    assert(x3d_runtime_ctx_parse_profile("dual-vcache-x3d", &parsed) == 0 &&
           parsed == X3D_PROFILE_9950X3D2);
    assert(x3d_runtime_ctx_parse_profile("dual-9950x3d2", &parsed) == 0 &&
           parsed == X3D_PROFILE_9950X3D2);
    assert(x3d_runtime_ctx_parse_profile("9900x3d", &parsed) == 0 &&
           parsed == X3D_PROFILE_9900X3D);
    assert(x3d_runtime_ctx_parse_profile("7950x3d", &parsed) == 0 &&
           parsed == X3D_PROFILE_7950X3D);
    assert(x3d_runtime_ctx_parse_profile("9800x3d", &parsed) == 0 &&
           parsed == X3D_PROFILE_9800X3D);
    assert(x3d_runtime_ctx_parse_profile("7800X3D", &parsed) == 0 &&
           parsed == X3D_PROFILE_7800X3D);
    assert(x3d_runtime_ctx_parse_profile("single-ccd-x3d", &parsed) == 0 &&
           parsed == X3D_PROFILE_7800X3D);
    assert(x3d_runtime_ctx_parse_profile("5800X3D", &parsed) == 0 &&
           parsed == X3D_PROFILE_5800X3D);
    assert(x3d_runtime_ctx_parse_profile("non-x3d", &parsed) == 0 &&
           parsed == X3D_PROFILE_NON_X3D);

    /* Verify 9950X3D2 dual V-Cache metadata */
    const x3d_hw_profile_spec_t *x3d2 =
        x3d_hw_profile_get(X3D_PROFILE_9950X3D2);
    assert(x3d2 != NULL);
    assert(x3d2->ccd_count == 2U);
    assert(x3d2->ccd_l3_kb[0] == 98304U && x3d2->ccd_l3_kb[1] == 98304U);
    assert(x3d2->is_symmetric_x3d && !x3d2->is_asymmetric_x3d);

    /* CLI --hardware + faults */
    char *argv_wb[] = {
        "x3d-toggled",
        "--env=workbench",
        "--hardware=9950x3d2",
        "--inject-fault=eperm",
        "--inject-fault=ebpf-drop,driver-missing",
        "--allow-hw-write",
        "--strict-lockdown",
    };

    clear_test_env();
    assert(x3d_runtime_ctx_resolve(&ctx, 7, argv_wb, err, sizeof(err)) == 0);
    assert(ctx.mode == X3D_ENV_WORKBENCH);
    assert(ctx.workbench_profile == X3D_PROFILE_9950X3D2);
    assert(strcmp(x3d_profile_name(ctx.workbench_profile), "9950x3d2") == 0);
    assert(ctx.fault_mask ==
           (X3D_FAULT_EPERM | X3D_FAULT_EBPF_DROP | X3D_FAULT_DRIVER_MISSING));
    assert(ctx.allow_hw_write);
    assert(ctx.strict_lockdown);

    /* Env X3D_TOGGLE_HARDWARE + CLI override */
    clear_test_env();
    setenv("X3D_TOGGLE_HARDWARE", "5800x3d", 1);
    setenv("X3D_TOGGLE_INJECT_FAULT", "ebpf-drop", 1);
    setenv("X3D_TOGGLE_ALLOW_HW_WRITE", "true", 1);
    setenv("X3D_TOGGLE_STRICT_LOCKDOWN", "1", 1);
    char *argv_min[] = {"x3d-toggled"};
    assert(x3d_runtime_ctx_resolve(&ctx, 1, argv_min, err, sizeof(err)) == 0);
    assert(ctx.workbench_profile == X3D_PROFILE_5800X3D);
    assert(ctx.fault_mask == X3D_FAULT_EBPF_DROP);
    assert(ctx.allow_hw_write);
    assert(ctx.strict_lockdown);

    char *argv_hw_override[] = {"x3d-toggled", "--hardware", "7800x3d"};
    assert(x3d_runtime_ctx_resolve(&ctx, 3, argv_hw_override, err,
                                   sizeof(err)) == 0);
    assert(ctx.workbench_profile == X3D_PROFILE_7800X3D);
}

static void test_error_handling(void) {
    x3d_runtime_ctx_t ctx;
    x3d_backend_t backend;
    char err[256];

    clear_test_env();

    char *argv_unknown[] = {"x3d-toggle-ux", "--env=immutable", "--backend=qt6",
                            "--parity-check"};
    assert(x3d_runtime_ctx_resolve(&ctx, 4, argv_unknown, err, sizeof(err)) ==
           -EINVAL);
    assert(err[0] != '\0');
    assert(x3d_runtime_ctx_resolve_opts(&ctx, 4, argv_unknown, true, err,
                                        sizeof(err)) == 0);
    assert(ctx.mode == X3D_ENV_IMMUTABLE);

    char *argv_bad_env[] = {"x3d-toggled", "--env=docker"};
    assert(x3d_runtime_ctx_resolve(&ctx, 2, argv_bad_env, err, sizeof(err)) ==
           -EINVAL);
    assert(err[0] != '\0');

    char *argv_bad_prof[] = {"x3d-toggled", "--workbench-profile=unknown"};
    assert(x3d_runtime_ctx_resolve(&ctx, 2, argv_bad_prof, err, sizeof(err)) ==
           -EINVAL);
    assert(err[0] != '\0');

    char *argv_bad_hw[] = {"x3d-toggled", "--hardware=pentium4"};
    assert(x3d_runtime_ctx_resolve(&ctx, 2, argv_bad_hw, err, sizeof(err)) ==
           -EINVAL);
    assert(err[0] != '\0');

    char *argv_bad_fault[] = {"x3d-toggled", "--inject-fault=badfault"};
    assert(x3d_runtime_ctx_resolve(&ctx, 2, argv_bad_fault, err, sizeof(err)) ==
           -EINVAL);
    assert(err[0] != '\0');

    char *argv_empty_run[] = {"x3d-toggled", "--runtime-dir="};
    assert(x3d_runtime_ctx_resolve(&ctx, 2, argv_empty_run, err, sizeof(err)) ==
           -EINVAL);
    assert(err[0] != '\0');

    char *argv_missing_val[] = {"x3d-toggled", "--plugin-dir"};
    assert(x3d_runtime_ctx_resolve(&ctx, 2, argv_missing_val, err,
                                   sizeof(err)) == -EINVAL);
    assert(err[0] != '\0');

    char *argv_wb[] = {"x3d-toggled", "--env=workbench"};
    assert(x3d_runtime_ctx_resolve(&ctx, 2, argv_wb, err, sizeof(err)) == 0);
    x3d_backend_register_workbench(NULL);
#ifdef X3D_ENABLE_WORKBENCH
    assert(x3d_backend_bind(&ctx, &backend) == 0);
    x3d_backend_destroy(&backend);
#else
    assert(x3d_backend_bind(&ctx, &backend) == -ENOTSUP);
#endif
}

static void test_linux_backend_temp_sysroot(void) {
    char root_tpl[] = "/tmp/x3d-p1-test-XXXXXX";
    char *root = mkdtemp(root_tpl);
    char path[X3D_PATH_MAX];
    char mode_buf[X3D_MODE_MAX_LEN];
    char err[256];
    x3d_runtime_ctx_t ctx;
    x3d_backend_t backend;
    x3d_topology_t topo;
    uint64_t mask[4];
    x3d_ebpf_event_t ev;
    size_t ev_count = 0U;

    assert(root != NULL);

    assert(snprintf(path, sizeof(path),
                    "%s/sys/bus/platform/drivers/amd_x3d_vcache/AMDI0101:00",
                    root) < (int)sizeof(path));
    assert(mkdir_p(path) == 0);
    assert(snprintf(path, sizeof(path),
                    "%s/sys/bus/platform/drivers/amd_x3d_vcache/AMDI0101:00/"
                    "amd_x3d_mode",
                    root) < (int)sizeof(path));
    assert(write_text_file(path, "frequency\n") == 0);

    for (unsigned cpu = 0U; cpu < 4U; ++cpu) {
        const char *l3 = (cpu < 2U) ? "98304K\n" : "32768K\n";
        const char *shared = (cpu < 2U) ? "0-1\n" : "2-3\n";
        char core_str[16];

        assert(snprintf(path, sizeof(path),
                        "%s/sys/devices/system/cpu/cpu%u/cache/index3", root,
                        cpu) < (int)sizeof(path));
        assert(mkdir_p(path) == 0);
        assert(snprintf(path, sizeof(path),
                        "%s/sys/devices/system/cpu/cpu%u/topology", root,
                        cpu) < (int)sizeof(path));
        assert(mkdir_p(path) == 0);

        assert(snprintf(path, sizeof(path),
                        "%s/sys/devices/system/cpu/cpu%u/cache/index3/size",
                        root, cpu) < (int)sizeof(path));
        assert(write_text_file(path, l3) == 0);

        assert(snprintf(path, sizeof(path),
                        "%s/sys/devices/system/cpu/cpu%u/cache/index3/"
                        "shared_cpu_list",
                        root, cpu) < (int)sizeof(path));
        assert(write_text_file(path, shared) == 0);

        assert(snprintf(core_str, sizeof(core_str), "%u\n", cpu) <
               (int)sizeof(core_str));
        assert(snprintf(path, sizeof(path),
                        "%s/sys/devices/system/cpu/cpu%u/topology/"
                        "core_cpus_list",
                        root, cpu) < (int)sizeof(path));
        assert(write_text_file(path, core_str) == 0);
    }

    assert(snprintf(path, sizeof(path), "%s/proc", root) < (int)sizeof(path));
    assert(mkdir_p(path) == 0);
    assert(snprintf(path, sizeof(path), "%s/proc/stat", root) <
           (int)sizeof(path));
    assert(write_text_file(path, "cpu  100 10 50 840 0 0 0 0 0 0\n") == 0);
    assert(snprintf(path, sizeof(path), "%s/proc/cpuinfo", root) <
           (int)sizeof(path));
    assert(write_text_file(
               path, "processor\t: 0\nmodel name\t: AMD Test X3D CPU\n") == 0);

    clear_test_env();
    char *argv_ro[] = {"x3d-toggled", "--env=immutable", "--sysroot", root};
    assert(x3d_runtime_ctx_resolve(&ctx, 4, argv_ro, err, sizeof(err)) == 0);
    assert(!ctx.allow_hw_write);
    assert(x3d_backend_bind(&ctx, &backend) == 0);

    assert(backend.sysfs_ops->read_mode(backend.sysfs_impl, mode_buf,
                                        sizeof(mode_buf)) == 0);
    assert(strcmp(mode_buf, "frequency") == 0);

    assert(backend.sysfs_ops->write_mode(backend.sysfs_impl, "cache") == 0);
    assert(backend.sysfs_ops->read_mode(backend.sysfs_impl, mode_buf,
                                        sizeof(mode_buf)) == 0);
    assert(strcmp(mode_buf, "frequency") == 0);

    assert(backend.sysfs_ops->write_mode(backend.sysfs_impl, "invalid") ==
           -EINVAL);

    assert(backend.sysfs_ops->read_topology(backend.sysfs_impl, &topo) == 0);
    assert(topo.has_vcache_driver);
    assert(topo.logical_cpus == 4U);
    assert(topo.physical_cores == 4U);
    assert(topo.ccd_count == 2U);
    assert(topo.vcache_ccd_count == 1U);
    assert(topo.is_asymmetric_x3d);
    assert(!topo.is_symmetric_x3d);
    assert(strcmp(topo.cpu_model_name, "AMD Test X3D CPU") == 0);
    assert(topo.max_l3_kb == 98304U);
    assert(topo.min_l3_kb == 32768U);
    assert(x3d_cpumask_test(topo.vcache_cpu_mask, 0U));
    assert(x3d_cpumask_test(topo.vcache_cpu_mask, 1U));
    assert(!x3d_cpumask_test(topo.vcache_cpu_mask, 2U));
    assert(x3d_cpumask_test(topo.freq_cpu_mask, 2U));
    assert(x3d_cpumask_test(topo.freq_cpu_mask, 3U));

    assert(backend.sysfs_ops->read_ccd_mask(backend.sysfs_impl, 0U, mask) == 0);
    assert(x3d_cpumask_test(mask, 0U) && x3d_cpumask_test(mask, 1U) &&
           !x3d_cpumask_test(mask, 2U));
    assert(backend.sysfs_ops->read_ccd_mask(backend.sysfs_impl, 1U, mask) == 0);
    assert(x3d_cpumask_test(mask, 2U) && x3d_cpumask_test(mask, 3U) &&
           !x3d_cpumask_test(mask, 0U));
    assert(backend.sysfs_ops->read_ccd_mask(backend.sysfs_impl, 2U, mask) ==
           -ENOENT);

    assert(backend.ebpf_ops->init(backend.ebpf_impl, &ctx) == 0);
    assert(backend.ebpf_ops->attach(backend.ebpf_impl) == 0);
    assert(backend.ebpf_ops->poll_events(backend.ebpf_impl, &ev, 1U, 0,
                                         &ev_count) == 0);
    assert(ev_count == 1U);
    assert(ev.timestamp_ns > 0ULL);
    assert(ev.vcache_residency_pct + ev.freq_residency_pct == 100U);
    assert(backend.ebpf_ops->update_map(backend.ebpf_impl, 0U, 42ULL) == 0);
    assert(backend.ebpf_ops->update_map(backend.ebpf_impl, 999U, 1ULL) ==
           -EINVAL);

    x3d_backend_destroy(&backend);

    char *argv_rw[] = {"x3d-toggled", "--env=immutable", "--sysroot", root,
                       "--allow-hw-write"};
    assert(x3d_runtime_ctx_resolve(&ctx, 5, argv_rw, err, sizeof(err)) == 0);
    assert(ctx.allow_hw_write);
    assert(x3d_backend_bind(&ctx, &backend) == 0);

    assert(backend.sysfs_ops->write_mode(backend.sysfs_impl, "cache") == 0);
    assert(backend.sysfs_ops->read_mode(backend.sysfs_impl, mode_buf,
                                        sizeof(mode_buf)) == 0);
    assert(strcmp(mode_buf, "cache") == 0);

    x3d_backend_destroy(&backend);
    rm_rf(root);
}

static void test_host_readonly_topology_smoke(void) {
    x3d_runtime_ctx_t ctx;
    x3d_backend_t backend;
    x3d_topology_t topo;
    char mode_buf[X3D_MODE_MAX_LEN];
    char err[256];
    char *argv_host[] = {"x3d-toggled", "--env=immutable"};

    clear_test_env();
    assert(x3d_runtime_ctx_resolve(&ctx, 2, argv_host, err, sizeof(err)) == 0);
    assert(!ctx.allow_hw_write);
    assert(x3d_backend_bind(&ctx, &backend) == 0);

    assert(backend.sysfs_ops->read_topology(backend.sysfs_impl, &topo) == 0);
    assert(topo.logical_cpus >= 1U);
    assert(topo.physical_cores >= 1U);

    int mode_rc = backend.sysfs_ops->read_mode(backend.sysfs_impl, mode_buf,
                                               sizeof(mode_buf));
    if (topo.has_vcache_driver) {
        assert(mode_rc == 0);
        assert(x3d_vcache_mode_parse(mode_buf) != X3D_MODE_UNKNOWN);
    }

    printf("[host-smoke] model=\"%s\" logical_cpus=%u physical_cores=%u "
           "ccds=%u vcache_ccds=%u asymmetric=%d symmetric=%d driver=%d\n",
           topo.cpu_model_name, topo.logical_cpus, topo.physical_cores,
           topo.ccd_count, topo.vcache_ccd_count,
           topo.is_asymmetric_x3d ? 1 : 0, topo.is_symmetric_x3d ? 1 : 0,
           topo.has_vcache_driver ? 1 : 0);

    x3d_backend_destroy(&backend);
}

int main(void) {
    test_mode_precedence();
    test_path_overrides_and_rebind();
    test_hardware_catalog_profiles_and_faults();
    test_error_handling();
    test_linux_backend_temp_sysroot();
    test_host_readonly_topology_smoke();
    printf("All Phase 1 runtime_ctx and linux_backend tests passed.\n");
    return 0;
}
