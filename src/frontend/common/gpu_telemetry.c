#include "gpu_telemetry.h"

#include "libc.h"
#include "xui.h"

typedef struct {
  char card_name[32];
  char hwmon_path[512];
  long long last_ms;
  bool has_load;
  double load_pct;
  bool has_sclk;
  double sclk_mhz;
  bool has_mclk;
  double mclk_mhz;
  bool has_power;
  double power_w;

  /* One-time latched sensor availability to eliminate steady-state ENOENT
   * open() probes on iGPUs / cards lacking optional hwmon attributes. */
  bool caps_probed;
  bool cap_busy;
  bool cap_sclk;
  bool cap_mclk;
  bool cap_vram;
  const char *cap_pwr_attr;
  bool cap_pwr_cap;
  bool cap_t1;
  bool cap_t2;
  bool cap_t3;
  bool cap_fan;
  bool cap_pwm;
} gpuSMOOTH;

static gpuSMOOTH g_gpu_smooth[8];

static void copy_str(char *dst, size_t dst_sz, const char *src) {
  if (!dst || dst_sz == 0)
    return;
  if (!src) {
    dst[0] = '\0';
    return;
  }
  size_t len = strlen(src);
  if (len >= dst_sz)
    len = dst_sz - 1;
  memcpy(dst, src, len);
  dst[len] = '\0';
}

static bool read_line_trimmed(const char *path, char *out, size_t out_sz) {
  if (!path || !out || out_sz < 2)
    return false;
  int fd = open(path, O_RDONLY);
  if (fd < 0)
    return false;
  ssize_t n = read(fd, out, out_sz - 1);
  close(fd);
  if (n <= 0) {
    out[0] = '\0';
    return false;
  }
  out[n] = '\0';
  out[strcspn(out, "\r\n")] = '\0';
  return out[0] != '\0';
}

static bool read_ll_in(const char *dir, const char *file, long long *out) {
  if (!dir || !file || !out)
    return false;
  char path[640], buf[64];
  printf_sn(path, sizeof(path), "%s/%s", dir, file);
  if (!read_line_trimmed(path, buf, sizeof(buf)))
    return false;
  char *end = NULL;
  long val = strtol(buf, &end, 10);
  if (end == buf)
    return false;
  *out = (long long)val;
  return true;
}

static bool is_digits_only(const char *s) {
  if (!s || !s[0])
    return false;
  for (size_t i = 0; s[i]; i++) {
    if (s[i] < '0' || s[i] > '9')
      return false;
  }
  return true;
}

static long long clamp_ll(long long v, long long lo, long long hi) {
  if (v < lo)
    return lo;
  if (v > hi)
    return hi;
  return v;
}

static long long gpu_now_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
    return 0;
  return (long long)ts.tv_sec * 1000LL + (long long)(ts.tv_nsec / 1000000L);
}

static bool attr_readable(const char *dir, const char *file) {
  if (!dir || !dir[0] || !file || !file[0])
    return false;
  char path[640];
  printf_sn(path, sizeof(path), "%s/%s", dir, file);
  return access(path, R_OK) == 0;
}

static void gpu_probe_caps_once(gpuSMOOTH *slot, const char *dev_dir,
                                const char *hwmon_path) {
  if (!slot)
    return;
  if (slot->caps_probed && strcmp(slot->hwmon_path, hwmon_path) == 0)
    return;
  copy_str(slot->hwmon_path, sizeof(slot->hwmon_path), hwmon_path);
  slot->caps_probed = true;
  slot->cap_busy = attr_readable(dev_dir, "gpu_busy_percent");
  slot->cap_sclk = attr_readable(hwmon_path, "freq1_input");
  slot->cap_mclk = attr_readable(hwmon_path, "freq2_input");
  slot->cap_vram = attr_readable(dev_dir, "mem_info_vram_used") &&
                   attr_readable(dev_dir, "mem_info_vram_total");
  if (attr_readable(hwmon_path, "power1_average"))
    slot->cap_pwr_attr = "power1_average";
  else if (attr_readable(hwmon_path, "power1_input"))
    slot->cap_pwr_attr = "power1_input";
  else
    slot->cap_pwr_attr = NULL;
  slot->cap_pwr_cap = attr_readable(hwmon_path, "power1_cap");
  slot->cap_t1 = attr_readable(hwmon_path, "temp1_input");
  slot->cap_t2 = attr_readable(hwmon_path, "temp2_input");
  slot->cap_t3 = attr_readable(hwmon_path, "temp3_input");
  slot->cap_fan = attr_readable(hwmon_path, "fan1_input");
  slot->cap_pwm = attr_readable(hwmon_path, "pwm1");
}

static gpuSMOOTH *gpu_smooth_find(const char *card_name, long long now_ms,
                                  bool *should_step) {
  if (!card_name || !card_name[0]) {
    if (should_step)
      *should_step = false;
    return NULL;
  }
  gpuSMOOTH *slot = NULL;
  for (size_t i = 0; i < sizeof(g_gpu_smooth) / sizeof(g_gpu_smooth[0]); i++) {
    if (strcmp(g_gpu_smooth[i].card_name, card_name) == 0) {
      slot = &g_gpu_smooth[i];
      break;
    }
    if (!slot && !g_gpu_smooth[i].card_name[0])
      slot = &g_gpu_smooth[i];
  }
  if (!slot)
    slot = &g_gpu_smooth[0];

  if (strcmp(slot->card_name, card_name) != 0) {
    memset(slot, 0, sizeof(*slot));
    copy_str(slot->card_name, sizeof(slot->card_name), card_name);
  } else if (slot->last_ms > 0 && now_ms > slot->last_ms &&
             (now_ms - slot->last_ms) > 5000LL) {
    /* Reset EMA smoothing after idle gap while preserving hardware caps. */
    slot->last_ms = 0;
    slot->has_load = false;
    slot->has_sclk = false;
    slot->has_mclk = false;
    slot->has_power = false;
  }

  bool step = (slot->last_ms == 0) ||
              (now_ms >= slot->last_ms && (now_ms - slot->last_ms) >= 200LL);
  if (step)
    slot->last_ms = now_ms;
  if (should_step)
    *should_step = step;
  return slot;
}

static double gpu_ema(bool *has, double *state, double raw, double alpha,
                      bool step) {
  if (!*has) {
    *state = raw;
    *has = true;
  } else if (step) {
    *state = alpha * raw + (1.0 - alpha) * (*state);
  }
  return *state;
}

typedef struct {
  int fd;
  char buf[8192];
  size_t pos;
  size_t len;
  bool eof;
} lineREADER;

static void line_reader_init(lineREADER *r, int fd) {
  r->fd = fd;
  r->pos = 0;
  r->len = 0;
  r->eof = false;
}

static bool line_reader_next(lineREADER *r, char *line, size_t line_sz) {
  if (!r || !line || line_sz < 2)
    return false;
  size_t out = 0;
  bool got_any = false;
  for (;;) {
    if (r->pos >= r->len) {
      if (r->eof)
        break;
      ssize_t n;
      do {
        n = read(r->fd, r->buf, sizeof(r->buf));
      } while (n < 0 && errno == EINTR);
      if (n <= 0) {
        r->eof = true;
        break;
      }
      r->pos = 0;
      r->len = (size_t)n;
    }
    char c = r->buf[r->pos++];
    got_any = true;
    if (c == '\n')
      break;
    if (c != '\r' && out + 1 < line_sz)
      line[out++] = c;
  }
  if (!got_any) {
    line[0] = '\0';
    return false;
  }
  line[out] = '\0';
  return true;
}

static void trim_inplace(char *s) {
  if (!s)
    return;
  char *start = s;
  while (*start == ' ' || *start == '\t')
    start++;
  size_t len = strlen(start);
  while (len > 0 && (start[len - 1] == ' ' || start[len - 1] == '\t' ||
                     start[len - 1] == '\r' || start[len - 1] == '\n')) {
    len--;
  }
  if (start != s && len > 0)
    memmove(s, start, len);
  s[len] = '\0';
}

static bool parse_hex_u32(const char *s, uint32_t *out, const char **end_out) {
  if (!s || !out)
    return false;
  while (*s == ' ' || *s == '\t')
    s++;
  if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
    s += 2;
  if (!isxdigit((unsigned char)*s))
    return false;
  uint32_t val = 0;
  size_t digits = 0;
  while (isxdigit((unsigned char)*s)) {
    unsigned char c = (unsigned char)*s++;
    uint32_t d;
    if (c >= '0' && c <= '9')
      d = (uint32_t)(c - '0');
    else if (c >= 'a' && c <= 'f')
      d = (uint32_t)(c - 'a' + 10);
    else
      d = (uint32_t)(c - 'A' + 10);
    if (digits < 8)
      val = (val << 4) | d;
    digits++;
  }
  if (digits > 8)
    return false;
  *out = val;
  if (end_out)
    *end_out = s;
  return true;
}

static bool read_hex_attr(const char *dev_dir, const char *attr,
                          uint32_t *out) {
  char path[640], buf[64];
  printf_sn(path, sizeof(path), "%s/%s", dev_dir, attr);
  if (!read_line_trimmed(path, buf, sizeof(buf)))
    return false;
  return parse_hex_u32(buf, out, NULL);
}

typedef struct {
  bool has_vendor;
  bool has_device;
  bool has_revision;
  bool has_subsys_vendor;
  bool has_subsys_device;
  uint32_t vendor;
  uint32_t device;
  uint32_t revision;
  uint32_t subsys_vendor;
  uint32_t subsys_device;
} pciIDENTITY;

static void read_pci_identity(const char *card_name, char *slot_out,
                              size_t slot_sz, pciIDENTITY *ids) {
  copy_str(slot_out, slot_sz, "unknown");
  if (ids)
    memset(ids, 0, sizeof(*ids));

  char dev_dir[512], path[640];
  printf_sn(dev_dir, sizeof(dev_dir), "/sys/class/drm/%s/device", card_name);
  printf_sn(path, sizeof(path), "%s/uevent", dev_dir);

  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd >= 0) {
    char buf[4096];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n > 0) {
      buf[n] = '\0';
      char *line = buf;
      while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl)
          *nl = '\0';
        line[strcspn(line, "\r")] = '\0';
        if (strncmp(line, "PCI_SLOT_NAME=", 14) == 0) {
          copy_str(slot_out, slot_sz, line + 14);
        } else if (ids && strncmp(line, "PCI_ID=", 7) == 0) {
          const char *p = NULL;
          uint32_t v = 0, d = 0;
          if (parse_hex_u32(line + 7, &v, &p) && p && *p == ':' &&
              parse_hex_u32(p + 1, &d, NULL)) {
            ids->vendor = v;
            ids->device = d;
            ids->has_vendor = true;
            ids->has_device = true;
          }
        } else if (ids && strncmp(line, "PCI_SUBSYS_ID=", 14) == 0) {
          const char *p = NULL;
          uint32_t sv = 0, sd = 0;
          if (parse_hex_u32(line + 14, &sv, &p) && p && *p == ':' &&
              parse_hex_u32(p + 1, &sd, NULL)) {
            ids->subsys_vendor = sv;
            ids->subsys_device = sd;
            ids->has_subsys_vendor = true;
            ids->has_subsys_device = true;
          }
        }
        line = nl ? (nl + 1) : NULL;
      }
    }
  }

  if (!ids)
    return;
  if (!ids->has_vendor)
    ids->has_vendor = read_hex_attr(dev_dir, "vendor", &ids->vendor);
  if (!ids->has_device)
    ids->has_device = read_hex_attr(dev_dir, "device", &ids->device);
  if (!ids->has_subsys_vendor)
    ids->has_subsys_vendor =
        read_hex_attr(dev_dir, "subsystem_vendor", &ids->subsys_vendor);
  if (!ids->has_subsys_device)
    ids->has_subsys_device =
        read_hex_attr(dev_dir, "subsystem_device", &ids->subsys_device);

  ids->has_revision = read_hex_attr(dev_dir, "revision", &ids->revision);
  if (!ids->has_revision) {
    printf_sn(path, sizeof(path), "%s/config", dev_dir);
    int cfd = open(path, O_RDONLY | O_CLOEXEC);
    if (cfd >= 0) {
      unsigned char cfg[16];
      ssize_t cn = read(cfd, cfg, sizeof(cfg));
      close(cfd);
      if (cn >= 9) {
        ids->revision = (uint32_t)cfg[8];
        ids->has_revision = true;
      }
    }
  }
}

static bool lookup_amdgpu_ids(const pciIDENTITY *ids, char *out,
                              size_t out_sz) {
  if (!ids || !ids->has_device || !out || out_sz < 2)
    return false;
  if (ids->has_vendor && ids->vendor != 0x1002U)
    return false;

  static const char *const k_paths[] = {
      "/usr/share/libdrm/amdgpu.ids",
      "/usr/local/share/libdrm/amdgpu.ids",
      "/usr/share/drm/amdgpu.ids",
  };
  int fd = -1;
  for (size_t i = 0; i < sizeof(k_paths) / sizeof(k_paths[0]); i++) {
    fd = open(k_paths[i], O_RDONLY | O_CLOEXEC);
    if (fd >= 0)
      break;
  }
  if (fd < 0)
    return false;

  lineREADER r;
  line_reader_init(&r, fd);
  char line[512];
  char fallback[160] = {0};
  bool has_fallback = false;
  bool fallback_unique = true;
  bool found_exact = false;

  while (line_reader_next(&r, line, sizeof(line))) {
    const char *p = line;
    while (*p == ' ' || *p == '\t')
      p++;
    if (*p == '\0' || *p == '#')
      continue;

    uint32_t dev = 0, rev = 0;
    if (!parse_hex_u32(p, &dev, &p))
      continue;
    while (*p == ' ' || *p == '\t')
      p++;
    if (*p != ',')
      continue;
    p++;
    if (!parse_hex_u32(p, &rev, &p))
      continue;
    while (*p == ' ' || *p == '\t')
      p++;
    if (*p != ',')
      continue;
    p++;

    char name[160];
    copy_str(name, sizeof(name), p);
    trim_inplace(name);
    if (!name[0])
      continue;

    if (dev != ids->device)
      continue;
    if (ids->has_revision && rev == ids->revision) {
      copy_str(out, out_sz, name);
      found_exact = true;
      break;
    }
    if (!has_fallback) {
      copy_str(fallback, sizeof(fallback), name);
      has_fallback = true;
    } else if (strcmp(fallback, name) != 0) {
      fallback_unique = false;
    }
  }
  close(fd);

  if (found_exact)
    return true;
  if (has_fallback && fallback_unique && fallback[0]) {
    copy_str(out, out_sz, fallback);
    return true;
  }
  return false;
}

static void format_pci_device_name(const char *raw, uint32_t vendor_id,
                                   char *out, size_t out_sz) {
  char picked[160];
  picked[0] = '\0';

  const char *lb = strchr(raw, '[');
  const char *rb = lb ? strchr(lb + 1, ']') : NULL;
  if (lb && rb && rb > lb + 1) {
    size_t len = (size_t)(rb - (lb + 1));
    if (len >= sizeof(picked))
      len = sizeof(picked) - 1;
    memcpy(picked, lb + 1, len);
    picked[len] = '\0';
    trim_inplace(picked);
  }
  if (!picked[0]) {
    copy_str(picked, sizeof(picked), raw);
    trim_inplace(picked);
  }

  if (vendor_id == 0x1002U &&
      !(strncasecmp(picked, "AMD", 3) == 0 &&
        (picked[3] == '\0' || picked[3] == ' ' || picked[3] == '-'))) {
    printf_sn(out, out_sz, "AMD %s", picked);
  } else {
    copy_str(out, out_sz, picked);
  }
}

static bool lookup_pci_ids(const pciIDENTITY *ids, bool is_discrete, char *out,
                           size_t out_sz) {
  if (!ids || !ids->has_vendor || !ids->has_device || !out || out_sz < 2)
    return false;

  static const char *const k_paths[] = {
      "/var/lib/pciutils/pci.ids",
      "/usr/share/hwdata/pci.ids",
      "/usr/share/misc/pci.ids",
      "/usr/share/pci.ids",
      "/usr/local/share/pci.ids",
  };
  int fd = -1;
  for (size_t i = 0; i < sizeof(k_paths) / sizeof(k_paths[0]); i++) {
    fd = open(k_paths[i], O_RDONLY | O_CLOEXEC);
    if (fd >= 0)
      break;
  }
  if (fd < 0)
    return false;

  lineREADER r;
  line_reader_init(&r, fd);
  char line[512];
  bool in_vendor = false;
  bool in_device = false;
  char dev_name[160] = {0};
  char subsys_name[160] = {0};

  while (line_reader_next(&r, line, sizeof(line))) {
    if (line[0] == '\0' || line[0] == '#')
      continue;
    if (line[0] == 'C' && (line[1] == ' ' || line[1] == '\t'))
      break;

    if (line[0] != '\t') {
      if (in_vendor)
        break;
      const char *p = NULL;
      uint32_t v = 0;
      if (parse_hex_u32(line, &v, &p) && p && (*p == ' ' || *p == '\t') &&
          v == ids->vendor) {
        in_vendor = true;
      }
      continue;
    }

    if (!in_vendor)
      continue;

    if (line[1] != '\t') {
      if (in_device)
        break;
      const char *p = NULL;
      uint32_t d = 0;
      if (parse_hex_u32(line + 1, &d, &p) && p && (*p == ' ' || *p == '\t') &&
          d == ids->device) {
        copy_str(dev_name, sizeof(dev_name), p);
        trim_inplace(dev_name);
        in_device = true;
      }
      continue;
    }

    if (in_device && line[2] != '\t' && ids->has_subsys_vendor &&
        ids->has_subsys_device) {
      const char *p = NULL;
      uint32_t sv = 0, sd = 0;
      if (parse_hex_u32(line + 2, &sv, &p) && p && (*p == ' ' || *p == '\t') &&
          parse_hex_u32(p, &sd, &p) && p && (*p == ' ' || *p == '\t') &&
          sv == ids->subsys_vendor && sd == ids->subsys_device) {
        copy_str(subsys_name, sizeof(subsys_name), p);
        trim_inplace(subsys_name);
        break;
      }
    }
  }
  close(fd);

  if (is_discrete && subsys_name[0] && dev_name[0] && strchr(dev_name, '/')) {
    copy_str(out, out_sz, subsys_name);
    return true;
  }
  if (dev_name[0]) {
    format_pci_device_name(dev_name, ids->vendor, out, out_sz);
    return out[0] != '\0';
  }
  if (subsys_name[0]) {
    copy_str(out, out_sz, subsys_name);
    return true;
  }
  return false;
}

static bool resolve_gpu_device_name(const char *card_name,
                                    const pciIDENTITY *ids, bool is_discrete,
                                    char *out, size_t out_sz) {
  if (!card_name || !out || out_sz < 2)
    return false;

  char path[640], sys_name[160];
  printf_sn(path, sizeof(path), "/sys/class/drm/%s/device/product_name",
            card_name);
  if (read_line_trimmed(path, sys_name, sizeof(sys_name))) {
    trim_inplace(sys_name);
    if (sys_name[0] && strcasecmp(sys_name, "N/A") != 0 &&
        strcasecmp(sys_name, "unknown") != 0 &&
        strcasecmp(sys_name, "none") != 0) {
      copy_str(out, out_sz, sys_name);
      return true;
    }
  }

  if (lookup_amdgpu_ids(ids, out, out_sz))
    return true;

  if (lookup_pci_ids(ids, is_discrete, out, out_sz))
    return true;

  return false;
}

static int cmp_gpu_device(const gpuDEVICE *ga, const gpuDEVICE *gb) {
  int ca = atoi(ga->card_name + 4);
  int cb = atoi(gb->card_name + 4);
  if (ca != cb)
    return (ca < cb) ? -1 : 1;
  return strcmp(ga->hwmon_path, gb->hwmon_path);
}

static void sort_gpu_devices(gpuDEVICE *devices, size_t count) {
  for (size_t i = 1; i < count; i++) {
    gpuDEVICE key = devices[i];
    size_t j = i;
    while (j > 0 && cmp_gpu_device(&key, &devices[j - 1]) < 0) {
      devices[j] = devices[j - 1];
      j--;
    }
    devices[j] = key;
  }
}

static void discover_card_hwmon(const char *card_name, gpuDEVICE *out,
                                size_t max_devices, size_t *count) {
  char hwmon_base[512];
  printf_sn(hwmon_base, sizeof(hwmon_base), "/sys/class/drm/%s/device/hwmon",
            card_name);
#if defined(GUI_BUILD) || defined(SYSTEM_LIBC_BUILD)
  DIR *hw_dir = opendir(hwmon_base);
  if (!hw_dir)
    return;
  const struct dirent *he;
  while ((he = readdir(hw_dir)) != NULL && *count < max_devices) {
    const char *hname = he->d_name;
#else
  int hfd = open(hwmon_base, O_RDONLY);
  if (hfd < 0)
    return;
  char hbuf[2048];
  int hn;
  while ((hn = getdents64((unsigned int)hfd, (struct linux_dirent64 *)hbuf,
                          sizeof(hbuf))) > 0 &&
         *count < max_devices) {
    for (int hp = 0; hp < hn && *count < max_devices;) {
      struct linux_dirent64 *he = (struct linux_dirent64 *)(hbuf + hp);
      hp += he->d_reclen;
      const char *hname = he->d_name;
#endif
    if (strncmp(hname, "hwmon", 5) != 0 || !is_digits_only(hname + 5))
      continue;
    char name_path[640], drv_name[64];
    printf_sn(name_path, sizeof(name_path), "%s/%s/name", hwmon_base, hname);
    if (!read_line_trimmed(name_path, drv_name, sizeof(drv_name)) ||
        strcmp(drv_name, "amdgpu") != 0)
      continue;

    gpuDEVICE info;
    memset(&info, 0, sizeof(info));
    printf_sn(info.hwmon_path, sizeof(info.hwmon_path), "%s/%s", hwmon_base,
              hname);
    copy_str(info.card_name, sizeof(info.card_name), card_name);
    pciIDENTITY pci_ids;
    read_pci_identity(card_name, info.pci_slot, sizeof(info.pci_slot),
                      &pci_ids);

    char fan_path[640], cap_path[640];
    printf_sn(fan_path, sizeof(fan_path), "%s/fan1_input", info.hwmon_path);
    printf_sn(cap_path, sizeof(cap_path), "%s/power1_cap", info.hwmon_path);
    info.is_discrete =
        (access(fan_path, R_OK) == 0 || access(cap_path, R_OK) == 0);
    if (!resolve_gpu_device_name(card_name, &pci_ids, info.is_discrete,
                                 info.label, sizeof(info.label))) {
      printf_sn(info.label, sizeof(info.label), "AMD GPU (%s)",
                info.is_discrete ? "Discrete" : "Integrated");
    }

    out[(*count)++] = info;
#if defined(GUI_BUILD) || defined(SYSTEM_LIBC_BUILD)
  }
  closedir(hw_dir);
#else
    }
  }
  close(hfd);
#endif
}

size_t gpu_telemetry_discover(gpuDEVICE *out, size_t max_devices,
                              unsigned *preferred_out) {
  if (preferred_out)
    *preferred_out = 0;
  if (!out || max_devices == 0)
    return 0;

  static bool s_discovered = false;
  static gpuDEVICE s_devices[16];
  static size_t s_count = 0;
  static unsigned s_preferred = 0;

  if (!s_discovered) {
    s_discovered = true;
    s_count = 0;
    s_preferred = 0;
    const size_t cap = sizeof(s_devices) / sizeof(s_devices[0]);
#if defined(GUI_BUILD) || defined(SYSTEM_LIBC_BUILD)
    DIR *drm_dir = opendir("/sys/class/drm");
    if (drm_dir) {
      const struct dirent *de;
      while ((de = readdir(drm_dir)) != NULL && s_count < cap) {
        const char *cname = de->d_name;
#else
    int dfd = open("/sys/class/drm", O_RDONLY | O_CLOEXEC);
    if (dfd >= 0) {
      char dbuf[4096];
      int dn;
      while ((dn = getdents64((unsigned int)dfd, (struct linux_dirent64 *)dbuf,
                              sizeof(dbuf))) > 0 &&
             s_count < cap) {
        for (int dp = 0; dp < dn && s_count < cap;) {
          struct linux_dirent64 *de = (struct linux_dirent64 *)(dbuf + dp);
          dp += de->d_reclen;
          const char *cname = de->d_name;
#endif
        if (strncmp(cname, "card", 4) != 0 || !is_digits_only(cname + 4))
          continue;
        discover_card_hwmon(cname, s_devices, cap, &s_count);
#if defined(GUI_BUILD) || defined(SYSTEM_LIBC_BUILD)
      }
      closedir(drm_dir);
    }
#else
        }
      }
      close(dfd);
    }
#endif

    if (s_count > 1) {
      sort_gpu_devices(s_devices, s_count);
      char orig_labels[16][sizeof(s_devices[0].label)];
      for (size_t i = 0; i < s_count; i++)
        copy_str(orig_labels[i], sizeof(orig_labels[i]), s_devices[i].label);
      for (size_t i = 0; i < s_count; i++) {
        unsigned seen_before = 0;
        bool has_dup = false;
        for (size_t j = 0; j < s_count; j++) {
          if (j == i)
            continue;
          if (strcmp(orig_labels[i], orig_labels[j]) == 0) {
            has_dup = true;
            if (j < i)
              seen_before++;
          }
        }
        if (has_dup) {
          printf_sn(s_devices[i].label, sizeof(s_devices[i].label), "%s (#%u)",
                    orig_labels[i], seen_before + 1U);
        }
      }
    }
    for (size_t i = 0; i < s_count; i++) {
      if (s_devices[i].is_discrete) {
        s_preferred = (unsigned)i;
        break;
      }
    }
  }

  size_t copy_n = (s_count < max_devices) ? s_count : max_devices;
  for (size_t i = 0; i < copy_n; i++)
    out[i] = s_devices[i];
  if (preferred_out)
    *preferred_out = (s_preferred < copy_n) ? s_preferred : 0;
  return copy_n;
}

void gpu_telemetry_sample(const gpuDEVICE *gpu, gpuSAMPLE *out) {
  if (!out)
    return;
  memset(out, 0, sizeof(*out));
  copy_str(out->load, sizeof(out->load), "N/A");
  copy_str(out->clocks, sizeof(out->clocks), "N/A");
  copy_str(out->memory, sizeof(out->memory), "N/A");
  copy_str(out->power, sizeof(out->power), "N/A");
  copy_str(out->temperatures, sizeof(out->temperatures), "N/A");
  copy_str(out->fan, sizeof(out->fan), "N/A");
  if (!gpu)
    return;

  char dev_dir[512];
  printf_sn(dev_dir, sizeof(dev_dir), "/sys/class/drm/%s/device",
            gpu->card_name);

  bool step = true;
  gpuSMOOTH *sm = gpu_smooth_find(gpu->card_name, gpu_now_ms(), &step);
  if (sm)
    gpu_probe_caps_once(sm, dev_dir, gpu->hwmon_path);

  long long busy = 0;
  if ((!sm || sm->cap_busy) &&
      read_ll_in(dev_dir, "gpu_busy_percent", &busy)) {
    long long clamped = clamp_ll(busy, 0, 100);
    double load_sm =
        sm ? gpu_ema(&sm->has_load, &sm->load_pct, (double)clamped, 0.30, step)
           : (double)clamped;
    out->load_percent = load_sm;
    printf_sn(out->load, sizeof(out->load), "%lld%%",
              (long long)(load_sm + 0.5));
  }

  long long sclk = 0, mclk = 0;
  bool has_sclk =
      (!sm || sm->cap_sclk) && read_ll_in(gpu->hwmon_path, "freq1_input", &sclk);
  bool has_mclk =
      (!sm || sm->cap_mclk) && read_ll_in(gpu->hwmon_path, "freq2_input", &mclk);
  double sclk_sm = 0.0, mclk_sm = 0.0;
  if (has_sclk) {
    double sclk_raw = (double)sclk / 1000000.0;
    sclk_sm = sm ? gpu_ema(&sm->has_sclk, &sm->sclk_mhz, sclk_raw, 0.30, step)
                 : sclk_raw;
    out->sclk_mhz = sclk_sm;
  }
  if (has_mclk) {
    double mclk_raw = (double)mclk / 1000000.0;
    mclk_sm = sm ? gpu_ema(&sm->has_mclk, &sm->mclk_mhz, mclk_raw, 0.30, step)
                 : mclk_raw;
  }
  long long sclk_disp = (long long)(sclk_sm + 0.5);
  long long mclk_disp = (long long)(mclk_sm + 0.5);
  if (has_sclk && has_mclk) {
    if (gpu->is_discrete) {
      printf_sn(out->clocks, sizeof(out->clocks),
                "%lld MHz (Core) / %lld MHz (%lld MHz eff. VRAM)", sclk_disp,
                mclk_disp, mclk_disp * 2LL);
    } else {
      printf_sn(out->clocks, sizeof(out->clocks),
                "%lld MHz (Core) / %lld MHz (VRAM)", sclk_disp, mclk_disp);
    }
  } else if (has_sclk) {
    printf_sn(out->clocks, sizeof(out->clocks), "%lld MHz (Core)", sclk_disp);
  }

  long long vram_used = 0, vram_tot = 0;
  if ((!sm || sm->cap_vram) &&
      read_ll_in(dev_dir, "mem_info_vram_used", &vram_used) &&
      read_ll_in(dev_dir, "mem_info_vram_total", &vram_tot) && vram_tot > 0) {
    out->vram_used_gib = (double)vram_used / 1073741824.0;
    out->vram_total_gib = (double)vram_tot / 1073741824.0;
    if (vram_tot >= 1073741824LL) {
      printf_sn(out->memory, sizeof(out->memory), "%.2f / %.2f GiB",
                out->vram_used_gib, out->vram_total_gib);
    } else {
      printf_sn(out->memory, sizeof(out->memory), "%lld / %lld MiB",
                vram_used / 1048576LL, vram_tot / 1048576LL);
    }
  }

  long long pwr_uw = 0, cap_uw = 0;
  bool has_pwr = false;
  if (sm) {
    if (sm->cap_pwr_attr)
      has_pwr = read_ll_in(gpu->hwmon_path, sm->cap_pwr_attr, &pwr_uw);
  } else {
    has_pwr = read_ll_in(gpu->hwmon_path, "power1_average", &pwr_uw) ||
              read_ll_in(gpu->hwmon_path, "power1_input", &pwr_uw);
  }
  bool has_cap = (!sm || sm->cap_pwr_cap) &&
                 read_ll_in(gpu->hwmon_path, "power1_cap", &cap_uw);
  if (has_pwr) {
    double pwr_raw = (double)pwr_uw / 1000000.0;
    out->power_w =
        sm ? gpu_ema(&sm->has_power, &sm->power_w, pwr_raw, 0.20, step)
           : pwr_raw;
  }
  if (has_cap && cap_uw > 0)
    out->power_cap_w = (double)cap_uw / 1000000.0;
  if (has_pwr && has_cap && cap_uw > 0) {
    printf_sn(out->power, sizeof(out->power), "%.1f W / %.0f W", out->power_w,
              out->power_cap_w);
  } else if (has_pwr) {
    printf_sn(out->power, sizeof(out->power), "%.1f W", out->power_w);
  }

  long long t1 = 0, t2 = 0, t3 = 0;
  bool has_t1 =
      (!sm || sm->cap_t1) && read_ll_in(gpu->hwmon_path, "temp1_input", &t1);
  bool has_t2 =
      (!sm || sm->cap_t2) && read_ll_in(gpu->hwmon_path, "temp2_input", &t2);
  bool has_t3 =
      (!sm || sm->cap_t3) && read_ll_in(gpu->hwmon_path, "temp3_input", &t3);
  double t_edge = has_t1 ? (double)t1 / 1000.0 : 0.0;
  double t_hot = has_t2 ? (double)t2 / 1000.0 : 0.0;
  double t_mem = has_t3 ? (double)t3 / 1000.0 : 0.0;
  out->temperature_c = t_edge;
  out->temp_hotspot_c = t_hot;
  if (has_t1 && has_t2 && has_t3) {
    printf_sn(out->temperatures, sizeof(out->temperatures),
              "%.0f °C Edge  •  %.0f °C Hotspot  •  %.0f °C Mem", t_edge, t_hot,
              t_mem);
  } else if (has_t1 && has_t2) {
    printf_sn(out->temperatures, sizeof(out->temperatures),
              "%.1f °C Edge  •  %.1f °C Hotspot", t_edge, t_hot);
  } else if (has_t1) {
    printf_sn(out->temperatures, sizeof(out->temperatures), "%.1f °C Edge",
              t_edge);
  }

  long long fan_rpm = 0, pwm_raw = 0;
  bool has_fan =
      (!sm || sm->cap_fan) && read_ll_in(gpu->hwmon_path, "fan1_input", &fan_rpm);
  bool has_pwm =
      (!sm || sm->cap_pwm) && read_ll_in(gpu->hwmon_path, "pwm1", &pwm_raw);
  if (has_pwm)
    out->fan_pct = (double)clamp_ll((pwm_raw * 100 + 127) / 255, 0, 100);
  if (has_fan && has_pwm) {
    long long pct = clamp_ll((pwm_raw * 100 + 127) / 255, 0, 100);
    if (fan_rpm == 0 && pct == 0)
      copy_str(out->fan, sizeof(out->fan), "0 RPM (Zero-RPM Idle)");
    else
      printf_sn(out->fan, sizeof(out->fan), "%lld RPM (%lld%%)", fan_rpm, pct);
  } else if (has_fan) {
    printf_sn(out->fan, sizeof(out->fan), "%lld RPM", fan_rpm);
  } else if (has_pwm) {
    long long pct = clamp_ll((pwm_raw * 100 + 127) / 255, 0, 100);
    printf_sn(out->fan, sizeof(out->fan), "%lld%%", pct);
  } else if (!gpu->is_discrete) {
    copy_str(out->fan, sizeof(out->fan), "Passive / Shared");
  }
}
