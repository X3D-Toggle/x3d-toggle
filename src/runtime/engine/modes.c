/* Topology and Thread Management for the X3D Toggle Project
 *
 * `modes.c` - Backend Migration
 *
 * Strictly handles macro-level topology changes, hardware power-state
 * heuristics, and explicit backgrounding of the autonomous orchestration loop
 * via IPC.
 */

#include "modes.h"
#include "config.h"
#include "xui.h"
#include "ccd.h"
#include "cli.h"
#include "error.h" // IWYU pragma: keep
#include "ipc.h"
#include "libc.h"
#include "affinity.h"
#include "scheduler.h"
#include "systemd.h"

#define STRINGIFY(x) #x
#define TOSTRING(x) STRINGIFY(x)

static char x3d_path_cache[256] = "";
static int x3d_path_probed = 0;
static char x3d_mode_cache[32] = "";
static long long x3d_mode_cache_ms = 0;
static int x3d_mode_cache_valid = 0;
static char mode_path_override[256] = "";
static modeAPPLY_FN mode_apply_override = NULL;
static void *mode_io_context = NULL;
static int latency_timer_enabled = 0;
static long long last_latency_ns = 0;
static int last_switch_result = ERR_SUCCESS;
static unsigned long long latency_sample_count = 0;

#define MODE_CACHE_TTL_MS 400LL

static long long mode_monotonic_ms(void) {
  struct timespec now;
  if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    return -1;
  return (long long)now.tv_sec * 1000LL + (long long)now.tv_nsec / 1000000LL;
}

static void mode_cache_store(const char *value) {
  if (!value || !value[0]) {
    x3d_mode_cache_valid = 0;
    x3d_mode_cache[0] = '\0';
    x3d_mode_cache_ms = 0;
    return;
  }
  long long now_ms = mode_monotonic_ms();
  if (now_ms < 0) {
    x3d_mode_cache_valid = 0;
    return;
  }
  printf_sn(x3d_mode_cache, sizeof(x3d_mode_cache), "%s", value);
  x3d_mode_cache_ms = now_ms;
  x3d_mode_cache_valid = 1;
}

static void mode_cache_invalidate(void) {
  x3d_mode_cache_valid = 0;
  x3d_mode_cache[0] = '\0';
  x3d_mode_cache_ms = 0;
}

static int is_driver_ctrl_entry(const char *name) {
  return name[0] == '.' || strcmp(name, "bind") == 0 ||
         strcmp(name, "unbind") == 0 || strcmp(name, "uevent") == 0 ||
         strcmp(name, "module") == 0;
}

static int scan_x3d_mode_dir(const char *base_dir, const char *prefix,
                             char *out, size_t out_sz) {
  size_t prefix_len = prefix ? strlen(prefix) : 0;
#if defined(GUI_BUILD) || defined(SYSTEM_LIBC_BUILD)
  DIR *dir = opendir(base_dir);
  if (!dir)
    return 0;
  struct dirent *d;
  while ((d = readdir(dir)) != NULL) {
    const char *name = d->d_name;
    if (is_driver_ctrl_entry(name))
      continue;
    if (prefix_len > 0 && strncmp(name, prefix, prefix_len) != 0)
      continue;
    char candidate[256];
    printf_sn(candidate, sizeof(candidate), "%s/%s/amd_x3d_mode", base_dir,
              name);
    if (access(candidate, R_OK) == 0) {
      printf_sn(out, out_sz, "%s", candidate);
      closedir(dir);
      return 1;
    }
  }
  closedir(dir);
#else
  int dir_fd = open(base_dir, O_RDONLY | O_CLOEXEC);
  if (dir_fd < 0)
    return 0;
  char dbuf[2048];
  int nread;
  while ((nread = getdents64((unsigned int)dir_fd,
                             (struct linux_dirent64 *)dbuf, sizeof(dbuf))) >
         0) {
    for (int bpos = 0; bpos < nread;) {
      struct linux_dirent64 *d = (struct linux_dirent64 *)(dbuf + bpos);
      const char *name = d->d_name;
      if (!is_driver_ctrl_entry(name) &&
          (prefix_len == 0 || strncmp(name, prefix, prefix_len) == 0)) {
        char candidate[256];
        printf_sn(candidate, sizeof(candidate), "%s/%s/amd_x3d_mode", base_dir,
                  name);
        if (access(candidate, R_OK) == 0) {
          printf_sn(out, out_sz, "%s", candidate);
          close(dir_fd);
          return 1;
        }
      }
      bpos += d->d_reclen;
    }
  }
  close(dir_fd);
#endif
  return 0;
}

static const char *find_path(void) {
  if (mode_path_override[0])
    return mode_path_override;
  if (x3d_path_cache[0] != '\0')
    return x3d_path_cache;
  if (x3d_path_probed)
    return NULL;
  x3d_path_probed = 1;

  /* 1. Dynamic enumeration of devices bound to the amd_x3d_vcache driver */
  if (scan_x3d_mode_dir("/sys/bus/platform/drivers/amd_x3d_vcache", NULL,
                        x3d_path_cache, sizeof(x3d_path_cache)))
    return x3d_path_cache;

  /* 2. Dynamic platform ACPI scan for any AMDI* 3D V-Cache HID */
  if (scan_x3d_mode_dir("/sys/devices/platform", "AMDI", x3d_path_cache,
                        sizeof(x3d_path_cache)))
    return x3d_path_cache;

  /* 3. Driver-agnostic legacy fallback nodes */
  static const char *const legacy_targets[] = {
      "/sys/class/amd_x3d/vcache_mode",
      "/sys/bus/pci/drivers/amd_x3d_vcache/vcache_mode"};

  for (size_t i = 0; i < sizeof(legacy_targets) / sizeof(legacy_targets[0]);
       i++) {
    if (access(legacy_targets[i], R_OK) == 0) {
      printf_sn(x3d_path_cache, sizeof(x3d_path_cache), "%s",
                legacy_targets[i]);
      return x3d_path_cache;
    }
  }

  return NULL;
}

void mode_init_sysfs(void) { (void)find_path(); }

int mode(char *current_mode, size_t max_len) {
  const char *path = find_path();
  if (!path) {
#if defined(SYMMETRIC_X3D) && SYMMETRIC_X3D
    printf_sn(current_mode, max_len, "%s",
              (CCD_COUNT > 1) ? "dual-vcache" : "vcache");
    return ERR_SUCCESS;
#else
    printf_sn(current_mode, max_len, "unknown");
    return ERR_HW;
#endif
  }
  if (x3d_mode_cache_valid) {
    long long now_ms = mode_monotonic_ms();
    if (now_ms >= 0 && (now_ms - x3d_mode_cache_ms) < MODE_CACHE_TTL_MS) {
      printf_sn(current_mode, max_len, "%s", x3d_mode_cache);
      return ERR_SUCCESS;
    }
  }
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return ERR_HW;
  ssize_t n = read(fd, current_mode, max_len - 1);
  close(fd);
  if (n <= 0)
    return ERR_IO;
  current_mode[n] = '\0';
  char *p = strchr(current_mode, '\n');
  if (p)
    *p = '\0';
  mode_cache_store(current_mode);
  return ERR_SUCCESS;
}

int mode_path(char *buf, size_t size) {
  const char *path = find_path();
  if (!path) {
#if defined(SYMMETRIC_X3D) && SYMMETRIC_X3D
    printf_sn(buf, size, "symmetric-3d-vcache (cgroup/CPPC)");
    return ERR_SUCCESS;
#else
    return ERR_HW;
#endif
  }
  printf_sn(buf, size, "%s", path);
  return ERR_SUCCESS;
}

static int apply_mode_path(void *context, const char *path,
                           const char *target) {
  (void)context;
  int fd = open(path, O_WRONLY | O_CLOEXEC);
  if (fd < 0)
    return ERR_HW;
  ssize_t written = write(fd, target, strlen(target));
  close(fd);
  if (written <= 0 || (size_t)written != strlen(target))
    return ERR_IO;
  char verified[32] = {0};
  int verify_fd = open(path, O_RDONLY | O_CLOEXEC);
  if (verify_fd < 0)
    return ERR_HW;
  ssize_t verified_length = read(verify_fd, verified, sizeof(verified) - 1);
  close(verify_fd);
  if (verified_length <= 0)
    return ERR_IO;
  verified[verified_length] = '\0';
  char *newline = strchr(verified, '\n');
  if (newline)
    *newline = '\0';
  return strcmp(verified, target) == 0 ? ERR_SUCCESS : ERR_STATUS;
}

int cli_set_mode(const char *target) {
  const char *path = find_path();
  if (!path) {
#if defined(SYMMETRIC_X3D) && SYMMETRIC_X3D
    (void)target;
    return ERR_SUCCESS;
#else
    return ERR_HW;
#endif
  }
  struct timespec started = {0}, finished = {0};
  int timed = latency_timer_enabled &&
              clock_gettime(CLOCK_MONOTONIC, &started) == 0;
  modeAPPLY_FN apply = mode_apply_override ? mode_apply_override : apply_mode_path;
  int result = apply(mode_io_context, path, target);
  if (result != ERR_SUCCESS) {
    mode_cache_invalidate();
    last_switch_result = result;
    return result;
  }
  mode_cache_store(target);
  if (timed && clock_gettime(CLOCK_MONOTONIC, &finished) == 0) {
    last_latency_ns =
        ((long long)finished.tv_sec - (long long)started.tv_sec) *
            1000000000LL +
        ((long long)finished.tv_nsec - (long long)started.tv_nsec);
    latency_sample_count++;
  }
  last_switch_result = ERR_SUCCESS;
  return ERR_SUCCESS;
}

int mode_latency_timer(int enable) {
  if (enable != 0 && enable != 1)
    return ERR_INVALID_ARGS;
  latency_timer_enabled = enable;
  return ERR_SUCCESS;
}

int mode_latency_snapshot(long long *nanoseconds, int *last_result,
                          unsigned long long *sample_count) {
  if (!nanoseconds || !last_result || !sample_count)
    return ERR_INVALID_ARGS;
  *nanoseconds = last_latency_ns;
  *last_result = last_switch_result;
  *sample_count = latency_sample_count;
  return ERR_SUCCESS;
}

int mode_latency_active(void) { return latency_timer_enabled; }

void mode_io_override(const char *path, modeAPPLY_FN apply, void *context) {
  if (path && strlen(path) < sizeof(mode_path_override))
    printf_sn(mode_path_override, sizeof(mode_path_override), "%s", path);
  else
    mode_path_override[0] = '\0';
  mode_apply_override = apply;
  mode_io_context = context;
  x3d_path_cache[0] = '\0';
  x3d_path_probed = 0;
  mode_cache_invalidate();
}

void mode_io_reset(void) {
  mode_path_override[0] = '\0';
  mode_apply_override = NULL;
  mode_io_context = NULL;
  x3d_path_cache[0] = '\0';
  x3d_path_probed = 0;
  mode_cache_invalidate();
}

int cli_set_dual(void) {
  for (int i = 1; i < TOTAL_CORES; i++) {
    cli_set_core(i, 1);
  }
  if (find_path() != NULL) {
    return cli_set_mode("frequency");
  }
  return ERR_SUCCESS;
}

int cli_set_swap(void) {
  char cur[32] = {0};
  if (mode(cur, sizeof(cur)) == ERR_SUCCESS && strcmp(cur, "cache") == 0) {
    return cli_set_mode("frequency");
  }
  return cli_set_mode("cache");
}

int cli_set_core(int core_id, int online) {
  char path[128];
  printf_sn(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/online",
            core_id);
  int fd = open(path, O_WRONLY);
  if (fd < 0)
    return ERR_HW;
  const char *val = online ? "1" : "0";
  ssize_t n = write(fd, val, 1);
  close(fd);
  return (n > 0) ? ERR_SUCCESS : ERR_IO;
}

int cli_mode_apply(int target_mode) {
  if (geteuid() != 0) {
    return 0;
  }

  int aff_res = affinity_partition(0, target_mode);
  if (aff_res != 0) {
    journal_error(ERR_AFFINITY, aff_res);
    return -1;
  }

  sched_t target_sched = (target_mode == PART_CACHE) ? SCHED_GAMING : SCHED_BALANCED;

  if (scheduler_set(target_sched) != 0) {
    journal_warn(ERR_HW);
  }

  return 0;
}

static int args_have_no_irq(int argc, char *argv[]) {
  for (int i = 2; i < argc; i++) {
    if (argv[i] && strcmp(argv[i], "--no-irq") == 0)
      return 1;
  }
  return 0;
}

static int ccd_change(const char *target_mode, int no_irq) {
  char display_mode[BUFF_DISPLAY];
  const char *status_text = "profile";

  if (strcmp(target_mode, "cache") == 0) {
    printf_sn(display_mode, sizeof(display_mode), "LATENCY-OPTIMIZED");
  } else if (strcmp(target_mode, "frequency") == 0) {
    printf_sn(display_mode, sizeof(display_mode), "THROUGHPUT-OPTIMIZED");
  } else {
    printf_sn(display_mode, sizeof(display_mode), "%s", target_mode);
    for (int i = 0; display_mode[i]; i++) {
      if (display_mode[i] >= 'a' && display_mode[i] <= 'z')
        display_mode[i] -= 32;
    }
  }
  display_mode[sizeof(display_mode) - 1] = '\0';

  int ipc_res = ERR_IPC;
  if (strcmp(target_mode, "cache") == 0 || strcmp(target_mode, "frequency") == 0 ||
      strcmp(target_mode, "dual") == 0 || strcmp(target_mode, "swap") == 0) {
    socket_send("SET_RUNTIME manual", NULL, 0);
    char cmd[64];
    if (no_irq)
      printf_sn(cmd, sizeof(cmd), "SET_MODE %s --no-irq", target_mode);
    else
      printf_sn(cmd, sizeof(cmd), "SET_MODE %s", target_mode);
    ipc_res = socket_send(cmd, NULL, 0);
  }

  if (ipc_res == ERR_SUCCESS) {
    char path[256] = "unknown";
    mode_path(path, sizeof(path));
    printf_step("${ALRIGHT} ${COLOR_CYAN}%s${COLOR_RESET} %s applied via "
                "${COLOR_CYAN}%s",
                display_mode, status_text, path);
    return ERR_SUCCESS;
  }
  journal_error(ERR_IPC, ipc_res);
  return ipc_res;
}

int cli_mode_cache(int argc, char *argv[]) {
  return ccd_change("cache", args_have_no_irq(argc, argv));
}

int cli_mode_frequency(int argc, char *argv[]) {
  return ccd_change("frequency", args_have_no_irq(argc, argv));
}

int cli_mode_dual(int argc, char *argv[]) {
  return ccd_change("dual", args_have_no_irq(argc, argv));
}

int cli_mode_swap(int argc, char *argv[]) {
  return ccd_change("swap", args_have_no_irq(argc, argv));
}

int cli_mode_auto(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  printf_step("${RELOAD} Initiating HARD RESET: Restoring CPPC defaults and "
              "purging session...");

  if (socket_send("SET_MODE auto", NULL, 0) != ERR_SUCCESS)
    return ERR_IPC;
  if (socket_send("SERVICE_DISABLE", NULL, 0) != ERR_SUCCESS)
    return ERR_IPC;
  if (unit_disable() != ERR_SUCCESS)
    return ERR_POLKIT;

  printf_step("${ALRIGHT} ${COLOR_CYAN}CPPC NATIVE ${COLOR_RESET}control "
              "restored. Service disabled.");
  return 0;
}

int cli_mode_reset(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  printf_step(
      "${RELOAD} Initiating Hardware Re-probe: Restoring native heuristics...");

  if (socket_send("SET_MODE reset", NULL, 0) == ERR_SUCCESS) {
    printf_step("${ALRIGHT} Hardware re-probe complete via runtime IPC.");
    return ERR_SUCCESS;
  }

  int res = ccd_change("reset", 0);
  return res;
}

int cli_mode_default(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  if (getenv("X3D_SETUP")) {
    printf_step("2,${SPARKLE} Initializing with default config runtime rules");
  } else {
    printf_step("2,${RELOAD} SOFT RESET: Restoring default runtime rules");
  }
  int rc = socket_send("RESTORE_DEFAULTS", NULL, 0);
  if (rc == ERR_SUCCESS) {
    if (getenv("X3D_SETUP")) {
      printf_step("2,${ALRIGHT} DEFAULT CONFIG initialized. Runtime service active.");
    } else {
      printf_step("${ALRIGHT} DEFAULT CONFIG restored. Runtime service active.");
    }
  } else {
    printf_step(
        "${WARN} CONFIG UPDATED but runtime service is offline. Restart to apply.");
  }
  return rc;
}

/* end of MODES.C */
