/* Scaling heuristics & P-State & EPP Management for the X3D Toggle Project
 * `cppc.c` - Backend Migration
 * Advanced Featureset: Handles EPP values, amd_pstate operational modes,
 * preferred core toggles, and frequency governors via IPC.
 */

#include "cppc.h"
#include "ccd.h"
#include "xui.h"
#include "aod.h"
#include "ipc.h"
#include "libc.h"
#include "status.h" // IWYU pragma: keep
#include "sysfs.h"

#define _POSIX_C_SOURCE 202405L

extern char **environ;

static cppcREAD_FN g_read = NULL;
static cppcWRITE_FN g_write = NULL;
static void *g_io_context = NULL;

static int cppc_read_path(void *context, const char *path, char *out,
                          size_t out_size) {
  (void)context;
  return sysctl_read(path, out, out_size) == 0 ? ERR_SUCCESS : ERR_IO;
}

static int cppc_write_path(void *context, const char *path,
                           const char *value) {
  (void)context;
  return sysctl_write(path, value) == 0 ? ERR_SUCCESS : ERR_IO;
}

static cppcREAD_FN read_callback(void) {
  return g_read ? g_read : cppc_read_path;
}

static cppcWRITE_FN write_callback(void) {
  return g_write ? g_write : cppc_write_path;
}

static void clear_transaction(cppcTRANSACTION *transaction) {
  if (transaction)
    memset(transaction, 0, sizeof(*transaction));
}

static int rollback_transaction(cppcTRANSACTION *transaction) {
  if (!transaction)
    return ERR_SUCCESS;
  int result = ERR_SUCCESS;
  cppcWRITE_FN write_fn = write_callback();
  cppcREAD_FN read_fn = read_callback();
  for (size_t index = transaction->count; index-- > 0;) {
    char verified[CPPC_VALUE_MAX] = {0};
    if (write_fn(g_io_context, transaction->path[index],
                 transaction->previous[index]) != ERR_SUCCESS ||
        read_fn(g_io_context, transaction->path[index], verified,
                sizeof(verified)) != ERR_SUCCESS ||
        strcmp(verified, transaction->previous[index]) != 0)
      result = ERR_UNCERTAIN;
  }
  if (result == ERR_SUCCESS)
    clear_transaction(transaction);
  return result;
}

static int apply_path(cppcTRANSACTION *transaction, const char *path,
                      const char *value) {
  if (!transaction || !path || !value ||
      transaction->count >= CPPC_TRANSACTION_MAX)
    return ERR_LONG;
  char previous[CPPC_VALUE_MAX] = {0};
  cppcREAD_FN read_fn = read_callback();
  cppcWRITE_FN write_fn = write_callback();
  if (read_fn(g_io_context, path, previous, sizeof(previous)) != ERR_SUCCESS)
    return ERR_HW;
  size_t index = transaction->count++;
  printf_sn(transaction->path[index], sizeof(transaction->path[index]), "%s",
            path);
  printf_sn(transaction->previous[index],
            sizeof(transaction->previous[index]), "%s", previous);
  if (write_fn(g_io_context, path, value) != ERR_SUCCESS) {
    int rollback = rollback_transaction(transaction);
    return rollback == ERR_SUCCESS ? ERR_IO : ERR_UNCERTAIN;
  }
  char verified[CPPC_VALUE_MAX] = {0};
  if (read_fn(g_io_context, path, verified, sizeof(verified)) != ERR_SUCCESS ||
      strcmp(verified, value) != 0) {
    int rollback = rollback_transaction(transaction);
    return rollback == ERR_SUCCESS ? ERR_IO : ERR_UNCERTAIN;
  }
  return ERR_SUCCESS;
}

int cppc_boost(int enable) {
  const char *val = enable ? "1" : "0";
  int fd = open("/sys/devices/system/cpu/cpufreq/boost", O_WRONLY);
  if (fd >= 0) {
    ssize_t n = write(fd, val, 1);
    close(fd);
    return (n > 0) ? ERR_SUCCESS : ERR_IO;
  }

  /* Fallback: per-CPU amd-pstate cpufreq boost (Linux 6.11 - 7.x+) */
  int applied = 0;
  for (int i = 0; i < TOTAL_CORES; i++) {
    char path[256];
    printf_sn(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpufreq/boost",
              i);
    fd = open(path, O_WRONLY);
    if (fd >= 0) {
      if (write(fd, val, 1) > 0)
        applied++;
      close(fd);
    }
  }
  return (applied > 0) ? ERR_SUCCESS : ERR_HW;
}

int cppc_tdp(int watts) {
  journal_debug("Core: Requesting AOD PPT limit adjustment to %d Watts", watts);
  return aod_apply_ppt_watts(watts);
}

int cppc_perf(int val) {
  char val_str[16];
  printf_sn(val_str, sizeof(val_str), "%d", val);
  int ret = ERR_SUCCESS;
  int applied = 0;

  for (int i = 0; i < TOTAL_CORES; i++) {
    char path[256];
    printf_sn(path, sizeof(path),
              "/sys/devices/system/cpu/cpu%d/acpi_cppc/desired_perf", i);
    int fd = open(path, O_WRONLY);
    if (fd >= 0) {
      if (write(fd, val_str, strlen(val_str)) < 0)
        ret = ERR_IO;
      else
        applied++;
      close(fd);
    }
  }
  if (applied == 0) {
    journal_warn(ERR_UNSUPPORTED,
                 "acpi_cppc/desired_perf (unavailable when amd_pstate=active)");
    return ERR_UNSUPPORTED;
  }
  return ret;
}

int cppc_epp(const char *val) {
  int ret = ERR_SUCCESS;
  for (int i = 0; i < TOTAL_CORES; i++) {
    char path[256];
    printf_sn(
        path, sizeof(path),
        "/sys/devices/system/cpu/cpu%d/cpufreq/energy_performance_preference",
        i);
    int fd = open(path, O_WRONLY);
    if (fd >= 0) {
      if (write(fd, val, strlen(val)) < 0)
        ret = ERR_IO;
      close(fd);
    }
  }
  return ret;
}

int cppc_ccd(int ccd_idx, const char *val) {
  const char *mask = (ccd_idx == 0) ? CCD0_CORE_MASK : CCD1_CORE_MASK;
  int ret = ERR_SUCCESS;
  for (int i = 0; i < TOTAL_CORES; i++) {
    if (!cpu_in_cpulist(i, mask))
      continue;
    char path[256];
    printf_sn(
        path, sizeof(path),
        "/sys/devices/system/cpu/cpu%d/cpufreq/energy_performance_preference",
        i);
    int fd = open(path, O_WRONLY);
    if (fd >= 0) {
      if (write(fd, val, strlen(val)) < 0)
        ret = ERR_IO;
      close(fd);
    }
  }
  return ret;
}

int cppc_pstate(const char *val) {
  int fd = open("/sys/devices/system/cpu/amd_pstate/status", O_WRONLY);
  if (fd < 0)
    return ERR_HW;
  ssize_t n = write(fd, val, strlen(val));
  close(fd);
  return (n > 0) ? ERR_SUCCESS : ERR_IO;
}

int cppc_governor(const char *val) {
  int ret = ERR_SUCCESS;
  for (int i = 0; i < TOTAL_CORES; i++) {
    char path[256];
    printf_sn(path, sizeof(path),
              "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_governor", i);
    int fd = open(path, O_WRONLY);
    if (fd >= 0) {
      if (write(fd, val, strlen(val)) < 0)
        ret = ERR_IO;
      close(fd);
    }
  }
  return ret;
}

int cppc_prefcore(int enable) {
  int fd = open("/sys/devices/system/cpu/amd_pstate/prefcore", O_WRONLY);
  if (fd < 0) {
    if (access("/sys/devices/system/cpu/amd_pstate/prefcore", R_OK) == 0) {
      /* Read-only sysfs node on Linux 6.13 - 7.x+ (controlled via
       * amd_pstate.prefcore= cmdline) */
      journal_warn(ERR_UNSUPPORTED,
                   "amd_pstate/prefcore runtime write (configure via kernel "
                   "parameter amd_pstate.prefcore=)");
      return ERR_UNSUPPORTED;
    }
    return ERR_HW;
  }
  const char *val = enable ? "enabled" : "disabled";
  ssize_t n = write(fd, val, strlen(val));
  if (n <= 0) {
    val = enable ? "1" : "0";
    n = write(fd, val, 1);
  }
  close(fd);
  return (n > 0) ? ERR_SUCCESS : ERR_IO;
}

int cppc_restore(void) {
  char *args[] = {(char *)"/bin/sh",
                  (char *)"/usr/lib/x3d-toggle/extras/toolsets/reset.sh", NULL};
  char *envp[] = {(char *)"X3D_EXEC=1", NULL};
  return ipc_run_process_env(args[0], args, envp, IPC_SERVICE_TIMEOUT_MS, 1);
}

int cppc_dynamic_epp(int enable, cppcTRANSACTION *transaction) {
  if ((enable != 0 && enable != 1) || !transaction)
    return ERR_INVALID_ARGS;
  clear_transaction(transaction);
  static const char *const candidates[] = {
      "/sys/devices/system/cpu/amd_pstate/dynamic_epp",
      "/sys/devices/system/cpu/cpu0/cpufreq/dynamic_epp"};
  const char *selected = NULL;
  cppcREAD_FN read_fn = read_callback();
  char ignored[CPPC_VALUE_MAX] = {0};
  for (size_t index = 0;
       index < sizeof(candidates) / sizeof(candidates[0]); index++) {
    if (read_fn(g_io_context, candidates[index], ignored,
                sizeof(ignored)) == ERR_SUCCESS) {
      selected = candidates[index];
      break;
    }
  }
  if (!selected)
    return ERR_UNSUPPORTED;
  return apply_path(transaction, selected, enable ? "1" : "0");
}

int cppc_floor_frequency(const char *cpu, long khz,
                         cppcTRANSACTION *transaction) {
  if (!cpu || !cpu[0] || !transaction || khz < 1 || khz > 10000000L)
    return ERR_INVALID_ARGS;
  clear_transaction(transaction);
  char value[32];
  printf_sn(value, sizeof(value), "%ld", khz);

  int first = 0;
  int last = 0;
  if (strcmp(cpu, "all") == 0) {
    first = 0;
    last = TOTAL_CORES - 1;
  } else {
    char *end = NULL;
    errno = 0;
    long parsed = strtol(cpu, &end, 10);
    if (end == cpu || *end != '\0' || errno == ERANGE ||
        parsed < 0 || parsed >= TOTAL_CORES)
      return ERR_SYNTAX;
    first = last = (int)parsed;
  }
  if (last < first || last >= CPPC_TRANSACTION_MAX)
    return ERR_UNSUPPORTED;

  for (int index = first; index <= last; index++) {
    char path[CPPC_PATH_MAX];
    int length = printf_sn(
        path, sizeof(path),
        "/sys/devices/system/cpu/cpu%d/cpufreq/amd_pstate_floor_freq", index);
    if (length <= 0 || (size_t)length >= sizeof(path)) {
      (void)rollback_transaction(transaction);
      return ERR_LONG;
    }
    int result = apply_path(transaction, path, value);
    if (result != ERR_SUCCESS) {
      if (result != ERR_UNCERTAIN)
        (void)rollback_transaction(transaction);
      return result;
    }
  }
  return ERR_SUCCESS;
}

int cppc_floor_frequency_status(char *out, size_t out_size) {
  if (!out || out_size < 2)
    return ERR_INVALID_ARGS;
  out[0] = '\0';
  size_t found = 0;
  cppcREAD_FN read_fn = read_callback();
  for (int index = 0; index < TOTAL_CORES; index++) {
    char path[CPPC_PATH_MAX];
    char value[CPPC_VALUE_MAX] = {0};
    int length = printf_sn(
        path, sizeof(path),
        "/sys/devices/system/cpu/cpu%d/cpufreq/amd_pstate_floor_freq",
        index);
    if (length <= 0 || (size_t)length >= sizeof(path))
      return ERR_LONG;
    if (read_fn(g_io_context, path, value, sizeof(value)) != ERR_SUCCESS)
      continue;
    char *end = NULL;
    errno = 0;
    long khz = strtol(value, &end, 10);
    if (end == value || *end != '\0' || errno == ERANGE || khz <= 0)
      continue;
    char entry[64];
    length = printf_sn(entry, sizeof(entry), "%s%d:%ld",
                       found ? "," : "", index, khz);
    if (length <= 0 || (size_t)length >= sizeof(entry) ||
        strlcat_local(out, entry, out_size) >= out_size)
      return ERR_LONG;
    found++;
  }
  if (!found) {
    printf_sn(out, out_size, "EMPTY");
    return ERR_UNSUPPORTED;
  }
  return ERR_SUCCESS;
}

int cppc_rollback(cppcTRANSACTION *transaction) {
  return rollback_transaction(transaction);
}

void cppc_transaction_clear(cppcTRANSACTION *transaction) {
  clear_transaction(transaction);
}

void cppc_io_override(cppcREAD_FN read_fn, cppcWRITE_FN write_fn,
                      void *context) {
  g_read = read_fn;
  g_write = write_fn;
  g_io_context = context;
}

void cppc_io_reset(void) {
  g_read = NULL;
  g_write = NULL;
  g_io_context = NULL;
}

static int cppc_cmd(const char *cmd_string, error_code success_code,
                    const char *arg) {
  int res = socket_send(cmd_string, NULL, 0);
  if (res == ERR_SUCCESS) {
    if (arg)
      journal_info(success_code, arg);
    else
      journal_info(success_code);
    return ERR_SUCCESS;
  }
  journal_error(ERR_IPC, res);
  return ERR_IPC;
}

int cli_cppc_perf(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  return cppc_cmd("SET_EPP performance", SET_EPP, "Maximum Performance (0x0)");
}

int cli_cppc_bal(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  return cppc_cmd("SET_EPP balance_performance", SET_EPP,
                  "Balanced Performance");
}

int cli_cppc_eco(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  return cppc_cmd("SET_EPP balance_power", SET_EPP, "Balanced Power");
}

int cli_cppc_power(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  return cppc_cmd("SET_EPP power", SET_EPP, "Minimum Power (0xff)");
}

int cli_cppc_epp(int argc, char *argv[]) {
  if (argc < 4) {
    journal_error(ERR_USAGE);
    return ERR_SYNTAX;
  }

  char payload[128];
  char arg_buf[128];
  printf_sn(payload, sizeof(payload), "SET_EPP_CCD %s %s", argv[2], argv[3]);
  printf_sn(arg_buf, sizeof(arg_buf), "%s -> %s", argv[2], argv[3]);

  return cppc_cmd(payload, SET_EPP, arg_buf);
}

int cli_cppc_raw(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  journal_error(ERR_UNSUPPORTED, "raw CPPC device writes");
  return ERR_UNSUPPORTED;
}

int cli_cppc_mode(int argc, char *argv[]) {
  if (argc < 3) {
    journal_error(ERR_USAGE);
    return ERR_SYNTAX;
  }

  char payload[128];
  printf_sn(payload, sizeof(payload), "SET_PSTATE %s", argv[2]);

  return cppc_cmd(payload, SET_PSTATE, argv[2]);
}

int cli_cppc_target(int argc, char *argv[]) {
  if (argc < 3) {
    journal_error(ERR_SYNTAX, "Usage: x3d-toggle cppc-target [0-255]");
    return ERR_SYNTAX;
  }

  char payload[128];
  printf_sn(payload, sizeof(payload), "SET_CPPC %s", argv[2]);

  return cppc_cmd(payload, SET_CPPC, argv[2]);
}

int cli_cppc_governor(int argc, char *argv[]) {
  if (argc < 3) {
    journal_error(ERR_USAGE);
    return ERR_SYNTAX;
  }

  char payload[128];
  printf_sn(payload, sizeof(payload), "SET_GOVERNOR %s", argv[2]);

  return cppc_cmd(payload, TOGGLE_GOV, argv[2]);
}

int cli_cppc_prefcore(int argc, char *argv[]) {
  if (argc < 3) {
    journal_error(ERR_SYNTAX, "Usage: x3d-toggle prefcore [on|off]");
    return ERR_SYNTAX;
  }

  char payload[128];
  printf_sn(payload, sizeof(payload), "SET_PREFCORE %s", argv[2]);

  return cppc_cmd(payload, TOGGLE_PREFCORE, argv[2]);
}

int cli_cppc_dynamic_epp(int argc, char *argv[]) {
  if (argc < 3)
    return ERR_SYNTAX;
  char payload[64];
  printf_sn(payload, sizeof(payload), "SET_DYNAMIC_EPP %s", argv[2]);
  return cppc_cmd(payload, PROFILE_ACTION, argv[2]);
}

int cli_cppc_floor_frequency(int argc, char *argv[]) {
  if (argc < 4)
    return ERR_SYNTAX;
  char payload[96];
  printf_sn(payload, sizeof(payload), "SET_FLOOR_FREQ %s %s", argv[2],
            argv[3]);
  return cppc_cmd(payload, PROFILE_ACTION, argv[3]);
}

/* end of CPPC.C */
