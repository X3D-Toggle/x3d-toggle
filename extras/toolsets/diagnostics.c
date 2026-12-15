/* Logging & Diagnostics for the X3D Toggle Project
 * `diagnostics.c` - Backend Migration
 * IPC Command and Status Verifications
 */

#ifndef USR_LIBS
#define USR_LIBS "/usr/lib/x3d-toggle"
#endif

#include "xui.h"
#include "cli.h"
#include "error.h"
#include "ipc.h"
#include "libc.h"
#include "modes.h"
#include "status.h"

const char *diag_ebpf(void) {
  static char health[96];
  char info[768] = "";
  if (socket_send("RUNTIME_INFO", info, sizeof(info)) != 0)
    return "INACTIVE (SERVICE OFFLINE)";

  const char *engine = strstr(info, "DETECTION_ENGINE=");
  const char *reason = strstr(info, "DETECTION_REASON=");
  if (engine && strncmp(engine + 17, "EBPF", 4) == 0) {
    printf_sn(health, sizeof(health), "HEALTHY (EBPF ACTIVE)");
  } else if (reason && strncmp(reason + 17, "USER_DISABLED", 13) == 0) {
    printf_sn(health, sizeof(health), "POLLING (MANUAL)");
  } else {
    printf_sn(health, sizeof(health), "POLLING (EBPF FALLBACK)");
  }
  return health;
}

void diag_restore(int signum) {
  (void)signum;
  cppc_restore();
  cli_set_dual();
}

void diag_failsafe(int sig) {
  syslog(LOG_CRIT,
         "FATAL: Emergency Failsafe Triggered by signal %d. Restoring hardware "
         "state...",
         sig);
  cppc_restore();
  diag_restore(sig);
}

/* Developer verbs live in extras/dev/dev-diagnostics.c. These weak fallbacks
 * keep the base CLI linking when that file is not built (WITH_DEV=0). */
__attribute__((weak)) int cli_diag_linter(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  printf_step("'linter' requires the optional x3d-toggle-dev package.");
  return ERR_UNSUPPORTED;
}

__attribute__((weak)) int cli_diag_debug(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  printf_step("'debug' requires the optional x3d-toggle-dev package.");
  return ERR_UNSUPPORTED;
}

int cli_diag_latency_timer(int argc, char *argv[]) {
  if (argc != 3)
    return ERR_SYNTAX;
  char command[96];
  printf_sn(command, sizeof(command), "SET_LATENCY_TIMER %s", argv[2]);
  return socket_send(command, NULL, 0);
}

int cli_diag_latency_get(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  char response[256] = {0};
  int result = socket_send("GET_SWITCH_LATENCY", response, sizeof(response));
  if (result == ERR_SUCCESS)
    printf_string("%s", response);
  return result;
}

int cli_diag_dry_run(int argc, char *argv[]) {
  if (argc < 3)
    return ERR_SYNTAX;
  char command[512] = "DRY_RUN ";
  for (int index = 2; index < argc; index++) {
    if (index > 2 &&
        strlcat_local(command, " ", sizeof(command)) >= sizeof(command))
      return ERR_LONG;
    if (strlcat_local(command, argv[index], sizeof(command)) >=
        sizeof(command))
      return ERR_LONG;
  }
  char response[IPC_RESPONSE_MAX] = {0};
  int result = socket_send(command, response, sizeof(response));
  if (result == ERR_SUCCESS)
    printf_string("%s", response);
  return result;
}

int diag_dry_run(const char *target, char *out, size_t out_size) {
  if (!target || !out || out_size < 2)
    return ERR_INVALID_ARGS;
  const char *resources = NULL;
  static const char *const targets[] = {
      "NET_APPLY_PRESET stock",
      "NET_APPLY_PRESET balanced",
      "NET_APPLY_PRESET throughput",
      "SET_DYNAMIC_EPP 0",
      "SET_DYNAMIC_EPP 1",
      "SET_DMA_LATENCY 0",
      "SET_DMA_LATENCY 1",
      "UNIT_BOOT_ENABLE 0",
      "UNIT_BOOT_ENABLE 1",
      "mode cache",
      "mode frequency",
      "mode dual",
      "mode reset",
      "PROFILE load",
      "PROC_RULE apply",
      "EMERGENCY OVERRIDE"};
  int valid = 0;
  for (size_t index = 0; index < sizeof(targets) / sizeof(targets[0]); index++)
    if (strcmp(target, targets[index]) == 0) {
      valid = 1;
      break;
    }
  if (!valid)
    return ERR_SYNTAX;
  if (strncmp(target, "NET_APPLY_PRESET ", 17) == 0)
    resources = "fixed /proc/sys/net preset table";
  else if (strncmp(target, "SET_DYNAMIC_EPP ", 16) == 0)
    resources = "fixed amd_pstate dynamic_epp candidate";
  else if (strncmp(target, "SET_DMA_LATENCY ", 16) == 0)
    resources = "/dev/cpu_dma_latency descriptor";
  else if (strncmp(target, "UNIT_BOOT_ENABLE ", 17) == 0)
    resources = "x3d-toggle.service enablement";
  else if (strncmp(target, "mode ", 5) == 0)
    resources = "fixed amd_x3d_mode write/readback plan";
  else if (strcmp(target, "PROFILE load") == 0)
    resources = "validated config/rule profile plan";
  else if (strcmp(target, "PROC_RULE apply") == 0)
    resources = "bounded process-rule cgroup plan";
  else
    resources = "default restore and profile purge plan";
  int length =
      printf_sn(out, out_size,
                "TARGET=%s\nRESULT=VALIDATED\nRESOURCES=%s\nWRITES=0",
                target, resources);
  return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
}

/* cppcheck-suppress constParameter ; signature fixed by CLI dispatch table */
int cli_diag_journal(int argc, char *argv[]) {
  if (argc < 3 || strcmp(argv[2], "-rotate") != 0) {
    journal_error(ERR_SYNTAX, "Usage: x3d-toggle journal-[type] -rotate");
    return ERR_SYNTAX;
  }

  const char *sub = argv[1];
  const char *flag = "--all";

  if (strcmp(sub, "journal-log") == 0)
    flag = "--log";
  else if (strcmp(sub, "journal-audit") == 0)
    flag = "--audit";
  else if (strcmp(sub, "journal-coredump") == 0)
    flag = "--coredump";

  printf_step("${WIPE} Initiating modular rotation of journals: %s...", flag);

  char rotate_path[BUFF_PATH];
  printf_sn(rotate_path, sizeof(rotate_path), "%s/extras/toolsets/rotate.sh",
            USR_LIBS);
  char *args[] = {(char *)"/usr/bin/sh", rotate_path, (char *)flag, NULL};
  char *env[] = {(char *)"X3D_EXEC=1", NULL};
  return ipc_run_process_env(args[0], args, env, IPC_DIAG_TIMEOUT_MS, 0);
}

int cli_diag_archive(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  printf_step(
      "${PACKAGE} Finalizing diagnostics: Zipping all current session data...");

  char archive_path[BUFF_PATH];
  printf_sn(archive_path, sizeof(archive_path),
            "%s/extras/toolsets/archive.sh", USR_LIBS);
  char *args[] = {(char *)"/usr/bin/sh", archive_path, NULL};
  char *env[] = {(char *)"X3D_EXEC=1", NULL};
  return ipc_run_process_env(args[0], args, env, IPC_DIAG_TIMEOUT_MS, 0);
}

int cli_diag_dump(int argc, char *argv[]) {
  /* As systemd ExecStopPost, only analyze coredumps if the service actually
   * crashed; otherwise stale historical dumps are reprinted on every stop. */
  const char *svc_res = getenv("SERVICE_RESULT");
  if (svc_res && svc_res[0] && strcmp(svc_res, "core-dump") != 0)
    return ERR_SUCCESS;

  char dump_path[BUFF_PATH];
  printf_sn(dump_path, sizeof(dump_path), "%s/extras/toolsets/coredump.sh",
            USR_LIBS);
  char *editor = (argc > 2) ? argv[2] : (char *)"none";
  char *args[] = {(char *)"/usr/bin/sh", dump_path, editor, NULL};
  char *env[] = {(char *)"X3D_EXEC=1", NULL};
  return ipc_run_process_env(args[0], args, env, IPC_DIAG_TIMEOUT_MS, 0);
}

/* cppcheck-suppress constParameter ; signature fixed by CLI dispatch table */
int cli_diag_rotate(int argc, char *argv[]) {
  (void)argc;
  const char *sub = argv[1];
  const char *flag = "--all";

  if (strcmp(sub, "rotate-log") == 0)
    flag = "--log";
  else if (strcmp(sub, "rotate-audit") == 0)
    flag = "--audit";

  printf_step("${WIPE} Initiating modular rotation of logs: %s...", flag);

  char rotate_path[BUFF_PATH];
  printf_sn(rotate_path, sizeof(rotate_path), "%s/extras/toolsets/rotate.sh",
            USR_LIBS);
  char *args[] = {(char *)"/usr/bin/sh", rotate_path, (char *)flag, NULL};
  char *env[] = {(char *)"X3D_EXEC=1", NULL};
  return ipc_run_process_env(args[0], args, env, IPC_DIAG_TIMEOUT_MS, 0);
}

/* end of DIAGNOSTICS.C */
