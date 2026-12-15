/* IRQ Binding for the X3D Toggle Project
 * `irq.c`
 * Handles GPU/peripheral IRQ affinity binding, irqbalance lifecycle,
 * MSI verification, udev rule generation, coalescing hints, watch mode,
 * and graceful teardown. Reads configuration from the runtime config.
 */

#include "irq.h"
#include "status.h"
#include "ccd.h"
#include "error.h"
#include "ipc.h"
#include "libc.h"
#include "xui.h"

#ifndef CONFIG_PATH
#define CONFIG_PATH "/etc/x3d-toggle.d/runtime.conf"
#endif

extern char **environ;

typedef struct {
  int target_core;
  int irq_enable;
  int irq_pinning;
  int irq_gpu;
  int irq_nvme;
  int irq_usb;
  int irq_nic;
  int irq_audio;
  int irq_coalesce;
  int irq_watch;
  int thread_control;
  int thread_cap;
  char thread_exempt[512];
} irq_config_t;

typedef struct {
  int irqs[IRQ_MAX_VECTORS];
  int count;
} irq_list_t;

typedef struct {
  char name[32];
  int rx_usecs;
  int tx_usecs;
  int created;
  int valid;
} irq_coalesce_snapshot_t;

static irq_config_t g_cfg;
static irq_list_t g_gpu_irqs;
static irq_list_t g_nvme_irqs;
static irq_list_t g_usb_irqs;
static irq_list_t g_nic_irqs;
static irq_list_t g_audio_irqs;
static char g_nic_names[8][32];
static int g_nic_count;
static irq_coalesce_snapshot_t g_coalesce_snapshots[8];

static int read_file_line(const char *path, char *buf, size_t len) {
  int fd = open(path, O_RDONLY);
  if (fd < 0)
    return -1;
  ssize_t n = read(fd, buf, len - 1);
  close(fd);
  if (n <= 0)
    return -1;
  buf[n] = '\0';
  for (ssize_t i = n - 1; i >= 0 && (buf[i] == '\n' || buf[i] == '\r'); i--)
    buf[i] = '\0';
  return 0;
}

static int write_all_fd(int fd, const void *data, size_t len) {
  const char *cursor = data;
  size_t written = 0;
  while (written < len) {
    ssize_t n = write(fd, cursor + written, len - written);
    if (n > 0) {
      written += (size_t)n;
      continue;
    }
    if (n < 0 && errno == EINTR)
      continue;
    return -1;
  }
  return 0;
}

static int write_file(const char *path, const char *val) {
  int fd = open(path, O_WRONLY);
  if (fd < 0)
    return (errno > 0) ? -errno : -EACCES;
  int wr_err = write_all_fd(fd, val, strlen(val)) == 0
                   ? 0
                   : ((errno > 0) ? errno : EIO);
  if (close(fd) != 0 && wr_err == 0)
    wr_err = (errno > 0) ? errno : EIO;
  return (wr_err == 0) ? 0 : -wr_err;
}

static int file_exists(const char *path) { return access(path, F_OK) == 0; }

static int parse_conf_int(const char *haystack, const char *key) {
  char search[128];
  printf_sn(search, sizeof(search), "%s=", key);
  const char *p = strstr(haystack, search);
  if (!p)
    return 0;
  return atoi(p + strlen(search));
}

static void parse_conf_str(const char *haystack, const char *key, char *out,
                           size_t len) {
  if (!out || len == 0)
    return;
  char search[128];
  printf_sn(search, sizeof(search), "%s=", key);
  const char *p = strstr(haystack, search);
  if (!p) {
    out[0] = '\0';
    return;
  }
  p += strlen(search);
  size_t i = 0;
  while (i + 1 < len && p[i] && p[i] != '\n' && p[i] != '\r') {
    out[i] = p[i];
    i++;
  }
  out[i] = '\0';
}

static int load_config(void) {
  char buf[16384] = {0};
  int fd = open(CONFIG_PATH, O_RDONLY);
  if (fd < 0) {
    journal_warn(ERR_CONF);
    return ERR_CONF;
  }
  size_t total = 0;
  while (total < sizeof(buf) - 1) {
    ssize_t n = read(fd, buf + total, sizeof(buf) - 1 - total);
    if (n <= 0)
      break;
    total += (size_t)n;
  }
  close(fd);
  if (total == 0)
    return ERR_CONF;
  buf[total] = '\0';

  g_cfg.irq_enable = parse_conf_int(buf, "IRQ_ENABLE");
  g_cfg.irq_pinning = parse_conf_int(buf, "IRQ_PINNING");
  g_cfg.irq_gpu = parse_conf_int(buf, "IRQ_GPU");
  g_cfg.irq_nvme = parse_conf_int(buf, "IRQ_NVME");
  g_cfg.irq_usb = parse_conf_int(buf, "IRQ_USB");
  g_cfg.irq_nic = parse_conf_int(buf, "IRQ_NIC");
  g_cfg.irq_audio = parse_conf_int(buf, "IRQ_AUDIO");
  if (!parse_conf_int(buf, "ADVANCED_CONFIG_ENABLE")) {
    g_cfg.irq_enable = 0;
    g_cfg.irq_gpu = 0;
    g_cfg.irq_nvme = 0;
    g_cfg.irq_usb = 0;
    g_cfg.irq_nic = 0;
    g_cfg.irq_audio = 0;
  }
  g_cfg.irq_coalesce = parse_conf_int(buf, "IRQ_COALESCE");
  g_cfg.irq_watch = parse_conf_int(buf, "IRQ_WATCH");
  g_cfg.thread_control = parse_conf_int(buf, "THREAD_CONTROL");
  g_cfg.thread_cap = parse_conf_int(buf, "THREAD_CAP");

  char custom_buf[64] = {0};
  parse_conf_str(buf, "IRQ_CUSTOM", custom_buf, sizeof(custom_buf));
  g_cfg.target_core = atoi(custom_buf);

  parse_conf_str(buf, "THREAD_EXEMPT", g_cfg.thread_exempt,
                 sizeof(g_cfg.thread_exempt));
  return ERR_SUCCESS;
}

static int resolve_target_core(void) {
  switch (g_cfg.irq_pinning) {
  case 0:
    return 0;
  case 1: {
    char buf[16] = {0};
    if (read_file_line(IRQ_STATE_DIR "/irq_target_core", buf, sizeof(buf)) ==
        0) {
      return atoi(buf);
    }
    return 0;
  }
  case 2:
    return g_cfg.target_core;
  case 3:
    return -1;
  default:
    return 0;
  }
}

static int disable_irqbalance(void) {
  char *active_args[] = {(char *)"/usr/bin/systemctl",
                         (char *)"is-active",
                         (char *)"--quiet",
                         (char *)"irqbalance.service",
                         NULL};
  if (ipc_run_process(active_args[0], active_args, IPC_SERVICE_TIMEOUT_MS, 1) ==
      ERR_SUCCESS) {
    if (mkdir(IRQ_STATE_DIR, 0755) != 0 && errno != EEXIST)
      return ERR_IRQ_BALANCER;
    int fd = open(IRQ_BALANCER_STATE, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd >= 0) {
      int write_rc = write_all_fd(fd, "1", 1);
      int close_rc = close(fd);
      if (write_rc != 0 || close_rc != 0) {
        unlink(IRQ_BALANCER_STATE);
        return ERR_IRQ_BALANCER;
      }
    } else if (errno != EEXIST) {
      return ERR_IRQ_BALANCER;
    }
    char *stop_args[] = {(char *)"/usr/bin/systemctl", (char *)"stop",
                         (char *)"irqbalance.service", NULL};
    if (ipc_run_process(stop_args[0], stop_args, IPC_SERVICE_TIMEOUT_MS, 1) !=
        ERR_SUCCESS) {
      journal_warn(ERR_IRQ_BALANCER, "stop", "systemctl returned non-zero");
      return ERR_IRQ_BALANCER;
    }
  }
  return ERR_SUCCESS;
}

static int restore_irqbalance(void) {
  if (file_exists(IRQ_BALANCER_STATE)) {
    char *args[] = {(char *)"/usr/bin/systemctl", (char *)"start",
                    (char *)"irqbalance.service", NULL};
    if (ipc_run_process(args[0], args, IPC_SERVICE_TIMEOUT_MS, 1) !=
        ERR_SUCCESS) {
      journal_warn(ERR_IRQ_BALANCER, "start", "systemctl returned non-zero");
      return ERR_IRQ_BALANCER;
    }
    if (unlink(IRQ_BALANCER_STATE) != 0 && errno != ENOENT)
      return ERR_IRQ_BALANCER;
  }
  return ERR_SUCCESS;
}

static char *read_proc_interrupts(void) {
  int fd = open("/proc/interrupts", O_RDONLY);
  if (fd < 0)
    return NULL;

  size_t cap = 65536;
  size_t len = 0;
  char *buf = (char *)malloc(cap);
  if (!buf) {
    close(fd);
    return NULL;
  }

  for (;;) {
    if (len + 4096 + 1 > cap) {
      size_t new_cap = cap * 2;
      if (new_cap > (4UL * 1024UL * 1024UL))
        break;
      char *tmp = (char *)realloc(buf, new_cap);
      if (!tmp) {
        free(buf);
        close(fd);
        return NULL;
      }
      buf = tmp;
      cap = new_cap;
    }
    ssize_t n = read(fd, buf + len, cap - len - 1);
    if (n < 0) {
      free(buf);
      close(fd);
      return NULL;
    }
    if (n == 0)
      break;
    len += (size_t)n;
  }

  close(fd);
  if (len == 0) {
    free(buf);
    return NULL;
  }
  buf[len] = '\0';
  return buf;
}

static void discover_irqs(const char *driver_token, irq_list_t *list) {
  list->count = 0;
  char *buf = read_proc_interrupts();
  if (!buf)
    return;

  char *line = buf;
  while (line && *line && list->count < IRQ_MAX_VECTORS) {
    char *nl = strchr(line, '\n');
    if (nl)
      *nl = '\0';

    if (strstr(line, driver_token)) {
      int irq = atoi(line);
      if (irq > 0) {
        list->irqs[list->count++] = irq;
      }
    }

    if (nl)
      line = nl + 1;
    else
      break;
  }

  free(buf);
}

static int verify_msi(int irq) {
  if (irq <= 0)
    return 0;
  char *buf = read_proc_interrupts();
  if (!buf)
    return 0;

  int is_msi = 0;
  char *line = buf;
  while (line && *line) {
    char *nl = strchr(line, '\n');
    if (nl)
      *nl = '\0';

    if (atoi(line) == irq) {
      if (strstr(line, "PCI-MSI") || strstr(line, "PCI-MSIX"))
        is_msi = 1;
      break;
    }

    if (nl)
      line = nl + 1;
    else
      break;
  }

  free(buf);
  return is_msi;
}

static int count_msix_vectors(void) {
  char *buf = read_proc_interrupts();
  if (!buf)
    return 0;

  int count = 0;
  char *line = buf;
  while (line && *line) {
    char *nl = strchr(line, '\n');
    if (nl)
      *nl = '\0';

    if (strstr(line, "amdgpu") &&
        (strstr(line, "PCI-MSI") || strstr(line, "PCI-MSIX"))) {
      count++;
    }

    if (nl)
      line = nl + 1;
    else
      break;
  }

  free(buf);
  return count;
}

static int save_original_mask(int irq) {
  char path[256], orig_path[256], mask[64] = {0};
  printf_sn(path, sizeof(path), "/proc/irq/%d/smp_affinity_list", irq);
  printf_sn(orig_path, sizeof(orig_path), IRQ_STATE_DIR "/irq_orig_%d", irq);

  if (read_file_line(path, mask, sizeof(mask)) == 0) {
    if (mkdir(IRQ_STATE_DIR, 0755) != 0 && errno != EEXIST)
      return ERR_IRQ_BIND;
    int fd = open(orig_path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0)
      return errno == EEXIST ? ERR_SUCCESS : ERR_IRQ_BIND;
    int write_rc = write_all_fd(fd, mask, strlen(mask));
    int close_rc = close(fd);
    if (write_rc != 0 || close_rc != 0) {
      unlink(orig_path);
      return ERR_IRQ_BIND;
    }
  } else {
    return ERR_IRQ_BIND;
  }
  return ERR_SUCCESS;
}

static int apply_affinity_mask(int irq, const char *mask_list) {
  if (!mask_list || !mask_list[0])
    return ERR_INVALID_ARGS;
  int save_rc = save_original_mask(irq);
  if (save_rc != ERR_SUCCESS)
    return save_rc;

  char path[256];
  printf_sn(path, sizeof(path), "/proc/irq/%d/smp_affinity_list", irq);

  int wr = write_file(path, mask_list);
  if (wr < 0) {
    int err = -wr;
    if (err == EIO || err == EINVAL) {
      journal_debug("IRQ %d affinity is kernel-managed (%s); skipping", irq,
                    journal_strerror(err));
      return ERR_SUCCESS;
    }
    journal_warn(ERR_IRQ_BIND, irq, journal_strerror(err));
    return ERR_IRQ_BIND;
  }
  return ERR_SUCCESS;
}

static int apply_affinity(int irq, int core) {
  char val[16];
  printf_sn(val, sizeof(val), "%d", core);
  return apply_affinity_mask(irq, val);
}

static int restore_affinity(int irq) {
  char orig_path[256], mask[64] = {0}, path[256];
  printf_sn(orig_path, sizeof(orig_path), IRQ_STATE_DIR "/irq_orig_%d", irq);
  printf_sn(path, sizeof(path), "/proc/irq/%d/smp_affinity_list", irq);

  if (read_file_line(orig_path, mask, sizeof(mask)) == 0) {
    int wr = write_file(path, mask);
    if (wr < 0 && -wr != EIO && -wr != EINVAL) {
      journal_warn(ERR_IRQ_TEARDOWN, irq);
      return ERR_IRQ_TEARDOWN;
    }
    if (unlink(orig_path) != 0 && errno != ENOENT)
      return ERR_IRQ_TEARDOWN;
  }
  return ERR_SUCCESS;
}

static int apply_list(const irq_list_t *list, int core) {
  for (int i = 0; i < list->count; i++) {
    int rc = apply_affinity(list->irqs[i], core);
    if (rc != ERR_SUCCESS)
      return rc;
  }
  return ERR_SUCCESS;
}

static void discover_nic_names(void) {
  g_nic_count = 0;
  char *buf = read_proc_interrupts();
  if (!buf)
    return;

  const char *tokens[] = {"eth", "enp", "eno", "wlan"};
  char *p = buf;
  while (p && *p && g_nic_count < 8) {
    char *nl = strchr(p, '\n');
    if (nl)
      *nl = '\0';
    for (int t = 0; t < 4; t++) {
      const char *found = strstr(p, tokens[t]);
      if (found) {
        char candidate[32];
        int j = 0;
        while (j < 31 && found[j] && found[j] != ' ' && found[j] != '\n' &&
               found[j] != '-' && found[j] != ':') {
          candidate[j] = found[j];
          j++;
        }
        candidate[j] = '\0';

        int dup = 0;
        for (int k = 0; k < g_nic_count; k++) {
          if (strcmp(g_nic_names[k], candidate) == 0) {
            dup = 1;
            break;
          }
        }
        if (!dup && candidate[0]) {
          printf_sn(g_nic_names[g_nic_count], sizeof(g_nic_names[g_nic_count]),
                    "%s", candidate);
          g_nic_count++;
        }
        break;
      }
    }
    if (nl)
      p = nl + 1;
    else
      break;
  }

  free(buf);
}

static int valid_nic_name(const char *name) {
  if (!name || !name[0])
    return 0;
  for (const char *p = name; *p; p++) {
    if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
        (*p >= '0' && *p <= '9') || *p == '_' || *p == '.' || *p == '-')
      continue;
    return 0;
  }
  return strcmp(name, ".") != 0 && strcmp(name, "..") != 0;
}

static void coalesce_state_path(const char *name, char *path, size_t path_len) {
  printf_sn(path, path_len, IRQ_STATE_DIR "/irq_coalesce_%s", name);
}

static int parse_coalesce_value(const char *output, const char *key,
                                int *value) {
  const char *cursor = strstr(output, key);
  if (!cursor)
    return -1;
  cursor += strlen(key);
  while (*cursor == ' ' || *cursor == '\t')
    cursor++;
  char *end = NULL;
  errno = 0;
  long parsed = strtol(cursor, &end, 10);
  if (end == cursor || errno == ERANGE || parsed < 0 || parsed > INT_MAX)
    return -1;
  *value = (int)parsed;
  return 0;
}

static int read_coalesce_state(const char *name, int *rx, int *tx) {
  char path[192], value[96] = {0};
  coalesce_state_path(name, path, sizeof(path));
  if (read_file_line(path, value, sizeof(value)) != 0)
    return -1;
  char *end = NULL;
  errno = 0;
  long parsed_rx = strtol(value, &end, 10);
  if (end == value || *end != ' ' || errno == ERANGE || parsed_rx < 0 ||
      parsed_rx > INT_MAX)
    return -1;
  errno = 0;
  char *cursor = end + 1;
  long parsed_tx = strtol(cursor, &end, 10);
  if (end == cursor || *end != '\0' || errno == ERANGE || parsed_tx < 0 ||
      parsed_tx > INT_MAX)
    return -1;
  *rx = (int)parsed_rx;
  *tx = (int)parsed_tx;
  return 0;
}

static int write_coalesce_state(const char *name, int rx, int tx) {
  char path[192], value[96];
  coalesce_state_path(name, path, sizeof(path));
  if (mkdir(IRQ_STATE_DIR, 0755) != 0 && errno != EEXIST)
    return -1;
  int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
  if (fd < 0)
    return -1;
  int len = printf_sn(value, sizeof(value), "%d %d", rx, tx);
  int write_rc = write_all_fd(fd, value, (size_t)len);
  int close_rc = close(fd);
  if (write_rc != 0 || close_rc != 0) {
    unlink(path);
    return -1;
  }
  return 0;
}

static int capture_coalesce_state(const char *name, int *rx, int *tx) {
  char path[192], output[4096] = {0};
  printf_sn(path, sizeof(path), IRQ_STATE_DIR "/irq_coalesce_probe_%d_%s",
            (int)getpid(), name);
  if (mkdir(IRQ_STATE_DIR, 0755) != 0 && errno != EEXIST)
    return -1;
  int fd = open(path, O_RDWR | O_CREAT | O_EXCL, 0600);
  if (fd < 0)
    return -1;
  char *args[] = {(char *)"/usr/bin/ethtool", (char *)"-c",
                  (char *)name, NULL};
  int rc =
      ipc_run_process_capture(args[0], args, environ, IPC_SERVICE_TIMEOUT_MS,
                              fd);
  int close_rc = close(fd);
  if (rc != ERR_SUCCESS || close_rc != 0) {
    unlink(path);
    return -1;
  }
  fd = open(path, O_RDONLY);
  if (fd < 0) {
    unlink(path);
    return -1;
  }
  size_t used = 0;
  while (used + 1 < sizeof(output)) {
    ssize_t n = read(fd, output + used, sizeof(output) - 1 - used);
    if (n > 0) {
      used += (size_t)n;
      continue;
    }
    if (n < 0 && errno == EINTR)
      continue;
    if (n < 0) {
      close(fd);
      unlink(path);
      return -1;
    }
    break;
  }
  close(fd);
  unlink(path);
  output[used] = '\0';
  return parse_coalesce_value(output, "rx-usecs:", rx) == 0 &&
                 parse_coalesce_value(output, "tx-usecs:", tx) == 0
             ? 0
             : -1;
}

static int set_coalescing(const irq_coalesce_snapshot_t *snapshot, int rx,
                          int tx) {
  char rx_value[32], tx_value[32];
  printf_sn(rx_value, sizeof(rx_value), "%d", rx);
  printf_sn(tx_value, sizeof(tx_value), "%d", tx);
  char *args[] = {(char *)"/usr/bin/ethtool",
                  (char *)"-C",
                  (char *)snapshot->name,
                  (char *)"rx-usecs",
                  rx_value,
                  (char *)"tx-usecs",
                  tx_value,
                  NULL};
  return ipc_run_process(args[0], args, IPC_SERVICE_TIMEOUT_MS, 1);
}

static int prepare_coalescing_snapshots(void) {
  memset(g_coalesce_snapshots, 0, sizeof(g_coalesce_snapshots));
  int prepared = 0;
  for (int i = 0; i < g_nic_count; i++) {
    if (!valid_nic_name(g_nic_names[i]))
      goto cleanup;
    irq_coalesce_snapshot_t *snapshot = &g_coalesce_snapshots[prepared];
    printf_sn(snapshot->name, sizeof(snapshot->name), "%s", g_nic_names[i]);
    char path[192];
    coalesce_state_path(snapshot->name, path, sizeof(path));
    if (access(path, F_OK) == 0) {
      if (read_coalesce_state(snapshot->name, &snapshot->rx_usecs,
                              &snapshot->tx_usecs) != 0)
        goto cleanup;
    } else {
      if (capture_coalesce_state(snapshot->name, &snapshot->rx_usecs,
                                 &snapshot->tx_usecs) != 0 ||
          write_coalesce_state(snapshot->name, snapshot->rx_usecs,
                               snapshot->tx_usecs) != 0)
        goto cleanup;
      snapshot->created = 1;
    }
    snapshot->valid = 1;
    prepared++;
  }
  return ERR_SUCCESS;

cleanup:
  for (int i = 0; i < prepared; i++) {
    if (!g_coalesce_snapshots[i].created)
      continue;
    char path[192];
    coalesce_state_path(g_coalesce_snapshots[i].name, path, sizeof(path));
    unlink(path);
  }
  memset(g_coalesce_snapshots, 0, sizeof(g_coalesce_snapshots));
  return ERR_IRQ_COALESCE;
}

static int rollback_coalescing_snapshots(void) {
  int result = ERR_SUCCESS;
  for (int i = 0; i < g_nic_count; i++) {
    irq_coalesce_snapshot_t *snapshot = &g_coalesce_snapshots[i];
    if (!snapshot->valid)
      continue;
    if (set_coalescing(snapshot, snapshot->rx_usecs, snapshot->tx_usecs) !=
        ERR_SUCCESS)
      result = ERR_IRQ_COALESCE;
  }
  for (int i = 0; i < g_nic_count; i++) {
    irq_coalesce_snapshot_t *snapshot = &g_coalesce_snapshots[i];
    if (!snapshot->valid || !snapshot->created)
      continue;
    char path[192];
    coalesce_state_path(snapshot->name, path, sizeof(path));
    if (result == ERR_SUCCESS && unlink(path) != 0 && errno != ENOENT)
      result = ERR_IRQ_COALESCE;
  }
  return result;
}

static int enable_coalescing(void) {
  int prepare_rc = prepare_coalescing_snapshots();
  if (prepare_rc != ERR_SUCCESS)
    return prepare_rc;
  for (int i = 0; i < g_nic_count; i++) {
    if (set_coalescing(&g_coalesce_snapshots[i], 0, 0) != ERR_SUCCESS) {
      journal_warn(ERR_IRQ_COALESCE, g_coalesce_snapshots[i].name);
      if (rollback_coalescing_snapshots() != ERR_SUCCESS)
        journal_warn(ERR_IRQ_COALESCE, "rollback incomplete");
      return ERR_IRQ_COALESCE;
    }
  }
  return ERR_SUCCESS;
}

static int restore_coalescing(void) {
  int result = ERR_SUCCESS;
  if (g_nic_count == 0)
    discover_nic_names();
  for (int i = 0; i < g_nic_count; i++) {
    if (!valid_nic_name(g_nic_names[i])) {
      result = ERR_IRQ_COALESCE;
      continue;
    }
    irq_coalesce_snapshot_t snapshot = {0};
    printf_sn(snapshot.name, sizeof(snapshot.name), "%s", g_nic_names[i]);
    char path[192];
    coalesce_state_path(snapshot.name, path, sizeof(path));
    if (access(path, F_OK) != 0)
      continue;
    if (read_coalesce_state(snapshot.name, &snapshot.rx_usecs,
                            &snapshot.tx_usecs) != 0 ||
        set_coalescing(&snapshot, snapshot.rx_usecs, snapshot.tx_usecs) !=
            ERR_SUCCESS) {
      result = ERR_IRQ_COALESCE;
      continue;
    }
    if (unlink(path) != 0 && errno != ENOENT)
      result = ERR_IRQ_COALESCE;
  }
  return result;
}

int irq_init(void) {
  int rc = load_config();
  if (rc != ERR_SUCCESS)
    return rc;

  if (!g_cfg.irq_enable)
    return ERR_SUCCESS;
  if (g_cfg.irq_pinning == 3)
    return ERR_SUCCESS;

  g_cfg.target_core = resolve_target_core();
  if (g_cfg.target_core < 0)
    return ERR_SUCCESS;

  rc = disable_irqbalance();
  if (rc != ERR_SUCCESS)
    return rc;

  memset(&g_gpu_irqs, 0, sizeof(g_gpu_irqs));
  memset(&g_nvme_irqs, 0, sizeof(g_nvme_irqs));
  memset(&g_usb_irqs, 0, sizeof(g_usb_irqs));
  memset(&g_nic_irqs, 0, sizeof(g_nic_irqs));
  memset(&g_audio_irqs, 0, sizeof(g_audio_irqs));

  return ERR_SUCCESS;
}

int irq_mask_parse_bits(const char *list, uint64_t words[4]) {
  if (!words)
    return -1;
  memset(words, 0, sizeof(uint64_t) * 4);
  if (!list || !list[0])
    return 0;
  int count = 0;
  const char *p = list;
  while (*p) {
    while (*p == ' ' || *p == ',' || *p == '\t')
      p++;
    if (!*p)
      break;
    char *end = NULL;
    long lo = strtol(p, &end, 10);
    if (end == p || lo < 0)
      return -1;
    long hi = lo;
    if (*end == '-') {
      p = end + 1;
      hi = strtol(p, &end, 10);
      if (end == p || hi < lo)
        return -1;
    }
    for (long cpu = lo; cpu <= hi && cpu < 256; cpu++) {
      words[(size_t)cpu / 64] |= (1ULL << ((unsigned int)cpu % 64));
      count++;
    }
    p = end;
    if (*p == ',')
      p++;
  }
  return count;
}

static int irq_bits_equal(const uint64_t a[4], const uint64_t b[4]) {
  return memcmp(a, b, sizeof(uint64_t) * 4) == 0;
}

int irq_steer_gpu_mask(const char *cpu_mask) {
  if (!cpu_mask || !cpu_mask[0])
    return ERR_INVALID_ARGS;

  irq_list_t gpu = {0};
  discover_irqs("amdgpu", &gpu);
  if (gpu.count == 0)
    return ERR_SUCCESS;

  int rc = ERR_SUCCESS;
  for (int i = 0; i < gpu.count; i++) {
    if (!verify_msi(gpu.irqs[i]))
      continue;
    int wr = apply_affinity_mask(gpu.irqs[i], cpu_mask);
    if (wr != ERR_SUCCESS)
      rc = wr;
  }
  return rc;
}

int irq_steer_gpu_for_mode(const char *target_mode, int no_irq) {
  char cache_mask[128] = {0};
  char freq_mask[128] = {0};
  int ccd1_start = 0, total_cores = 0;
  if (ccd(cache_mask, &ccd1_start, &total_cores) != ERR_SUCCESS ||
      total_cores <= 0)
    return ERR_SUCCESS;
  (void)ccd_freq_mask(freq_mask, sizeof(freq_mask));

  char full_mask[32];
  printf_sn(full_mask, sizeof(full_mask), "0-%d", total_cores - 1);

  if (no_irq || !target_mode || strcmp(target_mode, "cache") != 0)
    return irq_steer_gpu_mask(full_mask);

  if (!freq_mask[0] || strcmp(freq_mask, cache_mask) == 0)
    return irq_steer_gpu_mask(full_mask);

  return irq_steer_gpu_mask(freq_mask);
}

int irq_gpu_audit(char *steering_out, size_t steering_sz,
                  int *irqbalance_active_out) {
  if (irqbalance_active_out) {
    serviceCONFLICTS conflicts = {0};
    status_detect_conflicts(&conflicts);
    *irqbalance_active_out = conflicts.irqbalance_active;
  }
  if (!steering_out || steering_sz == 0)
    return ERR_SUCCESS;

  irq_list_t gpu = {0};
  discover_irqs("amdgpu", &gpu);
  if (gpu.count == 0) {
    printf_sn(steering_out, steering_sz, "NO GPU IRQS");
    return ERR_SUCCESS;
  }

  char cache_mask[128] = {0};
  char freq_mask[128] = {0};
  int ccd1_start = 0, total_cores = 0;
  if (ccd(cache_mask, &ccd1_start, &total_cores) != ERR_SUCCESS ||
      total_cores <= 0) {
    printf_sn(steering_out, steering_sz, "UNAVAILABLE");
    return ERR_SUCCESS;
  }
  (void)ccd_freq_mask(freq_mask, sizeof(freq_mask));

  char full_mask[32];
  printf_sn(full_mask, sizeof(full_mask), "0-%d", total_cores - 1);

  uint64_t cache_bits[4], freq_bits[4], full_bits[4];
  int has_cache = irq_mask_parse_bits(cache_mask, cache_bits) > 0;
  int has_freq = irq_mask_parse_bits(freq_mask, freq_bits) > 0;
  int has_full = irq_mask_parse_bits(full_mask, full_bits) > 0;

  int all_full = has_full;
  int all_freq = has_freq;
  int all_cache = has_cache;
  int seen = 0;

  for (int i = 0; i < gpu.count; i++) {
    char path[256], mask[64] = {0};
    printf_sn(path, sizeof(path), "/proc/irq/%d/smp_affinity_list",
              gpu.irqs[i]);
    if (read_file_line(path, mask, sizeof(mask)) != 0 || !mask[0])
      continue;
    uint64_t cur_bits[4];
    if (irq_mask_parse_bits(mask, cur_bits) <= 0)
      continue;
    seen++;
    if (!irq_bits_equal(cur_bits, full_bits))
      all_full = 0;
    if (!irq_bits_equal(cur_bits, freq_bits))
      all_freq = 0;
    if (!irq_bits_equal(cur_bits, cache_bits))
      all_cache = 0;
  }

  if (seen == 0)
    printf_sn(steering_out, steering_sz, "NO GPU IRQS");
  else if (all_full)
    printf_sn(steering_out, steering_sz, "FULL MASK");
  else if (all_freq && !all_cache)
    printf_sn(steering_out, steering_sz, "FREQUENCY CCD");
  else if (all_cache && !all_freq)
    printf_sn(steering_out, steering_sz, "CACHE CCD");
  else
    printf_sn(steering_out, steering_sz, "CUSTOM / MIXED");
  return ERR_SUCCESS;
}

int irq_bind_gpu(void) {
  if (!g_cfg.irq_enable || g_cfg.irq_pinning == 3)
    return ERR_SUCCESS;
  if (!g_cfg.irq_gpu)
    return ERR_SUCCESS;

  discover_irqs("amdgpu", &g_gpu_irqs);

  if (g_gpu_irqs.count == 0) {
    journal_warn(ERR_IRQ_DISCOVER, "AMD GPU");
    return ERR_SUCCESS; /* Non-fatal */
  }

  irq_list_t verified = {.count = 0};
  for (int i = 0; i < g_gpu_irqs.count; i++) {
    if (verify_msi(g_gpu_irqs.irqs[i])) {
      verified.irqs[verified.count++] = g_gpu_irqs.irqs[i];
    } else {
      journal_warn(ERR_IRQ_NO_MSI, "GPU IRQ (legacy APIC pin)");
    }
  }
  g_gpu_irqs = verified;

  /* When IRQ_PINNING == 0 (Auto), steer AMD GPU IRQs across the full
   * frequency CCD mask away from the 3D V-Cache CCD. */
  if (g_cfg.irq_pinning == 0) {
    char freq_mask[128] = {0};
    if (ccd_freq_mask(freq_mask, sizeof(freq_mask)) == ERR_SUCCESS &&
        freq_mask[0]) {
      for (int i = 0; i < g_gpu_irqs.count; i++) {
        int rc = apply_affinity_mask(g_gpu_irqs.irqs[i], freq_mask);
        if (rc != ERR_SUCCESS)
          return rc;
      }
      return ERR_SUCCESS;
    }
  }

  return apply_list(&g_gpu_irqs, g_cfg.target_core);
}

int irq_bind_peripherals(void) {
  if (!g_cfg.irq_enable || g_cfg.irq_pinning == 3)
    return ERR_SUCCESS;

  if (g_cfg.irq_nvme) {
    discover_irqs("nvme", &g_nvme_irqs);
    if (g_nvme_irqs.count > 0 &&
        apply_list(&g_nvme_irqs, g_cfg.target_core) != ERR_SUCCESS)
      return ERR_IRQ_BIND;
  }

  if (g_cfg.irq_usb) {
    discover_irqs("xhci_hcd", &g_usb_irqs);
    if (g_usb_irqs.count > 0 &&
        apply_list(&g_usb_irqs, g_cfg.target_core) != ERR_SUCCESS)
      return ERR_IRQ_BIND;
  }

  if (g_cfg.irq_nic) {
    discover_irqs("eth", &g_nic_irqs);
    if (g_nic_irqs.count == 0)
      discover_irqs("enp", &g_nic_irqs);
    if (g_nic_irqs.count > 0) {
      if (apply_list(&g_nic_irqs, g_cfg.target_core) != ERR_SUCCESS)
        return ERR_IRQ_BIND;
      if (g_cfg.irq_coalesce) {
        discover_nic_names();
        if (enable_coalescing() != ERR_SUCCESS)
          return ERR_IRQ_COALESCE;
      }
    }
  }

  if (g_cfg.irq_audio) {
    discover_irqs("snd_hda", &g_audio_irqs);
    if (g_audio_irqs.count == 0)
      discover_irqs("snd-hda", &g_audio_irqs);
    if (g_audio_irqs.count > 0 &&
        apply_list(&g_audio_irqs, g_cfg.target_core) != ERR_SUCCESS)
      return ERR_IRQ_BIND;
  }

  return ERR_SUCCESS;
}

static int irq_reload_udev(void) {
  char *reload_args[] = {(char *)"/usr/bin/udevadm", (char *)"control",
                         (char *)"--reload-rules", NULL};
  return ipc_run_process(reload_args[0], reload_args, IPC_SERVICE_TIMEOUT_MS,
                         1);
}

static int copy_file_exact(const char *src, const char *dst) {
  int in_fd = open(src, O_RDONLY);
  if (in_fd < 0)
    return -1;
  int out_fd = open(dst, O_WRONLY | O_CREAT | O_EXCL, 0644);
  if (out_fd < 0) {
    close(in_fd);
    return -1;
  }

  char buf[4096];
  int result = 0;
  for (;;) {
    ssize_t n = read(in_fd, buf, sizeof(buf));
    if (n > 0) {
      if (write_all_fd(out_fd, buf, (size_t)n) != 0) {
        result = -1;
        break;
      }
      continue;
    }
    if (n < 0 && errno == EINTR)
      continue;
    if (n < 0)
      result = -1;
    break;
  }
  if (close(out_fd) != 0)
    result = -1;
  if (close(in_fd) != 0)
    result = -1;
  if (result != 0)
    unlink(dst);
  return result;
}

static int irq_restore_udev_backup(const char *backup, int had_previous) {
  if (had_previous) {
    if (rename(backup, IRQ_UDEV_RULES) != 0)
      return ERR_IRQ_UDEV;
  } else if (unlink(IRQ_UDEV_RULES) != 0 && errno != ENOENT) {
    return ERR_IRQ_UDEV;
  }
  return irq_reload_udev() == ERR_SUCCESS ? ERR_SUCCESS : ERR_IRQ_UDEV;
}

int irq_gen_udev(void) {
  if (!g_cfg.irq_enable || g_cfg.irq_pinning == 3)
    return ERR_SUCCESS;

  char temporary[160], backup[160];
  printf_sn(temporary, sizeof(temporary), IRQ_UDEV_RULES ".new.%d",
            (int)getpid());
  printf_sn(backup, sizeof(backup), IRQ_UDEV_RULES ".bak.%d", (int)getpid());
  int fd = open(temporary, O_WRONLY | O_CREAT | O_EXCL, 0644);
  if (fd < 0) {
    journal_error(ERR_IRQ_UDEV, "temporary rule creation failed");
    return ERR_IRQ_UDEV;
  }

  const char header[] =
      "# X3D Toggle IRQ Affinity Rules (auto-generated)\n"
      "# Re-asserts IRQ affinity on device add/reset events\n\n";
  int write_rc = write_all_fd(fd, header, strlen(header));
  char rule[256];

  if (write_rc == 0 && g_cfg.irq_gpu) {
    int len =
        printf_sn(rule, sizeof(rule),
                  "ACTION==\"add\", SUBSYSTEM==\"pci\", "
                  "DRIVER==\"amdgpu\", ENV{SYSTEMD_IN_INITRD}!=\"1\", "
                  "RUN+=\"/usr/bin/x3d-toggle irq-bind\"\n");
    write_rc = write_all_fd(fd, rule, (size_t)len);
  }
  if (write_rc == 0 && g_cfg.irq_nvme) {
    int len = printf_sn(rule, sizeof(rule),
                        "ACTION==\"add\", SUBSYSTEM==\"pci\", "
                        "DRIVER==\"nvme\", ENV{SYSTEMD_IN_INITRD}!=\"1\", "
                        "RUN+=\"/usr/bin/x3d-toggle irq-bind\"\n");
    write_rc = write_all_fd(fd, rule, (size_t)len);
  }
  if (write_rc == 0 && g_cfg.irq_usb) {
    int len = printf_sn(rule, sizeof(rule),
                        "ACTION==\"add\", SUBSYSTEM==\"pci\", "
                        "DRIVER==\"xhci_hcd\", ENV{SYSTEMD_IN_INITRD}!=\"1\", "
                        "RUN+=\"/usr/bin/x3d-toggle irq-bind\"\n");
    write_rc = write_all_fd(fd, rule, (size_t)len);
  }
  if (close(fd) != 0)
    write_rc = -1;
  if (write_rc != 0) {
    unlink(temporary);
    journal_error(ERR_IRQ_UDEV, "temporary rule write failed");
    return ERR_IRQ_UDEV;
  }

  int had_previous = file_exists(IRQ_UDEV_RULES);
  if (had_previous && copy_file_exact(IRQ_UDEV_RULES, backup) != 0) {
    unlink(temporary);
    journal_error(ERR_IRQ_UDEV, "existing rule backup failed");
    return ERR_IRQ_UDEV;
  }
  if (rename(temporary, IRQ_UDEV_RULES) != 0) {
    unlink(temporary);
    unlink(backup);
    journal_error(ERR_IRQ_UDEV, "atomic rule replacement failed");
    return ERR_IRQ_UDEV;
  }

  if (irq_reload_udev() != ERR_SUCCESS) {
    int restore_rc = irq_restore_udev_backup(backup, had_previous);
    if (restore_rc != ERR_SUCCESS)
      journal_error(ERR_IRQ_UDEV, "rule rollback failed");
    return ERR_IRQ_UDEV;
  }
  if (had_previous && unlink(backup) != 0)
    journal_warn(ERR_IRQ_UDEV, "backup cleanup failed");
  return ERR_SUCCESS;
}

static int irq_remove_udev_rules(void) {
  if (!file_exists(IRQ_UDEV_RULES))
    return ERR_SUCCESS;
  char backup[160];
  printf_sn(backup, sizeof(backup), IRQ_UDEV_RULES ".remove.%d",
            (int)getpid());
  if (copy_file_exact(IRQ_UDEV_RULES, backup) != 0 ||
      unlink(IRQ_UDEV_RULES) != 0)
  {
    unlink(backup);
    return ERR_IRQ_UDEV;
  }
  if (irq_reload_udev() != ERR_SUCCESS) {
    int restore_file = rename(backup, IRQ_UDEV_RULES);
    int restore_reload = restore_file == 0 ? irq_reload_udev() : ERR_IRQ_UDEV;
    if (restore_reload != ERR_SUCCESS)
      journal_error(ERR_IRQ_UDEV, "rule removal rollback failed");
    return ERR_IRQ_UDEV;
  }
  (void)unlink(backup);
  return ERR_SUCCESS;
}

static int irq_restore_live(void) {
  if (g_gpu_irqs.count == 0)
    discover_irqs("amdgpu", &g_gpu_irqs);
  if (g_nvme_irqs.count == 0)
    discover_irqs("nvme", &g_nvme_irqs);
  if (g_usb_irqs.count == 0)
    discover_irqs("xhci_hcd", &g_usb_irqs);
  if (g_nic_irqs.count == 0) {
    discover_irqs("enp", &g_nic_irqs);
    if (g_nic_irqs.count == 0)
      discover_irqs("eth", &g_nic_irqs);
  }
  if (g_audio_irqs.count == 0) {
    discover_irqs("snd_hda", &g_audio_irqs);
    if (g_audio_irqs.count == 0)
      discover_irqs("snd-hda", &g_audio_irqs);
  }
  if (g_nic_count == 0)
    discover_nic_names();

  int result = ERR_SUCCESS;
  const irq_list_t *const lists[] = {&g_gpu_irqs, &g_nvme_irqs, &g_usb_irqs,
                                     &g_nic_irqs, &g_audio_irqs};
  for (int l = 0; l < 5; l++) {
    for (int i = 0; i < lists[l]->count; i++) {
      if (restore_affinity(lists[l]->irqs[i]) != ERR_SUCCESS)
        result = ERR_IRQ_TEARDOWN;
    }
  }

  if (restore_coalescing() != ERR_SUCCESS)
    result = ERR_IRQ_COALESCE;
  if (restore_irqbalance() != ERR_SUCCESS)
    result = ERR_IRQ_BALANCER;
  return result;
}

int irq_teardown(void) {
  int rule_rc = irq_remove_udev_rules();
  if (rule_rc != ERR_SUCCESS)
    return rule_rc;
  int live_rc = irq_restore_live();
  if (live_rc == ERR_SUCCESS)
    return ERR_SUCCESS;

  int rollback_rc = irq_init();
  if (rollback_rc == ERR_SUCCESS)
    rollback_rc = irq_bind_gpu();
  if (rollback_rc == ERR_SUCCESS)
    rollback_rc = irq_bind_peripherals();
  if (rollback_rc == ERR_SUCCESS)
    rollback_rc = irq_gen_udev();
  if (rollback_rc != ERR_SUCCESS)
    journal_error(ERR_IRQ_TEARDOWN, -1);
  return live_rc;
}

int irq_status(void) {
  load_config();
  if (g_gpu_irqs.count == 0)
    discover_irqs("amdgpu", &g_gpu_irqs);
  if (g_nvme_irqs.count == 0)
    discover_irqs("nvme", &g_nvme_irqs);
  if (g_usb_irqs.count == 0)
    discover_irqs("xhci_hcd", &g_usb_irqs);
  if (g_nic_irqs.count == 0) {
    discover_irqs("eth", &g_nic_irqs);
    if (g_nic_irqs.count == 0)
      discover_irqs("enp", &g_nic_irqs);
  }
  if (g_audio_irqs.count == 0) {
    discover_irqs("snd_hda", &g_audio_irqs);
    if (g_audio_irqs.count == 0)
      discover_irqs("snd-hda", &g_audio_irqs);
  }

  const char header[] = "\n  IRQ Affinity Status\n"
                        "  ─────────────────────────────────────────\n";
  write(FILENO_STDOUT, header, strlen(header));

  int msix = count_msix_vectors();
  char msix_line[128];
  int len = printf_sn(msix_line, sizeof(msix_line),
                      "  GPU MSI-X Vectors: %d\n\n", msix);
  write(FILENO_STDOUT, msix_line, len);

  const irq_list_t *const lists[] = {&g_gpu_irqs, &g_nvme_irqs, &g_usb_irqs,
                                     &g_nic_irqs, &g_audio_irqs};
  const char *labels[] = {"GPU", "NVMe", "USB/xHCI", "NIC", "Audio"};

  for (int l = 0; l < 5; l++) {
    if (lists[l]->count == 0)
      continue;
    char label_line[128];
    len = printf_sn(label_line, sizeof(label_line), "  [%s] %d vectors\n",
                    labels[l], lists[l]->count);
    write(FILENO_STDOUT, label_line, len);

    for (int i = 0; i < lists[l]->count; i++) {
      char path[256], mask[64] = {0};
      printf_sn(path, sizeof(path), "/proc/irq/%d/smp_affinity_list",
                lists[l]->irqs[i]);
      read_file_line(path, mask, sizeof(mask));
      char line[128];
      len = printf_sn(line, sizeof(line), "    IRQ %3d → Core(s): %s\n",
                      lists[l]->irqs[i], mask[0] ? mask : "N/A");
      write(FILENO_STDOUT, line, len);
    }
  }

  char steering[64] = {0};
  int irqbal_active = 0;
  irq_gpu_audit(steering, sizeof(steering), &irqbal_active);
  char bal_line[160];
  len = printf_sn(bal_line, sizeof(bal_line),
                  "\n  GPU IRQ Steering: %s\n  IRQ Balance:      %s\n",
                  steering[0] ? steering : "UNAVAILABLE",
                  irqbal_active
                      ? "ACTIVE (May Override Steering)"
                      : (file_exists(IRQ_BALANCER_STATE)
                             ? "INACTIVE (Disabled by X3D Toggle)"
                             : "INACTIVE"));
  write(FILENO_STDOUT, bal_line, len);

  return ERR_SUCCESS;
}

static void format_first_irq_binding(const irq_list_t *list, int ccd1_start,
                                     char *out, size_t out_sz) {
  printf_sn(out, out_sz, "Unbound");
  if (!list || list->count <= 0)
    return;
  for (int i = 0; i < list->count; i++) {
    char path[128], mask[64] = {0};
    printf_sn(path, sizeof(path), "/proc/irq/%d/smp_affinity_list",
              list->irqs[i]);
    if (read_file_line(path, mask, sizeof(mask)) == 0 && mask[0]) {
      int first_cpu = atoi(mask);
      const char *ccd_lbl =
          (ccd1_start > 0 && first_cpu >= ccd1_start) ? "CCD1" : "CCD0";
      printf_sn(out, out_sz, "Core %s (%s)", mask, ccd_lbl);
      return;
    }
  }
}

int irq_format_summary(char *buf, size_t buf_sz) {
  if (!buf || buf_sz == 0)
    return ERR_INVALID_ARGS;

  load_config();
  irq_list_t gpu = {0}, nvme = {0}, usb = {0}, nic = {0}, audio = {0};
  discover_irqs("amdgpu", &gpu);
  discover_irqs("nvme", &nvme);
  discover_irqs("xhci_hcd", &usb);
  discover_irqs("enp", &nic);
  if (nic.count == 0)
    discover_irqs("eth", &nic);
  discover_irqs("snd_hda", &audio);
  if (audio.count == 0)
    discover_irqs("snd-hda", &audio);

  char ccd_mask[64] = {0};
  int ccd1_start = 0, total_cores = 0;
  ccd(ccd_mask, &ccd1_start, &total_cores);

  char s_gpu[48], s_nvme[48], s_usb[48], s_nic[48], s_aud[48];
  format_first_irq_binding(&gpu, ccd1_start, s_gpu, sizeof(s_gpu));
  format_first_irq_binding(&nvme, ccd1_start, s_nvme, sizeof(s_nvme));
  format_first_irq_binding(&usb, ccd1_start, s_usb, sizeof(s_usb));
  format_first_irq_binding(&nic, ccd1_start, s_nic, sizeof(s_nic));
  format_first_irq_binding(&audio, ccd1_start, s_aud, sizeof(s_aud));

  char gpu_steer[48] = "UNKNOWN";
  int irqbal_active = 0;
  (void)irq_gpu_audit(gpu_steer, sizeof(gpu_steer), &irqbal_active);

  printf_sn(buf, buf_sz,
            "EN=%d|GPU=%s|NVME=%s|USB=%s|NIC=%s|AUDIO=%s|STEER=%s|IRQBAL=%s",
            g_cfg.irq_enable ? 1 : 0, s_gpu, s_nvme, s_usb, s_nic, s_aud,
            gpu_steer, irqbal_active ? "ACTIVE" : "INACTIVE");
  return ERR_SUCCESS;
}

static int irq_monotonic_ms(long long *out) {
  struct timespec now;
  if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    return -1;
  *out = (long long)now.tv_sec * 1000LL + (long long)now.tv_nsec / 1000000LL;
  return 0;
}

static void taskset_matching_processes(const char *comm, const char *mask,
                                       long long deadline_ms) {
  if (!comm || !comm[0] || !mask || !mask[0])
    return;
  int proc_fd = open("/proc", O_RDONLY);
  if (proc_fd < 0)
    return;

  char entries[4096];
  int nread;
  while ((nread = getdents64(proc_fd, (struct linux_dirent64 *)entries,
                             sizeof(entries))) > 0) {
    for (int offset = 0; offset < nread;) {
      struct linux_dirent64 *entry =
          (struct linux_dirent64 *)(entries + offset);
      int numeric = entry->d_name[0] != '\0';
      for (const char *p = entry->d_name; *p; p++) {
        if (*p < '0' || *p > '9') {
          numeric = 0;
          break;
        }
      }
      if (numeric) {
        long long now_ms = 0;
        if (irq_monotonic_ms(&now_ms) != 0 || now_ms >= deadline_ms) {
          close(proc_fd);
          return;
        }
        char comm_path[128], current[64] = {0};
        printf_sn(comm_path, sizeof(comm_path), "/proc/%s/comm", entry->d_name);
        if (read_file_line(comm_path, current, sizeof(current)) == 0 &&
            strcmp(current, comm) == 0) {
          char *args[] = {(char *)"/usr/bin/taskset", (char *)"-pc",
                          (char *)mask, entry->d_name, NULL};
          int timeout_ms = (int)(deadline_ms - now_ms);
          if (timeout_ms > 250)
            timeout_ms = 250;
          (void)ipc_run_process(args[0], args, timeout_ms, 1);
        }
      }
      offset += entry->d_reclen;
    }
  }
  close(proc_fd);
}

int irq_watch_tick(void) {
  if (load_config() != ERR_SUCCESS)
    return ERR_CONF;
  if (!g_cfg.irq_enable || g_cfg.irq_pinning == 3 || !g_cfg.irq_watch)
    return ERR_SUCCESS;

  g_cfg.target_core = resolve_target_core();
  if (g_cfg.target_core < 0)
    return ERR_SUCCESS;
  int core = g_cfg.target_core;
  char expected[16];
  printf_sn(expected, sizeof(expected), "%d", core);

  char full_mask_str[32];
  int ccd1_start = 0, total_cores = 0;
  char mask_tmp[64] = {0};
  ccd(mask_tmp, &ccd1_start, &total_cores);
  if (total_cores > 0) {
    printf_sn(full_mask_str, sizeof(full_mask_str), "0-%d", total_cores - 1);
  } else {
    printf_sn(full_mask_str, sizeof(full_mask_str), "0");
  }

  g_gpu_irqs.count = 0;
  g_nvme_irqs.count = 0;
  g_usb_irqs.count = 0;
  g_nic_irqs.count = 0;
  g_audio_irqs.count = 0;
  if (g_cfg.irq_gpu) {
    discover_irqs("amdgpu", &g_gpu_irqs);
  }
  if (g_cfg.irq_nvme)
    discover_irqs("nvme", &g_nvme_irqs);
  if (g_cfg.irq_usb)
    discover_irqs("xhci_hcd", &g_usb_irqs);
  if (g_cfg.irq_nic) {
    discover_irqs("enp", &g_nic_irqs);
    if (g_nic_irqs.count == 0)
      discover_irqs("eth", &g_nic_irqs);
  }
  if (g_cfg.irq_audio) {
    discover_irqs("snd_hda", &g_audio_irqs);
    if (g_audio_irqs.count == 0)
      discover_irqs("snd-hda", &g_audio_irqs);
  }

  int result = ERR_SUCCESS;
  const irq_list_t *const lists[] = {&g_gpu_irqs, &g_nvme_irqs, &g_usb_irqs,
                                     &g_nic_irqs, &g_audio_irqs};
  for (int l = 0; l < 5; l++) {
    for (int i = 0; i < lists[l]->count; i++) {
      char path[256], current[64] = {0};
      printf_sn(path, sizeof(path), "/proc/irq/%d/smp_affinity_list",
                lists[l]->irqs[i]);
      if (read_file_line(path, current, sizeof(current)) != 0)
        continue;
      if (strcmp(current, expected) != 0) {
        if (apply_affinity(lists[l]->irqs[i], core) != ERR_SUCCESS)
          result = ERR_IRQ_WATCH;
        else
          journal_debug("IRQ Watch: Re-asserted IRQ %d to core %d",
                        lists[l]->irqs[i], core);
      }
    }
  }

  if (g_cfg.thread_control) {
    long long deadline_ms = 0;
    if (irq_monotonic_ms(&deadline_ms) == 0)
      deadline_ms += 1000LL;
    const char *ex = g_cfg.thread_exempt;
    char token[64];

    while (ex && *ex) {
      int j = 0;
      while (j < 63 && *ex && *ex != ',' && *ex != ' ') {
        token[j++] = *ex++;
      }
      token[j] = '\0';
      if (*ex == ',' || *ex == ' ')
        ex++;

      if (token[0] && deadline_ms > 0)
        taskset_matching_processes(token, full_mask_str, deadline_ms);
    }
  }
  return result;
}

int irq_watch(void) {
  journal_file("INF", "IRQ Watch", "Watch mode started");
  while (1) {
    int rc = irq_watch_tick();
    if (rc != ERR_SUCCESS && rc != ERR_CONF)
      journal_warn(rc, "watch pass failed");
    struct timespec ts = {.tv_sec = 5, .tv_nsec = 0};
    nanosleep(&ts, NULL);
  }
}

static int irq_rollback_bind(void) { return irq_restore_live(); }

int cli_irq_bind(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
#ifdef CLI_BUILD
  return socket_send("IRQ_BIND", NULL, 0);
#endif
  int rc = irq_init();
  if (rc != ERR_SUCCESS) {
    (void)restore_irqbalance();
    return rc;
  }
  rc = irq_bind_gpu();
  if (rc != ERR_SUCCESS) {
    (void)irq_rollback_bind();
    return rc;
  }
  rc = irq_bind_peripherals();
  if (rc != ERR_SUCCESS) {
    (void)irq_rollback_bind();
    return rc;
  }
  if (access("/etc/udev/rules.d", W_OK) == 0) {
    rc = irq_gen_udev();
    if (rc != ERR_SUCCESS) {
      (void)irq_rollback_bind();
      return rc;
    }
    return ERR_SUCCESS;
  }
  (void)irq_rollback_bind();
  return ERR_IRQ_UDEV;
}

int cli_irq_reset(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
#ifdef CLI_BUILD
  return socket_send("IRQ_RESET", NULL, 0);
#endif
  load_config();
  return irq_teardown();
}

int cli_irq_status(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
#ifdef CLI_BUILD
  char response[512] = {0};
  int rc = socket_send("IRQ_STATUS", response, sizeof(response));
  if (rc == ERR_SUCCESS)
    printf_string("%s", response);
  return rc;
#else
  return irq_status();
#endif
}

int cli_irq_udev(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
#ifdef CLI_BUILD
  return socket_send("IRQ_UDEV", NULL, 0);
#else
  int rc = load_config();
  if (rc != ERR_SUCCESS)
    return rc;
  return irq_gen_udev();
#endif
}

int cli_irq_watch(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
#ifdef CLI_BUILD
  return socket_send("SET_CONFIG IRQ_WATCH 1", NULL, 0);
#else
  int rc = irq_init();
  if (rc != ERR_SUCCESS)
    return rc;
  return irq_watch();
#endif
}

/* end of IRQ.C */