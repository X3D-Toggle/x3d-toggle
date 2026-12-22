/* Status reporting model for the X3D Toggle Project
 * `status.c`
 * Parses and passes relevant indicators for topology and modes to frontend
 */

#include "status.h"
#include "ccd.h"
#include "ipc.h"
#include "libc.h"
#include "modes.h"
#include "xui.h"

#ifndef CCD1_START
#define CCD1_START 8
#endif

void stats(CPUStats *st) {
  int fd = open("/proc/stat", O_RDONLY);
  if (fd < 0)
    return;
  char buf[256];
  ssize_t n = read(fd, buf, sizeof(buf) - 1);
  close(fd);
  if (n <= 0)
    return;
  buf[n] = '\0';
  char *p = strchr(buf, ' ');
  if (!p)
    return;
  st->user = strtoull(p, &p, 10);
  st->nice = strtoull(p, &p, 10);
  st->system = strtoull(p, &p, 10);
  st->idle = strtoull(p, &p, 10);
  st->iowait = strtoull(p, &p, 10);
  st->irq = strtoull(p, &p, 10);
  st->softirq = strtoull(p, &p, 10);
}

double status_cpu(const CPUStats *prev, const CPUStats *curr) {
  unsigned long long p_idle = prev->idle + prev->iowait;
  unsigned long long c_idle = curr->idle + curr->iowait;
  unsigned long long p_non_idle =
      prev->user + prev->nice + prev->system + prev->irq + prev->softirq;
  unsigned long long c_non_idle =
      curr->user + curr->nice + curr->system + curr->irq + curr->softirq;
  unsigned long long p_total = p_idle + p_non_idle;
  unsigned long long c_total = c_idle + c_non_idle;
  unsigned long long diff_total = c_total - p_total;
  unsigned long long diff_idle = c_idle - p_idle;
  if (diff_total == 0)
    return 0.0;
  return 100.0 * (double)(diff_total - diff_idle) / (double)diff_total;
}

static void status_sysfs(const char *path, char *out, size_t max_len) {
  int fd = open(path, O_RDONLY);
  if (fd < 0) {
    printf_sn(out, max_len, "N/A");
    return;
  }
  ssize_t n = read(fd, out, max_len - 1);
  if (n > 0) {
    out[n] = '\0';
    for (int i = 0; i < n; i++)
      if (out[i] == '\n' || out[i] == '\r')
        out[i] = '\0';
  } else {
    printf_sn(out, max_len, "N/A");
  }
  close(fd);
}

static void status_upper(char *str) {
  for (int idx = 0; str[idx]; idx++) {
    str[idx] = (char)toupper((unsigned char)str[idx]);
  }
}

static int status_read_line(const char *path, char *out, size_t out_size) {
  if (!path || !out || out_size < 2)
    return 0;
  out[0] = '\0';
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return 0;
  ssize_t count = read(fd, out, out_size - 1);
  close(fd);
  if (count <= 0)
    return 0;
  out[count] = '\0';
  for (ssize_t index = 0; index < count; index++) {
    if (out[index] == '\n' || out[index] == '\r') {
      out[index] = '\0';
      break;
    }
  }
  return 1;
}

static long long status_now_ms(void) {
  struct timespec now = {0, 0};
  if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    return 0;
  return ((long long)now.tv_sec * 1000LL) +
         ((long long)now.tv_nsec / 1000000LL);
}

static int status_read_mhz(double *average, double *peak) {
  if (!average || !peak)
    return 0;
  static int s_cpufreq_state = 0; /* 0 = unprobed, 1 = ok, -1 = absent */
  if (s_cpufreq_state < 0)
    return 0;

  static const char *const k_cpu0_freq =
      "/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq";
  static char s_ccd1_freq[96] = "";
  static int s_ccd1_state = 0;

  double sum = 0.0;
  double high = 0.0;
  size_t samples = 0;
  char buf[32] = "";

  if (status_read_line(k_cpu0_freq, buf, sizeof(buf))) {
    char *end = NULL;
    long khz = strtol(buf, &end, 10);
    if (end && end != buf && khz > 0) {
      double mhz = (double)khz / 1000.0;
      sum += mhz;
      high = mhz;
      samples++;
      s_cpufreq_state = 1;
    }
  } else if (s_cpufreq_state == 0) {
    s_cpufreq_state = -1;
    return 0;
  }

  if (CCD_COUNT >= 2 && CCD1_START > 0 && s_ccd1_state >= 0) {
    if (!s_ccd1_freq[0]) {
      printf_sn(s_ccd1_freq, sizeof(s_ccd1_freq),
                "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq",
                CCD1_START);
    }
    if (status_read_line(s_ccd1_freq, buf, sizeof(buf))) {
      char *end = NULL;
      long khz = strtol(buf, &end, 10);
      if (end && end != buf && khz > 0) {
        double mhz = (double)khz / 1000.0;
        sum += mhz;
        if (mhz > high)
          high = mhz;
        samples++;
        s_ccd1_state = 1;
      }
    } else if (s_ccd1_state == 0) {
      s_ccd1_state = -1;
    }
  }

  if (samples == 0)
    return 0;
  *average = sum / (double)samples;
  *peak = high;
  return 1;
}

static char s_status_temp_path[256] = "";
static int s_status_temp_probed = 0;

static int status_check_temp_hwmon(const char *hname) {
  if (!hname || strncmp(hname, "hwmon", 5) != 0)
    return 0;
  char path[256];
  char name[64] = "";
  printf_sn(path, sizeof(path), "/sys/class/hwmon/%s/name", hname);
  if (!status_read_line(path, name, sizeof(name)))
    return 0;
  if (strstr(name, "k10temp") == NULL &&
      strstr(name, "zenpower") == NULL &&
      strstr(name, "zenergy") == NULL &&
      strstr(name, "coretemp") == NULL)
    return 0;
  printf_sn(s_status_temp_path, sizeof(s_status_temp_path),
            "/sys/class/hwmon/%s/temp1_input", hname);
  if (access(s_status_temp_path, R_OK) == 0)
    return 1;
  s_status_temp_path[0] = '\0';
  return 0;
}

static void status_probe_temp_path_once(void) {
  if (s_status_temp_probed)
    return;
  s_status_temp_probed = 1;
  s_status_temp_path[0] = '\0';

#if defined(GUI_BUILD) || defined(SYSTEM_LIBC_BUILD)
  DIR *d = opendir("/sys/class/hwmon");
  if (d) {
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
      if (status_check_temp_hwmon(de->d_name))
        break;
    }
    closedir(d);
  }
#else
  int dfd = open("/sys/class/hwmon", O_RDONLY | O_CLOEXEC);
  if (dfd >= 0) {
    char dbuf[4096];
    int nread;
    int found = 0;
    while (!found &&
           (nread = getdents64((unsigned int)dfd,
                               (struct linux_dirent64 *)dbuf,
                               sizeof(dbuf))) > 0) {
      for (int bpos = 0; bpos < nread && !found;) {
        struct linux_dirent64 *de = (struct linux_dirent64 *)(dbuf + bpos);
        if (status_check_temp_hwmon(de->d_name))
          found = 1;
        bpos += de->d_reclen;
      }
    }
    close(dfd);
  }
#endif
}

static int status_cpu_temperature(double *temperature, long long now_ms) {
  (void)now_ms;
  if (!temperature)
    return 0;
  status_probe_temp_path_once();
  if (!s_status_temp_path[0])
    return 0;

  char value[64] = "";
  if (!status_read_line(s_status_temp_path, value, sizeof(value)))
    return 0;
  char *end = NULL;
  long millidegrees = strtol(value, &end, 10);
  if (!end || end == value || millidegrees <= 0 ||
      millidegrees >= 200000)
    return 0;
  *temperature = (double)millidegrees / 1000.0;
  return 1;
}

int status_cpu_snapshot(double load_percent, cpuSTATUS *out) {
  if (!out || load_percent < 0.0 || load_percent > 100.0)
    return ERR_INVALID_ARGS;

  static char cached_clocks[96] = "N/A";
  static char cached_temperature[64] = "N/A";
  static long long cached_at = -1;
  struct timespec now = {0};
  long long now_ms = 0;
  if (clock_gettime(CLOCK_MONOTONIC, &now) == 0)
    now_ms = ((long long)now.tv_sec * 1000LL) +
             ((long long)now.tv_nsec / 1000000LL);

  if (cached_at < 0 || now_ms < cached_at || now_ms - cached_at >= 500) {
    double average = 0.0;
    double peak = 0.0;
    if (status_read_mhz(&average, &peak))
      printf_sn(cached_clocks, sizeof(cached_clocks),
                "%.0f / %.0f MHz", average, peak);
    else
      printf_sn(cached_clocks, sizeof(cached_clocks), "N/A");

    double temperature = 0.0;
    if (status_cpu_temperature(&temperature, now_ms))
      printf_sn(cached_temperature, sizeof(cached_temperature),
                "%.1f C", temperature);
    else
      printf_sn(cached_temperature, sizeof(cached_temperature), "N/A");
    cached_at = now_ms;
  }

  printf_sn(out->load, sizeof(out->load), "%.1f %%", load_percent);
  printf_sn(out->clocks, sizeof(out->clocks), "%s", cached_clocks);
  printf_sn(out->temperature, sizeof(out->temperature), "%s",
            cached_temperature);
  return ERR_SUCCESS;
}

static int status_cgroup_procs_nonempty(const char *path) {
  if (!path || !path[0])
    return -1;
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return -1;
  char buf[64];
  ssize_t n = read(fd, buf, sizeof(buf) - 1);
  close(fd);
  if (n <= 0)
    return 0;
  for (ssize_t i = 0; i < n; i++) {
    if (buf[i] >= '0' && buf[i] <= '9')
      return 1;
  }
  return 0;
}

static int status_detect_gamemoded_cgroup(uid_t *uid_out, long long now_ms) {
  static int s_user_slice_state = 0; /* 0 = unprobed, 1 = exists, -1 = absent */
  static uid_t s_uids[16];
  static size_t s_uid_count = 0;
  static long long s_uid_scan_ms = -1;
  static struct timespec s_user_slice_mtim = {0, 0};
  static int s_have_mtim = 0;

  if (s_user_slice_state < 0)
    return -1;

  if (s_uid_scan_ms < 0 || now_ms < s_uid_scan_ms ||
      (now_ms - s_uid_scan_ms) >= 5000LL) {
    struct stat st;
    if (stat("/sys/fs/cgroup/user.slice", &st) != 0) {
      s_user_slice_state = -1;
      return -1;
    }
    s_user_slice_state = 1;
    s_uid_scan_ms = now_ms;

    if (!s_have_mtim || st.st_mtim.tv_sec != s_user_slice_mtim.tv_sec ||
        st.st_mtim.tv_nsec != s_user_slice_mtim.tv_nsec) {
      s_user_slice_mtim = st.st_mtim;
      s_have_mtim = 1;
      s_uid_count = 0;
#if defined(GUI_BUILD) || defined(SYSTEM_LIBC_BUILD)
      DIR *dir = opendir("/sys/fs/cgroup/user.slice");
      if (dir) {
        struct dirent *d;
        while ((d = readdir(dir)) != NULL && s_uid_count < 16) {
          const char *name = d->d_name;
          if (strncmp(name, "user-", 5) == 0) {
            const char *num = name + 5;
            char *end = NULL;
            unsigned long long uid = strtoull(num, &end, 10);
            if (end && end > num && strcmp(end, ".slice") == 0) {
              s_uids[s_uid_count++] = (uid_t)uid;
            }
          }
        }
        closedir(dir);
      }
#else
      int dfd = open("/sys/fs/cgroup/user.slice", O_RDONLY | O_CLOEXEC);
      if (dfd >= 0) {
        char buf[4096];
        int nread;
        while ((nread = getdents64((unsigned int)dfd,
                                   (struct linux_dirent64 *)buf,
                                   sizeof(buf))) > 0) {
          for (int bpos = 0; bpos < nread;) {
            struct linux_dirent64 *d = (struct linux_dirent64 *)(buf + bpos);
            const char *name = d->d_name;
            if (strncmp(name, "user-", 5) == 0 && s_uid_count < 16) {
              const char *num = name + 5;
              char *end = NULL;
              unsigned long long uid = strtoull(num, &end, 10);
              if (end && end > num && strcmp(end, ".slice") == 0) {
                s_uids[s_uid_count++] = (uid_t)uid;
              }
            }
            bpos += d->d_reclen;
          }
        }
        close(dfd);
      }
#endif
    }
  }

  for (size_t i = 0; i < s_uid_count; i++) {
    char path[256];
    printf_sn(path, sizeof(path),
              "/sys/fs/cgroup/user.slice/user-%llu.slice/"
              "user@%llu.service/app.slice/gamemoded.service/cgroup.procs",
              (unsigned long long)s_uids[i], (unsigned long long)s_uids[i]);
    if (status_cgroup_procs_nonempty(path) == 1) {
      if (uid_out)
        *uid_out = s_uids[i];
      return 1;
    }
  }
  /* Cgroup v2 user.slice exists and gamemoded.service has no active procs. */
  return 0;
}

static void status_proc_scan_conflicts(int need_irqbal, int need_ananicy,
                                       int need_gamemode, int *irqbal_out,
                                       int *ananicy_out, int *gamemode_out,
                                       uid_t *gamemode_uid_out) {
  if (!need_irqbal && !need_ananicy && !need_gamemode)
    return;
  int dfd = open("/proc", O_RDONLY | O_CLOEXEC);
  if (dfd < 0)
    return;
  char buf[4096];
  int nread;
  while ((nread = getdents64((unsigned int)dfd, (struct linux_dirent64 *)buf,
                             sizeof(buf))) > 0) {
    for (int bpos = 0; bpos < nread;) {
      struct linux_dirent64 *d = (struct linux_dirent64 *)(buf + bpos);
      if (d->d_name[0] >= '0' && d->d_name[0] <= '9') {
        char path[96];
        char comm[64];
        printf_sn(path, sizeof(path), "/proc/%s/comm", d->d_name);
        int cfd = open(path, O_RDONLY | O_CLOEXEC);
        if (cfd >= 0) {
          ssize_t n = read(cfd, comm, sizeof(comm) - 1);
          if (n > 0) {
            comm[n] = '\0';
            for (ssize_t i = 0; i < n; i++) {
              if (comm[i] == '\n' || comm[i] == '\r') {
                comm[i] = '\0';
                break;
              }
            }
            if (need_irqbal && !*irqbal_out &&
                strcmp(comm, "irqbalance") == 0) {
              *irqbal_out = 1;
            } else if (need_ananicy && !*ananicy_out &&
                       strcmp(comm, "ananicy-cpp") == 0) {
              *ananicy_out = 1;
            } else if (need_gamemode && !*gamemode_out &&
                       strcmp(comm, "gamemoded") == 0) {
              *gamemode_out = 1;
              if (gamemode_uid_out) {
                struct stat st_info;
                if (fstat(cfd, &st_info) == 0)
                  *gamemode_uid_out = st_info.st_uid;
              }
            }
          }
          close(cfd);
        }
      }
      if ((!need_irqbal || *irqbal_out) &&
          (!need_ananicy || *ananicy_out) &&
          (!need_gamemode || *gamemode_out)) {
        close(dfd);
        return;
      }
      bpos += d->d_reclen;
    }
  }
  close(dfd);
}

static char *status_trim(char *s) {
  while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')
    s++;
  size_t len = strlen(s);
  while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' ||
                     s[len - 1] == '\r' || s[len - 1] == '\n')) {
    s[--len] = '\0';
  }
  return s;
}

int status_parse_gamemode_renice_file(const char *path, int *found_out,
                                      int *renice_out) {
  if (!path || !path[0])
    return 0;
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return 0;
  char buf[16384];
  size_t used = 0;
  while (used + 1 < sizeof(buf)) {
    ssize_t n = read(fd, buf + used, sizeof(buf) - used - 1);
    if (n <= 0)
      break;
    used += (size_t)n;
  }
  close(fd);
  if (used == 0)
    return 1;
  buf[used] = '\0';

  int in_target_section = 0;
  char *line = buf;
  while (line && *line) {
    char *next = strchr(line, '\n');
    if (next)
      *next = '\0';

    for (char *c = line; *c; c++) {
      if (*c == ';' || *c == '#') {
        *c = '\0';
        break;
      }
    }
    char *trimmed = status_trim(line);
    if (trimmed[0] == '[') {
      char *close = strchr(trimmed + 1, ']');
      if (close) {
        *close = '\0';
        char *sec = status_trim(trimmed + 1);
        in_target_section =
            (strcasecmp(sec, "general") == 0 || strcasecmp(sec, "cpu") == 0);
      } else {
        in_target_section = 0;
      }
    } else if (in_target_section && trimmed[0] != '\0') {
      char *eq = strchr(trimmed, '=');
      if (eq) {
        *eq = '\0';
        char *key = status_trim(trimmed);
        char *val = status_trim(eq + 1);
        if (strcasecmp(key, "renice") == 0 && val[0] != '\0') {
          char *end = NULL;
          long parsed = strtol(val, &end, 10);
          if (end && end != val && *end == '\0') {
            if (renice_out)
              *renice_out = (int)parsed;
            if (found_out)
              *found_out = 1;
          }
        }
      }
    }
    line = next ? next + 1 : NULL;
  }
  return 1;
}

typedef struct {
  int valid;
  uid_t uid;
  char home[PATH_MAX];
} PasswdHomeEntry;

static int status_lookup_home_for_uid(uid_t uid, char *out, size_t out_size) {
  if (!out || out_size < 2)
    return 0;
  out[0] = '\0';
  if (uid == geteuid()) {
    const char *home = getenv("HOME");
    if (home && home[0]) {
      printf_sn(out, out_size, "%s", home);
      return 1;
    }
  }

  static int s_pw_stat_valid = 0;
  static struct timespec s_pw_mtim = {0, 0};
  static PasswdHomeEntry s_pw_cache[16];
  static size_t s_pw_count = 0;

  struct stat pw_st;
  if (stat("/etc/passwd", &pw_st) != 0)
    return 0;

  if (s_pw_stat_valid &&
      pw_st.st_mtim.tv_sec == s_pw_mtim.tv_sec &&
      pw_st.st_mtim.tv_nsec == s_pw_mtim.tv_nsec) {
    for (size_t i = 0; i < s_pw_count; i++) {
      if (s_pw_cache[i].valid && s_pw_cache[i].uid == uid) {
        if (!s_pw_cache[i].home[0])
          return 0;
        printf_sn(out, out_size, "%s", s_pw_cache[i].home);
        return 1;
      }
    }
  } else {
    s_pw_stat_valid = 1;
    s_pw_mtim = pw_st.st_mtim;
    s_pw_count = 0;
    memset(s_pw_cache, 0, sizeof(s_pw_cache));
  }

  int fd = open("/etc/passwd", O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return 0;
  char buf[32768];
  size_t used = 0;
  while (used + 1 < sizeof(buf)) {
    ssize_t n = read(fd, buf + used, sizeof(buf) - used - 1);
    if (n <= 0)
      break;
    used += (size_t)n;
  }
  close(fd);
  if (used == 0)
    return 0;
  buf[used] = '\0';

  int found = 0;
  char resolved[PATH_MAX] = "";
  char *line = buf;
  while (line && *line) {
    char *next = strchr(line, '\n');
    if (next)
      *next = '\0';
    /* name:pw:uid:gid:gecos:home:shell */
    char *f1 = strchr(line, ':');
    char *f2 = f1 ? strchr(f1 + 1, ':') : NULL;
    char *f3 = f2 ? strchr(f2 + 1, ':') : NULL;
    char *f4 = f3 ? strchr(f3 + 1, ':') : NULL;
    char *f5 = f4 ? strchr(f4 + 1, ':') : NULL;
    char *f6 = f5 ? strchr(f5 + 1, ':') : NULL;
    if (f2 && f3 && f5 && f6) {
      char *end = NULL;
      unsigned long long entry_uid = strtoull(f2 + 1, &end, 10);
      if (end && end == f3 && (uid_t)entry_uid == uid) {
        size_t hlen = (size_t)(f6 - (f5 + 1));
        if (hlen > 0 && hlen < sizeof(resolved)) {
          memcpy(resolved, f5 + 1, hlen);
          resolved[hlen] = '\0';
          found = 1;
          break;
        }
      }
    }
    line = next ? next + 1 : NULL;
  }

  if (s_pw_count < 16) {
    s_pw_cache[s_pw_count].valid = 1;
    s_pw_cache[s_pw_count].uid = uid;
    printf_sn(s_pw_cache[s_pw_count].home, sizeof(s_pw_cache[s_pw_count].home),
              "%s", resolved);
    s_pw_count++;
  }
  if (found) {
    printf_sn(out, out_size, "%s", resolved);
    return 1;
  }
  return 0;
}

typedef struct {
  int initialized;
  int exists;
  int found_renice;
  int renice_val;
  struct timespec mtim;
  long long checked_ms;
  char path[PATH_MAX];
} GamemodeIniCache;

static void status_parse_gamemode_ini_cached(GamemodeIniCache *cache,
                                             const char *path,
                                             long long now_ms, int *found_out,
                                             int *renice_out) {
  if (!cache || !path || !path[0])
    return;
  if (cache->initialized && strcmp(cache->path, path) == 0) {
    if (!cache->exists && now_ms >= cache->checked_ms &&
        (now_ms - cache->checked_ms) < 5000LL) {
      return;
    }
    struct stat st;
    if (stat(path, &st) == 0) {
      if (cache->exists &&
          st.st_mtim.tv_sec == cache->mtim.tv_sec &&
          st.st_mtim.tv_nsec == cache->mtim.tv_nsec) {
        if (cache->found_renice) {
          if (found_out)
            *found_out = 1;
          if (renice_out)
            *renice_out = cache->renice_val;
        }
        return;
      }
      cache->exists = 1;
      cache->mtim = st.st_mtim;
      cache->found_renice = 0;
      cache->renice_val = 0;
      (void)status_parse_gamemode_renice_file(path, &cache->found_renice,
                                              &cache->renice_val);
      cache->checked_ms = now_ms;
      if (cache->found_renice) {
        if (found_out)
          *found_out = 1;
        if (renice_out)
          *renice_out = cache->renice_val;
      }
      return;
    }
    cache->exists = 0;
    cache->found_renice = 0;
    cache->checked_ms = now_ms;
    return;
  }

  memset(cache, 0, sizeof(*cache));
  cache->initialized = 1;
  cache->checked_ms = now_ms;
  printf_sn(cache->path, sizeof(cache->path), "%s", path);
  struct stat st;
  if (stat(path, &st) == 0) {
    cache->exists = 1;
    cache->mtim = st.st_mtim;
    (void)status_parse_gamemode_renice_file(path, &cache->found_renice,
                                            &cache->renice_val);
    if (cache->found_renice) {
      if (found_out)
        *found_out = 1;
      if (renice_out)
        *renice_out = cache->renice_val;
    }
  }
}

static int status_gamemode_renice_enabled(uid_t gm_uid, long long now_ms) {
  static GamemodeIniCache s_etc_cache;
  static GamemodeIniCache s_usr_cache;

  int renice = 0;
  int found = 0;
  status_parse_gamemode_ini_cached(&s_etc_cache, "/etc/gamemode.ini", now_ms,
                                   &found, &renice);

  char user_ini[PATH_MAX] = "";
  if (gm_uid == geteuid()) {
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0])
      printf_sn(user_ini, sizeof(user_ini), "%s/gamemode.ini", xdg);
  }
  if (!user_ini[0]) {
    char home[PATH_MAX] = "";
    if (status_lookup_home_for_uid(gm_uid, home, sizeof(home))) {
      printf_sn(user_ini, sizeof(user_ini), "%s/.config/gamemode.ini", home);
    }
  }
  if (user_ini[0])
    status_parse_gamemode_ini_cached(&s_usr_cache, user_ini, now_ms, &found,
                                     &renice);

  return renice > 0 ? 1 : 0;
}

void status_detect_conflicts(serviceCONFLICTS *out) {
  if (!out)
    return;

  static serviceCONFLICTS s_cached_conflicts = {0, 0, 0};
  static long long s_cached_ms = -1;
  static int s_cgroup_v2_system = 0; /* 0 = unprobed, 1 = yes, -1 = no */

  long long now_ms = status_now_ms();
  if (s_cached_ms >= 0 && now_ms >= s_cached_ms &&
      (now_ms - s_cached_ms) < 4500LL) {
    *out = s_cached_conflicts;
    return;
  }

  out->irqbalance_active = 0;
  out->ananicy_cpp_active = 0;
  out->gamemode_renice_active = 0;

  if (s_cgroup_v2_system == 0) {
    struct stat st;
    s_cgroup_v2_system =
        (stat("/sys/fs/cgroup/system.slice", &st) == 0) ? 1 : -1;
  }

  int irq_rc = -1;
  int ana_rc = -1;
  if (s_cgroup_v2_system == 1) {
    irq_rc = status_cgroup_procs_nonempty(
        "/sys/fs/cgroup/system.slice/irqbalance.service/cgroup.procs");
    ana_rc = status_cgroup_procs_nonempty(
        "/sys/fs/cgroup/system.slice/ananicy-cpp.service/cgroup.procs");
    /* On Cgroup v2 systemd hosts, ENOENT for a stopped unit is authoritative */
    if (irq_rc < 0)
      irq_rc = 0;
    if (ana_rc < 0)
      ana_rc = 0;
  }

  uid_t gm_uid = geteuid();
  int gm_rc = status_detect_gamemoded_cgroup(&gm_uid, now_ms);

  int irq_active = (irq_rc == 1) ? 1 : 0;
  int ana_active = (ana_rc == 1) ? 1 : 0;
  int gm_active = (gm_rc == 1) ? 1 : 0;

  if (irq_rc < 0 || ana_rc < 0 || gm_rc < 0) {
    status_proc_scan_conflicts(irq_rc < 0, ana_rc < 0, gm_rc < 0, &irq_active,
                               &ana_active, &gm_active, &gm_uid);
  }

  out->irqbalance_active = irq_active;
  out->ananicy_cpp_active = ana_active;
  out->gamemode_renice_active =
      gm_active ? status_gamemode_renice_enabled(gm_uid, now_ms) : 0;
  s_cached_conflicts = *out;
  s_cached_ms = now_ms;
}

int status_parse_proc_sched_ext_enabled(const char *buf) {
  if (!buf || !buf[0])
    return 0;
  const char *line = buf;
  while (*line) {
    const char *next = strchr(line, '\n');
    const char *p = line;
    while (*p == ' ' || *p == '\t')
      p++;
    if (strncmp(p, "ext.enabled", 11) == 0 &&
        (p[11] == ' ' || p[11] == '\t' || p[11] == ':')) {
      p += 11;
      while (*p == ' ' || *p == '\t')
        p++;
      if (*p == ':') {
        p++;
        while (*p == ' ' || *p == '\t')
          p++;
        char *end = NULL;
        long val = strtol(p, &end, 10);
        if (end && end != p)
          return val == 1 ? 1 : 0;
      }
    }
    if (!next)
      break;
    line = next + 1;
  }
  return 0;
}

static void status_sanitize_sched_ext_ops(const char *in, char *out,
                                          size_t out_size) {
  if (!out || out_size == 0)
    return;
  out[0] = '\0';
  if (!in)
    return;
  char tmp[64];
  printf_sn(tmp, sizeof(tmp), "%s", in);
  char *trimmed = status_trim(tmp);
  size_t w = 0;
  for (size_t i = 0; trimmed[i] && w + 1 < out_size; i++) {
    char c = trimmed[i];
    if (c == '|' || c == '\n' || c == '\r')
      break;
    out[w++] = c;
  }
  out[w] = '\0';
}

void status_detect_sched_ext(schedEXT_STATE *out) {
  if (!out)
    return;
  memset(out, 0, sizeof(*out));

  static int s_scx_unsupported = 0;
  static unsigned long long s_last_enable_seq = 0;
  static int s_ops_cached = 0;
  static char s_cached_ops[64] = "";

  if (s_scx_unsupported)
    return;

  int fd = open("/sys/kernel/sched_ext/state", O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    if (errno == ENOENT)
      s_scx_unsupported = 1;
    s_ops_cached = 0;
    s_cached_ops[0] = '\0';
    return;
  }
  out->supported = 1;

  char state_buf[64] = "";
  ssize_t n = read(fd, state_buf, sizeof(state_buf) - 1);
  close(fd);
  if (n <= 0) {
    s_ops_cached = 0;
    s_cached_ops[0] = '\0';
    return;
  }
  state_buf[n] = '\0';
  char *state = status_trim(state_buf);
  if (strcmp(state, "enabled") != 0) {
    /* disabled, disabling, enabling -> inactive; clear cached ops */
    s_ops_cached = 0;
    s_cached_ops[0] = '\0';
    return;
  }
  out->active = 1;

  unsigned long long seq = 0;
  int has_seq = 0;
  char seq_buf[64] = "";
  if (status_read_line("/sys/kernel/sched_ext/enable_seq", seq_buf,
                       sizeof(seq_buf))) {
    char *end = NULL;
    char *trimmed_seq = status_trim(seq_buf);
    unsigned long long parsed = strtoull(trimmed_seq, &end, 10);
    if (end && end != trimmed_seq) {
      seq = parsed;
      has_seq = 1;
    }
  }

  if (!s_ops_cached || !has_seq || seq != s_last_enable_seq ||
      !s_cached_ops[0]) {
    char ops_buf[64] = "";
    if (status_read_line("/sys/kernel/sched_ext/root/ops", ops_buf,
                         sizeof(ops_buf))) {
      status_sanitize_sched_ext_ops(ops_buf, s_cached_ops,
                                    sizeof(s_cached_ops));
    } else {
      s_cached_ops[0] = '\0';
    }
    if (has_seq)
      s_last_enable_seq = seq;
    s_ops_cached = 1;
  }
  printf_sn(out->ops, sizeof(out->ops), "%s", s_cached_ops);

  int sfd = open("/proc/self/sched", O_RDONLY | O_CLOEXEC);
  if (sfd >= 0) {
    char sched_buf[16384];
    size_t used = 0;
    while (used + 1 < sizeof(sched_buf)) {
      ssize_t r = read(sfd, sched_buf + used, sizeof(sched_buf) - used - 1);
      if (r <= 0)
        break;
      used += (size_t)r;
    }
    close(sfd);
    if (used > 0) {
      sched_buf[used] = '\0';
      out->partial = status_parse_proc_sched_ext_enabled(sched_buf) ? 0 : 1;
    }
  }
}

int status_sched_ext_bypass_bore(void) {
  schedEXT_STATE scx;
  status_detect_sched_ext(&scx);
  return (scx.active && !scx.partial) ? 1 : 0;
}

static int service_active(void) {
  if (access(IPC_PATH, F_OK) != 0) {
    if (access("/var/run/x3d-toggle.pid", F_OK) != 0) {
      return 1;
    }
  }

  int res = socket_probe();
  if (res != 0) {
    if (errno == 13 /* EACCES */)
      return 3;
    return 2;
  }
  return 0;
}

void status_init_sysfs(void) {
  status_probe_temp_path_once();
  serviceCONFLICTS conflicts;
  status_detect_conflicts(&conflicts);
}

int service_status(Status *st) {
  if (!st)
    return -1;
  memset(st, 0, sizeof(Status));

  int svc_state = service_active();

  char c_mode_raw[BUFF_MODE] = "n/a";
  mode(c_mode_raw, sizeof(c_mode_raw));

  const char *ccd0_st = "ONLINE";
  const char *ccd1_st = "ONLINE";
  char path[BUFF_PATH];

  // CCD0 Recognition (Mimicking Discovery Logic)
  printf_sn(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/online", 0);
  int fd0 = open(path, O_RDONLY);
  if (fd0 >= 0) {
    char b0[BUFF_STATE] = "1";
    if (read(fd0, b0, sizeof(b0) - 1) > 0) {
      if (b0[0] == '0')
        ccd0_st = "PARKED";
    }
    close(fd0);
  }

  // CCD1 Logic
  if (CCD_COUNT >= 2 && CCD1_START > 0) {
    printf_sn(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/online",
              CCD1_START);
    int fd = open(path, O_RDONLY);
    if (fd >= 0) {
      char state_buf[BUFF_STATE] = "1";
      if (read(fd, state_buf, sizeof(state_buf) - 1) > 0) {
        if (state_buf[0] == '0') {
          ccd1_st = "PARKED";
        }
      }
      close(fd);
    }
  } else {
    ccd1_st = "SINGLE-CCD";
  }

  printf_sn(st->c_mode, sizeof(st->c_mode), "%s", c_mode_raw);
  status_upper(st->c_mode);

  status_sysfs("/sys/devices/system/cpu/amd_pstate/status", st->d_buff,
               sizeof(st->d_buff));
  status_sysfs(
      "/sys/devices/system/cpu/cpu0/cpufreq/energy_performance_preference",
      st->epp, sizeof(st->epp));
  status_sysfs("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor", st->gov,
               sizeof(st->gov));
  status_sysfs("/sys/devices/system/cpu/smt/control", st->smt, sizeof(st->smt));
  status_sysfs("/sys/firmware/acpi/platform_profile", st->plat,
               sizeof(st->plat));
  if (strcmp(st->plat, "N/A") == 0)
    printf_sn(st->plat, sizeof(st->plat), "DESKTOP");

  char bst_raw[BUFF_RAW];
  status_sysfs("/sys/devices/system/cpu/cpufreq/boost", bst_raw,
               sizeof(bst_raw));
  printf_sn(st->st_buff, sizeof(st->st_buff), "%s",
            (strcmp(bst_raw, "1") == 0) ? "ENABLED" : "DISABLED");

  status_upper(st->d_buff);
  status_upper(st->epp);
  status_upper(st->gov);
  status_upper(st->smt);
  status_upper(st->plat);
  status_upper(st->st_buff);

  printf_sn(st->runtime_state, sizeof(st->runtime_state), "MANUAL");
  printf_sn(st->ebpf_status, sizeof(st->ebpf_status),
            "UNKNOWN (SERVICE OFFLINE)");
  int live_override = -1;
  int affinity_active = 0;
  char live_info[BUFF_INFO > 512 ? BUFF_INFO : 512] = "";

  if (svc_state == 0 &&
      socket_send("RUNTIME_INFO", live_info, sizeof(live_info)) == 0) {
    char *st_val = strstr(live_info, "STATE=");
    const char *ov_val = strstr(live_info, "OVERRIDE=");
    const char *ba_val = strstr(live_info, "BPF_ACTIVE=");
    const char *engine_val = strstr(live_info, "DETECTION_ENGINE=");
    const char *reason_val = strstr(live_info, "DETECTION_REASON=");
    const char *ri = strstr(live_info, "REFRESH_INTERVAL=");
    const char *mk = strstr(live_info, "MASK=");

    if (st_val) {
      printf_sn(st->runtime_state, sizeof(st->runtime_state), "%s", st_val + 6);
      char *sc = strchr(st->runtime_state, ';');
      if (!sc)
        sc = strchr(st->runtime_state, '|');
      if (sc)
        *sc = '\0';
    }
    if (ov_val)
      live_override = atoi(ov_val + 9);
    if (mk && strncmp(mk + 5, "none", 4) != 0)
      affinity_active = 1;
    if (engine_val) {
      if (strncmp(engine_val + 17, "EBPF", 4) == 0) {
        printf_sn(st->ebpf_status, sizeof(st->ebpf_status), "eBPF (Active)");
      } else if (reason_val &&
                 strncmp(reason_val + 17, "USER_DISABLED", 13) == 0) {
        printf_sn(st->ebpf_status, sizeof(st->ebpf_status), "Polling (Manual)");
      } else if (reason_val) {
        char reason[32] = "";
        size_t reason_length = strcspn(reason_val + 17, "|");
        if (reason_length >= sizeof(reason))
          reason_length = sizeof(reason) - 1;
        memcpy(reason, reason_val + 17, reason_length);
        reason[reason_length] = '\0';
        printf_sn(st->ebpf_status, sizeof(st->ebpf_status),
                  "Polling (Fallback: %s)", reason);
      } else {
        printf_sn(st->ebpf_status, sizeof(st->ebpf_status),
                  "Polling (Fallback)");
      }
    } else if (ba_val) {
      printf_sn(st->ebpf_status, sizeof(st->ebpf_status), "%s",
                (atoi(ba_val + 11) ? "eBPF (Active)" : "Polling (Fallback)"));
    }
    if (ri)
      st->refresh_interval = atof(ri + 17);
    else
      st->refresh_interval = 0.5;

    status_upper(st->runtime_state);
    if (strcmp(st->runtime_state, "DEFAULT") != 0) {
      printf_sn(st->ebpf_status, sizeof(st->ebpf_status),
                "INACTIVE (MANUAL OVERRIDE)");
    }
  } else {
    int fd_conf = open(CONFIG_PATH, O_RDONLY);
    if (fd_conf >= 0) {
      char conf_buf[4096];
      ssize_t n_conf = read(fd_conf, conf_buf, sizeof(conf_buf) - 1);
      if (n_conf > 0) {
        conf_buf[n_conf] = '\0';
        char *line = conf_buf;
        char *nxt;
        while (line && *line) {
          nxt = strchr(line, '\n');
          if (nxt)
            *nxt = '\0';
          if (strncmp(line, "RUNTIME_STATE=", 14) == 0) {
            printf_sn(st->runtime_state, sizeof(st->runtime_state), "%s",
                      line + 14);
            status_upper(st->runtime_state);
          } else if (strncmp(line, "DAEMON_STATE=", 13) == 0) {
            printf_sn(st->runtime_state, sizeof(st->runtime_state), "%s",
                      line + 13);
            status_upper(st->runtime_state);
          }
          if (strncmp(line, "AFFINITY_MASK=", 14) == 0) {
            if (strcmp(line + 14, "none") != 0)
              affinity_active = 1;
          }
          if (nxt)
            line = nxt + 1;
          else
            break;
        }
        if (strcmp(st->runtime_state, "DEFAULT") == 0) {
          printf_sn(st->ebpf_status, sizeof(st->ebpf_status),
                    "UNKNOWN (SERVICE OFFLINE)");
        } else {
          printf_sn(st->ebpf_status, sizeof(st->ebpf_status),
                    "INACTIVE (SUSPENDED)");
        }
      }
      close(fd_conf);
    }
  }

  printf_sn(st->st_buff_ccd0, sizeof(st->st_buff_ccd0), "%s", ccd0_st);
  printf_sn(st->st_buff_ccd1, sizeof(st->st_buff_ccd1), "%s", ccd1_st);

  st->c_icon = QUERY;
  if (strstr(st->c_mode, "DUAL-VCACHE")) {
    st->c_icon = DUALIZE;
    printf_sn(st->c_mode, sizeof(st->c_mode), "DUAL V-CACHE");
  } else if (strcmp(st->c_mode, "VCACHE") == 0) {
    st->c_icon = CACHED;
    printf_sn(st->c_mode, sizeof(st->c_mode), "UNIFIED X3D");
  } else if (strstr(st->c_mode, "CACHE")) {
    st->c_icon = CACHED;
    printf_sn(st->c_mode, sizeof(st->c_mode), "CACHE");
  } else if (strstr(st->c_mode, "FREQUENCY")) {
    st->c_icon = FREQU;
    printf_sn(st->c_mode, sizeof(st->c_mode), "FREQUENCY");
  } else if (strstr(st->c_mode, "AUTO") || strstr(st->c_mode, "CPPC")) {
    st->c_icon = CHICKEN;
    printf_sn(st->c_mode, sizeof(st->c_mode), "CPPC");
  } else {
    st->c_icon = QUERY;
    printf_sn(st->c_mode, sizeof(st->c_mode), "UNKNOWN");
  }

  st->ccd_icon = HUT;
  printf_sn(st->ccd_state, sizeof(st->ccd_state), "OPTIMIZED");
  if (affinity_active) {
    st->ccd_icon = PINNED;
    printf_sn(st->ccd_state, sizeof(st->ccd_state), "AFFINITY PINNED");
  } else if (strcmp(ccd1_st, "ONLINE") == 0) {
    if (live_override == 4) {
      st->ccd_icon = TOPSWAP;
      printf_sn(st->ccd_state, sizeof(st->ccd_state), "INVERTED");
    } else {
      st->ccd_icon = DUALIZE;
      printf_sn(st->ccd_state, sizeof(st->ccd_state), "FULL THROUGHPUT");
    }
  } else {
    st->ccd_icon = PINNED;
    printf_sn(st->ccd_state, sizeof(st->ccd_state), "CCD ISOLATED");
  }

  if (svc_state == 0) {
    printf_sn(st->ipc_status, sizeof(st->ipc_status), "SOCKET ONLINE");
    if (strcmp(st->runtime_state, "DEFAULT") == 0) {
      st->d_icon = CHICKEN;
      printf_sn(st->d_mode, sizeof(st->d_mode), "ACTIVE");
    } else if (strcmp(st->runtime_state, "HARD_RESET") == 0 ||
               strcmp(st->runtime_state, "AUTO") == 0) {
      st->d_icon = STOPSIGN;
      printf_sn(st->d_mode, sizeof(st->d_mode), "CPPC NATIVE");
    } else {
      st->d_icon = MANUAL;
      printf_sn(st->d_mode, sizeof(st->d_mode), "SUSPENDED");
    }
  } else if (svc_state == 2) {
    st->d_icon = XOUT;
    printf_sn(st->ipc_status, sizeof(st->ipc_status), "SOCKET OFFLINE");
    printf_sn(st->d_mode, sizeof(st->d_mode), "FAILED (NO IPC)");
    printf_sn(st->ebpf_status, sizeof(st->ebpf_status), "INACTIVE");
  } else if (svc_state == 3) {
    st->d_icon = PADLOCK;
    printf_sn(st->ipc_status, sizeof(st->ipc_status), "ACCESS DENIED");
    printf_sn(st->d_mode, sizeof(st->d_mode), "PERMISSION ERROR");
    printf_sn(st->ebpf_status, sizeof(st->ebpf_status),
              "INACTIVE (RE-AUTH REQ)");
  } else {
    st->d_icon = STOPSIGN;
    printf_sn(st->ipc_status, sizeof(st->ipc_status), "SOCKET OFFLINE");
    printf_sn(st->d_mode, sizeof(st->d_mode), "STOPPED");
    printf_sn(st->ebpf_status, sizeof(st->ebpf_status), "INACTIVE");
  }
  status_detect_conflicts(&st->conflicts);
  status_detect_sched_ext(&st->sched_ext);
  return 0;
}

/* end of STATUS.C */
