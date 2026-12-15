/* Configuration/Ruleset Management for the X3D Toggle Project
 * `config.c` - Backend Consolidation
 * Handles both the CLI handlers and the backend implementation for
 * configuration loading, updating, and logic-generation.
 */

#ifndef USR_LIBS
#define USR_LIBS "/usr/lib/x3d-toggle"
#endif

#ifndef DIR_BIN
#define DIR_BIN "/etc/x3d-toggle.d"
#endif

#include "config.h"
#include "aod.h"
#include "cli.h"
#include "error.h"
#include "games.h"
#include "ipc.h"
#include "libc.h"
#include "xui.h"

DaemonConfig cfg;

void config_probe_capabilities(DaemonConfig *cfg);

static int config_write(int argc, char *argv[], const char *ipc_command,
                        const char *config_key, const char *config_value,
                        const char *user_message) {
  (void)argc;
  (void)argv;
  (void)config_key;
  (void)config_value;
  int ipc_res = socket_send(ipc_command, NULL, 0);
  if (ipc_res == 0) {
    printf_string("✅ %s (Active daemon synced)", user_message);
    return 0;
  }

  journal_error(ERR_IPC, ipc_res);
  return ipc_res;
}

int cli_config_interval(int argc, char *argv[]) {
  if (argc < 3)
    return 1;
  char payload[128], message[128];
  printf_sn(payload, 128, "SET_CONFIG POLLING_INTERVAL %s", argv[2]);
  printf_sn(message, 128, "Polling interval set to %s ms.", argv[2]);
  return config_write(argc, argv, payload, "POLLING_INTERVAL", argv[2],
                      message);
}

int cli_config_threshold(int argc, char *argv[]) {
  if (argc < 3)
    return 1;
  char payload[128], message[128];
  printf_sn(payload, 128, "SET_CONFIG LOAD_THRESHOLD %s", argv[2]);
  printf_sn(message, 128, "Compute load threshold set to %s%%.", argv[2]);
  return config_write(argc, argv, payload, "LOAD_THRESHOLD", argv[2], message);
}

int cli_config_fallback(int argc, char *argv[]) {
  if (argc < 3)
    return 1;
  char payload[128], message[128];
  printf_sn(payload, 128, "SET_CONFIG FALLBACK_PROFILE %s", argv[2]);
  printf_sn(message, 128, "Fallback baseline profile set to '%s'.", argv[2]);
  return config_write(argc, argv, payload, "FALLBACK_PROFILE", argv[2],
                      message);
}

int cli_config_detection(int argc, char *argv[]) {
  if (argc < 3)
    return 1;
  char payload[128], message[128];
  printf_sn(payload, 128, "SET_CONFIG DETECTION_LEVEL %s", argv[2]);
  printf_sn(message, 128, "Detection mode shifted to '%s'.", argv[2]);
  return config_write(argc, argv, payload, "DETECTION_LEVEL", argv[2], message);
}

int cli_config_polling(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  return config_write(argc, argv, "DETECTION_SET 0", NULL, NULL,
                      "Detection mode shifted to Polling Heuristics.");
}

int cli_config_ebpf(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  return config_write(
      argc, argv, "DETECTION_SET 1", NULL, NULL,
      "Detection mode shifted to eBPF Zero-latency.");
}

int cli_config_server(int argc, char *argv[]) {
  if (argc < 3)
    return 1;
  char payload[256], message[256];
  char ip[128] = "";
  char port[32] = "";

  const char *colon = strchr(argv[2], ':');
  if (colon) {
    size_t ip_len = colon - argv[2];
    if (ip_len >= sizeof(ip))
      ip_len = sizeof(ip) - 1;
    memcpy(ip, argv[2], ip_len);
    ip[ip_len] = '\0';
    strncpy(port, colon + 1, sizeof(port) - 1);
  } else {
    strncpy(ip, argv[2], sizeof(ip) - 1);
    if (argc >= 4) {
      strncpy(port, argv[3], sizeof(port) - 1);
    }
  }

  printf_sn(payload, sizeof(payload), "SET_CONFIG SERVER_ADDRESS %s", ip);
  printf_sn(message, sizeof(message), "Dashboard server IP set to %s.", ip);
  int rc =
      config_write(argc, argv, payload, "SERVER_ADDRESS", ip, message);
  if (rc != ERR_SUCCESS)
    return rc;

  if (port[0]) {
    printf_sn(payload, sizeof(payload), "SET_CONFIG SERVER_PORT %s", port);
    printf_sn(message, sizeof(message), "Dashboard server port set to %s.",
              port);
    return config_write(argc, argv, payload, "SERVER_PORT", port, message);
  }

  return ERR_SUCCESS;
}

int cli_config_add(int argc, char *argv[]) {
  if (argc < 3) {
    return 1;
  }
  char payload[256], message[256];
  printf_sn(payload, 256, "GAME_ADD %s", argv[2]);
  printf_sn(message, 256, "Process '%s' appended to trigger list.", argv[2]);
  return config_write(argc, argv, payload, NULL, NULL, message);
}

int cli_config_remove(int argc, char *argv[]) {
  if (argc < 3) {
    return 1;
  }
  char payload[256], message[256];
  printf_sn(payload, 256, "GAME_REMOVE %s", argv[2]);
  printf_sn(message, 256, "Process '%s' stripped from trigger list.", argv[2]);
  return config_write(argc, argv, payload, NULL, NULL, message);
}

int cli_config_list(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  char response[2048] = {0};

  if (socket_send("GAMES_LIST", response, sizeof(response)) == ERR_SUCCESS) {
    printf_string("--- Active Daemon Trigger List ---");
    printf_string("%s", response);
    return ERR_SUCCESS;
  }

  int fd = open(CONFIG_PATH, O_RDONLY);
  if (fd < 0) {
    journal_error(ERR_LOST, CONFIG_PATH);
    return ERR_LOST;
  }

  printf_string("--- Saved Trigger List (Daemon Offline) ---");
  char buf[4096];
  ssize_t n = read(fd, buf, sizeof(buf) - 1);
  if (n > 0) {
    buf[n] = '\0';
    char *line = buf;
    char *next;
    while (line && *line) {
      next = strchr(line, '\n');
      if (next)
        *next = '\0';
      printf_string(" - %s", line);
      if (next)
        line = next + 1;
      else
        break;
    }
  }
  close(fd);
  return ERR_SUCCESS;
}

int cli_config_profile(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  journal_error(ERR_UNSUPPORTED, "named profiles");
  return ERR_UNSUPPORTED;
}

int cli_config_sync(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  if (socket_send("CONFIG_SYNC", NULL, 0) == ERR_SUCCESS) {
    journal_info(GAME_SYNCED, "Runtime configuration flushed to disk.");
    return ERR_SUCCESS;
  }
  journal_error(ERR_IPC, -1);
  return ERR_IPC;
}

int cli_config_generate(int argc, char *argv[]) {
  const char *settings_src = (argc > 2) ? argv[2] : "config/settings.conf";
  const char *games_src = (argc > 3) ? argv[3] : "config/games.conf";
  const char *dest = (argc > 4) ? argv[4] : CONFIG_PATH;

  printf_string("🛠️ Generating X3D Toggle Configuration based on defaults...");
  int res = config_generate(settings_src, games_src, dest);
  if (res == ERR_SUCCESS) {
    printf_string("✅ Configuration successfully assembled at %s", dest);
  } else {
    journal_error(res, dest);
  }
  return res;
}

void config_load(DaemonConfig *cfg) {
  memset(cfg, 0, sizeof(*cfg));
  config_probe_capabilities(cfg);
  cfg->polling_interval = CONFIG_POLLING_INTERVAL;
  cfg->refresh_interval = CONFIG_REFRESH_INTERVAL;
  cfg->dev_enable = CONFIG_DEV_ENABLE;
  cfg->affinity_level = CONFIG_AFFINITY_LEVEL;
  printf_sn(cfg->affinity_mask, 63, "%s", CONFIG_AFFINITY_MASK);
  printf_sn(cfg->affinity_freq_mask, 63, "%s", CONFIG_AFFINITY_FREQ_MASK);

  cfg->load_threshold = CONFIG_LOAD_THRESHOLD;
  cfg->detection_level = CONFIG_DETECTION_LEVEL;
  cfg->ebpf_enable = CONFIG_EBPF_ENABLE;
  cfg->debug_enable = CONFIG_DEBUG_ENABLE;
  printf_sn(cfg->daemon_state, 31, "default");
  printf_sn(cfg->fallback_profile, 63, "%s", CONFIG_FALLBACK_PROFILE);
  cfg->server_enabled = CONFIG_SERVER_ENABLED;
  printf_sn(cfg->server_address, 127, "%s", CONFIG_SERVER_ADDRESS);
  cfg->server_port = CONFIG_SERVER_PORT;
  printf_sn(cfg->server_ssh, 31, "%s", CONFIG_SERVER_SSH);

  /* Baseline defaults for Advanced, Networking, IRQ, and Journal */
  cfg->sched_bore = 1;
  cfg->sched_bit_shift = 24;
  cfg->sched_burst_fork = 2;
  cfg->sched_slice_us = 3000;
  cfg->vm_max_map = 2147483642;
  cfg->split_lock_detect = 0;
  cfg->nmi_watchdog = 0;
  printf_sn(cfg->thp_mode, 15, "madvise");
  printf_sn(cfg->net_qdisc, 31, "fq_codel");
  cfg->net_fastopen = 3;
  cfg->net_rp_filter = 1;
  cfg->net_source_route = 0;
  cfg->irq_enable = 1;
  cfg->irq_gpu = 1;
  cfg->irq_nvme = 1;
  cfg->irq_usb = 1;
  cfg->irq_nic = 1;
  cfg->irq_audio = 1;
  cfg->irq_coalesce = 0;
  cfg->irq_watch = 0;
  cfg->journal_keep = 7;
  cfg->journal_max_mb = 10;

  printf_sn(cfg->lint_clang_diagnostic, 15, "enabled");
  printf_sn(cfg->lint_clang_bugprone, 15, "enabled");
  printf_sn(cfg->lint_clang_modernize, 15, "enabled");
  printf_sn(cfg->lint_clang_readability, 15, "enabled");
  printf_sn(cfg->lint_clang_performance, 15, "enabled");
  printf_sn(cfg->lint_clang_portability, 15, "enabled");
  printf_sn(cfg->lint_clang_analyzer, 15, "enabled");
  printf_sn(cfg->lint_cppcheck_all, 15, "enabled");
  printf_sn(cfg->lint_cppcheck_warning, 15, "enabled");
  printf_sn(cfg->lint_cppcheck_style, 15, "enabled");
  printf_sn(cfg->lint_cppcheck_performance, 15, "enabled");
  printf_sn(cfg->lint_cppcheck_portability, 15, "enabled");
  printf_sn(cfg->lint_cppcheck_information, 15, "disabled");
  printf_sn(cfg->lint_cppcheck_unused, 15, "enabled");
  printf_sn(cfg->lint_valgrind_mode, 15, "full");
  printf_sn(cfg->lint_valgrind_kinds, 31, "all");
  printf_sn(cfg->lint_valgrind_origins, 15, "enabled");

  int fd = open(DAEMON_CONF_PATH, O_RDONLY);
  if (fd >= 0) {
    char buf[16384];
    size_t total = 0;
    while (total < sizeof(buf) - 1) {
      ssize_t n = read(fd, buf + total, sizeof(buf) - 1 - total);
      if (n <= 0)
        break;
      total += (size_t)n;
    }
    close(fd);
    if (total > 0) {
      buf[total] = '\0';
      char *ln = buf;
      char *nxt;
      while (ln && *ln) {
        nxt = strchr(ln, '\n');
        if (nxt)
          *nxt = '\0';
        while (*ln == ' ' || *ln == '\t')
          ln++;
        size_t llen = strlen(ln);
        while (llen > 0 && (ln[llen - 1] == '\r' || ln[llen - 1] == ' ' ||
                            ln[llen - 1] == '\t')) {
          ln[--llen] = '\0';
        }
        if (ln[0] == '[')
          break;
        if (ln[0] != '#' && ln[0] != '\0') {
          char *val = strchr(ln, '=');
          if (val) {
            *val = '\0';
            val++;
            if (strcmp(ln, "POLLING_INTERVAL") == 0)
              cfg->polling_interval = atoi(val);
            else if (strcmp(ln, "REFRESH_INTERVAL") == 0)
              cfg->refresh_interval = atof(val);
            else if (strcmp(ln, "DEV_ENABLE") == 0)
              cfg->dev_enable = atoi(val);
            else if (strcmp(ln, "LOAD_THRESHOLD") == 0)
              cfg->load_threshold = atof(val);
            else if (strcmp(ln, "DETECTION_LEVEL") == 0)
              cfg->detection_level = atoi(val);
            else if (strcmp(ln, "EBPF_ENABLE") == 0)
              cfg->ebpf_enable = atoi(val);
            else if (strcmp(ln, "DEBUG_ENABLE") == 0)
              cfg->debug_enable = atoi(val);
            else if (strcmp(ln, "DAEMON_STATE") == 0)
              printf_sn(cfg->daemon_state, 31, "%s", val);
            else if (strcmp(ln, "FALLBACK_PROFILE") == 0)
              printf_sn(cfg->fallback_profile, 63, "%s", val);
            else if (strcmp(ln, "SERVER_ENABLED") == 0)
              cfg->server_enabled =
                  (strcmp(val, "true") == 0 || atoi(val) != 0);
            else if (strcmp(ln, "SERVER_ADDRESS") == 0)
              printf_sn(cfg->server_address, 127, "%s", val);
            else if (strcmp(ln, "SERVER_PORT") == 0)
              cfg->server_port = atoi(val);
            else if (strcmp(ln, "SERVER_SSH") == 0)
              printf_sn(cfg->server_ssh, 31, "%s", val);
            else if (strcmp(ln, "AFFINITY_LEVEL") == 0)
              cfg->affinity_level = atoi(val);
            else if (strcmp(ln, "AFFINITY_MASK") == 0)
              printf_sn(cfg->affinity_mask, 63, "%s", val);
            else if (strcmp(ln, "AFFINITY_FREQ_MASK") == 0)
              printf_sn(cfg->affinity_freq_mask, 63, "%s", val);
            /* Advanced */
            else if (strcmp(ln, "SCHED_BORE") == 0)
              cfg->sched_bore = atoi(val);
            else if (strcmp(ln, "SCHED_BIT_SHIFT") == 0)
              cfg->sched_bit_shift = atoi(val);
            else if (strcmp(ln, "SCHED_BURST_FORK") == 0)
              cfg->sched_burst_fork = atoi(val);
            else if (strcmp(ln, "SCHED_SLICE_US") == 0)
              cfg->sched_slice_us = atoi(val);
            else if (strcmp(ln, "VM_MAX_MAP") == 0)
              cfg->vm_max_map = atoi(val);
            else if (strcmp(ln, "SPLIT_LOCK_DETECT") == 0)
              cfg->split_lock_detect = atoi(val);
            else if (strcmp(ln, "NMI_WATCHDOG") == 0)
              cfg->nmi_watchdog = atoi(val);
            else if (strcmp(ln, "THP_MODE") == 0)
              printf_sn(cfg->thp_mode, 15, "%s", val);
            /* Networking */
            else if (strcmp(ln, "NET_QDISC") == 0)
              printf_sn(cfg->net_qdisc, 31, "%s", val);
            else if (strcmp(ln, "NET_FASTOPEN") == 0)
              cfg->net_fastopen = atoi(val);
            else if (strcmp(ln, "NET_RP_FILTER") == 0)
              cfg->net_rp_filter = atoi(val);
            else if (strcmp(ln, "NET_SOURCE_ROUTE") == 0)
              cfg->net_source_route = atoi(val);
            /* IRQ Subsystem */
            else if (strcmp(ln, "IRQ_ENABLE") == 0)
              cfg->irq_enable = atoi(val);
            else if (strcmp(ln, "IRQ_GPU") == 0)
              cfg->irq_gpu = atoi(val);
            else if (strcmp(ln, "IRQ_NVME") == 0)
              cfg->irq_nvme = atoi(val);
            else if (strcmp(ln, "IRQ_USB") == 0)
              cfg->irq_usb = atoi(val);
            else if (strcmp(ln, "IRQ_NIC") == 0)
              cfg->irq_nic = atoi(val);
            else if (strcmp(ln, "IRQ_AUDIO") == 0)
              cfg->irq_audio = atoi(val);
            else if (strcmp(ln, "IRQ_COALESCE") == 0)
              cfg->irq_coalesce = atoi(val);
            else if (strcmp(ln, "IRQ_WATCH") == 0)
              cfg->irq_watch = atoi(val);
            /* Developer & Linting */
            else if (strcmp(ln, "ADVANCED_CONFIG_ENABLE") == 0)
              cfg->advanced_config_enable = atoi(val);
            else if (strcmp(ln, "FORCE_UNSUPPORTED_DISPLAY") == 0)
              cfg->force_unsupported_display = atoi(val);
            else if (strcmp(ln, "LINT_CLANG_DIAGNOSTIC") == 0)
              printf_sn(cfg->lint_clang_diagnostic, 15, "%s", val);
            else if (strcmp(ln, "LINT_CLANG_BUGPRONE") == 0)
              printf_sn(cfg->lint_clang_bugprone, 15, "%s", val);
            else if (strcmp(ln, "LINT_CLANG_MODERNIZE") == 0)
              printf_sn(cfg->lint_clang_modernize, 15, "%s", val);
            else if (strcmp(ln, "LINT_CLANG_READABILITY") == 0)
              printf_sn(cfg->lint_clang_readability, 15, "%s", val);
            else if (strcmp(ln, "LINT_CLANG_PERFORMANCE") == 0)
              printf_sn(cfg->lint_clang_performance, 15, "%s", val);
            else if (strcmp(ln, "LINT_CLANG_PORTABILITY") == 0)
              printf_sn(cfg->lint_clang_portability, 15, "%s", val);
            else if (strcmp(ln, "LINT_CLANG_ANALYZER") == 0)
              printf_sn(cfg->lint_clang_analyzer, 15, "%s", val);
            else if (strcmp(ln, "LINT_CPPCHECK_ALL") == 0)
              printf_sn(cfg->lint_cppcheck_all, 15, "%s", val);
            else if (strcmp(ln, "LINT_CPPCHECK_WARNING") == 0)
              printf_sn(cfg->lint_cppcheck_warning, 15, "%s", val);
            else if (strcmp(ln, "LINT_CPPCHECK_STYLE") == 0)
              printf_sn(cfg->lint_cppcheck_style, 15, "%s", val);
            else if (strcmp(ln, "LINT_CPPCHECK_PERFORMANCE") == 0)
              printf_sn(cfg->lint_cppcheck_performance, 15, "%s", val);
            else if (strcmp(ln, "LINT_CPPCHECK_PORTABILITY") == 0)
              printf_sn(cfg->lint_cppcheck_portability, 15, "%s", val);
            else if (strcmp(ln, "LINT_CPPCHECK_INFORMATION") == 0)
              printf_sn(cfg->lint_cppcheck_information, 15, "%s", val);
            else if (strcmp(ln, "LINT_CPPCHECK_UNUSED") == 0)
              printf_sn(cfg->lint_cppcheck_unused, 15, "%s", val);
            else if (strcmp(ln, "LINT_VALGRIND_MODE") == 0)
              printf_sn(cfg->lint_valgrind_mode, 15, "%s", val);
            else if (strcmp(ln, "LINT_VALGRIND_KINDS") == 0)
              printf_sn(cfg->lint_valgrind_kinds, 31, "%s", val);
            else if (strcmp(ln, "LINT_VALGRIND_ORIGINS") == 0)
              printf_sn(cfg->lint_valgrind_origins, 15, "%s", val);
            else if (strcmp(ln, "JOURNAL_KEEP") == 0)
              cfg->journal_keep = atoi(val);
            else if (strcmp(ln, "JOURNAL_MAX_MB") == 0)
              cfg->journal_max_mb = atoi(val);
          }
        }
        ln = nxt ? nxt + 1 : (void *)0;
      }
    }
  }
}

const char *config_get(const char *key) {
  static char val[128];
  extern DaemonConfig cfg;
  if (strcmp(key, "POLLING_INTERVAL") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.polling_interval);
  else if (strcmp(key, "LOAD_THRESHOLD") == 0)
    printf_sn(val, sizeof(val), "%d", (int)cfg.load_threshold);
  else if (strcmp(key, "DETECTION_LEVEL") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.detection_level);
  else if (strcmp(key, "EBPF_ENABLE") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.ebpf_enable);
  else if (strcmp(key, "DEBUG_ENABLE") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.debug_enable);
  else if (strcmp(key, "DEV_ENABLE") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.dev_enable);
  else if (strcmp(key, "DAEMON_STATE") == 0)
    return cfg.daemon_state;
  else if (strcmp(key, "FALLBACK_PROFILE") == 0)
    return cfg.fallback_profile;
  else if (strcmp(key, "SERVER_ENABLED") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.server_enabled);
  else if (strcmp(key, "SERVER_ADDRESS") == 0)
    return cfg.server_address;
  else if (strcmp(key, "SERVER_PORT") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.server_port);
  else if (strcmp(key, "SERVER_SSH") == 0)
    return cfg.server_ssh;
  else if (strcmp(key, "AFFINITY_MASK") == 0)
    return cfg.affinity_mask;
  else if (strcmp(key, "AFFINITY_FREQ_MASK") == 0)
    return cfg.affinity_freq_mask;
  else if (strcmp(key, "AFFINITY_LEVEL") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.affinity_level);
  /* Advanced */
  else if (strcmp(key, "SCHED_BORE") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.sched_bore);
  else if (strcmp(key, "SCHED_BIT_SHIFT") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.sched_bit_shift);
  else if (strcmp(key, "SCHED_BURST_FORK") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.sched_burst_fork);
  else if (strcmp(key, "SCHED_SLICE_US") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.sched_slice_us);
  else if (strcmp(key, "VM_MAX_MAP") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.vm_max_map);
  else if (strcmp(key, "SPLIT_LOCK_DETECT") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.split_lock_detect);
  else if (strcmp(key, "NMI_WATCHDOG") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.nmi_watchdog);
  else if (strcmp(key, "THP_MODE") == 0)
    return cfg.thp_mode;
  /* Networking */
  else if (strcmp(key, "NET_QDISC") == 0)
    return cfg.net_qdisc;
  else if (strcmp(key, "NET_FASTOPEN") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.net_fastopen);
  else if (strcmp(key, "NET_RP_FILTER") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.net_rp_filter);
  else if (strcmp(key, "NET_SOURCE_ROUTE") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.net_source_route);
  /* IRQ Subsystem */
  else if (strcmp(key, "IRQ_ENABLE") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.irq_enable);
  else if (strcmp(key, "IRQ_GPU") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.irq_gpu);
  else if (strcmp(key, "IRQ_NVME") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.irq_nvme);
  else if (strcmp(key, "IRQ_USB") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.irq_usb);
  else if (strcmp(key, "IRQ_NIC") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.irq_nic);
  else if (strcmp(key, "IRQ_AUDIO") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.irq_audio);
  else if (strcmp(key, "IRQ_COALESCE") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.irq_coalesce);
  else if (strcmp(key, "IRQ_WATCH") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.irq_watch);
  /* Developer & Linting */
  else if (strcmp(key, "ADVANCED_CONFIG_ENABLE") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.advanced_config_enable);
  else if (strcmp(key, "FORCE_UNSUPPORTED_DISPLAY") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.force_unsupported_display);
  else if (strcmp(key, "LINT_CLANG_DIAGNOSTIC") == 0)
    return cfg.lint_clang_diagnostic;
  else if (strcmp(key, "LINT_CLANG_BUGPRONE") == 0)
    return cfg.lint_clang_bugprone;
  else if (strcmp(key, "LINT_CLANG_MODERNIZE") == 0)
    return cfg.lint_clang_modernize;
  else if (strcmp(key, "LINT_CLANG_READABILITY") == 0)
    return cfg.lint_clang_readability;
  else if (strcmp(key, "LINT_CLANG_PERFORMANCE") == 0)
    return cfg.lint_clang_performance;
  else if (strcmp(key, "LINT_CLANG_PORTABILITY") == 0)
    return cfg.lint_clang_portability;
  else if (strcmp(key, "LINT_CLANG_ANALYZER") == 0)
    return cfg.lint_clang_analyzer;
  else if (strcmp(key, "LINT_CPPCHECK_ALL") == 0)
    return cfg.lint_cppcheck_all;
  else if (strcmp(key, "LINT_CPPCHECK_WARNING") == 0)
    return cfg.lint_cppcheck_warning;
  else if (strcmp(key, "LINT_CPPCHECK_STYLE") == 0)
    return cfg.lint_cppcheck_style;
  else if (strcmp(key, "LINT_CPPCHECK_PERFORMANCE") == 0)
    return cfg.lint_cppcheck_performance;
  else if (strcmp(key, "LINT_CPPCHECK_PORTABILITY") == 0)
    return cfg.lint_cppcheck_portability;
  else if (strcmp(key, "LINT_CPPCHECK_INFORMATION") == 0)
    return cfg.lint_cppcheck_information;
  else if (strcmp(key, "LINT_CPPCHECK_UNUSED") == 0)
    return cfg.lint_cppcheck_unused;
  else if (strcmp(key, "LINT_VALGRIND_MODE") == 0)
    return cfg.lint_valgrind_mode;
  else if (strcmp(key, "LINT_VALGRIND_KINDS") == 0)
    return cfg.lint_valgrind_kinds;
  else if (strcmp(key, "LINT_VALGRIND_ORIGINS") == 0)
    return cfg.lint_valgrind_origins;
  else if (strcmp(key, "JOURNAL_KEEP") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.journal_keep);
  else if (strcmp(key, "JOURNAL_MAX_MB") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.journal_max_mb);
  else if (strcmp(key, "REFRESH_INTERVAL") == 0) {
    int scaled = (int)(cfg.refresh_interval * 100.0 + 0.5);
    printf_sn(val, sizeof(val), "%d.%d%d", scaled / 100,
              (scaled / 10) % 10, scaled % 10);
  }
  else if (strncmp(key, "AOD_", 4) == 0) {
    int fd = open(DAEMON_CONF_PATH, O_RDONLY);
    if (fd < 0)
      return "0";
    char buf[16384];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0)
      return "0";
    buf[n] = '\0';
    char *line = buf;
    while (line && *line) {
      char *next = strchr(line, '\n');
      if (next)
        *next = '\0';
      size_t key_len = strlen(key);
      if (strncmp(line, key, key_len) == 0 && line[key_len] == '=') {
        printf_sn(val, sizeof(val), "%s", line + key_len + 1);
        return val;
      }
      line = next ? next + 1 : NULL;
    }
    return "0";
  }
  else
    return "ERR";
  return val;
}

static int config_append(char *out, size_t size, const char *text) {
  return strlcat_local(out, text, size) < size ? ERR_SUCCESS : ERR_LONG;
}

int config_update(const char *key, const char *val) {
  if (!key || !val || !key[0])
    return ERR_INVALID_ARGS;
  int fd = open(DAEMON_CONF_PATH, O_RDONLY);
  if (fd < 0)
    return ERR_IO;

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
    return ERR_IO;
  buf[total] = '\0';

  char out[16384] = "";
  char *line = buf;
  char *next;
  int found = 0;
  int in_section = 0;
  size_t klen = strlen(key);

  while (line && *line) {
    next = strchr(line, '\n');
    if (next)
      *next = '\0';

    const char *trimmed = line;
    while (*trimmed == ' ' || *trimmed == '\t')
      trimmed++;

    if (!in_section && trimmed[0] == '[') {
      in_section = 1;
      if (!found) {
        if (config_append(out, sizeof(out), key) != ERR_SUCCESS ||
            config_append(out, sizeof(out), "=") != ERR_SUCCESS ||
            config_append(out, sizeof(out), val) != ERR_SUCCESS ||
            config_append(out, sizeof(out), "\n\n") != ERR_SUCCESS)
          return ERR_LONG;
        found = 1;
      }
    }

    if (!in_section && strncmp(trimmed, key, klen) == 0 &&
        trimmed[klen] == '=') {
      if (!found) {
        if (config_append(out, sizeof(out), key) != ERR_SUCCESS ||
            config_append(out, sizeof(out), "=") != ERR_SUCCESS ||
            config_append(out, sizeof(out), val) != ERR_SUCCESS ||
            config_append(out, sizeof(out), "\n") != ERR_SUCCESS)
          return ERR_LONG;
        found = 1;
      }
    } else if (in_section && strncmp(trimmed, key, klen) == 0 &&
               trimmed[klen] == '=') {
      /* Strip any previously mis-appended config key from [GAMES_*] sections */
    } else {
      if (config_append(out, sizeof(out), in_section ? line : trimmed) !=
              ERR_SUCCESS ||
          config_append(out, sizeof(out), "\n") != ERR_SUCCESS)
        return ERR_LONG;
    }
    line = next ? next + 1 : (void *)0;
  }

  if (!found) {
    if (config_append(out, sizeof(out), key) != ERR_SUCCESS ||
        config_append(out, sizeof(out), "=") != ERR_SUCCESS ||
        config_append(out, sizeof(out), val) != ERR_SUCCESS ||
        config_append(out, sizeof(out), "\n") != ERR_SUCCESS)
      return ERR_LONG;
  }

  char temp_path[384];
  printf_sn(temp_path, sizeof(temp_path), "%s.tmp.%d", DAEMON_CONF_PATH,
            getpid());
  int out_fd = open(temp_path, O_WRONLY | O_CREAT | O_EXCL, 0600);
  if (out_fd < 0)
    return ERR_IO;
  size_t out_len = strlen(out);
  ssize_t written = write(out_fd, out, out_len);
  int close_rc = close(out_fd);
  if (written != (ssize_t)out_len || close_rc != 0) {
    (void)unlink(temp_path);
    return ERR_IO;
  }
  if (chmod(temp_path, 0600) != 0) {
    (void)unlink(temp_path);
    return ERR_IO;
  }
  if (rename(temp_path, DAEMON_CONF_PATH) != 0) {
    (void)unlink(temp_path);
    return ERR_IO;
  }
  return ERR_SUCCESS;
}

int config_generate(const char *src, const char *games, const char *dest) {
  (void)games;
  int sfd = open(src, O_RDONLY);
  if (sfd < 0)
    return ERR_IO;

  char buf[4096];
  ssize_t n = read(sfd, buf, sizeof(buf) - 1);
  close(sfd);
  if (n <= 0)
    return ERR_IO;
  buf[n] = '\0';

  int dfd = open(dest, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (dfd < 0)
    return ERR_IO;
  if (chmod(dest, 0600) != 0) {
    close(dfd);
    return ERR_IO;
  }
  write(dfd, buf, (size_t)n);

  int irq_fd = open("config/irq.conf", O_RDONLY);
  if (irq_fd >= 0) {
    ssize_t in = read(irq_fd, buf, sizeof(buf) - 1);
    if (in > 0) {
      write(dfd, "\n", 1);
      write(dfd, buf, (size_t)in);
    }
    close(irq_fd);
  }

  close(dfd);
  return ERR_SUCCESS;
}

int cli_config_update(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  printf_string(
      "🛠️  Regenerating system configuration from source templates...");

  char config_path[256];
  printf_sn(config_path, sizeof(config_path), "%s/framework/config.sh",
            USR_LIBS);

  char *args[] = {(char *)"/bin/sh", config_path, (char *)"--update", NULL};
  char *envp[] = {(char *)"X3D_EXEC=1", NULL};
  int res = ipc_run_process_env(args[0], args, envp, IPC_SERVICE_TIMEOUT_MS, 0);

  if (res != ERR_SUCCESS) {
    journal_error(ERR_IO, "config.sh --update");
    return ERR_IO;
  }

  if (socket_send("CONFIG_SYNC", NULL, 0) == ERR_SUCCESS)
    printf_string("✅ Configuration rebuilt and daemon synced.");
  else
    printf_string("✅ Configuration rebuilt (daemon offline — will apply on "
                  "next start).");
  return ERR_SUCCESS;
}

void config_probe_capabilities(DaemonConfig *cfg) {
  cfg->capabilities = 0;
  if (access("/proc/sys/kernel/sched_bore", F_OK) == 0)
    cfg->capabilities |= CAP_BORE;
  if (access("/sys/kernel/mm/transparent_hugepage/enabled", F_OK) == 0)
    cfg->capabilities |= CAP_THP;
  if (access("/proc/sys/kernel/split_lock_mitigate", F_OK) == 0)
    cfg->capabilities |= CAP_SPLIT_LOCK;
  if (access("/proc/sys/kernel/nmi_watchdog", F_OK) == 0)
    cfg->capabilities |= CAP_NMI_WATCHDOG;

  /* Network checks - simplified for now */
  if (access("/proc/sys/net/ipv4/tcp_fastopen", F_OK) == 0)
    cfg->capabilities |= CAP_FASTOPEN;
  if (access("/proc/sys/net/core/default_qdisc", F_OK) == 0)
    cfg->capabilities |= CAP_QDISC;
  if (aod_is_supported())
    cfg->capabilities |= CAP_AOD;
  if (aod_has_smt())
    cfg->capabilities |= CAP_AOD_SMT;
  if (access("/sys/devices/system/cpu/amd_pstate/dynamic_epp", F_OK) == 0 ||
      access("/sys/devices/system/cpu/cpu0/cpufreq/dynamic_epp", F_OK) == 0)
    cfg->capabilities |= CAP_DYNAMIC_EPP;
  if (access("/sys/devices/system/cpu/cpu0/cpufreq/amd_pstate_floor_freq",
             F_OK) == 0)
    cfg->capabilities |= CAP_FLOOR_FREQ;
  if (access("/sys/devices/system/cpu/cpu0/cpufreq/amd_pstate_prefcore_ranking",
             R_OK) == 0)
    cfg->capabilities |= CAP_PREFCORE_RANK;
  if (access("/proc/sys/net/ipv4/tcp_available_congestion_control", R_OK) == 0)
    cfg->capabilities |= CAP_TCP_CONG;
  if (access("/sys/module/pcie_aspm/parameters/policy", F_OK) == 0)
    cfg->capabilities |= CAP_PCIE_ASPM;
  if (access("/dev/cpu_dma_latency", F_OK) == 0)
    cfg->capabilities |= CAP_CPU_DMA_LAT;
}

int cli_advanced_config(int argc, char *argv[]) {
  if (argc < 3)
    return 1;
  char payload[256], message[256];

  if (strcmp(argv[2], "networking") == 0) {
    if (argc >= 4 && strcmp(argv[3], "--apply") == 0) {
      int ret = socket_send("NETWORKING_APPLY", NULL, 0);
      return (ret == ERR_SUCCESS) ? 0 : 1;
    }
    return 1;
  }

  if (strcmp(argv[2], "get") == 0) {
    if (argc < 4)
      return 1;
    printf_sn(payload, 256, "ADVANCED_GET %s", argv[3]);
    char resp[256] = {0};
    if (socket_send(payload, resp, sizeof(resp)) == 0) {
      printf_string("%s = %s", argv[3], resp);
      return 0;
    }
    journal_error(ERR_IPC, -1);
    return 1;
  } else if (strcmp(argv[2], "set") == 0) {
    if (argc < 5)
      return 1;
    printf_sn(payload, 256, "ADVANCED_SET %s %s", argv[3], argv[4]);
    printf_sn(message, 256, "Advanced configuration '%s' set to '%s'.", argv[3],
              argv[4]);
    return config_write(argc, argv, payload, argv[3], argv[4], message);
  }
  return 1;
}

/* end of CONFIG.C */
