/* Socket Server for the X3D Toggle Project
 * `socket.c`
 * Handles Daemon-side UNIX Domain Socket creation and listens for CLI commands.
 * Employs a non-blocking select() loop for graceful termination.
 */

#include "../build/ccd.h"
#include "../build/config.h"
#include "../build/xui.h"
#include "aod.h"
#include "cppc.h"
#include "../runtime/engine/bpf/bpf-user.h"
#include "error.h"
#include "games.h"
#include "ipc.h"
#include "irq.h"
#include "libc.h"
#include "affinity.h"
#include "sysfs.h"
#include "modes.h"
#include "scheduler.h"
#include "server.h"

#ifndef MAX_CONNECTIONS
#define MAX_CONNECTIONS 5
#endif

extern volatile sig_atomic_t active_keep;
extern volatile int active_override;
extern DaemonConfig cfg;
extern bool bpf_active;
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
    char c;
    ssize_t n = read(fd, &c, 1);
    if (n == 1) {
      if (used + 1 >= frame_len)
        return ERR_SYNTAX;
      frame[used++] = c;
      frame[used] = '\0';
      if (c == '\n')
        return ERR_SUCCESS;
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
  int fd = open(path, O_RDONLY);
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

static void sock_format_status(char *out, size_t out_sz) {
  sock_ensure_aod();

  char d_state[32], d_mode[32], ebpf[32], sched[32];
  printf_sn(d_state, sizeof(d_state), "%s", cfg.daemon_state);
  sock_to_upper(d_state);

  printf_sn(ebpf, sizeof(ebpf), "%s",
            bpf_active ? "HEALTHY" : "POLLING (FALLBACK)");
  printf_sn(sched, sizeof(sched), "INACTIVE (MANUAL OVERRIDE)");

  if (strcmp(d_state, "DEFAULT") == 0) {
    printf_sn(d_mode, sizeof(d_mode), "ACTIVE");
    printf_sn(sched, sizeof(sched), "ACTIVE");
  } else if (strcmp(d_state, "HARD_RESET") == 0 ||
             strcmp(d_state, "AUTO") == 0) {
    printf_sn(d_mode, sizeof(d_mode), "CPPC NATIVE");
  } else {
    printf_sn(d_mode, sizeof(d_mode), "SUSPENDED");
    printf_sn(ebpf, sizeof(ebpf), "INACTIVE (MANUAL OVERRIDE)");
  }

  char vcache[32] = "N/A";
  mode(vcache, sizeof(vcache));
  sock_to_upper(vcache);

  char ccd0[16] = "ONLINE", ccd1[16] = "ONLINE";
  char b0[8] = "1";
  int fd = open("/sys/devices/system/cpu/cpu0/online", O_RDONLY);
  if (fd >= 0) {
    if (read(fd, b0, sizeof(b0) - 1) > 0 && b0[0] == '0')
      printf_sn(ccd0, sizeof(ccd0), "PARKED");
    close(fd);
  }
#ifndef CCD1_START
#define CCD1_START 8
#endif
#ifndef CCD_COUNT
#define CCD_COUNT 2
#endif
  if (CCD_COUNT >= 2 && CCD1_START > 0) {
    char p[128];
    printf_sn(p, sizeof(p), "/sys/devices/system/cpu/cpu%d/online", CCD1_START);
    b0[0] = '1';
    fd = open(p, O_RDONLY);
    if (fd >= 0) {
      if (read(fd, b0, sizeof(b0) - 1) > 0 && b0[0] == '0')
        printf_sn(ccd1, sizeof(ccd1), "PARKED");
      close(fd);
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
  sock_read_sysfs("/sys/firmware/acpi/platform_profile", plat, sizeof(plat));
  if (strcmp(plat, "N/A") == 0)
    printf_sn(plat, sizeof(plat), "DESKTOP");

  if (access("/sys/devices/system/cpu/amd_pstate/dynamic_epp", R_OK) == 0) {
    sock_read_sysfs("/sys/devices/system/cpu/amd_pstate/dynamic_epp", dynepp,
                    sizeof(dynepp));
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
    printf_sn(mem_s, sizeof(mem_s), "%d MHz", aod.mem_mhz);
  else if (g_aod_cache.has_mem && g_aod_cache.mem_cur_mhz > 0)
    printf_sn(mem_s, sizeof(mem_s), "%d MHz", g_aod_cache.mem_cur_mhz);

  printf_sn(out, out_sz,
            "DAEMON=%s|EBPF=%s|SCHED=%s|VCACHE=%s|BOOST=%s|CCD=%s|CCD0=%s|"
            "CCD1=%s|DRIVER=%s|EPP=%s|DYNEPP=%s|GOV=%s|SMT=%s|PLAT=%s|"
            "CAPS=%zu|AOD_SUP=%d|PPT=%s|TDC=%s|EDC=%s|MEM=%s",
            d_mode, ebpf, sched, vcache, boost, ccd_state, ccd0, ccd1, drv, epp,
            dynepp, gov, smt, plat, (size_t)cfg.capabilities,
            aod_online, ppt_s, tdc_s, edc_s, mem_s);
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

static int socket_apply_networking(void) {
  struct {
    const char *path;
    const char *value;
    char previous[128];
    int had_previous;
    int applied;
  } writes[] = {
      {"/proc/sys/kernel/sysrq", "16", "", 0, 0},
      {"/proc/sys/kernel/core_uses_pid", "1", "", 0, 0},
      {"/proc/sys/kernel/pid_max", "4194304", "", 0, 0},
      {"/proc/sys/net/ipv4/conf/default/rp_filter", "2", "", 0, 0},
      {"/proc/sys/net/ipv4/conf/all/rp_filter", "2", "", 0, 0},
      {"/proc/sys/net/ipv4/conf/default/accept_source_route", "0", "", 0, 0},
      {"/proc/sys/net/ipv4/conf/all/accept_source_route", "0", "", 0, 0},
      {"/proc/sys/net/ipv4/conf/default/promote_secondaries", "1", "", 0, 0},
      {"/proc/sys/net/ipv4/conf/all/promote_secondaries", "1", "", 0, 0},
      {"/proc/sys/net/core/default_qdisc", "fq_codel", "", 0, 0},
      {"/proc/sys/net/ipv4/ping_group_range", "0 2147483647", "", 0, 0},
  };

  size_t applied = 0;
  for (size_t i = 0; i < sizeof(writes) / sizeof(writes[0]); i++) {
    if (access(writes[i].path, F_OK) != 0)
      continue;
    if (sysctl_read(writes[i].path, writes[i].previous,
                   sizeof(writes[i].previous)) != 0)
      return ERR_IO;
    writes[i].had_previous = 1;
    if (sysctl_write(writes[i].path, writes[i].value) != 0) {
      (void)sysctl_write(writes[i].path, writes[i].previous);
      for (size_t j = i; j-- > 0;) {
        if (writes[j].applied && writes[j].had_previous)
          (void)sysctl_write(writes[j].path, writes[j].previous);
      }
      return ERR_IO;
    }
    writes[i].applied = 1;
    applied++;
  }
  return applied > 0 ? ERR_SUCCESS : ERR_UNSUPPORTED;
}

static int socket_restore_defaults(void) {
  extern const char *config_get(const char *key);
  static const char *const keys[] = {
      "DAEMON_STATE", "POLLING_INTERVAL", "LOAD_THRESHOLD", "DETECTION_LEVEL",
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
    } else if (strncmp(buf, "STATUS", 6) == 0) {
      char snap[1024] = {0};
      sock_format_status(snap, sizeof(snap));
      socket_reply_payload(client_fd, snap, strlen(snap));
    } else if (strncmp(buf, "DAEMON_INFO", 11) == 0) {
      char info[512];
      printf_sn(info, sizeof(info),
                "STATE=%s|OVERRIDE=%d|BPF_ACTIVE=%d|REFRESH_INTERVAL=%.1f|"
                "MASK=%s|CAPS=%zu",
                cfg.daemon_state, active_override, bpf_active ? 1 : 0,
                cfg.refresh_interval, cfg.affinity_mask,
                (size_t)cfg.capabilities);
      socket_reply_payload(client_fd, info, strlen(info));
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
      const char *val = buf + 9;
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
      }
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strcmp(buf, "RESTORE_DEFAULTS") == 0) {
      int ret = socket_restore_defaults();
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strcmp(buf, "DAEMON_WAKE") == 0) {
      char previous_state[32];
      char previous_mode[32] = {0};
      int previous_override = active_override;
      printf_sn(previous_state, sizeof(previous_state), "%s", cfg.daemon_state);
      (void)mode(previous_mode, sizeof(previous_mode));
      int ret = config_update("DAEMON_STATE", "default");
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
        (void)config_update("DAEMON_STATE", previous_state);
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
        if (enable && !bpf_active) {
          bpf_active = bpf_init();
          if (!bpf_active)
            ret = ERR_LOAD;
        } else if (!enable && bpf_active) {
          bpf_cleanup();
          bpf_active = false;
        }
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
    } else if (strncmp(buf, "SET_DAEMON ", 11) == 0) {
      char *val = buf + 11;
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
        if (config_update("DAEMON_STATE", val) != ERR_SUCCESS) {
          if (previous_mode[0])
            (void)cli_set_mode(previous_mode);
          socket_reply_error(client_fd, ERR_IO);
          close(client_fd);
          return;
        }
        printf_sn(cfg.daemon_state, sizeof(cfg.daemon_state), "%s", val);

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
        int old_bpf = cfg.ebpf_enable;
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
          if (cfg.ebpf_enable && !bpf_active) {
            bpf_active = bpf_init();
            if (!bpf_active) {
              char old_value[8];
              printf_sn(old_value, sizeof(old_value), "%d", old_bpf);
              (void)config_update(kv, old_value);
              config_load(&cfg);
              socket_reply_error(client_fd, ERR_LOAD);
              close(client_fd);
              return;
            }
          } else if (!cfg.ebpf_enable && bpf_active) {
            bpf_cleanup();
            bpf_active = false;
          }
        } else if (strcmp(kv, "DAEMON_STATE") == 0) {
          if (active_override != 0 &&
              (strcmp(v, "auto") == 0 || strcmp(v, "default") == 0)) {
            active_override = 0;
          }
        }
        if (strcmp(kv, "FALLBACK_PROFILE") == 0 ||
            strcmp(kv, "DAEMON_STATE") == 0 ||
            strcmp(kv, "LOAD_THRESHOLD") == 0 ||
            strcmp(kv, "DETECTION_LEVEL") == 0) {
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
    } else if (strncmp(buf, "DAEMON_DISABLE", 14) == 0) {
      active_keep = 0;
      send(client_fd, "OK", 2, MSG_NOSIGNAL);
    } else if (strncmp(buf, "CONFIG_SYNC", 11) == 0) {
      config_load(&cfg);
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
      else if (strcmp(key, "net.core.default_qdisc") == 0)
        printf_sn(path, 256, "/proc/sys/net/core/default_qdisc");
      else if (strcmp(key, "net.ipv4.tcp_fastopen") == 0)
        printf_sn(path, 256, "/proc/sys/net/ipv4/tcp_fastopen");
      else if (strcmp(key, "net.ipv4.conf.all.rp_filter") == 0)
        printf_sn(path, 256, "/proc/sys/net/ipv4/conf/all/rp_filter");
      else if (strcmp(key, "net.ipv4.conf.all.accept_source_route") == 0)
        printf_sn(path, 256, "/proc/sys/net/ipv4/conf/all/accept_source_route");
      else if (strcmp(key, "target_thp_mode") == 0)
        printf_sn(path, 256, "/sys/kernel/mm/transparent_hugepage/enabled");
      else if (strcmp(key, "net.ipv4.tcp_congestion_control") == 0)
        printf_sn(path, 256, "/proc/sys/net/ipv4/tcp_congestion_control");
      else if (strcmp(key, "net.ipv4.tcp_available_congestion_control") == 0)
        printf_sn(path, 256,
                  "/proc/sys/net/ipv4/tcp_available_congestion_control");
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
        char path[256] = {0};
        char previous[256] = {0};
        char previous_secondary[256] = {0};
        const char *secondary_path = NULL;
        DaemonConfig previous_cfg = cfg;

        if (strcmp(key, "kernel.sched_bore") == 0) {
          printf_sn(path, 256, "/proc/sys/kernel/sched_bore");
          cfg.sched_bore = atoi(val);
        } else if (strcmp(key, "kernel.sched_burst_penalty_offset") == 0 ||
                   strcmp(key, "kernel.sched_bit_shift") == 0) {
          if (access("/proc/sys/kernel/sched_burst_penalty_offset", F_OK) == 0)
            printf_sn(path, 256, "/proc/sys/kernel/sched_burst_penalty_offset");
          else
            printf_sn(path, 256, "/proc/sys/kernel/sched_bit_shift");
          cfg.sched_bit_shift = atoi(val);
        } else if (strcmp(key, "kernel.sched_burst_inherit_type") == 0 ||
                   strcmp(key, "kernel.sched_burst_fork_at_init") == 0) {
          if (access("/proc/sys/kernel/sched_burst_inherit_type", F_OK) == 0)
            printf_sn(path, 256, "/proc/sys/kernel/sched_burst_inherit_type");
          else
            printf_sn(path, 256, "/proc/sys/kernel/sched_burst_fork_at_init");
          cfg.sched_burst_fork = atoi(val);
        } else if (strcmp(key, "kernel.sched_cfs_bandwidth_slice_us") == 0) {
          printf_sn(path, 256, "/proc/sys/kernel/sched_cfs_bandwidth_slice_us");
          cfg.sched_slice_us = atoi(val);
        } else if (strcmp(key, "vm.max_map_count") == 0) {
          printf_sn(path, 256, "/proc/sys/vm/max_map_count");
          cfg.vm_max_map = atoi(val);
        } else if (strcmp(key, "kernel.split_lock_mitigate") == 0) {
          printf_sn(path, 256, "/proc/sys/kernel/split_lock_mitigate");
          cfg.split_lock_detect = atoi(val);
        } else if (strcmp(key, "kernel.nmi_watchdog") == 0) {
          printf_sn(path, 256, "/proc/sys/kernel/nmi_watchdog");
          cfg.nmi_watchdog = atoi(val);
        } else if (strcmp(key, "net.core.default_qdisc") == 0) {
          printf_sn(path, 256, "/proc/sys/net/core/default_qdisc");
          printf_sn(cfg.net_qdisc, 31, "%s", val);
        } else if (strcmp(key, "net.ipv4.tcp_fastopen") == 0) {
          printf_sn(path, 256, "/proc/sys/net/ipv4/tcp_fastopen");
          cfg.net_fastopen = atoi(val);
        } else if (strcmp(key, "net.ipv4.conf.all.rp_filter") == 0) {
          printf_sn(path, 256, "/proc/sys/net/ipv4/conf/all/rp_filter");
          cfg.net_rp_filter = atoi(val);
        } else if (strcmp(key, "net.ipv4.conf.all.accept_source_route") == 0) {
          printf_sn(path, 256,
                    "/proc/sys/net/ipv4/conf/all/accept_source_route");
          cfg.net_source_route = atoi(val);
        } else if (strcmp(key, "target_thp_mode") == 0) {
          printf_sn(path, 256, "/sys/kernel/mm/transparent_hugepage/enabled");
          printf_sn(cfg.thp_mode, 15, "%s", val);
        }

        if (path[0]) {
          if (sysctl_read(path, previous, sizeof(previous)) != 0)
            goto advanced_done;
          if (strcmp(key, "target_thp_mode") == 0)
            printf_sn(previous, sizeof(previous), "%s", previous_cfg.thp_mode);
          if (strcmp(key, "net.ipv4.conf.all.rp_filter") == 0)
            secondary_path = "/proc/sys/net/ipv4/conf/default/rp_filter";
          else if (strcmp(key,
                          "net.ipv4.conf.all.accept_source_route") == 0)
            secondary_path =
                "/proc/sys/net/ipv4/conf/default/accept_source_route";
          if (secondary_path &&
              sysctl_read(secondary_path, previous_secondary,
                          sizeof(previous_secondary)) != 0)
            goto advanced_done;
          ret = sysctl_write(path, val);
          if (ret == 0 && secondary_path)
            ret = sysctl_write(secondary_path, val);
          if (ret == 0) {
            /* Persist change to daemon.conf */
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
            else if (strcmp(key, "net.core.default_qdisc") == 0)
              printf_sn(ckey, sizeof(ckey), "NET_QDISC");
            else if (strcmp(key, "net.ipv4.tcp_fastopen") == 0)
              printf_sn(ckey, sizeof(ckey), "NET_FASTOPEN");
            else if (strcmp(key, "net.ipv4.conf.all.rp_filter") == 0)
              printf_sn(ckey, sizeof(ckey), "NET_RP_FILTER");
            else if (strcmp(key, "net.ipv4.conf.all.accept_source_route") == 0)
              printf_sn(ckey, sizeof(ckey), "NET_SOURCE_ROUTE");
            else if (strcmp(key, "target_thp_mode") == 0)
              printf_sn(ckey, sizeof(ckey), "THP_MODE");

            ret = config_update(ckey, val);
          }
        }
        if (ret != 0) {
          cfg = previous_cfg;
          if (path[0]) {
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
      int ret = socket_apply_networking();
      send(client_fd, (ret == ERR_SUCCESS) ? "OK" : "ERR",
           (ret == ERR_SUCCESS) ? 2 : 3, MSG_NOSIGNAL);
    } else if (strncmp(buf, "SCHEDULER ", 10) == 0) {
      extern int scheduler_set(sched_t mode);
      int ret = scheduler_set(strcmp(buf + 10, "gaming") == 0
                                  ? SCHED_GAMING
                                  : SCHED_BALANCED);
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
                "MEM=%d,%d",
                wmi_on, aod.has_ppt, aod.ppt_val_w,
                (int)(aod.ppt_lim_w + 0.5), aod.has_tdc, aod.tdc_val_a,
                (int)(aod.tdc_lim_a + 0.5), aod.has_edc,
                aod.edc_val_a, (int)(aod.edc_lim_a + 0.5), mem_ok, mem_v);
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
  char snap[1024] = {0};
  sock_format_status(snap, sizeof(snap));
  server_broadcast_event(snap);
}

void socket_close_subscribers(void) { server_close_subscribers(); }

/* end of SOCKET.C */
