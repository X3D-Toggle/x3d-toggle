/* Automation backend for the X3D Toggle Project
 * `service.c`
 * Orchestrates the logistics of automated polling and eBPF functionality
 * while ensuring user-defined settings are persistent. Mimics the behavior
 * of the native Windows driver by deterministically switching CCD priority.
 * Utilizes the shared IPC module for passwordless CLI configuration.
 */

#include "runtime.h"
#include "engine/bpf/bpf-user.h"
#include "config.h" // IWYU pragma: keep
#include "affinity.h"
#include "cppc.h"
#include "error.h"
#include "games.h"
#include "ipc.h"
#include "irq.h"
#include "polling.h"
#include "status.h"
#include "systemd.h"
#include "xui.h"

extern char **environ;

extern volatile int socket_ready;
extern DaemonConfig cfg;

gamelist gl;
bool bpf_active = false;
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

int daemon(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  CPUStats p_stat = {0}, c_stat = {0};
  char current[32] = {0}, target[32] = {0};
  int server_fd;

  init_signals();
  openlog("x3d-toggle-runtime", LOG_PID, LOG_DAEMON);

  config_load(&cfg);
  journal_info(DAEMON_START,
               "X3D Toggle Daemon starting (Session Log Initialized)");
  games_load(&gl);
  if (affinity_init() != ERR_SUCCESS) {
    journal_error(ERR_CGROUP, "Failed to initialize ephemeral partitions.");
  }

  if (cfg.ebpf_enable) {
    bpf_active = bpf_init();
  }

  cli_set_mode("frequency");

  if (strlen(cfg.daemon_state) == 0) {
    printf_sn(cfg.daemon_state, sizeof(cfg.daemon_state), "default");
  }

  if (strcmp(cfg.daemon_state, "default") == 0) {
    cli_set_mode("frequency");
  }

  server_fd = socket_setup();
  if (server_fd < 0) {
    journal_exit(1, "Failed to initialize IPC server");
  }

  notify_ready();
  stats(&p_stat);

  fd_set readfds;
  struct timeval tv;
  struct timespec last_poll, last_irq_watch = {0}, now;
  clock_gettime(CLOCK_MONOTONIC, &last_poll);

  while (active_keep) {
    FD_ZERO(&readfds);
    if (server_fd >= 0)
      FD_SET(server_fd, &readfds);

    /* Sleep only until the next poll is due; IPC wakeups must not reset it */
    long interval_ms =
        (long)((cfg.polling_interval > 0) ? cfg.polling_interval : 3) * 1000L;
    clock_gettime(CLOCK_MONOTONIC, &now);
    long rem_ms = interval_ms - elapsed_ms(&last_poll, &now);
    if (rem_ms < 0)
      rem_ms = 0;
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

    int sel = select(server_fd + 1, &readfds, NULL, NULL, &tv);

    if (sel > 0 && FD_ISSET(server_fd, &readfds)) {
      socket_handle(server_fd);
      ipc_drain(server_fd);
    }

    if (!active_keep)
      break;

    clock_gettime(CLOCK_MONOTONIC, &now);
    if (poll_now || elapsed_ms(&last_poll, &now) >= interval_ms) {
      poll_now = 0;
      polling_run(&p_stat, &c_stat, current, target);
      last_poll = now;
      socket_broadcast_status();
    }

    if (reload_flag) {
      reload_flag = 0;
      config_load(&cfg);
      games_load(&gl);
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

  if (server_fd >= 0)
    close(server_fd);
  socket_close_subscribers();
  if (bpf_active)
    bpf_cleanup();

  cppc_restore();
  unlink(IPC_PATH);
  closelog();

  return 0;
}
#endif

/* end of service.c */