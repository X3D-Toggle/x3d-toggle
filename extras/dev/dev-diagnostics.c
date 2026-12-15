/* Developer Diagnostics for the X3D Toggle Project
 * `dev-diagnostics.c` - Linter and debug verbs (WITH_DEV=1)
 * Each verb runs scripts from extras/dev/dev-toolsets/. Base builds use the
 * weak fallbacks in extras/toolsets/diagnostics.c instead.
 */

#ifndef USR_LIBS
#define USR_LIBS "/usr/lib/x3d-toggle"
#endif
#ifndef VAR_AUDITS
#define VAR_AUDITS "/var/log/x3d-toggle/audits"
#endif

#include "xui.h"
#include "cli.h"
#include "error.h"
#include "ipc.h"
#include "libc.h"
#include "systemd.h"

extern char **environ;

/* Runs one lint tool with the shared session stamp; report=true prints its results */
static int run_lint_tool(const char *script, const char *session, bool report) {
  char path[BUFF_PATH];
  char session_arg[64];
  printf_sn(path, sizeof(path), "%s/extras/dev/dev-toolsets/%s", USR_LIBS,
            script);
  printf_sn(session_arg, sizeof(session_arg), "--session=%s", session);
  if (access(path, R_OK) != 0) {
    printf_step("'%s' is not installed in this build.", script);
    return ERR_UNSUPPORTED;
  }

  char *args[] = {(char *)"/usr/bin/sh", path, session_arg,
                  (char *)(report ? "--report" : "--quiet"), NULL};
  return ipc_run_process_env(args[0], args, environ, IPC_LINT_TIMEOUT_MS, 0);
}

int cli_diag_linter(int argc, char *argv[]) {
  static const char *const suite[] = {"clang.sh", "cppcheck.sh", "valgrind.sh",
                                      "shellcheck.sh"};
  const char *mode = (argc > 2) ? argv[2] : "all";
  const char *tool = NULL;

  if (strcmp(mode, "clang") == 0)
    tool = "clang.sh";
  else if (strcmp(mode, "cppc") == 0)
    tool = "cppcheck.sh";
  else if (strcmp(mode, "valgrind") == 0)
    tool = "valgrind.sh";
  else if (strcmp(mode, "shell") == 0)
    tool = "shellcheck.sh";
  else if (strcmp(mode, "all") != 0) {
    journal_error(ERR_SYNTAX,
                  "Usage: x3d-toggle linter [clang|cppc|valgrind|shell|all]");
    return ERR_SYNTAX;
  }

  /* One audit journal per invocation, shared by every tool it runs */
  struct timespec ts;
  char session[32];
  clock_gettime(CLOCK_REALTIME, &ts);
  printf_sn(session, sizeof(session), "%zu", (size_t)ts.tv_sec);

  printf_step("${SEARCH} Initiating Project Audit: Launching automated linter "
              "suite...");

  if (tool)
    return run_lint_tool(tool, session, true);

  int rc = ERR_SUCCESS;
  for (size_t i = 0; i < sizeof(suite) / sizeof(suite[0]); i++) {
    int r = run_lint_tool(suite[i], session, false);
    if (r == ERR_IO)
      rc = ERR_IO;
  }
  return rc;
}

int cli_diag_debug(int argc, char *argv[]) {
  if (unit_start_named("x3d-toggle-debug.service") != ERR_SUCCESS) {
    journal_error(ERR_POLKIT,
                  "x3d-toggle-debug.service authorization failed");
    return ERR_POLKIT;
  }

  const char *audit = VAR_AUDITS "/debug-current.audit";
  printf_step("${SEARCH} Debug observer started; audit stream: %s", audit);
  for (int i = 0; i < 100 && access(audit, R_OK) != 0; i++) {
    struct timespec wait = {.tv_sec = 0, .tv_nsec = 20000000L};
    nanosleep(&wait, NULL);
  }
  int interactive = isatty(FILENO_STDOUT);
  for (int i = 2; i < argc; i++) {
    if (strcmp(argv[i], "--gui-term") == 0)
      interactive = 1;
  }
  if (!interactive)
    return ERR_SUCCESS;

  char *args[] = {(char *)"/usr/bin/tail", (char *)"-F", (char *)audit,
                  NULL};
  int tail_rc =
      ipc_run_process(args[0], args, IPC_DEBUG_TAIL_TIMEOUT_MS, 0);
  (void)unit_stop_named("x3d-toggle-debug.service");
  return tail_rc == ERR_SUCCESS ? ERR_SUCCESS : ERR_IO;
}

/* Compatibility hook for older GUI callers. */
void launch_debug_observer(void) {
  (void)unit_start_named("x3d-toggle-debug.service");
}

/* end of DEV-DIAGNOSTICS.C */
