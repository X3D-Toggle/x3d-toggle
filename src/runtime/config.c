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
#include "profiles.h"
#include "server.h"
#include "xui.h"

RuntimeConfig cfg;
static ServerConfig server_cfg;

void config_probe_capabilities(RuntimeConfig *cfg);

static void config_validate_phase8(RuntimeConfig *config) {
  if (!config)
    return;
  int invalid_hysteresis =
      config->hyst_start_stop < 1 || config->hyst_start_stop > 30 ||
      config->hyst_bearing < 0.0 || config->hyst_bearing > 100.0 ||
      config->hyst_up_thresh < 0 || config->hyst_up_thresh > 100 ||
      config->hyst_down_thresh < 0 || config->hyst_down_thresh > 100 ||
      config->hyst_up_thresh <= config->hyst_down_thresh ||
      config->hyst_cooldown_s < 0 || config->hyst_cooldown_s > 300 ||
      config->hyst_sample_ms < 50 || config->hyst_sample_ms > 5000;
  if (invalid_hysteresis) {
    journal_warn(ERR_CONF, "Invalid HYST_* configuration; restored defaults");
    config->hyst_start_stop = CONFIG_HYST_START_STOP;
    config->hyst_bearing = CONFIG_HYST_BEARING;
    config->hyst_up_thresh = CONFIG_HYST_UP_THRESH;
    config->hyst_down_thresh = CONFIG_HYST_DOWN_THRESH;
    config->hyst_cooldown_s = CONFIG_HYST_COOLDOWN_S;
    config->hyst_sample_ms = CONFIG_HYST_SAMPLE_MS;
  }
  if (config->dynamic_epp != 0 && config->dynamic_epp != 1) {
    journal_warn(ERR_CONF, "Invalid DYNAMIC_EPP configuration; disabled");
    config->dynamic_epp = 0;
  }
  if (config->dma_latency_guard != 0 && config->dma_latency_guard != 1) {
    journal_warn(ERR_CONF, "Invalid DMA guard configuration; disabled");
    config->dma_latency_guard = 0;
  }
  if (config->net_slow_start_idle != 0 &&
      config->net_slow_start_idle != 1) {
    journal_warn(ERR_CONF, "Invalid TCP slow-start state; restored stock");
    config->net_slow_start_idle = CONFIG_NET_SLOW_START_IDLE;
  }
  if (config->net_tcp_ecn < 0 || config->net_tcp_ecn > 2) {
    journal_warn(ERR_CONF, "Invalid TCP ECN state; restored stock");
    config->net_tcp_ecn = CONFIG_NET_TCP_ECN;
  }
  if (config->net_keepalive_enabled != 0 &&
      config->net_keepalive_enabled != 1) {
    journal_warn(ERR_CONF, "Invalid TCP keepalive state; disabled");
    config->net_keepalive_enabled = 0;
  }
  if (!config->net_tcp_congestion[0] ||
      strlen(config->net_tcp_congestion) >=
          sizeof(config->net_tcp_congestion)) {
    journal_warn(ERR_CONF, "Invalid TCP congestion state; restored cubic");
    printf_sn(config->net_tcp_congestion,
              sizeof(config->net_tcp_congestion), "cubic");
  }
  for (const unsigned char *cursor =
           (const unsigned char *)config->net_tcp_congestion;
       *cursor; cursor++) {
    if (!((*cursor >= 'a' && *cursor <= 'z') ||
          (*cursor >= '0' && *cursor <= '9') || *cursor == '_' ||
          *cursor == '-')) {
      journal_warn(ERR_CONF,
                   "Invalid TCP congestion state; restored cubic");
      printf_sn(config->net_tcp_congestion,
                sizeof(config->net_tcp_congestion), "cubic");
      break;
    }
  }
  if (strcmp(config->net_preset, "stock") != 0 &&
      strcmp(config->net_preset, "balanced") != 0 &&
      strcmp(config->net_preset, "throughput") != 0 &&
      strcmp(config->net_preset, "custom") != 0) {
    journal_warn(ERR_CONF, "Invalid network preset; restored stock");
    printf_sn(config->net_preset, sizeof(config->net_preset), "stock");
  }
  if (strcmp(config->pcie_aspm, "default") != 0 &&
      strcmp(config->pcie_aspm, "performance") != 0 &&
      strcmp(config->pcie_aspm, "powersave") != 0 &&
      strcmp(config->pcie_aspm, "powersupersave") != 0) {
    journal_warn(ERR_CONF, "Invalid ASPM policy; restored default");
    printf_sn(config->pcie_aspm, sizeof(config->pcie_aspm), "default");
  }
  if (strcmp(config->process_default_policy, "gaming") != 0 &&
      strcmp(config->process_default_policy, "unrestricted") != 0 &&
      strcmp(config->process_default_policy, "frequency") != 0 &&
      strcmp(config->process_default_policy, "workstation") != 0) {
    printf_sn(config->process_default_policy,
              sizeof(config->process_default_policy), "gaming");
  }
}

static void server_config_assign(char *destination, size_t destination_size,
                                 const char *value) {
  size_t length = value ? strlen(value) : 0;
  if (length >= destination_size)
    length = destination_size - 1;
  if (length > 0)
    memcpy(destination, value, length);
  destination[length] = '\0';
}

static void server_config_parse_file(ServerConfig *out, const char *path) {
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return;

  char buffer[32768];
  size_t total = 0;
  while (total + 1 < sizeof(buffer)) {
    ssize_t received =
        read(fd, buffer + total, sizeof(buffer) - total - 1);
    if (received <= 0)
      break;
    total += (size_t)received;
  }
  close(fd);
  if (total == 0)
    return;
  buffer[total] = '\0';

  char *line = buffer;
  while (line && *line) {
    char *next = strchr(line, '\n');
    if (next)
      *next = '\0';
    while (*line == ' ' || *line == '\t')
      line++;
    size_t length = strlen(line);
    while (length > 0 &&
           (line[length - 1] == '\r' || line[length - 1] == ' ' ||
            line[length - 1] == '\t'))
      line[--length] = '\0';

    if (line[0] && line[0] != '#' && line[0] != '[') {
      char *value = strchr(line, '=');
      if (value) {
        *value++ = '\0';
        while (*value == ' ' || *value == '\t')
          value++;
        if (strcmp(line, "SERVER_TLS_CERT") == 0 ||
            strcmp(line, "SERVER_CERT_PATH") == 0)
          server_config_assign(out->tls_cert, sizeof(out->tls_cert), value);
        else if (strcmp(line, "SERVER_TLS_KEY") == 0 ||
                 strcmp(line, "SERVER_KEY_PATH") == 0)
          server_config_assign(out->tls_key, sizeof(out->tls_key), value);
        else if (strcmp(line, "SERVER_TOKEN_FILE") == 0 ||
                 strcmp(line, "SERVER_AUTH_TOKEN_FILE") == 0)
          server_config_assign(out->token_file, sizeof(out->token_file),
                               value);
        else if (strcmp(line, "SERVER_ALLOWED_ORIGINS") == 0 ||
                 strcmp(line, "SERVER_ALLOWED_ORIGIN") == 0)
          server_config_assign(out->allowed_origins,
                               sizeof(out->allowed_origins), value);
      }
    }
    line = next ? next + 1 : NULL;
  }
}

static void server_config_load(RuntimeConfig *runtime) {
  memset(&server_cfg, 0, sizeof(server_cfg));
  server_cfg.enabled = runtime->server_enabled;
  server_cfg.port = runtime->server_port;
  server_config_assign(server_cfg.address, sizeof(server_cfg.address),
                       runtime->server_address);
  server_config_assign(server_cfg.tls_cert, sizeof(server_cfg.tls_cert),
                       DIR_BIN "/tls/server.crt");
  server_config_assign(server_cfg.tls_key, sizeof(server_cfg.tls_key),
                       DIR_BIN "/tls/server.key");
  server_config_assign(server_cfg.token_file, sizeof(server_cfg.token_file),
                       DIR_BIN "/server.token");

  server_config_parse_file(&server_cfg, DIR_BIN "/networking.conf");
  server_config_parse_file(&server_cfg, RUNTIME_CONF_PATH);
}

int server_config_snapshot(ServerConfig *out) {
  if (!out)
    return ERR_INVALID_ARGS;
  *out = server_cfg;
  return ERR_SUCCESS;
}

static int config_write(int argc, char *argv[], const char *ipc_command,
                        const char *config_key, const char *config_value,
                        const char *user_message) {
  (void)argc;
  (void)argv;
  (void)config_key;
  (void)config_value;
  int ipc_res = socket_send(ipc_command, NULL, 0);
  if (ipc_res == 0) {
    printf_string("✅ %s (Active runtime service synced)", user_message);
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
                      "Detector set to polling exclusively.");
}

int cli_config_ebpf(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  return config_write(
      argc, argv, "DETECTION_SET 1", NULL, NULL,
      "eBPF preference enabled; status reports the active detector.");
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
    printf_string("--- Active Runtime Trigger List ---");
    printf_string("%s", response);
    return ERR_SUCCESS;
  }

  int fd = open(CONFIG_PATH, O_RDONLY);
  if (fd < 0) {
    journal_error(ERR_LOST, CONFIG_PATH);
    return ERR_LOST;
  }

  printf_string("--- Saved Trigger List (Runtime Service Offline) ---");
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
  if (argc < 3)
    return ERR_SYNTAX;
  char payload[256] = "PROFILE ";
  for (int index = 2; index < argc; index++) {
    if (index > 2 &&
        strlcat_local(payload, " ", sizeof(payload)) >= sizeof(payload))
      return ERR_LONG;
    if (strlcat_local(payload, argv[index], sizeof(payload)) >=
        sizeof(payload))
      return ERR_LONG;
  }
  char response[PROFILE_LIST_MAX] = {0};
  int result = socket_send(payload, response, sizeof(response));
  if (result == ERR_SUCCESS && response[0])
    printf_string("%s", response);
  return result;
}

int cli_config_process_rule(int argc, char *argv[]) {
  if (argc < 3)
    return ERR_SYNTAX;
  char payload[256] = "PROC_RULE ";
  for (int index = 2; index < argc; index++) {
    if (index > 2 &&
        strlcat_local(payload, " ", sizeof(payload)) >= sizeof(payload))
      return ERR_LONG;
    if (strlcat_local(payload, argv[index], sizeof(payload)) >=
        sizeof(payload))
      return ERR_LONG;
  }
  char response[PROFILE_LIST_MAX] = {0};
  int result = socket_send(payload, response, sizeof(response));
  if (result == ERR_SUCCESS && response[0])
    printf_string("%s", response);
  return result;
}

int cli_config_network_preset(int argc, char *argv[]) {
  if (argc != 3)
    return ERR_SYNTAX;
  char payload[96];
  printf_sn(payload, sizeof(payload), "NET_APPLY_PRESET %s", argv[2]);
  return socket_send(payload, NULL, 0);
}

int cli_config_emergency(int argc, char *argv[]) {
  if (argc != 3 || strcmp(argv[2], "OVERRIDE") != 0)
    return ERR_SYNTAX;
  return socket_send("EMERGENCY OVERRIDE", NULL, 0);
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

void config_load(RuntimeConfig *cfg) {
  memset(cfg, 0, sizeof(*cfg));
  config_probe_capabilities(cfg);
  cfg->polling_interval = CONFIG_POLLING_INTERVAL;
  cfg->refresh_interval = CONFIG_REFRESH_INTERVAL;
  printf_sn(cfg->default_launch, sizeof(cfg->default_launch), "%s",
            CONFIG_DEFAULT_LAUNCH);
  printf_sn(cfg->default_ux, sizeof(cfg->default_ux), "%s", CONFIG_DEFAULT_UX);
  printf_sn(cfg->default_gui, sizeof(cfg->default_gui), "%s",
            CONFIG_DEFAULT_GUI);
  cfg->dev_enable = CONFIG_DEV_ENABLE;
  cfg->affinity_level = CONFIG_AFFINITY_LEVEL;
  printf_sn(cfg->affinity_mask, 63, "%s", CONFIG_AFFINITY_MASK);
  printf_sn(cfg->affinity_freq_mask, 63, "%s", CONFIG_AFFINITY_FREQ_MASK);

  cfg->load_threshold = CONFIG_LOAD_THRESHOLD;
  cfg->hyst_start_stop = CONFIG_HYST_START_STOP;
  cfg->hyst_bearing = CONFIG_HYST_BEARING;
  cfg->hyst_up_thresh = CONFIG_HYST_UP_THRESH;
  cfg->hyst_down_thresh = CONFIG_HYST_DOWN_THRESH;
  cfg->hyst_cooldown_s = CONFIG_HYST_COOLDOWN_S;
  cfg->hyst_sample_ms = CONFIG_HYST_SAMPLE_MS;
  cfg->detection_level = CONFIG_DETECTION_LEVEL;
  cfg->ebpf_enable = CONFIG_EBPF_ENABLE;
  cfg->debug_enable = CONFIG_DEBUG_ENABLE;
  printf_sn(cfg->runtime_state, 31, "default");
  printf_sn(cfg->fallback_profile, 63, "%s", CONFIG_FALLBACK_PROFILE);
  printf_sn(cfg->process_default_policy, 31, "%s",
            CONFIG_PROCESS_DEFAULT_POLICY);
  cfg->process_global_mode = CONFIG_PROCESS_GLOBAL_MODE;
  cfg->process_no_irq = CONFIG_PROCESS_NO_IRQ;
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
  cfg->dynamic_epp = CONFIG_DYNAMIC_EPP;
  printf_sn(cfg->pcie_aspm, sizeof(cfg->pcie_aspm), "%s",
            CONFIG_PCIE_ASPM);
  cfg->dma_latency_guard = CONFIG_DMA_LATENCY_GUARD;
  printf_sn(cfg->net_qdisc, 31, "fq_codel");
  printf_sn(cfg->net_tcp_congestion,
            sizeof(cfg->net_tcp_congestion), "%s",
            CONFIG_NET_TCP_CONGESTION);
  cfg->net_fastopen = 3;
  cfg->net_rp_filter = 1;
  cfg->net_source_route = 0;
  cfg->net_slow_start_idle = CONFIG_NET_SLOW_START_IDLE;
  cfg->net_tcp_ecn = CONFIG_NET_TCP_ECN;
  cfg->net_keepalive_enabled = CONFIG_NET_KEEPALIVE_ENABLED;
  printf_sn(cfg->net_preset, sizeof(cfg->net_preset), "%s",
            CONFIG_NET_PRESET);
  cfg->irq_enable = 0;
  cfg->irq_gpu = 0;
  cfg->irq_nvme = 0;
  cfg->irq_usb = 0;
  cfg->irq_nic = 0;
  cfg->irq_audio = 0;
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

  int fd = open(RUNTIME_CONF_PATH, O_RDONLY);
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
            else if (strcmp(ln, "DEFAULT_LAUNCH") == 0)
              printf_sn(cfg->default_launch, sizeof(cfg->default_launch), "%s",
                        val);
            else if (strcmp(ln, "DEFAULT_UX") == 0)
              printf_sn(cfg->default_ux, sizeof(cfg->default_ux), "%s", val);
            else if (strcmp(ln, "DEFAULT_GUI") == 0)
              printf_sn(cfg->default_gui, sizeof(cfg->default_gui), "%s", val);
            else if (strcmp(ln, "DEV_ENABLE") == 0)
              cfg->dev_enable = atoi(val);
            else if (strcmp(ln, "LOAD_THRESHOLD") == 0)
              cfg->load_threshold = atof(val);
            else if (strcmp(ln, "HYST_START_STOP") == 0)
              cfg->hyst_start_stop = atoi(val);
            else if (strcmp(ln, "HYST_BEARING") == 0)
              cfg->hyst_bearing = atof(val);
            else if (strcmp(ln, "HYST_UP_THRESH") == 0)
              cfg->hyst_up_thresh = atoi(val);
            else if (strcmp(ln, "HYST_DOWN_THRESH") == 0)
              cfg->hyst_down_thresh = atoi(val);
            else if (strcmp(ln, "HYST_COOLDOWN_S") == 0)
              cfg->hyst_cooldown_s = atoi(val);
            else if (strcmp(ln, "HYST_SAMPLE_MS") == 0)
              cfg->hyst_sample_ms = atoi(val);
            else if (strcmp(ln, "DETECTION_LEVEL") == 0)
              cfg->detection_level = atoi(val);
            else if (strcmp(ln, "EBPF_ENABLE") == 0)
              cfg->ebpf_enable = atoi(val);
            else if (strcmp(ln, "DEBUG_ENABLE") == 0)
              cfg->debug_enable = atoi(val);
            else if (strcmp(ln, "RUNTIME_STATE") == 0 ||
                     strcmp(ln, "DAEMON_STATE") == 0)
              printf_sn(cfg->runtime_state, 31, "%s", val);
            else if (strcmp(ln, "FALLBACK_PROFILE") == 0)
              printf_sn(cfg->fallback_profile, 63, "%s", val);
            else if (strcmp(ln, "PROCESS_DEFAULT_POLICY") == 0)
              printf_sn(cfg->process_default_policy, 31, "%s", val);
            else if (strcmp(ln, "PROCESS_GLOBAL_MODE") == 0)
              cfg->process_global_mode = atoi(val) ? 1 : 0;
            else if (strcmp(ln, "PROCESS_NO_IRQ") == 0)
              cfg->process_no_irq = atoi(val) ? 1 : 0;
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
            else if (strcmp(ln, "DYNAMIC_EPP") == 0)
              cfg->dynamic_epp = atoi(val);
            else if (strcmp(ln, "PCIE_ASPM") == 0)
              printf_sn(cfg->pcie_aspm, sizeof(cfg->pcie_aspm), "%s", val);
            else if (strcmp(ln, "DMA_LATENCY_GUARD") == 0)
              cfg->dma_latency_guard = atoi(val);
            /* Networking */
            else if (strcmp(ln, "NET_QDISC") == 0)
              printf_sn(cfg->net_qdisc, 31, "%s", val);
            else if (strcmp(ln, "NET_TCP_CONGESTION") == 0)
              printf_sn(cfg->net_tcp_congestion,
                        sizeof(cfg->net_tcp_congestion), "%s", val);
            else if (strcmp(ln, "NET_FASTOPEN") == 0)
              cfg->net_fastopen = atoi(val);
            else if (strcmp(ln, "NET_RP_FILTER") == 0)
              cfg->net_rp_filter = atoi(val);
            else if (strcmp(ln, "NET_SOURCE_ROUTE") == 0)
              cfg->net_source_route = atoi(val);
            else if (strcmp(ln, "NET_SLOW_START_IDLE") == 0)
              cfg->net_slow_start_idle = atoi(val);
            else if (strcmp(ln, "NET_TCP_ECN") == 0)
              cfg->net_tcp_ecn = atoi(val);
            else if (strcmp(ln, "NET_KEEPALIVE_ENABLED") == 0)
              cfg->net_keepalive_enabled = atoi(val);
            else if (strcmp(ln, "NET_PRESET") == 0)
              printf_sn(cfg->net_preset, sizeof(cfg->net_preset), "%s", val);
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
  if (!cfg->advanced_config_enable) {
    cfg->affinity_level = 0;
    cfg->irq_enable = 0;
    cfg->irq_gpu = 0;
    cfg->irq_nvme = 0;
    cfg->irq_usb = 0;
    cfg->irq_nic = 0;
    cfg->irq_audio = 0;
  }
  config_validate_phase8(cfg);
  server_config_load(cfg);
}

const char *config_get(const char *key) {
  static char val[128];
  extern RuntimeConfig cfg;
  if (strcmp(key, "POLLING_INTERVAL") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.polling_interval);
  else if (strcmp(key, "LOAD_THRESHOLD") == 0)
    printf_sn(val, sizeof(val), "%d", (int)cfg.load_threshold);
  else if (strcmp(key, "HYST_START_STOP") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.hyst_start_stop);
  else if (strcmp(key, "HYST_BEARING") == 0)
    printf_sn(val, sizeof(val), "%.2f", cfg.hyst_bearing);
  else if (strcmp(key, "HYST_UP_THRESH") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.hyst_up_thresh);
  else if (strcmp(key, "HYST_DOWN_THRESH") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.hyst_down_thresh);
  else if (strcmp(key, "HYST_COOLDOWN_S") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.hyst_cooldown_s);
  else if (strcmp(key, "HYST_SAMPLE_MS") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.hyst_sample_ms);
  else if (strcmp(key, "DETECTION_LEVEL") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.detection_level);
  else if (strcmp(key, "EBPF_ENABLE") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.ebpf_enable);
  else if (strcmp(key, "DEBUG_ENABLE") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.debug_enable);
  else if (strcmp(key, "DEV_ENABLE") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.dev_enable);
  else if (strcmp(key, "RUNTIME_STATE") == 0)
    return cfg.runtime_state;
  else if (strcmp(key, "FALLBACK_PROFILE") == 0)
    return cfg.fallback_profile;
  else if (strcmp(key, "PROCESS_DEFAULT_POLICY") == 0)
    return cfg.process_default_policy[0] ? cfg.process_default_policy
                                         : "gaming";
  else if (strcmp(key, "PROCESS_GLOBAL_MODE") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.process_global_mode ? 1 : 0);
  else if (strcmp(key, "PROCESS_NO_IRQ") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.process_no_irq ? 1 : 0);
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
  else if (strcmp(key, "DYNAMIC_EPP") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.dynamic_epp);
  else if (strcmp(key, "PCIE_ASPM") == 0)
    return cfg.pcie_aspm;
  else if (strcmp(key, "DMA_LATENCY_GUARD") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.dma_latency_guard);
  /* Networking */
  else if (strcmp(key, "NET_QDISC") == 0)
    return cfg.net_qdisc;
  else if (strcmp(key, "NET_TCP_CONGESTION") == 0)
    return cfg.net_tcp_congestion;
  else if (strcmp(key, "NET_FASTOPEN") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.net_fastopen);
  else if (strcmp(key, "NET_RP_FILTER") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.net_rp_filter);
  else if (strcmp(key, "NET_SOURCE_ROUTE") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.net_source_route);
  else if (strcmp(key, "NET_SLOW_START_IDLE") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.net_slow_start_idle);
  else if (strcmp(key, "NET_TCP_ECN") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.net_tcp_ecn);
  else if (strcmp(key, "NET_KEEPALIVE_ENABLED") == 0)
    printf_sn(val, sizeof(val), "%d", cfg.net_keepalive_enabled);
  else if (strcmp(key, "NET_PRESET") == 0)
    return cfg.net_preset;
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
  else if (strcmp(key, "DEFAULT_LAUNCH") == 0)
    return cfg.default_launch[0] ? cfg.default_launch : CONFIG_DEFAULT_LAUNCH;
  else if (strcmp(key, "DEFAULT_UX") == 0)
    return cfg.default_ux[0] ? cfg.default_ux : CONFIG_DEFAULT_UX;
  else if (strcmp(key, "DEFAULT_GUI") == 0)
    return cfg.default_gui[0] ? cfg.default_gui : CONFIG_DEFAULT_GUI;
  else if (strncmp(key, "AOD_", 4) == 0) {
    int fd = open(RUNTIME_CONF_PATH, O_RDONLY);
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
  int fd = open(RUNTIME_CONF_PATH, O_RDONLY);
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
  printf_sn(temp_path, sizeof(temp_path), "%s.tmp.%d", RUNTIME_CONF_PATH,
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
  if (rename(temp_path, RUNTIME_CONF_PATH) != 0) {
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
    printf_string("✅ Configuration rebuilt and runtime service synced.");
  else
    printf_string("✅ Configuration rebuilt (runtime service offline — will "
                  "apply on next start).");
  return ERR_SUCCESS;
}

static int host_has_qt6(void) {
  static const char *const k_qt6_probes[] = {
      "/usr/lib/libQt6Core.so.6",
      "/usr/lib64/libQt6Core.so.6",
      "/usr/lib/x86_64-linux-gnu/libQt6Core.so.6",
      "/usr/lib/aarch64-linux-gnu/libQt6Core.so.6",
      "/usr/lib/qt6/bin/qmake",
      "/usr/bin/qmake6",
  };
  for (size_t i = 0; i < sizeof(k_qt6_probes) / sizeof(k_qt6_probes[0]); i++) {
    if (access(k_qt6_probes[i], F_OK) == 0)
      return 1;
  }
  return 0;
}

void config_probe_capabilities(RuntimeConfig *cfg) {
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
  if (host_has_qt6())
    cfg->capabilities |= CAP_QT;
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
