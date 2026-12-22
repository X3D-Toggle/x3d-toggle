/* Error Handling Logic for the X3D Toggle Project
 * `error.c`
 * Handles all stdout, stderr and logging routing logic.
 * Also implements an error handling dispatch table for diagnostics.
 */

#include "error.h"
#include "cppc.h" // IWYU pragma: keep
#include "libc.h"
#include "systemd.h"
#include "xui.h"

#ifndef VAR_LOGS
#define VAR_LOGS "/var/log/x3d-toggle/logs"
#endif

static char buffer_deferred[4096] = {0};
static int buffer_active = 0;

typedef struct {
  const char *summary;
  const char *details;
} msg_t;

static const msg_t registry_msg[] = {
    [0] = {"Success", "Operation completed successfully"},
    [1] = {"Target Sysfs node or file not found",
           "Path missing or inaccessible: %s"},
    [2] = {"Permission denied", "Access to hardware restricted: %s"},
    [3] = {"I/O failure during hardware write", "Sysfs write failed for %s"},
    [4] = {"Service communication failure",
           "Failed to contact runtime service (Code: %d)"},
    [5] = {"Hardware transition rejected",
           "SMU rejected state change (Code: %d)"},
    [6] = {"Invalid command syntax", "Syntax error: %s"},
    [7] = {"Polkit elevation failed", "Privilege escalation denied"},
    [8] = {"Internal runtime state collision", "Runtime error: %s"},
    [9] = {"Unknown command or process", "%s"},
    [10] = {"System state anomaly",
            "Service offline. Start the exact X3D Toggle service through Polkit."},
    [11] = {"System state anomaly", "Hint: Shell session lacks 'x3d-toggle' "
                                    "group. Try full logout or 'sudo'."},
    [12] = {"System state anomaly",
            "Note: Only functional when amd_pstate is in 'passive' mode."},
    [13] = {"Invalid command syntax",
            "Usage: x3d profile [add|save|load|delete] [profile_name]"},
    [14] = {"System state anomaly",
            "Hint: Service is offline or socket missing at %s"},
    [15] = {"I/O failure during local write",
            "Error opening local game list: %s"},
    [16] = {"I/O failure during local write",
            "Remove-game for '%s' not yet implemented."},
    [17] = {"Service communication failure",
            "Failed to retrieve service status."},
    [18] = {"Invalid command syntax", "Usage: x3d cppc [auto|high|normal|low]"},
    [19] = {"Invalid command syntax",
            "Usage: x3d [epp-target|epp-raw] [ARGS...]"},
    [20] = {"Invalid command syntax",
            "Usage: x3d governor [performance|powersave|schedutil]"},
    [21] = {"Invalid command syntax",
            "Usage: x3d [boost|park|unpark|tdp|smt|plat] [ARGS...]"},
    [22] = {"IPC Socket Failure", "Failed to create AF_UNIX socket: %s"},
    [23] = {"IPC Bind Failure", "Failed to bind IPC socket to %s: %s"},
    [24] = {"IPC Ownership Failure",
            "Failed to chown socket to x3d-toggle group: %s"},
    [25] = {"IPC Permission Failure",
            "Failed to enforce 0660 permissions on %s: %s"},
    [26] = {"IPC Listen Failure", "Failed to listen on IPC socket: %s"},
    [27] = {"BPF Load Failure", "Failed to load eBPF object: %s"},
    [28] = {"Linter failure",
            "Automated audit suite reported errors (Code: %d)"},
    [29] = {"Memory allocation failure", "Failed to allocate %zu bytes"},
    [30] = {"Critical Error: Configuration File Not Found",
            "/etc/x3d-toggle.d user configuration file is missing. Run the "
            "installer "
            "or regenerate it."},
    [31] = {"Scaffolding Component Failure", "Failed to generate: %s"},
    [32] = {"Build Artifact Permission Overlap",
            "Permission denied on: %s. Run 'sudo make clean'."},
    [33] = {"OBLITERATION ABORTED: Self-Destruction Guard Triggered",
            "Safety Check failed: You are currently working inside the "
            "directory you are trying to delete. Path: %s"},
    [34] = {"Cgroup Resource Isolation Failed",
            "Ephemeral core-set migration rejected (Locked or restricted): %s"},
    [35] = {"Affinity Migration Disruption",
            "Universal Protocol failed to migrate process affinity (Code: %d)"},
    [36] = {"GUI Execution Failure", "Dashboard error: %s"},
    [37] = {"Direct execution restricted",
            "Please use the 'x3d-toggle' CLI or run via the installer."},
    [39] = {"Path component too long", "Assembled path exceeds 4096 bytes: %s"},
    [40] = {"IRQ Binding Failed",
            "Failed to write affinity mask for IRQ %d: %s"},
    [41] = {"IRQ MSI Verification Failed",
            "Device %s is not using MSI; legacy APIC pin detected"},
    [42] = {"irqbalance Control Failed", "Failed to %s irqbalance service: %s"},
    [43] = {"udev Rule Generation Failed",
            "Could not write 99-x3d-irq.rules: %s"},
    [44] = {"IRQ Discovery Failed",
            "No IRQ vectors found for device class: %s"},
    [45] = {"IRQ Teardown Incomplete",
            "Failed to restore affinity for IRQ %d; system may require reboot"},
    [46] = {"IRQ Coalescing Error",
            "Failed to apply ethtool parameters to NIC: %s"},
    [47] = {"IRQ Watch Error",
            "Runtime polling loop encountered an unexpected failure"},
    [48] = {"Unsupported kernel feature",
            "Feature '%s' not supported by the current kernel."},
    [49] = {"IPC protocol version mismatch",
            "Client (v%d) and runtime service (%s) IPC versions differ. Restart "
            "x3d-toggle.service."},
    [50] = {"IPC operation timed out",
            "The request was not retried because its outcome is uncertain."},
    [51] = {"IPC response unavailable",
            "The request may have committed; it was not replayed."},
};

static const msg_t registry_status[] = {
    [0] = {"Success", "Operation successful"},
    [1] = {"Hardware Defaults", "Native heuristics restored via %s"},
    [2] = {"Configuration Synced", "Runtime configuration flushed to disk"},
    [3] = {"Process Watchlist Updated", "Added '%s' to %s"},
    [4] = {"Profile Action Successful", "%s"},
    [5] = {"EPP Heuristic Applied", "EPP set to: %s"},
    [6] = {"P-State Mode Shifted", "amd_pstate operational mode set to: %s"},
    [7] = {"CPPC Target Applied",
           "Desired Performance Target register set to: %s"},
    [8] = {"Governor Shifted", "CPUFreq scaling governor set to: %s"},
    [9] = {"Preferred Cores Toggled", "CPPC highest_perf hints toggled: %s"},
    [10] = {"Boost State Toggled", "Precision Boost override: %s"},
    [11] = {"Service Initialization",
            "X3D Toggle Runtime Service started successfully."},
    [12] = {"BPF Game Detection", "Process '%s' (PID %d) %s. Active: %d"},
    [13] = {"State Transition", "Target: %s | Sysfs: %s | Load: %.1f%%"},
    [14] = {"IPC Server Ready",
            "IPC server bound to %s with strict 0660 permissions."},
    [15] = {"Process Watchlist Updated", "Removed '%s' from %s"},
    [16] = {"Dialog Already Active",
            "Status monitor is already open. Close the existing window first."},
    [17] = {"Developer Sync",
            "UI Framework and build artifacts successfully re-scaffolded."}};

void journal_syslog(int prio, const char *summary, const char *ctx) {
  /* Open per message so no descriptor outlives the call */
  int syslog_fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (syslog_fd < 0)
    return;

  struct sockaddr_un addr = {0};
  addr.sun_family = AF_UNIX;
  printf_sn(addr.sun_path, sizeof(addr.sun_path),
            "/run/systemd/journal/socket");

  char buf[2048];
  int len = printf_sn(buf, sizeof(buf),
                      "PRIORITY=%d\n"
                      "SYSLOG_IDENTIFIER=x3d-toggle\n"
                      "MESSAGE=%s: %s\n",
                      prio, summary, ctx);

  sendto(syslog_fd, buf, len, 0, (struct sockaddr *)&addr, sizeof(addr));
  close(syslog_fd);
}

static int ensure_user_log_dir(char *out, size_t out_size) {
  char base[256];
  const char *xdg = getenv("XDG_STATE_HOME");
  if (xdg && xdg[0] == '/') {
    printf_sn(base, sizeof(base), "%s", xdg);
  } else {
    const char *home = getenv("HOME");
    if (!home || home[0] != '/')
      return -1;
    char dot_local[256];
    printf_sn(dot_local, sizeof(dot_local), "%s/.local", home);
    (void)mkdir(dot_local, 0700);
    printf_sn(base, sizeof(base), "%s/.local/state", home);
  }
  (void)mkdir(base, 0700);

  char app_dir[256];
  printf_sn(app_dir, sizeof(app_dir), "%s/x3d-toggle", base);
  (void)mkdir(app_dir, 0700);

  printf_sn(out, out_size, "%s/logs", app_dir);
  (void)mkdir(out, 0700);
  struct stat st;
  return (stat(out, &st) == 0 && S_ISDIR(st.st_mode)) ? 0 : -1;
}

void journal_file(const char *level, const char *summary, const char *ctx) {
  static char log_path[256] = {0};
  static int use_system_log = -1;
  static uid_t target_uid = 0;
  static gid_t target_gid = 0;
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);

  if (log_path[0] == 0) {
    uid_t euid = geteuid();
    struct stat dir_st;
    if (stat(VAR_LOGS, &dir_st) == 0 && S_ISDIR(dir_st.st_mode) &&
        (euid == 0 || euid == dir_st.st_uid)) {
      use_system_log = 1;
      target_uid = dir_st.st_uid;
      target_gid = dir_st.st_gid;
      printf_sn(log_path, sizeof(log_path), VAR_LOGS "/x3d-%zu.log",
                (size_t)ts.tv_sec);
    } else {
      use_system_log = 0;
      char user_dir[256];
      if (ensure_user_log_dir(user_dir, sizeof(user_dir)) == 0) {
        printf_sn(log_path, sizeof(log_path), "%s/x3d-%zu.log", user_dir,
                  (size_t)ts.tv_sec);
      }
    }
  }

  char timestamp[32];
  printf_sn(timestamp, sizeof(timestamp), "%zu", (size_t)ts.tv_sec);

  int pri = LOG_INFO;
  if (strcmp(level, "ERR") == 0)
    pri = LOG_ERR;
  else if (strcmp(level, "WRN") == 0)
    pri = LOG_WARNING;
  else if (strcmp(level, "FTL") == 0)
    pri = LOG_CRIT;
  else if (strcmp(level, "DBG") == 0)
    pri = LOG_INFO;

  journal_syslog(pri, summary, ctx);

  if (log_path[0] == 0)
    return;

  char buf[2048];
  int len = printf_sn(buf, sizeof(buf), "[%s] [%s] %s: %s\n", timestamp, level,
                      summary, ctx);

  mode_t mode = use_system_log ? 0664 : 0600;
  int is_new = (access(log_path, F_OK) != 0);
  int fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW, mode);
  if (fd >= 0) {
    if (is_new) {
      (void)fchmod(fd, mode);
      if (use_system_log && geteuid() == 0 && target_uid != 0)
        (void)fchown(fd, target_uid, target_gid);
    }
    write(fd, buf, len);
    close(fd);
  }
}

static msg_t journal_get(error_code code) {
  int val = (int)code;
  int status_max = (int)(sizeof(registry_status) / sizeof(registry_status[0]));
  int msg_max = (int)(sizeof(registry_msg) / sizeof(registry_msg[0]));

  if (val > 0 && val < status_max)
    return registry_status[val];

  val = (val < 0) ? -val : val;
  if (val < msg_max)
    return registry_msg[val];

  return (msg_t){"Unknown Condition", "Unknown code generated"};
}

const char *journal_string(int code) {
  return journal_get((error_code)code).summary;
}

const char *journal_strerror(int err) {
  static const char *msgs[] = {[0] = "Success",
                               [1] = "Operation not permitted",
                               [2] = "No such file or directory",
                               [3] = "No such process",
                               [4] = "Interrupted system call",
                               [5] = "I/O error",
                               [6] = "No such device or address",
                               [7] = "Argument list too long",
                               [8] = "Exec format error",
                               [9] = "Bad file number",
                               [10] = "No child processes",
                               [11] = "Try again",
                               [12] = "Out of memory",
                               [13] = "Permission denied",
                               [14] = "Bad address",
                               [15] = "Block device required",
                               [16] = "Device or resource busy",
                               [17] = "File exists",
                               [18] = "Cross-device link",
                               [19] = "No such device",
                               [20] = "Not a directory",
                               [21] = "Is a directory",
                               [22] = "Invalid argument",
                               [23] = "File table overflow",
                               [24] = "Too many open files",
                               [25] = "Inappropriate ioctl for device",
                               [26] = "Text file busy",
                               [27] = "File too large",
                               [28] = "No space left on device",
                               [29] = "Illegal seek",
                               [30] = "Read-only file system",
                               [31] = "Too many links",
                               [32] = "Broken pipe",
                               [33] = "Math argument out of domain",
                               [34] = "Math result not representable",
                               [35] = "Resource deadlock would occur",
                               [36] = "File name too long"};
  if (err < 0)
    err = -err;
  if (err >= 0 && err < (int)(sizeof(msgs) / sizeof(msgs[0])))
    return msgs[err];
  return "Unknown error";
}

void journal_error(error_code code, ...) {
  msg_t msg = journal_get(code);
  char ctx[1024];
  va_list args;
  va_start(args, code);
  printf_vsn(ctx, sizeof(ctx), msg.details, args);
  va_end(args);

  printf_step("2,${COLOR_RED}${XOUT} Error: ${COLOR_RESET}%s. [X3D-%d]",
              msg.summary, (int)code < 0 ? -(int)code : (int)code);
  printf_step("2,${COLOR_RED}Context: ${COLOR_RESET}%s", ctx);

  journal_file("ERR", msg.summary, ctx);

  if ((int)code == ERR_CONF) {
    runtime_failsafe(-1);
  }
}

void journal_warn(error_code code, ...) {
  msg_t msg = journal_get(code);

  char ctx[1024];
  va_list args;
  va_start(args, code);
  printf_vsn(ctx, sizeof(ctx), msg.details, args);
  va_end(args);

  if (buffer_active) {
    char tmp[2048];
    printf_sn(tmp, sizeof(tmp),
              "        ${COLOR_YELLOW}${WARN} [X3D-%d] %s: ${COLOR_RESET}%s\n",
              (int)code < 0 ? -(int)code : (int)code, msg.summary, ctx);
    size_t len = strlen(buffer_deferred);
    printf_sn(buffer_deferred + len, sizeof(buffer_deferred) - len, "%s", tmp);
  } else {
    printf_step("2,${COLOR_YELLOW}${WARN} Warning: ${COLOR_RESET}%s. [X3D-%d]",
                msg.summary, (int)code < 0 ? -(int)code : (int)code);
    printf_step("2,${COLOR_YELLOW}Context: ${COLOR_RESET}%s", ctx);
  }

  journal_file("WRN", msg.summary, ctx);
}

void journal_info(error_code code, ...) {
  msg_t msg = journal_get(code);

  char ctx[1024];
  va_list args;
  va_start(args, code);
  printf_vsn(ctx, sizeof(ctx), msg.details, args);
  va_end(args);

  printf_step("2,${COLOR_GREEN}${ALRIGHT} ${COLOR_RESET}%s", ctx);
}

void buffer_set(void) {
  buffer_active = 1;
  memset(buffer_deferred, 0, sizeof(buffer_deferred));
}

void buffer_flush(void) {
  buffer_active = 0;
  if (buffer_deferred[0] != '\0') {
    printf_br();
    printf_divider();
    printf_step("2,${COLOR_YELLOW}Anomaly Journal:${COLOR_RESET}");
    printf_string("%s", buffer_deferred);
    memset(buffer_deferred, 0, sizeof(buffer_deferred));
  }
}

void journal_write(int prio, const char *format, ...) {
  va_list args;
  va_start(args, format);
  char ctx[1024];
  printf_vsn(ctx, sizeof(ctx), format, args);
  va_end(args);

  if (prio <= 4) {
    journal_file((prio <= 3) ? "ERR" : "WRN", "System Event", ctx);
  }
}

void journal_log(error_code code, ...) {
  msg_t msg = journal_get(code);
  char ctx[1024];
  va_list args;
  va_start(args, code);
  printf_vsn(ctx, sizeof(ctx), msg.details, args);
  va_end(args);

  const char *level = ((int)code < 0) ? "ERR" : "INF";
  journal_file(level, msg.summary, ctx);

  if ((int)code == ERR_CONF) {
    runtime_failsafe(-1);
  }
}

void journal_exit(int exit_code, const char *format, ...) {
  va_list args;
  va_start(args, format);

  char ctx[512];
  printf_vsn(ctx, sizeof(ctx), format, args);
  va_end(args);

  const char *no_color = getenv("NO_COLOR");
  const char *term = getenv("TERM");
  int stderr_color = isatty(FILENO_STDERR) && (!no_color || !no_color[0]) &&
                     term && term[0] && strcmp(term, "dumb") != 0;
  const char *ftl_msg =
      stderr_color
          ? "   " COLOR_RED XOUT " FATAL: " COLOR_RESET
            "Runtime service termination forced. [FATAL]\n"
          : "   [ERR] FATAL: Runtime service termination forced. [FATAL]\n";
  write(FILENO_STDERR, ftl_msg, strlen(ftl_msg));

  journal_file("FTL", "Runtime Termination", ctx);
  journal_write(LOG_ERR, "FATAL EXIT: %s", ctx);

  runtime_failsafe(-1);
  _exit(exit_code);
}

void journal_debug(const char *format, ...) {
  va_list args;
  va_start(args, format);
  char ctx[1024];
  printf_vsn(ctx, sizeof(ctx), format, args);
  va_end(args);

  journal_file("DBG", "Debug Event", ctx);
}

void journal_diag(int level, const char *format, ...) {
  (void)level;
  va_list args;
  va_start(args, format);
  char ctx[1024];
  printf_vsn(ctx, sizeof(ctx), format, args);
  va_end(args);

  journal_file("DBG", "Diagnostic Event", ctx);
}

/* end of `ERROR.C` */
