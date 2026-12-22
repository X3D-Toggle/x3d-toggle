#include "security/landlock.h"
#include "x3d_backend.h"
#include "x3d_libc_util.h"
#include "x3d_runtime_ctx.h"
#ifdef X3D_ENABLE_WORKBENCH
#include "x3d_workbench.h"
#endif

static volatile sig_atomic_t g_stop = 0;

static void handle_signal(int sig) {
    (void)sig;
    g_stop = 1;
}

static void print_help(const char *prog) {
    x3d_fd_printf(
        FILENO_STDOUT,
        "Usage: %s [OPTIONS]\n"
        "  --env=isolated|immutable|workbench  Select execution strategy "
        "(env: X3D_TOGGLE_ENV)\n"
        "  --hardware=<sku>                    Select workbench hardware "
        "profile (alias: --workbench-profile, env: X3D_TOGGLE_HARDWARE)\n"
        "  --list-hardware                     List supported hardware test "
        "profiles and exit\n"
        "  --inject-fault=<list>               Fault injection: "
        "eperm,ebpf-drop,driver-missing\n"
        "  --runtime-dir=<path>                Override IPC runtime "
        "directory\n"
        "  --plugin-dir=<path>                 Override UI plugin "
        "directory\n"
        "  --config-dir=<path>                 Override config directory\n"
        "  --sysroot=<path>                    Override root filesystem "
        "prefix\n"
        "  --allow-hw-write                    Permit live hardware writes "
        "in immutable mode\n"
        "  --strict-lockdown                   Require Landlock lockdown in "
        "isolated mode\n"
        "  -h, --help                          Show this help message\n",
        prog);
}

static void print_hardware_list(void) {
    size_t count = 0U;
    const x3d_hw_profile_spec_t *list = x3d_hw_profile_list(&count);

    x3d_fd_printf(FILENO_STDOUT,
                  "%-10s %-16s %-7s %-4s %-15s %-12s %-6s %-13s %s\n",
                  "PROFILE", "ALIAS", "CORES/T", "CCDS", "L3 CACHE (KB)",
                  "CLASS", "DRIVER", "PPT/TDC/EDC", "MODEL");
    for (size_t i = 0U; i < count; ++i) {
        const x3d_hw_profile_spec_t *p = &list[i];
        char cores_buf[16];
        char l3_buf[24];
        char pwr_buf[24];
        const char *cls = p->is_asymmetric_x3d
                              ? "asymmetric"
                              : (p->is_symmetric_x3d ? "symmetric" : "non-x3d");

        (void)x3d_fmt(cores_buf, sizeof(cores_buf), "%uC/%uT",
                      p->physical_cores, p->logical_cpus);
        if (p->ccd_count >= 2U) {
            (void)x3d_fmt(l3_buf, sizeof(l3_buf), "%u+%u", p->ccd_l3_kb[0],
                          p->ccd_l3_kb[1]);
        } else {
            (void)x3d_fmt(l3_buf, sizeof(l3_buf), "%u", p->ccd_l3_kb[0]);
        }
        (void)x3d_fmt(pwr_buf, sizeof(pwr_buf), "%uW/%uA/%uA", p->stock_ppt_w,
                      p->stock_tdc_a, p->stock_edc_a);

        x3d_fd_printf(FILENO_STDOUT,
                      "%-10s %-16s %-7s %-4u %-15s %-12s %-6s %-13s %s\n",
                      p->name, (p->alias != NULL) ? p->alias : "-", cores_buf,
                      p->ccd_count, l3_buf, cls,
                      p->has_vcache_driver ? "yes" : "no", pwr_buf,
                      p->model_name);
    }
}

static int mkdir_p(const char *path, mode_t mode) {
    char tmp[X3D_PATH_MAX];
    size_t len;

    if (path == NULL || path[0] == '\0') {
        return -EINVAL;
    }
    len = strlen(path);
    if (len >= sizeof(tmp)) {
        return -ENAMETOOLONG;
    }
    memcpy(tmp, path, len + 1U);

    for (char *p = tmp + 1; *p != '\0'; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, mode) != 0 && errno != EEXIST) {
                return -errno;
            }
            *p = '/';
        }
    }
    if (mkdir(tmp, mode) != 0 && errno != EEXIST) {
        return -errno;
    }
    return 0;
}

static int open_ipc_listener(const x3d_runtime_ctx_t *ctx) {
    struct sockaddr_un addr;
    size_t sock_len;
    int fd;
    int flags;
    int rc;

    rc = mkdir_p(ctx->runtime_dir, 0750);
    if (rc != 0) {
        return rc;
    }

    sock_len = strlen(ctx->ipc_socket_path);
    if (sock_len == 0U || sock_len >= sizeof(addr.sun_path)) {
        return -ENAMETOOLONG;
    }

    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        return -errno;
    }

    flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }

    (void)unlink(ctx->ipc_socket_path);

    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, ctx->ipc_socket_path, sock_len + 1U);

    if (bind(fd, (struct sockaddr *)&addr, (unsigned int)sizeof(addr)) != 0) {
        int saved = errno;
        close(fd);
        return -saved;
    }
    if (listen(fd, 16) != 0) {
        int saved = errno;
        close(fd);
        (void)unlink(ctx->ipc_socket_path);
        return -saved;
    }

    return fd;
}

static void handle_client_command(int client_fd,
                                  const x3d_runtime_ctx_t *ctx,
                                  x3d_backend_t *backend,
                                  const x3d_ebpf_event_t *last_ev,
                                  const char *landlock_state,
                                  int landlock_abi) {
    char req[256];
    char resp[1024];
    size_t total = 0U;
    struct pollfd pfd;

    pfd.fd = client_fd;
    pfd.events = POLLIN;
    pfd.revents = 0;

    if (poll(&pfd, 1, 500) <= 0) {
        return;
    }

    while (total + 1U < sizeof(req)) {
        ssize_t n = read(client_fd, req + total, sizeof(req) - 1U - total);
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
        if (x3d_memchr(req, '\n', total) != NULL) {
            break;
        }
    }
    req[total] = '\0';
    while (total > 0U && isspace((unsigned char)req[total - 1U])) {
        req[--total] = '\0';
    }

    if (strcmp(req, "PING") == 0) {
        (void)x3d_fmt(resp, sizeof(resp), "OK PONG\n");
    } else if (strcmp(req, "QUIT") == 0 || strcmp(req, "SHUTDOWN") == 0) {
        (void)x3d_fmt(resp, sizeof(resp), "OK BYE\n");
        g_stop = 1;
    } else if (strcmp(req, "LIST_HARDWARE") == 0) {
        size_t count = 0U;
        const x3d_hw_profile_spec_t *list = x3d_hw_profile_list(&count);
        size_t pos = (size_t)x3d_fmt(resp, sizeof(resp), "OK ");
        for (size_t i = 0U; i < count && pos + 32U < sizeof(resp); ++i) {
            int n = x3d_fmt(resp + pos, sizeof(resp) - pos, "%s%s",
                            (i > 0U) ? "," : "", list[i].name);
            if (n > 0) {
                pos += (size_t)n;
            }
        }
        if (pos + 2U < sizeof(resp)) {
            resp[pos++] = '\n';
            resp[pos] = '\0';
        }
    } else if (strcmp(req, "STATUS") == 0) {
        x3d_topology_t topo;
        char mode_buf[X3D_MODE_MAX_LEN];

        (void)x3d_fmt(mode_buf, sizeof(mode_buf), "%s", "unavailable");
        memset(&topo, 0, sizeof(topo));
        (void)backend->sysfs_ops->read_topology(backend->sysfs_impl, &topo);
        (void)backend->sysfs_ops->read_mode(backend->sysfs_impl, mode_buf,
                                            sizeof(mode_buf));

        (void)x3d_fmt(
            resp, sizeof(resp),
            "OK env=%s profile=%s model=\"%s\" mode=%s logical_cpus=%u "
            "physical_cores=%u ccds=%u vcache_ccds=%u asymmetric=%u "
            "symmetric=%u driver=%u max_l3_kb=%u min_l3_kb=%u "
            "dropped_events=%llu faults=0x%x\n",
            x3d_env_mode_name(ctx->mode),
            x3d_profile_name(ctx->workbench_profile),
            (topo.cpu_model_name[0] != '\0') ? topo.cpu_model_name : "unknown",
            mode_buf, topo.logical_cpus, topo.physical_cores, topo.ccd_count,
            topo.vcache_ccd_count, topo.is_asymmetric_x3d ? 1U : 0U,
            topo.is_symmetric_x3d ? 1U : 0U, topo.has_vcache_driver ? 1U : 0U,
            topo.max_l3_kb, topo.min_l3_kb,
            (unsigned long long)last_ev->dropped_events, ctx->fault_mask);
    } else if (strcmp(req, "TOPOLOGY") == 0) {
        x3d_topology_t topo;
        uint64_t ccd0[4] = {0ULL, 0ULL, 0ULL, 0ULL};
        uint64_t ccd1[4] = {0ULL, 0ULL, 0ULL, 0ULL};
        const x3d_hw_profile_spec_t *spec =
            x3d_hw_profile_get(ctx->workbench_profile);

        memset(&topo, 0, sizeof(topo));
        (void)backend->sysfs_ops->read_topology(backend->sysfs_impl, &topo);
        (void)backend->sysfs_ops->read_ccd_mask(backend->sysfs_impl, 0U, ccd0);
        if (topo.ccd_count >= 2U) {
            (void)backend->sysfs_ops->read_ccd_mask(backend->sysfs_impl, 1U,
                                                    ccd1);
        }

        (void)x3d_fmt(
            resp, sizeof(resp),
            "OK logical_cpus=%u physical_cores=%u ccds=%u vcache_ccds=%u "
            "vcache_mask=%016llx freq_mask=%016llx ccd0_mask=%016llx "
            "ccd1_mask=%016llx ppt=%u tdc=%u edc=%u mem_mhz=%u\n",
            topo.logical_cpus, topo.physical_cores, topo.ccd_count,
            topo.vcache_ccd_count,
            (unsigned long long)topo.vcache_cpu_mask[0],
            (unsigned long long)topo.freq_cpu_mask[0],
            (unsigned long long)ccd0[0], (unsigned long long)ccd1[0],
            (spec != NULL) ? spec->stock_ppt_w : 0U,
            (spec != NULL) ? spec->stock_tdc_a : 0U,
            (spec != NULL) ? spec->stock_edc_a : 0U,
            (spec != NULL) ? spec->stock_mem_mhz : 0U);
    } else if (strcmp(req, "SECURITY") == 0) {
        (void)x3d_fmt(resp, sizeof(resp), "OK landlock=%s abi=%d\n",
                      landlock_state, landlock_abi);
    } else if (strcmp(req, "TELEMETRY") == 0) {
        (void)x3d_fmt(
            resp, sizeof(resp),
            "OK ts=%llu pid=%u ccd=%u vcache_pct=%u freq_pct=%u latency_us=%llu "
            "dropped=%llu comm=%s\n",
            (unsigned long long)last_ev->timestamp_ns, last_ev->pid,
            last_ev->target_ccd, last_ev->vcache_residency_pct,
            last_ev->freq_residency_pct,
            (unsigned long long)last_ev->mode_switch_latency_us,
            (unsigned long long)last_ev->dropped_events,
            (last_ev->comm[0] != '\0') ? last_ev->comm : "none");
    } else if (strncmp(req, "SET_MODE ", 9U) == 0) {
        const char *target = req + 9;
        int rc = backend->sysfs_ops->write_mode(backend->sysfs_impl, target);
        if (rc == 0) {
            char verified[X3D_MODE_MAX_LEN];
            (void)x3d_fmt(verified, sizeof(verified), "%s", "unknown");
            (void)backend->sysfs_ops->read_mode(backend->sysfs_impl, verified,
                                                sizeof(verified));
            (void)x3d_fmt(resp, sizeof(resp), "OK mode=%s\n", verified);
        } else if (rc == -EPERM || rc == -EACCES) {
            (void)x3d_fmt(resp, sizeof(resp), "ERR EPERM write denied\n");
        } else if (rc == -ENOENT) {
            (void)x3d_fmt(resp, sizeof(resp), "ERR ENOENT driver missing\n");
        } else if (rc == -EOPNOTSUPP) {
            (void)x3d_fmt(resp, sizeof(resp),
                          "ERR EOPNOTSUPP unsupported on symmetric or non-x3d "
                          "hardware\n");
        } else {
            (void)x3d_fmt(resp, sizeof(resp), "ERR EINVAL invalid mode\n");
        }
    } else {
        (void)x3d_fmt(resp, sizeof(resp), "ERR EINVAL unknown command\n");
    }

    x3d_write_all(client_fd, resp, strlen(resp));
}

static int x3d_toggled_main(int argc, char **argv) {
    x3d_runtime_ctx_t ctx;
    x3d_backend_t backend;
    x3d_ebpf_event_t last_ev;
    struct sigaction sa;
    char err[256];
    const char *landlock_state = "inactive";
    int landlock_abi = 0;
    int server_fd = -1;
    int rc;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_help(argv[0]);
            return 0;
        }
        if (strcmp(argv[i], "--list-hardware") == 0) {
            print_hardware_list();
            return 0;
        }
    }

    rc = x3d_runtime_ctx_resolve(&ctx, argc, argv, err, sizeof(err));
    if (rc != 0) {
        x3d_fd_printf(FILENO_STDERR, "x3d-toggled: %s\n",
                      (err[0] != '\0') ? err : x3d_strerror(-rc));
        return 1;
    }

    rc = x3d_backend_bind(&ctx, &backend);
    if (rc != 0) {
        x3d_fd_printf(FILENO_STDERR,
                      "x3d-toggled: failed to bind %s backend (%s)\n",
                      x3d_env_mode_name(ctx.mode), x3d_strerror(-rc));
        return 1;
    }

#ifdef X3D_ENABLE_WORKBENCH
    if (ctx.mode == X3D_ENV_WORKBENCH && !ctx.runtime_dir_overridden) {
        const char *wb_root = x3d_workbench_sysroot(&backend);
        if (wb_root != NULL && wb_root[0] != '\0') {
            char wb_run[X3D_PATH_MAX];
            size_t rlen = strlen(wb_root);
            if (rlen + 5U < sizeof(wb_run)) {
                memcpy(wb_run, wb_root, rlen);
                wb_run[rlen] = '/';
                memcpy(wb_run + rlen + 1U, "ipc", 4U);
                (void)x3d_runtime_ctx_set_runtime_dir(&ctx, wb_run);
            }
        }
    }
#endif

    rc = backend.ebpf_ops->init(backend.ebpf_impl, &ctx);
    if (rc != 0) {
        x3d_fd_printf(FILENO_STDERR, "x3d-toggled: ebpf init failed (%s)\n",
                      x3d_strerror(-rc));
        x3d_backend_destroy(&backend);
        return 1;
    }
    rc = backend.ebpf_ops->attach(backend.ebpf_impl);
    if (rc != 0) {
        x3d_fd_printf(FILENO_STDERR, "x3d-toggled: ebpf attach failed (%s)\n",
                      x3d_strerror(-rc));
        x3d_backend_destroy(&backend);
        return 1;
    }

    server_fd = open_ipc_listener(&ctx);
    if (server_fd < 0) {
        x3d_fd_printf(FILENO_STDERR,
                      "x3d-toggled: failed to bind IPC socket %s (%s)\n",
                      ctx.ipc_socket_path, x3d_strerror(-server_fd));
        x3d_backend_destroy(&backend);
        return 1;
    }

    if (ctx.mode == X3D_ENV_ISOLATED) {
        x3d_landlock_status_t ll_status = X3D_LANDLOCK_FALLBACK_UNSUPPORTED;
        rc = x3d_landlock_apply(&ctx, &ll_status, &landlock_abi, err,
                                sizeof(err));
        if (rc != 0) {
            x3d_fd_printf(FILENO_STDERR,
                          "x3d-toggled: post-init Landlock failed: %s\n",
                          (err[0] != '\0') ? err : x3d_strerror(-rc));
            close(server_fd);
            (void)unlink(ctx.ipc_socket_path);
            x3d_backend_destroy(&backend);
            return 1;
        }
        landlock_state = x3d_landlock_status_name(ll_status);
        x3d_fd_printf(FILENO_STDERR,
                      "[x3d-isolated] post-init landlock=%s abi=%d\n",
                      landlock_state, landlock_abi);
    }

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    (void)sigaction(SIGINT, &sa, NULL);
    (void)sigaction(SIGTERM, &sa, NULL);
    (void)signal(SIGPIPE, SIG_IGN);

    memset(&last_ev, 0, sizeof(last_ev));
    {
        size_t ev_count = 0U;
        (void)backend.ebpf_ops->poll_events(backend.ebpf_impl, &last_ev, 1U, 0,
                                            &ev_count);
    }

    while (!g_stop) {
        struct pollfd pfd;
        int prc;
        size_t ev_count = 0U;
        x3d_ebpf_event_t ev;

        pfd.fd = server_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;

        prc = poll(&pfd, 1, 50);
        if (prc < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }

        if (backend.ebpf_ops->poll_events(backend.ebpf_impl, &ev, 1U, 0,
                                          &ev_count) == 0 &&
            ev_count > 0U) {
            last_ev = ev;
        }

        if (prc > 0 && (pfd.revents & POLLIN) != 0) {
            while (!g_stop) {
                int client_fd = accept(server_fd, NULL, NULL);
                if (client_fd < 0) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK ||
                        errno == EINTR) {
                        break;
                    }
                    break;
                }
                handle_client_command(client_fd, &ctx, &backend, &last_ev,
                                      landlock_state, landlock_abi);
                close(client_fd);
            }
        }
    }

    close(server_fd);
    (void)unlink(ctx.ipc_socket_path);
    x3d_backend_destroy(&backend);
    return 0;
}

#if defined(SYSTEM_LIBC_BUILD) || defined(GUI_BUILD)
int main(int argc, char **argv) {
    return x3d_toggled_main(argc, argv);
}
#else
int runtime_entry(int argc, char **argv);
int runtime_entry(int argc, char **argv) {
    return x3d_toggled_main(argc, argv);
}
#endif
