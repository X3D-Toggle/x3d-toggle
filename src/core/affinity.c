/* Universal Affinity Protocols for the X3D Toggle Project
 *
 * `affinity.c`
 *
 * Implements high-level process isolation protocols using Cgroups V2.
 * Handles migration between ephemeral core-sets for CCD alignment.
 */

#include "ccd.h"
#include "error.h"
#include "libc.h"
#include "affinity.h"
#include "sysfs.h"
#include "xui.h"

#ifndef SYS_SCHED_SETAFFINITY
#define SYS_SCHED_SETAFFINITY 203
#endif

#ifndef CGROUP_ROOT
#define CGROUP_ROOT "/sys/fs/cgroup/x3d-toggle"
#endif

static int cgroup_write_raw(const char *rel_path, const char *val) {
  char path[512];
  printf_sn(path, sizeof(path), "%s/%s", CGROUP_ROOT, rel_path);
  int fd = open(path, O_WRONLY);
  if (fd < 0)
    return ERR_CGROUP;
  ssize_t n = write(fd, val, strlen(val));
  close(fd);
  return (n > 0) ? ERR_SUCCESS : ERR_CGROUP;
}

int affinity_set(pid_t pid, size_t size, const void *mask) {
  long ret;
  __asm__ volatile("syscall"
                   : "=a"(ret)
                   : "a"(SYS_SCHED_SETAFFINITY), "D"(pid), "S"(size), "d"(mask)
                   : "rcx", "r11", "memory");
  if (ret < 0 && ret > -4096) {
    errno = -(int)ret;
    return -1;
  }
  return (int)ret;
}

int affinity_get_topology(char *cache, char *freq, size_t size) {
  int ccd1_start = 0;
  int total_cores = 0;
  if (ccd(cache, &ccd1_start, &total_cores) != ERR_SUCCESS)
    return -1;
  if (ccd_freq_mask(freq, size) != ERR_SUCCESS)
    return -1;
  return 0;
}
int affinity_init(void) {
  /* 1. Partitions are created by systemd ExecStartPre */
  if (mkdir(CGROUP_ROOT "/cache", 0755) < 0 && errno != 17) {
    return ERR_CGROUP;
  }
  if (mkdir(CGROUP_ROOT "/frequency", 0755) < 0 && errno != 17) {
    return ERR_CGROUP;
  }

  /* 2. Assign Default Cores using L3/SMT-aware Framework Discovery */
  char cache_mask[128] = {0};
  char freq_mask[128] = {0};
  int ccd1_start = 0;
  int total_cores = 0;

  if (ccd(cache_mask, &ccd1_start, &total_cores) == ERR_SUCCESS &&
      ccd_freq_mask(freq_mask, sizeof(freq_mask)) == ERR_SUCCESS) {
    cgroup_write_raw("cache/cpuset.cpus", cache_mask);
    cgroup_write_raw("frequency/cpuset.cpus", freq_mask);
  }

  cgroup_write_raw("cache/cpuset.mems", "0");
  cgroup_write_raw("frequency/cpuset.mems", "0");

  return ERR_SUCCESS;
}

static int cgroup_write_pid(const char *partition, pid_t pid) {
  char path[256];
  printf_sn(path, sizeof(path), "%s/%s/cgroup.procs", CGROUP_ROOT, partition);

  int fd = open(path, O_WRONLY);
  if (fd < 0)
    return ERR_CGROUP;

  char pid_str[16];
  int len = printf_sn(pid_str, sizeof(pid_str), "%d", pid);

  ssize_t n = write(fd, pid_str, len);
  close(fd);

  return (n > 0) ? ERR_SUCCESS : ERR_CGROUP;
}

int affinity_default(pid_t pid) { return cgroup_write_pid("", pid); }

int affinity_auto(pid_t pid) {
  const char path[] = "/sys/fs/cgroup/cgroup.procs";
  int fd = open(path, O_WRONLY);
  if (fd < 0)
    return ERR_CGROUP;

  char pid_str[16];
  int len = printf_sn(pid_str, sizeof(pid_str), "%d", pid);
  ssize_t n = write(fd, pid_str, len);
  close(fd);

  return (n > 0) ? ERR_SUCCESS : ERR_CGROUP;
}

int affinity_dual(pid_t pid) { return affinity_default(pid); }

int affinity_swap(pid_t pid) { return cgroup_write_pid("frequency", pid); }

int affinity_partition(pid_t pid, int partition) {
  switch (partition) {
  case 1:
    return cgroup_write_pid("cache", pid);
  case 2:
    return cgroup_write_pid("frequency", pid);
  default:
    return affinity_default(pid);
  }
}

int affinity_set_masks(const char *cache, const char *freq) {
  if (!cache || !freq)
    return ERR_INVALID_ARGS;
  char cache_mask[128] = {0};
  char freq_mask[128] = {0};
  if (strcmp(cache, "none") == 0 || strcmp(freq, "none") == 0) {
    int ccd1_start = 0, total_cores = 0;
    if (ccd(cache_mask, &ccd1_start, &total_cores) == ERR_SUCCESS &&
        ccd_freq_mask(freq_mask, sizeof(freq_mask)) == ERR_SUCCESS) {
      cache = cache_mask;
      freq = freq_mask;
    } else {
      return ERR_CGROUP;
    }
  }

  char cache_path[256] = CGROUP_ROOT "/cache/cpuset.cpus";
  char freq_path[256] = CGROUP_ROOT "/frequency/cpuset.cpus";
  char previous_cache[128] = {0};
  char previous_freq[128] = {0};
  if (sysctl_read(cache_path, previous_cache, sizeof(previous_cache)) != 0 ||
      sysctl_read(freq_path, previous_freq, sizeof(previous_freq)) != 0)
    return ERR_CGROUP;
  if (sysctl_write(cache_path, cache) != 0)
    return ERR_CGROUP;
  char verified[128] = {0};
  if (sysctl_read(cache_path, verified, sizeof(verified)) != 0 ||
      strcmp(verified, cache) != 0) {
    (void)sysctl_write(cache_path, previous_cache);
    return ERR_CGROUP;
  }
  if (sysctl_write(freq_path, freq) != 0 ||
      sysctl_read(freq_path, verified, sizeof(verified)) != 0 ||
      strcmp(verified, freq) != 0) {
    int rollback_freq = sysctl_write(freq_path, previous_freq);
    int rollback_cache = sysctl_write(cache_path, previous_cache);
    return (rollback_freq == 0 && rollback_cache == 0) ? ERR_CGROUP
                                                        : ERR_UNCERTAIN;
  }
  return ERR_SUCCESS;
}

/* end of AFFINITY.C */
