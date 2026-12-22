#include "ycruncher.h"

#include "ipc.h"
#include "libc.h"
#include "xui.h"

#ifndef DIR_BIN
#define DIR_BIN "/etc/x3d-toggle.d"
#endif

#define YC_TELEMETRY_MIN_INTERVAL_NS (83LL * 1000LL * 1000LL) /* ~12 Hz cap */
#define YC_MAX_ARGS 96

static const char *const k_mode_labels[YC_MODE_COUNT] = {
    "Benchmark Pi",
    "Custom Compute (Constant)",
    "Component Stress Tester",
    "BBP Digit Extractor",
    "Digit Viewer / Verify",
    "System Info / I/O Benchmark",
};

static const char *const k_priority_labels[YC_PRIO_COUNT] = {
    "Idle",         "Below Normal", "Normal",
    "Above Normal", "High",         "Realtime",
};

static const char *const k_bench_sizes[] = {
    "25M",  "50M",  "100M", "250M", "500M", "1B",   "2.5B",
    "5B",   "10B",  "25B",  "50B",  "100B", "250B", "500B",
    "1T",   "2.5T", "5T",   "10T",  "25T",  "50T",  "100T",
};

static const char *const k_bench_cli_sizes[] = {
    "25m",  "50m",  "100m", "250m", "500m", "1b",   "2.5b",
    "5b",   "10b",  "25b",  "50b",  "100b", "250b", "500b",
    "1t",   "2.5t", "5t",   "10t",  "25t",  "50t",  "100t",
};

static const char *const k_constant_labels[YC_CONST_COUNT] = {
    "Pi (Chudnovsky)",
    "Pi (Ramanujan)",
    "e (Euler's Number)",
    "Sqrt(2)",
    "Sqrt(3)",
    "Sqrt(5)",
    "Sqrt(N)",
    "Golden Ratio (Phi)",
    "ln(2)",
    "ln(10)",
    "Zeta(3) (Apery's Constant)",
    "Catalan's Constant",
    "Euler-Mascheroni Constant (Gamma)",
    "Lemniscate Constant",
};

typedef struct {
  const char *code;
  const char *cli_token;
  const char *label;
  uint32_t bit;
} ycSTRESS_ITEM;

static const ycSTRESS_ITEM k_stress_tests[] = {
    {"BKT",   "BKT",   "BKT",   YC_TEST_BKT},
    {"BBP",   "BBP",   "BBP",   YC_TEST_BBP},
    {"SFTv4", "SFTv4", "SFTv4", YC_TEST_SFTV4},
    {"SNT",   "SNT",   "SNT",   YC_TEST_SNT},
    {"SVT",   "SVT",   "SVT",   YC_TEST_SVT},
    {"FFTv4", "FFTv4", "FFTv4", YC_TEST_FFTV4},
    {"N63",   "N63",   "N63",   YC_TEST_N63},
    {"VT3",   "VT3",   "VT3",   YC_TEST_VT3},
};

static int g_build_verified_override = -1;

struct ycSESSION {
  ycLOG_CALLBACK on_log;
  ycTELEMETRY_CALLBACK on_telemetry;
  void *userdata;

  ycSTATE state;
  ycCONFIG cfg;
  ycTELEMETRY telemetry;

  pid_t child_pid;
  int pipe_fd;
  int slave_fd;
  uint16_t slave_port;
  bool slave_mode_attempt;
  bool slave_use_acfg;
  bool slave_connected;
  bool slave_cmd_sent;
  bool slave_unsupported_seen;
  bool fallback_attempted;
  bool abort_requested;
  bool running;

  struct timespec start_ts;
  struct timespec last_emit_ts;
  char line_buf[2048];
  size_t line_len;
  char json_buf[4096];
  size_t json_len;
};

/* ---------- Freestanding Internal Helpers (libc.h + xui.h only) ---------- */

static void copy_str(char *dst, size_t dst_size, const char *src) {
  if (!dst || dst_size == 0)
    return;
  if (!src) {
    dst[0] = '\0';
    return;
  }
  size_t len = strlen(src);
  if (len >= dst_size)
    len = dst_size - 1;
  memcpy(dst, src, len);
  dst[len] = '\0';
}

static char *trim_inplace(char *text) {
  if (!text)
    return NULL;
  while (*text && isspace((unsigned char)*text))
    text++;
  size_t len = strlen(text);
  while (len > 0 && isspace((unsigned char)text[len - 1]))
    text[--len] = '\0';
  return text;
}

static double parse_relaxed_double(const char *s) {
  if (!s)
    return 0.0;
  /* Handles leading-dot floats like ".75" or "-.5" that strict parsers reject */
  while (*s == ' ' || *s == '\t')
    s++;
  return atof(s);
}

void yc_strip_ansi(char *text) {
  if (!text)
    return;
  char *r = text;
  char *w = text;
  while (*r) {
    if ((unsigned char)*r == 0x1B) {
      r++;
      if (*r == '[') {
        r++;
        while (*r && !((*r >= '@' && *r <= '~')))
          r++;
        if (*r)
          r++;
      } else if (*r == ']') {
        r++;
        while (*r && *r != '\a' && !((unsigned char)*r == 0x1B && r[1] == '\\'))
          r++;
        if (*r == '\a')
          r++;
        else if ((unsigned char)*r == 0x1B && r[1] == '\\')
          r += 2;
      } else if (*r) {
        r++;
      }
      continue;
    }
    *w++ = *r++;
  }
  *w = '\0';
}

static const char *str_find_ci(const char *haystack, const char *needle) {
  if (!haystack || !needle || !needle[0])
    return NULL;
  size_t nlen = strlen(needle);
  for (const char *p = haystack; *p; p++) {
    if (strncasecmp(p, needle, nlen) == 0)
      return p;
  }
  return NULL;
}

static void sleep_ms(unsigned ms) {
  struct timespec ts;
  ts.tv_sec = (time_t)(ms / 1000U);
  ts.tv_nsec = (long)((ms % 1000U) * 1000000UL);
  (void)nanosleep(&ts, NULL);
}

static bool write_all(int fd, const char *buf, size_t len) {
  size_t off = 0;
  while (off < len) {
    ssize_t w = write(fd, buf + off, len - off);
    if (w < 0) {
      if (errno == EINTR)
        continue;
      return false;
    }
    off += (size_t)w;
  }
  return true;
}

static ssize_t read_entire_file(const char *path, char *out, size_t out_size) {
  if (!path || !path[0] || !out || out_size < 2)
    return -1;
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return -1;
  size_t total = 0;
  while (total + 1 < out_size) {
    ssize_t n = read(fd, out + total, out_size - 1 - total);
    if (n > 0) {
      total += (size_t)n;
    } else if (n == 0) {
      break;
    } else if (errno != EINTR) {
      close(fd);
      return -1;
    }
  }
  close(fd);
  out[total] = '\0';
  return (ssize_t)total;
}

static void resolve_symlink_target(const char *path, char *out,
                                   size_t out_size) {
  copy_str(out, out_size, path);
  if (!path || !path[0] || !out || out_size < 2)
    return;
  char current[YC_PATH_MAX];
  copy_str(current, sizeof(current), path);
  for (int depth = 0; depth < 16; depth++) {
    char linkbuf[YC_PATH_MAX];
    ssize_t n = readlink(current, linkbuf, sizeof(linkbuf) - 1);
    if (n <= 0)
      break;
    linkbuf[n] = '\0';
    if (linkbuf[0] == '/') {
      copy_str(current, sizeof(current), linkbuf);
    } else {
      char dir[YC_PATH_MAX];
      copy_str(dir, sizeof(dir), current);
      char *slash = strrchr(dir, '/');
      if (slash) {
        *slash = '\0';
        printf_sn(current, sizeof(current), "%s/%s", dir, linkbuf);
      } else {
        copy_str(current, sizeof(current), linkbuf);
      }
    }
  }
  copy_str(out, out_size, current);
}

static void json_escape(const char *src, char *dst, size_t dst_size) {
  if (!dst || dst_size == 0)
    return;
  if (!src) {
    dst[0] = '\0';
    return;
  }
  size_t out = 0;
  for (const unsigned char *p = (const unsigned char *)src;
       *p && out + 2 < dst_size; p++) {
    if (*p == '"' || *p == '\\') {
      dst[out++] = '\\';
      dst[out++] = (char)*p;
    } else if (*p == '\n') {
      dst[out++] = '\\';
      dst[out++] = 'n';
    } else if (*p == '\r') {
      dst[out++] = '\\';
      dst[out++] = 'r';
    } else if (*p == '\t') {
      dst[out++] = '\\';
      dst[out++] = 't';
    } else if (*p >= 0x20) {
      dst[out++] = (char)*p;
    }
  }
  dst[out] = '\0';
}

static bool mkdir_p(const char *path, mode_t mode) {
  if (!path || !path[0])
    return false;
  char tmp[YC_PATH_MAX];
  copy_str(tmp, sizeof(tmp), path);
  size_t len = strlen(tmp);
  if (len == 0)
    return false;
  while (len > 1 && tmp[len - 1] == '/')
    tmp[--len] = '\0';
  for (char *p = tmp + 1; *p; p++) {
    if (*p == '/') {
      *p = '\0';
      if (mkdir(tmp, mode) != 0 && errno != EEXIST)
        return false;
      *p = '/';
    }
  }
  if (mkdir(tmp, mode) != 0 && errno != EEXIST)
    return false;
  return true;
}

static double elapsed_since(const struct timespec *start) {
  struct timespec now;
  if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    return 0.0;
  double sec = (double)(now.tv_sec - start->tv_sec);
  double nsec = (double)(now.tv_nsec - start->tv_nsec) / 1e9;
  double total = sec + nsec;
  return total < 0.0 ? 0.0 : total;
}

static bool should_emit_telemetry(ycSESSION *session, bool force) {
  if (!session)
    return false;
  if (force) {
    clock_gettime(CLOCK_MONOTONIC, &session->last_emit_ts);
    return true;
  }
  struct timespec now;
  if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    return true;
  long long diff_ns =
      (long long)(now.tv_sec - session->last_emit_ts.tv_sec) * 1000000000LL +
      (long long)(now.tv_nsec - session->last_emit_ts.tv_nsec);
  if (diff_ns >= YC_TELEMETRY_MIN_INTERVAL_NS) {
    session->last_emit_ts = now;
    return true;
  }
  return false;
}

static void emit_telemetry(ycSESSION *session, bool force) {
  if (!session || !session->on_telemetry)
    return;
  if (session->running)
    session->telemetry.elapsed_sec = elapsed_since(&session->start_ts);
  if (should_emit_telemetry(session, force))
    session->on_telemetry(&session->telemetry, session->userdata);
}

static void emit_log(ycSESSION *session, const char *text, size_t len) {
  if (!session || !session->on_log || !text || len == 0)
    return;
  session->on_log(text, len, session->userdata);
}

/* ---------- Option Metadata ---------- */

size_t yc_bench_size_count(void) {
  return sizeof(k_bench_sizes) / sizeof(k_bench_sizes[0]);
}

const char *const *yc_bench_size_labels(void) { return k_bench_sizes; }

size_t yc_constant_count(void) { return YC_CONST_COUNT; }

const char *const *yc_constant_labels(void) { return k_constant_labels; }

size_t yc_stress_test_count(void) {
  return sizeof(k_stress_tests) / sizeof(k_stress_tests[0]);
}

const char *yc_stress_test_code(size_t index) {
  if (index >= yc_stress_test_count())
    return "";
  return k_stress_tests[index].code;
}

const char *yc_stress_test_label(size_t index) {
  if (index >= yc_stress_test_count())
    return "";
  return k_stress_tests[index].label;
}

size_t yc_priority_count(void) { return YC_PRIO_COUNT; }

const char *const *yc_priority_labels(void) { return k_priority_labels; }

size_t yc_mode_count(void) { return YC_MODE_COUNT; }

const char *const *yc_mode_labels(void) { return k_mode_labels; }

const char *yc_stage_name(ycSTAGE stage) {
  switch (stage) {
  case YC_STAGE_IDLE:
    return "Idle";
  case YC_STAGE_DISPATCH:
    return "Dispatching Binary & Topology";
  case YC_STAGE_BASECASE:
    return "Basecase";
  case YC_STAGE_FFT_FORWARD:
    return "FFT Forward";
  case YC_STAGE_POINTWISE:
    return "Pointwise Multiply";
  case YC_STAGE_FFT_INVERSE:
    return "Inverse FFT";
  case YC_STAGE_BASE_CONV:
    return "Base Conversion";
  case YC_STAGE_VERIFY:
    return "Verification";
  case YC_STAGE_STRESS:
    return "Component Stress";
  case YC_STAGE_IOBENCH:
    return "Swap Disk I/O Benchmark";
  case YC_STAGE_COMPLETE:
    return "Completed";
  case YC_STAGE_ERROR:
    return "Error";
  default:
    return "Idle";
  }
}

const char *yc_status_badge_text(const ycTELEMETRY *telemetry) {
  if (!telemetry)
    return "IDLE";
  switch (telemetry->status) {
  case YC_STATUS_IDLE:
    return "IDLE";
  case YC_STATUS_RUNNING:
    return "RUNNING";
  case YC_STATUS_PASS:
    if (telemetry->status_banner[0])
      return telemetry->status_banner;
    return "PASS — Checksum Verified";
  case YC_STATUS_FAIL:
    if (telemetry->error_banner[0])
      return telemetry->error_banner;
    return "FAIL — Coefficient Mismatch / Hardware Instability";
  case YC_STATUS_ABORTED:
    return "ABORTED — Cancelled by User";
  default:
    return "IDLE";
  }
}

unsigned yc_auto_usable_memory_gib(void) {
  char buf[4096];
  if (read_entire_file("/proc/meminfo", buf, sizeof(buf)) <= 0)
    return 4;

  unsigned long long mem_avail = 0;
  unsigned long long mem_free = 0;
  unsigned long long buffers = 0;
  unsigned long long cached = 0;
  unsigned long long mem_total = 0;

  char *cursor = buf;
  while (cursor && *cursor) {
    char *line = cursor;
    char *nl = strchr(cursor, '\n');
    if (nl) {
      *nl = '\0';
      cursor = nl + 1;
    } else {
      cursor = NULL;
    }
    const char *colon = strchr(line, ':');
    if (!colon)
      continue;
    const char *p = colon + 1;
    while (*p == ' ' || *p == '\t')
      p++;
    unsigned long long val = (unsigned long long)strtoull(p, NULL, 10);
    if (strncmp(line, "MemAvailable:", 13) == 0)
      mem_avail = val;
    else if (strncmp(line, "MemFree:", 8) == 0)
      mem_free = val;
    else if (strncmp(line, "Buffers:", 8) == 0)
      buffers = val;
    else if (strncmp(line, "Cached:", 7) == 0)
      cached = val;
    else if (strncmp(line, "MemTotal:", 9) == 0)
      mem_total = val;
  }

  unsigned long long base_kib = mem_avail;
  if (base_kib == 0)
    base_kib = mem_free + buffers + cached;
  if (base_kib == 0)
    base_kib = mem_total;
  if (base_kib == 0)
    return 4;

  /* Match y-cruncher's ~90% usable memory budget on Linux (leaving OS headroom) */
  unsigned long long usable_kib = (base_kib * 9ULL) / 10ULL;
  unsigned long long gib = (usable_kib + 524288ULL) / 1048576ULL;
  if (gib < 1ULL)
    gib = 1ULL;
  if (gib > 2097152ULL)
    gib = 2097152ULL;
  return (unsigned)gib;
}

bool yc_build_verified(void) {
  if (g_build_verified_override >= 0)
    return g_build_verified_override != 0;
  return YCRUNCHER_BUILD_VERIFIED != 0;
}

void yc_set_build_verified_override(int state) {
  if (state < 0)
    g_build_verified_override = -1;
  else
    g_build_verified_override = state ? 1 : 0;
}

const char *yc_license_disclaimer(void) {
  return "y-cruncher is developed and copyrighted by Alexander J. Yee "
         "(http://www.numberworld.org/y-cruncher/) and is used under its "
         "applicable licensing terms. x3d-toggle does not bundle, modify, or "
         "redistribute the y-cruncher binary; users supply and install their "
         "own licensed copy externally (Supported Version: "
         YC_SUPPORTED_VERSION "). By invoking y-cruncher through x3d-toggle, "
         "you assume all responsibility for compliance with y-cruncher's "
         "license terms and indemnify X3D-Toggle and its authors/contributors "
         "from any liability, damages, hardware instability, or third-party "
         "claims arising from its execution or stress testing.";
}

bool yc_state_is_enabled(void) {
  ycSTATE st;
  return yc_state_load(&st) && st.enabled;
}

bool yc_state_set_enabled(bool enabled) {
  ycSTATE st;
  (void)yc_state_load(&st);
  st.enabled = enabled;
  return yc_state_save(&st);
}

unsigned yc_logical_cpu_count(void) {
  char buf[128];
  if (read_entire_file("/sys/devices/system/cpu/online", buf, sizeof(buf)) <= 0)
    return 1;
  unsigned total = 0;
  const char *p = buf;
  while (*p) {
    while (*p && !isdigit((unsigned char)*p))
      p++;
    if (!*p)
      break;
    long lo = strtol(p, (char **)&p, 10);
    if (*p == '-') {
      p++;
      long hi = strtol(p, (char **)&p, 10);
      if (hi >= lo)
        total += (unsigned)(hi - lo + 1);
    } else {
      total += 1;
    }
  }
  if (total < 1)
    return 1;
  if (total > 1024)
    return 1024;
  return total;
}

/* ---------- XDG & Dynamic Paths (No Local Hardcoding) ---------- */

bool yc_user_state_path(char *out, size_t out_size) {
  if (!out || out_size == 0)
    return false;
  const char *xdg = getenv("XDG_CONFIG_HOME");
  if (xdg && xdg[0] == '/') {
    int n = printf_sn(out, out_size, "%s/x3d-toggle/ycruncher.conf", xdg);
    return n > 0 && (size_t)n < out_size;
  }
  const char *home = getenv("HOME");
  if (home && home[0] == '/') {
    int n =
        printf_sn(out, out_size, "%s/.config/x3d-toggle/ycruncher.conf", home);
    return n > 0 && (size_t)n < out_size;
  }
  out[0] = '\0';
  return false;
}

bool yc_system_state_path(char *out, size_t out_size) {
  if (!out || out_size == 0)
    return false;
  const char *env_override = getenv("X3D_YCRUNCHER_STATE");
  if (env_override && env_override[0]) {
    copy_str(out, out_size, env_override);
    return true;
  }
  int n = printf_sn(out, out_size, "%s/ycruncher.conf", DIR_BIN);
  return n > 0 && (size_t)n < out_size;
}

bool yc_default_log_dir(char *out, size_t out_size) {
  if (!out || out_size == 0)
    return false;
  const char *xdg_state = getenv("XDG_STATE_HOME");
  if (xdg_state && xdg_state[0] == '/') {
    int n = printf_sn(out, out_size, "%s/x3d-toggle/ycruncher", xdg_state);
    return n > 0 && (size_t)n < out_size;
  }
  const char *home = getenv("HOME");
  if (home && home[0] == '/') {
    int n = printf_sn(out, out_size, "%s/.local/state/x3d-toggle/ycruncher",
                      home);
    return n > 0 && (size_t)n < out_size;
  }
  const char *tmp = getenv("TMPDIR");
  if (!tmp || !tmp[0])
    tmp = "/tmp";
  int n = printf_sn(out, out_size, "%s/x3d-toggle-ycruncher", tmp);
  return n > 0 && (size_t)n < out_size;
}

void yc_config_init_defaults(ycCONFIG *cfg) {
  if (!cfg)
    return;
  memset(cfg, 0, sizeof(*cfg));
  cfg->mode = YC_MODE_BENCH;
  cfg->skip_warnings = true;
  cfg->priority = YC_PRIO_NORMAL;
  cfg->mem_unit = YC_MEM_AUTO;
  cfg->mem_limit_value = 4;
  cfg->threads_auto = true;
  cfg->thread_count = yc_logical_cpu_count();
  cfg->affinity_mode = YC_AFF_AUTO;
  cfg->transport = YC_TRANSPORT_AUTO;
  (void)yc_default_log_dir(cfg->log_dir, sizeof(cfg->log_dir));

  cfg->bench_size_index = 0; /* 25M */
  cfg->bench_comp_mode = YC_COMP_MULTI_RAM;
  cfg->bench_output_digits = false;
  cfg->bench_validation_file = true;

  cfg->custom_constant = YC_CONST_PI_CHUDNOVSKY;
  cfg->custom_sqrt_radicand = 7;
  cfg->custom_digits_value = 25;
  cfg->custom_digits_mult = YC_MULT_M;
  cfg->custom_algorithm = -1;
  cfg->custom_radix_dec = true;
  cfg->custom_radix_hex = false;
  cfg->custom_storage_mode = YC_STORAGE_RAM;

  cfg->stress_total_value = 60;
  cfg->stress_total_unit = YC_TIME_SEC;
  cfg->stress_per_test_sec = 30;
  cfg->stress_stop_on_error = true;
  cfg->stress_tests_mask = YC_TEST_ALL;

  cfg->bbp_constant_index = 0;
  cfg->bbp_offset = 1000000000ULL;
  cfg->bbp_length = 100;
  cfg->bbp_verify = true;

  cfg->sysinfo_action = YC_SYSINFO_HW;
  cfg->io_test_size_gb = 1;
  cfg->io_access_mode = YC_IO_BOTH;
  copy_str(cfg->io_target_dir, sizeof(cfg->io_target_dir), cfg->log_dir);
}

/* ---------- Zero-Scan O(1) Startup State Persistence ---------- */

static bool parse_bool_val(const char *val) {
  if (!val)
    return false;
  return strcasecmp(val, "true") == 0 || strcmp(val, "1") == 0 ||
         strcasecmp(val, "yes") == 0;
}

static bool load_state_file(const char *path, ycSTATE *out) {
  if (!path || !path[0] || !out)
    return false;
  char buf[4096];
  if (read_entire_file(path, buf, sizeof(buf)) <= 0)
    return false;

  ycSTATE parsed;
  memset(&parsed, 0, sizeof(parsed));
  bool saw_key = false;

  char *cursor = buf;
  while (cursor && *cursor) {
    char *line = cursor;
    char *nl = strchr(cursor, '\n');
    if (nl) {
      *nl = '\0';
      cursor = nl + 1;
    } else {
      cursor = NULL;
    }
    line = trim_inplace(line);
    if (!line || !line[0] || line[0] == '#')
      continue;
    char *eq = strchr(line, '=');
    if (!eq)
      continue;
    *eq = '\0';
    char *key = trim_inplace(line);
    char *val = trim_inplace(eq + 1);
    if (strcmp(key, "ycruncher_binary_path") == 0) {
      copy_str(parsed.binary_path, sizeof(parsed.binary_path), val);
      saw_key = true;
    } else if (strcmp(key, "ycruncher_available") == 0) {
      parsed.available = parse_bool_val(val);
      saw_key = true;
    } else if (strcmp(key, "ycruncher_enabled") == 0) {
      parsed.enabled = parse_bool_val(val);
      saw_key = true;
    } else if (strcmp(key, "ycruncher_version") == 0) {
      copy_str(parsed.version, sizeof(parsed.version), val);
    } else if (strcmp(key, "ycruncher_isa") == 0) {
      copy_str(parsed.isa_target, sizeof(parsed.isa_target), val);
    } else if (strcmp(key, "ycruncher_override") == 0) {
      parsed.manual_override = parse_bool_val(val);
    } else if (strcmp(key, "ycruncher_status") == 0) {
      copy_str(parsed.status_message, sizeof(parsed.status_message), val);
    }
  }

  if (!saw_key)
    return false;
  if (!parsed.status_message[0]) {
    if (parsed.available && parsed.version[0]) {
      printf_sn(parsed.status_message, sizeof(parsed.status_message),
                "Valid (%s)", parsed.version);
    } else if (parsed.available) {
      copy_str(parsed.status_message, sizeof(parsed.status_message), "Valid");
    } else {
      copy_str(parsed.status_message, sizeof(parsed.status_message),
               "y-cruncher not detected — configure in Extras");
    }
  }
  *out = parsed;
  return true;
}

bool yc_state_load(ycSTATE *out) {
  if (!out)
    return false;
  memset(out, 0, sizeof(*out));
  copy_str(out->status_message, sizeof(out->status_message),
           "y-cruncher not detected — configure in Extras");

  /* Strictly O(1) file reads — ZERO $PATH walks or directory scans! */
  char user_path[YC_PATH_MAX];
  if (yc_user_state_path(user_path, sizeof(user_path)) &&
      load_state_file(user_path, out)) {
    return true;
  }

  char sys_path[YC_PATH_MAX];
  if (yc_system_state_path(sys_path, sizeof(sys_path)) &&
      load_state_file(sys_path, out)) {
    return true;
  }
  return false;
}

bool yc_state_save(const ycSTATE *state) {
  if (!state)
    return false;
  char path[YC_PATH_MAX];
  if (!yc_user_state_path(path, sizeof(path)))
    return false;

  char dir[YC_PATH_MAX];
  copy_str(dir, sizeof(dir), path);
  char *slash = strrchr(dir, '/');
  if (slash) {
    *slash = '\0';
    if (!mkdir_p(dir, 0700))
      return false;
  }

  char tmp[YC_PATH_MAX + 32];
  int tn = printf_sn(tmp, sizeof(tmp), "%s.tmp.%ld", path, (long)getpid());
  if (tn <= 0 || (size_t)tn >= sizeof(tmp))
    return false;

  int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (fd < 0)
    return false;

  char payload[4096];
  int n = printf_sn(
      payload, sizeof(payload),
      "# Persisted y-cruncher discovery and override state\n"
      "ycruncher_binary_path=%s\n"
      "ycruncher_available=%s\n"
      "ycruncher_enabled=%s\n"
      "ycruncher_version=%s\n"
      "ycruncher_isa=%s\n"
      "ycruncher_override=%s\n"
      "ycruncher_status=%s\n",
      state->binary_path, state->available ? "true" : "false",
      state->enabled ? "true" : "false", state->version, state->isa_target,
      state->manual_override ? "true" : "false", state->status_message);
  bool ok = (n > 0 && (size_t)n < sizeof(payload) &&
             write_all(fd, payload, (size_t)n));
  close(fd);
  if (!ok || rename(tmp, path) != 0) {
    unlink(tmp);
    return false;
  }
  return true;
}

/* ---------- Explicit Validation & On-Demand Probe ---------- */

static bool run_bounded_probe(const char *binary_path, char *output,
                              size_t output_size, int *exit_code_out) {
  if (!binary_path || !output || output_size < 2)
    return false;
  output[0] = '\0';
  if (exit_code_out)
    *exit_code_out = -1;

  int pipefd[2];
  if (pipe2(pipefd, O_CLOEXEC) != 0)
    return false;

  pid_t pid = fork();
  if (pid < 0) {
    close(pipefd[0]);
    close(pipefd[1]);
    return false;
  }
  if (pid == 0) {
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    setpgid(0, 0);
    int devnull = open("/dev/null", O_RDONLY);
    if (devnull >= 0) {
      dup2(devnull, FILENO_STDIN);
      close(devnull);
    }
    dup2(pipefd[1], FILENO_STDOUT);
    dup2(pipefd[1], FILENO_STDERR);
    close(pipefd[0]);
    close(pipefd[1]);

    char *argv[] = {(char *)binary_path, "skip-warnings", "pause:-2",
                    "colors:0",          "status:none",   "sysinfo",
                    NULL};
    execv(binary_path, argv);
    _exit(127);
  }

  close(pipefd[1]);
  int flags = fcntl(pipefd[0], F_GETFL, 0);
  if (flags >= 0)
    fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);

  size_t used = 0;
  struct timespec start;
  clock_gettime(CLOCK_MONOTONIC, &start);
  bool eof = false;

  while (!eof && elapsed_since(&start) < 4.0) {
    struct pollfd pfd = {.fd = pipefd[0], .events = POLLIN, .revents = 0};
    int pr = poll(&pfd, 1, 100);
    if (pr > 0 && (pfd.revents & (POLLIN | POLLHUP | POLLERR))) {
      char chunk[1024];
      ssize_t rd = read(pipefd[0], chunk, sizeof(chunk));
      if (rd > 0) {
        size_t copy_n = (size_t)rd;
        if (used + copy_n >= output_size)
          copy_n = output_size - 1 - used;
        if (copy_n > 0) {
          memcpy(output + used, chunk, copy_n);
          used += copy_n;
          output[used] = '\0';
        }
      } else if (rd == 0) {
        eof = true;
      } else if (errno != EAGAIN && errno != EWOULDBLOCK) {
        eof = true;
      }
    }
  }
  close(pipefd[0]);

  int status = 0;
  pid_t waited = waitpid(pid, &status, WNOHANG);
  if (waited == 0) {
    kill(-pid, SIGTERM);
    sleep_ms(100);
    waited = waitpid(pid, &status, WNOHANG);
    if (waited == 0) {
      kill(-pid, SIGKILL);
      (void)waitpid(pid, &status, 0);
    }
  }
  if (exit_code_out && WIFEXITED(status))
    *exit_code_out = WEXITSTATUS(status);
  return used > 0;
}

bool yc_validate_binary(const char *path, ycSTATE *out) {
  ycSTATE local;
  memset(&local, 0, sizeof(local));
  if (!path || !path[0]) {
    copy_str(local.status_message, sizeof(local.status_message),
             "File not found");
    if (out)
      *out = local;
    return false;
  }

  copy_str(local.binary_path, sizeof(local.binary_path), path);

  struct stat st;
  if (stat(path, &st) != 0) {
    if (errno == EACCES) {
      copy_str(local.status_message, sizeof(local.status_message),
               "Permission denied — not executable");
    } else {
      copy_str(local.status_message, sizeof(local.status_message),
               "File not found");
    }
    if (out)
      *out = local;
    return false;
  }

  if (!S_ISREG(st.st_mode)) {
    copy_str(local.status_message, sizeof(local.status_message),
             "Invalid binary — not a regular file");
    if (out)
      *out = local;
    return false;
  }

  if (access(path, X_OK) != 0) {
    copy_str(local.status_message, sizeof(local.status_message),
             "Permission denied — not executable");
    if (out)
      *out = local;
    return false;
  }

  char resolved[YC_PATH_MAX];
  resolve_symlink_target(path, resolved, sizeof(resolved));
  copy_str(local.binary_path, sizeof(local.binary_path), resolved);

  char probe_out[8192];
  int code = -1;
  if (!run_bounded_probe(local.binary_path, probe_out, sizeof(probe_out),
                         &code)) {
    copy_str(local.status_message, sizeof(local.status_message),
             "Invalid binary");
    if (out)
      *out = local;
    return false;
  }

  char *banner = strstr(probe_out, "y-cruncher v");
  if (!banner)
    banner = strstr(probe_out, "y-cruncher");
  if (!banner) {
    copy_str(local.status_message, sizeof(local.status_message),
             "Invalid binary");
    if (out)
      *out = local;
    return false;
  }

  if (strstr(probe_out, "CPU does not support") != NULL ||
      strstr(probe_out, "No compatible binary") != NULL) {
    copy_str(local.status_message, sizeof(local.status_message),
             "Dispatcher failure — unsupported CPU ISA");
    if (out)
      *out = local;
    return false;
  }

  const char *ver_start = strstr(banner, "v");
  if (ver_start) {
    size_t i = 0;
    while (ver_start[i] && ver_start[i] != '\r' && ver_start[i] != '\n' &&
           i + 1 < sizeof(local.version)) {
      local.version[i] = ver_start[i];
      i++;
    }
    local.version[i] = '\0';
    trim_inplace(local.version);
  } else {
    copy_str(local.version, sizeof(local.version), "detected");
  }

  const char *isa = strstr(probe_out, "Auto-Selecting:");
  if (isa) {
    isa += strlen("Auto-Selecting:");
    while (*isa == ' ' || *isa == '\t')
      isa++;
    size_t i = 0;
    while (isa[i] && isa[i] != '\r' && isa[i] != '\n' &&
           i + 1 < sizeof(local.isa_target)) {
      local.isa_target[i] = isa[i];
      i++;
    }
    local.isa_target[i] = '\0';
    trim_inplace(local.isa_target);
  }

  local.available = true;
  printf_sn(local.status_message, sizeof(local.status_message), "Valid (%s)",
            local.version);
  if (out)
    *out = local;
  return true;
}

bool yc_probe_system(ycSTATE *out) {
  ycSTATE found;
  memset(&found, 0, sizeof(found));

  /* 1. Search $PATH entries dynamically (no locally hardcoded paths) */
  const char *path_env = getenv("PATH");
  if (path_env && path_env[0]) {
    const char *p = path_env;
    while (*p) {
      const char *colon = strchr(p, ':');
      size_t dlen = colon ? (size_t)(colon - p) : strlen(p);
      if (dlen > 0 && dlen + 16 < YC_PATH_MAX) {
        char dir[YC_PATH_MAX];
        memcpy(dir, p, dlen);
        dir[dlen] = '\0';
        char candidate[YC_PATH_MAX];
        int n = printf_sn(candidate, sizeof(candidate), "%s/y-cruncher", dir);
        if (n > 0 && (size_t)n < sizeof(candidate) &&
            access(candidate, X_OK) == 0 &&
            yc_validate_binary(candidate, &found)) {
          found.manual_override = false;
          (void)yc_state_save(&found);
          if (out)
            *out = found;
          return true;
        }
      }
      if (!colon)
        break;
      p = colon + 1;
    }
  }

  /* 2. Standard FHS fallback locations */
  const char *home = getenv("HOME");
  char home_bin[YC_PATH_MAX];
  home_bin[0] = '\0';
  if (home && home[0] == '/')
    printf_sn(home_bin, sizeof(home_bin), "%s/.local/bin/y-cruncher", home);

  const char *standard_candidates[] = {
      "/usr/local/bin/y-cruncher",
      "/usr/bin/y-cruncher",
      "/opt/y-cruncher/y-cruncher",
      home_bin[0] ? home_bin : NULL,
  };
  for (size_t i = 0;
       i < sizeof(standard_candidates) / sizeof(standard_candidates[0]); i++) {
    const char *cand = standard_candidates[i];
    if (!cand || !cand[0])
      continue;
    if (access(cand, X_OK) == 0 && yc_validate_binary(cand, &found)) {
      found.manual_override = false;
      (void)yc_state_save(&found);
      if (out)
        *out = found;
      return true;
    }
  }

  found.available = false;
  found.manual_override = false;
  found.binary_path[0] = '\0';
  copy_str(found.status_message, sizeof(found.status_message),
           "File not found");
  (void)yc_state_save(&found);
  if (out)
    *out = found;
  return false;
}

/* ---------- CPU Affinity Mask Parser (Internal libc syscall) ---------- */

static bool apply_cpu_affinity_mask(const char *spec) {
  if (!spec || !spec[0] || strcasecmp(spec, "none") == 0 ||
      strcasecmp(spec, "auto") == 0)
    return true;

  uint64_t words[16]; /* 1024-CPU bitmask */
  memset(words, 0, sizeof(words));
  bool any = false;

  if (spec[0] == '0' && (spec[1] == 'x' || spec[1] == 'X')) {
    errno = 0;
    unsigned long long mask = strtoull(spec + 2, NULL, 16);
    if (errno == 0 && mask != 0) {
      words[0] = (uint64_t)mask;
      any = true;
    }
  } else {
    const char *p = spec;
    while (*p) {
      while (*p && !isdigit((unsigned char)*p))
        p++;
      if (!*p)
        break;
      long lo = strtol(p, (char **)&p, 10);
      long hi = lo;
      if (*p == '-') {
        p++;
        hi = strtol(p, (char **)&p, 10);
      }
      if (lo >= 0 && hi >= lo && hi < 1024) {
        for (long c = lo; c <= hi; c++) {
          words[(size_t)c / 64U] |= (1ULL << ((unsigned)c % 64U));
          any = true;
        }
      }
    }
  }

  if (!any)
    return false;
  return libc_sched_setaffinity(0, sizeof(words), words) == 0;
}

static const char *resolve_effective_affinity(const ycCONFIG *cfg) {
  if (!cfg)
    return NULL;
  if (cfg->mode == YC_MODE_STRESS && cfg->stress_core_mask[0])
    return cfg->stress_core_mask;
  switch (cfg->affinity_mode) {
  case YC_AFF_CCD_CACHE:
    return cfg->cache_ccd_mask[0] ? cfg->cache_ccd_mask : NULL;
  case YC_AFF_CCD_FREQ:
    return cfg->freq_ccd_mask[0] ? cfg->freq_ccd_mask : NULL;
  case YC_AFF_CUSTOM_MASK:
    return cfg->affinity_mask[0] ? cfg->affinity_mask : NULL;
  case YC_AFF_AUTO:
  default:
    return NULL;
  }
}

/* ---------- .cfg / JSON Serialization & Deserialization ---------- */

static const char *constant_cli_arg(const ycCONFIG *cfg, char *buf,
                                    size_t buf_size) {
  switch (cfg->custom_constant) {
  case YC_CONST_PI_CHUDNOVSKY:
  case YC_CONST_PI_RAMANUJAN:
    copy_str(buf, buf_size, "pi");
    break;
  case YC_CONST_E:
    copy_str(buf, buf_size, "e");
    break;
  case YC_CONST_SQRT2:
    copy_str(buf, buf_size, "sqrt:2");
    break;
  case YC_CONST_SQRT3:
    copy_str(buf, buf_size, "sqrt:3");
    break;
  case YC_CONST_SQRT5:
    copy_str(buf, buf_size, "sqrt:5");
    break;
  case YC_CONST_SQRTN:
    printf_sn(buf, buf_size, "sqrt:%llu",
              (unsigned long long)(cfg->custom_sqrt_radicand >= 2
                                       ? cfg->custom_sqrt_radicand
                                       : 2));
    break;
  case YC_CONST_PHI:
    copy_str(buf, buf_size, "phi");
    break;
  case YC_CONST_LN2:
    copy_str(buf, buf_size, "log:2");
    break;
  case YC_CONST_LN10:
    copy_str(buf, buf_size, "log:10");
    break;
  case YC_CONST_ZETA3:
    copy_str(buf, buf_size, "apery");
    break;
  case YC_CONST_CATALAN:
    copy_str(buf, buf_size, "catalan");
    break;
  case YC_CONST_GAMMA:
    copy_str(buf, buf_size, "gamma");
    break;
  case YC_CONST_LEMNISCATE:
    copy_str(buf, buf_size, "lemniscate");
    break;
  default:
    copy_str(buf, buf_size, "pi");
    break;
  }
  return buf;
}

static unsigned stress_total_seconds(const ycCONFIG *cfg) {
  unsigned base = cfg->stress_total_value ? cfg->stress_total_value : 60;
  switch (cfg->stress_total_unit) {
  case YC_TIME_MIN:
    return base * 60U;
  case YC_TIME_HOUR:
    return base * 3600U;
  case YC_TIME_SEC:
  default:
    return base;
  }
}

bool yc_serialize_slave_json(const ycCONFIG *cfg, char *out, size_t out_size) {
  if (!cfg || !out || out_size < 128)
    return false;

  char const_tok[64];
  constant_cli_arg(cfg, const_tok, sizeof(const_tok));
  char esc_profile[128], esc_log[YC_PATH_MAX * 2], esc_verify[YC_PATH_MAX * 2],
      esc_io[YC_PATH_MAX * 2], esc_aff[YC_MASK_MAX * 2];
  json_escape(cfg->tuning_profile, esc_profile, sizeof(esc_profile));
  json_escape(cfg->log_dir, esc_log, sizeof(esc_log));
  json_escape(cfg->verify_file_path, esc_verify, sizeof(esc_verify));
  json_escape(cfg->io_target_dir, esc_io, sizeof(esc_io));
  const char *aff = resolve_effective_affinity(cfg);
  json_escape(aff ? aff : "", esc_aff, sizeof(esc_aff));

  size_t bidx = cfg->bench_size_index < yc_bench_size_count()
                    ? cfg->bench_size_index
                    : 0;
  const char *mult_ch = cfg->custom_digits_mult == YC_MULT_T
                            ? "t"
                            : (cfg->custom_digits_mult == YC_MULT_B ? "b" : "m");
  const char *mem_u = cfg->mem_unit == YC_MEM_MB
                          ? "MB"
                          : (cfg->mem_unit == YC_MEM_GB ? "GB" : "auto");

  char stress_arr[256];
  stress_arr[0] = '[';
  size_t s_pos = 1;
  bool first = true;
  for (size_t i = 0; i < yc_stress_test_count(); i++) {
    if (cfg->stress_tests_mask & k_stress_tests[i].bit) {
      int w = printf_sn(stress_arr + s_pos, sizeof(stress_arr) - s_pos,
                        "%s\"%s\"", first ? "" : ",", k_stress_tests[i].code);
      if (w > 0 && s_pos + (size_t)w < sizeof(stress_arr) - 2)
        s_pos += (size_t)w;
      first = false;
    }
  }
  stress_arr[s_pos++] = ']';
  stress_arr[s_pos] = '\0';

  char swap_arr[2048];
  swap_arr[0] = '[';
  size_t sw_pos = 1;
  for (size_t i = 0; i < cfg->swap_dir_count && i < YC_SWAP_MAX; i++) {
    char esc_dir[YC_PATH_MAX * 2];
    json_escape(cfg->swap_dirs[i], esc_dir, sizeof(esc_dir));
    int w = printf_sn(swap_arr + sw_pos, sizeof(swap_arr) - sw_pos, "%s\"%s\"",
                      i == 0 ? "" : ",", esc_dir);
    if (w > 0 && sw_pos + (size_t)w < sizeof(swap_arr) - 2)
      sw_pos += (size_t)w;
  }
  swap_arr[sw_pos++] = ']';
  swap_arr[sw_pos] = '\0';

  int n = printf_sn(
      out, out_size,
      "{"
      "\"command\":\"execute\","
      "\"mode\":%d,"
      "\"mode_name\":\"%s\","
      "\"skip_warnings\":%s,"
      "\"priority\":%d,"
      "\"memory\":{\"limit\":%llu,\"unit\":\"%s\"},"
      "\"threads\":{\"auto\":%s,\"count\":%u,\"affinity_mode\":%d,\"affinity_mask\":\"%s\"},"
      "\"profile\":\"%s\","
      "\"log_dir\":\"%s\","
      "\"bench\":{\"size\":\"%s\",\"size_index\":%u,\"comp_mode\":%d,\"output_digits\":%s,\"validation_file\":%s},"
      "\"custom\":{\"constant\":%d,\"constant_cli\":\"%s\",\"sqrt_radicand\":%llu,"
      "\"digits\":%llu,\"digits_mult\":\"%s\",\"digits_mult_idx\":%d,\"algorithm\":%d,"
      "\"radix_dec\":%s,\"radix_hex\":%s,\"storage_mode\":%d,\"swap_dirs\":%s},"
      "\"stress\":{\"total_value\":%u,\"total_unit\":%d,\"total_seconds\":%u,"
      "\"per_test_sec\":%u,\"stop_on_error\":%s,\"core_mask\":\"%s\","
      "\"tests_mask\":%u,\"tests\":%s},"
      "\"bbp\":{\"constant\":%u,\"offset\":%llu,\"length\":%u,\"verify\":%s},"
      "\"verify\":{\"file\":\"%s\"},"
      "\"sysinfo\":{\"action\":%d,\"io_dir\":\"%s\",\"io_size_gb\":%u,\"io_access\":%d}"
      "}\n",
      (int)cfg->mode,
      cfg->mode < YC_MODE_COUNT ? k_mode_labels[cfg->mode] : "Benchmark Pi",
      cfg->skip_warnings ? "true" : "false", (int)cfg->priority,
      (unsigned long long)cfg->mem_limit_value, mem_u,
      cfg->threads_auto ? "true" : "false", cfg->thread_count,
      (int)cfg->affinity_mode, esc_aff, esc_profile, esc_log,
      k_bench_sizes[bidx], (unsigned)bidx, (int)cfg->bench_comp_mode,
      cfg->bench_output_digits ? "true" : "false",
      cfg->bench_validation_file ? "true" : "false", (int)cfg->custom_constant,
      const_tok, (unsigned long long)cfg->custom_sqrt_radicand,
      (unsigned long long)cfg->custom_digits_value, mult_ch,
      (int)cfg->custom_digits_mult, cfg->custom_algorithm,
      cfg->custom_radix_dec ? "true" : "false",
      cfg->custom_radix_hex ? "true" : "false", (int)cfg->custom_storage_mode,
      swap_arr, cfg->stress_total_value, (int)cfg->stress_total_unit,
      stress_total_seconds(cfg), cfg->stress_per_test_sec,
      cfg->stress_stop_on_error ? "true" : "false", esc_aff,
      cfg->stress_tests_mask, stress_arr, cfg->bbp_constant_index,
      (unsigned long long)cfg->bbp_offset, cfg->bbp_length,
      cfg->bbp_verify ? "true" : "false", esc_verify, (int)cfg->sysinfo_action,
      esc_io, cfg->io_test_size_gb, (int)cfg->io_access_mode);
  return n > 0 && (size_t)n < out_size;
}

bool yc_export_cfg(const ycCONFIG *cfg, const char *path) {
  if (!cfg || !path || !path[0])
    return false;
  char json[8192];
  if (!yc_serialize_slave_json(cfg, json, sizeof(json)))
    return false;
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (fd < 0)
    return false;
  bool ok = write_all(fd, json, strlen(json));
  close(fd);
  return ok;
}

static const char *find_json_value(const char *json, const char *key) {
  if (!json || !key)
    return NULL;
  char pattern[96];
  int n = printf_sn(pattern, sizeof(pattern), "\"%s\"", key);
  if (n <= 0 || (size_t)n >= sizeof(pattern))
    return NULL;
  const char *p = strstr(json, pattern);
  if (!p)
    return NULL;
  p += (size_t)n;
  while (*p &&
         (*p == ' ' || *p == '\t' || *p == ':' || *p == '\r' || *p == '\n'))
    p++;
  return p;
}

static bool json_get_int(const char *json, const char *key, long long *out) {
  const char *v = find_json_value(json, key);
  if (!v || (!isdigit((unsigned char)*v) && *v != '-'))
    return false;
  bool neg = false;
  if (*v == '-') {
    neg = true;
    v++;
  }
  if (!isdigit((unsigned char)*v))
    return false;
  char *end = NULL;
  errno = 0;
  unsigned long long mag = strtoull(v, &end, 10);
  if (end == v || errno == ERANGE)
    return false;
  *out = neg ? -(long long)mag : (long long)mag;
  return true;
}

static bool json_get_double(const char *json, const char *key, double *out) {
  const char *v = find_json_value(json, key);
  if (!v)
    return false;
  if (*v == '"')
    v++;
  if (!isdigit((unsigned char)*v) && *v != '-' && *v != '+' && *v != '.')
    return false;
  *out = parse_relaxed_double(v);
  return true;
}

static bool json_get_bool(const char *json, const char *key, bool *out) {
  const char *v = find_json_value(json, key);
  if (!v)
    return false;
  if (strncmp(v, "true", 4) == 0) {
    *out = true;
    return true;
  }
  if (strncmp(v, "false", 5) == 0) {
    *out = false;
    return true;
  }
  return false;
}

static bool json_get_string(const char *json, const char *key, char *out,
                            size_t out_size) {
  if (!out || out_size == 0)
    return false;
  const char *v = find_json_value(json, key);
  if (!v || *v != '"')
    return false;
  v++;
  size_t pos = 0;
  while (*v && *v != '"' && pos + 1 < out_size) {
    if (*v == '\\' && v[1]) {
      v++;
      if (*v == 'n')
        out[pos++] = '\n';
      else if (*v == 'r')
        out[pos++] = '\r';
      else if (*v == 't')
        out[pos++] = '\t';
      else
        out[pos++] = *v;
    } else {
      out[pos++] = *v;
    }
    v++;
  }
  out[pos] = '\0';
  return true;
}

bool yc_import_cfg(const char *path, ycCONFIG *cfg) {
  if (!path || !path[0] || !cfg)
    return false;
  char buf[16384];
  if (read_entire_file(path, buf, sizeof(buf)) <= 0)
    return false;

  ycCONFIG parsed;
  yc_config_init_defaults(&parsed);

  long long iv = 0;
  bool bv = false;
  char sv[YC_PATH_MAX];

  if (json_get_int(buf, "mode", &iv) && iv >= 0 && iv < YC_MODE_COUNT)
    parsed.mode = (ycMODE)iv;
  if (json_get_bool(buf, "skip_warnings", &bv))
    parsed.skip_warnings = bv;
  if (json_get_int(buf, "priority", &iv) && iv >= 0 && iv < YC_PRIO_COUNT)
    parsed.priority = (ycPRIORITY)iv;

  if (json_get_int(buf, "limit", &iv) && iv >= 0)
    parsed.mem_limit_value = (uint64_t)iv;
  if (json_get_string(buf, "unit", sv, sizeof(sv))) {
    if (strcasecmp(sv, "MB") == 0)
      parsed.mem_unit = YC_MEM_MB;
    else if (strcasecmp(sv, "GB") == 0)
      parsed.mem_unit = YC_MEM_GB;
    else
      parsed.mem_unit = YC_MEM_AUTO;
  }

  if (json_get_bool(buf, "auto", &bv))
    parsed.threads_auto = bv;
  if (json_get_int(buf, "count", &iv) && iv >= 1 && iv <= 1024)
    parsed.thread_count = (unsigned)iv;
  if (json_get_int(buf, "affinity_mode", &iv) && iv >= 0 &&
      iv <= YC_AFF_CUSTOM_MASK)
    parsed.affinity_mode = (ycAFFINITY_MODE)iv;
  if (json_get_string(buf, "affinity_mask", sv, sizeof(sv)))
    copy_str(parsed.affinity_mask, sizeof(parsed.affinity_mask), sv);
  if (json_get_string(buf, "profile", sv, sizeof(sv)))
    copy_str(parsed.tuning_profile, sizeof(parsed.tuning_profile), sv);
  if (json_get_string(buf, "log_dir", sv, sizeof(sv)) && sv[0])
    copy_str(parsed.log_dir, sizeof(parsed.log_dir), sv);

  if (json_get_int(buf, "size_index", &iv) && iv >= 0 &&
      (size_t)iv < yc_bench_size_count())
    parsed.bench_size_index = (unsigned)iv;
  if (json_get_int(buf, "comp_mode", &iv) && iv >= 0 &&
      iv <= YC_COMP_MULTI_SWAP)
    parsed.bench_comp_mode = (ycCOMP_MODE)iv;
  if (json_get_bool(buf, "output_digits", &bv))
    parsed.bench_output_digits = bv;
  if (json_get_bool(buf, "validation_file", &bv))
    parsed.bench_validation_file = bv;

  const char *custom_sec = strstr(buf, "\"custom\"");
  if (custom_sec) {
    if (json_get_int(custom_sec, "constant", &iv) && iv >= 0 &&
        iv < YC_CONST_COUNT)
      parsed.custom_constant = (ycCONSTANT)iv;
    if (json_get_int(custom_sec, "sqrt_radicand", &iv) && iv >= 2)
      parsed.custom_sqrt_radicand = (uint64_t)iv;
    if (json_get_int(custom_sec, "digits", &iv) && iv >= 1)
      parsed.custom_digits_value = (uint64_t)iv;
    if (json_get_int(custom_sec, "digits_mult_idx", &iv) && iv >= 0 &&
        iv <= YC_MULT_T)
      parsed.custom_digits_mult = (ycDIGIT_MULT)iv;
    if (json_get_int(custom_sec, "algorithm", &iv) && iv >= -1 && iv <= 32)
      parsed.custom_algorithm = (int)iv;
    if (json_get_bool(custom_sec, "radix_dec", &bv))
      parsed.custom_radix_dec = bv;
    if (json_get_bool(custom_sec, "radix_hex", &bv))
      parsed.custom_radix_hex = bv;
    if (json_get_int(custom_sec, "storage_mode", &iv) && iv >= 0 &&
        iv <= YC_STORAGE_SWAP)
      parsed.custom_storage_mode = (ycSTORAGE_MODE)iv;

    const char *sw = find_json_value(custom_sec, "swap_dirs");
    if (sw && *sw == '[') {
      sw++;
      parsed.swap_dir_count = 0;
      while (*sw && *sw != ']' && parsed.swap_dir_count < YC_SWAP_MAX) {
        while (*sw && *sw != '"' && *sw != ']')
          sw++;
        if (*sw != '"')
          break;
        sw++;
        size_t p = 0;
        while (*sw && *sw != '"' && p + 1 < YC_PATH_MAX) {
          if (*sw == '\\' && sw[1])
            sw++;
          parsed.swap_dirs[parsed.swap_dir_count][p++] = *sw++;
        }
        parsed.swap_dirs[parsed.swap_dir_count][p] = '\0';
        if (p > 0)
          parsed.swap_dir_count++;
        if (*sw == '"')
          sw++;
      }
    }
  }

  const char *stress_sec = strstr(buf, "\"stress\"");
  if (stress_sec) {
    if (json_get_int(stress_sec, "total_value", &iv) && iv >= 1)
      parsed.stress_total_value = (unsigned)iv;
    if (json_get_int(stress_sec, "total_unit", &iv) && iv >= 0 &&
        iv <= YC_TIME_HOUR)
      parsed.stress_total_unit = (ycTIME_UNIT)iv;
    if (json_get_int(stress_sec, "per_test_sec", &iv) && iv >= 1)
      parsed.stress_per_test_sec = (unsigned)iv;
    if (json_get_bool(stress_sec, "stop_on_error", &bv))
      parsed.stress_stop_on_error = bv;
    if (json_get_string(stress_sec, "core_mask", sv, sizeof(sv)))
      copy_str(parsed.stress_core_mask, sizeof(parsed.stress_core_mask), sv);
    if (json_get_int(stress_sec, "tests_mask", &iv) && iv >= 0)
      parsed.stress_tests_mask = (uint32_t)iv;
  }

  const char *bbp_sec = strstr(buf, "\"bbp\"");
  if (bbp_sec) {
    if (json_get_int(bbp_sec, "constant", &iv) && iv >= 0)
      parsed.bbp_constant_index = (unsigned)iv;
    if (json_get_int(bbp_sec, "offset", &iv) && iv >= 0)
      parsed.bbp_offset = (uint64_t)iv;
    if (json_get_int(bbp_sec, "length", &iv) && iv >= 1)
      parsed.bbp_length = (unsigned)iv;
    if (json_get_bool(bbp_sec, "verify", &bv))
      parsed.bbp_verify = bv;
  }

  const char *ver_sec = strstr(buf, "\"verify\"");
  if (ver_sec && json_get_string(ver_sec, "file", sv, sizeof(sv)))
    copy_str(parsed.verify_file_path, sizeof(parsed.verify_file_path), sv);

  const char *sys_sec = strstr(buf, "\"sysinfo\"");
  if (sys_sec) {
    if (json_get_int(sys_sec, "action", &iv) && iv >= 0 &&
        iv <= YC_SYSINFO_IOBENCH)
      parsed.sysinfo_action = (ycSYSINFO_ACTION)iv;
    if (json_get_string(sys_sec, "io_dir", sv, sizeof(sv)))
      copy_str(parsed.io_target_dir, sizeof(parsed.io_target_dir), sv);
    if (json_get_int(sys_sec, "io_size_gb", &iv) && iv >= 1 && iv <= 64)
      parsed.io_test_size_gb = (unsigned)iv;
    if (json_get_int(sys_sec, "io_access", &iv) && iv >= 0 && iv <= YC_IO_BOTH)
      parsed.io_access_mode = (ycIO_ACCESS)iv;
  }

  *cfg = parsed;
  return true;
}

/* ---------- CLI Argument Builder (One-Shot & Slave Mode) ---------- */

typedef struct {
  char storage[YC_MAX_ARGS][YC_PATH_MAX];
  char *argv[YC_MAX_ARGS];
  size_t argc;
} ycARGV;

static bool argv_push(ycARGV *args, const char *val) {
  if (!args || !val || args->argc + 1 >= YC_MAX_ARGS)
    return false;
  copy_str(args->storage[args->argc], sizeof(args->storage[0]), val);
  args->argv[args->argc] = args->storage[args->argc];
  args->argc++;
  args->argv[args->argc] = NULL;
  return true;
}

int yc_priority_cli_value(ycPRIORITY prio) {
#ifdef _WIN32
  /* Windows y-cruncher priority: -2 (Low) through 3 (Realtime), -1 default */
  static const int k_win_prio[YC_PRIO_COUNT] = {-2, -1, 0, 1, 2, 3};
  unsigned idx = (unsigned)prio;
  return idx < YC_PRIO_COUNT ? k_win_prio[idx] : -1;
#else
  /* Linux y-cruncher only accepts 0 (max, requires elevation) or -1 (default).
   * Finer 6-step granularity is applied via setpriority()/nice on child PID. */
  return (prio >= YC_PRIO_HIGH && geteuid() == 0) ? 0 : -1;
#endif
}

int yc_priority_linux_nice(ycPRIORITY prio) {
  switch (prio) {
  case YC_PRIO_IDLE:
    return 19;
  case YC_PRIO_BELOW_NORMAL:
    return 10;
  case YC_PRIO_NORMAL:
    return 0;
  case YC_PRIO_ABOVE_NORMAL:
    return -5;
  case YC_PRIO_HIGH:
    return -10;
  case YC_PRIO_REALTIME:
    return -15;
  default:
    return 0;
  }
}

static bool build_slave_argv(const ycSTATE *state, const ycCONFIG *cfg,
                             uint16_t port, bool use_acfg, const char *logfile,
                             ycARGV *out) {
  memset(out, 0, sizeof(*out));
  if (!state || !state->binary_path[0])
    return false;
  argv_push(out, state->binary_path);
  if (cfg->skip_warnings)
    argv_push(out, "skip-warnings");
  argv_push(out, "pause:-2");
  argv_push(out, "colors:0");
  argv_push(out, "status:none");

  char buf[YC_PATH_MAX];
  printf_sn(buf, sizeof(buf), "priority:%d",
            yc_priority_cli_value(cfg->priority));
  argv_push(out, buf);

  if (cfg->tuning_profile[0]) {
    printf_sn(buf, sizeof(buf), "profile:%s", cfg->tuning_profile);
    argv_push(out, buf);
  }
  if (logfile && logfile[0]) {
    printf_sn(buf, sizeof(buf), "logfile:%s", logfile);
    argv_push(out, buf);
  }

  /* Strict loopback Slave Mode (never -allowremote:1).
   * Supports both -ctype:json and -ctype:acfg fallback for serializer quirks. */
  argv_push(out, "slave:0");
  printf_sn(buf, sizeof(buf), "-port:%u", (unsigned)port);
  argv_push(out, buf);
  argv_push(out, use_acfg ? "-ctype:acfg" : "-ctype:json");
  return true;
}

static bool build_cli_argv(const ycSTATE *state, const ycCONFIG *cfg,
                           const char *logfile, ycARGV *out) {
  memset(out, 0, sizeof(*out));
  if (!state || !state->binary_path[0])
    return false;

  argv_push(out, state->binary_path);
  if (cfg->skip_warnings)
    argv_push(out, "skip-warnings");
  argv_push(out, "pause:-2");
  /* Keep colors:1 for competitive bench/custom runs so y-cruncher does not flag
   * submissions invalid; use colors:0 for non-competitive piped runs. */
  bool competitive =
      (cfg->mode == YC_MODE_BENCH || cfg->mode == YC_MODE_CUSTOM);
  argv_push(out, competitive ? "colors:1" : "colors:0");
  argv_push(out, "status:none");

  char buf[YC_PATH_MAX];
  printf_sn(buf, sizeof(buf), "priority:%d",
            yc_priority_cli_value(cfg->priority));
  argv_push(out, buf);

  if (cfg->tuning_profile[0]) {
    printf_sn(buf, sizeof(buf), "profile:%s", cfg->tuning_profile);
    argv_push(out, buf);
  }
  if (logfile && logfile[0]) {
    printf_sn(buf, sizeof(buf), "logfile:%s", logfile);
    argv_push(out, buf);
  }

  switch (cfg->mode) {
  case YC_MODE_BENCH: {
    size_t idx = cfg->bench_size_index < yc_bench_size_count()
                     ? cfg->bench_size_index
                     : 0;
    if (cfg->bench_comp_mode == YC_COMP_MULTI_SWAP) {
      argv_push(out, "custom");
      argv_push(out, "pi");
      printf_sn(buf, sizeof(buf), "-dec:%s", k_bench_cli_sizes[idx]);
      argv_push(out, buf);
      argv_push(out, "-mode:swap");
      if (cfg->mem_unit != YC_MEM_AUTO && cfg->mem_limit_value > 0) {
        printf_sn(buf, sizeof(buf), "-M:%llu%s",
                  (unsigned long long)cfg->mem_limit_value,
                  cfg->mem_unit == YC_MEM_MB ? "m" : "g");
        argv_push(out, buf);
      }
    } else {
      argv_push(out, "bench");
      argv_push(out, k_bench_cli_sizes[idx]);
    }
    if (cfg->log_dir[0]) {
      argv_push(out, "-o");
      argv_push(out, cfg->log_dir);
    }
    argv_push(out, cfg->bench_output_digits ? "-od:1" : "-od:0");
    if (cfg->bench_comp_mode == YC_COMP_SINGLE) {
      argv_push(out, "-TD:1");
      argv_push(out, "-PF:none");
    } else if (!cfg->threads_auto && cfg->thread_count > 0) {
      printf_sn(buf, sizeof(buf), "-TD:%u", cfg->thread_count);
      argv_push(out, buf);
    }
    break;
  }

  case YC_MODE_CUSTOM: {
    argv_push(out, "custom");
    char ctok[64];
    constant_cli_arg(cfg, ctok, sizeof(ctok));
    argv_push(out, ctok);

    int alg = cfg->custom_algorithm;
    if (alg < 0 && cfg->custom_constant == YC_CONST_PI_RAMANUJAN)
      alg = 1;
    if (alg >= 0) {
      printf_sn(buf, sizeof(buf), "-algorithm:%d", alg);
      argv_push(out, buf);
    }

    const char *m = cfg->custom_digits_mult == YC_MULT_T
                        ? "t"
                        : (cfg->custom_digits_mult == YC_MULT_B ? "b" : "m");
    uint64_t dv = cfg->custom_digits_value ? cfg->custom_digits_value : 25;
    if (cfg->custom_radix_dec && !cfg->custom_radix_hex) {
      printf_sn(buf, sizeof(buf), "-dec:%llu%s", (unsigned long long)dv, m);
      argv_push(out, buf);
      argv_push(out, "-hex:0");
    } else if (!cfg->custom_radix_dec && cfg->custom_radix_hex) {
      printf_sn(buf, sizeof(buf), "-hex:%llu%s", (unsigned long long)dv, m);
      argv_push(out, buf);
      argv_push(out, "-dec:0");
    } else {
      printf_sn(buf, sizeof(buf), "-dec:%llu%s", (unsigned long long)dv, m);
      argv_push(out, buf);
    }

    if (cfg->log_dir[0]) {
      argv_push(out, "-o");
      argv_push(out, cfg->log_dir);
    }
    argv_push(out, "-verify:1");
    argv_push(out, cfg->custom_storage_mode == YC_STORAGE_SWAP ? "-mode:swap"
                                                               : "-mode:ram");
    if (!cfg->threads_auto && cfg->thread_count > 0) {
      printf_sn(buf, sizeof(buf), "-TD:%u", cfg->thread_count);
      argv_push(out, buf);
    }
    if (cfg->custom_storage_mode == YC_STORAGE_SWAP) {
      if (cfg->mem_unit != YC_MEM_AUTO && cfg->mem_limit_value > 0) {
        printf_sn(buf, sizeof(buf), "-M:%llu%s",
                  (unsigned long long)cfg->mem_limit_value,
                  cfg->mem_unit == YC_MEM_MB ? "m" : "g");
        argv_push(out, buf);
      }
      if (cfg->swap_dir_count > 0) {
        argv_push(out, "-swap:raid0");
        for (size_t i = 0; i < cfg->swap_dir_count && i < YC_SWAP_MAX; i++) {
          if (cfg->swap_dirs[i][0])
            argv_push(out, cfg->swap_dirs[i]);
        }
      }
    }
    break;
  }

  case YC_MODE_STRESS: {
    argv_push(out, "stress");
    if (cfg->mem_unit != YC_MEM_AUTO && cfg->mem_limit_value > 0) {
      printf_sn(buf, sizeof(buf), "-M:%llu%s",
                (unsigned long long)cfg->mem_limit_value,
                cfg->mem_unit == YC_MEM_MB ? "m" : "g");
      argv_push(out, buf);
    }
    if (cfg->stress_per_test_sec > 0) {
      printf_sn(buf, sizeof(buf), "-D:%u", cfg->stress_per_test_sec);
      argv_push(out, buf);
    }
    unsigned total_s = stress_total_seconds(cfg);
    if (total_s > 0) {
      printf_sn(buf, sizeof(buf), "-TL:%u", total_s);
      argv_push(out, buf);
    }
    if (cfg->stress_tests_mask != 0 &&
        (cfg->stress_tests_mask & YC_TEST_ALL) != YC_TEST_ALL) {
      const char *emitted[16];
      size_t emitted_n = 0;
      for (size_t i = 0; i < yc_stress_test_count(); i++) {
        if (!(cfg->stress_tests_mask & k_stress_tests[i].bit))
          continue;
        const char *tok = k_stress_tests[i].cli_token;
        bool dup = false;
        for (size_t j = 0; j < emitted_n; j++) {
          if (strcmp(emitted[j], tok) == 0) {
            dup = true;
            break;
          }
        }
        if (!dup && emitted_n < 16) {
          emitted[emitted_n++] = tok;
          argv_push(out, tok);
        }
      }
    }
    break;
  }

  case YC_MODE_BBP: {
    argv_push(out, "bbp");
    printf_sn(buf, sizeof(buf), "-hex:%llu",
              (unsigned long long)cfg->bbp_offset);
    argv_push(out, buf);
    printf_sn(buf, sizeof(buf), "-digits:%u",
              cfg->bbp_length ? cfg->bbp_length : 100U);
    argv_push(out, buf);
    if (!cfg->threads_auto && cfg->thread_count > 0) {
      printf_sn(buf, sizeof(buf), "-TD:%u", cfg->thread_count);
      argv_push(out, buf);
    }
    break;
  }

  case YC_MODE_SYSINFO_IO: {
    if (cfg->sysinfo_action == YC_SYSINFO_IOBENCH) {
      argv_push(out, "benchio");
      unsigned sz = cfg->io_test_size_gb ? cfg->io_test_size_gb : 1U;
      printf_sn(buf, sizeof(buf), "-M:%ug", sz);
      argv_push(out, buf);
      if (!cfg->threads_auto && cfg->thread_count > 0) {
        printf_sn(buf, sizeof(buf), "-TD:%u", cfg->thread_count);
        argv_push(out, buf);
      }
      if (cfg->io_target_dir[0]) {
        argv_push(out, "-swap:raid0");
        argv_push(out, cfg->io_target_dir);
      }
    } else {
      argv_push(out, "sysinfo");
    }
    break;
  }

  case YC_MODE_VERIFY:
  default:
    argv_push(out, "sysinfo");
    break;
  }

  return true;
}

bool yc_format_command_preview(const ycSTATE *state, const ycCONFIG *cfg,
                               char *out, size_t out_size) {
  if (!cfg || !out || out_size == 0)
    return false;
  ycSTATE st;
  if (state && state->binary_path[0]) {
    st = *state;
  } else {
    memset(&st, 0, sizeof(st));
    copy_str(st.binary_path, sizeof(st.binary_path), "y-cruncher");
  }
  ycARGV args;
  if (!build_cli_argv(&st, cfg, NULL, &args))
    return false;
  size_t pos = 0;
  out[0] = '\0';
  for (size_t i = 0; i < args.argc; i++) {
    int n = printf_sn(out + pos, out_size - pos, "%s%s", i == 0 ? "" : " ",
                      args.argv[i]);
    if (n <= 0 || pos + (size_t)n >= out_size)
      break;
    pos += (size_t)n;
  }
  return true;
}

/* ---------- Telemetry & Output Parser ---------- */

void yc_telemetry_reset(ycTELEMETRY *telemetry) {
  if (!telemetry)
    return;
  memset(telemetry, 0, sizeof(*telemetry));
  telemetry->status = YC_STATUS_IDLE;
  telemetry->stage = YC_STAGE_IDLE;
  copy_str(telemetry->stage_label, sizeof(telemetry->stage_label), "Idle");
  telemetry->progress = -1.0;
  telemetry->eta_sec = -1.0;
}

static void extract_after_colon(const char *line, char *dst, size_t dst_size) {
  const char *colon = strchr(line, ':');
  if (!colon)
    return;
  char tmp[YC_TEXT_MAX];
  copy_str(tmp, sizeof(tmp), colon + 1);
  copy_str(dst, dst_size, trim_inplace(tmp));
}

static void detect_active_kernel(ycTELEMETRY *t, const char *line) {
  static const char *const kernels[] = {"VT3",   "VSTv3", "FFTv4", "SFTv4",
                                        "NTT63", "N63",   "SNT",   "SVT",
                                        "BKT",   "BBP"};
  for (size_t i = 0; i < sizeof(kernels) / sizeof(kernels[0]); i++) {
    const char *hit = strstr(line, kernels[i]);
    if (hit) {
      bool left_ok = (hit == line) || !isalnum((unsigned char)hit[-1]);
      size_t klen = strlen(kernels[i]);
      bool right_ok = !isalnum((unsigned char)hit[klen]);
      if (left_ok && right_ok) {
        copy_str(t->active_kernel, sizeof(t->active_kernel), kernels[i]);
        return;
      }
    }
  }
}

static void collapse_spaces(const char *src, char *dst, size_t dst_size) {
  if (!dst || dst_size == 0)
    return;
  if (!src) {
    dst[0] = '\0';
    return;
  }
  while (*src && isspace((unsigned char)*src))
    src++;
  size_t out = 0;
  bool in_space = false;
  for (; *src && out + 1 < dst_size; src++) {
    if (isspace((unsigned char)*src)) {
      if (!in_space && out > 0) {
        dst[out++] = ' ';
        in_space = true;
      }
    } else {
      dst[out++] = *src;
      in_space = false;
    }
  }
  while (out > 0 && dst[out - 1] == ' ')
    out--;
  dst[out] = '\0';
}

static void format_gib_sum(double gib, unsigned cores, char *dst,
                           size_t dst_size) {
  if (gib < 0.0)
    gib = 0.0;
  unsigned long long scaled = (unsigned long long)(gib * 100.0 + 0.5);
  if (cores > 0) {
    printf_sn(dst, dst_size, "%llu.%02llu GiB (%u cores)", scaled / 100ULL,
              scaled % 100ULL, cores);
  } else {
    printf_sn(dst, dst_size, "%llu.%02llu GiB", scaled / 100ULL,
              scaled % 100ULL);
  }
}

void yc_telemetry_parse_line(ycTELEMETRY *t, const char *raw_line) {
  if (!t || !raw_line)
    return;
  char line[1024];
  copy_str(line, sizeof(line), raw_line);
  yc_strip_ansi(line);
  char *s = trim_inplace(line);
  if (!s || !s[0])
    return;

  if (t->pending_topo_section != 0) {
    int sec = t->pending_topo_section;
    t->pending_topo_section = 0;
    if (isdigit((unsigned char)s[0]) && strchr(s, ':') == NULL) {
      if (sec == 1) {
        copy_str(t->topo_logical, sizeof(t->topo_logical), s);
        if (!t->topology_summary[0]) {
          printf_sn(t->topology_summary, sizeof(t->topology_summary),
                    "Logical %s", t->topo_logical);
        }
        return;
      } else if (sec == 2) {
        copy_str(t->topo_physical, sizeof(t->topo_physical), s);
        if (t->topo_logical[0]) {
          printf_sn(t->topology_summary, sizeof(t->topology_summary),
                    "Logical %s / Physical %s", t->topo_logical,
                    t->topo_physical);
        } else {
          printf_sn(t->topology_summary, sizeof(t->topology_summary),
                    "Physical %s", t->topo_physical);
        }
        return;
      } else if (sec == 3 && t->numa_summary[0]) {
        char combined[128];
        printf_sn(combined, sizeof(combined), "%s %s", t->numa_summary, s);
        copy_str(t->numa_summary, sizeof(t->numa_summary), combined);
        return;
      }
    }
  }

  detect_active_kernel(t, s);

  if (strstr(s, "Component Stress Tester") != NULL) {
    t->active_mode = YC_MODE_STRESS;
    t->stage = YC_STAGE_STRESS;
    copy_str(t->stage_label, sizeof(t->stage_label), "Component Stress");
  }

  if (strstr(s, "Auto-Selecting:") != NULL) {
    t->stage = YC_STAGE_DISPATCH;
    copy_str(t->stage_label, sizeof(t->stage_label), yc_stage_name(t->stage));
    extract_after_colon(s, t->isa_dispatched, sizeof(t->isa_dispatched));
    if (t->progress < 0.05)
      t->progress = 0.05;
  } else if (strstr(s, "Series ") != NULL || strstr(s, "Basecase") != NULL) {
    t->stage = YC_STAGE_BASECASE;
    copy_str(t->stage_label, sizeof(t->stage_label), "Basecase");
    if (t->progress < 0.25)
      t->progress = 0.25;
  } else if (strstr(s, "FFT Forward") != NULL ||
             strstr(s, "Large Multiply") != NULL) {
    t->stage = YC_STAGE_FFT_FORWARD;
    copy_str(t->stage_label, sizeof(t->stage_label), "FFT Forward");
    if (t->progress < 0.45)
      t->progress = 0.45;
  } else if (strstr(s, "Pointwise") != NULL ||
             strstr(s, "Large Division") != NULL ||
             strstr(s, "InvSqrt") != NULL) {
    t->stage = YC_STAGE_POINTWISE;
    copy_str(t->stage_label, sizeof(t->stage_label), "Pointwise Multiply");
    if (t->progress < 0.60)
      t->progress = 0.60;
  } else if (strstr(s, "Inverse FFT") != NULL) {
    t->stage = YC_STAGE_FFT_INVERSE;
    copy_str(t->stage_label, sizeof(t->stage_label), "Inverse FFT");
    if (t->progress < 0.72)
      t->progress = 0.72;
  } else if (strstr(s, "Base Converting") != NULL ||
             strstr(s, "Processing Decimal") != NULL ||
             strstr(s, "Processing Hexadecimal") != NULL) {
    t->stage = YC_STAGE_BASE_CONV;
    copy_str(t->stage_label, sizeof(t->stage_label), "Base Conversion");
    if (t->progress < 0.85)
      t->progress = 0.85;
  } else if (strstr(s, "Spot Check:") != NULL ||
             strstr(s, "Verifying") != NULL) {
    t->stage = YC_STAGE_VERIFY;
    copy_str(t->stage_label, sizeof(t->stage_label), "Verification");
    if (t->progress < 0.95)
      t->progress = 0.95;
    if (strstr(s, "Good") != NULL) {
      extract_after_colon(s, t->validation_checksum,
                          sizeof(t->validation_checksum));
      if (t->status != YC_STATUS_FAIL)
        t->status = YC_STATUS_PASS;
    }
  }

  /* Stress Mode: Iteration & Total Elapsed Time */
  if (strncmp(s, "Iteration:", 10) == 0) {
    t->active_mode = YC_MODE_STRESS;
    t->stage = YC_STAGE_STRESS;
    copy_str(t->stage_label, sizeof(t->stage_label), "Component Stress");
    const char *p = s + 10;
    while (*p == ' ' || *p == '\t')
      p++;
    if (isdigit((unsigned char)*p)) {
      unsigned iter_n = (unsigned)strtoull(p, NULL, 10);
      t->stress_has_iteration = true;
      t->stress_last_iter_num = iter_n;
      if (iter_n + 1U > t->stress_iterations)
        t->stress_iterations = iter_n + 1U;
    }
    const char *et = strstr(s, "Total Elapsed Time:");
    if (et) {
      collapse_spaces(et + strlen("Total Elapsed Time:"), t->stress_elapsed,
                      sizeof(t->stress_elapsed));
      copy_str(t->wall_time, sizeof(t->wall_time), t->stress_elapsed);
    }
  } else if (strstr(s, "Total Elapsed Time:") != NULL) {
    const char *et = strstr(s, "Total Elapsed Time:");
    collapse_spaces(et + strlen("Total Elapsed Time:"), t->stress_elapsed,
                    sizeof(t->stress_elapsed));
    if (!t->wall_time[0])
      copy_str(t->wall_time, sizeof(t->wall_time), t->stress_elapsed);
  }

  /* Stress Mode: Running <TEST>: Passed|Failed   Test Speed: ... */
  if (strncmp(s, "Running ", 8) == 0) {
    const char *colon = strchr(s + 8, ':');
    if (colon && colon > s + 8) {
      char test_name[32];
      size_t nlen = (size_t)(colon - (s + 8));
      if (nlen >= sizeof(test_name))
        nlen = sizeof(test_name) - 1;
      memcpy(test_name, s + 8, nlen);
      test_name[nlen] = '\0';
      char *trimmed_name = trim_inplace(test_name);
      const char *after = colon + 1;
      bool is_pass = str_find_ci(after, "Passed") != NULL;
      bool is_fail = str_find_ci(after, "Failed") != NULL;
      if (is_pass || is_fail) {
        t->active_mode = YC_MODE_STRESS;
        t->stage = YC_STAGE_STRESS;
        copy_str(t->stage_label, sizeof(t->stage_label), "Component Stress");
        copy_str(t->active_kernel, sizeof(t->active_kernel), trimmed_name);
        copy_str(t->stress_last_test, sizeof(t->stress_last_test), trimmed_name);
        if (is_fail) {
          t->stress_failed_count++;
          copy_str(t->stress_last_result, sizeof(t->stress_last_result),
                   "Failed");
          t->status = YC_STATUS_FAIL;
          t->stage = YC_STAGE_ERROR;
          copy_str(t->failing_kernel, sizeof(t->failing_kernel), trimmed_name);
          printf_sn(t->stress_test_summary, sizeof(t->stress_test_summary),
                    "Running %s: Failed", trimmed_name);
          printf_sn(t->error_banner, sizeof(t->error_banner),
                    "FAIL — Running %s: Failed", trimmed_name);
        } else {
          t->stress_passed_count++;
          copy_str(t->stress_last_result, sizeof(t->stress_last_result),
                   "Passed");
          printf_sn(t->stress_test_summary, sizeof(t->stress_test_summary),
                    "Running %s: Passed", trimmed_name);
          if (t->status != YC_STATUS_FAIL) {
            printf_sn(t->status_banner, sizeof(t->status_banner),
                      "PASS — Running %s: Passed", trimmed_name);
          }
        }
        unsigned total_runs = t->stress_passed_count + t->stress_failed_count;
        if (total_runs > t->stress_iterations)
          t->stress_iterations = total_runs;
      }
    }
  }

  /* Stress Mode: Test Speed */
  if (strstr(s, "Test Speed:") != NULL) {
    const char *sp = strstr(s, "Test Speed:") + strlen("Test Speed:");
    collapse_spaces(sp, t->stress_speed, sizeof(t->stress_speed));
  }

  /* Stress Mode: Per-core memory allocation lines ("Core   0:  1.47 GiB  node 0 (100%)") */
  if (strncmp(s, "Core ", 5) == 0 && strchr(s, ':') != NULL &&
      (strstr(s, "GiB") != NULL || strstr(s, "MiB") != NULL)) {
    const char *colon = strchr(s, ':');
    double val = parse_relaxed_double(colon + 1);
    if (val > 0.0) {
      if (strstr(colon + 1, "MiB") != NULL)
        val /= 1024.0;
      t->stress_core_gib_sum += val;
      t->stress_core_count++;
      format_gib_sum(t->stress_core_gib_sum, t->stress_core_count,
                     t->stress_ram_alloc, sizeof(t->stress_ram_alloc));
      copy_str(t->memory_footprint, sizeof(t->memory_footprint),
               t->stress_ram_alloc);
      copy_str(t->peak_memory, sizeof(t->peak_memory), t->stress_ram_alloc);
    }
  }

  /* Stress Mode header memory total ("2   Memory:             48.5 GiB  ( 1.52 GiB per thread )") */
  if (strstr(s, "Memory:") != NULL &&
      strstr(s, "Working Memory") == NULL &&
      strstr(s, "Usable Memory") == NULL &&
      strstr(s, "Peak Memory") == NULL &&
      strstr(s, "Total Memory") == NULL &&
      (strstr(s, "GiB") != NULL || strstr(s, "MiB") != NULL ||
       strstr(s, "GB") != NULL || strstr(s, "MB") != NULL)) {
    const char *mp = strstr(s, "Memory:") + strlen("Memory:");
    collapse_spaces(mp, t->stress_reported_mem, sizeof(t->stress_reported_mem));
    if (!t->stress_ram_alloc[0])
      copy_str(t->stress_ram_alloc, sizeof(t->stress_ram_alloc),
               t->stress_reported_mem);
    if (!t->memory_footprint[0])
      copy_str(t->memory_footprint, sizeof(t->memory_footprint),
               t->stress_reported_mem);
    if (!t->peak_memory[0])
      copy_str(t->peak_memory, sizeof(t->peak_memory), t->stress_reported_mem);
  }

  if (strstr(s, "Working Memory...") != NULL) {
    const char *p = strstr(s, "Working Memory...") + strlen("Working Memory...");
    while (*p == ' ' || *p == '\t')
      p++;
    copy_str(t->memory_footprint, sizeof(t->memory_footprint), p);
    copy_str(t->peak_memory, sizeof(t->peak_memory), p);
  } else if (strncmp(s, "Peak Memory:", 12) == 0 ||
             strncmp(s, "Total Memory Used:", 18) == 0) {
    extract_after_colon(s, t->peak_memory, sizeof(t->peak_memory));
    if (!t->memory_footprint[0])
      copy_str(t->memory_footprint, sizeof(t->memory_footprint), t->peak_memory);
  } else if (strncmp(s, "Usable Memory:", 14) == 0) {
    if (!t->memory_footprint[0])
      extract_after_colon(s, t->memory_footprint, sizeof(t->memory_footprint));
  } else if (strstr(s, "Swap Space...") != NULL ||
             strstr(s, "Far Memory...") != NULL) {
    const char *p = strstr(s, "...");
    if (p) {
      p += 3;
      while (*p == ' ' || *p == '\t')
        p++;
      copy_str(t->swap_footprint, sizeof(t->swap_footprint), p);
    }
  }

  if (strncmp(s, "Total Computation Time:", 23) == 0) {
    extract_after_colon(s, t->total_compute_time,
                        sizeof(t->total_compute_time));
  } else if (strncmp(s, "Start-to-End Wall Time:", 23) == 0 ||
             strncmp(s, "Wall Time:", 10) == 0) {
    extract_after_colon(s, t->wall_time, sizeof(t->wall_time));
  } else if (strncmp(s, "CPU Utilization:", 16) == 0) {
    extract_after_colon(s, t->cpu_utilization, sizeof(t->cpu_utilization));
  } else if (strncmp(s, "Multi-core Efficiency:", 22) == 0) {
    extract_after_colon(s, t->multicore_efficiency,
                        sizeof(t->multicore_efficiency));
  } else if (strncmp(s, "Read Speed:", 11) == 0 ||
             strncmp(s, "Sequential Read:", 16) == 0) {
    extract_after_colon(s, t->io_read_speed, sizeof(t->io_read_speed));
  } else if (strncmp(s, "Write Speed:", 12) == 0 ||
             strncmp(s, "Sequential Write:", 17) == 0) {
    extract_after_colon(s, t->io_write_speed, sizeof(t->io_write_speed));
  } else if (strncmp(s, "Validation File:", 16) == 0) {
    if (!t->validation_checksum[0])
      extract_after_colon(s, t->validation_checksum,
                          sizeof(t->validation_checksum));
  } else if (strncmp(s, "Processor(s):", 13) == 0) {
    extract_after_colon(s, t->cpu_model, sizeof(t->cpu_model));
  } else if (strncmp(s, "Topology:", 9) == 0) {
    extract_after_colon(s, t->topology_summary, sizeof(t->topology_summary));
  } else if (strcmp(s, "Logical Cores:") == 0) {
    t->pending_topo_section = 1;
  } else if (strcmp(s, "Physical Cores:") == 0) {
    t->pending_topo_section = 2;
  } else if (strncmp(s, "NUMA Node", 9) == 0) {
    copy_str(t->numa_summary, sizeof(t->numa_summary), s);
    size_t nlen = strlen(s);
    if (nlen > 0 && s[nlen - 1] == ':')
      t->pending_topo_section = 3;
  } else if (strncmp(s, "Tuning Profile:", 15) == 0 && !t->isa_dispatched[0]) {
    extract_after_colon(s, t->isa_dispatched, sizeof(t->isa_dispatched));
  }

  if (strstr(s, "Computation Error") != NULL ||
      strstr(s, "Coefficient Mismatch") != NULL ||
      strstr(s, "Hardware Instability") != NULL ||
      strstr(s, "Verification Failed") != NULL ||
      strstr(s, "Spot Check: Failed") != NULL ||
      strstr(s, "Error(s) Encountered") != NULL) {
    t->status = YC_STATUS_FAIL;
    t->stage = YC_STAGE_ERROR;
    copy_str(t->stage_label, sizeof(t->stage_label), "Error");
    if (t->active_kernel[0])
      copy_str(t->failing_kernel, sizeof(t->failing_kernel), t->active_kernel);
    if (t->failing_kernel[0]) {
      printf_sn(t->error_banner, sizeof(t->error_banner),
                "FAIL — Computation Error in kernel %s (Hardware Instability)",
                t->failing_kernel);
    } else {
      copy_str(t->error_banner, sizeof(t->error_banner),
               "FAIL — Coefficient Mismatch / Hardware Instability");
    }
  } else if (strstr(s, "Out of Memory") != NULL ||
             strstr(s, "Failed to allocate") != NULL ||
             strstr(s, "Insufficient memory") != NULL) {
    t->status = YC_STATUS_FAIL;
    t->stage = YC_STAGE_ERROR;
    copy_str(t->stage_label, sizeof(t->stage_label), "Out of Memory");
    copy_str(t->error_banner, sizeof(t->error_banner),
             "FAIL — Out-of-Memory Allocation Fault");
  } else if (strstr(s, "CPU does not support") != NULL ||
             strstr(s, "No compatible binary") != NULL) {
    t->status = YC_STATUS_FAIL;
    t->stage = YC_STAGE_ERROR;
    copy_str(t->stage_label, sizeof(t->stage_label), "Dispatcher Error");
    copy_str(t->error_banner, sizeof(t->error_banner),
             "FAIL — Binary Dispatcher ISA Failure");
  }
}

bool yc_telemetry_parse_json_event(ycTELEMETRY *t, const char *json_line) {
  if (!t || !json_line || json_line[0] != '{')
    return false;

  char sv[YC_TEXT_MAX];
  double dv = 0.0;
  bool parsed_any = false;

  if (json_get_string(json_line, "stage", sv, sizeof(sv))) {
    copy_str(t->stage_label, sizeof(t->stage_label), sv);
    if (str_find_ci(sv, "basecase"))
      t->stage = YC_STAGE_BASECASE;
    else if (str_find_ci(sv, "forward"))
      t->stage = YC_STAGE_FFT_FORWARD;
    else if (str_find_ci(sv, "pointwise"))
      t->stage = YC_STAGE_POINTWISE;
    else if (str_find_ci(sv, "inverse"))
      t->stage = YC_STAGE_FFT_INVERSE;
    else if (str_find_ci(sv, "conversion") || str_find_ci(sv, "base"))
      t->stage = YC_STAGE_BASE_CONV;
    else if (str_find_ci(sv, "verif"))
      t->stage = YC_STAGE_VERIFY;
    parsed_any = true;
  }
  if (json_get_double(json_line, "progress", &dv)) {
    t->progress = dv > 1.0 ? dv / 100.0 : dv;
    parsed_any = true;
  }
  if (json_get_double(json_line, "elapsed_sec", &dv)) {
    t->elapsed_sec = dv;
    parsed_any = true;
  }
  if (json_get_double(json_line, "eta_sec", &dv)) {
    t->eta_sec = dv;
    parsed_any = true;
  }
  if (json_get_string(json_line, "memory", sv, sizeof(sv))) {
    copy_str(t->memory_footprint, sizeof(t->memory_footprint), sv);
    copy_str(t->peak_memory, sizeof(t->peak_memory), sv);
    parsed_any = true;
  }
  if (json_get_string(json_line, "swap", sv, sizeof(sv))) {
    copy_str(t->swap_footprint, sizeof(t->swap_footprint), sv);
    parsed_any = true;
  }
  if (json_get_string(json_line, "kernel", sv, sizeof(sv))) {
    copy_str(t->active_kernel, sizeof(t->active_kernel), sv);
    parsed_any = true;
  }
  if (json_get_string(json_line, "compute_time", sv, sizeof(sv))) {
    copy_str(t->total_compute_time, sizeof(t->total_compute_time), sv);
    parsed_any = true;
  }
  if (json_get_string(json_line, "wall_time", sv, sizeof(sv))) {
    copy_str(t->wall_time, sizeof(t->wall_time), sv);
    parsed_any = true;
  }
  if (json_get_string(json_line, "cpu_utilization", sv, sizeof(sv))) {
    copy_str(t->cpu_utilization, sizeof(t->cpu_utilization), sv);
    parsed_any = true;
  }
  if (json_get_string(json_line, "efficiency", sv, sizeof(sv))) {
    copy_str(t->multicore_efficiency, sizeof(t->multicore_efficiency), sv);
    parsed_any = true;
  }
  if (json_get_string(json_line, "checksum", sv, sizeof(sv))) {
    copy_str(t->validation_checksum, sizeof(t->validation_checksum), sv);
    parsed_any = true;
  }
  if (json_get_string(json_line, "status", sv, sizeof(sv))) {
    if (strcasecmp(sv, "pass") == 0 || strcasecmp(sv, "verified") == 0) {
      t->status = YC_STATUS_PASS;
      t->stage = YC_STAGE_COMPLETE;
      t->progress = 1.0;
    } else if (strcasecmp(sv, "fail") == 0 || strcasecmp(sv, "error") == 0) {
      t->status = YC_STATUS_FAIL;
      t->stage = YC_STAGE_ERROR;
      if (t->active_kernel[0])
        copy_str(t->failing_kernel, sizeof(t->failing_kernel),
                 t->active_kernel);
      char err_msg[YC_TEXT_MAX];
      if (json_get_string(json_line, "error", err_msg, sizeof(err_msg))) {
        if (t->failing_kernel[0]) {
          printf_sn(t->error_banner, sizeof(t->error_banner),
                    "FAIL (%s) — %s", t->failing_kernel, err_msg);
        } else {
          printf_sn(t->error_banner, sizeof(t->error_banner), "FAIL — %s",
                    err_msg);
        }
      }
    } else if (strcasecmp(sv, "running") == 0) {
      t->status = YC_STATUS_RUNNING;
    }
    parsed_any = true;
  }
  return parsed_any;
}

/* Tolerant y-cruncher ACFG / key-value frame parser fallback (-ctype:acfg) */
bool yc_telemetry_parse_acfg_event(ycTELEMETRY *t, const char *acfg_line) {
  if (!t || !acfg_line || !acfg_line[0])
    return false;
  char buf[1024];
  copy_str(buf, sizeof(buf), acfg_line);
  yc_strip_ansi(buf);
  char *s = trim_inplace(buf);
  if (!s || !s[0] || s[0] == '{' || s[0] == '}' || s[0] == '#')
    return false;

  char *sep = strchr(s, ':');
  char *eq = strchr(s, '=');
  if (!sep || (eq && eq < sep))
    sep = eq;
  if (!sep)
    return false;
  *sep = '\0';
  char *key = trim_inplace(s);
  char *val = trim_inplace(sep + 1);
  /* Strip optional surrounding quotes or trailing comma from acfg values */
  size_t vlen = strlen(val);
  while (vlen > 0 && (val[vlen - 1] == ',' || val[vlen - 1] == ';'))
    val[--vlen] = '\0';
  if (vlen >= 2 && val[0] == '"' && val[vlen - 1] == '"') {
    val[vlen - 1] = '\0';
    val++;
  }
  size_t klen = strlen(key);
  if (klen >= 2 && key[0] == '"' && key[klen - 1] == '"') {
    key[klen - 1] = '\0';
    key++;
  }
  if (!key[0] || !val[0])
    return false;

  if (strcasecmp(key, "stage") == 0) {
    copy_str(t->stage_label, sizeof(t->stage_label), val);
    if (str_find_ci(val, "basecase"))
      t->stage = YC_STAGE_BASECASE;
    else if (str_find_ci(val, "forward"))
      t->stage = YC_STAGE_FFT_FORWARD;
    else if (str_find_ci(val, "pointwise"))
      t->stage = YC_STAGE_POINTWISE;
    else if (str_find_ci(val, "inverse"))
      t->stage = YC_STAGE_FFT_INVERSE;
    else if (str_find_ci(val, "conversion") || str_find_ci(val, "base"))
      t->stage = YC_STAGE_BASE_CONV;
    else if (str_find_ci(val, "verif"))
      t->stage = YC_STAGE_VERIFY;
    return true;
  }
  if (strcasecmp(key, "progress") == 0) {
    double dv = parse_relaxed_double(val);
    t->progress = dv > 1.0 ? dv / 100.0 : dv;
    return true;
  }
  if (strcasecmp(key, "memory") == 0) {
    copy_str(t->memory_footprint, sizeof(t->memory_footprint), val);
    copy_str(t->peak_memory, sizeof(t->peak_memory), val);
    return true;
  }
  if (strcasecmp(key, "swap") == 0) {
    copy_str(t->swap_footprint, sizeof(t->swap_footprint), val);
    return true;
  }
  if (strcasecmp(key, "kernel") == 0) {
    copy_str(t->active_kernel, sizeof(t->active_kernel), val);
    return true;
  }
  if (strcasecmp(key, "compute_time") == 0) {
    copy_str(t->total_compute_time, sizeof(t->total_compute_time), val);
    return true;
  }
  if (strcasecmp(key, "wall_time") == 0) {
    copy_str(t->wall_time, sizeof(t->wall_time), val);
    return true;
  }
  if (strcasecmp(key, "cpu_utilization") == 0) {
    copy_str(t->cpu_utilization, sizeof(t->cpu_utilization), val);
    return true;
  }
  if (strcasecmp(key, "efficiency") == 0) {
    copy_str(t->multicore_efficiency, sizeof(t->multicore_efficiency), val);
    return true;
  }
  if (strcasecmp(key, "checksum") == 0) {
    copy_str(t->validation_checksum, sizeof(t->validation_checksum), val);
    return true;
  }
  if (strcasecmp(key, "status") == 0) {
    if (strcasecmp(val, "pass") == 0 || strcasecmp(val, "verified") == 0) {
      t->status = YC_STATUS_PASS;
      t->stage = YC_STAGE_COMPLETE;
      t->progress = 1.0;
    } else if (strcasecmp(val, "fail") == 0 || strcasecmp(val, "error") == 0) {
      t->status = YC_STATUS_FAIL;
      t->stage = YC_STAGE_ERROR;
    } else if (strcasecmp(val, "running") == 0) {
      t->status = YC_STATUS_RUNNING;
    }
    return true;
  }
  return false;
}

/* ---------- Validation File / Digit Viewer Inspection ---------- */

bool yc_inspect_validation_file(const char *path, ycTELEMETRY *telemetry,
                                char *summary_out, size_t summary_size) {
  if (!path || !path[0] || !telemetry)
    return false;
  char buf[16384];
  ssize_t got = read_entire_file(path, buf, sizeof(buf));
  if (got <= 0) {
    yc_telemetry_reset(telemetry);
    telemetry->status = YC_STATUS_FAIL;
    copy_str(telemetry->error_banner, sizeof(telemetry->error_banner),
             "FAIL — Cannot open validation file");
    return false;
  }

  yc_telemetry_reset(telemetry);
  if (summary_out && summary_size > 0)
    copy_str(summary_out, summary_size, buf);

  bool has_checksum = false;
  char *cursor = buf;
  while (cursor && *cursor) {
    char *line = cursor;
    char *nl = strchr(cursor, '\n');
    if (nl) {
      *nl = '\0';
      cursor = nl + 1;
    } else {
      cursor = NULL;
    }
    yc_telemetry_parse_line(telemetry, line);
    if (strstr(line, "Checksum:") != NULL ||
        strstr(line, "Validation Version:") != NULL) {
      has_checksum = true;
      if (!telemetry->validation_checksum[0])
        extract_after_colon(line, telemetry->validation_checksum,
                            sizeof(telemetry->validation_checksum));
    }
  }

  if (telemetry->status != YC_STATUS_FAIL) {
    telemetry->status =
        (has_checksum || telemetry->validation_checksum[0]) ? YC_STATUS_PASS
                                                            : YC_STATUS_IDLE;
    telemetry->stage = YC_STAGE_COMPLETE;
    copy_str(telemetry->stage_label, sizeof(telemetry->stage_label),
             "Validation Inspected");
    telemetry->progress = 1.0;
  }
  return true;
}

/* ---------- Ephemeral Loopback TCP Port Allocation ---------- */

int yc_bind_loopback_ephemeral(uint16_t *port_out) {
  int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0)
    return -1;
  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  addr.sin_port = 0;
  if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
    close(fd);
    return -1;
  }
  socklen_t len = sizeof(addr);
  if (getsockname(fd, (struct sockaddr *)&addr, &len) != 0) {
    close(fd);
    return -1;
  }
  if (port_out)
    *port_out = ntohs(addr.sin_port);
  return fd;
}

/* ---------- Asynchronous Event-Driven Process & IPC Session ---------- */

ycSESSION *yc_session_new(ycLOG_CALLBACK on_log,
                          ycTELEMETRY_CALLBACK on_telemetry, void *userdata) {
  ycSESSION *s = malloc(sizeof(*s));
  if (!s)
    return NULL;
  memset(s, 0, sizeof(*s));
  s->on_log = on_log;
  s->on_telemetry = on_telemetry;
  s->userdata = userdata;
  s->child_pid = -1;
  s->pipe_fd = -1;
  s->slave_fd = -1;
  yc_telemetry_reset(&s->telemetry);
  return s;
}

static void close_session_fds(ycSESSION *s) {
  if (!s)
    return;
  if (s->pipe_fd >= 0) {
    close(s->pipe_fd);
    s->pipe_fd = -1;
  }
  if (s->slave_fd >= 0) {
    close(s->slave_fd);
    s->slave_fd = -1;
  }
}

void yc_session_free(ycSESSION *session) {
  if (!session)
    return;
  yc_session_abort(session);
  close_session_fds(session);
  free(session);
}

static bool ensure_child_soft_rlimits(void) {
  struct rlimit rt;
  struct rlimit nice_rl;
  struct rlimit mem_rl;
  if (prlimit(0, RLIMIT_RTPRIO, NULL, &rt) != 0 ||
      prlimit(0, RLIMIT_NICE, NULL, &nice_rl) != 0 ||
      prlimit(0, RLIMIT_MEMLOCK, NULL, &mem_rl) != 0) {
    return false;
  }

  if (rt.rlim_cur < 99ULL && rt.rlim_max >= 99ULL) {
    struct rlimit next = {99ULL, rt.rlim_max};
    if (prlimit(0, RLIMIT_RTPRIO, &next, NULL) == 0)
      rt.rlim_cur = 99ULL;
  }
  if (nice_rl.rlim_cur < 40ULL && nice_rl.rlim_max >= 40ULL) {
    struct rlimit next = {40ULL, nice_rl.rlim_max};
    if (prlimit(0, RLIMIT_NICE, &next, NULL) == 0)
      nice_rl.rlim_cur = 40ULL;
  }
  if (mem_rl.rlim_cur != RLIM_INFINITY && mem_rl.rlim_max == RLIM_INFINITY) {
    struct rlimit next = {RLIM_INFINITY, RLIM_INFINITY};
    if (prlimit(0, RLIMIT_MEMLOCK, &next, NULL) == 0)
      mem_rl.rlim_cur = RLIM_INFINITY;
  }

  return rt.rlim_cur >= 99ULL && nice_rl.rlim_cur >= 40ULL &&
         mem_rl.rlim_cur == RLIM_INFINITY;
}

static bool elevate_child_rlimits_via_ipc(void) {
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0)
    return false;

  int flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
    close(fd);
    return false;
  }

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  size_t path_len = strlen(IPC_PATH);
  if (path_len >= sizeof(addr.sun_path)) {
    close(fd);
    return false;
  }
  memcpy(addr.sun_path, IPC_PATH, path_len + 1);

  if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
    if (errno != EINPROGRESS && errno != EAGAIN) {
      close(fd);
      return false;
    }
    struct pollfd pfd = {.fd = fd, .events = POLLOUT, .revents = 0};
    if (poll(&pfd, 1, 400) != 1 || !(pfd.revents & POLLOUT)) {
      close(fd);
      return false;
    }
    int sock_err = 0;
    socklen_t slen = sizeof(sock_err);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &sock_err, &slen) != 0 ||
        sock_err != 0) {
      close(fd);
      return false;
    }
  }

  static const char k_frame[] = "X3D/2 ELEVATE_SELF\n";
  size_t sent = 0;
  size_t frame_len = sizeof(k_frame) - 1;
  while (sent < frame_len) {
    ssize_t w = send(fd, k_frame + sent, frame_len - sent, MSG_NOSIGNAL);
    if (w > 0) {
      sent += (size_t)w;
      continue;
    }
    if (w < 0 && errno == EINTR)
      continue;
    if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      struct pollfd pfd = {.fd = fd, .events = POLLOUT, .revents = 0};
      if (poll(&pfd, 1, 400) == 1 && (pfd.revents & POLLOUT))
        continue;
    }
    close(fd);
    return false;
  }

  char reply[32];
  memset(reply, 0, sizeof(reply));
  struct pollfd rpfd = {.fd = fd, .events = POLLIN, .revents = 0};
  ssize_t got = -1;
  if (poll(&rpfd, 1, 500) == 1 && (rpfd.revents & (POLLIN | POLLHUP)))
    got = recv(fd, reply, sizeof(reply) - 1, 0);
  close(fd);
  return got >= 2 && reply[0] == 'O' && reply[1] == 'K';
}

static bool spawn_child(ycSESSION *s, const ycARGV *args, bool slave_attempt,
                        uint16_t slave_port) {
  int pipefd[2];
  if (pipe2(pipefd, O_CLOEXEC) != 0)
    return false;

  pid_t pid = fork();
  if (pid < 0) {
    close(pipefd[0]);
    close(pipefd[1]);
    return false;
  }

  if (pid == 0) {
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    setpgid(0, 0);

    bool elevated = ensure_child_soft_rlimits();
    if (!elevated && elevate_child_rlimits_via_ipc())
      elevated = ensure_child_soft_rlimits();

    char *exec_argv[YC_MAX_ARGS];
    size_t i = 0;
    for (; i < args->argc && i + 1 < YC_MAX_ARGS; i++) {
      if (elevated && s->cfg.priority >= YC_PRIO_HIGH &&
          strcmp(args->argv[i], "priority:-1") == 0) {
        exec_argv[i] = (char *)"priority:0";
      } else {
        exec_argv[i] = args->argv[i];
      }
    }
    exec_argv[i] = NULL;

    int nice_val = yc_priority_linux_nice(s->cfg.priority);
    if (nice_val != 0)
      (void)setpriority(PRIO_PROCESS, 0, nice_val);

    const char *aff = resolve_effective_affinity(&s->cfg);
    if (aff && aff[0])
      (void)apply_cpu_affinity_mask(aff);

    if (s->cfg.log_dir[0])
      (void)chdir(s->cfg.log_dir);

    int devnull = open("/dev/null", O_RDONLY);
    if (devnull >= 0) {
      dup2(devnull, FILENO_STDIN);
      close(devnull);
    }
    dup2(pipefd[1], FILENO_STDOUT);
    dup2(pipefd[1], FILENO_STDERR);
    close(pipefd[0]);
    close(pipefd[1]);

    execv(exec_argv[0], exec_argv);
    _exit(127);
  }

  close(pipefd[1]);
  int flags = fcntl(pipefd[0], F_GETFL, 0);
  if (flags >= 0)
    fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);

  s->child_pid = pid;
  s->pipe_fd = pipefd[0];
  s->slave_mode_attempt = slave_attempt;
  s->slave_port = slave_port;
  s->slave_connected = false;
  s->slave_cmd_sent = false;
  s->slave_unsupported_seen = false;
  s->running = true;
  return true;
}

static bool try_connect_slave(ycSESSION *s) {
  if (!s || !s->slave_mode_attempt || s->slave_port == 0 || s->slave_connected)
    return false;
  if (s->slave_fd < 0) {
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0)
      return false;
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(s->slave_port);
    int rc = connect(fd, (struct sockaddr *)&addr, sizeof(addr));
    if (rc == 0) {
      s->slave_fd = fd;
      s->slave_connected = true;
      s->telemetry.used_slave_mode = true;
    } else if (errno == EINPROGRESS) {
      s->slave_fd = fd;
      return false;
    } else {
      close(fd);
      return false;
    }
  } else {
    int so_err = 0;
    socklen_t slen = sizeof(so_err);
    if (getsockopt(s->slave_fd, SOL_SOCKET, SO_ERROR, &so_err, &slen) == 0 &&
        so_err == 0) {
      s->slave_connected = true;
      s->telemetry.used_slave_mode = true;
    } else {
      close(s->slave_fd);
      s->slave_fd = -1;
      return false;
    }
  }

  if (s->slave_connected && !s->slave_cmd_sent) {
    char payload[8192];
    if (yc_serialize_slave_json(&s->cfg, payload, sizeof(payload))) {
      ssize_t w = send(s->slave_fd, payload, strlen(payload), MSG_NOSIGNAL);
      if (w > 0)
        s->slave_cmd_sent = true;
    }
  }
  return s->slave_connected;
}

static bool launch_fallback_cli(ycSESSION *s) {
  ycARGV args;
  if (!build_cli_argv(&s->state, &s->cfg,
                      s->telemetry.logfile_path[0] ? s->telemetry.logfile_path
                                                   : NULL,
                      &args))
    return false;
  s->fallback_attempted = true;
  s->telemetry.used_slave_mode = false;
  const char *notice =
      "[controller] TCP Slave Mode unavailable on binary; switching to "
      "One-Shot CLI execution plane.\n";
  emit_log(s, notice, strlen(notice));
  return spawn_child(s, &args, false, 0);
}

bool yc_session_start(ycSESSION *session, const ycSTATE *state,
                      const ycCONFIG *cfg) {
  if (!session || !cfg || session->running)
    return false;

  yc_telemetry_reset(&session->telemetry);
  session->telemetry.active_mode = cfg->mode;
  session->cfg = *cfg;
  session->abort_requested = false;
  session->fallback_attempted = false;
  session->line_len = 0;
  session->json_len = 0;

  if (cfg->mode == YC_MODE_VERIFY && cfg->verify_file_path[0]) {
    char summary[YC_LOG_CHUNK_MAX];
    bool ok = yc_inspect_validation_file(cfg->verify_file_path,
                                         &session->telemetry, summary,
                                         sizeof(summary));
    if (summary[0])
      emit_log(session, summary, strlen(summary));
    emit_telemetry(session, true);
    return ok;
  }

  const char *bin = (state && state->binary_path[0]) ? state->binary_path : "";
  ycSTATE validated;
  if (!yc_validate_binary(bin, &validated)) {
    session->telemetry.status = YC_STATUS_FAIL;
    session->telemetry.stage = YC_STAGE_ERROR;
    printf_sn(session->telemetry.error_banner,
              sizeof(session->telemetry.error_banner), "FAIL — %s",
              validated.status_message);
    emit_telemetry(session, true);
    return false;
  }
  session->state = validated;

  if (!session->cfg.log_dir[0])
    (void)yc_default_log_dir(session->cfg.log_dir, sizeof(session->cfg.log_dir));
  (void)mkdir_p(session->cfg.log_dir, 0755);

  struct timespec wall_ts;
  if (clock_gettime(CLOCK_REALTIME, &wall_ts) != 0)
    wall_ts.tv_sec = 0;
  printf_sn(session->telemetry.logfile_path,
            sizeof(session->telemetry.logfile_path), "%s/ycruncher-%ld.log",
            session->cfg.log_dir, (long)wall_ts.tv_sec);

  clock_gettime(CLOCK_MONOTONIC, &session->start_ts);
  session->last_emit_ts = session->start_ts;
  session->telemetry.status = YC_STATUS_RUNNING;
  session->telemetry.stage = YC_STAGE_DISPATCH;
  copy_str(session->telemetry.stage_label,
           sizeof(session->telemetry.stage_label),
           yc_stage_name(YC_STAGE_DISPATCH));
  session->telemetry.progress = 0.02;

  bool try_slave = (cfg->transport == YC_TRANSPORT_SLAVE) ||
                   (cfg->transport == YC_TRANSPORT_SLAVE_ACFG) ||
                   (cfg->transport == YC_TRANSPORT_AUTO &&
                    cfg->mode != YC_MODE_SYSINFO_IO);
  bool use_acfg = (cfg->transport == YC_TRANSPORT_SLAVE_ACFG);

  if (try_slave) {
    uint16_t port = 0;
    int probe_sock = yc_bind_loopback_ephemeral(&port);
    if (probe_sock >= 0) {
      close(probe_sock);
      ycARGV slave_args;
      if (build_slave_argv(&session->state, &session->cfg, port, use_acfg,
                           session->telemetry.logfile_path, &slave_args) &&
          spawn_child(session, &slave_args, true, port)) {
        session->slave_use_acfg = use_acfg;
        emit_telemetry(session, true);
        return true;
      }
    }
    if (cfg->transport == YC_TRANSPORT_SLAVE ||
        cfg->transport == YC_TRANSPORT_SLAVE_ACFG) {
      session->telemetry.status = YC_STATUS_FAIL;
      copy_str(session->telemetry.error_banner,
               sizeof(session->telemetry.error_banner),
               "FAIL — Unable to allocate 127.0.0.1 ephemeral port for Slave Mode");
      emit_telemetry(session, true);
      return false;
    }
  }

  ycARGV cli_args;
  if (!build_cli_argv(&session->state, &session->cfg,
                      session->telemetry.logfile_path, &cli_args) ||
      !spawn_child(session, &cli_args, false, 0)) {
    session->telemetry.status = YC_STATUS_FAIL;
    copy_str(session->telemetry.error_banner,
             sizeof(session->telemetry.error_banner),
             "FAIL — Failed to spawn y-cruncher child process");
    emit_telemetry(session, true);
    return false;
  }

  emit_telemetry(session, true);
  return true;
}

void yc_session_abort(ycSESSION *session) {
  if (!session || !session->running)
    return;
  session->abort_requested = true;

  if (session->slave_fd >= 0 && session->slave_connected) {
    static const char k_abort[] = "{\"command\":\"abort\"}\n";
    (void)send(session->slave_fd, k_abort, sizeof(k_abort) - 1, MSG_NOSIGNAL);
  }

  if (session->child_pid > 0) {
    kill(-session->child_pid, SIGINT);
    int status = 0;
    for (int i = 0; i < 10; i++) {
      if (waitpid(session->child_pid, &status, WNOHANG) > 0) {
        session->child_pid = -1;
        break;
      }
      sleep_ms(30);
    }
    if (session->child_pid > 0) {
      kill(-session->child_pid, SIGTERM);
      sleep_ms(50);
      if (waitpid(session->child_pid, &status, WNOHANG) == 0) {
        kill(-session->child_pid, SIGKILL);
        (void)waitpid(session->child_pid, &status, 0);
      }
      session->child_pid = -1;
    }
  }

  close_session_fds(session);
  session->running = false;
  session->telemetry.status = YC_STATUS_ABORTED;
  session->telemetry.stage = YC_STAGE_IDLE;
  copy_str(session->telemetry.stage_label,
           sizeof(session->telemetry.stage_label), "Aborted");
  emit_telemetry(session, true);
}

bool yc_session_is_running(const ycSESSION *session) {
  return session && session->running;
}

int yc_session_get_fd(const ycSESSION *session) {
  return session ? session->pipe_fd : -1;
}

int yc_session_get_aux_fd(const ycSESSION *session) {
  return session ? session->slave_fd : -1;
}

static void process_stdout_bytes(ycSESSION *s, const char *data, size_t len) {
  char clean[YC_LOG_CHUNK_MAX + 1];
  size_t copy_n = len < YC_LOG_CHUNK_MAX ? len : YC_LOG_CHUNK_MAX;
  memcpy(clean, data, copy_n);
  clean[copy_n] = '\0';
  yc_strip_ansi(clean);
  emit_log(s, clean, strlen(clean));
  for (size_t i = 0; i < len; i++) {
    char c = data[i];
    if (c == '\n' || c == '\r' || s->line_len + 1 >= sizeof(s->line_buf)) {
      if (s->line_len > 0) {
        s->line_buf[s->line_len] = '\0';
        if (s->slave_mode_attempt &&
            (strstr(s->line_buf, "Invalid Parameter: slave") != NULL ||
             strstr(s->line_buf, "Unknown Parameter: slave") != NULL)) {
          s->slave_unsupported_seen = true;
        }
        yc_telemetry_parse_line(&s->telemetry, s->line_buf);
        s->line_len = 0;
      }
    } else {
      s->line_buf[s->line_len++] = c;
    }
  }
}

static void process_slave_bytes(ycSESSION *s, const char *data, size_t len) {
  for (size_t i = 0; i < len; i++) {
    char c = data[i];
    if (c == '\n' || s->json_len + 1 >= sizeof(s->json_buf)) {
      if (s->json_len > 0) {
        s->json_buf[s->json_len] = '\0';
        bool ok = false;
        if (!s->slave_use_acfg)
          ok = yc_telemetry_parse_json_event(&s->telemetry, s->json_buf);
        if (!ok)
          (void)yc_telemetry_parse_acfg_event(&s->telemetry, s->json_buf);
        char msg[YC_TEXT_MAX];
        if (json_get_string(s->json_buf, "log", msg, sizeof(msg)) && msg[0]) {
          emit_log(s, msg, strlen(msg));
          emit_log(s, "\n", 1);
        }
        s->json_len = 0;
      }
    } else {
      s->json_buf[s->json_len++] = c;
    }
  }
}

bool yc_session_handle_io(ycSESSION *session) {
  if (!session || !session->running)
    return false;

  if (session->slave_mode_attempt && !session->slave_connected &&
      !session->slave_unsupported_seen) {
    (void)try_connect_slave(session);
  }

  if (session->slave_fd >= 0 && session->slave_connected) {
    char jchunk[1024];
    for (;;) {
      ssize_t rd = recv(session->slave_fd, jchunk, sizeof(jchunk), MSG_DONTWAIT);
      if (rd > 0) {
        process_slave_bytes(session, jchunk, (size_t)rd);
      } else if (rd == 0) {
        close(session->slave_fd);
        session->slave_fd = -1;
        break;
      } else {
        break;
      }
    }
  }

  bool pipe_eof = false;
  if (session->pipe_fd >= 0) {
    char chunk[YC_LOG_CHUNK_MAX];
    for (;;) {
      ssize_t rd = read(session->pipe_fd, chunk, sizeof(chunk));
      if (rd > 0) {
        process_stdout_bytes(session, chunk, (size_t)rd);
      } else if (rd == 0) {
        pipe_eof = true;
        break;
      } else {
        if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
          pipe_eof = true;
        break;
      }
    }
  }

  bool child_exited = false;
  int status = 0;
  if (session->child_pid > 0) {
    pid_t w = waitpid(session->child_pid, &status, pipe_eof ? 0 : WNOHANG);
    if (w == session->child_pid) {
      session->child_pid = -1;
      child_exited = true;
    }
  } else if (pipe_eof) {
    child_exited = true;
  }

  if (child_exited || pipe_eof) {
    if (session->line_len > 0) {
      session->line_buf[session->line_len] = '\0';
      if (session->slave_mode_attempt &&
          (strstr(session->line_buf, "Invalid Parameter: slave") != NULL ||
           strstr(session->line_buf, "Unknown Parameter: slave") != NULL)) {
        session->slave_unsupported_seen = true;
      }
      yc_telemetry_parse_line(&session->telemetry, session->line_buf);
      session->line_len = 0;
    }

    close_session_fds(session);

    if (!session->abort_requested && session->slave_mode_attempt &&
        session->slave_unsupported_seen && !session->fallback_attempted &&
        session->cfg.transport == YC_TRANSPORT_AUTO) {
      if (launch_fallback_cli(session)) {
        emit_telemetry(session, false);
        return true;
      }
    }

    session->running = false;
    session->telemetry.elapsed_sec = elapsed_since(&session->start_ts);
    session->telemetry.eta_sec = 0.0;

    if (WIFEXITED(status))
      session->telemetry.exit_code = WEXITSTATUS(status);
    else if (WIFSIGNALED(status))
      session->telemetry.exit_code = 128 + WTERMSIG(status);

    if (session->abort_requested) {
      session->telemetry.status = YC_STATUS_ABORTED;
      session->telemetry.stage = YC_STAGE_IDLE;
      copy_str(session->telemetry.stage_label,
               sizeof(session->telemetry.stage_label), "Aborted");
    } else if (session->telemetry.status == YC_STATUS_FAIL) {
      /* Preserve detailed failure banner */
    } else if (session->telemetry.exit_code != 0 &&
               !(session->cfg.mode == YC_MODE_SYSINFO_IO &&
                 session->cfg.sysinfo_action == YC_SYSINFO_HW &&
                 session->telemetry.isa_dispatched[0])) {
      session->telemetry.status = YC_STATUS_FAIL;
      session->telemetry.stage = YC_STAGE_ERROR;
      copy_str(session->telemetry.stage_label,
               sizeof(session->telemetry.stage_label), "Exited with Error");
      if (session->telemetry.active_kernel[0]) {
        copy_str(session->telemetry.failing_kernel,
                 sizeof(session->telemetry.failing_kernel),
                 session->telemetry.active_kernel);
        printf_sn(session->telemetry.error_banner,
                  sizeof(session->telemetry.error_banner),
                  "FAIL — Exit code %d during %s",
                  session->telemetry.exit_code,
                  session->telemetry.failing_kernel);
      } else {
        printf_sn(session->telemetry.error_banner,
                  sizeof(session->telemetry.error_banner),
                  "FAIL — Process exited with code %d",
                  session->telemetry.exit_code);
      }
    } else {
      session->telemetry.status = YC_STATUS_PASS;
      session->telemetry.stage = YC_STAGE_COMPLETE;
      copy_str(session->telemetry.stage_label,
               sizeof(session->telemetry.stage_label), "Completed");
      session->telemetry.progress = 1.0;

      if (session->telemetry.active_mode == YC_MODE_STRESS ||
          session->telemetry.stress_passed_count > 0) {
        if (!session->telemetry.stress_elapsed[0] &&
            session->telemetry.elapsed_sec > 0.0) {
          unsigned long long cs =
              (unsigned long long)(session->telemetry.elapsed_sec * 100.0 + 0.5);
          printf_sn(session->telemetry.stress_elapsed,
                    sizeof(session->telemetry.stress_elapsed),
                    "%llu.%02llu seconds", cs / 100ULL, cs % 100ULL);
        }
        if (session->telemetry.stress_test_summary[0]) {
          if (session->telemetry.stress_iterations > 1) {
            printf_sn(session->telemetry.status_banner,
                      sizeof(session->telemetry.status_banner),
                      "PASS — %s (%u iterations)",
                      session->telemetry.stress_test_summary,
                      session->telemetry.stress_iterations);
          } else {
            printf_sn(session->telemetry.status_banner,
                      sizeof(session->telemetry.status_banner), "PASS — %s",
                      session->telemetry.stress_test_summary);
          }
        } else {
          copy_str(session->telemetry.status_banner,
                   sizeof(session->telemetry.status_banner),
                   "PASS — Stress Run Completed");
        }
      } else if (session->cfg.mode == YC_MODE_SYSINFO_IO) {
        copy_str(session->telemetry.status_banner,
                 sizeof(session->telemetry.status_banner),
                 session->cfg.sysinfo_action == YC_SYSINFO_IOBENCH
                     ? "PASS — Disk I/O Benchmark Complete"
                     : "PASS — Hardware & ISA Query Complete");
      } else if (session->cfg.mode == YC_MODE_BBP) {
        copy_str(session->telemetry.status_banner,
                 sizeof(session->telemetry.status_banner),
                 "PASS — BBP Digit Extraction Complete");
      }
    }

    emit_telemetry(session, true);
    return false;
  }

  emit_telemetry(session, false);
  return true;
}

const ycTELEMETRY *yc_session_telemetry(const ycSESSION *session) {
  return session ? &session->telemetry : NULL;
}
