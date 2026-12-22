#include "cpu_telemetry.h"

#include "libc.h"
#include "xui.h"

typedef struct {
  bool meta_loaded;
  char model_name[128];
  char hwmon_dir[256];
  char temp_tctl_path[384];
  char temp_ccd0_path[384];
  char temp_ccd1_path[384];
  double core_max_mhz[CPU_TELEMETRY_MAX_CORES];
  bool core_has_freq[CPU_TELEMETRY_MAX_CORES];
  bool max_mhz_loaded;

  bool prev_valid;
  uint64_t prev_tot[CPU_TELEMETRY_MAX_CORES + 1];
  uint64_t prev_idle[CPU_TELEMETRY_MAX_CORES + 1];

  long long last_ms;
  bool has_load;
  double load_pct;
  double ccd0_pct;
  double ccd1_pct;
  double core_load[CPU_TELEMETRY_MAX_CORES];

  bool has_clocks;
  double avg_mhz;
  double peak_mhz;
  double ccd0_avg_mhz;
  double ccd0_peak_mhz;
  double ccd1_avg_mhz;
  double ccd1_peak_mhz;
  double core_mhz[CPU_TELEMETRY_MAX_CORES];

  bool has_tctl;
  double tctl_c;
  bool has_c1;
  double c1_c;
  bool has_c2;
  double c2_c;

  bool has_power;
  double power_w;
} cpuSAMPLER_STATE;

static cpuSAMPLER_STATE g_cpu_state;

static void cpu_copy(char *dst, size_t dst_size, const char *src) {
  if (!dst || dst_size == 0)
    return;
  if (!src)
    src = "";
  size_t len = strlen(src);
  if (len >= dst_size)
    len = dst_size - 1;
  memcpy(dst, src, len);
  dst[len] = '\0';
}

static bool cpu_text_valid(const char *s) {
  return s && s[0] != '\0' && strcmp(s, "N/A") != 0 && strcmp(s, "n/a") != 0;
}

static double cpu_clamp_pct(double v) {
  if (v < 0.0)
    return 0.0;
  if (v > 100.0)
    return 100.0;
  return v;
}

static ssize_t cpu_read_file(const char *path, char *out, size_t out_size) {
  if (!path || !out || out_size < 2)
    return -1;
  int fd = open(path, O_RDONLY);
  if (fd < 0)
    return -1;
  size_t total = 0;
  while (total + 1 < out_size) {
    ssize_t n = read(fd, out + total, out_size - 1 - total);
    if (n <= 0)
      break;
    total += (size_t)n;
  }
  close(fd);
  out[total] = '\0';
  return (ssize_t)total;
}

static bool cpu_read_line(const char *path, char *out, size_t out_size) {
  ssize_t n = cpu_read_file(path, out, out_size);
  if (n <= 0)
    return false;
  out[strcspn(out, "\r\n")] = '\0';
  return out[0] != '\0';
}

static long long cpu_now_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
    return 0;
  return (long long)ts.tv_sec * 1000LL + (long long)(ts.tv_nsec / 1000000L);
}

static bool cpu_smooth_prepare(void) {
  long long now_ms = cpu_now_ms();
  if (g_cpu_state.last_ms > 0 && now_ms > g_cpu_state.last_ms &&
      (now_ms - g_cpu_state.last_ms) > 5000LL) {
    g_cpu_state.last_ms = 0;
    g_cpu_state.has_load = false;
    g_cpu_state.has_clocks = false;
    g_cpu_state.has_tctl = false;
    g_cpu_state.has_c1 = false;
    g_cpu_state.has_c2 = false;
    g_cpu_state.has_power = false;
  }
  bool step = (g_cpu_state.last_ms == 0) ||
              (now_ms >= g_cpu_state.last_ms &&
               (now_ms - g_cpu_state.last_ms) >= 200LL);
  if (step)
    g_cpu_state.last_ms = now_ms;
  return step;
}

static double cpu_ema(bool *has, double *state, double raw, double alpha,
                      bool step) {
  if (!*has) {
    *state = raw;
    *has = true;
  } else if (step) {
    *state = alpha * raw + (1.0 - alpha) * (*state);
  }
  return *state;
}

static bool cpu_in_mask_list(int cpu, const char *mask) {
  if (!mask || !mask[0] || cpu < 0)
    return false;
  const char *p = mask;
  while (*p) {
    while (*p == ' ' || *p == ',' || *p == '\t')
      p++;
    if (!*p)
      break;
    char *end = NULL;
    long lo = strtol(p, &end, 10);
    if (end == p)
      return false;
    long hi = lo;
    if (*end == '-') {
      p = end + 1;
      hi = strtol(p, &end, 10);
      if (end == p)
        return false;
    }
    if (cpu >= lo && cpu <= hi)
      return true;
    p = end;
    if (*p == ',')
      p++;
  }
  return false;
}

static int cpu_online_count(void) {
  char buf[128];
  if (!cpu_read_line("/sys/devices/system/cpu/online", buf, sizeof(buf)))
    return 16;
  int count = 0;
  const char *p = buf;
  while (*p) {
    while (*p == ' ' || *p == ',' || *p == '\t')
      p++;
    if (!*p)
      break;
    char *end = NULL;
    long lo = strtol(p, &end, 10);
    if (end == p)
      break;
    long hi = lo;
    if (*end == '-') {
      p = end + 1;
      hi = strtol(p, &end, 10);
      if (end == p)
        break;
    }
    if (hi >= lo)
      count += (int)(hi - lo + 1);
    p = end;
    if (*p == ',')
      p++;
  }
  return count > 0 ? count : 16;
}

int cpu_telemetry_core_count(const modelSTATE *model) {
  int total_cores = model ? model->total_cores : 0;
  if (total_cores <= 0)
    total_cores = cpu_online_count();
  if (total_cores < 1)
    total_cores = 1;
  if (total_cores > CPU_TELEMETRY_MAX_CORES)
    total_cores = CPU_TELEMETRY_MAX_CORES;
  return total_cores;
}

int cpu_telemetry_core_die(const modelSTATE *model, int core_id) {
  if (!model || core_id < 0)
    return 0;
  if (model->cache_mask[0] && model->frequency_mask[0]) {
    if (cpu_in_mask_list(core_id, model->frequency_mask))
      return 1;
    if (cpu_in_mask_list(core_id, model->cache_mask))
      return 0;
  }
  int total = cpu_telemetry_core_count(model);
  if (model->ccd1_start > 0 && model->ccd1_start < total &&
      core_id >= model->ccd1_start)
    return 1;
  return 0;
}

static void cpu_ensure_meta(int total_cores) {
  if (!g_cpu_state.meta_loaded) {
    g_cpu_state.meta_loaded = true;
    cpu_copy(g_cpu_state.model_name, sizeof(g_cpu_state.model_name),
             "AMD Ryzen X3D Processor");
    g_cpu_state.hwmon_dir[0] = '\0';

    char cpuinfo[4096];
    if (cpu_read_file("/proc/cpuinfo", cpuinfo, sizeof(cpuinfo)) > 0) {
      char *line = cpuinfo;
      while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl)
          *nl = '\0';
        if (strncmp(line, "model name", 10) == 0) {
          const char *colon = strchr(line, ':');
          if (colon) {
            colon++;
            while (*colon == ' ' || *colon == '\t')
              colon++;
            cpu_copy(g_cpu_state.model_name, sizeof(g_cpu_state.model_name),
                     colon);
            g_cpu_state.model_name[strcspn(g_cpu_state.model_name, "\r\n")] =
                '\0';
          }
          break;
        }
        line = nl ? (nl + 1) : NULL;
      }
    }

#if defined(GUI_BUILD) || defined(SYSTEM_LIBC_BUILD)
    DIR *dir = opendir("/sys/class/hwmon");
    if (dir) {
      const struct dirent *de;
      while ((de = readdir(dir)) != NULL) {
        const char *hname = de->d_name;
#else
    int dfd = open("/sys/class/hwmon", O_RDONLY);
    if (dfd >= 0) {
      char dbuf[4096];
      int dn;
      bool found_zen = false;
      while (!found_zen &&
             (dn = getdents64((unsigned int)dfd, (struct linux_dirent64 *)dbuf,
                              sizeof(dbuf))) > 0) {
        for (int dp = 0; dp < dn && !found_zen;) {
          struct linux_dirent64 *de = (struct linux_dirent64 *)(dbuf + dp);
          dp += de->d_reclen;
          const char *hname = de->d_name;
#endif
        if (strncmp(hname, "hwmon", 5) != 0)
          continue;
        char name_path[384];
        char drv[64];
        printf_sn(name_path, sizeof(name_path), "/sys/class/hwmon/%s/name",
                  hname);
        if (!cpu_read_line(name_path, drv, sizeof(drv)))
          continue;
        if (strcmp(drv, "zenpower") == 0 || strcmp(drv, "zenpower3") == 0 ||
            strcmp(drv, "k10temp") == 0) {
          printf_sn(g_cpu_state.hwmon_dir, sizeof(g_cpu_state.hwmon_dir),
                    "/sys/class/hwmon/%s", hname);
          if (strcmp(drv, "zenpower") == 0 || strcmp(drv, "zenpower3") == 0) {
#if defined(GUI_BUILD) || defined(SYSTEM_LIBC_BUILD)
            break;
#else
            found_zen = true;
#endif
          }
        }
#if defined(GUI_BUILD) || defined(SYSTEM_LIBC_BUILD)
      }
      closedir(dir);
    }
#else
        }
      }
      close(dfd);
    }
#endif

    /* Resolve CPU temperature channel paths once at startup/init so steady-
     * state sampling never probes missing tempN_input or re-reads labels. */
    g_cpu_state.temp_tctl_path[0] = '\0';
    g_cpu_state.temp_ccd0_path[0] = '\0';
    g_cpu_state.temp_ccd1_path[0] = '\0';
    if (g_cpu_state.hwmon_dir[0] != '\0') {
      char fallback_t1[384] = "";
#if defined(GUI_BUILD) || defined(SYSTEM_LIBC_BUILD)
      DIR *hdir = opendir(g_cpu_state.hwmon_dir);
      if (hdir) {
        const struct dirent *he;
        while ((he = readdir(hdir)) != NULL) {
          const char *ename = he->d_name;
#else
      int hfd = open(g_cpu_state.hwmon_dir, O_RDONLY | O_CLOEXEC);
      if (hfd >= 0) {
        char hbuf[4096];
        int hn;
        while ((hn = getdents64((unsigned int)hfd,
                                (struct linux_dirent64 *)hbuf,
                                sizeof(hbuf))) > 0) {
          for (int hp = 0; hp < hn;) {
            struct linux_dirent64 *he = (struct linux_dirent64 *)(hbuf + hp);
            hp += he->d_reclen;
            const char *ename = he->d_name;
#endif
          if (strncmp(ename, "temp", 4) != 0)
            continue;
          const char *suffix = strstr(ename + 4, "_input");
          if (!suffix || suffix[6] != '\0' || suffix == ename + 4)
            continue;
          bool digits = true;
          for (const char *p = ename + 4; p < suffix; p++) {
            if (*p < '0' || *p > '9') {
              digits = false;
              break;
            }
          }
          if (!digits)
            continue;

          char in_path[384], lbl_path[384], lbl[64];
          size_t num_len = (size_t)(suffix - (ename + 4));
          char num_buf[16];
          if (num_len >= sizeof(num_buf))
            continue;
          memcpy(num_buf, ename + 4, num_len);
          num_buf[num_len] = '\0';

          printf_sn(in_path, sizeof(in_path), "%s/temp%s_input",
                    g_cpu_state.hwmon_dir, num_buf);
          printf_sn(lbl_path, sizeof(lbl_path), "%s/temp%s_label",
                    g_cpu_state.hwmon_dir, num_buf);
          if (strcmp(num_buf, "1") == 0)
            cpu_copy(fallback_t1, sizeof(fallback_t1), in_path);

          if (cpu_read_line(lbl_path, lbl, sizeof(lbl))) {
            if ((strcmp(lbl, "Tctl") == 0 || strcmp(lbl, "Tdie") == 0) &&
                !g_cpu_state.temp_tctl_path[0]) {
              cpu_copy(g_cpu_state.temp_tctl_path,
                       sizeof(g_cpu_state.temp_tctl_path), in_path);
            } else if (strcmp(lbl, "Tccd1") == 0 &&
                       !g_cpu_state.temp_ccd0_path[0]) {
              cpu_copy(g_cpu_state.temp_ccd0_path,
                       sizeof(g_cpu_state.temp_ccd0_path), in_path);
            } else if (strcmp(lbl, "Tccd2") == 0 &&
                       !g_cpu_state.temp_ccd1_path[0]) {
              cpu_copy(g_cpu_state.temp_ccd1_path,
                       sizeof(g_cpu_state.temp_ccd1_path), in_path);
            }
          }
#if defined(GUI_BUILD) || defined(SYSTEM_LIBC_BUILD)
        }
        closedir(hdir);
      }
#else
          }
        }
        close(hfd);
      }
#endif
      if (!g_cpu_state.temp_tctl_path[0] && fallback_t1[0]) {
        cpu_copy(g_cpu_state.temp_tctl_path,
                 sizeof(g_cpu_state.temp_tctl_path), fallback_t1);
      }
    }
  }

  if (!g_cpu_state.max_mhz_loaded) {
    g_cpu_state.max_mhz_loaded = true;
    for (int i = 0; i < total_cores; i++) {
      char fpath[128], buf[32];
      printf_sn(fpath, sizeof(fpath),
                "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i);
      if (cpu_read_line(fpath, buf, sizeof(buf))) {
        double mhz = (double)strtol(buf, NULL, 10) / 1000.0;
        if (mhz > 0.0)
          g_cpu_state.core_max_mhz[i] = mhz;
      }
      printf_sn(fpath, sizeof(fpath),
                "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq", i);
      g_cpu_state.core_has_freq[i] = (access(fpath, R_OK) == 0);
    }
  }
}

static bool parse_proc_stat_line(const char *p, uint64_t *tot_out,
                                 uint64_t *idle_out) {
  unsigned long long vals[8] = {0};
  int count = 0;
  while (count < 8 && *p) {
    while (*p == ' ' || *p == '\t')
      p++;
    if (!*p || *p == '\n' || *p == '\r')
      break;
    char *end = NULL;
    vals[count] = strtoull(p, &end, 10);
    if (end == p)
      break;
    count++;
    p = end;
  }
  if (count < 4)
    return false;
  *idle_out = (uint64_t)(vals[3] + vals[4]);
  *tot_out = (uint64_t)(vals[0] + vals[1] + vals[2] + vals[3] + vals[4] +
                        vals[5] + vals[6] + vals[7]);
  return true;
}

static int parse_ppt_pair(const char *text, double *raw_w, double *lim_w) {
  if (!text || !raw_w || !lim_w)
    return 0;
  const char *p = text;
  while (*p == ' ' || *p == '\t')
    p++;
  if (!isdigit((unsigned char)*p) && *p != '.')
    return 0;
  *raw_w = atof(p);
  *lim_w = 0.0;
  const char *slash = strchr(p, '/');
  if (slash) {
    slash++;
    while (*slash == ' ' || *slash == '\t')
      slash++;
    if (isdigit((unsigned char)*slash) || *slash == '.') {
      *lim_w = atof(slash);
      return 2;
    }
  }
  return 1;
}

void cpu_telemetry_sample(const modelSTATE *model, cpuTELEMETRY *out) {
  if (!out)
    return;
  memset(out, 0, sizeof(*out));
  cpu_copy(out->model_name, sizeof(out->model_name), "AMD Ryzen Processor");
  cpu_copy(out->topology, sizeof(out->topology), "N/A");
  cpu_copy(out->load, sizeof(out->load), "N/A");
  cpu_copy(out->clocks, sizeof(out->clocks), "N/A");
  cpu_copy(out->temperatures, sizeof(out->temperatures), "N/A");
  cpu_copy(out->power, sizeof(out->power), "N/A");
  cpu_copy(out->profile, sizeof(out->profile), "N/A");

  int total_cores = cpu_telemetry_core_count(model);
  int ccd1_start = model ? model->ccd1_start : 0;
  bool dual_ccd =
      (ccd1_start > 0 && ccd1_start < total_cores) ||
      (model && model->cache_mask[0] && model->frequency_mask[0]);

  cpu_ensure_meta(total_cores);
  cpu_copy(out->model_name, sizeof(out->model_name), g_cpu_state.model_name);
  out->core_count = total_cores;
  out->ccd1_start = ccd1_start;
  out->dual_ccd = dual_ccd;

  if (dual_ccd) {
    if (model && model->cache_mask[0] && model->frequency_mask[0]) {
      printf_sn(out->topology, sizeof(out->topology),
                "%d Logical Threads  •  Dual-CCD (CCD0: %s / CCD1: %s)",
                total_cores, model->cache_mask, model->frequency_mask);
    } else {
      printf_sn(out->topology, sizeof(out->topology),
                "%d Logical Threads  •  Dual-CCD (CCD0: 0-%d / CCD1: %d-%d)",
                total_cores, ccd1_start - 1, ccd1_start, total_cores - 1);
    }
  } else {
    printf_sn(out->topology, sizeof(out->topology),
              "%d Logical Threads  •  Single-CCD", total_cores);
  }

  bool step = cpu_smooth_prepare();

  if (step || !g_cpu_state.prev_valid) {
    char stat_buf[16384];
    if (cpu_read_file("/proc/stat", stat_buf, sizeof(stat_buf)) > 0) {
      uint64_t new_tot[CPU_TELEMETRY_MAX_CORES + 1];
      uint64_t new_idle[CPU_TELEMETRY_MAX_CORES + 1];
      bool seen[CPU_TELEMETRY_MAX_CORES + 1];
      memset(new_tot, 0, sizeof(new_tot));
      memset(new_idle, 0, sizeof(new_idle));
      memset(seen, 0, sizeof(seen));

      char *line = stat_buf;
      while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl)
          *nl = '\0';
        if (strncmp(line, "cpu", 3) != 0)
          break;
        int slot = -1;
        const char *vals = NULL;
        if (line[3] == ' ') {
          slot = 0;
          vals = line + 4;
        } else if (line[3] >= '0' && line[3] <= '9') {
          int cpu_id = atoi(line + 3);
          if (cpu_id >= 0 && cpu_id < CPU_TELEMETRY_MAX_CORES) {
            slot = cpu_id + 1;
            vals = strchr(line, ' ');
          }
        }
        if (slot >= 0 && vals &&
            parse_proc_stat_line(vals, &new_tot[slot], &new_idle[slot])) {
          seen[slot] = true;
        }
        line = nl ? (nl + 1) : NULL;
      }

      if (g_cpu_state.prev_valid) {
        double raw_load = 0.0, raw_c0 = 0.0, raw_c1 = 0.0;
        if (seen[0] && new_tot[0] > g_cpu_state.prev_tot[0]) {
          uint64_t dt = new_tot[0] - g_cpu_state.prev_tot[0];
          uint64_t di = (new_idle[0] >= g_cpu_state.prev_idle[0])
                            ? (new_idle[0] - g_cpu_state.prev_idle[0])
                            : 0;
          raw_load = cpu_clamp_pct(100.0 * (double)(dt - di) / (double)dt);
        }
        double c0_sum = 0.0, c1_sum = 0.0;
        int c0_n = 0, c1_n = 0;
        double raw_cores[CPU_TELEMETRY_MAX_CORES];
        memset(raw_cores, 0, sizeof(raw_cores));
        for (int i = 0; i < total_cores; i++) {
          int slot = i + 1;
          if (seen[slot] && new_tot[slot] > g_cpu_state.prev_tot[slot]) {
            uint64_t dt = new_tot[slot] - g_cpu_state.prev_tot[slot];
            uint64_t di = (new_idle[slot] >= g_cpu_state.prev_idle[slot])
                              ? (new_idle[slot] - g_cpu_state.prev_idle[slot])
                              : 0;
            double pct = cpu_clamp_pct(100.0 * (double)(dt - di) / (double)dt);
            raw_cores[i] = pct;
            if (!dual_ccd || cpu_telemetry_core_die(model, i) == 0) {
              c0_sum += pct;
              c0_n++;
            } else {
              c1_sum += pct;
              c1_n++;
            }
          }
        }
        if (c0_n > 0)
          raw_c0 = c0_sum / (double)c0_n;
        if (c1_n > 0)
          raw_c1 = c1_sum / (double)c1_n;

        if (!g_cpu_state.has_load) {
          g_cpu_state.load_pct = raw_load;
          g_cpu_state.ccd0_pct = raw_c0;
          g_cpu_state.ccd1_pct = raw_c1;
          for (int i = 0; i < total_cores; i++)
            g_cpu_state.core_load[i] = raw_cores[i];
          g_cpu_state.has_load = true;
        } else {
          g_cpu_state.load_pct =
              0.25 * raw_load + 0.75 * g_cpu_state.load_pct;
          g_cpu_state.ccd0_pct = 0.25 * raw_c0 + 0.75 * g_cpu_state.ccd0_pct;
          g_cpu_state.ccd1_pct = 0.25 * raw_c1 + 0.75 * g_cpu_state.ccd1_pct;
          for (int i = 0; i < total_cores; i++) {
            g_cpu_state.core_load[i] =
                0.25 * raw_cores[i] + 0.75 * g_cpu_state.core_load[i];
          }
        }
      }

      memcpy(g_cpu_state.prev_tot, new_tot, sizeof(new_tot));
      memcpy(g_cpu_state.prev_idle, new_idle, sizeof(new_idle));
      g_cpu_state.prev_valid = true;
    }
  }

  if (g_cpu_state.has_load) {
    out->load_percent = g_cpu_state.load_pct;
    out->ccd0_load_pct = g_cpu_state.ccd0_pct;
    out->ccd1_load_pct = g_cpu_state.ccd1_pct;
    for (int i = 0; i < total_cores; i++)
      out->core_load_pct[i] = g_cpu_state.core_load[i];
  }

  if (dual_ccd) {
    printf_sn(out->load, sizeof(out->load),
              "%.1f%% Total  •  CCD0 %.0f%%  •  CCD1 %.0f%%", out->load_percent,
              out->ccd0_load_pct, out->ccd1_load_pct);
  } else {
    printf_sn(out->load, sizeof(out->load), "%.1f%% Total", out->load_percent);
  }

  double sum_mhz = 0.0, peak_mhz = 0.0, max_mhz = 0.0;
  double c0_mhz_sum = 0.0, c0_mhz_peak = 0.0;
  double c1_mhz_sum = 0.0, c1_mhz_peak = 0.0;
  int freq_n = 0, c0_freq_n = 0, c1_freq_n = 0;
  double raw_mhz[CPU_TELEMETRY_MAX_CORES];
  memset(raw_mhz, 0, sizeof(raw_mhz));

  for (int i = 0; i < total_cores; i++) {
    out->core_max_mhz[i] = g_cpu_state.core_max_mhz[i];
    if (g_cpu_state.core_max_mhz[i] > max_mhz)
      max_mhz = g_cpu_state.core_max_mhz[i];

    if (!g_cpu_state.core_has_freq[i])
      continue;

    char fpath[128], buf[32];
    printf_sn(fpath, sizeof(fpath),
              "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq", i);
    if (cpu_read_line(fpath, buf, sizeof(buf))) {
      double mhz = (double)strtol(buf, NULL, 10) / 1000.0;
      if (mhz > 0.0) {
        raw_mhz[i] = mhz;
        sum_mhz += mhz;
        if (mhz > peak_mhz)
          peak_mhz = mhz;
        freq_n++;
        if (!dual_ccd || cpu_telemetry_core_die(model, i) == 0) {
          c0_mhz_sum += mhz;
          if (mhz > c0_mhz_peak)
            c0_mhz_peak = mhz;
          c0_freq_n++;
        } else {
          c1_mhz_sum += mhz;
          if (mhz > c1_mhz_peak)
            c1_mhz_peak = mhz;
          c1_freq_n++;
        }
      }
    }
  }

  if (freq_n > 0) {
    double raw_avg = sum_mhz / (double)freq_n;
    double raw_c0_avg = c0_freq_n > 0 ? c0_mhz_sum / (double)c0_freq_n : 0.0;
    double raw_c1_avg = c1_freq_n > 0 ? c1_mhz_sum / (double)c1_freq_n : 0.0;
    if (!g_cpu_state.has_clocks) {
      g_cpu_state.avg_mhz = raw_avg;
      g_cpu_state.peak_mhz = peak_mhz;
      g_cpu_state.ccd0_avg_mhz = raw_c0_avg;
      g_cpu_state.ccd0_peak_mhz = c0_mhz_peak;
      g_cpu_state.ccd1_avg_mhz = raw_c1_avg;
      g_cpu_state.ccd1_peak_mhz = c1_mhz_peak;
      for (int i = 0; i < total_cores; i++)
        g_cpu_state.core_mhz[i] = raw_mhz[i];
      g_cpu_state.has_clocks = true;
    } else if (step) {
      g_cpu_state.avg_mhz = 0.25 * raw_avg + 0.75 * g_cpu_state.avg_mhz;
      g_cpu_state.peak_mhz = 0.25 * peak_mhz + 0.75 * g_cpu_state.peak_mhz;
      g_cpu_state.ccd0_avg_mhz =
          0.25 * raw_c0_avg + 0.75 * g_cpu_state.ccd0_avg_mhz;
      g_cpu_state.ccd0_peak_mhz =
          0.25 * c0_mhz_peak + 0.75 * g_cpu_state.ccd0_peak_mhz;
      g_cpu_state.ccd1_avg_mhz =
          0.25 * raw_c1_avg + 0.75 * g_cpu_state.ccd1_avg_mhz;
      g_cpu_state.ccd1_peak_mhz =
          0.25 * c1_mhz_peak + 0.75 * g_cpu_state.ccd1_peak_mhz;
      for (int i = 0; i < total_cores; i++) {
        if (raw_mhz[i] > 0.0) {
          if (g_cpu_state.core_mhz[i] <= 0.0)
            g_cpu_state.core_mhz[i] = raw_mhz[i];
          else
            g_cpu_state.core_mhz[i] =
                0.25 * raw_mhz[i] + 0.75 * g_cpu_state.core_mhz[i];
        }
      }
    }
    out->average_clock_mhz = g_cpu_state.avg_mhz;
    out->peak_clock_mhz = g_cpu_state.peak_mhz;
    out->ccd0_avg_mhz = g_cpu_state.ccd0_avg_mhz;
    out->ccd0_peak_mhz = g_cpu_state.ccd0_peak_mhz;
    out->ccd1_avg_mhz = g_cpu_state.ccd1_avg_mhz;
    out->ccd1_peak_mhz = g_cpu_state.ccd1_peak_mhz;
    for (int i = 0; i < total_cores; i++)
      out->core_clock_mhz[i] = g_cpu_state.core_mhz[i];
    out->max_clock_mhz = (max_mhz > peak_mhz) ? max_mhz : 5700.0;
    printf_sn(out->clocks, sizeof(out->clocks),
              "%.0f MHz Avg  •  %.0f MHz Peak", out->average_clock_mhz,
              out->peak_clock_mhz);
  }

  if (g_cpu_state.temp_tctl_path[0] || g_cpu_state.temp_ccd0_path[0] ||
      g_cpu_state.temp_ccd1_path[0]) {
    double tctl = 0.0, tccd1 = 0.0, tccd2 = 0.0;
    bool has_tctl = false, has_c1 = false, has_c2 = false;
    char tbuf[64];
    char *tend = NULL;
    if (g_cpu_state.temp_tctl_path[0] &&
        cpu_read_line(g_cpu_state.temp_tctl_path, tbuf, sizeof(tbuf))) {
      long mc = strtol(tbuf, &tend, 10);
      if (tend != tbuf) {
        tctl = (double)mc / 1000.0;
        has_tctl = true;
      }
    }
    if (g_cpu_state.temp_ccd0_path[0] &&
        cpu_read_line(g_cpu_state.temp_ccd0_path, tbuf, sizeof(tbuf))) {
      tend = NULL;
      long mc = strtol(tbuf, &tend, 10);
      if (tend != tbuf) {
        tccd1 = (double)mc / 1000.0;
        has_c1 = true;
      }
    }
    if (g_cpu_state.temp_ccd1_path[0] &&
        cpu_read_line(g_cpu_state.temp_ccd1_path, tbuf, sizeof(tbuf))) {
      tend = NULL;
      long mc = strtol(tbuf, &tend, 10);
      if (tend != tbuf) {
        tccd2 = (double)mc / 1000.0;
        has_c2 = true;
      }
    }
    if (has_tctl) {
      tctl =
          cpu_ema(&g_cpu_state.has_tctl, &g_cpu_state.tctl_c, tctl, 0.25, step);
      out->has_temp_tctl = true;
      out->temp_tctl_c = tctl;
    }
    if (has_c1) {
      tccd1 =
          cpu_ema(&g_cpu_state.has_c1, &g_cpu_state.c1_c, tccd1, 0.25, step);
      out->has_temp_ccd0 = true;
      out->temp_ccd0_c = tccd1;
    }
    if (has_c2) {
      tccd2 =
          cpu_ema(&g_cpu_state.has_c2, &g_cpu_state.c2_c, tccd2, 0.25, step);
      out->has_temp_ccd1 = true;
      out->temp_ccd1_c = tccd2;
    }
    if (has_tctl && has_c1 && has_c2) {
      printf_sn(out->temperatures, sizeof(out->temperatures),
                "%.1f °C Tctl  •  %.1f °C CCD0  •  %.1f °C CCD1", tctl, tccd1,
                tccd2);
    } else if (has_tctl && has_c1) {
      printf_sn(out->temperatures, sizeof(out->temperatures),
                "%.1f °C Tctl  •  %.1f °C CCD0", tctl, tccd1);
    } else if (has_tctl) {
      printf_sn(out->temperatures, sizeof(out->temperatures), "%.1f °C Tctl",
                tctl);
    }
  }

  if (model) {
    if (model->aod_live.has_ppt) {
      double pwr = cpu_ema(&g_cpu_state.has_power, &g_cpu_state.power_w,
                           model->aod_live.ppt_val_w, 0.20, step);
      out->power_w = pwr;
      out->power_limit_w = model->aod_live.ppt_lim_w;
      if (model->aod_live.ppt_lim_w > 0.0) {
        printf_sn(out->power, sizeof(out->power), "%.1f W / %.0f W (PPT)", pwr,
                  model->aod_live.ppt_lim_w);
      } else {
        printf_sn(out->power, sizeof(out->power), "%.1f W (PPT)", pwr);
      }
    } else if (cpu_text_valid(model->ppt)) {
      double raw_w = 0.0, lim_w = 0.0;
      int matched = parse_ppt_pair(model->ppt, &raw_w, &lim_w);
      if (matched >= 1 && raw_w >= 0.0) {
        double pwr = cpu_ema(&g_cpu_state.has_power, &g_cpu_state.power_w,
                             raw_w, 0.20, step);
        out->power_w = pwr;
        if (matched == 2 && lim_w > 0.0) {
          out->power_limit_w = lim_w;
          printf_sn(out->power, sizeof(out->power), "%.1f W / %.0f W (PPT)",
                    pwr, lim_w);
        } else {
          printf_sn(out->power, sizeof(out->power), "%.1f W (PPT)", pwr);
        }
      } else {
        out->power_w = atof(model->ppt);
        printf_sn(out->power, sizeof(out->power), "%s (PPT)", model->ppt);
      }
    }

    if (model->connected) {
      const char *drv = cpu_text_valid(model->driver) ? model->driver : "N/A";
      const char *gov =
          cpu_text_valid(model->governor) ? model->governor : "N/A";
      const char *epp = cpu_text_valid(model->epp) ? model->epp : "N/A";
      bool boost_on = strcasecmp(model->boost, "ENABLED") == 0;
      printf_sn(out->profile, sizeof(out->profile),
                "%s  •  %s  •  %s  •  Boost %s", drv, gov, epp,
                boost_on ? "ON" : "OFF");
    }
  }
}
