/* Process Launch Wrapper for the X3D Toggle Project
 * `run.c`
 * Launches an application with deterministic per-process CCD affinity,
 * scheduler class, nice, and I/O priority (`gaming`, `unrestricted`,
 * `frequency`, `workstation`) without disrupting global mode, or with
 * `--global` to assert a session-wide cache-mode wrapper.
 *
 * Usage:
 *   x3d-toggle-run [--profile gaming|unrestricted|frequency|workstation]
 *                  [--global] [--no-irq] <executable> [args...]
 * Steam Launch Options:
 *   x3d-toggle-run %command%
 */

#include "libc.h"
#include "policy.h"

int run_game(int argc, char *argv[]) {
  int start_idx = (argc > 1 && strcmp(argv[1], "run") == 0) ? 2 : 1;
  return policy_run_command(argc, argv, start_idx);
}

int runtime_entry(int argc, char *argv[]) { return run_game(argc, argv); }

/* end of RUN.C */
