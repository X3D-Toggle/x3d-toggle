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
  static char bpf_path[BUFF_PATH];
  printf_sn(bpf_path, sizeof(bpf_path), "%s/bpf.o", USR_LIBS);
  if (access(bpf_path, F_OK) != 0) {
    printf_sn(bpf_path, sizeof(bpf_path), "%s/bpf.o", "/var/lib/x3d-toggle");
    if (access(bpf_path, F_OK) != 0) {
      if (access("build/bpf.o", F_OK) != 0) {
        return "MISSING (.O NOT FOUND)";
      }
      return "HEALTHY (DEV BUILD)";
    }
  }
  if (access(bpf_path, R_OK) != 0) {
    return "INACCESSIBLE (PERMISSION DENIED)";
  }
  return "HEALTHY";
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
