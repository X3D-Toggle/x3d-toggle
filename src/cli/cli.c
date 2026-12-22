/* CLI Transport Layer for the X3D Toggle Project
 * `cli.c`
 * Master dispatch table routing user inputs to modular backend controllers.
 */

#include "cli.h"
#include "policy.h"
#include "libc.h"
#include "config.h"
#include "error.h"
#include "ipc.h"
#include "systemd.h"
#include "xui.h"

#define _POSIX_C_SOURCE 202405L

const Command cmd_table[] = {
    {"enable", cli_service_enable,
     "Soft Wake: Start runtime service (no autostart)"},
    {"start", cli_service_start,
     "Hard Wake: Start runtime service and enable autostart"},
    {"wake", cli_service_wake,
     "Poke: Refresh state loop via IPC to active status"},
    {"sleep", cli_service_sleep,
     "Firm Sleep: Suspend runtime logic loop to sleep status"},
    {"stop", cli_service_stop, "Terminate: Stop runtime service gracefully"},
    {"disable", cli_service_disable,
     "Unregister: Stop and remove autostart rules"},
    {"elk", cli_service_enable, "Alias for enable/default"},
    {"rooster", cli_service_wake, "Alias for wake"},
    {"pause", cli_service_sleep, "Alias for sleep"},
    {"koala", cli_service_sleep, "Alias for sleep"},
    {"loris", cli_service_stop, "Alias for stop"},
    {"sloth", cli_service_disable, "Alias for disable"},
    {"sonic", cli_service_start, "Alias for start"},
    {"cache", cli_mode_cache,
     "Force CCD0: Prioritize 3D V-Cache, suspending runtime"},
    {"frequency", cli_mode_frequency,
     "Force CCD1: Prioritize frequency cores, suspending runtime"},
    {"dual", cli_mode_dual,
     "Unpark all: Maximize throughput across CCDs, suspending runtime"},
    {"swap", cli_mode_swap,
     "Invert Priority: Dynamically flip preferred core tags, suspending "
     "runtime"},
    {"auto", cli_mode_auto,
     "Hard Reset: Restore base CPPC states, removing service from autostart "
     "and terminating current session"},
    {"reset", cli_mode_reset,
     "Restore/Reprobe: Revert to autonomous runtime state by reloading current "
     "runtime configuration"},
    {"default", cli_mode_default,
     "Soft Reset: Restore runtime default configuration and restart, but leave "
     "CPPC and v-cache alone"},
    {"run", cli_run,
     "Process Policy: Launch command with CCD affinity, nice, scheduler & IO profile"},
    {"rabbit", cli_mode_cache, "Alias for cache"},
    {"cheetah", cli_mode_frequency, "Alias for frequency"},
    {"bear", cli_mode_dual, "Alias for dual"},
    {"chameleon", cli_mode_swap, "Alias for swap"},
    {"moose", cli_mode_default, "Alias for default"},
    {"elephant", cli_mode_reset, "Alias for reset"},
    {"interval", cli_config_interval,
     "Polling Rate: Adjust runtime evaluation loop frequency"},
    {"threshold", cli_config_threshold,
     "Compute Load: Adjust background compute detection threshold"},
    {"fallback", cli_config_fallback,
     "Baseline State: Hardware state with no active triggers"},
    {"detection", cli_config_detection,
     "Polling fallback strictness: Set DETECTION_LEVEL (0-2)"},
    {"polling", cli_config_polling,
     "Detection Mode: Disable eBPF and use polling exclusively"},
    {"ebpf", cli_config_ebpf,
     "Detection Mode: Prefer the embedded eBPF tracker; failures report the "
     "exact polling fallback reason"},
    {"server", cli_config_server,
     "Dashboard Server: Set dashboard URL and Port"},
    {"add", cli_config_add, "Watch: Append executable to trigger list"},
    {"remove", cli_config_remove, "Ignore: Strip executable from trigger list"},
    {"list", cli_config_list, "View: Output active monitored processes"},
    {"sync", cli_config_sync,
     "Persist: Flush session config to persistent storage"},
    {"update", cli_config_update,
     "Rebuild: Regenerate /etc/x3d-toggle.d from edited settings.conf / "
     "games.conf"},
    {"tick", cli_config_interval, "Alias for interval"},
    {"anchor", cli_config_fallback, "Alias for fallback"},
    {"commit", cli_config_sync, "Alias for sync"},
    {"bpf", cli_config_ebpf, "Alias for ebpf"},
    {"framework", cli_framework,
     "Orchestration: Access structural scaffolding and installation suite"},
    {"--gen-config", cli_config_generate,
     "Hidden: Generate C-native topology configuration"},
    {"dialog", cli_status_dialog, "Dynamic Monitor: Pop-out status window"},
    {"monitor", cli_status_dialog, "Alias for dialog"},
    {"owl", cli_status_owl,
     "Self-Contained Dashboard: Conditionally start runtime service & monitor"},
    {"linter", cli_diag_linter,
     "Developer Audit: Project-wide static and dynamic analysis scan"},
    {"latency-timer", cli_diag_latency_timer,
     "Diagnostics: Enable or disable mode switch timing"},
    {"switch-latency", cli_diag_latency_get,
     "Diagnostics: Read the last verified mode switch latency"},
    {"dry-run", cli_diag_dry_run,
     "Diagnostics: Validate a fixed Phase 8 target without writes"},
    {"debug", cli_diag_debug,
     "MVC Observer: Real-time runtime service and eBPF event monitor"},
    {"status", cli_diag_status,
     "Echo Snapshot: Service state and IPC connections"},
    {"watch", cli_status_watch,
     "Stream: Follow runtime status events over IPC"},
    {"rotate-log", cli_diag_rotate,
     "Clean: Truncate and compress standard logs"},
    {"rotate-audit", cli_diag_rotate,
     "Clean: Truncate and compress audit records"},
    {"rotate-all", cli_diag_rotate,
     "Clean: Truncate and compress all project logs"},
    {"journal-log", cli_diag_journal, "Journal: Manage project activity logs"},
    {"journal-audit", cli_diag_journal, "Journal: Manage diagnostic audits"},
    {"journal-coredump", cli_diag_journal, "Journal: Manage service coredumps"},
    {"journal-all", cli_diag_journal, "Journal: Manage all project logs"},
    {"journal-archive", cli_diag_archive,
     "Archive: Mandatory session zipping (.gz)"},
    {"trim", cli_diag_rotate, "Trim: Cleanup and retention management"},
    {"journal-dump", cli_diag_dump,
     "Journal: Analyze service coredumps via coredumpctl"},
    {"hawk", cli_diag_status, "Alias for status"},
    {"perf", cli_cppc_perf, "Set EPP via IPC: Maximum Performance (0x0)"},
    {"bal", cli_cppc_bal, "Set EPP via IPC: Balanced Performance"},
    {"eco", cli_cppc_eco, "Set EPP via IPC: Balanced Power"},
    {"power", cli_cppc_power, "Set EPP via IPC: Minimum Power (0xff)"},
    {"epp", cli_cppc_epp, "Set EPP_CCD via IPC: Shift focus [CCD] [VAL]"},
    {"cppc-mode", cli_cppc_mode, "Set PSTATE via IPC: Shift operational mode"},
    {"cppc-target", cli_cppc_target,
     "Set CPPC via IPC: Apply desired performance target"},
    {"governor", cli_cppc_governor,
     "Set GOVERNOR via IPC: Shift frequency scaling policy"},
    {"prefcore", cli_cppc_prefcore,
     "Set PREFCORE via IPC: Toggle highest_perf hints"},
    {"dynamic-epp", cli_cppc_dynamic_epp,
     "CPPC Dynamic EPP: Toggle amd_pstate dynamic EPP"},
    {"floor-frequency", cli_cppc_floor_frequency,
     "CPPC Floor: Apply a bounded per-CPU/all frequency floor"},
    {"profile", cli_config_profile,
     "Profiles: list/save/load/delete/overwrite/backup/purge"},
    {"process-rule", cli_config_process_rule,
     "Process Rules: list/add/remove bounded cache/frequency routes"},
    {"net-preset", cli_config_network_preset,
     "Network: Apply stock/balanced/throughput fixed preset"},
    {"emergency", cli_config_emergency,
     "Emergency: Confirmed default restore and profile wipe"},
    {"aspm", cli_scheduler_aspm,
     "Kernel: Apply a fixed PCIe ASPM policy"},
    {"dma-latency", cli_scheduler_dma_latency,
     "Kernel: Hold/release the CPU DMA latency guard"},
    {"boot-enable", cli_unit_boot_enable,
     "Service: Enable or disable boot persistence"},
    {"sched-gaming", cli_scheduler_gaming,
     "Scheduler: Tighten CFS to 3ms + BORE Shift 14"},
    {"sched-balanced", cli_scheduler_balanced,
     "Scheduler: Restore 5ms CFS + BORE Shift 12"},
    {"irq-bind", cli_irq_bind,
     "IRQ Affinity: Apply IRQ bindings from settings.conf"},
    {"irq-reset", cli_irq_reset,
     "IRQ Affinity: Teardown all IRQ bindings and restore irqbalance"},
    {"irq-status", cli_irq_status,
     "IRQ Affinity: Display current IRQ vector affinity map"},
    {"irq-udev", cli_irq_udev,
     "IRQ Affinity: Regenerate 99-x3d-irq.rules udev ruleset"},
    {"irq-watch", cli_irq_watch,
     "IRQ Affinity: Persistent loop to re-assert active bindings"},
    {"advanced", cli_advanced_config,
     "Advanced Configuration: Get/Set system tunables"},
    {"ux", cli_ux_launch,
     "Advanced UX: Launch configured desktop UX (GTK4 / Qt6)"},
    {"desktop", cli_ux_launch, "Alias for ux"},
    {"gui", cli_gui_launch,
     "Simple GUI: Launch configured simple GUI (KDialog / Zenity)"},
    {"kdialog", cli_kdialog_launch,
     "Simple GUI: Launch the KDE KDialog Control Panel"},
    {"zenity", cli_zenity_launch,
     "Simple GUI: Launch the GTK Zenity Control Panel"},
    {"ux-log", cli_gui_log, "Internal: Log UX errors"},
    {"gui-log", cli_gui_log, "Internal: Log GUI errors"},
    {"stress-cpu", cli_stress_cpu,
     "Compute Load: Generate mock throughput load for validation"},
    {"insults", cli_misc_insults,
     "The Great Book of Insults: View all funny failure messages"},
    {"bible", cli_misc_insults, "Alias for insults"},

    {NULL, NULL, NULL}};

const Command *find_command(const char *name) {
  if (!name || !name[0])
    return NULL;
  for (int i = 0; cmd_table[i].name != NULL; i++) {
    if (strcmp(cmd_table[i].name, name) == 0) {
      return &cmd_table[i];
    }
  }
  if (name[0] == '-') {
    const char *trimmed = name;
    while (*trimmed == '-')
      trimmed++;
    if (trimmed[0]) {
      for (int i = 0; cmd_table[i].name != NULL; i++) {
        if (strcmp(cmd_table[i].name, trimmed) == 0) {
          return &cmd_table[i];
        }
      }
    }
  }
  return NULL;
}

int cli_run(int argc, char *argv[]) {
  return policy_run_command(argc, argv, 2);
}

int cli_framework(int argc, char *argv[]) {
  if (argc < 3) {
    journal_error(ERR_SYNTAX, "Usage: x3d framework [ARGS...]");
    return ERR_SYNTAX;
  }

  printf_step("${GEAR} Initiating Framework Orchestration...");

  char *framework_path = (char *)"/usr/lib/x3d-toggle/framework/framework.sh";
  char *args[32];
  int idx = 0;
  args[idx++] = (char *)"/bin/sh";
  args[idx++] = framework_path;
  for (int i = 2; i < argc && idx < 31; i++) {
    args[idx++] = argv[i];
  }
  args[idx] = NULL;
  char *env[] = {(char *)"X3D_EXEC=1", (char *)"X3D_FRAMEWORK=1",
                 (char *)"X3D_TOGGLE=.", NULL};
  return ipc_run_process_env(args[0], args, env, IPC_TOOL_TIMEOUT_MS, 0);
}

int cli_service_enable(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  printf_step(
      "${ROCKET} Initializing X3D Toggle Runtime Service (Current Session)...");

  int res = unit_start();
  if (res == 0) {
    int ipc_res = socket_send("SET_RUNTIME default", NULL, 0);
    if (ipc_res != ERR_SUCCESS) {
      journal_error(ERR_IPC, ipc_res);
      return ipc_res;
    }

    printf_step("${ALRIGHT} Soft Wake: Runtime service started and automation "
                "ENABLED for current session.");
    return 0;
  }

  journal_error(ERR_RUNTIME,
                "Failed to start systemd service via DBus. (Code: %d)", res);
  return 1;
}

int cli_service_start(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  int res = unit_enable();
  if (res != 0) {
    journal_error(ERR_RUNTIME,
                  "Failed to register autostart via DBus. (Code: %d)", res);
  }

  return cli_service_enable(argc, argv);
}

int cli_service_wake(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  int res = socket_send("SERVICE_WAKE", NULL, 0);

  if (res == ERR_SUCCESS) {
    printf_step(
        "${CHICKEN} Poke: Runtime orchestration re-enabled via IPC.");
    return 0;
  }

  journal_error(
      ERR_IPC,
      "Failed to poke runtime service (Code: %d). Is the service actively "
      "running?",
      res);
  return 1;
}

int cli_service_sleep(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  int ipc_res = socket_send("SET_RUNTIME manual", NULL, 0);

  if (ipc_res == 0) {
    printf_step("${SLEEPY} Firm Sleep: Runtime logic loop suspended.");
    printf_step("Manual hardware overrides will now persist without runtime "
                "interference.");
    return 0;
  }

  journal_error(
      ERR_IPC,
      "Failed to suspend runtime service (Code: %d). Is the service actively "
      "running?",
      ipc_res);
  return 1;
}

int cli_service_stop(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  printf_step("${STOPSIGN} Terminating Runtime Service...");

  if (unit_stop() == 0) {
    printf_step("${ALRIGHT} Runtime service gracefully STOPPED.");
    return 0;
  }

  journal_error(ERR_RUNTIME, "Failed to stop systemd service via DBus.");
  return 1;
}

int cli_service_disable(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  printf_step("${WIPE} Unregistering Runtime Service autostart rules...");

  int state_res = socket_send("SET_RUNTIME manual", NULL, 0);
  if (state_res != ERR_SUCCESS)
    return state_res;

  int res = unit_disable();
  if (res == 0) {
    (void)unit_stop();
    printf_step(
        "${ALRIGHT} Success: x3d-toggle.service is now disabled and stopped.");
    return 0;
  }

  journal_error(res, "Could not disable x3d-toggle.service via DBus.");
  return 1;
}

/* end of CLI.C */
