/* Socket Server for the X3D Toggle Project
 * `socket.c`
 * Handles Runtime-side UNIX Domain Socket creation and listens for CLI commands.
 * Employs a non-blocking select() loop for graceful termination.
 */

#include "../build/ccd.h"
#include "../build/config.h"
#include "../build/xui.h"
#include "aod.h"
#include "cli.h"
#include "cppc.h"
#include "detection.h"
#include "desktop.h"
#include "error.h"
#include "games.h"
#include "ipc.h"
#include "irq.h"
#include "libc.h"
#include "affinity.h"
#include "network.h"
#include "polling.h"
#include "profiles.h"
#include "systemd.h"
#include "sysfs.h"
#include "modes.h"
#include "scheduler.h"
#include "server.h"
#include "status.h"

#ifndef MAX_CONNECTIONS
#define MAX_CONNECTIONS 5
#endif

extern volatile sig_atomic_t active_keep;
extern volatile int active_override;
extern RuntimeConfig cfg;
extern volatile int wrapper_pid;
extern volatile int poll_now;

static AodState g_aod_cache;
static int g_aod_probed = 0;
static int socket_legacy_reply = 0;

static int socket_reply_write(int fd, const char *data, size_t len) {
  struct timespec started;
  if (clock_gettime(CLOCK_MONOTONIC, &started) != 0)
    return -1;
  long long deadline =
      (long long)started.tv_sec * 1000LL +
      (long long)started.tv_nsec / 1000000LL + IPC_REPLY_TIMEOUT_MS;
  size_t sent = 0;
  while (sent < len) {
    struct timespec now_top;
    if (clock_gettime(CLOCK_MONOTONIC, &now_top) != 0)
      return -1;
    long long now_top_ms =
        (long long)now_top.tv_sec * 1000LL +
        (long long)now_top.tv_nsec / 1000000LL;
    if (now_top_ms >= deadline)
      return -1;
    ssize_t n = send(fd, data + sent, len - sent, MSG_NOSIGNAL);
    if (n > 0) {
      sent += (size_t)n;
      continue;
    }
    if (n < 0 && errno == EAGAIN) {
      struct pollfd pfd = {.fd = fd, .events = POLLOUT, .revents = 0};
      struct timespec now;
      if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        return -1;
      long long now_ms =
          (long long)now.tv_sec * 1000LL + (long long)now.tv_nsec / 1000000LL;
      int remaining =
          now_ms >= deadline ? 0 : (int)(deadline - now_ms);
      if (poll(&pfd, 1, remaining) == 1 &&
          (pfd.revents & POLLOUT) && !(pfd.revents & (POLLERR | POLLHUP)))
        continue;
    } else if (n < 0 && errno == EINTR) {
      continue;
    }
    return -1;
  }
  return 0;
}

static int socket_reply_append(char *frame, size_t frame_len, size_t *used,
                               const void *raw, size_t raw_len);
static ssize_t socket_reply_payload(int fd, const void *payload, size_t len);

static ssize_t socket_reply_raw(int fd, const void *raw, size_t len, int flags) {
  (void)flags;
  const char *data = raw;
  if (socket_legacy_reply)
    return socket_reply_write(fd, data, len) == 0 ? (ssize_t)len : -1;

  char frame[IPC_RESPONSE_MAX];
  int frame_len;
  if (len == 2 && strncmp(data, "OK", 2) == 0) {
    frame_len = printf_sn(frame, sizeof(frame), "OK\n");
  } else if (len == 3 && strncmp(data, "ERR", 3) == 0) {
    frame_len = printf_sn(frame, sizeof(frame), "ERR %d\n", ERR_IPC);
  } else if ((len == 11 && strncmp(data, "ERR_VERSION", 11) == 0) ||
             (len >= 12 && strncmp(data, "ERR_VERSION ", 12) == 0)) {
    frame_len = printf_sn(frame, sizeof(frame), "ERR %d\n", ERR_IPC_VERSION);
  } else if (len >= 3 && strncmp(data, "OK ", 3) == 0) {
    size_t used = 0;
    if (socket_reply_append(frame, sizeof(frame), &used, data, len) != 0 ||
        used + 1 >= sizeof(frame))
      return -1;
    frame[used++] = '\n';
    frame_len = (int)used;
  } else {
    return socket_reply_payload(fd, data, len);
  }
  if (frame_len <= 0 || (size_t)frame_len >= sizeof(frame))
    return -1;
  return socket_reply_write(fd, frame, (size_t)frame_len) == 0
             ? (ssize_t)len
             : -1;
}

static int socket_reply_error(int fd, int error) {
  char frame[64];
  if (socket_legacy_reply)
    return socket_reply_write(fd, "ERR", 3) == 0 ? ERR_SUCCESS : ERR_IO;
  int len = printf_sn(frame, sizeof(frame), "ERR %d\n", error);
  return len > 0 && socket_reply_write(fd, frame, (size_t)len) == 0
             ? ERR_SUCCESS
             : ERR_IO;
}

static int socket_reply_append(char *frame, size_t frame_len, size_t *used,
                               const void *raw, size_t raw_len) {
  const unsigned char *data = raw;
  for (size_t i = 0; i < raw_len; i++) {
    if (data[i] == '\n') {
      if (*used + 2 >= frame_len)
        return -1;
      frame[(*used)++] = '\\';
      frame[(*used)++] = 'n';
    } else if (data[i] == '\r') {
      if (*used + 2 >= frame_len)
        return -1;
      frame[(*used)++] = '\\';
      frame[(*used)++] = 'r';
    } else if (data[i] == '\\') {
      if (*used + 2 >= frame_len)
        return -1;
      frame[(*used)++] = '\\';
      frame[(*used)++] = '\\';
    } else {
      if (*used + 1 >= frame_len)
        return -1;
      frame[(*used)++] = (char)data[i];
    }
  }
  return 0;
}

static ssize_t socket_reply_payload(int fd, const void *payload, size_t len) {
  if (socket_legacy_reply)
    return socket_reply_write(fd, payload, len) == 0 ? (ssize_t)len : -1;

  char frame[IPC_RESPONSE_MAX];
  size_t used = 3;
  memcpy(frame, "OK ", used);
  if (socket_reply_append(frame, sizeof(frame), &used, payload, len) != 0 ||
      used + 1 >= sizeof(frame))
    return -1;
  frame[used++] = '\n';
  return socket_reply_write(fd, frame, used) == 0 ? (ssize_t)len : -1;
}

#define send socket_reply_raw

static int socket_read_request(int fd, char *frame, size_t frame_len,
                               int *legacy_out) {
  if (fd < 0 || !frame || frame_len < 2 || !legacy_out)
    return ERR_INVALID_ARGS;
  *legacy_out = 0;
  frame[0] = '\0';
  struct timespec start;
  if (clock_gettime(CLOCK_MONOTONIC, &start) != 0)
    return ERR_IO;
  long long deadline =
      (long long)start.tv_sec * 1000LL +
      (long long)start.tv_nsec / 1000000LL + IPC_ACCEPT_TIMEOUT_MS;
  size_t used = 0;

  for (;;) {
    size_t avail = frame_len - 1 - used;
    if (avail == 0)
      return ERR_SYNTAX;
    ssize_t n = read(fd, frame + used, avail);
    if (n > 0) {
      for (ssize_t i = 0; i < n; i++) {
        if (frame[used + (size_t)i] == '\n') {
          used += (size_t)i + 1;
          frame[used] = '\0';
          return ERR_SUCCESS;
        }
      }
      used += (size_t)n;
      frame[used] = '\0';
      if (used >= frame_len - 1)
        return ERR_SYNTAX;
      continue;
    }
    if (n == 0)
      break;
    if (errno == EINTR)
      continue;
    if (errno != EAGAIN)
      return ERR_IO;

    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
      return ERR_IO;
    long long now_ms =
        (long long)now.tv_sec * 1000LL + (long long)now.tv_nsec / 1000000LL;
    if (now_ms >= deadline) {
      if (used > 0 &&
          (used < 4 || strncmp(frame, "X3D/", 4) != 0)) {
        *legacy_out = 1;
        frame[used] = '\0';
        return ERR_SUCCESS;
      }
      return ERR_TIMEOUT;
    }
    struct pollfd pfd = {.fd = fd, .events = POLLIN, .revents = 0};
    if (poll(&pfd, 1, (int)(deadline - now_ms)) == 0) {
      if (used > 0 &&
          (used < 4 || strncmp(frame, "X3D/", 4) != 0)) {
        *legacy_out = 1;
        frame[used] = '\0';
        return ERR_SUCCESS;
      }
      return ERR_TIMEOUT;
    }
  }
  if (used > 0 && (used < 4 || strncmp(frame, "X3D/", 4) != 0)) {
    *legacy_out = 1;
    return ERR_SUCCESS;
  }
  return ERR_IO;
}

static void sock_read_sysfs(const char *path, char *out, size_t max_len) {
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    printf_sn(out, max_len, "N/A");
    return;
  }
  ssize_t n = read(fd, out, max_len - 1);
  close(fd);
  if (n > 0) {
    out[n] = '\0';
    for (ssize_t i = 0; i < n; i++) {
      if (out[i] == '\n' || out[i] == '\r') {
        out[i] = '\0';
        break;
      }
    }
  } else {
    printf_sn(out, max_len, "N/A");
  }
}

static void sock_to_upper(char *s) {
  for (size_t i = 0; s[i]; i++)
    s[i] = (char)toupper((unsigned char)s[i]);
}

static void sock_ensure_aod(void) {
  if (!g_aod_probed) {
    aod_probe_state(&g_aod_cache);
    g_aod_probed = 1;
  }
}

static void sock_format_status_ex(char *out, size_t out_sz,
                                  int include_aod_live) {
  sock_ensure_aod();

  char d_state[32], d_mode[32], ebpf[32], sched[32];
  printf_sn(d_state, sizeof(d_state), "%s", cfg.runtime_state);
  sock_to_upper(d_state);

  if (detection_engine() == DETECTION_EBPF)
    printf_sn(ebpf, sizeof(ebpf), "HEALTHY");
  else
    printf_sn(ebpf, sizeof(ebpf), "%s",
              detection_reason() == DETECTION_REASON_USER_DISABLED
                  ? "POLLING (MANUAL)"
                  : "POLLING (FALLBACK)");
  printf_sn(sched, sizeof(sched), "INACTIVE (MANUAL OVERRIDE)");

  if (strcmp(d_state, "DEFAULT") == 0) {
    printf_sn(d_mode, sizeof(d_mode), "ACTIVE");
    printf_sn(sched, sizeof(sched), "ACTIVE");
  } else if (strcmp(d_state, "HARD_RESET") == 0 ||
             strcmp(d_state, "AUTO") == 0) {
    printf_sn(d_mode, sizeof(d_mode), "CPPC NATIVE");
  } else {
    printf_sn(d_mode, sizeof(d_mode), "SUSPENDED");
    printf_sn(ebpf, sizeof(ebpf), "%s",
              detection_engine_name(detection_engine()));
  }

  char vcache[32] = "N/A";
  mode(vcache, sizeof(vcache));
  sock_to_upper(vcache);

  char ccd0[16] = "ONLINE", ccd1[16] = "ONLINE";
  char b0[8] = "1";
  static int s_cpu0_online = -1;
  if (s_cpu0_online != 0) {
    int fd = open("/sys/devices/system/cpu/cpu0/online", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
      s_cpu0_online = 1;
      if (read(fd, b0, sizeof(b0) - 1) > 0 && b0[0] == '0')
        printf_sn(ccd0, sizeof(ccd0), "PARKED");
      close(fd);
    } else if (s_cpu0_online < 0) {
      s_cpu0_online = 0;
    }
  }
#ifndef CCD1_START
#define CCD1_START 8
#endif
#ifndef CCD_COUNT
#define CCD_COUNT 2
#endif
  if (CCD_COUNT >= 2 && CCD1_START > 0) {
    static int s_ccd1_online = -1;
    if (s_ccd1_online != 0) {
      char p[128];
      printf_sn(p, sizeof(p), "/sys/devices/system/cpu/cpu%d/online",
                CCD1_START);
      b0[0] = '1';
      int fd = open(p, O_RDONLY | O_CLOEXEC);
      if (fd >= 0) {
        s_ccd1_online = 1;
        if (read(fd, b0, sizeof(b0) - 1) > 0 && b0[0] == '0')
          printf_sn(ccd1, sizeof(ccd1), "PARKED");
        close(fd);
      } else if (s_ccd1_online < 0) {
        s_ccd1_online = 0;
      }
    }
  } else {
    printf_sn(ccd1, sizeof(ccd1), "SINGLE-CCD");
  }

  char ccd_state[32];
  int affinity_active = (cfg.affinity_mask[0] != '\0' &&
                         strncmp(cfg.affinity_mask, "none", 4) != 0);
  if (affinity_active)
    printf_sn(ccd_state, sizeof(ccd_state), "AFFINITY PINNED");
  else if (strcmp(ccd1, "ONLINE") == 0)
    printf_sn(ccd_state, sizeof(ccd_state), "%s",
              (active_override == 4) ? "INVERTED" : "FULL THROUGHPUT");
  else
    printf_sn(ccd_state, sizeof(ccd_state), "CCD ISOLATED");

  char drv[32], epp[32], dynepp[32], gov[32], smt[32], plat[32], bst_raw[16];
  sock_read_sysfs("/sys/devices/system/cpu/amd_pstate/status", drv,
                  sizeof(drv));
  sock_read_sysfs(
      "/sys/devices/system/cpu/cpu0/cpufreq/energy_performance_preference", epp,
      sizeof(epp));
  sock_read_sysfs("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor", gov,
                  sizeof(gov));
  sock_read_sysfs("/sys/devices/system/cpu/smt/control", smt, sizeof(smt));
  static int s_plat_exists = -1;
  if (s_plat_exists != 0) {
    sock_read_sysfs("/sys/firmware/acpi/platform_profile", plat, sizeof(plat));
    if (strcmp(plat, "N/A") == 0) {
      if (s_plat_exists < 0)
        s_plat_exists = 0;
      printf_sn(plat, sizeof(plat), "DESKTOP");
    } else {
      s_plat_exists = 1;
    }
  } else {
    printf_sn(plat, sizeof(plat), "DESKTOP");
  }

  static int s_dynepp_probed = 0;
  static const char *s_dynepp_path = NULL;
  if (!s_dynepp_probed) {
    s_dynepp_probed = 1;
    if (access("/sys/devices/system/cpu/amd_pstate/dynamic_epp", R_OK) == 0) {
      s_dynepp_path = "/sys/devices/system/cpu/amd_pstate/dynamic_epp";
    } else if (access("/sys/devices/system/cpu/cpu0/cpufreq/dynamic_epp",
                      R_OK) == 0) {
      s_dynepp_path = "/sys/devices/system/cpu/cpu0/cpufreq/dynamic_epp";
    }
  }

  if (s_dynepp_path) {
    char dynepp_raw[32] = "";
    sock_read_sysfs(s_dynepp_path, dynepp_raw, sizeof(dynepp_raw));
    sock_to_upper(dynepp_raw);
    if (strcmp(dynepp_raw, "1") == 0 || strcmp(dynepp_raw, "ENABLED") == 0 ||
        strcmp(dynepp_raw, "TRUE") == 0 || strcmp(dynepp_raw, "ON") == 0) {
      printf_sn(dynepp, sizeof(dynepp), "ENABLED");
    } else if (strcmp(dynepp_raw, "0") == 0 ||
               strcmp(dynepp_raw, "DISABLED") == 0 ||
               strcmp(dynepp_raw, "FALSE") == 0 ||
               strcmp(dynepp_raw, "OFF") == 0) {
      printf_sn(dynepp, sizeof(dynepp), "DISABLED");
    } else {
      printf_sn(dynepp, sizeof(dynepp), "%s", dynepp_raw);
    }
  } else {
    printf_sn(dynepp, sizeof(dynepp), "UNSUPPORTED");
  }

  sock_read_sysfs("/sys/devices/system/cpu/cpufreq/boost", bst_raw,
                  sizeof(bst_raw));
  const char *boost = (strcmp(bst_raw, "1") == 0) ? "ENABLED" : "DISABLED";

  sock_to_upper(drv);
  sock_to_upper(epp);
  sock_to_upper(dynepp);
  sock_to_upper(gov);
  sock_to_upper(smt);
  sock_to_upper(plat);

  AodLiveStats aod;
  aod_read_live_telemetry(&aod, &g_aod_cache);
  int aod_online = (aod.wmi_online || g_aod_cache.supported) ? 1 : 0;

  char ppt_s[32] = "N/A", tdc_s[32] = "N/A", edc_s[32] = "N/A",
       mem_s[32] = "N/A";
  if (aod.has_ppt) {
    if (aod.ppt_lim_w > 0.0)
      printf_sn(ppt_s, sizeof(ppt_s), "%.1f W / %d W", aod.ppt_val_w,
                (int)(aod.ppt_lim_w + 0.5));
    else
      printf_sn(ppt_s, sizeof(ppt_s), "%.1f W", aod.ppt_val_w);
  }
  if (aod.has_tdc) {
    if (aod.tdc_lim_a > 0.0)
      printf_sn(tdc_s, sizeof(tdc_s), "%.1f A / %d A", aod.tdc_val_a,
                (int)(aod.tdc_lim_a + 0.5));
    else
      printf_sn(tdc_s, sizeof(tdc_s), "%.1f A", aod.tdc_val_a);
  }
  if (aod.has_edc) {
    if (aod.edc_lim_a > 0.0)
      printf_sn(edc_s, sizeof(edc_s), "%.1f A / %d A", aod.edc_val_a,
                (int)(aod.edc_lim_a + 0.5));
    else
      printf_sn(edc_s, sizeof(edc_s), "%.1f A", aod.edc_val_a);
  }
  if (aod.has_mem)
    printf_sn(mem_s, sizeof(mem_s), "%d MT/s", aod.mem_mhz * 2);
  else if (g_aod_cache.has_mem && g_aod_cache.mem_cur_mhz > 0)
    printf_sn(mem_s, sizeof(mem_s), "%d MT/s", g_aod_cache.mem_cur_mhz * 2);

  cpuSTATUS cpu = {
      .load = "N/A", .clocks = "N/A", .temperature = "N/A"};
  double load_percent = 0.0;
  if (polling_load_estimate(&load_percent) == ERR_SUCCESS)
    (void)status_cpu_snapshot(load_percent, &cpu);

  serviceCONFLICTS conflicts = {0};
  status_detect_conflicts(&conflicts);

  schedEXT_STATE scx = {0};
  status_detect_sched_ext(&scx);

  int written = printf_sn(out, out_sz,
            "SERVICE=%s|EBPF=%s|DET_ENGINE=%s|DET_REASON=%s|DET_ERROR=%d|"
            "SCHED=%s|VCACHE=%s|BOOST=%s|CCD=%s|CCD0=%s|CCD1=%s|DRIVER=%s|"
            "EPP=%s|DYNEPP=%s|GOV=%s|SMT=%s|PLAT=%s|CAPS=%zu|AOD_SUP=%d|"
            "DET_TRACKED=%zu|"
            "CPU_LOAD=%s|CPU_CLOCKS=%s|CPU_TEMP=%s|"
            "PPT=%s|TDC=%s|EDC=%s|MEM=%s|CPU_THROTTLED=%s|"
            "IRQBALANCE_ACTIVE=%d|ANANICY_CPP_ACTIVE=%d|"
            "GAMEMODE_RENICE_ACTIVE=%d|"
            "SCHED_EXT_SUPPORTED=%d|SCHED_EXT_ACTIVE=%d|"
            "SCHED_EXT_PARTIAL=%d|SCHED_EXT_OPS=%s",
            d_mode, ebpf, detection_engine_name(detection_engine()),
            detection_reason_name(detection_reason()), detection_error(), sched,
            vcache, boost, ccd_state, ccd0, ccd1, drv, epp, dynepp, gov, smt,
            plat, (size_t)cfg.capabilities, aod_online, detection_tracked(),
            cpu.load, cpu.clocks, cpu.temperature, ppt_s, tdc_s, edc_s, mem_s,
            aod.cpu_throttled ? "Yes" : "No", conflicts.irqbalance_active,
            conflicts.ananicy_cpp_active, conflicts.gamemode_renice_active,
            scx.supported, scx.active, scx.partial, scx.ops);
  if (include_aod_live && written > 0 && (size_t)written < out_sz) {
    int mem_ok = aod.has_mem;
    int mem_v = aod.mem_mhz;
    if (!mem_ok && g_aod_cache.has_mem && g_aod_cache.mem_cur_mhz > 0) {
      mem_ok = 1;
      mem_v = g_aod_cache.mem_cur_mhz;
    }
    printf_sn(out + written, out_sz - (size_t)written,
              "|AOD_WMI=%d|AOD_PPT=%d,%.1f,%d|AOD_TDC=%d,%.1f,%d|"
              "AOD_EDC=%d,%.1f,%d|AOD_MEM=%d,%d|AOD_THROTTLED=%d",
              aod_online, aod.has_ppt, aod.ppt_val_w,
              (int)(aod.ppt_lim_w + 0.5), aod.has_tdc, aod.tdc_val_a,
              (int)(aod.tdc_lim_a + 0.5), aod.has_edc, aod.edc_val_a,
              (int)(aod.edc_lim_a + 0.5), mem_ok, mem_v, aod.cpu_throttled);
  }
}

static void sock_format_status(char *out, size_t out_sz) {
  sock_format_status_ex(out, out_sz, 0);
}

static void sock_format_live_snapshot(char *out, size_t out_sz) {
  sock_format_status_ex(out, out_sz, 1);
}

static int socket_policy_append(char *out, size_t out_size, const char *key,
                                const char *value) {
  if (!out || !key || !value || strlen(key) + strlen(value) + 2 >= out_size)
    return ERR_LONG;
  size_t used = strlen(out);
  if (used >= out_size)
    return ERR_LONG;
  int length = printf_sn(out + used, out_size - used, "%s%s=%s",
                         used ? "|" : "", key, value);
  return length > 0 && (size_t)length < out_size - used ? ERR_SUCCESS
                                                          : ERR_LONG;
}

static int socket_policy_append_int(char *out, size_t out_size,
                                    const char *key, int value) {
  char text[64];
  printf_sn(text, sizeof(text), "%d", value);
  return socket_policy_append(out, out_size, key, text);
}

static int socket_policy_append_double(char *out, size_t out_size,
                                       const char *key, double value) {
  char text[64];
  printf_sn(text, sizeof(text), "%.2f", value);
  return socket_policy_append(out, out_size, key, text);
}

static int socket_policy_append_long_long(char *out, size_t out_size,
                                          const char *key,
                                          long long value) {
  char text[96];
  printf_sn(text, sizeof(text), "%lld", value);
  return socket_policy_append(out, out_size, key, text);
}

static int socket_policy_append_unsigned_long_long(
    char *out, size_t out_size, const char *key,
    unsigned long long value) {
  char text[96];
  printf_sn(text, sizeof(text), "%llu", value);
  return socket_policy_append(out, out_size, key, text);
}

static const char *socket_network_policy_value(const char *key,
                                               char *scratch,
                                               size_t scratch_size) {
  if (network_read(key, scratch, scratch_size) == ERR_SUCCESS &&
      scratch[0])
    return scratch;
  printf_sn(scratch, scratch_size, "N/A");
  return scratch;
}

static int socket_format_policy_status(char *out, size_t out_size) {
  if (!out || out_size < 256)
    return ERR_INVALID_ARGS;
  out[0] = '\0';

  double load = 0.0;
  if (polling_load_estimate(&load) != ERR_SUCCESS)
    load = 0.0;
  char value[NETWORK_VALUE_MAX] = {0};
  char aspm[32] = "N/A";
  (void)scheduler_get_aspm(aspm, sizeof(aspm));
  int boot_enabled = 0;
  int boot_known = 0;
  (void)unit_boot_status(&boot_enabled, &boot_known);
  long long latency_ns = 0;
  int latency_result = ERR_SUCCESS;
  unsigned long long latency_samples = 0;
  (void)mode_latency_snapshot(&latency_ns, &latency_result,
                              &latency_samples);

#define APPEND_INT(_key, _value)                                               \
  do {                                                                          \
    int result = socket_policy_append_int(out, out_size, (_key), (_value));   \
    if (result != ERR_SUCCESS)                                                 \
      return result;                                                           \
  } while (0)
#define APPEND_DOUBLE(_key, _value)                                            \
  do {                                                                          \
    int result = socket_policy_append_double(                                  \
        out, out_size, (_key), (double)(_value));                              \
    if (result != ERR_SUCCESS)                                                 \
      return result;                                                           \
  } while (0)
#define APPEND_TEXT(_key, _value)                                              \
  do {                                                                          \
    int result = socket_policy_append(out, out_size, (_key), (_value));        \
    if (result != ERR_SUCCESS)                                                 \
      return result;                                                           \
  } while (0)

  APPEND_INT("HYST_START_STOP", cfg.hyst_start_stop);
  APPEND_DOUBLE("HYST_BEARING", cfg.hyst_bearing);
  APPEND_INT("HYST_UP_THRESH", cfg.hyst_up_thresh);
  APPEND_INT("HYST_DOWN_THRESH", cfg.hyst_down_thresh);
  APPEND_INT("HYST_COOLDOWN_S", cfg.hyst_cooldown_s);
  APPEND_INT("HYST_SAMPLE_MS", cfg.hyst_sample_ms);
  APPEND_DOUBLE("LOAD_ESTIMATE", load);
  APPEND_TEXT("NET_PRESET", cfg.net_preset);
  APPEND_TEXT("NET_QDISC",
              socket_network_policy_value(
                  "net.core.default_qdisc", value, sizeof(value)));
  APPEND_TEXT("NET_CONGESTION",
              socket_network_policy_value(
                  "net.ipv4.tcp_congestion_control", value,
                  sizeof(value)));
  APPEND_TEXT("NET_FASTOPEN",
              socket_network_policy_value(
                  "net.ipv4.tcp_fastopen", value, sizeof(value)));
  APPEND_TEXT("NET_SLOW_START_IDLE",
              socket_network_policy_value(
                  "net.ipv4.tcp_slow_start_after_idle", value,
                  sizeof(value)));
  APPEND_TEXT("NET_ECN",
              socket_network_policy_value(
                  "net.ipv4.tcp_ecn", value, sizeof(value)));
  APPEND_TEXT("NET_KEEPALIVE_TIME",
              socket_network_policy_value(
                  "net.ipv4.tcp_keepalive_time", value, sizeof(value)));
  APPEND_TEXT("NET_KEEPALIVE_INTVL",
              socket_network_policy_value(
                  "net.ipv4.tcp_keepalive_intvl", value, sizeof(value)));
  APPEND_TEXT("NET_KEEPALIVE_PROBES",
              socket_network_policy_value(
                  "net.ipv4.tcp_keepalive_probes", value, sizeof(value)));
  APPEND_INT("DYNAMIC_EPP", cfg.dynamic_epp);
  APPEND_TEXT("PCIE_ASPM", aspm);
  APPEND_INT("DMA_LATENCY_GUARD", cfg.dma_latency_guard);
  APPEND_INT("BOOT_ENABLED", boot_enabled);
  APPEND_INT("BOOT_KNOWN", boot_known);
  APPEND_INT("LAT_TIMER", mode_latency_active());
  {
    int result = socket_policy_append_long_long(out, out_size, "LAT_NS",
                                                latency_ns);
    if (result != ERR_SUCCESS)
      return result;
  }
  {
    int result = socket_policy_append_unsigned_long_long(
        out, out_size, "LAT_SAMPLES", latency_samples);
    if (result != ERR_SUCCESS)
      return result;
  }
  APPEND_INT("LAT_LAST", latency_result);
  APPEND_INT("ADVANCED_ENABLED", cfg.advanced_config_enable);
  APPEND_INT("DEV_ENABLED", cfg.dev_enable);
  APPEND_INT("FORCE_UNSUPPORTED", cfg.force_unsupported_display);
  APPEND_TEXT("RUNTIME_STATE", cfg.runtime_state);

#undef APPEND_INT
#undef APPEND_DOUBLE
#undef APPEND_TEXT
  return ERR_SUCCESS;
}

static void sock_format_games_list(char *out, size_t out_sz) {
  out[0] = '\0';
  int fd = open(CONFIG_PATH, O_RDONLY);
  if (fd < 0)
    return;
  char buf[16384];
  size_t total = 0;
  while (total < sizeof(buf) - 1) {
    ssize_t n = read(fd, buf + total, sizeof(buf) - 1 - total);
    if (n <= 0)
      break;
    total += (size_t)n;
  }
  close(fd);
  if (total == 0)
    return;
  buf[total] = '\0';

  int section = 0; /* 1=SYS, 2=USR */
  char *ln = buf;
  while (ln && *ln) {
    char *nxt = strchr(ln, '\n');
    if (nxt)
      *nxt = '\0';
    while (*ln == ' ' || *ln == '\t')
      ln++;
    size_t len = strlen(ln);
    while (len > 0 && (ln[len - 1] == '\r' || ln[len - 1] == ' ' ||
                       ln[len - 1] == '\t'))
      ln[--len] = '\0';

    if (ln[0] == '[') {
      if (strstr(ln, "[GAMES_SYS]"))
        section = 1;
      else if (strstr(ln, "[GAMES_USR]"))
        section = 2;
      else
        section = 0;
    } else if (section != 0 && ln[0] != '\0' && ln[0] != '#' &&
               strncmp(ln, "/*/", 3) != 0 && strchr(ln, '=') == NULL) {
      char entry[96];
      printf_sn(entry, sizeof(entry), "%s:%s\n",
                (section == 1) ? "S" : "U", ln);
      strlcat_local(out, entry, out_sz);
    }
    ln = nxt ? nxt + 1 : NULL;
  }
}

static void sock_format_prefcore(char *out, size_t out_sz) {
  char dummy[64] = {0};
  int ccd1 = 0, total = 0;
  if (ccd(dummy, &ccd1, &total) != 0 || total <= 0)
    total = TOTAL_CORES;
  if (total > 64)
    total = 64;

  int ranks[64];
  int any_ok = 0;
  for (int i = 0; i < total; i++) {
    char path[160], rbuf[32] = {0};
    printf_sn(path, sizeof(path),
              "/sys/devices/system/cpu/cpu%d/cpufreq/amd_pstate_prefcore_ranking",
              i);
    sock_read_sysfs(path, rbuf, sizeof(rbuf));
    if (strcmp(rbuf, "N/A") != 0 && rbuf[0]) {
      ranks[i] = atoi(rbuf);
      any_ok = 1;
    } else {
      printf_sn(path, sizeof(path),
                "/sys/devices/system/cpu/cpu%d/acpi_cppc/highest_perf", i);
      sock_read_sysfs(path, rbuf, sizeof(rbuf));
      if (strcmp(rbuf, "N/A") != 0 && rbuf[0]) {
        ranks[i] = atoi(rbuf);
        any_ok = 1;
      } else {
        ranks[i] = -1;
      }
    }
  }

  printf_sn(out, out_sz, "SUPPORTED=%d|COUNT=%d|RANKS=", any_ok, total);
  for (int i = 0; i < total; i++) {
    char tok[16];
    printf_sn(tok, sizeof(tok), "%s%d", (i > 0) ? "," : "", ranks[i]);
    strlcat_local(out, tok, out_sz);
  }
}

enum {
  IRQ_HANDLER_BIND = 0,
  IRQ_HANDLER_RESET,
  IRQ_HANDLER_UDEV
};

static int socket_run_irq_handler(int operation) {
  pid_t pid = fork();
  if (pid < 0)
    return ERR_IO;
  if (pid == 0) {
    (void)setpgid(0, 0);
    ipc_process_group_inherit(1);
    int rc = ERR_IO;
    if (operation == IRQ_HANDLER_BIND) {
      extern int cli_irq_bind(int argc, char *argv[]);
      rc = cli_irq_bind(0, NULL);
    } else if (operation == IRQ_HANDLER_RESET) {
      extern int cli_irq_reset(int argc, char *argv[]);
      rc = cli_irq_reset(0, NULL);
    } else {
      extern int cli_irq_udev(int argc, char *argv[]);
      rc = cli_irq_udev(0, NULL);
    }
    _exit(rc == ERR_SUCCESS ? 0 : 1);
  }
  (void)setpgid(pid, pid);
  return ipc_wait_process(pid, IPC_SERVICE_TIMEOUT_MS);
}

static int socket_apply_network_setting(const char *key, const char *value) {
  networkTRANSACTION transaction;
  int result = network_apply_setting(key, value, &transaction);
  if (result != ERR_SUCCESS)
    return result;
  const char *config_key = network_config_key(key);
  if (config_key) {
    char previous_value[128] = {0};
    printf_sn(previous_value, sizeof(previous_value), "%s",
              config_get(config_key));
    if (config_update(config_key, value) != ERR_SUCCESS) {
      int rollback = network_rollback(&transaction);
      return rollback == ERR_SUCCESS ? ERR_IO : ERR_UNCERTAIN;
    }
    if (config_update("NET_PRESET", "custom") != ERR_SUCCESS) {
      int rollback_persist =
          config_update(config_key, previous_value);
      int rollback_network = network_rollback(&transaction);
      return (rollback_persist == ERR_SUCCESS &&
              rollback_network == ERR_SUCCESS)
                 ? ERR_IO
                 : ERR_UNCERTAIN;
    }
  }
  network_transaction_clear(&transaction);
  return ERR_SUCCESS;
}

static int socket_apply_network_preset(const char *preset) {
  char canonical[32] = {0};
  if (network_canonical_preset(preset, canonical, sizeof(canonical)) !=
      ERR_SUCCESS)
    return ERR_SYNTAX;
  networkTRANSACTION transaction;
  int result = network_apply_preset(canonical, &transaction);
  if (result != ERR_SUCCESS)
    return result;
  if (config_update("NET_PRESET", canonical) != ERR_SUCCESS) {
    int rollback = network_rollback(&transaction);
    return rollback == ERR_SUCCESS ? ERR_IO : ERR_UNCERTAIN;
  }
  network_transaction_clear(&transaction);
  return ERR_SUCCESS;
}

static int socket_apply_network_keepalive(int enable) {
  if (enable != 0 && enable != 1)
    return ERR_INVALID_ARGS;
  networkTRANSACTION transaction;
  int result = network_apply_keepalive(enable, &transaction);
  if (result != ERR_SUCCESS)
    return result;
  char previous[16] = {0};
  printf_sn(previous, sizeof(previous), "%d", cfg.net_keepalive_enabled);
  if (config_update("NET_KEEPALIVE_ENABLED", enable ? "1" : "0") !=
          ERR_SUCCESS ||
      config_update("NET_PRESET", "custom") != ERR_SUCCESS) {
    (void)config_update("NET_KEEPALIVE_ENABLED", previous);
    int rollback = network_rollback(&transaction);
    return rollback == ERR_SUCCESS ? ERR_IO : ERR_UNCERTAIN;
  }
  network_transaction_clear(&transaction);
  return ERR_SUCCESS;
}

typedef struct {
  networkTRANSACTION network[12];
  size_t network_count;
  cppcTRANSACTION cppc;
  char previous_aspm[32];
  int previous_dma;
  int has_network;
  int has_cppc;
  int has_aspm;
  int has_dma;
  int selected_ebpf;
  int previous_override;
  profileDOCUMENT previous;
} SocketProfileJournal;

static int socket_validate_profile_document(const profileDOCUMENT *document) {
  if (!document || !profiles_valid_name(document->name))
    return ERR_SYNTAX;
  int up_threshold = cfg.hyst_up_thresh;
  int down_threshold = cfg.hyst_down_thresh;
  for (size_t index = 0; index < document->config_count; index++) {
    if (strcmp(document->config[index].key, "NET_PRESET") == 0 &&
        strcmp(document->config[index].value, "custom") == 0)
      continue;
    char command[IPC_FRAME_MAX];
    int length =
        printf_sn(command, sizeof(command), "SET_CONFIG %s %s",
                  document->config[index].key,
                  document->config[index].value);
    const IpcCommandSpec *spec =
        length > 0 && (size_t)length < sizeof(command)
            ? ipc_command_spec(command)
            : NULL;
    if (!spec || ipc_command_validate(command, spec) != 0)
      return ERR_SYNTAX;
    if (strcmp(document->config[index].key, "HYST_UP_THRESH") == 0)
      up_threshold = atoi(document->config[index].value);
    if (strcmp(document->config[index].key, "HYST_DOWN_THRESH") == 0)
      down_threshold = atoi(document->config[index].value);
  }
  for (size_t index = 0; index < document->rule_count; index++) {
    if (!profiles_valid_process(document->rules[index].process) ||
        (strcmp(document->rules[index].route, "cache") != 0 &&
         strcmp(document->rules[index].route, "frequency") != 0))
      return ERR_SYNTAX;
  }
  return up_threshold > down_threshold ? ERR_SUCCESS : ERR_CONF;
}

static int socket_profile_requires_kernel(const profileDOCUMENT *document) {
  for (size_t index = 0; index < document->config_count; index++) {
    const char *key = document->config[index].key;
    if (strcmp(key, "NET_QDISC") == 0 ||
        strcmp(key, "NET_FASTOPEN") == 0 ||
        strcmp(key, "NET_RP_FILTER") == 0 ||
        strcmp(key, "NET_SOURCE_ROUTE") == 0 ||
        strcmp(key, "NET_TCP_CONGESTION") == 0 ||
        strcmp(key, "NET_SLOW_START_IDLE") == 0 ||
        strcmp(key, "NET_TCP_ECN") == 0 ||
        strcmp(key, "NET_KEEPALIVE_ENABLED") == 0 ||
        strcmp(key, "NET_PRESET") == 0 ||
        strcmp(key, "PCIE_ASPM") == 0 ||
        strcmp(key, "DMA_LATENCY_GUARD") == 0)
      return 1;
  }
  return 0;
}

static int socket_profile_value_apply(const profileCONFIG *entry,
                                      SocketProfileJournal *journal) {
  if (!entry || !journal)
    return ERR_INVALID_ARGS;
  int result = ERR_SUCCESS;
  const char *network_key = network_key_for_config(entry->key);
  if (network_key) {
    networkTRANSACTION transaction;
    result = network_apply_setting(network_key, entry->value, &transaction);
    if (result == ERR_SUCCESS) {
      if (journal->network_count >=
          sizeof(journal->network) / sizeof(journal->network[0]))
        return ERR_LONG;
      journal->network[journal->network_count++] = transaction;
      journal->has_network = 1;
      result = config_update(entry->key, entry->value);
      if (result == ERR_SUCCESS)
        result = config_update("NET_PRESET", "custom");
      if (result != ERR_SUCCESS)
        result = network_rollback(&transaction) == ERR_SUCCESS
                     ? ERR_IO
                     : ERR_UNCERTAIN;
    }
    return result;
  }
  if (strcmp(entry->key, "NET_PRESET") == 0) {
    if (strcmp(entry->value, "custom") == 0)
      return config_update("NET_PRESET", "custom");
    networkTRANSACTION transaction;
    char canonical[32] = {0};
    result = network_canonical_preset(entry->value, canonical,
                                      sizeof(canonical));
    if (result == ERR_SUCCESS)
      result = network_apply_preset(canonical, &transaction);
    if (result == ERR_SUCCESS) {
      if (journal->network_count >=
          sizeof(journal->network) / sizeof(journal->network[0]))
        return ERR_LONG;
      journal->network[journal->network_count++] = transaction;
      journal->has_network = 1;
      result = config_update("NET_PRESET", canonical);
      if (result != ERR_SUCCESS)
        result = network_rollback(&transaction) == ERR_SUCCESS
                     ? ERR_IO
                     : ERR_UNCERTAIN;
    }
    return result;
  }
  if (strcmp(entry->key, "NET_KEEPALIVE_ENABLED") == 0) {
    int enable = 0;
    if (!ipc_decode_bool(entry->value, &enable))
      return ERR_SYNTAX;
    networkTRANSACTION transaction;
    result = network_apply_keepalive(enable, &transaction);
    if (result == ERR_SUCCESS) {
      if (journal->network_count >=
          sizeof(journal->network) / sizeof(journal->network[0]))
        return ERR_LONG;
      journal->network[journal->network_count++] = transaction;
      journal->has_network = 1;
      result = config_update("NET_KEEPALIVE_ENABLED",
                             enable ? "1" : "0");
      if (result == ERR_SUCCESS)
        result = config_update("NET_PRESET", "custom");
      if (result != ERR_SUCCESS) {
        result = network_rollback(&transaction) == ERR_SUCCESS
                     ? ERR_IO
                     : ERR_UNCERTAIN;
      }
    }
    return result;
  }
  if (strcmp(entry->key, "DYNAMIC_EPP") == 0) {
    int enable = 0;
    if (!ipc_decode_bool(entry->value, &enable))
      return ERR_SYNTAX;
    cppcTRANSACTION transaction;
    result = cppc_dynamic_epp(enable, &transaction);
    if (result == ERR_SUCCESS) {
      journal->cppc = transaction;
      journal->has_cppc = 1;
      result = config_update("DYNAMIC_EPP", enable ? "1" : "0");
      if (result != ERR_SUCCESS)
        result = cppc_rollback(&transaction) == ERR_SUCCESS
                     ? ERR_IO
                     : ERR_UNCERTAIN;
    }
    return result;
  }
  if (strcmp(entry->key, "PCIE_ASPM") == 0) {
    int capture =
        scheduler_get_aspm(journal->previous_aspm,
                           sizeof(journal->previous_aspm));
    if (capture != ERR_SUCCESS)
      return capture;
    journal->has_aspm = 1;
    result = scheduler_set_aspm(entry->value);
    if (result == ERR_SUCCESS) {
      result = config_update("PCIE_ASPM", entry->value);
      if (result != ERR_SUCCESS)
        result = scheduler_set_aspm(journal->previous_aspm) ==
                         ERR_SUCCESS
                     ? ERR_IO
                     : ERR_UNCERTAIN;
    }
    return result;
  }
  if (strcmp(entry->key, "DMA_LATENCY_GUARD") == 0) {
    int enable = 0;
    if (!ipc_decode_bool(entry->value, &enable))
      return ERR_SYNTAX;
    journal->previous_dma = scheduler_dma_latency_active();
    result = scheduler_dma_latency(enable);
    if (result == ERR_SUCCESS) {
      journal->has_dma = 1;
      result = config_update("DMA_LATENCY_GUARD", enable ? "1" : "0");
      if (result != ERR_SUCCESS)
        result = scheduler_dma_latency(journal->previous_dma) ==
                         ERR_SUCCESS
                     ? ERR_IO
                     : ERR_UNCERTAIN;
    }
    return result;
  }
  return config_update(entry->key, entry->value);
}

static int socket_reconcile_profile_runtime(void) {
  if (!cfg.affinity_mask[0] || !cfg.affinity_freq_mask[0])
    return ERR_CONF;
  if (affinity_set_masks(cfg.affinity_mask, cfg.affinity_freq_mask) !=
      ERR_SUCCESS)
    return ERR_AFFINITY;
  if (strcmp(cfg.runtime_state, "auto") == 0 ||
      strcmp(cfg.runtime_state, "default") == 0)
    active_override = 0;
  polling_hysteresis_pending_reset();
  poll_now = 1;
  return ERR_SUCCESS;
}

static int socket_restore_profile_journal(SocketProfileJournal *journal) {
  int result = ERR_SUCCESS;
  if (journal->has_dma &&
      scheduler_dma_latency(journal->previous_dma) != ERR_SUCCESS)
    result = ERR_UNCERTAIN;
  if (journal->has_aspm &&
      scheduler_set_aspm(journal->previous_aspm) != ERR_SUCCESS)
    result = ERR_UNCERTAIN;
  if (journal->has_cppc &&
      cppc_rollback(&journal->cppc) != ERR_SUCCESS)
    result = ERR_UNCERTAIN;
  if (journal->has_network) {
    for (size_t index = journal->network_count; index-- > 0;) {
      if (network_rollback(&journal->network[index]) != ERR_SUCCESS)
        result = ERR_UNCERTAIN;
    }
  }
  for (size_t index = journal->previous.config_count; index-- > 0;) {
    if (config_update(journal->previous.config[index].key,
                      journal->previous.config[index].value) != ERR_SUCCESS)
      result = ERR_UNCERTAIN;
  }
  if (profiles_rule_replace(journal->previous.rules,
                            journal->previous.rule_count) != ERR_SUCCESS)
    result = ERR_UNCERTAIN;
  config_load(&cfg);
  (void)detection_reconcile(cfg.ebpf_enable, 0);
  if (socket_reconcile_profile_runtime() != ERR_SUCCESS)
    result = ERR_UNCERTAIN;
  active_override = journal->previous_override;
  return result;
}

static int socket_apply_profile_document(const profileDOCUMENT *document) {
  if (socket_validate_profile_document(document) != ERR_SUCCESS)
    return ERR_SYNTAX;
  SocketProfileJournal journal;
  memset(&journal, 0, sizeof(journal));
  int result = profiles_snapshot(&journal.previous, "runtime-rollback");
  if (result != ERR_SUCCESS)
    return result;
  journal.previous_override = active_override;

  for (size_t index = 0; index < document->config_count; index++) {
    if (strcmp(document->config[index].key, "EBPF_ENABLE") == 0 &&
        strcmp(document->config[index].value, "1") == 0)
      journal.selected_ebpf = 1;
    result = socket_profile_value_apply(&document->config[index], &journal);
    if (result != ERR_SUCCESS)
      goto profile_rollback;
  }
  result = profiles_rule_replace(document->rules, document->rule_count);
  if (result != ERR_SUCCESS)
    goto profile_rollback;
  config_load(&cfg);
  active_override = journal.previous_override;
  (void)detection_reconcile(cfg.ebpf_enable, journal.selected_ebpf);
  result = socket_reconcile_profile_runtime();
  if (result != ERR_SUCCESS)
    goto profile_rollback;
  for (size_t index = 0; index < journal.network_count; index++)
    network_transaction_clear(&journal.network[index]);
  cppc_transaction_clear(&journal.cppc);
  return ERR_SUCCESS;

profile_rollback:
  return socket_restore_profile_journal(&journal) == ERR_SUCCESS
             ? result
             : ERR_UNCERTAIN;
}

static int socket_format_dry_run(const char *target, char *out,
                                 size_t out_size) {
  return diag_dry_run(target, out, out_size);
}

static int socket_profile_add_default(profileDOCUMENT *document,
                                      const char *key, const char *value) {
  if (!document || document->config_count >= PROFILE_CONFIG_MAX)
    return ERR_LONG;
  profileCONFIG *entry = &document->config[document->config_count++];
  int key_result =
      printf_sn(entry->key, sizeof(entry->key), "%s", key);
  int value_result =
      printf_sn(entry->value, sizeof(entry->value), "%s", value);
  return key_result > 0 && value_result > 0 &&
                 (size_t)key_result < sizeof(entry->key) &&
                 (size_t)value_result < sizeof(entry->value)
             ? ERR_SUCCESS
             : ERR_LONG;
}

static int socket_emergency_defaults(profileDOCUMENT *document) {
  if (!document)
    return ERR_INVALID_ARGS;
  memset(document, 0, sizeof(*document));
  printf_sn(document->name, sizeof(document->name), "emergency-defaults");
  char value[64];
  int result = ERR_SUCCESS;
#define PROFILE_DEFAULT(_key, _value)                                            \
  do {                                                                          \
    if (result == ERR_SUCCESS)                                                  \
      result = socket_profile_add_default(document, (_key), (_value));         \
  } while (0)

  printf_sn(value, sizeof(value), "%d", CONFIG_POLLING_INTERVAL);
  PROFILE_DEFAULT("POLLING_INTERVAL", value);
  printf_sn(value, sizeof(value), "%.2f", (double)CONFIG_LOAD_THRESHOLD);
  PROFILE_DEFAULT("LOAD_THRESHOLD", value);
  printf_sn(value, sizeof(value), "%d", CONFIG_HYST_START_STOP);
  PROFILE_DEFAULT("HYST_START_STOP", value);
  printf_sn(value, sizeof(value), "%.2f", (double)CONFIG_HYST_BEARING);
  PROFILE_DEFAULT("HYST_BEARING", value);
  printf_sn(value, sizeof(value), "%d", CONFIG_HYST_UP_THRESH);
  PROFILE_DEFAULT("HYST_UP_THRESH", value);
  printf_sn(value, sizeof(value), "%d", CONFIG_HYST_DOWN_THRESH);
  PROFILE_DEFAULT("HYST_DOWN_THRESH", value);
  printf_sn(value, sizeof(value), "%d", CONFIG_HYST_COOLDOWN_S);
  PROFILE_DEFAULT("HYST_COOLDOWN_S", value);
  printf_sn(value, sizeof(value), "%d", CONFIG_HYST_SAMPLE_MS);
  PROFILE_DEFAULT("HYST_SAMPLE_MS", value);
  printf_sn(value, sizeof(value), "%d", CONFIG_DETECTION_LEVEL);
  PROFILE_DEFAULT("DETECTION_LEVEL", value);
  printf_sn(value, sizeof(value), "%d", CONFIG_EBPF_ENABLE);
  PROFILE_DEFAULT("EBPF_ENABLE", value);
  PROFILE_DEFAULT("RUNTIME_STATE", "default");
  PROFILE_DEFAULT("FALLBACK_PROFILE", CONFIG_FALLBACK_PROFILE);
  printf_sn(value, sizeof(value), "%d", CONFIG_AFFINITY_LEVEL);
  PROFILE_DEFAULT("AFFINITY_LEVEL", value);
  PROFILE_DEFAULT("AFFINITY_MASK", CONFIG_AFFINITY_MASK);
  PROFILE_DEFAULT("AFFINITY_FREQ_MASK", CONFIG_AFFINITY_FREQ_MASK);
  PROFILE_DEFAULT("NET_QDISC", "fq_codel");
  PROFILE_DEFAULT("NET_TCP_CONGESTION", "cubic");
  PROFILE_DEFAULT("NET_FASTOPEN", "3");
  PROFILE_DEFAULT("NET_RP_FILTER", "2");
  PROFILE_DEFAULT("NET_SOURCE_ROUTE", "0");
  PROFILE_DEFAULT("NET_SLOW_START_IDLE", "1");
  PROFILE_DEFAULT("NET_TCP_ECN", "2");
  PROFILE_DEFAULT("NET_KEEPALIVE_ENABLED", "0");
  PROFILE_DEFAULT("NET_PRESET", "stock");
  PROFILE_DEFAULT("DYNAMIC_EPP", "0");
  PROFILE_DEFAULT("PCIE_ASPM", CONFIG_PCIE_ASPM);
  printf_sn(value, sizeof(value), "%d", CONFIG_DMA_LATENCY_GUARD);
  PROFILE_DEFAULT("DMA_LATENCY_GUARD", value);
#undef PROFILE_DEFAULT
  return result;
}

static int socket_restore_defaults(void) {
  extern const char *config_get(const char *key);
  static const char *const keys[] = {
      "RUNTIME_STATE", "POLLING_INTERVAL", "LOAD_THRESHOLD", "DETECTION_LEVEL",
      "EBPF_ENABLE"};
  char old_values[5][64] = {{0}};
  char values[5][64] = {
      "default", "", "", "", ""};
  printf_sn(values[1], sizeof(values[1]), "%d", CONFIG_POLLING_INTERVAL);
  printf_sn(values[2], sizeof(values[2]), "%.1f", CONFIG_LOAD_THRESHOLD);
  printf_sn(values[3], sizeof(values[3]), "%d", CONFIG_DETECTION_LEVEL);
  printf_sn(values[4], sizeof(values[4]), "%d", CONFIG_EBPF_ENABLE);

  for (size_t i = 0; i < 5; i++)
    printf_sn(old_values[i], sizeof(old_values[i]), "%s", config_get(keys[i]));

  char previous_mode[32] = {0};
  int previous_override = active_override;
  (void)mode(previous_mode, sizeof(previous_mode));
  size_t updated = 0;
  for (; updated < 5; updated++) {
    if (config_update(keys[updated], values[updated]) != ERR_SUCCESS)
      break;
  }
  int rc = updated == 5 ? ERR_SUCCESS : ERR_IO;
  if (rc == ERR_SUCCESS) {
    config_load(&cfg);
    active_override = 0;
    rc = cli_set_mode("frequency");
    poll_now = 1;
  }

  if (rc != ERR_SUCCESS) {
    active_override = previous_override;
    if (previous_mode[0])
      (void)cli_set_mode(previous_mode);
    for (size_t i = updated; i-- > 0;)
      (void)config_update(keys[i], old_values[i]);
    config_load(&cfg);
  }
  return rc;
}

int socket_setup(void) {
  int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) {
    syslog(LOG_ERR, "Failed to create AF_UNIX socket: %s", strerror(errno));
    return -1;
  }

  /* Set non-blocking to avoid main loop stalls */
  int flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
    syslog(LOG_ERR, "Failed to set non-blocking mode on socket: %s",
           strerror(errno));
    close(fd);
    return -1;
  }

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(struct sockaddr_un));
  addr.sun_family = AF_UNIX;
  printf_sn(addr.sun_path, sizeof(addr.sun_path), "%s", IPC_PATH);

  /* Ensure clean state for the socket file */
  unlink(IPC_PATH);

  if (bind(fd, (struct sockaddr *)&addr, sizeof(struct sockaddr_un)) < 0) {
    syslog(LOG_ERR, "Failed to bind IPC socket to %s: %s", IPC_PATH,
           strerror(errno));
    close(fd);
    return -1;
  }

  if (listen(fd, MAX_CONNECTIONS) < 0) {
    syslog(LOG_ERR, "Failed to listen on IPC socket: %s", strerror(errno));
    close(fd);
    return -1;
  }

  /* Grant 0660 permission to allow the x3d-toggle group to communicate */
  if (chmod(IPC_PATH, 0660) < 0) {
    syslog(LOG_ERR, "Failed to set permissions on IPC socket %s: %s", IPC_PATH,
           strerror(errno));
    close(fd);
    unlink(IPC_PATH);
    return -1;
  }

  syslog(LOG_INFO, "IPC server bound and ready at %s", IPC_PATH);
  return fd;
}

void socket_handle(int server_fd) {
  socket_legacy_reply = 0;
  int client_fd = accept4(server_fd, NULL, NULL, SOCK_CLOEXEC);
  if (client_fd < 0)
    return;

  int flags = fcntl(client_fd, F_GETFL, 0);
  if (flags < 0 || fcntl(client_fd, F_SETFL, flags | O_NONBLOCK) < 0) {
    close(client_fd);
    return;
  }

  char frame[IPC_FRAME_MAX + 16] = {0};
  int keep_open = 0;
  int legacy_request = 0;
  if (socket_read_request(client_fd, frame, sizeof(frame), &legacy_request) ==
      ERR_SUCCESS) {
    socket_legacy_reply = legacy_request;
    char prefix[24];
    int prefix_len =
        printf_sn(prefix, sizeof(prefix), "X3D/%d ", IPC_PROTOCOL_VERSION);
    if (!legacy_request &&
        (prefix_len <= 0 ||
         strncmp(frame, prefix, (size_t)prefix_len) != 0)) {
      socket_reply_error(client_fd, ERR_IPC_VERSION);
      close(client_fd);
      return;
    }

    char *buf = legacy_request ? frame : frame + prefix_len;
    buf[strcspn(buf, "\r\n")] = '\0';
    const IpcCommandSpec *spec = ipc_command_spec(buf);
    if (!spec || ipc_command_validate(buf, spec) != 0) {
      socket_reply_error(client_fd, ERR_SYNTAX);
      close(client_fd);
      return;
    }

    struct ucred peer;
    socklen_t peer_len = sizeof(peer);
    if (getsockopt(client_fd, SOL_SOCKET, SO_PEERCRED, &peer, &peer_len) != 0 ||
        peer.pid <= 0) {
      socket_reply_error(client_fd, ERR_PERMISSION);
      close(client_fd);
      return;
    }
    const char *action_id = ipc_command_polkit_action(buf, spec);
    if (action_id &&
        ipc_polkit_authorize(peer.pid, peer.uid, action_id, 0) !=
            ERR_SUCCESS) {
      socket_reply_error(client_fd, ERR_POLKIT);
      close(client_fd);
      return;
    }

    if (strncmp(buf, "PING", 4) == 0) {
      send(client_fd, "OK", 2, MSG_NOSIGNAL);
    } else if (strncmp(buf, "HELLO ", 6) == 0) {
      char *endptr = NULL;
      errno = 0;
      long client_ver = strtol(buf + 6, &endptr, 10);
      char resp[64];
      if (endptr != buf + 6 && *endptr == '\0' && errno != ERANGE &&
          client_ver == IPC_PROTOCOL_VERSION) {
        printf_sn(resp, sizeof(resp), "OK %d", IPC_PROTOCOL_VERSION);
      } else {
        printf_sn(resp, sizeof(resp), "ERR_VERSION %d", IPC_PROTOCOL_VERSION);
      }
      send(client_fd, resp, strlen(resp), MSG_NOSIGNAL);
    } else if (strcmp(buf, "SUBSCRIBE STATUS") == 0) {
      if (server_add_subscriber(client_fd) == ERR_SUCCESS) {
        send(client_fd, "OK SUBSCRIBED", 13, MSG_NOSIGNAL);
        keep_open = 1;
        socket_broadcast_status();
      } else {
        send(client_fd, "ERR", 3, MSG_NOSIGNAL);
      }
    } else if (strncmp(buf, "MODE", 4) == 0) {
      char current[32];
      mode(current, sizeof(current));
      socket_reply_payload(client_fd, current, strlen(current));
    } else if (strcmp(buf, "LIVE_SNAPSHOT") == 0) {
      char snap[1792] = {0};
      sock_format_live_snapshot(snap, sizeof(snap));
      socket_reply_payload(client_fd, snap, strlen(snap));
    } else if (strncmp(buf, "STATUS", 6) == 0) {
      char snap[1536] = {0};
      sock_format_status(snap, sizeof(snap));
      socket_reply_payload(client_fd, snap, strlen(snap));
    } else if (strcmp(buf, "POLICY_STATUS") == 0) {
      char snap[2048] = {0};
      int ret = socket_format_policy_status(snap, sizeof(snap));
      if (ret == ERR_SUCCESS)
        socket_reply_payload(client_fd, snap, strlen(snap));
      else
        socket_reply_error(client_fd, ret);
    } else if (strcmp(buf, "FLOOR_FREQ_STATUS") == 0) {
      char snap[IPC_RESPONSE_MAX] = {0};
      int ret = cppc_floor_frequency_status(snap, sizeof(snap));
      if (ret == ERR_SUCCESS || ret == ERR_UNSUPPORTED)
        socket_reply_payload(client_fd, snap, strlen(snap));
      else
        socket_reply_error(client_fd, ret);
    } else if (strcmp(buf, "DESKTOP_STATUS") == 0) {
      desktopPREFS prefs;
      int ret = desktop_get(peer.uid, &prefs);
      char payload[256] = {0};
      if (ret == ERR_SUCCESS)
        ret = desktop_format(&prefs, payload, sizeof(payload));
      if (ret == ERR_SUCCESS)
        socket_reply_payload(client_fd, payload, strlen(payload));
      else
        socket_reply_error(client_fd, ret);
    } else if (strncmp(buf, "DESKTOP_SET ", 12) == 0) {
      char args[96];
      printf_sn(args, sizeof(args), "%s", buf + 12);
      char *value = strchr(args, ' ');
      int ret = ERR_SYNTAX;
      if (value) {
        *value++ = '\0';
        ret = desktop_set(peer.uid, args, value);
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strcmp(buf, "ELEVATE_SELF") == 0) {
      struct rlimit rt_lim = {99ULL, 99ULL};
      struct rlimit nice_lim = {40ULL, 40ULL};
      struct rlimit mem_lim = {RLIM_INFINITY, RLIM_INFINITY};
      if (peer.pid > 1 &&
          prlimit(peer.pid, RLIMIT_RTPRIO, &rt_lim, NULL) == 0 &&
          prlimit(peer.pid, RLIMIT_NICE, &nice_lim, NULL) == 0 &&
          prlimit(peer.pid, RLIMIT_MEMLOCK, &mem_lim, NULL) == 0) {
        send(client_fd, "OK", 2, MSG_NOSIGNAL);
      } else {
        socket_reply_error(client_fd, ERR_PERMISSION);
      }
    } else if (strncmp(buf, "RUNTIME_INFO", 12) == 0) {
      char info[512];
      printf_sn(info, sizeof(info),
              "STATE=%s|OVERRIDE=%d|BPF_ACTIVE=%d|DETECTION_ENGINE=%s|"
              "DETECTION_REASON=%s|DETECTION_ERROR=%d|"
              "REFRESH_INTERVAL=%.1f|MASK=%s|CAPS=%zu",
              cfg.runtime_state, active_override,
              detection_engine() == DETECTION_EBPF ? 1 : 0,
              detection_engine_name(detection_engine()),
              detection_reason_name(detection_reason()), detection_error(),
              cfg.refresh_interval, cfg.affinity_mask,
                (size_t)cfg.capabilities);
      socket_reply_payload(client_fd, info, strlen(info));
    } else if (strcmp(buf, "GET_SWITCH_LATENCY") == 0) {
      long long nanoseconds = 0;
      int last_result = ERR_SUCCESS;
      unsigned long long samples = 0;
      int ret =
          mode_latency_snapshot(&nanoseconds, &last_result, &samples);
      if (ret != ERR_SUCCESS) {
        socket_reply_error(client_fd, ret);
      } else {
        char payload[128];
        printf_sn(payload, sizeof(payload),
                  "ENABLED=%d|NS=%lld|SAMPLES=%llu|LAST=%d",
                  mode_latency_active(), nanoseconds, samples, last_result);
        socket_reply_payload(client_fd, payload, strlen(payload));
      }
    } else if (strncmp(buf, "DRY_RUN ", 8) == 0) {
      char payload[IPC_RESPONSE_MAX] = {0};
      int ret = socket_format_dry_run(buf + 8, payload, sizeof(payload));
      if (ret == ERR_SUCCESS)
        socket_reply_payload(client_fd, payload, strlen(payload));
      else
        socket_reply_error(client_fd, ret);
    } else if (strncmp(buf, "PROFILE ", 8) == 0) {
      const char *argument = buf + 8;
      int ret = ERR_SYNTAX;
      char payload[PROFILE_LIST_MAX] = {0};
      if (strcmp(argument, "list") == 0) {
        ret = profiles_list(payload, sizeof(payload));
        if (ret == ERR_SUCCESS)
          socket_reply_payload(client_fd, payload, strlen(payload));
      } else if (strcmp(argument, "purge") == 0) {
        ret = profiles_purge();
      } else {
        char operation[24] = {0};
        char name[PROFILE_NAME_MAX] = {0};
        const char *separator = strchr(argument, ' ');
        if (separator) {
          size_t operation_length = (size_t)(separator - argument);
          if (operation_length >= sizeof(operation))
            goto profile_dispatch_done;
          memcpy(operation, argument, operation_length);
          operation[operation_length] = '\0';
          const char *name_argument = separator + 1;
          if (!name_argument[0] || strchr(name_argument, ' ') ||
              strlen(name_argument) >= sizeof(name))
            goto profile_dispatch_done;
          printf_sn(name, sizeof(name), "%s", name_argument);
          if (strcmp(operation, "save") == 0) {
            ret = profiles_save(name, 0);
          } else if (strcmp(operation, "overwrite") == 0) {
            ret = profiles_save(name, 1);
          } else if (strcmp(operation, "delete") == 0) {
            ret = profiles_delete(name);
          } else if (strcmp(operation, "backup") == 0) {
            ret = profiles_backup(name);
          } else if (strcmp(operation, "load") == 0) {
            profileDOCUMENT document;
            ret = profiles_read(name, &document);
            if (ret == ERR_SUCCESS) {
              ret = socket_validate_profile_document(&document);
              if (ret == ERR_SUCCESS &&
                  socket_profile_requires_kernel(&document) &&
                  ipc_polkit_authorize(peer.pid, peer.uid,
                                       IPC_POLKIT_KERNEL, 0) !=
                      ERR_SUCCESS)
                ret = ERR_POLKIT;
              if (ret == ERR_SUCCESS)
                ret = socket_apply_profile_document(&document);
            }
          }
        }
      }
profile_dispatch_done:
      if (strcmp(argument, "list") != 0) {
        send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
             (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
      } else if (ret != ERR_SUCCESS) {
        socket_reply_error(client_fd, ret);
      }
    } else if (strncmp(buf, "PROC_RULE ", 10) == 0) {
      const char *argument = buf + 10;
      int ret = ERR_SYNTAX;
      char payload[PROFILE_LIST_MAX] = {0};
      if (strcmp(argument, "list") == 0) {
        ret = profiles_rule_list(payload, sizeof(payload));
        if (ret == ERR_SUCCESS)
          socket_reply_payload(client_fd, payload, strlen(payload));
      } else {
        char operation[16] = {0};
        char process[PROFILE_PROCESS_MAX] = {0};
        char route[16] = {0};
        const char *first_space = strchr(argument, ' ');
        if (first_space) {
          size_t operation_length = (size_t)(first_space - argument);
          if (operation_length < sizeof(operation)) {
            memcpy(operation, argument, operation_length);
            operation[operation_length] = '\0';
            const char *process_argument = first_space + 1;
            const char *second_space = strchr(process_argument, ' ');
            if (second_space) {
              size_t process_length =
                  (size_t)(second_space - process_argument);
              if (process_length && process_length < sizeof(process) &&
                  strlen(second_space + 1) < sizeof(route)) {
                memcpy(process, process_argument, process_length);
                process[process_length] = '\0';
                printf_sn(route, sizeof(route), "%s", second_space + 1);
                if (!strchr(route, ' ') && strcmp(operation, "add") == 0)
                  ret = profiles_rule_add(process, route);
              }
            } else if (process_argument[0] &&
                       strlen(process_argument) < sizeof(process)) {
              printf_sn(process, sizeof(process), "%s", process_argument);
              if (strcmp(operation, "remove") == 0)
                ret = profiles_rule_remove(process);
            }
          }
        }
      }
      if (strcmp(argument, "list") != 0) {
        if (ret == ERR_SUCCESS)
          poll_now = 1;
        send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
             (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
      } else if (ret != ERR_SUCCESS) {
        socket_reply_error(client_fd, ret);
      }
    } else if (strcmp(buf, "EMERGENCY OVERRIDE") == 0) {
      profileDOCUMENT defaults;
      profileDOCUMENT previous;
      char previous_mode[32] = {0};
      (void)mode(previous_mode, sizeof(previous_mode));
      int ret = socket_emergency_defaults(&defaults);
      if (ret == ERR_SUCCESS)
        ret = profiles_snapshot(&previous, "emergency-rollback");
      if (ret == ERR_SUCCESS &&
          ipc_polkit_authorize(peer.pid, peer.uid, IPC_POLKIT_KERNEL, 0) ==
              ERR_SUCCESS)
        ret = socket_apply_profile_document(&defaults);
      else if (ret == ERR_SUCCESS)
        ret = ERR_POLKIT;
      if (ret == ERR_SUCCESS) {
        ret = cli_set_mode("frequency");
        if (ret != ERR_SUCCESS) {
          int rollback = socket_apply_profile_document(&previous);
          if (previous_mode[0] &&
              cli_set_mode(previous_mode) != ERR_SUCCESS)
            rollback = ERR_UNCERTAIN;
          if (rollback != ERR_SUCCESS)
            ret = ERR_UNCERTAIN;
        }
      }
      if (ret == ERR_SUCCESS)
        ret = profiles_purge();
      if (ret == ERR_SUCCESS)
        ret = profiles_clear_active_rules();
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "GET_CONFIG ", 11) == 0) {
      extern const char *config_get(const char *key);
      const char *val = config_get(buf + 11);
      socket_reply_payload(client_fd, val, strlen(val));
    } else if (strncmp(buf, "TOGGLE", 6) == 0) {
      char current[32];
      const char *target;
      mode(current, sizeof(current));
      target = (strcmp(current, "cache") == 0) ? "frequency" : "cache";
      int previous_override = active_override;
      int ret = cli_set_mode(target);
      if (ret == ERR_SUCCESS)
        active_override = (strcmp(target, "cache") == 0) ? 1 : 2;
      else {
        active_override = previous_override;
        (void)cli_set_mode(current);
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_MODE ", 9) == 0) {
      const char *raw_val = buf + 9;
      char val[32];
      int no_irq = 0;
      const char *flag = strchr(raw_val, ' ');
      if (flag) {
        size_t vlen = (size_t)(flag - raw_val);
        if (vlen == 0 || vlen >= sizeof(val) ||
            strcmp(flag + 1, "--no-irq") != 0) {
          send(client_fd, "ERR", 3, MSG_NOSIGNAL);
          close(client_fd);
          return;
        }
        memcpy(val, raw_val, vlen);
        val[vlen] = '\0';
        no_irq = 1;
      } else {
        printf_sn(val, sizeof(val), "%s", raw_val);
      }
      int previous_override = active_override;
      char previous_mode[32] = {0};
      (void)mode(previous_mode, sizeof(previous_mode));
      int ret = ERR_SUCCESS;
      if (strcmp(val, "auto") == 0 || strcmp(val, "default") == 0 ||
          strcmp(val, "reset") == 0) {
        if (strcmp(val, "auto") == 0 || strcmp(val, "reset") == 0) {
          char *args[] = {
              (char *)"/bin/sh",
              (char *)"/usr/lib/x3d-toggle/extras/toolsets/reset.sh", NULL};
          char *envp[] = {(char *)"X3D_EXEC=1", NULL};
          ret = ipc_run_process_env(args[0], args, envp,
                                    IPC_SERVICE_TIMEOUT_MS, 1);
        }
        if (ret == ERR_SUCCESS)
          active_override = 0;
      } else if (strcmp(val, "cache") == 0) {
        ret = cli_set_mode("cache");
        if (ret == ERR_SUCCESS)
          ret = cli_mode_apply(PART_CACHE);
        if (ret == ERR_SUCCESS)
          active_override = 1;
      } else if (strcmp(val, "frequency") == 0) {
        ret = cli_set_mode("frequency");
        if (ret == ERR_SUCCESS)
          ret = cli_mode_apply(PART_FREQ);
        if (ret == ERR_SUCCESS)
          active_override = 2;
      } else if (strcmp(val, "dual") == 0) {
        ret = cli_set_dual();
        if (ret == ERR_SUCCESS)
          ret = cli_mode_apply(PART_DUAL);
        if (ret == ERR_SUCCESS)
          active_override = 3;
      } else if (strcmp(val, "swap") == 0) {
        ret = cli_set_swap();
        if (ret == ERR_SUCCESS)
          ret = cli_mode_apply(PART_DUAL);
        if (ret == ERR_SUCCESS)
          active_override = 4;
      } else {
        ret = ERR_INVALID_ARGS;
      }
      if (ret != ERR_SUCCESS) {
        active_override = previous_override;
        if (previous_mode[0])
          (void)cli_set_mode(previous_mode);
      } else if (no_irq || (cfg.irq_enable && cfg.irq_gpu)) {
        char effective_mode[32] = {0};
        if (strcmp(val, "swap") == 0)
          (void)mode(effective_mode, sizeof(effective_mode));
        else
          printf_sn(effective_mode, sizeof(effective_mode), "%s", val);
        (void)irq_steer_gpu_for_mode(effective_mode, no_irq);
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strcmp(buf, "RESTORE_DEFAULTS") == 0) {
      int ret = socket_restore_defaults();
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strcmp(buf, "SERVICE_WAKE") == 0) {
      char previous_state[32];
      char previous_mode[32] = {0};
      int previous_override = active_override;
      printf_sn(previous_state, sizeof(previous_state), "%s", cfg.runtime_state);
      (void)mode(previous_mode, sizeof(previous_mode));
      int ret = config_update("RUNTIME_STATE", "default");
      if (ret != ERR_SUCCESS) {
        socket_reply_error(client_fd, ret);
        close(client_fd);
        return;
      }
      config_load(&cfg);
      active_override = 0;
      ret = cli_set_mode("frequency");
      if (ret != ERR_SUCCESS) {
        active_override = previous_override;
        if (previous_mode[0])
          (void)cli_set_mode(previous_mode);
        (void)config_update("RUNTIME_STATE", previous_state);
        config_load(&cfg);
      }
      poll_now = 1;
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "DETECTION_SET ", 14) == 0) {
      int enable = strcmp(buf + 14, "1") == 0;
      int old_level = cfg.detection_level;
      int old_enable = cfg.ebpf_enable;
      char old_level_value[16], old_enable_value[8];
      printf_sn(old_level_value, sizeof(old_level_value), "%d", old_level);
      printf_sn(old_enable_value, sizeof(old_enable_value), "%d", old_enable);
      int ret =
          config_update("DETECTION_LEVEL", enable ? "1" : "0");
      if (ret == ERR_SUCCESS)
        ret = config_update("EBPF_ENABLE", enable ? "1" : "0");
      if (ret == ERR_SUCCESS) {
        config_load(&cfg);
        (void)detection_reconcile(enable, 1);
        polling_hysteresis_pending_reset();
        poll_now = 1;
      }
      if (ret != ERR_SUCCESS) {
        (void)config_update("DETECTION_LEVEL", old_level_value);
        (void)config_update("EBPF_ENABLE", old_enable_value);
        config_load(&cfg);
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "GET_TOPOLOGY", 12) == 0) {
      char cache_mask[128] = {0};
      char freq_mask[128] = {0};
      char ccd_tmp[64] = {0};
      int ccd1_start = 0, total_cores = 0;
      affinity_get_topology(cache_mask, freq_mask, sizeof(cache_mask));
      ccd(ccd_tmp, &ccd1_start, &total_cores);
      char resp[512];
      printf_sn(resp, sizeof(resp), "CACHE=%s;FREQ=%s;CCD1=%d;TOTAL=%d",
                cache_mask, freq_mask, ccd1_start, total_cores);
      socket_reply_payload(client_fd, resp, strlen(resp));
    } else if (strncmp(buf, "PREFCORE_RANKS", 14) == 0) {
      char resp[512] = {0};
      sock_format_prefcore(resp, sizeof(resp));
      socket_reply_payload(client_fd, resp, strlen(resp));
    } else if (strncmp(buf, "SET_AFFINITY_CONFIG ", 20) == 0) {
      char *cache = buf + 20;
      char *freq = strchr(cache, ' ');
      int ret = ERR_IO;
      if (freq) {
        *freq = '\0';
        freq++;
        ret = affinity_set_masks(cache, freq);
        if (cfg.debug_enable) {
          journal_debug("Affinity masks updated: cache=%s, freq=%s (result=%d)",
                        cache, freq, ret);
        }
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_CPPC ", 9) == 0) {
      const char *val = buf + 9;
      char *endptr = NULL;
      long parsed;
      int ret = ERR_IO;

      errno = 0;
      parsed = strtol(val, &endptr, 10);
      if (endptr != val && errno != ERANGE) {
        while (*endptr == ' ' || *endptr == '\t' || *endptr == '\r' ||
               *endptr == '\n') {
          endptr++;
        }
        if (*endptr == '\0' && parsed >= INT_MIN && parsed <= INT_MAX) {
          ret = cppc_perf((int)parsed);
        }
      }

      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_BOOST ", 10) == 0) {
      int enable = 0;
      int ret = ipc_decode_bool(buf + 10, &enable) ? cppc_boost(enable)
                                                   : ERR_INVALID_ARGS;
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_PARK ", 9) == 0) {
      const char *target_str = buf + 9;
      int ret = ERR_SUCCESS;
      if (strcmp(target_str, "ccd1") == 0) {
#if defined(CCD_COUNT) && CCD_COUNT >= 2
        int changed_cores[TOTAL_CORES];
        int changed_count = 0;
        for (int i = 1; i < TOTAL_CORES; i++) {
          if (!cpu_in_cpulist(i, CCD1_CORE_MASK))
            continue;
          int r = cli_set_core(i, 0);
          if (r == ERR_SUCCESS) {
            changed_cores[changed_count++] = i;
          } else if (r != ERR_LOST) {
            ret = r;
            break;
          }
        }
        if (ret != ERR_SUCCESS) {
          while (changed_count > 0)
            (void)cli_set_core(changed_cores[--changed_count], 1);
        }
#else
        ret = ERR_UNSUPPORTED;
#endif
      } else {
        char *endptr = NULL;
        errno = 0;
        long core_long = strtol(target_str, &endptr, 10);
        if (endptr == target_str || *endptr != '\0' || errno == ERANGE ||
            core_long < INT_MIN || core_long > INT_MAX) {
          ret = ERR_LOST;
        } else {
          ret = cli_set_core((int)core_long, 0);
        }
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_UNPARK ", 11) == 0) {
      const char *target_str = buf + 11;
      int ret = ERR_SUCCESS;
      if (strcmp(target_str, "ccd1") == 0 || strcmp(target_str, "all") == 0) {
        ret = cli_set_dual();
      } else {
        char *endptr = NULL;
        errno = 0;
        long core_long = strtol(target_str, &endptr, 10);
        if (endptr == target_str || *endptr != '\0' || errno == ERANGE ||
            core_long < INT_MIN || core_long > INT_MAX) {
          ret = ERR_INVALID_ARGS;
        } else {
          ret = cli_set_core((int)core_long, 1);
        }
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_TDP ", 8) == 0) {
      char *endptr = NULL;
      errno = 0;
      long watts_long = strtol(buf + 8, &endptr, 10);
      int ret = ERR_INVALID_ARGS;
      if (endptr == buf + 8 || *endptr != '\0' || errno == ERANGE ||
          watts_long < INT_MIN || watts_long > INT_MAX) {
        ret = ERR_INVALID_ARGS;
      } else {
        ret = cppc_tdp((int)watts_long);
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_EPP ", 8) == 0) {
      int ret = cppc_epp(buf + 8);
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_EPP_CCD ", 12) == 0) {
      char *ccd_str = buf + 12;
      char *val_str = strchr(ccd_str, ' ');
      int ret = ERR_IO;
      if (val_str) {
        char *endptr = NULL;
        errno = 0;
        *val_str = '\0';
        long ccd_long = strtol(ccd_str, &endptr, 10);
        if (endptr == ccd_str || *endptr != '\0' || errno == ERANGE ||
            ccd_long < INT_MIN || ccd_long > INT_MAX) {
          ret = ERR_INVALID_ARGS;
        } else {
          ret = cppc_ccd((int)ccd_long, val_str + 1);
        }
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_PSTATE ", 11) == 0) {
      int ret = cppc_pstate(buf + 11);
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_GOVERNOR ", 13) == 0) {
      int ret = cppc_governor(buf + 13);
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_PREFCORE ", 13) == 0) {
      int enable = 0;
      int ret = ipc_decode_bool(buf + 13, &enable) ? cppc_prefcore(enable)
                                                   : ERR_INVALID_ARGS;
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_DYNAMIC_EPP ", 16) == 0) {
      int enable = -1;
      int ret = ERR_SYNTAX;
      if (ipc_decode_bool(buf + 16, &enable)) {
        cppcTRANSACTION transaction;
        ret = cppc_dynamic_epp(enable, &transaction);
        if (ret == ERR_SUCCESS) {
          if (config_update("DYNAMIC_EPP", enable ? "1" : "0") ==
              ERR_SUCCESS) {
            cppc_transaction_clear(&transaction);
            config_load(&cfg);
          } else {
            int rollback = cppc_rollback(&transaction);
            ret = rollback == ERR_SUCCESS ? ERR_IO : ERR_UNCERTAIN;
          }
        }
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_FLOOR_FREQ ", 15) == 0) {
      char args[96];
      printf_sn(args, sizeof(args), "%s", buf + 15);
      char *khz_text = strchr(args, ' ');
      int ret = ERR_SYNTAX;
      if (khz_text) {
        *khz_text++ = '\0';
        char *end = NULL;
        errno = 0;
        long khz = strtol(khz_text, &end, 10);
        if (end != khz_text && *end == '\0' && errno != ERANGE) {
          cppcTRANSACTION transaction;
          ret = cppc_floor_frequency(args, khz, &transaction);
          if (ret == ERR_SUCCESS)
            cppc_transaction_clear(&transaction);
        }
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_RUNTIME ", 12) == 0) {
      char *val = buf + 12;
      if (strcmp(val, "manual") == 0 || strcmp(val, "auto") == 0 ||
          strcmp(val, "default") == 0) {
        char previous_mode[32] = {0};
        (void)mode(previous_mode, sizeof(previous_mode));

        if (strcmp(val, "auto") == 0) {
          char *args[] = {
              (char *)"/bin/sh",
              (char *)"/usr/lib/x3d-toggle/extras/toolsets/reset.sh", NULL};
          char *envp[] = {(char *)"X3D_EXEC=1", NULL};
          if (ipc_run_process_env(args[0], args, envp,
                                  IPC_SERVICE_TIMEOUT_MS, 1) != ERR_SUCCESS) {
            syslog(LOG_ERR, "reset.sh failed or timed out");
            socket_reply_error(client_fd, ERR_IO);
            close(client_fd);
            return;
          }
        }
        if (config_update("RUNTIME_STATE", val) != ERR_SUCCESS) {
          if (previous_mode[0])
            (void)cli_set_mode(previous_mode);
          socket_reply_error(client_fd, ERR_IO);
          close(client_fd);
          return;
        }
        printf_sn(cfg.runtime_state, sizeof(cfg.runtime_state), "%s", val);

        if (active_override != 0 &&
            (strcmp(val, "auto") == 0 || strcmp(val, "default") == 0))
          active_override = 0;
        poll_now = 1;
        send(client_fd, "OK", 2, MSG_NOSIGNAL);
      } else
        send(client_fd, "ERR", 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_CONFIG ", 11) == 0) {
      char *kv = buf + 11;
      char *v = strchr(kv, ' ');
      int update_rc = ERR_SYNTAX;
      if (v) {
        *v = '\0';
        v++;
        if ((strcmp(kv, "HYST_UP_THRESH") == 0 &&
             atoi(v) <= cfg.hyst_down_thresh) ||
            (strcmp(kv, "HYST_DOWN_THRESH") == 0 &&
             atoi(v) >= cfg.hyst_up_thresh)) {
          socket_reply_error(client_fd, ERR_CONF);
          close(client_fd);
          return;
        }
        if (strcmp(kv, "NET_KEEPALIVE_ENABLED") == 0) {
          int enable = 0;
          int result = ipc_decode_bool(v, &enable)
                           ? socket_apply_network_keepalive(enable)
                           : ERR_SYNTAX;
          if (result == ERR_SUCCESS)
            config_load(&cfg);
          send(client_fd, (result == ERR_SUCCESS) ? "OK" : "ERR",
               (result == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
          close(client_fd);
          return;
        }
        const char *direct_network_key = network_key_for_config(kv);
        if (direct_network_key) {
          int result =
              socket_apply_network_setting(direct_network_key, v);
          if (result == ERR_SUCCESS)
            config_load(&cfg);
          send(client_fd, (result == ERR_SUCCESS) ? "OK" : "ERR",
               (result == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
          close(client_fd);
          return;
        }
        if (strcmp(kv, "NET_PRESET") == 0) {
          int result = socket_apply_network_preset(v);
          if (result == ERR_SUCCESS) {
            config_load(&cfg);
            poll_now = 1;
          }
          send(client_fd, (result == ERR_SUCCESS) ? "OK" : "ERR",
               (result == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
          close(client_fd);
          return;
        }
        if (strcmp(kv, "DYNAMIC_EPP") == 0) {
          int enable = 0;
          cppcTRANSACTION transaction;
          int result = ipc_decode_bool(v, &enable)
                           ? cppc_dynamic_epp(enable, &transaction)
                           : ERR_SYNTAX;
          if (result == ERR_SUCCESS) {
            result = config_update("DYNAMIC_EPP", enable ? "1" : "0");
            if (result != ERR_SUCCESS)
              result = cppc_rollback(&transaction) == ERR_SUCCESS
                           ? ERR_IO
                           : ERR_UNCERTAIN;
            else
              config_load(&cfg);
          }
          send(client_fd, (result == ERR_SUCCESS) ? "OK" : "ERR",
               (result == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
          close(client_fd);
          return;
        }
        if (strcmp(kv, "PCIE_ASPM") == 0) {
          char previous[32] = {0};
          int result = scheduler_get_aspm(previous, sizeof(previous));
          if (result == ERR_SUCCESS)
            result = scheduler_set_aspm(v);
          if (result == ERR_SUCCESS) {
            result = config_update("PCIE_ASPM", v);
            if (result != ERR_SUCCESS) {
              int rollback = scheduler_set_aspm(previous);
              result = rollback == ERR_SUCCESS ? ERR_IO : ERR_UNCERTAIN;
            } else {
              config_load(&cfg);
            }
          }
          send(client_fd, (result == ERR_SUCCESS) ? "OK" : "ERR",
               (result == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
          close(client_fd);
          return;
        }
        if (strcmp(kv, "DMA_LATENCY_GUARD") == 0) {
          int enable = 0;
          int previous = scheduler_dma_latency_active();
          int result = ipc_decode_bool(v, &enable)
                           ? scheduler_dma_latency(enable)
                           : ERR_SYNTAX;
          if (result == ERR_SUCCESS) {
            result = config_update("DMA_LATENCY_GUARD", enable ? "1" : "0");
            if (result != ERR_SUCCESS) {
              int rollback = scheduler_dma_latency(previous);
              result = rollback == ERR_SUCCESS ? ERR_IO : ERR_UNCERTAIN;
            } else {
              config_load(&cfg);
            }
          }
          send(client_fd, (result == ERR_SUCCESS) ? "OK" : "ERR",
               (result == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
          close(client_fd);
          return;
        }
        if (strcmp(kv, "ADVANCED_CONFIG_ENABLE") == 0) {
          int enable = 0;
          if (!ipc_decode_bool(v, &enable)) {
            socket_reply_error(client_fd, ERR_SYNTAX);
            close(client_fd);
            return;
          }
          if (!enable) {
            static const char *const k_reset_keys[] = {
                "ADVANCED_CONFIG_ENABLE", "IRQ_ENABLE", "IRQ_GPU",
                "IRQ_NVME", "IRQ_USB", "IRQ_NIC", "IRQ_AUDIO",
                "AFFINITY_LEVEL"};
            const int prev_vals[8] = {
                cfg.advanced_config_enable, cfg.irq_enable,
                cfg.irq_gpu,                cfg.irq_nvme,
                cfg.irq_usb,                cfg.irq_nic,
                cfg.irq_audio,              cfg.affinity_level};
            const size_t reset_count =
                sizeof(k_reset_keys) / sizeof(k_reset_keys[0]);
            char old_vals[8][32];
            int prev_irq_enable = cfg.irq_enable;
            for (size_t i = 0; i < reset_count; i++)
              printf_sn(old_vals[i], sizeof(old_vals[i]), "%d", prev_vals[i]);
            size_t updated = 0;
            for (; updated < reset_count; updated++) {
              update_rc = config_update(k_reset_keys[updated], "0");
              if (update_rc != ERR_SUCCESS)
                break;
            }
            if (updated < reset_count) {
              for (size_t i = updated; i-- > 0;)
                (void)config_update(k_reset_keys[i], old_vals[i]);
              config_load(&cfg);
              socket_reply_error(client_fd, update_rc);
              close(client_fd);
              return;
            }
            config_load(&cfg);
            if (prev_irq_enable) {
              extern int cli_irq_reset(int argc, char *argv[]);
              int irq_rc = cli_irq_reset(0, NULL);
              if (irq_rc != ERR_SUCCESS)
                journal_warn(irq_rc, "IRQ teardown on Advanced Options disable");
            }
            poll_now = 1;
            if (cfg.debug_enable) {
              journal_debug("Configuration Update: ADVANCED_CONFIG_ENABLE = 0 "
                            "(IRQ vectors disabled, AFFINITY_LEVEL = 0)");
            }
            send(client_fd, "OK", 2, MSG_NOSIGNAL);
            close(client_fd);
            return;
          }
        }
        update_rc = config_update(kv, v);
        if (update_rc != ERR_SUCCESS) {
          socket_reply_error(client_fd, update_rc);
          close(client_fd);
          return;
        }
        config_load(&cfg);
        if (strcmp(kv, "IRQ_WATCH") == 0)
          poll_now = 1;
        if (strcmp(kv, "EBPF_ENABLE") == 0) {
          (void)detection_reconcile(cfg.ebpf_enable, cfg.ebpf_enable != 0);
          poll_now = 1;
        } else if (strcmp(kv, "RUNTIME_STATE") == 0) {
          if (active_override != 0 &&
              (strcmp(v, "auto") == 0 || strcmp(v, "default") == 0)) {
            active_override = 0;
          }
        }
        if (strcmp(kv, "FALLBACK_PROFILE") == 0 ||
            strcmp(kv, "RUNTIME_STATE") == 0 ||
            strcmp(kv, "LOAD_THRESHOLD") == 0 ||
            strcmp(kv, "DETECTION_LEVEL") == 0 ||
            strncmp(kv, "HYST_", 5) == 0) {
          polling_hysteresis_pending_reset();
          poll_now = 1;
        }
        if (cfg.debug_enable) {
          journal_debug("Configuration Update: %s = %s", kv, v);
        }
        send(client_fd, "OK", 2, MSG_NOSIGNAL);
      } else {
        socket_reply_error(client_fd, update_rc);
      }
    } else if (strncmp(buf, "SET_WRAPPER ", 12) == 0) {
      extern volatile int wrapper_lock;
      int enable = atoi(buf + 12);

      wrapper_lock = enable;

      char previous[32] = {0};
      (void)mode(previous, sizeof(previous));
      int ret;
      if (enable) {
        ret = cli_set_mode("cache");
        if (ret == ERR_SUCCESS)
          active_override = 1;
      } else {
        ret = cli_set_mode("frequency");
        if (ret == ERR_SUCCESS)
          active_override = 0;
      }
      if (ret != ERR_SUCCESS) {
        wrapper_lock = !enable;
        if (previous[0])
          (void)cli_set_mode(previous);
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SERVICE_DISABLE", 15) == 0) {
      active_keep = 0;
      send(client_fd, "OK", 2, MSG_NOSIGNAL);
    } else if (strncmp(buf, "CONFIG_SYNC", 11) == 0) {
      if (ipc_polkit_authorize(peer.pid, peer.uid, IPC_POLKIT_KERNEL, 0) !=
          ERR_SUCCESS) {
        socket_reply_error(client_fd, ERR_POLKIT);
        close(client_fd);
        return;
      }
      reload_flag = 1;
      send(client_fd, "OK", 2, MSG_NOSIGNAL);
    } else if (strncmp(buf, "GAMES_LIST", 10) == 0) {
      char list_buf[4096] = {0};
      sock_format_games_list(list_buf, sizeof(list_buf));
      if (list_buf[0] == '\0')
        printf_sn(list_buf, sizeof(list_buf), "EMPTY");
      socket_reply_payload(client_fd, list_buf, strlen(list_buf));
    } else if (strncmp(buf, "GAME_ADD ", 9) == 0) {
      int ret = game_add(buf + 9);
      if (ret == ERR_SUCCESS)
        config_load(&cfg);
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "GAME_REMOVE ", 12) == 0) {
      int ret = game_remove(buf + 12);
      if (ret == ERR_SUCCESS)
        config_load(&cfg);
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "ADVANCED_GET ", 13) == 0) {
      const char *key = buf + 13;
      if (strncmp(key, "net.", 4) == 0) {
        char value[256] = {0};
        int ret = network_read(key, value, sizeof(value));
        if (ret == ERR_SUCCESS)
          socket_reply_payload(client_fd, value, strlen(value));
        else
          socket_reply_error(client_fd, ret);
        close(client_fd);
        return;
      }
      char path[256] = {0};
      char val[128] = {0};
      int ret = -1;

      if (strcmp(key, "kernel.sched_bore") == 0)
        printf_sn(path, 256, "/proc/sys/kernel/sched_bore");
      else if (strcmp(key, "kernel.sched_burst_penalty_offset") == 0 ||
               strcmp(key, "kernel.sched_bit_shift") == 0) {
        if (access("/proc/sys/kernel/sched_burst_penalty_offset", F_OK) == 0)
          printf_sn(path, 256, "/proc/sys/kernel/sched_burst_penalty_offset");
        else
          printf_sn(path, 256, "/proc/sys/kernel/sched_bit_shift");
      } else if (strcmp(key, "kernel.sched_burst_inherit_type") == 0 ||
                 strcmp(key, "kernel.sched_burst_fork_at_init") == 0) {
        if (access("/proc/sys/kernel/sched_burst_inherit_type", F_OK) == 0)
          printf_sn(path, 256, "/proc/sys/kernel/sched_burst_inherit_type");
        else
          printf_sn(path, 256, "/proc/sys/kernel/sched_burst_fork_at_init");
      } else if (strcmp(key, "kernel.sched_cfs_bandwidth_slice_us") == 0)
        printf_sn(path, 256, "/proc/sys/kernel/sched_cfs_bandwidth_slice_us");
      else if (strcmp(key, "vm.max_map_count") == 0)
        printf_sn(path, 256, "/proc/sys/vm/max_map_count");
      else if (strcmp(key, "kernel.split_lock_mitigate") == 0)
        printf_sn(path, 256, "/proc/sys/kernel/split_lock_mitigate");
      else if (strcmp(key, "kernel.nmi_watchdog") == 0)
        printf_sn(path, 256, "/proc/sys/kernel/nmi_watchdog");
      else if (strcmp(key, "target_thp_mode") == 0)
        printf_sn(path, 256, "/sys/kernel/mm/transparent_hugepage/enabled");
      else if (strcmp(key, "pcie.aspm_policy") == 0)
        printf_sn(path, 256, "/sys/module/pcie_aspm/parameters/policy");

      if (path[0]) {
        ret = sysctl_read(path, val, sizeof(val));
      }

      if (ret == 0)
        socket_reply_payload(client_fd, val, strlen(val));
      else
        send(client_fd, "ERR", 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "ADVANCED_SET ", 13) == 0) {
      char *key = buf + 13;
      char *val = strchr(key, ' ');
      int ret = -1;
      if (val) {
        *val = '\0';
        val++;
        if (network_is_key(key)) {
          ret = socket_apply_network_setting(key, val);
          if (ret == ERR_SUCCESS)
            config_load(&cfg);
          goto advanced_done;
        }
        char path[256] = {0};
        char previous[256] = {0};
        char previous_secondary[256] = {0};
        const char *secondary_path = NULL;
        RuntimeConfig previous_cfg = cfg;
        int is_bore_key = 0;
        int bore_bypassed = 0;

        if (strcmp(key, "kernel.sched_bore") == 0) {
          printf_sn(path, 256, "/proc/sys/kernel/sched_bore");
          cfg.sched_bore = atoi(val);
          is_bore_key = 1;
        } else if (strcmp(key, "kernel.sched_burst_penalty_offset") == 0 ||
                   strcmp(key, "kernel.sched_bit_shift") == 0) {
          if (access("/proc/sys/kernel/sched_burst_penalty_offset", F_OK) == 0)
            printf_sn(path, 256, "/proc/sys/kernel/sched_burst_penalty_offset");
          else
            printf_sn(path, 256, "/proc/sys/kernel/sched_bit_shift");
          cfg.sched_bit_shift = atoi(val);
          is_bore_key = 1;
        } else if (strcmp(key, "kernel.sched_burst_inherit_type") == 0 ||
                   strcmp(key, "kernel.sched_burst_fork_at_init") == 0) {
          if (access("/proc/sys/kernel/sched_burst_inherit_type", F_OK) == 0)
            printf_sn(path, 256, "/proc/sys/kernel/sched_burst_inherit_type");
          else
            printf_sn(path, 256, "/proc/sys/kernel/sched_burst_fork_at_init");
          cfg.sched_burst_fork = atoi(val);
          is_bore_key = 1;
        } else if (strcmp(key, "kernel.sched_cfs_bandwidth_slice_us") == 0) {
          printf_sn(path, 256, "/proc/sys/kernel/sched_cfs_bandwidth_slice_us");
          cfg.sched_slice_us = atoi(val);
          is_bore_key = 1;
        } else if (strcmp(key, "vm.max_map_count") == 0) {
          printf_sn(path, 256, "/proc/sys/vm/max_map_count");
          cfg.vm_max_map = atoi(val);
        } else if (strcmp(key, "kernel.split_lock_mitigate") == 0) {
          printf_sn(path, 256, "/proc/sys/kernel/split_lock_mitigate");
          cfg.split_lock_detect = atoi(val);
        } else if (strcmp(key, "kernel.nmi_watchdog") == 0) {
          printf_sn(path, 256, "/proc/sys/kernel/nmi_watchdog");
          cfg.nmi_watchdog = atoi(val);
        } else if (strcmp(key, "target_thp_mode") == 0) {
          printf_sn(path, 256, "/sys/kernel/mm/transparent_hugepage/enabled");
          printf_sn(cfg.thp_mode, 15, "%s", val);
        }

        if (path[0]) {
          if (is_bore_key && status_sched_ext_bypass_bore()) {
            /* Preserve user's saved BORE config without writing fair-class
             * sysctls while full-switch sched_ext is active. */
            bore_bypassed = 1;
            ret = 0;
          } else {
            if (sysctl_read(path, previous, sizeof(previous)) != 0)
              goto advanced_done;
            if (strcmp(key, "target_thp_mode") == 0)
              printf_sn(previous, sizeof(previous), "%s", previous_cfg.thp_mode);
            if (secondary_path &&
                sysctl_read(secondary_path, previous_secondary,
                            sizeof(previous_secondary)) != 0)
              goto advanced_done;
            ret = sysctl_write(path, val);
            if (ret == 0 && secondary_path)
              ret = sysctl_write(secondary_path, val);
          }
          if (ret == 0) {
            /* Persist change to runtime.conf */
            char ckey[64] = {0};
            if (strcmp(key, "kernel.sched_bore") == 0)
              printf_sn(ckey, sizeof(ckey), "SCHED_BORE");
            else if (strcmp(key, "kernel.sched_burst_penalty_offset") == 0 ||
                     strcmp(key, "kernel.sched_bit_shift") == 0)
              printf_sn(ckey, sizeof(ckey), "SCHED_BIT_SHIFT");
            else if (strcmp(key, "kernel.sched_burst_inherit_type") == 0 ||
                     strcmp(key, "kernel.sched_burst_fork_at_init") == 0)
              printf_sn(ckey, sizeof(ckey), "SCHED_BURST_FORK");
            else if (strcmp(key, "kernel.sched_cfs_bandwidth_slice_us") == 0)
              printf_sn(ckey, sizeof(ckey), "SCHED_SLICE_US");
            else if (strcmp(key, "vm.max_map_count") == 0)
              printf_sn(ckey, sizeof(ckey), "VM_MAX_MAP");
            else if (strcmp(key, "kernel.split_lock_mitigate") == 0)
              printf_sn(ckey, sizeof(ckey), "SPLIT_LOCK_DETECT");
            else if (strcmp(key, "kernel.nmi_watchdog") == 0)
              printf_sn(ckey, sizeof(ckey), "NMI_WATCHDOG");
            else if (strcmp(key, "target_thp_mode") == 0)
              printf_sn(ckey, sizeof(ckey), "THP_MODE");

            ret = config_update(ckey, val);
          }
        }
        if (ret != 0) {
          cfg = previous_cfg;
          if (path[0] && !bore_bypassed) {
            (void)sysctl_write(path, previous);
            if (secondary_path)
              (void)sysctl_write(secondary_path, previous_secondary);
          }
        }
      }
advanced_done:
      send(client_fd, (ret == 0) ? "OK" : "ERR", (ret == 0) ? 2 : 3,
           MSG_NOSIGNAL);
    } else if (strcmp(buf, "NETWORKING_APPLY") == 0) {
      int ret = socket_apply_network_preset("stock");
      if (ret == ERR_SUCCESS)
        config_load(&cfg);
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "NET_APPLY_PRESET ", 17) == 0) {
      int ret = socket_apply_network_preset(buf + 17);
      if (ret == ERR_SUCCESS)
        config_load(&cfg);
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "NET_KEEPALIVE ", 14) == 0) {
      int enable = -1;
      int ret = ipc_decode_bool(buf + 14, &enable)
                    ? socket_apply_network_keepalive(enable)
                    : ERR_SYNTAX;
      if (ret == ERR_SUCCESS)
        config_load(&cfg);
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SCHEDULER ", 10) == 0) {
      extern int scheduler_set(sched_t mode);
      int ret = scheduler_set(strcmp(buf + 10, "gaming") == 0
                                  ? SCHED_GAMING
                                  : SCHED_BALANCED);
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_ASPM ", 9) == 0) {
      char previous[32] = {0};
      int ret = scheduler_get_aspm(previous, sizeof(previous));
      if (ret == ERR_SUCCESS)
        ret = scheduler_set_aspm(buf + 9);
      if (ret == ERR_SUCCESS) {
        if (config_update("PCIE_ASPM", buf + 9) == ERR_SUCCESS) {
          config_load(&cfg);
        } else {
          ret = scheduler_set_aspm(previous);
          if (ret == ERR_SUCCESS)
            ret = ERR_IO;
          else
            ret = ERR_UNCERTAIN;
        }
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_DMA_LATENCY ", 16) == 0) {
      int enable = -1;
      int ret = ipc_decode_bool(buf + 16, &enable)
                    ? scheduler_dma_latency(enable)
                    : ERR_SYNTAX;
      if (ret == ERR_SUCCESS) {
        if (config_update("DMA_LATENCY_GUARD", enable ? "1" : "0") ==
            ERR_SUCCESS) {
          config_load(&cfg);
        } else {
          int rollback = scheduler_dma_latency(!enable);
          ret = rollback == ERR_SUCCESS ? ERR_IO : ERR_UNCERTAIN;
        }
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "UNIT_BOOT_ENABLE ", 17) == 0) {
      int enable = -1;
      int ret = ipc_decode_bool(buf + 17, &enable)
                    ? unit_boot_enable(enable)
                    : ERR_SYNTAX;
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SET_LATENCY_TIMER ", 18) == 0) {
      int enable = -1;
      int ret = ipc_decode_bool(buf + 18, &enable)
                    ? mode_latency_timer(enable)
                    : ERR_SYNTAX;
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "IRQ_STATUS", 10) == 0) {
      char resp[512] = {0};
      if (irq_format_summary(resp, sizeof(resp)) == ERR_SUCCESS)
        socket_reply_payload(client_fd, resp, strlen(resp));
      else
        send(client_fd, "ERR", 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "IRQ_BIND", 8) == 0) {
      int ret = socket_run_irq_handler(IRQ_HANDLER_BIND);
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "IRQ_RESET", 9) == 0) {
      int ret = socket_run_irq_handler(IRQ_HANDLER_RESET);
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "IRQ_UDEV", 8) == 0) {
      int ret = socket_run_irq_handler(IRQ_HANDLER_UDEV);
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "AOD_LIVE", 8) == 0) {
      sock_ensure_aod();
      AodLiveStats aod;
      aod_read_live_telemetry(&aod, &g_aod_cache);
      int wmi_on = (aod.wmi_online || g_aod_cache.supported) ? 1 : 0;
      int mem_ok = aod.has_mem;
      int mem_v = aod.mem_mhz;
      if (!mem_ok && g_aod_cache.has_mem && g_aod_cache.mem_cur_mhz > 0) {
        mem_ok = 1;
        mem_v = g_aod_cache.mem_cur_mhz;
      }
      char resp[256] = {0};
      printf_sn(resp, sizeof(resp),
                "WMI=%d|PPT=%d,%.1f,%d|TDC=%d,%.1f,%d|EDC=%d,%.1f,%d|"
                "MEM=%d,%d|THROTTLED=%d",
                wmi_on, aod.has_ppt, aod.ppt_val_w,
                (int)(aod.ppt_lim_w + 0.5), aod.has_tdc, aod.tdc_val_a,
                (int)(aod.tdc_lim_a + 0.5), aod.has_edc,
                aod.edc_val_a, (int)(aod.edc_lim_a + 0.5), mem_ok, mem_v,
                aod.cpu_throttled);
      socket_reply_payload(client_fd, resp, strlen(resp));
    } else if (strncmp(buf, "AOD_INFO", 8) == 0) {
      /* Always probe *_min and *_max fresh from sysfs rather than serving
       * cached bounds, since UEFI/AGESA/OC mode changes can shift limits. */
      aod_probe_state(&g_aod_cache);
      g_aod_probed = 1;
      char aod_resp[512] = {0};
      aod_format_ipc_info(&g_aod_cache, aod_resp, sizeof(aod_resp));
      socket_reply_payload(client_fd, aod_resp, strlen(aod_resp));
    } else if (strncmp(buf, "AOD_APPLY ", 10) == 0) {
      const char *p = buf + 10;
      char *end = NULL;
      long ppt = strtol(p, &end, 10);
      long tdc = (end && *end == ' ') ? strtol(end + 1, &end, 10) : -1;
      long edc = (end && *end == ' ') ? strtol(end + 1, &end, 10) : -1;
      long mem = (end && *end == ' ') ? strtol(end + 1, &end, 10) : -1;
      int ret = ERR_INVALID_ARGS;
      if (ppt >= 0 && tdc >= 0 && edc >= 0 && mem >= 0 &&
          (ppt > 0 || tdc > 0 || edc > 0 || mem > 0)) {
        extern const char *config_get(const char *key);
        char old_ppt[32], old_tdc[32], old_edc[32], old_mem[32];
        printf_sn(old_ppt, sizeof(old_ppt), "%s", config_get("AOD_PPT_W"));
        printf_sn(old_tdc, sizeof(old_tdc), "%s", config_get("AOD_TDC_A"));
        printf_sn(old_edc, sizeof(old_edc), "%s", config_get("AOD_EDC_A"));
        printf_sn(old_mem, sizeof(old_mem), "%s", config_get("AOD_MEM_MHZ"));
        AodLiveStats previous_live;
        aod_read_live_telemetry(&previous_live, NULL);
        ret = aod_apply_limits((int)ppt, (int)tdc, (int)edc, (int)mem);
        if (ret == ERR_SUCCESS) {
          char vbuf[32];
          int persist_rc = ERR_SUCCESS;
          if (ppt > 0) {
            printf_sn(vbuf, sizeof(vbuf), "%d", (int)ppt);
            persist_rc = config_update("AOD_PPT_W", vbuf);
          }
          if (persist_rc == ERR_SUCCESS && tdc > 0) {
            printf_sn(vbuf, sizeof(vbuf), "%d", (int)tdc);
            persist_rc = config_update("AOD_TDC_A", vbuf);
          }
          if (persist_rc == ERR_SUCCESS && edc > 0) {
            printf_sn(vbuf, sizeof(vbuf), "%d", (int)edc);
            persist_rc = config_update("AOD_EDC_A", vbuf);
          }
          if (persist_rc == ERR_SUCCESS && mem > 0) {
            printf_sn(vbuf, sizeof(vbuf), "%d", (int)mem);
            persist_rc = config_update("AOD_MEM_MHZ", vbuf);
          }
          if (persist_rc != ERR_SUCCESS) {
            ret = persist_rc;
            int prev_ppt =
                previous_live.has_ppt ? (int)(previous_live.ppt_lim_w + 0.5)
                                      : 0;
            int prev_tdc =
                previous_live.has_tdc ? (int)(previous_live.tdc_lim_a + 0.5)
                                      : 0;
            int prev_edc =
                previous_live.has_edc ? (int)(previous_live.edc_lim_a + 0.5)
                                      : 0;
            int prev_mem =
                previous_live.has_mem ? previous_live.mem_mhz : 0;
            (void)aod_apply_limits(prev_ppt, prev_tdc, prev_edc, prev_mem);
            (void)config_update("AOD_PPT_W", old_ppt);
            (void)config_update("AOD_TDC_A", old_tdc);
            (void)config_update("AOD_EDC_A", old_edc);
            (void)config_update("AOD_MEM_MHZ", old_mem);
          }
        }
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "AOD_SET_SMT ", 12) == 0) {
      int enable = (atoi(buf + 12) != 0) ? 1 : 0;
      sock_ensure_aod();
      int previous_smt = g_aod_cache.smt_cur;
      extern const char *config_get(const char *key);
      char previous_smt_config[16];
      printf_sn(previous_smt_config, sizeof(previous_smt_config), "%s",
                config_get("AOD_SMT_ENABLE"));
      if (previous_smt != 0 && previous_smt != 1) {
        socket_reply_error(client_fd, ERR_UNSUPPORTED);
        close(client_fd);
        return;
      }
      int ret = aod_set_smt(enable);
      if (ret == ERR_SUCCESS) {
        if (g_aod_probed)
          g_aod_cache.smt_cur = enable;
        if (config_update("AOD_SMT_ENABLE", enable ? "1" : "0") !=
            ERR_SUCCESS) {
          ret = ERR_IO;
          (void)aod_set_smt(previous_smt);
          (void)config_update("AOD_SMT_ENABLE", previous_smt_config);
        }
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else {
      send(client_fd, "ERR", 3, MSG_NOSIGNAL);
    }
    if (spec->mutates)
      socket_broadcast_status();
  }
  socket_legacy_reply = 0;
  if (!keep_open)
    close(client_fd);
}

void socket_broadcast_status(void) {
  if (!server_has_subscribers())
    return;
  char snap[1536] = {0};
  sock_format_status(snap, sizeof(snap));
  server_broadcast_event(snap);
}

void socket_close_subscribers(void) { server_close_subscribers(); }

/* end of SOCKET.C */
