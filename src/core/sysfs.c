/* Kernel tunable and scheduling helpers for the X3D Toggle Project. */

#ifdef X3D_SYSFS_PROBE
#include "libc.h"
#include "xui.h"
#include <glob.h>
#include <limits.h>

#define SYSFS_PATTERN1 "/sys/bus/platform/drivers/amd_x3d_vcache/*/amd_x3d_mode"
#define SYSFS_PATTERN2 "/sys/devices/platform/AMDI*/amd_x3d_mode"

static void debug_sysfs(const char *pattern) {
  glob_t glob_result;
  int ret;
  char buf[PATH_MAX];
  printf_sn(buf, sizeof(buf), "Globbing pattern: %s\n", pattern);
  write(1, buf, strlen(buf));

  ret = glob(pattern, 0, NULL, &glob_result);
  if (ret != 0) {
    printf_sn(buf, sizeof(buf), "glob() ret=%d\n", ret);
    write(1, buf, strlen(buf));
    return;
  }

  printf_sn(buf, sizeof(buf), "glob() ret=%d, count=%zu\n", ret,
            glob_result.gl_pathc);
  write(1, buf, strlen(buf));

  for (size_t i = 0; i < glob_result.gl_pathc; ++i) {
    printf_sn(buf, sizeof(buf), "  found: %s\n", glob_result.gl_pathv[i]);
    write(1, buf, strlen(buf));
  }
  globfree(&glob_result);
}

int main(void) {
  debug_sysfs(SYSFS_PATTERN1);
  debug_sysfs(SYSFS_PATTERN2);
  return 0;
}
#else
#include "libc.h"
#include "sysfs.h"

void udelay(unsigned int usec) {
  struct timespec ts;
  ts.tv_sec = (time_t)(usec / 1000000U);
  ts.tv_nsec = (long)(usec % 1000000U) * 1000L;
  nanosleep(&ts, NULL);
}

int sysctl_read(const char *path, char *buf, size_t size) {
  int fd = open(path, O_RDONLY);
  if (fd < 0)
    return -1;
  ssize_t n = read(fd, buf, size - 1);
  close(fd);
  if (n < 0)
    return -1;
  buf[n] = '\0';
  while (n > 0 &&
         (buf[n - 1] == '\n' || buf[n - 1] == '\r' || buf[n - 1] == ' ')) {
    buf[--n] = '\0';
  }
  return 0;
}

int sysctl_write(const char *path, const char *val) {
  int fd = open(path, O_WRONLY);
  if (fd < 0)
    return -1;
  size_t len = strlen(val);
  ssize_t n = write(fd, val, len);
  close(fd);
  return (n == (ssize_t)len) ? 0 : -1;
}

void priority(int enable) {
  const char *targets[] = {
      "/sys/bus/platform/drivers/amd_x3d_vcache/AMDI0101:00/amd_x3d_mode",
      "/sys/devices/platform/AMDI0101:00/amd_x3d_mode",
      "/sys/bus/platform/devices/AMDI0101:00/amd_x3d_mode",
      "/sys/class/amd_x3d/vcache_mode",
      "/sys/bus/pci/drivers/amd_x3d_vcache/vcache_mode"};

  const char *mode = enable ? "cache" : "frequency";
  size_t len = strlen(mode);

  for (size_t i = 0; i < sizeof(targets) / sizeof(targets[0]); i++) {
    int fd = open(targets[i], O_WRONLY);
    if (fd >= 0) {
      write(fd, mode, len);
      close(fd);
      return;
    }
  }
}
#endif
