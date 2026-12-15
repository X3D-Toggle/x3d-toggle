/* Configurable Optimizations - CPU Scheduler
 * `scheduler.c`
 * Implements performance profiles and BORE scheduler tuning.
 * Standardizes sysctl writes for heterogeneous architecture optimizations.
 */

#include "scheduler.h"
#include "xui.h"
#include "libc.h"
#include "ipc.h"

#define PROC_KERNEL "/proc/sys/kernel/"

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

int scheduler_set(sched_t mode) {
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
