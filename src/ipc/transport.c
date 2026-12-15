/* Policy-aware IPC command table and fallback transport. */

#include "ipc.h"
#include "affinity.h"
#include "cppc.h"
#include "error.h"
#include "modes.h"
#include "sysfs.h"
#include "xui.h"

extern char **environ;

static volatile pid_t ipc_child_pid;
static volatile int ipc_child_group_inherited;
static struct sigaction ipc_previous_int;
static struct sigaction ipc_previous_term;
static struct sigaction ipc_previous_hup;

static void ipc_forward_signal(int signum) {
  pid_t child = ipc_child_pid;
  if (child > 0 && kill(-child, signum) < 0)
    kill(child, signum);
  const struct sigaction *previous =
      signum == SIGINT ? &ipc_previous_int
                       : signum == SIGTERM ? &ipc_previous_term
                                           : &ipc_previous_hup;
  if (previous->sa_handler && previous->sa_handler != SIG_DFL &&
      // cppcheck-suppress intToPointerCast
      previous->sa_handler != SIG_IGN)
    previous->sa_handler(signum);
}

#define IPC_SPEC(_name, _arg, _priv, _action, _mutates, _stream, _direct)        \
  {.name = _name,                                                              \
   .prefix_len = sizeof(_name) - 1,                                            \
   .takes_argument = _arg,                                                     \
   .privilege = _priv,                                                         \
   .polkit_action = _action,                                                   \
   .mutates = _mutates,                                                        \
   .streams = _stream,                                                         \
   .direct_fallback = _direct}

static const IpcCommandSpec ipc_commands[] = {
    IPC_SPEC("PING", 0, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("HELLO", 1, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("MODE", 0, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("STATUS", 0, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("POLICY_STATUS", 0, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("FLOOR_FREQ_STATUS", 0, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("DESKTOP_STATUS", 0, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("SUBSCRIBE", 1, IPC_PRIV_STREAM, NULL, 0, 1, 0),
    IPC_SPEC("RUNTIME_INFO", 0, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("GET_CONFIG", 1, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("GET_TOPOLOGY", 0, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("PREFCORE_RANKS", 0, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("GAMES_LIST", 0, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("ADVANCED_GET", 1, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("IRQ_STATUS", 0, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("AOD_LIVE", 0, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("AOD_INFO", 0, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("LIVE_SNAPSHOT", 0, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("GET_SWITCH_LATENCY", 0, IPC_PRIV_READ, NULL, 0, 0, 0),
    IPC_SPEC("DRY_RUN", 1, IPC_PRIV_READ, NULL, 0, 0, 0),

    IPC_SPEC("SET_CONFIG", 1, IPC_PRIV_SERVICE, NULL, 1, 0, 0),
    IPC_SPEC("CONFIG_SYNC", 0, IPC_PRIV_HARDWARE,
             IPC_POLKIT_HARDWARE, 1, 0, 0),
    IPC_SPEC("GAME_ADD", 1, IPC_PRIV_SERVICE, NULL, 1, 0, 0),
    IPC_SPEC("GAME_REMOVE", 1, IPC_PRIV_SERVICE, NULL, 1, 0, 0),
    IPC_SPEC("SERVICE_DISABLE", 0, IPC_PRIV_SERVICE, NULL, 1, 0, 0),
    IPC_SPEC("SERVICE_WAKE", 0, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 0),
    IPC_SPEC("PROFILE", 1, IPC_PRIV_SERVICE, NULL, 1, 0, 0),
    IPC_SPEC("PROC_RULE", 1, IPC_PRIV_SERVICE, NULL, 1, 0, 0),
    IPC_SPEC("EMERGENCY", 1, IPC_PRIV_HARDWARE,
             IPC_POLKIT_HARDWARE, 1, 0, 0),
    IPC_SPEC("SET_LATENCY_TIMER", 1, IPC_PRIV_SERVICE, NULL, 1, 0, 0),
    IPC_SPEC("DESKTOP_SET", 1, IPC_PRIV_SERVICE, NULL, 1, 0, 0),

    IPC_SPEC("TOGGLE", 0, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 0),
    IPC_SPEC("SET_MODE", 1, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 1),
    IPC_SPEC("SET_AFFINITY_CONFIG", 1, IPC_PRIV_HARDWARE,
             IPC_POLKIT_HARDWARE, 1, 0, 1),
    IPC_SPEC("SET_CPPC", 1, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 1),
    IPC_SPEC("SET_BOOST", 1, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 1),
    IPC_SPEC("SET_PARK", 1, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 1),
    IPC_SPEC("SET_UNPARK", 1, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 1),
    IPC_SPEC("SET_TDP", 1, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 1),
    IPC_SPEC("SET_EPP_CCD", 1, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 1),
    IPC_SPEC("SET_EPP", 1, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 1),
    IPC_SPEC("SET_PSTATE", 1, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 1),
    IPC_SPEC("SET_GOVERNOR", 1, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 1),
    IPC_SPEC("SET_PREFCORE", 1, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 1),
    IPC_SPEC("SET_DYNAMIC_EPP", 1, IPC_PRIV_HARDWARE,
             IPC_POLKIT_HARDWARE, 1, 0, 0),
    IPC_SPEC("SET_FLOOR_FREQ", 1, IPC_PRIV_HARDWARE,
             IPC_POLKIT_HARDWARE, 1, 0, 0),
    IPC_SPEC("SET_WRAPPER", 1, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 1),
    IPC_SPEC("SET_RUNTIME", 1, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 0),
    IPC_SPEC("DETECTION_SET", 1, IPC_PRIV_HARDWARE, IPC_POLKIT_HARDWARE, 1, 0, 0),
    IPC_SPEC("RESTORE_DEFAULTS", 0, IPC_PRIV_HARDWARE,
             IPC_POLKIT_HARDWARE, 1, 0, 0),

    IPC_SPEC("ADVANCED_SET", 1, IPC_PRIV_KERNEL, IPC_POLKIT_KERNEL, 1, 0, 1),
    IPC_SPEC("SCHEDULER", 1, IPC_PRIV_KERNEL, IPC_POLKIT_KERNEL, 1, 0, 0),
    IPC_SPEC("IRQ_BIND", 0, IPC_PRIV_IRQ, IPC_POLKIT_IRQ, 1, 0, 0),
    IPC_SPEC("IRQ_RESET", 0, IPC_PRIV_IRQ, IPC_POLKIT_IRQ, 1, 0, 0),
    IPC_SPEC("IRQ_UDEV", 0, IPC_PRIV_IRQ, IPC_POLKIT_IRQ, 1, 0, 0),
    IPC_SPEC("NETWORKING_APPLY", 0, IPC_PRIV_KERNEL, IPC_POLKIT_KERNEL, 1, 0, 0),
    IPC_SPEC("NET_APPLY_PRESET", 1, IPC_PRIV_KERNEL,
             IPC_POLKIT_KERNEL, 1, 0, 0),
    IPC_SPEC("NET_KEEPALIVE", 1, IPC_PRIV_KERNEL,
             IPC_POLKIT_KERNEL, 1, 0, 0),
    IPC_SPEC("SET_ASPM", 1, IPC_PRIV_KERNEL, IPC_POLKIT_KERNEL, 1, 0, 0),
    IPC_SPEC("SET_DMA_LATENCY", 1, IPC_PRIV_KERNEL,
             IPC_POLKIT_KERNEL, 1, 0, 0),
    IPC_SPEC("UNIT_BOOT_ENABLE", 1, IPC_PRIV_SERVICE,
             IPC_POLKIT_SERVICE, 1, 0, 0),
    IPC_SPEC("ELEVATE_SELF", 0, IPC_PRIV_SERVICE, IPC_POLKIT_SERVICE, 1, 0, 0),
    IPC_SPEC("AOD_APPLY", 1, IPC_PRIV_AOD, IPC_POLKIT_AOD, 1, 0, 1),
    IPC_SPEC("AOD_SET_SMT", 1, IPC_PRIV_AOD, IPC_POLKIT_AOD, 1, 0, 1),
};

static int monotonic_ms(long long *out) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
    return -1;
  *out = (long long)ts.tv_sec * 1000LL + (long long)ts.tv_nsec / 1000000LL;
  return 0;
}

static void sleep_poll_interval(void) {
  struct timespec ts = {.tv_sec = 0, .tv_nsec = IPC_CHILD_POLL_MS * 1000000L};
  nanosleep(&ts, NULL);
}

static int fixed_action_id(const char *action_id) {
  return action_id &&
         (strcmp(action_id, IPC_POLKIT_HARDWARE) == 0 ||
          strcmp(action_id, IPC_POLKIT_KERNEL) == 0 ||
          strcmp(action_id, IPC_POLKIT_IRQ) == 0 ||
          strcmp(action_id, IPC_POLKIT_AOD) == 0 ||
          strcmp(action_id, IPC_POLKIT_SERVICE) == 0);
}

static int list_contains(const char *const *items, size_t count,
                         const char *value) {
  for (size_t i = 0; i < count; i++) {
    if (strcmp(items[i], value) == 0)
      return 1;
  }
  return 0;
}

static int parse_long_exact(const char *value, long min, long max, long *out) {
  if (!value || !value[0])
    return 0;
  char *end = NULL;
  errno = 0;
  long parsed = strtol(value, &end, 10);
  if (end == value || *end != '\0' || errno == ERANGE || parsed < min ||
      parsed > max)
    return 0;
  if (out)
    *out = parsed;
  return 1;
}

static int valid_bool(const char *value) {
  int ignored = 0;
  return ipc_decode_bool(value, &ignored);
}

int ipc_decode_bool(const char *value, int *out) {
  if (!value || !out)
    return 0;
  if (strcmp(value, "1") == 0 || strcmp(value, "on") == 0 ||
      strcmp(value, "enabled") == 0) {
    *out = 1;
    return 1;
  }
  if (strcmp(value, "0") == 0 || strcmp(value, "off") == 0 ||
      strcmp(value, "disabled") == 0) {
    *out = 0;
    return 1;
  }
  return 0;
}

static int valid_decimal(const char *value, double min, double max) {
  int digits = 0;
  int dots = 0;
  const char *p = value;
  if (*p == '-' || *p == '+')
    p++;
  for (; *p; p++) {
    if (*p == '.') {
      dots++;
      if (dots > 1)
        return 0;
    } else if (*p >= '0' && *p <= '9') {
      digits++;
    } else {
      return 0;
    }
  }
  if (digits == 0)
    return 0;
  double parsed = atof(value);
  return parsed >= min && parsed <= max;
}

static int valid_config_key(const char *key) {
  static const char *const keys[] = {
      "POLLING_INTERVAL",       "LOAD_THRESHOLD",
      "HYST_START_STOP",        "HYST_BEARING",
      "HYST_UP_THRESH",         "HYST_DOWN_THRESH",
      "HYST_COOLDOWN_S",        "HYST_SAMPLE_MS",
      "DETECTION_LEVEL",        "EBPF_ENABLE",
      "DEBUG_ENABLE",           "DEV_ENABLE",
      "RUNTIME_STATE",          "FALLBACK_PROFILE",
      "PROCESS_DEFAULT_POLICY", "PROCESS_GLOBAL_MODE",
      "PROCESS_NO_IRQ",
      "SERVER_ENABLED",         "SERVER_ADDRESS",
      "SERVER_PORT",            "SERVER_SSH",
      "AFFINITY_MASK",          "AFFINITY_FREQ_MASK",
      "AFFINITY_LEVEL",         "SCHED_BORE",
      "SCHED_BIT_SHIFT",        "SCHED_BURST_FORK",
      "SCHED_SLICE_US",         "VM_MAX_MAP",
      "SPLIT_LOCK_DETECT",      "NMI_WATCHDOG",
      "THP_MODE",               "NET_QDISC",
      "NET_FASTOPEN",           "NET_RP_FILTER",
      "NET_SOURCE_ROUTE",       "IRQ_ENABLE",
      "NET_TCP_CONGESTION",     "NET_SLOW_START_IDLE",
      "NET_TCP_ECN",            "NET_KEEPALIVE_ENABLED",
      "NET_PRESET",             "DYNAMIC_EPP",
      "PCIE_ASPM",              "DMA_LATENCY_GUARD",
      "IRQ_GPU",                "IRQ_NVME",
      "IRQ_USB",                "IRQ_NIC",
      "IRQ_AUDIO",              "IRQ_COALESCE",
      "IRQ_WATCH",              "ADVANCED_CONFIG_ENABLE",
      "FORCE_UNSUPPORTED_DISPLAY",
      "AOD_PPT_W",              "AOD_TDC_A",
      "AOD_EDC_A",              "AOD_MEM_MHZ",
      "AOD_SMT_ENABLE",         "LINT_CLANG_DIAGNOSTIC",
      "LINT_CLANG_BUGPRONE",    "LINT_CLANG_MODERNIZE",
      "LINT_CLANG_READABILITY", "LINT_CLANG_PERFORMANCE",
      "LINT_CLANG_PORTABILITY", "LINT_CLANG_ANALYZER",
      "LINT_CPPCHECK_ALL",      "LINT_CPPCHECK_WARNING",
      "LINT_CPPCHECK_STYLE",    "LINT_CPPCHECK_PERFORMANCE",
      "LINT_CPPCHECK_PORTABILITY",
      "LINT_CPPCHECK_INFORMATION",
      "LINT_CPPCHECK_UNUSED",   "LINT_VALGRIND_MODE",
      "LINT_VALGRIND_KINDS",    "LINT_VALGRIND_ORIGINS",
      "JOURNAL_KEEP",           "JOURNAL_MAX_MB",
      "REFRESH_INTERVAL",       "DEFAULT_LAUNCH",
      "DEFAULT_UX",             "DEFAULT_GUI"};
  return list_contains(keys, sizeof(keys) / sizeof(keys[0]), key);
}

static int valid_advanced_key(const char *key) {
  static const char *const keys[] = {
      "kernel.sched_bore",
      "kernel.sched_burst_penalty_offset",
      "kernel.sched_bit_shift",
      "kernel.sched_burst_inherit_type",
      "kernel.sched_burst_fork_at_init",
      "kernel.sched_cfs_bandwidth_slice_us",
      "vm.max_map_count",
      "kernel.split_lock_mitigate",
      "kernel.nmi_watchdog",
      "net.core.default_qdisc",
      "net.ipv4.tcp_fastopen",
      "net.ipv4.conf.all.rp_filter",
      "net.ipv4.conf.all.accept_source_route",
      "target_thp_mode",
      "net.ipv4.tcp_congestion_control",
      "net.ipv4.tcp_available_congestion_control",
      "net.ipv4.tcp_slow_start_after_idle",
      "net.ipv4.tcp_ecn",
      "pcie.aspm_policy"};
  return list_contains(keys, sizeof(keys) / sizeof(keys[0]), key);
}

static int valid_cpu_mask(const char *value) {
  if (strcmp(value, "none") == 0)
    return 1;
  if (!value[0])
    return 0;
  for (const char *p = value; *p; p++) {
    if ((*p < '0' || *p > '9') && *p != ',' && *p != '-')
      return 0;
  }
  return 1;
}

static int valid_safe_value(const char *value, size_t max_len) {
  size_t len = strlen(value);
  if (len == 0 || len > max_len)
    return 0;
  for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
    if (*p < 0x20 || *p == 0x7f || *p == '|')
      return 0;
  }
  return 1;
}

static int valid_config_request(const char *request) {
  char args[256];
  printf_sn(args, sizeof(args), "%s", request + 11);
  char *value = strchr(args, ' ');
  if (!value)
    return 0;
  *value++ = '\0';
  if (!valid_config_key(args) || !valid_safe_value(value, 128))
    return 0;

  if (strcmp(args, "POLLING_INTERVAL") == 0)
    return parse_long_exact(value, 1, 3600, NULL);
  if (strcmp(args, "LOAD_THRESHOLD") == 0) {
    return valid_decimal(value, 0.0, 100.0);
  }
  if (strcmp(args, "HYST_START_STOP") == 0)
    return parse_long_exact(value, 1, 30, NULL);
  if (strcmp(args, "HYST_BEARING") == 0)
    return valid_decimal(value, 0.0, 100.0);
  if (strcmp(args, "HYST_UP_THRESH") == 0 ||
      strcmp(args, "HYST_DOWN_THRESH") == 0)
    return parse_long_exact(value, 0, 100, NULL);
  if (strcmp(args, "HYST_COOLDOWN_S") == 0)
    return parse_long_exact(value, 0, 300, NULL);
  if (strcmp(args, "HYST_SAMPLE_MS") == 0)
    return parse_long_exact(value, 50, 5000, NULL);
  if (strcmp(args, "REFRESH_INTERVAL") == 0)
    return valid_decimal(value, 0.1, 60.0);
  if (strcmp(args, "DETECTION_LEVEL") == 0)
    return parse_long_exact(value, 0, 2, NULL);
  if (strcmp(args, "SERVER_PORT") == 0)
    return parse_long_exact(value, 1, 65535, NULL);
  if (strcmp(args, "AFFINITY_MASK") == 0 ||
      strcmp(args, "AFFINITY_FREQ_MASK") == 0)
    return valid_cpu_mask(value);
  if (strcmp(args, "EBPF_ENABLE") == 0 ||
      strcmp(args, "DEBUG_ENABLE") == 0 || strcmp(args, "DEV_ENABLE") == 0 ||
      strcmp(args, "SERVER_ENABLED") == 0 ||
      strcmp(args, "IRQ_ENABLE") == 0 || strcmp(args, "IRQ_GPU") == 0 ||
      strcmp(args, "IRQ_NVME") == 0 || strcmp(args, "IRQ_USB") == 0 ||
      strcmp(args, "IRQ_NIC") == 0 || strcmp(args, "IRQ_AUDIO") == 0 ||
      strcmp(args, "IRQ_COALESCE") == 0 || strcmp(args, "IRQ_WATCH") == 0 ||
      strcmp(args, "ADVANCED_CONFIG_ENABLE") == 0 ||
      strcmp(args, "FORCE_UNSUPPORTED_DISPLAY") == 0 ||
      strcmp(args, "AOD_SMT_ENABLE") == 0 ||
      strcmp(args, "DYNAMIC_EPP") == 0 ||
      strcmp(args, "DMA_LATENCY_GUARD") == 0 ||
      strcmp(args, "PROCESS_GLOBAL_MODE") == 0 ||
      strcmp(args, "PROCESS_NO_IRQ") == 0)
    return strcmp(value, "0") == 0 || strcmp(value, "1") == 0;
  if (strcmp(args, "JOURNAL_KEEP") == 0)
    return parse_long_exact(value, 1, 365, NULL);
  if (strcmp(args, "JOURNAL_MAX_MB") == 0)
    return parse_long_exact(value, 1, 4096, NULL);
  if (strcmp(args, "AFFINITY_LEVEL") == 0)
    return parse_long_exact(value, 0, 3, NULL);
  if (strcmp(args, "SCHED_BORE") == 0 ||
      strcmp(args, "SPLIT_LOCK_DETECT") == 0 ||
      strcmp(args, "NMI_WATCHDOG") == 0)
    return parse_long_exact(value, 0, 1, NULL);
  if (strcmp(args, "SCHED_BIT_SHIFT") == 0 ||
      strcmp(args, "SCHED_BURST_FORK") == 0)
    return parse_long_exact(value, 0, 64, NULL);
  if (strcmp(args, "SCHED_SLICE_US") == 0)
    return parse_long_exact(value, 100, 1000000, NULL);
  if (strcmp(args, "VM_MAX_MAP") == 0)
    return parse_long_exact(value, 1024, 2147483647L, NULL);
  if (strcmp(args, "NET_FASTOPEN") == 0)
    return parse_long_exact(value, 0, 3, NULL);
  if (strcmp(args, "NET_SLOW_START_IDLE") == 0)
    return strcmp(value, "0") == 0 || strcmp(value, "1") == 0;
  if (strcmp(args, "NET_TCP_ECN") == 0)
    return parse_long_exact(value, 0, 2, NULL);
  if (strcmp(args, "NET_KEEPALIVE_ENABLED") == 0)
    return strcmp(value, "0") == 0 || strcmp(value, "1") == 0;
  if (strcmp(args, "NET_TCP_CONGESTION") == 0) {
    if (strlen(value) == 0 || strlen(value) >= 32)
      return 0;
    for (const unsigned char *cursor = (const unsigned char *)value;
         *cursor; cursor++)
      if (!((*cursor >= 'a' && *cursor <= 'z') ||
            (*cursor >= '0' && *cursor <= '9') || *cursor == '_' ||
            *cursor == '-'))
        return 0;
    return 1;
  }
  if (strcmp(args, "NET_RP_FILTER") == 0)
    return parse_long_exact(value, 0, 2, NULL);
  if (strcmp(args, "NET_SOURCE_ROUTE") == 0)
    return parse_long_exact(value, 0, 1, NULL);
  if (strncmp(args, "AOD_", 4) == 0)
    return strcmp(args, "AOD_SMT_ENABLE") == 0
               ? (strcmp(value, "0") == 0 || strcmp(value, "1") == 0)
               : parse_long_exact(value, 0, 200000, NULL);
  if (strcmp(args, "RUNTIME_STATE") == 0)
    return strcmp(value, "manual") == 0 || strcmp(value, "auto") == 0 ||
           strcmp(value, "default") == 0;
  if (strcmp(args, "FALLBACK_PROFILE") == 0)
    return strcmp(value, "cache") == 0 || strcmp(value, "frequency") == 0 ||
           strcmp(value, "dual") == 0 || strcmp(value, "default") == 0;
  if (strcmp(args, "PROCESS_DEFAULT_POLICY") == 0)
    return strcmp(value, "gaming") == 0 ||
           strcmp(value, "unrestricted") == 0 ||
           strcmp(value, "frequency") == 0 ||
           strcmp(value, "workstation") == 0;
  if (strcmp(args, "THP_MODE") == 0)
    return strcmp(value, "always") == 0 || strcmp(value, "madvise") == 0 ||
           strcmp(value, "never") == 0;
  if (strcmp(args, "NET_QDISC") == 0)
    return strcmp(value, "fq_codel") == 0 || strcmp(value, "cake") == 0 ||
           strcmp(value, "fq") == 0 || strcmp(value, "pfifo_fast") == 0;
  if (strcmp(args, "NET_PRESET") == 0)
    return strcmp(value, "stock") == 0 ||
           strcmp(value, "balanced") == 0 ||
           strcmp(value, "throughput") == 0;
  if (strcmp(args, "PCIE_ASPM") == 0)
    return strcmp(value, "default") == 0 ||
           strcmp(value, "performance") == 0 ||
           strcmp(value, "powersave") == 0 ||
           strcmp(value, "powersupersave") == 0;
  if (strcmp(args, "DEFAULT_LAUNCH") == 0)
    return strcmp(value, "ux") == 0 || strcmp(value, "gui") == 0;
  if (strcmp(args, "DEFAULT_UX") == 0)
    return strcmp(value, "gtk4") == 0 || strcmp(value, "qt6") == 0;
  if (strcmp(args, "DEFAULT_GUI") == 0)
    return strcmp(value, "kdialog") == 0 || strcmp(value, "zenity") == 0;
  if (strncmp(args, "LINT_CLANG_", 11) == 0 ||
      strncmp(args, "LINT_CPPCHECK_", 14) == 0)
    return strcmp(value, "enabled") == 0 || strcmp(value, "disabled") == 0;
  if (strcmp(args, "LINT_VALGRIND_MODE") == 0)
    return strcmp(value, "disabled") == 0 || strcmp(value, "full") == 0 ||
           strcmp(value, "summary") == 0;
  if (strcmp(args, "LINT_VALGRIND_KINDS") == 0)
    return strcmp(value, "all") == 0 || strcmp(value, "definite") == 0 ||
           strcmp(value, "indirect") == 0 ||
           strcmp(value, "possible") == 0 ||
           strcmp(value, "reachable") == 0;
  if (strcmp(args, "LINT_VALGRIND_ORIGINS") == 0)
    return strcmp(value, "enabled") == 0 || strcmp(value, "disabled") == 0;
  return 1;
}

static int command_arguments_valid(const char *request,
                                   const IpcCommandSpec *spec) {
  const char *arg = spec->takes_argument ? request + spec->prefix_len + 1
                                         : NULL;
  if (spec->takes_argument && (!arg || !valid_safe_value(arg, 256)))
    return 0;

  if (strcmp(spec->name, "HELLO") == 0)
    return strcmp(arg, "2") == 0;
  if (strcmp(spec->name, "SUBSCRIBE") == 0)
    return strcmp(arg, "STATUS") == 0;
  if (strcmp(spec->name, "GET_CONFIG") == 0)
    return valid_config_key(arg);
  if (strcmp(spec->name, "PROFILE") == 0) {
    static const char *const no_name[] = {
        "list", "purge"};
    if (list_contains(no_name, sizeof(no_name) / sizeof(no_name[0]), arg))
      return 1;
    static const char *const named[] = {
        "save", "load", "delete", "overwrite", "backup"};
    char tokens[256];
    printf_sn(tokens, sizeof(tokens), "%s", arg);
    char *name = strchr(tokens, ' ');
    if (!name)
      return 0;
    *name++ = '\0';
    if (!list_contains(named, sizeof(named) / sizeof(named[0]), tokens) ||
        !name[0] || strlen(name) >= 64)
      return 0;
    if (!((name[0] >= 'a' && name[0] <= 'z') ||
          (name[0] >= 'A' && name[0] <= 'Z') ||
          (name[0] >= '0' && name[0] <= '9')))
      return 0;
    for (const unsigned char *cursor = (const unsigned char *)name; *cursor;
         cursor++)
      if (!((*cursor >= 'a' && *cursor <= 'z') ||
            (*cursor >= 'A' && *cursor <= 'Z') ||
            (*cursor >= '0' && *cursor <= '9') ||
            *cursor == '.' || *cursor == '_' || *cursor == '-'))
        return 0;
    return strcmp(name, ".") != 0 && strcmp(name, "..") != 0;
  }
  if (strcmp(spec->name, "PROC_RULE") == 0) {
    if (strcmp(arg, "list") == 0)
      return 1;
    char tokens[256];
    printf_sn(tokens, sizeof(tokens), "%s", arg);
    char *first = strchr(tokens, ' ');
    if (!first)
      return 0;
    *first++ = '\0';
    if (strcmp(tokens, "remove") == 0) {
      if (!first[0] || strlen(first) >= 96 || strchr(first, ' '))
        return 0;
      for (const unsigned char *cursor = (const unsigned char *)first; *cursor;
           cursor++)
        if (!((*cursor >= 'a' && *cursor <= 'z') ||
              (*cursor >= 'A' && *cursor <= 'Z') ||
              (*cursor >= '0' && *cursor <= '9') ||
              *cursor == '_' || *cursor == '-' || *cursor == '.'))
          return 0;
      return 1;
    }
    if (strcmp(tokens, "add") != 0)
      return 0;
    char *route = strchr(first, ' ');
    if (!route || !route[1])
      return 0;
    *route++ = '\0';
    if (!first[0] || strlen(first) >= 96 || strchr(route, ' ') ||
        (strcmp(route, "cache") != 0 && strcmp(route, "frequency") != 0))
      return 0;
    for (const unsigned char *cursor = (const unsigned char *)first; *cursor;
         cursor++)
      if (!((*cursor >= 'a' && *cursor <= 'z') ||
            (*cursor >= 'A' && *cursor <= 'Z') ||
            (*cursor >= '0' && *cursor <= '9') ||
            *cursor == '_' || *cursor == '-' || *cursor == '.'))
        return 0;
    return 1;
  }
  if (strcmp(spec->name, "EMERGENCY") == 0)
    return strcmp(arg, "OVERRIDE") == 0;
  if (strcmp(spec->name, "NET_APPLY_PRESET") == 0)
    return strcmp(arg, "stock") == 0 || strcmp(arg, "balanced") == 0 ||
           strcmp(arg, "throughput") == 0 || strcmp(arg, "1g") == 0 ||
           strcmp(arg, "2.5g") == 0;
  if (strcmp(spec->name, "DESKTOP_SET") == 0) {
    char args[96];
    printf_sn(args, sizeof(args), "%s", arg);
    char *value = strchr(args, ' ');
    if (!value || !value[1] || strchr(value + 1, ' '))
      return 0;
    *value++ = '\0';
    int allowed_key =
        strcmp(args, "PINNED") == 0 ||
        strcmp(args, "PLASMOID") == 0 ||
        strcmp(args, "SNI") == 0 ||
        strcmp(args, "SNI_STYLE") == 0 ||
        strcmp(args, "SNI_THEME_MODE") == 0 ||
        strcmp(args, "SNI_BADGE") == 0 ||
        strcmp(args, "SNI_TOOLTIP") == 0;
    if (!allowed_key)
      return 0;
    if (strcmp(args, "SNI_STYLE") == 0)
      return strcmp(value, "0") == 0 || strcmp(value, "1") == 0 ||
             strcmp(value, "2") == 0;
    if (strcmp(args, "SNI_THEME_MODE") == 0)
      return strcmp(value, "0") == 0 || strcmp(value, "1") == 0 ||
             strcmp(value, "system") == 0 || strcmp(value, "user") == 0;
    return strcmp(value, "0") == 0 || strcmp(value, "1") == 0;
  }
  if (strcmp(spec->name, "NET_KEEPALIVE") == 0)
    return strcmp(arg, "0") == 0 || strcmp(arg, "1") == 0;
  if (strcmp(spec->name, "SET_ASPM") == 0)
    return strcmp(arg, "default") == 0 ||
           strcmp(arg, "performance") == 0 ||
           strcmp(arg, "powersave") == 0 ||
           strcmp(arg, "powersupersave") == 0;
  if (strcmp(spec->name, "SET_DYNAMIC_EPP") == 0 ||
      strcmp(spec->name, "SET_DMA_LATENCY") == 0 ||
      strcmp(spec->name, "SET_LATENCY_TIMER") == 0 ||
      strcmp(spec->name, "UNIT_BOOT_ENABLE") == 0)
    return strcmp(arg, "0") == 0 || strcmp(arg, "1") == 0;
  if (strcmp(spec->name, "SET_FLOOR_FREQ") == 0) {
    char tokens[128];
    printf_sn(tokens, sizeof(tokens), "%s", arg);
    char *khz = strchr(tokens, ' ');
    if (!khz || !khz[1] || strchr(khz + 1, ' '))
      return 0;
    *khz++ = '\0';
    return (strcmp(tokens, "all") == 0 ||
            parse_long_exact(tokens, 0, 2047, NULL)) &&
           parse_long_exact(khz, 1, 10000000L, NULL);
  }
  if (strcmp(spec->name, "DRY_RUN") == 0) {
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
    return list_contains(targets, sizeof(targets) / sizeof(targets[0]), arg);
  }
  if (strcmp(spec->name, "SET_CONFIG") == 0)
    return valid_config_request(request);
  if (strcmp(spec->name, "SET_MODE") == 0) {
    static const char *const values[] = {
        "cache", "frequency", "dual", "swap", "reset", "auto", "default"};
    char mode_tok[32];
    const char *space = strchr(arg, ' ');
    if (space) {
      size_t mlen = (size_t)(space - arg);
      if (mlen == 0 || mlen >= sizeof(mode_tok) ||
          strcmp(space + 1, "--no-irq") != 0)
        return 0;
      memcpy(mode_tok, arg, mlen);
      mode_tok[mlen] = '\0';
      return list_contains(values, sizeof(values) / sizeof(values[0]),
                           mode_tok);
    }
    return list_contains(values, sizeof(values) / sizeof(values[0]), arg);
  }
  if (strcmp(spec->name, "SET_RUNTIME") == 0)
    return strcmp(arg, "manual") == 0 || strcmp(arg, "auto") == 0 ||
           strcmp(arg, "default") == 0;
  if (strcmp(spec->name, "DETECTION_SET") == 0)
    return strcmp(arg, "0") == 0 || strcmp(arg, "1") == 0;
  if (strcmp(spec->name, "SET_BOOST") == 0 ||
      strcmp(spec->name, "SET_PREFCORE") == 0)
    return valid_bool(arg);
  if (strcmp(spec->name, "SET_WRAPPER") == 0 ||
      strcmp(spec->name, "AOD_SET_SMT") == 0)
    return strcmp(arg, "0") == 0 || strcmp(arg, "1") == 0;
  if (strcmp(spec->name, "SET_CPPC") == 0)
    return parse_long_exact(arg, 0, 65535, NULL);
  if (strcmp(spec->name, "SET_TDP") == 0)
    return parse_long_exact(arg, 0, 1000, NULL);
  if (strcmp(spec->name, "SET_PARK") == 0 ||
      strcmp(spec->name, "SET_UNPARK") == 0) {
    if (strcmp(arg, "all") == 0 || strcmp(arg, "ccd1") == 0)
      return 1;
    return parse_long_exact(arg, 0, 2047, NULL);
  }
  if (strcmp(spec->name, "SET_EPP") == 0) {
    static const char *const values[] = {
        "performance", "balance_performance", "balance_power", "power"};
    return list_contains(values, sizeof(values) / sizeof(values[0]), arg) ||
           parse_long_exact(arg, 0, 255, NULL);
  }
  if (strcmp(spec->name, "SET_EPP_CCD") == 0) {
    char args[128];
    printf_sn(args, sizeof(args), "%s", arg);
    char *value = strchr(args, ' ');
    if (!value)
      return 0;
    *value++ = '\0';
    long ccd;
    return parse_long_exact(args, 0, 1, &ccd) &&
           (strcmp(value, "performance") == 0 ||
            strcmp(value, "balance_performance") == 0 ||
            strcmp(value, "balance_power") == 0 ||
            strcmp(value, "power") == 0 ||
            parse_long_exact(value, 0, 255, NULL));
  }
  if (strcmp(spec->name, "SET_PSTATE") == 0)
    return strcmp(arg, "active") == 0 || strcmp(arg, "passive") == 0 ||
           strcmp(arg, "guided") == 0 || parse_long_exact(arg, 0, 3, NULL);
  if (strcmp(spec->name, "SET_GOVERNOR") == 0)
  {
    static const char *const values[] = {
        "performance", "powersave", "schedutil", "ondemand", "conservative",
        "userspace"};
    return list_contains(values, sizeof(values) / sizeof(values[0]), arg);
  }
  if (strcmp(spec->name, "SCHEDULER") == 0)
    return strcmp(arg, "gaming") == 0 || strcmp(arg, "balanced") == 0;
  if (strcmp(spec->name, "SET_AFFINITY_CONFIG") == 0) {
    char args[256];
    printf_sn(args, sizeof(args), "%s", arg);
    char *freq = strchr(args, ' ');
    if (!freq)
      return 0;
    *freq++ = '\0';
    return valid_cpu_mask(args) && valid_cpu_mask(freq);
  }
  if (strcmp(spec->name, "ADVANCED_GET") == 0 ||
      strcmp(spec->name, "ADVANCED_SET") == 0) {
    if (strcmp(spec->name, "ADVANCED_GET") == 0)
      return valid_advanced_key(arg);
    char args[256];
    printf_sn(args, sizeof(args), "%s", arg);
    char *value = strchr(args, ' ');
    if (!value)
      return 0;
    *value++ = '\0';
    if (strcmp(args, "net.ipv4.tcp_available_congestion_control") == 0 ||
        strcmp(args, "pcie.aspm_policy") == 0)
      return 0;
    return valid_advanced_key(args) && valid_safe_value(value, 128);
  }
  if (strcmp(spec->name, "AOD_APPLY") == 0) {
    char args[256];
    printf_sn(args, sizeof(args), "%s", arg);
    char *cursor = args;
    for (int i = 0; i < 4; i++) {
      char *space = strchr(cursor, ' ');
      if (i < 3 && !space)
        return 0;
      if (space)
        *space = '\0';
      if (!parse_long_exact(cursor, 0, 200000, NULL))
        return 0;
      cursor = space ? space + 1 : cursor + strlen(cursor);
    }
    return *cursor == '\0';
  }
  if (strcmp(spec->name, "GAME_ADD") == 0 ||
      strcmp(spec->name, "GAME_REMOVE") == 0) {
    if (strchr(arg, '|') || strchr(arg, '/'))
      return 0;
    return valid_safe_value(arg, 128);
  }
  return 1;
}

const IpcCommandSpec *ipc_command_spec(const char *request) {
  if (!request || !request[0])
    return NULL;

  for (size_t i = 0; i < sizeof(ipc_commands) / sizeof(ipc_commands[0]); i++) {
    const IpcCommandSpec *spec = &ipc_commands[i];
    if (strncmp(request, spec->name, spec->prefix_len) != 0)
      continue;
    const char boundary = request[spec->prefix_len];
    if (spec->takes_argument) {
      if (boundary == ' ' && request[spec->prefix_len + 1] != '\0')
        return spec;
    } else if (boundary == '\0') {
      return spec;
    }
  }
  return NULL;
}

int ipc_command_validate(const char *request, const IpcCommandSpec *spec) {
  if (!request || !spec || ipc_command_spec(request) != spec)
    return -1;
  size_t len = strlen(request);
  if (len == 0 || len >= IPC_FRAME_MAX)
    return -1;
  for (size_t i = 0; i < len; i++) {
    unsigned char c = (unsigned char)request[i];
    if (c == '\r' || c == '\n' || c == 0)
      return -1;
  }
  if (spec->polkit_action && !fixed_action_id(spec->polkit_action))
    return -1;
  return command_arguments_valid(request, spec) ? 0 : -1;
}

const char *ipc_command_polkit_action(const char *request,
                                      const IpcCommandSpec *spec) {
  if (!request || !spec)
    return NULL;
  if (strcmp(spec->name, "PROFILE") == 0) {
    if (strncmp(request + spec->prefix_len + 1, "load ", 5) == 0)
      return IPC_POLKIT_HARDWARE;
    return NULL;
  }
  if (strcmp(spec->name, "PROC_RULE") == 0) {
    const char *argument = request + spec->prefix_len + 1;
    return strcmp(argument, "list") == 0 ? NULL : IPC_POLKIT_HARDWARE;
  }
  if (strcmp(spec->name, "SET_CONFIG") != 0)
    return spec->polkit_action;

  char args[128];
  printf_sn(args, sizeof(args), "%s", request + 11);
  char *value = strchr(args, ' ');
  if (value)
    *value = '\0';

  static const char *const hardware_keys[] = {
      "RUNTIME_STATE", "FALLBACK_PROFILE", "AFFINITY_MASK",
      "AFFINITY_FREQ_MASK", "AFFINITY_LEVEL", "EBPF_ENABLE"};
  if (list_contains(hardware_keys,
                    sizeof(hardware_keys) / sizeof(hardware_keys[0]), args))
    return IPC_POLKIT_HARDWARE;

  static const char *const kernel_keys[] = {
      "SCHED_BORE",       "SCHED_BIT_SHIFT", "SCHED_BURST_FORK",
      "SCHED_SLICE_US",   "VM_MAX_MAP",      "SPLIT_LOCK_DETECT",
      "NMI_WATCHDOG",     "THP_MODE",         "NET_QDISC",
      "NET_FASTOPEN",     "NET_RP_FILTER",    "NET_SOURCE_ROUTE",
      "NET_TCP_CONGESTION", "NET_SLOW_START_IDLE",
      "NET_TCP_ECN",      "NET_KEEPALIVE_ENABLED",
      "NET_PRESET",       "PCIE_ASPM",        "DMA_LATENCY_GUARD"};
  if (list_contains(kernel_keys,
                    sizeof(kernel_keys) / sizeof(kernel_keys[0]), args))
    return IPC_POLKIT_KERNEL;

  static const char *const irq_keys[] = {
      "IRQ_ENABLE", "IRQ_GPU",  "IRQ_NVME", "IRQ_USB",
      "IRQ_NIC",    "IRQ_AUDIO", "IRQ_COALESCE", "IRQ_WATCH"};
  if (list_contains(irq_keys, sizeof(irq_keys) / sizeof(irq_keys[0]), args))
    return IPC_POLKIT_IRQ;

  static const char *const aod_keys[] = {
      "AOD_PPT_W", "AOD_TDC_A", "AOD_EDC_A", "AOD_MEM_MHZ",
      "AOD_SMT_ENABLE"};
  if (list_contains(aod_keys, sizeof(aod_keys) / sizeof(aod_keys[0]), args))
    return IPC_POLKIT_AOD;
  if (strcmp(args, "DYNAMIC_EPP") == 0)
    return IPC_POLKIT_HARDWARE;
  return NULL;
}

int ipc_wait_process(pid_t pid, int timeout_ms) {
  if (pid <= 0 || timeout_ms <= 0)
    return ERR_INVALID_ARGS;
  long long start = 0;
  if (monotonic_ms(&start) != 0) {
    if (kill(-pid, SIGKILL) < 0)
      kill(pid, SIGKILL);
    return ERR_IO;
  }

  for (;;) {
    int status = 0;
    pid_t done = waitpid(pid, &status, WNOHANG);
    if (done == pid)
      return (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? ERR_SUCCESS
                                                              : ERR_IO;

    long long now = 0;
    if (done < 0 || monotonic_ms(&now) != 0 ||
        now - start >= timeout_ms)
      break;
    sleep_poll_interval();
  }

  if (kill(-pid, SIGTERM) < 0)
    kill(pid, SIGTERM);
  long long term_start = 0;
  if (monotonic_ms(&term_start) == 0) {
    for (;;) {
      int status = 0;
      if (waitpid(pid, &status, WNOHANG) == pid)
        return ERR_IO;
      long long now = 0;
      if (monotonic_ms(&now) != 0 || now - term_start >= 250)
        break;
      sleep_poll_interval();
    }
  }
  if (kill(-pid, SIGKILL) < 0)
    kill(pid, SIGKILL);
  term_start = 0;
  if (monotonic_ms(&term_start) == 0) {
    for (;;) {
      int status = 0;
      if (waitpid(pid, &status, WNOHANG) == pid)
        break;
      long long now = 0;
      if (monotonic_ms(&now) != 0 ||
          now - term_start >= IPC_CHILD_REAP_TIMEOUT_MS)
        break;
      sleep_poll_interval();
    }
  }
  return ERR_IO;
}

static int ipc_run_process_internal(const char *path, char *const argv[],
                                    char *const envp[], int timeout_ms,
                                    int quiet, int output_fd) {
  if (!path || !argv || !argv[0] || timeout_ms <= 0)
    return ERR_INVALID_ARGS;

  pid_t pid = fork();
  if (pid < 0)
    return ERR_IO;
  if (pid == 0) {
    if (!ipc_child_group_inherited)
      (void)setpgid(0, 0);
    if (quiet) {
      int devnull = open("/dev/null", O_RDWR);
      if (devnull >= 0) {
        dup2(devnull, FILENO_STDIN);
        if (output_fd < 0)
          dup2(devnull, FILENO_STDOUT);
        dup2(devnull, FILENO_STDERR);
        if (devnull > FILENO_STDERR)
          close(devnull);
      }
    }
    if (output_fd >= 0) {
      dup2(output_fd, FILENO_STDOUT);
      if (output_fd > FILENO_STDERR)
        close(output_fd);
    }
    execve(path, argv, envp ? envp : environ);
    _exit(EXIT_FAILURE);
  }
  if (!ipc_child_group_inherited)
    (void)setpgid(pid, pid);
  ipc_child_pid = pid;
  struct sigaction forward = {0};
  forward.sa_handler = ipc_forward_signal;
  sigemptyset(&forward.sa_mask);
  sigaction(SIGINT, &forward, &ipc_previous_int);
  sigaction(SIGTERM, &forward, &ipc_previous_term);
  sigaction(SIGHUP, &forward, &ipc_previous_hup);
  int rc = ipc_wait_process(pid, timeout_ms);
  ipc_child_pid = 0;
  sigaction(SIGINT, &ipc_previous_int, NULL);
  sigaction(SIGTERM, &ipc_previous_term, NULL);
  sigaction(SIGHUP, &ipc_previous_hup, NULL);
  return rc;
}

int ipc_run_process_env(const char *path, char *const argv[],
                        char *const envp[], int timeout_ms, int quiet) {
  return ipc_run_process_internal(path, argv, envp, timeout_ms, quiet, -1);
}

int ipc_run_process_capture(const char *path, char *const argv[],
                            char *const envp[], int timeout_ms,
                            int output_fd) {
  if (output_fd < 0)
    return ERR_INVALID_ARGS;
  return ipc_run_process_internal(path, argv, envp, timeout_ms, 1, output_fd);
}

int ipc_run_process(const char *path, char *const argv[], int timeout_ms,
                    int quiet) {
  return ipc_run_process_env(path, argv, environ, timeout_ms, quiet);
}

void ipc_process_group_inherit(int enable) {
  ipc_child_group_inherited = enable ? 1 : 0;
}

static int process_start_time(pid_t pid, unsigned long long *start_out) {
  if (!start_out || pid <= 0)
    return -1;
  char path[128];
  char stat[1024];
  printf_sn(path, sizeof(path), "/proc/%d/stat", pid);
  int fd = open(path, O_RDONLY);
  if (fd < 0)
    return -1;
  ssize_t len = read(fd, stat, sizeof(stat) - 1);
  close(fd);
  if (len <= 0)
    return -1;
  stat[len] = '\0';

  char *cursor = strrchr(stat, ')');
  if (!cursor || cursor[1] != ' ')
    return -1;
  cursor += 2;
  for (int field = 3; field <= 21; field++) {
    while (*cursor == ' ')
      cursor++;
    while (*cursor && *cursor != ' ')
      cursor++;
  }
  while (*cursor == ' ')
    cursor++;
  char *end = NULL;
  unsigned long long start = strtoull(cursor, &end, 10);
  if (end == cursor)
    return -1;
  *start_out = start;
  return 0;
}

int ipc_polkit_authorize(pid_t peer_pid, uid_t peer_uid,
                         const char *action_id, int allow_interaction) {
  if (!fixed_action_id(action_id) || peer_pid <= 0)
    return ERR_INVALID_ARGS;

  unsigned long long start_time = 0;
  if (process_start_time(peer_pid, &start_time) != 0)
    return ERR_PERMISSION;

  char pid_arg[96];
  printf_sn(pid_arg, sizeof(pid_arg), "%d,%zu,%u", peer_pid,
            (size_t)start_time, peer_uid);
  char *args[] = {(char *)"/usr/bin/pkcheck",
                  (char *)"--action-id",
                  (char *)action_id,
                  (char *)"--process",
                  pid_arg,
                  NULL,
                  NULL};
  if (allow_interaction) {
    args[5] = (char *)"--allow-user-interaction";
    args[6] = NULL;
  }
  int rc =
      ipc_run_process(args[0], args,
                      allow_interaction ? IPC_AUTH_INTERACTIVE_TIMEOUT_MS
                                        : IPC_AUTH_TIMEOUT_MS,
                      1);
  return rc == ERR_SUCCESS ? ERR_SUCCESS : ERR_POLKIT;
}

#if !defined(GUI_BUILD) && !defined(IPC_SERVER_BUILD)
static int direct_mode_request(const char *request) {
  const char *raw_target = request + sizeof("SET_MODE ") - 1;
  char target[32];
  const char *space = strchr(raw_target, ' ');
  size_t tlen = space ? (size_t)(space - raw_target) : strlen(raw_target);
  if (tlen == 0 || tlen >= sizeof(target))
    return ERR_INVALID_ARGS;
  memcpy(target, raw_target, tlen);
  target[tlen] = '\0';
  char path[BUFF_PATH] = {0};
  if (mode_path(path, sizeof(path)) != ERR_SUCCESS)
    return ERR_UNSUPPORTED;
  if (geteuid() != 0 && access(path, W_OK) != 0)
    return ERR_PERMISSION;

  int ret;
  if (strcmp(target, "cache") == 0 || strcmp(target, "frequency") == 0) {
    ret = cli_set_mode(target);
    if (ret == ERR_SUCCESS)
      ret = cli_mode_apply(strcmp(target, "cache") == 0 ? PART_CACHE
                                                        : PART_FREQ);
  } else if (strcmp(target, "dual") == 0) {
    ret = cli_set_dual();
    if (ret == ERR_SUCCESS)
      ret = cli_mode_apply(PART_DUAL);
  } else if (strcmp(target, "swap") == 0) {
    ret = cli_set_swap();
    if (ret == ERR_SUCCESS)
      ret = cli_mode_apply(PART_DUAL);
  } else {
    ret = ERR_UNSUPPORTED;
  }
  return ret;
}

static int direct_cppc_request(const char *request) {
  if (geteuid() != 0)
    return ERR_UNSUPPORTED;

  if (strncmp(request, "SET_CPPC ", 9) == 0)
    return cppc_perf(atoi(request + 9));
  if (strncmp(request, "SET_BOOST ", 10) == 0) {
    int enabled = 0;
    return ipc_decode_bool(request + 10, &enabled)
               ? cppc_boost(enabled)
               : ERR_INVALID_ARGS;
  }
  if (strncmp(request, "SET_TDP ", 8) == 0)
    return cppc_tdp(atoi(request + 8));
  if (strncmp(request, "SET_EPP_CCD ", 12) == 0) {
    const char *args = request + 12;
    const char *value = strchr(args, ' ');
    if (!value)
      return ERR_INVALID_ARGS;
    char ccd[32];
    size_t len = (size_t)(value - args);
    if (len >= sizeof(ccd))
      return ERR_INVALID_ARGS;
    memcpy(ccd, args, len);
    ccd[len] = '\0';
    return cppc_ccd(atoi(ccd), value + 1);
  }
  if (strncmp(request, "SET_EPP ", 8) == 0)
    return cppc_epp(request + 8);
  if (strncmp(request, "SET_PSTATE ", 11) == 0)
    return cppc_pstate(request + 11);
  if (strncmp(request, "SET_GOVERNOR ", 13) == 0)
    return cppc_governor(request + 13);
  if (strncmp(request, "SET_PREFCORE ", 13) == 0) {
    int enabled = 0;
    return ipc_decode_bool(request + 13, &enabled)
               ? cppc_prefcore(enabled)
               : ERR_INVALID_ARGS;
  }
  return ERR_UNSUPPORTED;
}

static int ipc_direct_dispatch(const char *request,
                               const IpcCommandSpec *spec) {
  if (!spec || !spec->direct_fallback)
    return ERR_UNSUPPORTED;
  if (strncmp(request, "SET_MODE ", 9) == 0)
    return direct_mode_request(request);
  if (strncmp(request, "SET_CPPC ", 9) == 0 ||
      strncmp(request, "SET_BOOST ", 10) == 0 ||
      strncmp(request, "SET_TDP ", 8) == 0 ||
      strncmp(request, "SET_EPP ", 8) == 0 ||
      strncmp(request, "SET_EPP_CCD ", 12) == 0 ||
      strncmp(request, "SET_PSTATE ", 11) == 0 ||
      strncmp(request, "SET_GOVERNOR ", 13) == 0 ||
      strncmp(request, "SET_PREFCORE ", 13) == 0)
    return direct_cppc_request(request);
  if (strncmp(request, "SET_AFFINITY_CONFIG ", 20) == 0) {
    char masks[256];
    printf_sn(masks, sizeof(masks), "%s", request + 20);
    char *freq = strchr(masks, ' ');
    if (!freq)
      return ERR_INVALID_ARGS;
    *freq++ = '\0';
    if (geteuid() != 0 &&
        access("/sys/fs/cgroup/x3d-toggle", W_OK) != 0)
      return ERR_PERMISSION;
    return affinity_set_masks(masks, freq);
  }
  return ERR_UNSUPPORTED;
}
#elif !defined(IPC_SERVER_BUILD)
static int ipc_direct_dispatch(const char *request,
                               const IpcCommandSpec *spec) {
  (void)request;
  (void)spec;
  return ERR_UNSUPPORTED;
}
#endif

#ifndef IPC_SERVER_BUILD
static int ipc_start_service_once(void) {
  char *args[] = {(char *)"/usr/bin/systemctl", (char *)"start",
                  (char *)"x3d-toggle.service", NULL};
  if (ipc_run_process(args[0], args, IPC_SERVICE_TIMEOUT_MS, 1) != ERR_SUCCESS)
    return ERR_POLKIT;

  long long start = 0;
  if (monotonic_ms(&start) != 0)
    return ERR_IO;
  for (;;) {
    if (ipc_socket_request("PING", NULL, 0, IPC_IO_TIMEOUT_MS,
                           IPC_REQUEST_QUIET) == ERR_SUCCESS)
      return ERR_SUCCESS;
    long long now = 0;
    if (monotonic_ms(&now) != 0 || now - start >= IPC_SERVICE_TIMEOUT_MS)
      return ERR_IPC;
    sleep_poll_interval();
  }
}
#endif

int ipc_request(const char *cmd, char *response, size_t resp_len,
                unsigned flags) {
  const IpcCommandSpec *spec = ipc_command_spec(cmd);
  if (!spec || ipc_command_validate(cmd, spec) != 0)
    return ERR_SYNTAX;

#ifndef IPC_SERVER_BUILD
  const char *action_id = ipc_command_polkit_action(cmd, spec);
  if (action_id &&
      ipc_polkit_authorize(getpid(), geteuid(), action_id, 1) !=
          ERR_SUCCESS)
    return ERR_POLKIT;
  if ((strncmp(cmd, "PROFILE load ", 13) == 0 ||
       strcmp(cmd, "EMERGENCY OVERRIDE") == 0 ||
       strcmp(cmd, "CONFIG_SYNC") == 0) &&
      ipc_polkit_authorize(getpid(), geteuid(), IPC_POLKIT_KERNEL, 1) !=
          ERR_SUCCESS)
    return ERR_POLKIT;
#endif

  int rc = ipc_socket_request(cmd, response, resp_len, IPC_IO_TIMEOUT_MS,
                              flags);
  if (rc == ERR_SUCCESS)
    return rc;
  if (!spec->mutates || spec->streams || (flags & IPC_REQUEST_NO_RECOVERY))
    return rc;
  if (rc != ERR_SOCKET)
    return rc;
#ifdef IPC_SERVER_BUILD
  return rc;
#else
  if (spec->direct_fallback) {
    int direct_rc = ipc_direct_dispatch(cmd, spec);
    if (direct_rc == ERR_SUCCESS || direct_rc == ERR_POLKIT ||
        direct_rc == ERR_PERMISSION || direct_rc == ERR_INVALID_ARGS)
      return direct_rc;
  }

  if (ipc_start_service_once() != ERR_SUCCESS)
    return ERR_POLKIT;
  return ipc_socket_request(cmd, response, resp_len, IPC_IO_TIMEOUT_MS,
                            IPC_REQUEST_NO_RECOVERY | flags);
#endif
}