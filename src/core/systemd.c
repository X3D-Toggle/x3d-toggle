/* Abstraction Layer Systemd Integration for the X3D Toggle Project
 * `systemd.c`
 * System wrapper that handles the volatile flag management of the backend.
 * Utilizes direct systemctl execution via fork/execve.
 */

#include "systemd.h"
#include "cppc.h"
#include "runtime.h"
#include "error.h"
#include "ipc.h"

static int boot_enabled_cached = 0;
static int boot_status_known = 0;

#define SERVICE_UNIT "x3d-toggle.service"
#define LOG_BUFFER_SIZE 128
#ifndef VAR_LOGS
#define VAR_LOGS "/var/log/x3d-toggle/logs"
#endif
#ifndef DIR_RUN
#define DIR_RUN "/run/x3d-toggle"
#endif
#ifndef offsetof
#define offsetof(type, member) ((size_t)&((type *)0)->member)
#endif

extern char **environ;

static int valid_managed_unit(const char *unit) {
  return unit && (strcmp(unit, SERVICE_UNIT) == 0 ||
                  strcmp(unit, "x3d-toggle-debug.service") == 0);
}

static int execute_unit_method(const char *method, const char *unit) {
  if (!method || !valid_managed_unit(unit))
    return ERR_INVALID_ARGS;
  if ((strcmp(method, "start") != 0 && strcmp(method, "stop") != 0) &&
      strcmp(unit, SERVICE_UNIT) != 0)
    return ERR_INVALID_ARGS;

  char *args[] = {(char *)"/usr/bin/systemctl", (char *)method,
                  (char *)unit, NULL};
  return ipc_run_process(args[0], args, IPC_SERVICE_TIMEOUT_MS, 1);
}

int unit_start_named(const char *unit) {
  return execute_unit_method("start", unit);
}

int unit_stop_named(const char *unit) {
  return execute_unit_method("stop", unit);
}

int unit_start(void) { return unit_start_named(SERVICE_UNIT); }
int unit_stop(void) { return unit_stop_named(SERVICE_UNIT); }
int unit_enable(void) { return execute_unit_method("enable", SERVICE_UNIT); }
int unit_disable(void) { return execute_unit_method("disable", SERVICE_UNIT); }
int unit_boot_enable(int enable) {
  if (enable != 0 && enable != 1)
    return ERR_INVALID_ARGS;
  int result = enable ? unit_enable() : unit_disable();
  if (result == ERR_SUCCESS) {
    boot_enabled_cached = enable;
    boot_status_known = 1;
  }
  return result;
}

int unit_boot_probe(int *enabled, int *known) {
  if (!enabled || !known)
    return ERR_INVALID_ARGS;
  *enabled = 0;
  *known = 0;
  char path[256];
  int length =
      printf_sn(path, sizeof(path), "%s/boot-state.%d", DIR_RUN, getpid());
  if (length <= 0 || (size_t)length >= sizeof(path))
    return ERR_LONG;
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (fd < 0)
    return ERR_IO;
  char *args[] = {(char *)"/usr/bin/systemctl", (char *)"is-enabled",
                  (char *)SERVICE_UNIT, NULL};
  (void)ipc_run_process_capture(args[0], args, environ,
                                 IPC_SERVICE_TIMEOUT_MS, fd);
  close(fd);
  fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0) {
    (void)unlink(path);
    return ERR_IO;
  }
  char output[128] = {0};
  ssize_t count = read(fd, output, sizeof(output) - 1);
  close(fd);
  (void)unlink(path);
  if (count <= 0)
    return ERR_IO;
  output[count] = '\0';
  char *end = strchr(output, '\n');
  if (end)
    *end = '\0';
  if (strcmp(output, "enabled") == 0 ||
      strcmp(output, "enabled-runtime") == 0 ||
      strcmp(output, "linked") == 0 ||
      strcmp(output, "linked-runtime") == 0 ||
      strcmp(output, "alias") == 0) {
    *enabled = 1;
    *known = 1;
    boot_enabled_cached = 1;
    boot_status_known = 1;
    return ERR_SUCCESS;
  }
  if (strcmp(output, "disabled") == 0 ||
      strcmp(output, "masked") == 0 ||
      strcmp(output, "static") == 0 ||
      strcmp(output, "indirect") == 0 ||
      strcmp(output, "generated") == 0 ||
      strcmp(output, "transient") == 0) {
    *enabled = 0;
    *known = 1;
    boot_enabled_cached = 0;
    boot_status_known = 1;
    return ERR_SUCCESS;
  }
  return ERR_IO;
}

int unit_boot_status(int *enabled, int *known) {
  if (!enabled || !known)
    return ERR_INVALID_ARGS;
  *enabled = boot_enabled_cached;
  *known = boot_status_known;
  return boot_status_known ? ERR_SUCCESS : ERR_UNSUPPORTED;
}

int unit_active(void) {
  char *args[] = {(char *)"/usr/bin/systemctl", (char *)"is-active",
                  (char *)SERVICE_UNIT, NULL};
  return ipc_run_process(args[0], args, IPC_SERVICE_TIMEOUT_MS, 1) ==
         ERR_SUCCESS;
}

int cli_unit_boot_enable(int argc, char *argv[]) {
  if (argc != 3)
    return ERR_SYNTAX;
  char payload[96];
  printf_sn(payload, sizeof(payload), "UNIT_BOOT_ENABLE %s", argv[2]);
  return socket_send(payload, NULL, 0);
}

volatile int active_override = 0;
volatile sig_atomic_t active_keep = 1;
volatile sig_atomic_t last_sig = 0;
volatile sig_atomic_t reload_flag = 0;
static volatile sig_atomic_t failsafe_active = 0;

static void sig_handler(int signum) {
  last_sig = signum;
  if (signum == SIGTERM || signum == SIGINT) {
    active_keep = 0;
  } else if (signum == SIGHUP) {
    reload_flag = 1;
  } else {
    runtime_failsafe(signum);
    _exit(signum);
  }
}

void init_signals(void) {
  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = sig_handler;
  sigemptyset(&(sa.sa_mask));
  sa.sa_flags = SA_RESTART;

  sigaction(SIGTERM, &sa, NULL);
  sigaction(SIGINT, &sa, NULL);
  sigaction(SIGHUP, &sa, NULL);

  sigaction(SIGSEGV, &sa, NULL);
  sigaction(SIGABRT, &sa, NULL);
  sigaction(SIGILL, &sa, NULL);
  sigaction(SIGFPE, &sa, NULL);
}

void notify_ready(void) {
  const char *sock_path = getenv("NOTIFY_SOCKET");
  if (!sock_path)
    return;

  int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (fd < 0)
    return;

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;

  size_t path_len = strlen(sock_path);
  if (path_len >= sizeof(addr.sun_path)) {
    path_len = sizeof(addr.sun_path) - 1;
  }

  if (sock_path[0] == '@') {
    addr.sun_path[0] = '\0';
    memcpy(addr.sun_path + 1, sock_path + 1, path_len - 1);
  } else {
    memcpy(addr.sun_path, sock_path, path_len);
  }

  __socklen_t addr_len = offsetof(struct sockaddr_un, sun_path) + path_len;

  const char *msg = "READY=1\n";
  (void)sendto(fd, msg, strlen(msg), MSG_NOSIGNAL, (struct sockaddr *)&addr,
               addr_len);
  close(fd);
}

void log_shutdown(void) {
  char buf[LOG_BUFFER_SIZE];
  printf_sn(buf, LOG_BUFFER_SIZE,
            "Shutting down runtime service... (Signal: %d)\n",
            (int)last_sig);
  write(2, buf, strlen(buf));
}

void runtime_restore(int signum) {
  (void)signum;
  cppc_restore();

  char *args[] = {(char *)"/bin/sh",
                  (char *)"/usr/lib/x3d-toggle/extras/toolsets/reset.sh",
                  NULL};
  char *envp[] = {(char *)"X3D_EXEC=1", NULL};
  (void)ipc_run_process_env(args[0], args, envp, IPC_SERVICE_TIMEOUT_MS, 1);
}

void runtime_failsafe(int sig) {
  if (failsafe_active)
    return;
  failsafe_active = 1;

  const char *msg = "FATAL: Emergency Failsafe Triggered. Restoring hardware...\n";
  write(2, msg, strlen(msg));

  cppc_restore();
  runtime_restore(sig);
}

/* end of SYSTEMD.C */
