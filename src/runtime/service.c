/* Automation backend for the X3D Toggle Project
 * `service.c`
 * Orchestrates the logistics of automated polling and eBPF functionality
 * while ensuring user-defined settings are persistent. Mimics the behavior
 * of the native Windows driver by deterministically switching CCD priority.
 * Utilizes the shared IPC module for passwordless CLI configuration.
 */

#include "runtime.h"
#include "config.h" // IWYU pragma: keep
#include "affinity.h"
#include "aod.h"
#include "cppc.h"
#include "detection.h"
#include "error.h"
#include "games.h"
#include "ipc.h"
#include "irq.h"
#include "modes.h"
#include "network.h"
#include "polling.h"
#include "scheduler.h"
#include "server.h"
#include "status.h"
#include "systemd.h"
#include "xui.h"

extern char **environ;

extern volatile int socket_ready;
extern volatile int active_override;
extern RuntimeConfig cfg;

gamelist gl;
volatile int wrapper_lock = 0;
/* Set by the IPC handlers after a config/state change that should be
 * re-evaluated immediately instead of waiting for the next poll interval. */
volatile int poll_now = 0;

#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC 1
#endif

#ifndef CLI_BUILD
/* Handle every queued IPC client (e.g. a burst of SET_CONFIG from Apply)
 * without triggering a polling pass per connection. */
static void ipc_drain(int server_fd) {
  struct timespec started;
  if (clock_gettime(CLOCK_MONOTONIC, &started) != 0)
    return;
  long long started_ms =
      (long long)started.tv_sec * 1000LL +
      (long long)started.tv_nsec / 1000000LL;
  for (int n = 0; n < 16; n++) {
    fd_set rfds;
    struct timeval zero = {0, 0};
    FD_ZERO(&rfds);
    FD_SET(server_fd, &rfds);
    if (select(server_fd + 1, &rfds, NULL, NULL, &zero) <= 0 ||
        !FD_ISSET(server_fd, &rfds))
      break;
    socket_handle(server_fd);
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
      break;
    long long now_ms =
        (long long)now.tv_sec * 1000LL + (long long)now.tv_nsec / 1000000LL;
    if (now_ms - started_ms >= IPC_DRAIN_BUDGET_MS)
      break;
  }
}

static long elapsed_ms(const struct timespec *from, const struct timespec *to) {
  return (long)(to->tv_sec - from->tv_sec) * 1000L +
         (to->tv_nsec - from->tv_nsec) / 1000000L;
}

static void phase8_policy_reconcile(const RuntimeConfig *previous) {
  cppcTRANSACTION cppc;
  networkTRANSACTION network[12];
  size_t network_count = 0;
  char previous_aspm[32] = {0};
  int previous_dma = scheduler_dma_latency_active();
  int previous_override = active_override;
  int has_cppc = 0;
  int has_aspm = 0;
  int has_dma = 0;
  int has_network = 0;
  int has_affinity = 0;
  int result = ERR_SUCCESS;

  if (cfg.dynamic_epp ||
      (previous && previous->dynamic_epp != cfg.dynamic_epp)) {
    result = cppc_dynamic_epp(cfg.dynamic_epp, &cppc);
    has_cppc = result == ERR_SUCCESS;
    if (result != ERR_SUCCESS)
      goto phase8_reconcile_failed;
  }
  if (strcmp(cfg.pcie_aspm, "default") != 0 ||
      (previous && strcmp(previous->pcie_aspm, cfg.pcie_aspm) != 0)) {
    result = scheduler_get_aspm(previous_aspm, sizeof(previous_aspm));
    if (result != ERR_SUCCESS)
      goto phase8_reconcile_failed;
    result = scheduler_set_aspm(cfg.pcie_aspm);
    has_aspm = result == ERR_SUCCESS;
    if (result != ERR_SUCCESS)
      goto phase8_reconcile_failed;
  }
  result = scheduler_dma_latency(cfg.dma_latency_guard);
  has_dma = result == ERR_SUCCESS;
  if (result != ERR_SUCCESS)
    goto phase8_reconcile_failed;
  if (strcmp(cfg.net_preset, "custom") != 0 &&
      (strcmp(cfg.net_preset, "stock") != 0 ||
       (previous && strcmp(previous->net_preset, cfg.net_preset) != 0))) {
    result = network_apply_preset(cfg.net_preset,
                                 &network[network_count++]);
    if (result == ERR_SUCCESS)
      has_network = 1;
    if (result != ERR_SUCCESS)
      goto phase8_reconcile_failed;
  }
  if (previous || strcmp(cfg.net_preset, "custom") == 0) {
    static const char *const network_keys[6] = {
        "net.core.default_qdisc",
        "net.ipv4.tcp_congestion_control",
        "net.ipv4.tcp_fastopen",
        "net.ipv4.conf.all.rp_filter",
        "net.ipv4.conf.all.accept_source_route",
        "net.ipv4.tcp_ecn"};
    char current_values[6][32];
    char previous_values[6][32];
    printf_sn(current_values[1], sizeof(current_values[1]), "%s",
              cfg.net_tcp_congestion);
    printf_sn(current_values[2], sizeof(current_values[2]), "%d",
              cfg.net_fastopen);
    printf_sn(current_values[3], sizeof(current_values[3]), "%d",
              cfg.net_rp_filter);
    printf_sn(current_values[4], sizeof(current_values[4]), "%d",
              cfg.net_source_route);
    printf_sn(current_values[5], sizeof(current_values[5]), "%d",
              cfg.net_tcp_ecn);
    if (previous) {
      printf_sn(previous_values[1], sizeof(previous_values[1]), "%s",
                previous->net_tcp_congestion);
      printf_sn(previous_values[2], sizeof(previous_values[2]), "%d",
                previous->net_fastopen);
      printf_sn(previous_values[3], sizeof(previous_values[3]), "%d",
                previous->net_rp_filter);
      printf_sn(previous_values[4], sizeof(previous_values[4]), "%d",
                previous->net_source_route);
      printf_sn(previous_values[5], sizeof(previous_values[5]), "%d",
                previous->net_tcp_ecn);
    }
    printf_sn(current_values[0], sizeof(current_values[0]), "%s",
              cfg.net_qdisc);
    if (previous)
      printf_sn(previous_values[0], sizeof(previous_values[0]), "%s",
                previous->net_qdisc);
    for (size_t index = 0; index < 6; index++) {
      if (previous &&
          strcmp(current_values[index], previous_values[index]) == 0)
        continue;
      result = network_apply_setting(network_keys[index],
                                     current_values[index],
                                     &network[network_count++]);
      if (result == ERR_SUCCESS)
        has_network = 1;
      if (result != ERR_SUCCESS)
        goto phase8_reconcile_failed;
    }
    if (!previous ||
        cfg.net_slow_start_idle != previous->net_slow_start_idle) {
      result = network_apply_setting(
          "net.ipv4.tcp_slow_start_after_idle",
          cfg.net_slow_start_idle ? "1" : "0",
          &network[network_count++]);
      if (result == ERR_SUCCESS)
        has_network = 1;
      if (result != ERR_SUCCESS)
        goto phase8_reconcile_failed;
    }
    if (!previous ||
        cfg.net_keepalive_enabled != previous->net_keepalive_enabled) {
      result = network_apply_keepalive(
          cfg.net_keepalive_enabled, &network[network_count++]);
      if (result == ERR_SUCCESS)
        has_network = 1;
      if (result != ERR_SUCCESS)
        goto phase8_reconcile_failed;
    }
  }
  if (previous &&
      (strcmp(previous->affinity_mask, cfg.affinity_mask) != 0 ||
       strcmp(previous->affinity_freq_mask, cfg.affinity_freq_mask) != 0)) {
    result = affinity_set_masks(cfg.affinity_mask, cfg.affinity_freq_mask);
    has_affinity = result == ERR_SUCCESS;
    if (result != ERR_SUCCESS)
      goto phase8_reconcile_failed;
  }
  if (strcmp(cfg.runtime_state, "auto") == 0 ||
      strcmp(cfg.runtime_state, "default") == 0)
    active_override = 0;
  cppc_transaction_clear(&cppc);
  for (size_t index = 0; index < network_count; index++)
    network_transaction_clear(&network[index]);
  return;

phase8_reconcile_failed:
  if (has_network) {
    for (size_t index = network_count; index-- > 0;) {
      if (network_rollback(&network[index]) != ERR_SUCCESS)
        result = ERR_UNCERTAIN;
    }
    if (has_affinity &&
        previous &&
        affinity_set_masks(previous->affinity_mask,
                           previous->affinity_freq_mask) != ERR_SUCCESS)
      result = ERR_UNCERTAIN;
  }
  if (has_dma &&
      scheduler_dma_latency(previous_dma) != ERR_SUCCESS)
    result = ERR_UNCERTAIN;
  if (has_aspm &&
      scheduler_set_aspm(previous_aspm) != ERR_SUCCESS)
    result = ERR_UNCERTAIN;
  if (has_cppc && cppc_rollback(&cppc) != ERR_SUCCESS)
    result = ERR_UNCERTAIN;
  if (previous) {
    char value[32];
    printf_sn(value, sizeof(value), "%d", previous->dynamic_epp);
    if (config_update("DYNAMIC_EPP", value) != ERR_SUCCESS)
      result = ERR_UNCERTAIN;
    if (config_update("PCIE_ASPM", previous->pcie_aspm) != ERR_SUCCESS)
      result = ERR_UNCERTAIN;
    printf_sn(value, sizeof(value), "%d", previous->dma_latency_guard);
    if (config_update("DMA_LATENCY_GUARD", value) != ERR_SUCCESS)
      result = ERR_UNCERTAIN;
    if (config_update("NET_PRESET", previous->net_preset) != ERR_SUCCESS)
      result = ERR_UNCERTAIN;
    if (config_update("NET_QDISC", previous->net_qdisc) != ERR_SUCCESS)
      result = ERR_UNCERTAIN;
    printf_sn(value, sizeof(value), "%d", previous->net_fastopen);
    if (config_update("NET_FASTOPEN", value) != ERR_SUCCESS)
      result = ERR_UNCERTAIN;
    printf_sn(value, sizeof(value), "%d", previous->net_rp_filter);
    if (config_update("NET_RP_FILTER", value) != ERR_SUCCESS)
      result = ERR_UNCERTAIN;
    printf_sn(value, sizeof(value), "%d", previous->net_source_route);
    if (config_update("NET_SOURCE_ROUTE", value) != ERR_SUCCESS)
      result = ERR_UNCERTAIN;
    if (config_update("NET_TCP_CONGESTION",
                      previous->net_tcp_congestion) != ERR_SUCCESS)
      result = ERR_UNCERTAIN;
    printf_sn(value, sizeof(value), "%d",
              previous->net_slow_start_idle);
    if (config_update("NET_SLOW_START_IDLE", value) != ERR_SUCCESS)
      result = ERR_UNCERTAIN;
    printf_sn(value, sizeof(value), "%d", previous->net_tcp_ecn);
    if (config_update("NET_TCP_ECN", value) != ERR_SUCCESS)
      result = ERR_UNCERTAIN;
    printf_sn(value, sizeof(value), "%d",
              previous->net_keepalive_enabled);
    if (config_update("NET_KEEPALIVE_ENABLED", value) != ERR_SUCCESS)
      result = ERR_UNCERTAIN;
    if (config_update("AFFINITY_MASK", previous->affinity_mask) !=
        ERR_SUCCESS)
      result = ERR_UNCERTAIN;
    if (config_update("AFFINITY_FREQ_MASK",
                      previous->affinity_freq_mask) != ERR_SUCCESS)
      result = ERR_UNCERTAIN;
    config_load(&cfg);
    active_override = previous_override;
  }
  journal_warn(result, "Phase 8 policy reconcile failed and was rolled back");
}

int runtime_entry(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  CPUStats p_stat = {0}, c_stat = {0};
  char current[32] = {0}, target[32] = {0};
  int server_fd;

  init_signals();
  openlog("x3d-toggle-runtime", LOG_PID, LOG_DAEMON);

  config_load(&cfg);
  mode_init_sysfs();
  aod_init_sysfs();
  status_init_sysfs();
  polling_hysteresis_reset();
  phase8_policy_reconcile(NULL);
  int boot_enabled = 0;
  int boot_known = 0;
  if (unit_boot_probe(&boot_enabled, &boot_known) != ERR_SUCCESS)
    journal_warn(ERR_STATUS, "Unable to snapshot service boot state");
  journal_info(SERVICE_START,
               "X3D Toggle Runtime Service starting (Session Log Initialized)");
  games_load(&gl);
  if (affinity_init() != ERR_SUCCESS) {
    journal_error(ERR_CGROUP, "Failed to initialize ephemeral partitions.");
  }

  (void)detection_init(cfg.ebpf_enable);

  cli_set_mode("frequency");

  if (strlen(cfg.runtime_state) == 0) {
    printf_sn(cfg.runtime_state, sizeof(cfg.runtime_state), "default");
  }

  if (strcmp(cfg.runtime_state, "default") == 0) {
    cli_set_mode("frequency");
  }

  server_fd = socket_setup();
  if (server_fd < 0) {
    detection_cleanup();
    journal_exit(1, "Failed to initialize IPC server");
  }
  if (server_fd >= FD_SETSIZE) {
    close(server_fd);
    server_fd = -1;
    detection_cleanup();
    journal_exit(1, "IPC server descriptor exceeds select() capacity");
  }
  ServerConfig https_config;
  if (server_config_snapshot(&https_config) != ERR_SUCCESS ||
      (https_config.enabled &&
       server_start(&https_config) != ERR_SUCCESS)) {
    close(server_fd);
    server_fd = -1;
    detection_cleanup();
    journal_exit(1, "Failed to initialize embedded HTTPS backend");
  }

  notify_ready();
  stats(&p_stat);

  fd_set readfds;
  struct timeval tv;
  struct timespec last_poll, last_eval, last_irq_watch = {0}, now;
  int debounce_pending = 0;
  int prev_scx_bypass = status_sched_ext_bypass_bore();
  clock_gettime(CLOCK_MONOTONIC, &last_poll);
  last_eval = last_poll;

  while (active_keep) {
    FD_ZERO(&readfds);
    int event_fd = detection_event_fd();
    int select_fd = server_fd;
    if (server_fd >= 0)
      FD_SET(server_fd, &readfds);
    if (event_fd >= 0 && event_fd < FD_SETSIZE) {
      FD_SET(event_fd, &readfds);
      if (event_fd > select_fd)
        select_fd = event_fd;
    }

    /* Sleep only until the next poll is due; IPC wakeups must not reset it */
    long interval_ms =
        (long)((cfg.polling_interval > 0) ? cfg.polling_interval : 3) * 1000L;
    clock_gettime(CLOCK_MONOTONIC, &now);
    long rem_ms = interval_ms - elapsed_ms(&last_poll, &now);
    if (rem_ms < 0)
      rem_ms = 0;
    if (debounce_pending) {
      long debounce_rem_ms =
          POLLING_EBPF_COOLDOWN_MS - elapsed_ms(&last_eval, &now);
      if (debounce_rem_ms < 0)
        debounce_rem_ms = 0;
      if (debounce_rem_ms < rem_ms)
        rem_ms = debounce_rem_ms;
    }
    tv.tv_sec = (time_t)(rem_ms / 1000L);
    tv.tv_usec = (rem_ms % 1000L) * 1000L;
    if (cfg.irq_watch) {
      long watch_rem_ms =
          last_irq_watch.tv_sec == 0
              ? 0
              : 5000L - elapsed_ms(&last_irq_watch, &now);
      if (watch_rem_ms < 0)
        watch_rem_ms = 0;
      if (watch_rem_ms < rem_ms) {
        rem_ms = watch_rem_ms;
        tv.tv_sec = (time_t)(rem_ms / 1000L);
        tv.tv_usec = (rem_ms % 1000L) * 1000L;
      }
    }

    int sel = select(select_fd + 1, &readfds, NULL, NULL, &tv);

    if (sel > 0 && FD_ISSET(server_fd, &readfds)) {
      socket_handle(server_fd);
      ipc_drain(server_fd);
    }
    if (sel > 0 && event_fd >= 0 && FD_ISSET(event_fd, &readfds)) {
      int prev_policy =
          (detection_engine() == DETECTION_EBPF) ? detection_policy() : 0;
      if (detection_consume(64) > 0) {
        int next_policy =
            (detection_engine() == DETECTION_EBPF) ? detection_policy() : -1;
        if (next_policy != prev_policy)
          poll_now = 1;
        else
          debounce_pending = 1;
      }
    }

    if (!active_keep)
      break;

    clock_gettime(CLOCK_MONOTONIC, &now);
    int timer_due = (elapsed_ms(&last_poll, &now) >= interval_ms);
    if (polling_ebpf_eval_due(poll_now, timer_due, debounce_pending,
                              elapsed_ms(&last_eval, &now),
                              POLLING_EBPF_COOLDOWN_MS)) {
      poll_now = 0;
      debounce_pending = 0;
      int now_scx_bypass = status_sched_ext_bypass_bore();
      if (prev_scx_bypass && !now_scx_bypass) {
        scheduler_reapply_saved_bore(cfg.sched_bore, cfg.sched_bit_shift,
                                     cfg.sched_burst_fork, cfg.sched_slice_us);
      }
      prev_scx_bypass = now_scx_bypass;
      int process_policy = 0;
      if (wrapper_lock == 0 && active_override == 0 &&
          strcmp(cfg.runtime_state, "default") == 0)
        process_policy = detection_policy();
      polling_run_policy(&p_stat, &c_stat, current, target, process_policy);
      last_eval = now;
      last_poll = now;
      socket_broadcast_status();
    }

    if (reload_flag) {
      reload_flag = 0;
      RuntimeConfig previous_config = cfg;
      config_load(&cfg);
      int detection_result =
          detection_reconcile(cfg.ebpf_enable,
                              previous_config.ebpf_enable !=
                                  cfg.ebpf_enable);
      (void)detection_result;
      poll_now = 1;
      polling_hysteresis_pending_reset();
      phase8_policy_reconcile(&previous_config);
      games_load(&gl);
      ServerConfig reloaded;
      if (server_config_snapshot(&reloaded) == ERR_SUCCESS) {
        int server_rc = server_reload(&reloaded);
        if (server_rc != ERR_SUCCESS)
          journal_error(server_rc,
                        "Failed to reload embedded HTTPS backend; it is "
                        "stopped until the next valid configuration");
      }
    }

    if (cfg.irq_watch) {
      clock_gettime(CLOCK_MONOTONIC, &now);
      if (last_irq_watch.tv_sec == 0 ||
          elapsed_ms(&last_irq_watch, &now) >= 5000L) {
        int watch_rc = irq_watch_tick();
        if (watch_rc != ERR_SUCCESS)
          journal_warn(watch_rc, "IRQ watch pass failed");
        clock_gettime(CLOCK_MONOTONIC, &last_irq_watch);
      }
    } else {
      last_irq_watch.tv_sec = 0;
      last_irq_watch.tv_nsec = 0;
    }
  }

  log_shutdown();

  server_stop();
  scheduler_shutdown();
  if (server_fd >= 0)
    close(server_fd);
  socket_close_subscribers();
  detection_cleanup();

  cppc_restore();
  unlink(IPC_PATH);
  closelog();

  return 0;
}
#endif

/* end of service.c */