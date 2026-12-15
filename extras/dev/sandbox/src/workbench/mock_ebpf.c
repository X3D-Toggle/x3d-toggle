#include "x3d_workbench.h"
#include "x3d_libc_util.h"

#define X3D_MOCK_EBPF_MAP_SLOTS 64U
#define X3D_MOCK_EBPF_DEFAULT_PERIOD_MS 20U

typedef struct mock_ebpf_impl {
    x3d_runtime_ctx_t ctx;
    const x3d_hw_profile_spec_t *spec;
    const void *sysfs_impl;
    int timer_fd;
    bool initialized;
    bool attached;
    uint32_t period_ms;
    uint64_t seq;
    uint64_t dropped_total;
    uint64_t map_values[X3D_MOCK_EBPF_MAP_SLOTS];
} mock_ebpf_impl_t;

static int arm_timerfd(int fd, uint32_t period_ms) {
    struct itimerspec its;

    memset(&its, 0, sizeof(its));
    its.it_value.tv_sec = (time_t)(period_ms / 1000U);
    its.it_value.tv_nsec = (long)(period_ms % 1000U) * 1000000L;
    its.it_interval = its.it_value;
    if (timerfd_settime(fd, 0, &its, NULL) != 0) {
        return -errno;
    }
    return 0;
}

static int mock_ebpf_init(void *impl, const x3d_runtime_ctx_t *ctx) {
    mock_ebpf_impl_t *self = (mock_ebpf_impl_t *)impl;
    const x3d_hw_profile_spec_t *spec;

    if (self == NULL || ctx == NULL) {
        return -EINVAL;
    }
    spec = x3d_hw_profile_get(ctx->workbench_profile);
    if (spec == NULL) {
        return -EINVAL;
    }

    if (self->timer_fd < 0) {
        self->timer_fd =
            timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
        if (self->timer_fd < 0) {
            return -errno;
        }
    }

    self->ctx = *ctx;
    self->spec = spec;
    self->initialized = true;
    self->attached = false;
    return 0;
}

static int mock_ebpf_attach(void *impl) {
    mock_ebpf_impl_t *self = (mock_ebpf_impl_t *)impl;
    int rc;

    if (self == NULL || !self->initialized || self->timer_fd < 0) {
        return -EINVAL;
    }
    rc = arm_timerfd(self->timer_fd, self->period_ms);
    if (rc != 0) {
        return rc;
    }
    self->attached = true;
    return 0;
}

static void synthesize_event(mock_ebpf_impl_t *self, x3d_ebpf_event_t *ev) {
    struct timespec now;
    char mode_buf[X3D_MODE_MAX_LEN];
    uint64_t seq = self->seq++;

    (void)x3d_fmt(mode_buf, sizeof(mode_buf), "%s", "frequency");
    memset(ev, 0, sizeof(*ev));
    if (clock_gettime(CLOCK_MONOTONIC, &now) == 0) {
        ev->timestamp_ns =
            (uint64_t)now.tv_sec * 1000000000ULL + (uint64_t)now.tv_nsec;
    }

    ev->pid = (uint32_t)(1000U + (seq % 64U));

    if (self->sysfs_impl != NULL) {
        (void)x3d_mock_sysfs_current_mode(self->sysfs_impl, mode_buf,
                                          sizeof(mode_buf));
    }

    if (self->spec->is_asymmetric_x3d) {
        if (strcmp(mode_buf, "cache") == 0) {
            ev->target_ccd = 0U;
            ev->vcache_residency_pct = (uint32_t)(88U + (seq % 10U));
            ev->freq_residency_pct = 100U - ev->vcache_residency_pct;
            ev->mode_switch_latency_us = 180ULL + (seq % 40ULL);
        } else {
            ev->target_ccd = 1U;
            ev->vcache_residency_pct = (uint32_t)(14U + (seq % 10U));
            ev->freq_residency_pct = 100U - ev->vcache_residency_pct;
            ev->mode_switch_latency_us = 140ULL + (seq % 35ULL);
        }
    } else if (self->spec->is_symmetric_x3d) {
        ev->target_ccd =
            (self->spec->ccd_count >= 2U) ? (uint32_t)(seq % 2ULL) : 0U;
        ev->vcache_residency_pct = 100U;
        ev->freq_residency_pct = 0U;
        ev->mode_switch_latency_us =
            (self->spec->ccd_count >= 2U) ? 45ULL : 0ULL;
    } else {
        ev->target_ccd = 0U;
        ev->vcache_residency_pct = 0U;
        ev->freq_residency_pct = 100U;
        ev->mode_switch_latency_us = 0ULL;
    }

    if ((self->ctx.fault_mask & X3D_FAULT_EBPF_DROP) != 0U) {
        self->dropped_total += 3ULL;
    }
    ev->dropped_events = self->dropped_total;
    (void)x3d_fmt(ev->comm, sizeof(ev->comm), "wb-%s", self->spec->name);
}

static int mock_ebpf_poll_events(void *impl,
                                 x3d_ebpf_event_t *events,
                                 size_t max_events,
                                 int timeout_ms,
                                 size_t *out_count) {
    mock_ebpf_impl_t *self = (mock_ebpf_impl_t *)impl;
    uint64_t expirations = 0ULL;

    if (self == NULL || events == NULL || max_events == 0U ||
        out_count == NULL) {
        return -EINVAL;
    }
    if (!self->attached || self->timer_fd < 0) {
        return -EINVAL;
    }

    *out_count = 0U;

    if (timeout_ms > 0) {
        struct pollfd pfd;
        int prc;

        pfd.fd = self->timer_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;

        prc = poll(&pfd, 1, timeout_ms);
        if (prc < 0) {
            if (errno == EINTR) {
                return 0;
            }
            return -errno;
        }
        if (prc == 0) {
            return 0;
        }
        (void)read(self->timer_fd, &expirations, sizeof(expirations));
    } else {
        ssize_t r = read(self->timer_fd, &expirations, sizeof(expirations));
        (void)r;
    }

    synthesize_event(self, &events[0]);
    *out_count = 1U;
    return 0;
}

static int mock_ebpf_update_map(void *impl, uint32_t key, uint64_t value) {
    mock_ebpf_impl_t *self = (mock_ebpf_impl_t *)impl;

    if (self == NULL || key >= X3D_MOCK_EBPF_MAP_SLOTS) {
        return -EINVAL;
    }
    self->map_values[key] = value;

    if (key == 0U && value > 0ULL) {
        uint32_t clamped = (value > 5000ULL) ? 5000U : (uint32_t)value;
        self->period_ms = clamped;
        if (self->attached && self->timer_fd >= 0) {
            return arm_timerfd(self->timer_fd, self->period_ms);
        }
    }
    return 0;
}

static void mock_ebpf_shutdown(void *impl) {
    mock_ebpf_impl_t *self = (mock_ebpf_impl_t *)impl;

    if (self == NULL) {
        return;
    }
    if (self->timer_fd >= 0) {
        close(self->timer_fd);
        self->timer_fd = -1;
    }
    x3d_free(self, sizeof(*self));
}

static const x3d_ebpf_ops_t kMockEbpfOps = {
    .init = mock_ebpf_init,
    .attach = mock_ebpf_attach,
    .poll_events = mock_ebpf_poll_events,
    .update_map = mock_ebpf_update_map,
    .shutdown = mock_ebpf_shutdown,
};

int x3d_mock_ebpf_create(const x3d_runtime_ctx_t *ctx,
                         const void *sysfs_impl,
                         const x3d_ebpf_ops_t **ops_out,
                         void **impl_out) {
    mock_ebpf_impl_t *self;
    const x3d_hw_profile_spec_t *spec;

    if (ctx == NULL || ops_out == NULL || impl_out == NULL) {
        return -EINVAL;
    }
    spec = x3d_hw_profile_get(ctx->workbench_profile);
    if (spec == NULL) {
        return -EINVAL;
    }

    self = (mock_ebpf_impl_t *)x3d_zalloc(sizeof(*self));
    if (self == NULL) {
        return -ENOMEM;
    }
    self->ctx = *ctx;
    self->spec = spec;
    self->sysfs_impl = sysfs_impl;
    self->timer_fd = -1;
    self->period_ms = X3D_MOCK_EBPF_DEFAULT_PERIOD_MS;

    *ops_out = &kMockEbpfOps;
    *impl_out = self;
    return 0;
}

int x3d_workbench_bind(const x3d_runtime_ctx_t *ctx, x3d_backend_t *out) {
    const x3d_sysfs_ops_t *sysfs_ops = NULL;
    void *sysfs_impl = NULL;
    const x3d_ebpf_ops_t *ebpf_ops = NULL;
    void *ebpf_impl = NULL;
    x3d_runtime_ctx_t bound_ctx;
    int rc;

    if (ctx == NULL || out == NULL) {
        return -EINVAL;
    }

    rc = x3d_mock_sysfs_create(ctx, &sysfs_ops, &sysfs_impl, &bound_ctx);
    if (rc != 0) {
        return rc;
    }

    rc = x3d_mock_ebpf_create(&bound_ctx, sysfs_impl, &ebpf_ops, &ebpf_impl);
    if (rc != 0) {
        sysfs_ops->destroy(sysfs_impl);
        return rc;
    }

    memset(out, 0, sizeof(*out));
    out->mode = X3D_ENV_WORKBENCH;
    out->sysfs_ops = sysfs_ops;
    out->sysfs_impl = sysfs_impl;
    out->ebpf_ops = ebpf_ops;
    out->ebpf_impl = ebpf_impl;
    return 0;
}

const char *x3d_workbench_sysroot(const x3d_backend_t *backend) {
    if (backend == NULL || backend->mode != X3D_ENV_WORKBENCH ||
        backend->sysfs_impl == NULL) {
        return NULL;
    }
    return x3d_mock_sysfs_root(backend->sysfs_impl);
}
