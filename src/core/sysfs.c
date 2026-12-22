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
#include "xui.h"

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

static int sysfs_is_driver_ctrl_entry(const char *name) {
  return name[0] == '.' || strcmp(name, "bind") == 0 ||
         strcmp(name, "unbind") == 0 || strcmp(name, "uevent") == 0 ||
         strcmp(name, "module") == 0;
}

static int sysfs_scan_mode_dir(const char *base_dir, const char *prefix,
                               char *out, size_t out_sz) {
  size_t prefix_len = prefix ? strlen(prefix) : 0;
#if defined(GUI_BUILD) || defined(SYSTEM_LIBC_BUILD)
  DIR *dir = opendir(base_dir);
  if (!dir)
    return 0;
  struct dirent *d;
  while ((d = readdir(dir)) != NULL) {
    const char *name = d->d_name;
    if (sysfs_is_driver_ctrl_entry(name))
      continue;
    if (prefix_len > 0 && strncmp(name, prefix, prefix_len) != 0)
      continue;
    char candidate[256];
    printf_sn(candidate, sizeof(candidate), "%s/%s/amd_x3d_mode", base_dir,
              name);
    if (access(candidate, W_OK) == 0) {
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
      if (!sysfs_is_driver_ctrl_entry(name) &&
          (prefix_len == 0 || strncmp(name, prefix, prefix_len) == 0)) {
        char candidate[256];
        printf_sn(candidate, sizeof(candidate), "%s/%s/amd_x3d_mode", base_dir,
                  name);
        if (access(candidate, W_OK) == 0) {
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

void priority(int enable) {
  static char s_target[256] = "";
  static int s_probed = 0;

  if (!s_probed) {
    s_probed = 1;
    if (!sysfs_scan_mode_dir("/sys/bus/platform/drivers/amd_x3d_vcache", NULL,
                             s_target, sizeof(s_target)) &&
        !sysfs_scan_mode_dir("/sys/devices/platform", "AMDI", s_target,
                             sizeof(s_target))) {
      static const char *const legacy_targets[] = {
          "/sys/class/amd_x3d/vcache_mode",
          "/sys/bus/pci/drivers/amd_x3d_vcache/vcache_mode"};
      for (size_t i = 0;
           i < sizeof(legacy_targets) / sizeof(legacy_targets[0]); i++) {
        if (access(legacy_targets[i], W_OK) == 0) {
          printf_sn(s_target, sizeof(s_target), "%s", legacy_targets[i]);
          break;
        }
      }
    }
  }

  if (!s_target[0])
    return;

  const char *mode = enable ? "cache" : "frequency";
  int fd = open(s_target, O_WRONLY | O_CLOEXEC);
  if (fd >= 0) {
    ssize_t n = write(fd, mode, strlen(mode));
    (void)n;
    close(fd);
  }
}
#endif
