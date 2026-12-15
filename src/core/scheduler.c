/* Configurable Optimizations - CPU Scheduler
 * `scheduler.c`
 * Implements performance profiles and BORE scheduler tuning.
 * Standardizes sysctl writes for heterogeneous architecture optimizations.
 */

#include "scheduler.h"
#include "xui.h"
#include "libc.h"
#include "ipc.h"
#include "error.h"
#include "status.h"
#include "sysfs.h"

#define PROC_KERNEL "/proc/sys/kernel/"
#define ASPM_POLICY "/sys/module/pcie_aspm/parameters/policy"
#define DMA_LATENCY_PATH "/dev/cpu_dma_latency"

static schedulerREAD_FN g_read = NULL;
static schedulerWRITE_FN g_write = NULL;
static schedulerDMA_OPEN_FN g_dma_open = NULL;
static schedulerDMA_WRITE_FN g_dma_write = NULL;
static schedulerDMA_CLOSE_FN g_dma_close = NULL;
static void *g_io_context = NULL;
static int g_dma_fd = -1;

static int production_read(void *context, const char *path, char *out,
                           size_t out_size) {
  (void)context;
  return sysctl_read(path, out, out_size) == 0 ? ERR_SUCCESS : ERR_IO;
}

static int production_write(void *context, const char *path,
                            const char *value) {
  (void)context;
  return sysctl_write(path, value) == 0 ? ERR_SUCCESS : ERR_IO;
}

static int production_dma_open(void *context, const char *path) {
  (void)context;
  return open(path, O_RDWR | O_CLOEXEC);
}

static int production_dma_write(void *context, int fd, const void *data,
                                size_t length) {
  (void)context;
  return write(fd, data, length) == (ssize_t)length ? ERR_SUCCESS : ERR_IO;
}

static int production_dma_close(void *context, int fd) {
  (void)context;
  return close(fd) == 0 ? ERR_SUCCESS : ERR_IO;
}

static schedulerREAD_FN read_callback(void) {
  return g_read ? g_read : production_read;
}

static schedulerWRITE_FN write_callback(void) {
  return g_write ? g_write : production_write;
}

static schedulerDMA_OPEN_FN dma_open_callback(void) {
  return g_dma_open ? g_dma_open : production_dma_open;
}

static schedulerDMA_WRITE_FN dma_write_callback(void) {
  return g_dma_write ? g_dma_write : production_dma_write;
}

static schedulerDMA_CLOSE_FN dma_close_callback(void) {
  return g_dma_close ? g_dma_close : production_dma_close;
}

static int selected_aspm(const char *value, char *out, size_t out_size) {
  const char *open_bracket = strchr(value, '[');
  if (!open_bracket)
    return ERR_CONF;
  const char *close_bracket = strchr(open_bracket + 1, ']');
  if (!close_bracket)
    return ERR_CONF;
  size_t length = (size_t)(close_bracket - open_bracket - 1);
  if (length == 0 || length >= out_size)
    return ERR_CONF;
  memcpy(out, open_bracket + 1, length);
  out[length] = '\0';
  return ERR_SUCCESS;
}

int scheduler_get_aspm(char *out, size_t out_size) {
  if (!out || out_size < 2)
    return ERR_INVALID_ARGS;
  char current_raw[128] = {0};
  if (read_callback()(g_io_context, ASPM_POLICY, current_raw,
                      sizeof(current_raw)) != ERR_SUCCESS)
    return ERR_UNSUPPORTED;
  return selected_aspm(current_raw, out, out_size);
}

static int sysctl_kernel_write(const char *node, const char *value) {
  char path[128];
  int n = printf_sn(path, sizeof(path), "%s%s", PROC_KERNEL, node);
  if (n < 0 || (size_t)n >= sizeof(path)) {
    return -1;
  }

  int fd = open(path, O_WRONLY);
  if (fd < 0) {
    return -1;
  }

  size_t len = strlen(value);
  ssize_t written = write(fd, value, len);
  int close_res = close(fd);

  if (written < 0 || (size_t)written != len || close_res < 0) {
    return -1;
  }
  return 0;
}

bool scheduler_check(void) {
  return access(PROC_KERNEL "sched_bore", F_OK) == 0;
}

int scheduler_set_aspm(const char *policy) {
  static const char *const allowed[] = {
      "default", "performance", "powersave", "powersupersave"};
  int valid = 0;
  for (size_t index = 0; index < sizeof(allowed) / sizeof(allowed[0]); index++)
    if (strcmp(policy ? policy : "", allowed[index]) == 0) {
      valid = 1;
      break;
    }
  if (!valid)
    return ERR_SYNTAX;

  char current_raw[128] = {0};
  char previous[32] = {0};
  if (read_callback()(g_io_context, ASPM_POLICY, current_raw,
                      sizeof(current_raw)) != ERR_SUCCESS ||
      selected_aspm(current_raw, previous, sizeof(previous)) != ERR_SUCCESS)
    return ERR_UNSUPPORTED;
  if (strcmp(previous, policy) == 0)
    return ERR_SUCCESS;
  if (write_callback()(g_io_context, ASPM_POLICY, policy) != ERR_SUCCESS)
    return ERR_IO;

  char verified_raw[128] = {0};
  char verified[32] = {0};
  if (read_callback()(g_io_context, ASPM_POLICY, verified_raw,
                      sizeof(verified_raw)) != ERR_SUCCESS ||
      selected_aspm(verified_raw, verified, sizeof(verified)) !=
          ERR_SUCCESS ||
      strcmp(verified, policy) != 0) {
    if (write_callback()(g_io_context, ASPM_POLICY, previous) != ERR_SUCCESS)
      return ERR_UNCERTAIN;
    return ERR_IO;
  }
  return ERR_SUCCESS;
}

int scheduler_dma_latency(int enable) {
  if (enable != 0 && enable != 1)
    return ERR_INVALID_ARGS;
  if (!enable) {
    if (g_dma_fd < 0)
      return ERR_SUCCESS;
    int fd = g_dma_fd;
    g_dma_fd = -1;
    return dma_close_callback()(g_io_context, fd) == ERR_SUCCESS
               ? ERR_SUCCESS
               : ERR_UNCERTAIN;
  }
  if (g_dma_fd >= 0)
    return ERR_SUCCESS;
  int fd = dma_open_callback()(g_io_context, DMA_LATENCY_PATH);
  if (fd < 0)
    return ERR_UNSUPPORTED;
  int32_t latency = 0;
  if (dma_write_callback()(g_io_context, fd, &latency, sizeof(latency)) !=
      ERR_SUCCESS) {
    int close_result = dma_close_callback()(g_io_context, fd);
    return close_result == ERR_SUCCESS ? ERR_IO : ERR_UNCERTAIN;
  }
  g_dma_fd = fd;
  return ERR_SUCCESS;
}

int scheduler_dma_latency_active(void) { return g_dma_fd >= 0; }

void scheduler_shutdown(void) {
  if (g_dma_fd < 0)
    return;
  int fd = g_dma_fd;
  g_dma_fd = -1;
  (void)dma_close_callback()(g_io_context, fd);
}

void scheduler_io_override(schedulerREAD_FN read_fn,
                           schedulerWRITE_FN write_fn,
                           schedulerDMA_OPEN_FN dma_open,
                           schedulerDMA_WRITE_FN dma_write,
                           schedulerDMA_CLOSE_FN dma_close, void *context) {
  g_read = read_fn;
  g_write = write_fn;
  g_dma_open = dma_open;
  g_dma_write = dma_write;
  g_dma_close = dma_close;
  g_io_context = context;
}

void scheduler_io_reset(void) {
  scheduler_shutdown();
  g_read = NULL;
  g_write = NULL;
  g_dma_open = NULL;
  g_dma_write = NULL;
  g_dma_close = NULL;
  g_io_context = NULL;
}

int scheduler_set(sched_t mode) {
  if (status_sched_ext_bypass_bore()) {
    return 0;
  }

  if (mode == SCHED_GAMING) {
    if (access(PROC_KERNEL "sched_cfs_bandwidth_slice_us", F_OK) == 0) {
      if (sysctl_kernel_write("sched_cfs_bandwidth_slice_us", "3000") != 0) {
        return -1;
      }
    }

    if (scheduler_check()) {
      if (sysctl_kernel_write("sched_bore", "1") != 0) {
        return -1;
      }
      /* Linux 6.13 - 7.x+ EEVDF-BORE uses sched_burst_penalty_offset (0-64,
       * default 24) */
      if (access(PROC_KERNEL "sched_burst_penalty_offset", F_OK) == 0) {
        if (sysctl_kernel_write("sched_burst_penalty_offset", "28") != 0) {
          return -1;
        }
      } else if (access(PROC_KERNEL "sched_bit_shift", F_OK) == 0) {
        if (sysctl_kernel_write("sched_bit_shift", "14") != 0) {
          return -1;
        }
      }
    }
  } else {
    if (access(PROC_KERNEL "sched_cfs_bandwidth_slice_us", F_OK) == 0) {
      if (sysctl_kernel_write("sched_cfs_bandwidth_slice_us", "5000") != 0) {
        return -1;
      }
    }

    if (scheduler_check()) {
      if (sysctl_kernel_write("sched_bore", "1") != 0) {
        return -1;
      }
      if (access(PROC_KERNEL "sched_burst_penalty_offset", F_OK) == 0) {
        if (sysctl_kernel_write("sched_burst_penalty_offset", "24") != 0) {
          return -1;
        }
      } else if (access(PROC_KERNEL "sched_bit_shift", F_OK) == 0) {
        if (sysctl_kernel_write("sched_bit_shift", "12") != 0) {
          return -1;
        }
      }
    }
  }

  return 0;
}

void scheduler_reapply_saved_bore(int sched_bore, int sched_bit_shift,
                                  int sched_burst_fork, int sched_slice_us) {
  if (status_sched_ext_bypass_bore())
    return;

  char val[32];
  if (sched_slice_us > 0 &&
      access(PROC_KERNEL "sched_cfs_bandwidth_slice_us", F_OK) == 0) {
    printf_sn(val, sizeof(val), "%d", sched_slice_us);
    (void)sysctl_kernel_write("sched_cfs_bandwidth_slice_us", val);
  }
  if (scheduler_check()) {
    (void)sysctl_kernel_write("sched_bore", sched_bore ? "1" : "0");
    if (sched_bit_shift >= 0) {
      printf_sn(val, sizeof(val), "%d", sched_bit_shift);
      if (access(PROC_KERNEL "sched_burst_penalty_offset", F_OK) == 0)
        (void)sysctl_kernel_write("sched_burst_penalty_offset", val);
      else if (access(PROC_KERNEL "sched_bit_shift", F_OK) == 0)
        (void)sysctl_kernel_write("sched_bit_shift", val);
    }
    if (sched_burst_fork >= 0) {
      printf_sn(val, sizeof(val), "%d", sched_burst_fork);
      if (access(PROC_KERNEL "sched_burst_inherit_type", F_OK) == 0)
        (void)sysctl_kernel_write("sched_burst_inherit_type", val);
      else if (access(PROC_KERNEL "sched_burst_fork_at_init", F_OK) == 0)
        (void)sysctl_kernel_write("sched_burst_fork_at_init", val);
    }
  }
}

int cli_scheduler_gaming(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
#ifdef CLI_BUILD
  int res = socket_send("SCHEDULER gaming", NULL, 0);
#else
  int res = scheduler_set(SCHED_GAMING);
#endif
  if (res == 0) {
    printf_step("${ALRIGHT} Scheduler: ${COLOR_CYAN}GAMING${COLOR_RESET} "
                "profile applied.");
  } else {
    printf_step("${WARN} Scheduler: Failed to apply GAMING profile.");
  }
  return res;
}

int cli_scheduler_balanced(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
#ifdef CLI_BUILD
  int res = socket_send("SCHEDULER balanced", NULL, 0);
#else
  int res = scheduler_set(SCHED_BALANCED);
#endif
  if (res == 0) {
    printf_step("${ALRIGHT} Scheduler: ${COLOR_CYAN}BALANCED${COLOR_RESET} "
                "profile applied.");
  } else {
    printf_step("${WARN} Scheduler: Failed to apply BALANCED profile.");
  }
  return res;
}

int cli_scheduler_aspm(int argc, char *argv[]) {
  if (argc != 3)
    return ERR_SYNTAX;
  char payload[96];
  printf_sn(payload, sizeof(payload), "SET_ASPM %s", argv[2]);
  return socket_send(payload, NULL, 0);
}

int cli_scheduler_dma_latency(int argc, char *argv[]) {
  if (argc != 3)
    return ERR_SYNTAX;
  char payload[96];
  printf_sn(payload, sizeof(payload), "SET_DMA_LATENCY %s", argv[2]);
  return socket_send(payload, NULL, 0);
}
