#include "sni_core.h"

#include "error.h"
#include "ipc.h"
#include "xui.h"

static const sniMENU_ITEM k_menu_items[] = {
    {SNI_MENU_CPU_DASHBOARD, "CPU Dashboard", "utilities-system-monitor", 0, 0,
     0},
    {SNI_MENU_GPU_DASHBOARD, "GPU Dashboard", "video-display", 0, 0, 0},
    {SNI_MENU_AOD_DASHBOARD, "AOD Dashboard", "speedometer", 0, 0, 0},
    {SNI_MENU_KERNEL_SETTINGS, "Kernel Settings",
     "preferences-system-performance", 0, 0, 0},
    {SNI_MENU_NETWORK_SETTINGS, "Network Settings", "network-wired", 0, 0, 0},
    {SNI_MENU_GAMES_LIST, "Games List", "applications-games", 0, 0, 0},
    {SNI_MENU_PROFILES_MANAGER, "Profiles Manager", "document-properties", 0, 0,
     0},
    {SNI_MENU_IRQ_MAP, "IRQ Pinning/Binding Map", "cpu", 0, 0, 0},
    {SNI_MENU_LAUNCH_UX, "Launch UX", "x3d-toggle", 0, 0, 0},
    {SNI_MENU_SEPARATOR, "", "", 1, 0, 0},
    {SNI_MENU_DEV_ENV, "Developer Environment", "preferences-system", 0, 0, 0},
    {SNI_MENU_EMERGENCY_OVERRIDE, "Emergency Override", "dialog-warning", 0, 1,
     1},
    {SNI_MENU_EXIT, "Exit", "application-exit", 0, 0, 0},
};

static const sniSLIDER_SPEC k_sliders[SNI_SLIDER_COUNT] = {
    {SNI_SLIDER_POLLING_INTERVAL, "Polling Interval", "POLLING_INTERVAL", "s",
     1, 10, 1, 3, 0},
    {SNI_SLIDER_LOAD_THRESHOLD, "Load Threshold", "LOAD_THRESHOLD", "%", 10, 90,
     1, 50, 0},
    {SNI_SLIDER_HYST_START_STOP, "Hysteresis Logic Sampling", "HYST_START_STOP",
     "", 1, 30, 1, 3, 1},
    {SNI_SLIDER_HYST_BEARING, "Bearing", "HYST_BEARING", "%", 0, 100, 1, 50, 1},
    {SNI_SLIDER_HYST_UP, "Up Threshold", "HYST_UP_THRESH", "%", 0, 100, 1, 65,
     1},
    {SNI_SLIDER_HYST_DOWN, "Down Threshold", "HYST_DOWN_THRESH", "%", 0, 100, 1,
     35, 1},
    {SNI_SLIDER_HYST_COOLDOWN, "Cooldown", "HYST_COOLDOWN_S", "s", 0, 300, 1, 5,
     1},
    {SNI_SLIDER_HYST_SAMPLE_MS, "Sample Window", "HYST_SAMPLE_MS", "ms", 50,
     5000, 50, 250, 1},
};

static const char *sni_symbolic_icon_for_mode(const char *mode) {
  if (!mode || !mode[0])
    return "x3d-toggle-symbolic";
  if (strncasecmp(mode, "CACHE", 5) == 0 || strncasecmp(mode, "DUAL", 4) == 0)
    return "x3d-toggle-cache-symbolic";
  if (strncasecmp(mode, "FREQ", 4) == 0)
    return "x3d-toggle-freq-symbolic";
  return "x3d-toggle-symbolic";
}

static int g_sig_pipe[2] = {-1, -1};

static void sni_copy_str(char *dst, size_t dst_sz, const char *src) {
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

static int sni_extract_kv(const char *payload, const char *key, char *out,
                          size_t out_sz) {
  if (!payload || !key || !out || out_sz == 0)
    return 0;
  size_t klen = strlen(key);
  const char *p = payload;
  while (*p) {
    const char *sep = strchr(p, '|');
    size_t seg = sep ? (size_t)(sep - p) : strlen(p);
    if (seg > klen + 1 && strncmp(p, key, klen) == 0 && p[klen] == '=') {
      size_t vlen = seg - klen - 1;
      if (vlen >= out_sz)
        vlen = out_sz - 1;
      memcpy(out, p + klen + 1, vlen);
      out[vlen] = '\0';
      return 1;
    }
    if (!sep)
      break;
    p = sep + 1;
  }
  return 0;
}

void sni_sanitize_text(const char *src, char *out, size_t out_sz,
                       size_t max_chars) {
  if (!out || out_sz == 0)
    return;
  out[0] = '\0';
  if (!src || max_chars == 0)
    return;
  size_t limit = out_sz - 1;
  if (max_chars < limit)
    limit = max_chars;
  size_t wi = 0;
  int prev_space = 1;
  for (size_t ri = 0; src[ri] && wi < limit; ri++) {
    unsigned char ch = (unsigned char)src[ri];
    if (ch < 0x20 || ch == 0x7f || ch == ' ' || ch == '\t') {
      if (!prev_space && wi < limit) {
        out[wi++] = ' ';
        prev_space = 1;
      }
    } else {
      out[wi++] = (char)ch;
      prev_space = 0;
    }
  }
  while (wi > 0 && out[wi - 1] == ' ')
    wi--;
  out[wi] = '\0';
}

void sni_state_init(sniSTATE *state) {
  if (!state)
    return;
  memset(state, 0, sizeof(*state));
  state->theme_mode = SNI_THEME_SYSTEM;
  state->sni_badge = 1;
  state->sni_tooltip = 1;
  sni_copy_str(state->status, sizeof(state->status), "Passive");
  sni_copy_str(state->icon_name, sizeof(state->icon_name),
               "x3d-toggle-attention-symbolic");
  sni_copy_str(state->title, sizeof(state->title), "X3D Toggle");
  sni_copy_str(state->tooltip_desc, sizeof(state->tooltip_desc),
               "Runtime IPC is unavailable");
  sni_copy_str(state->service_chip, sizeof(state->service_chip), "Offline");
  sni_copy_str(state->hardware_chip, sizeof(state->hardware_chip), "Unknown");
  sni_copy_str(state->irq_chip, sizeof(state->irq_chip), "Disabled");
}

void sni_state_update(sniSTATE *state, const modelSTATE *model,
                      const char *irq_payload) {
  if (!state)
    return;
  char prev_title[128];
  char prev_icon[96];
  char prev_status[24];
  char prev_tooltip[192];
  sni_copy_str(prev_title, sizeof(prev_title), state->title);
  sni_copy_str(prev_icon, sizeof(prev_icon), state->icon_name);
  sni_copy_str(prev_status, sizeof(prev_status), state->status);
  sni_copy_str(prev_tooltip, sizeof(prev_tooltip), state->tooltip_desc);

  if (model && model->desktop.valid) {
    state->sni_enabled = model->desktop.sni != 0;
    state->sni_style =
        (model->desktop.sni_style >= 0 && model->desktop.sni_style <= 2)
            ? model->desktop.sni_style
            : 0;
    state->theme_mode =
        model->desktop.sni_theme_mode ? SNI_THEME_USER : SNI_THEME_SYSTEM;
    state->sni_badge = model->desktop.sni_badge != 0;
    state->sni_tooltip = model->desktop.sni_tooltip != 0;
  }

  if (irq_payload && irq_payload[0]) {
    char en_s[16] = {0};
    char steer[32] = {0};
    state->irq_active =
        sni_extract_kv(irq_payload, "EN", en_s, sizeof(en_s)) && atoi(en_s) != 0;
    if (state->irq_active) {
      if (sni_extract_kv(irq_payload, "STEER", steer, sizeof(steer)) &&
          steer[0])
        printf_sn(state->irq_chip, sizeof(state->irq_chip), "Active (%s)",
                  steer);
      else
        sni_copy_str(state->irq_chip, sizeof(state->irq_chip), "Active");
    } else {
      sni_copy_str(state->irq_chip, sizeof(state->irq_chip), "Disabled");
    }
  }

  state->autostart_enabled = sni_autostart_is_enabled(NULL);

  if (!model || !model->connected) {
    state->connected = 0;
    state->stale = state->has_last_known ? 1 : 0;
    if (state->has_last_known) {
      sni_copy_str(state->status, sizeof(state->status), "NeedsAttention");
      sni_copy_str(state->icon_name, sizeof(state->icon_name),
                   "x3d-toggle-attention-symbolic");
      sni_copy_str(state->attention_icon, sizeof(state->attention_icon),
                   state->sni_badge ? "x3d-toggle-attention-symbolic" : "");
      if (state->sni_tooltip)
        printf_sn(state->tooltip_desc, sizeof(state->tooltip_desc),
                  "Mode: %s — last-known state; IPC unavailable",
                  state->mode[0] ? state->mode : "Unknown");
      else
        state->tooltip_desc[0] = '\0';
    } else {
      sni_copy_str(state->status, sizeof(state->status), "Passive");
      sni_copy_str(state->icon_name, sizeof(state->icon_name),
                   "x3d-toggle-attention-symbolic");
      state->attention_icon[0] = '\0';
      sni_copy_str(state->title, sizeof(state->title),
                   "X3D Toggle — unavailable");
      sni_copy_str(state->tooltip_desc, sizeof(state->tooltip_desc),
                   state->sni_tooltip ? "Runtime IPC is unavailable" : "");
    }
    sni_copy_str(state->service_chip, sizeof(state->service_chip), "Offline");
  } else {
    state->connected = 1;
    state->stale = 0;
    state->has_last_known = 1;
    state->advanced_enabled = model->advanced_enabled != 0;
    state->dev_enabled = model->dev_enabled != 0;
    state->boot_enabled =
        model->policy.valid && model->policy.boot_enabled != 0;
    state->master_enabled =
        strcasecmp(model->service, "ACTIVE") == 0 ||
        strcasecmp(model->service, "RUNNING") == 0;

    sni_sanitize_text(model->vcache, state->mode, sizeof(state->mode), 31);
    if (state->mode[0])
      printf_sn(state->title, sizeof(state->title), "X3D Toggle — %s",
                state->mode);
    else
      sni_copy_str(state->title, sizeof(state->title), "X3D Toggle");

    sni_copy_str(state->status, sizeof(state->status), "Active");
    sni_copy_str(state->icon_name, sizeof(state->icon_name),
                 sni_symbolic_icon_for_mode(state->mode));
    state->attention_icon[0] = '\0';
    if (state->sni_tooltip) {
      printf_sn(state->tooltip_desc, sizeof(state->tooltip_desc),
                "Mode: %s | Service: %s",
                state->mode[0] ? state->mode : "Default",
                model->service[0] ? model->service : "ACTIVE");
    } else {
      state->tooltip_desc[0] = '\0';
    }

    char svc_clean[32] = {0};
    char ebpf_clean[24] = {0};
    sni_sanitize_text(model->service, svc_clean, sizeof(svc_clean), 24);
    sni_sanitize_text(model->ebpf, ebpf_clean, sizeof(ebpf_clean), 20);
    if (ebpf_clean[0])
      printf_sn(state->service_chip, sizeof(state->service_chip), "%s (%s)",
                svc_clean[0] ? svc_clean : "Active", ebpf_clean);
    else
      sni_copy_str(state->service_chip, sizeof(state->service_chip),
                   svc_clean[0] ? svc_clean : "Active");

    char boost_clean[24] = {0};
    sni_sanitize_text(model->boost, boost_clean, sizeof(boost_clean), 20);
    if (boost_clean[0])
      printf_sn(state->hardware_chip, sizeof(state->hardware_chip), "%s • %s",
                state->mode[0] ? state->mode : "Default", boost_clean);
    else
      sni_copy_str(state->hardware_chip, sizeof(state->hardware_chip),
                   state->mode[0] ? state->mode : "Default");
  }

  state->changed_title = strcmp(prev_title, state->title) != 0;
  state->changed_icon = strcmp(prev_icon, state->icon_name) != 0;
  state->changed_status = strcmp(prev_status, state->status) != 0;
  state->changed_tooltip = strcmp(prev_tooltip, state->tooltip_desc) != 0;
}

int sni_state_apply_status_event(sniSTATE *state, const char *line) {
  if (!state || !line || !line[0])
    return 0;

  while (*line == ' ' || *line == '\t')
    line++;
  if (strncmp(line, "EVENT STATUS ", 13) == 0)
    line += 13;

  char payload[1536];
  size_t len = strlen(line);
  while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
    len--;
  if (len == 0)
    return 0;
  if (len >= sizeof(payload))
    len = sizeof(payload) - 1;
  memcpy(payload, line, len);
  payload[len] = '\0';

  char svc[32] = {0};
  char vcache[32] = {0};
  char ebpf[32] = {0};
  int has_svc = sni_extract_kv(payload, "SERVICE", svc, sizeof(svc));
  int has_vcache = sni_extract_kv(payload, "VCACHE", vcache, sizeof(vcache));
  if (!has_svc && !has_vcache)
    return 0;
  (void)sni_extract_kv(payload, "EBPF", ebpf, sizeof(ebpf));

  int prev_adv = state->advanced_enabled;
  int prev_dev = state->dev_enabled;
  int prev_boot = state->boot_enabled;

  modelSTATE tmp;
  memset(&tmp, 0, sizeof(tmp));
  tmp.connected = 1;
  tmp.advanced_enabled = prev_adv;
  tmp.dev_enabled = prev_dev;
  tmp.policy.valid = 1;
  tmp.policy.boot_enabled = prev_boot;
  sni_copy_str(tmp.service, sizeof(tmp.service),
               has_svc ? svc : "ACTIVE");
  sni_copy_str(tmp.vcache, sizeof(tmp.vcache),
               has_vcache ? vcache : state->mode);
  sni_copy_str(tmp.ebpf, sizeof(tmp.ebpf), ebpf);

  sni_state_update(state, &tmp, NULL);
  return 1;
}

int sni_open_status_subscription(int timeout_ms) {
  return ipc_open_subscription("STATUS", timeout_ms);
}

const sniMENU_ITEM *sni_menu_catalog(size_t *count) {
  if (count)
    *count = sizeof(k_menu_items) / sizeof(k_menu_items[0]);
  return k_menu_items;
}

const sniMENU_ITEM *sni_menu_find(sniMENU_ID id) {
  for (size_t i = 0; i < sizeof(k_menu_items) / sizeof(k_menu_items[0]); i++) {
    if (k_menu_items[i].id == id)
      return &k_menu_items[i];
  }
  return NULL;
}

int sni_dev_env_installed(void) {
  return access("/usr/lib/x3d-toggle/extras/dev/dev-toolsets/debug.sh",
                X_OK) == 0
             ? 1
             : 0;
}

const sniSLIDER_SPEC *sni_slider_spec(sniSLIDER_ID id) {
  if (id < 0 || id >= SNI_SLIDER_COUNT)
    return NULL;
  return &k_sliders[id];
}

int sni_build_slider_cmd(sniSLIDER_ID id, int value, int peer_up, int peer_down,
                         char *out, size_t out_sz) {
  const sniSLIDER_SPEC *spec = sni_slider_spec(id);
  if (!spec || !out || out_sz == 0)
    return ERR_INVALID_ARGS;
  if (value < spec->minimum || value > spec->maximum)
    return ERR_INVALID_ARGS;
  if (id == SNI_SLIDER_HYST_UP && peer_down >= 0 && value <= peer_down)
    return ERR_CONF;
  if (id == SNI_SLIDER_HYST_DOWN && peer_up >= 0 && value >= peer_up)
    return ERR_CONF;
  int len =
      printf_sn(out, out_sz, "SET_CONFIG %s %d", spec->config_key, value);
  return (len > 0 && (size_t)len < out_sz) ? ERR_SUCCESS : ERR_LONG;
}

size_t sni_parse_profile_list(const char *payload, char names[][64],
                              size_t max_names) {
  if (!payload || !names || max_names == 0)
    return 0;
  size_t count = 0;
  const char *p = payload;
  while (*p && count < max_names) {
    while (*p == '\n' || *p == '\r' || *p == '|' || *p == ' ' || *p == '\t')
      p++;
    if (!*p)
      break;
    const char *start = p;
    while (*p && *p != '\n' && *p != '\r' && *p != '|')
      p++;
    size_t len = (size_t)(p - start);
    while (len > 0 && (start[len - 1] == ' ' || start[len - 1] == '\t'))
      len--;
    if (len == 0 || (len == 4 && strncmp(start, "NONE", 4) == 0))
      continue;
    if (len >= 64)
      len = 63;
    memcpy(names[count], start, len);
    names[count][len] = '\0';
    count++;
  }
  return count;
}

const char *sni_master_command(int enable) {
  return enable ? "SERVICE_WAKE" : "SERVICE_DISABLE";
}

const char *sni_lifecycle_command(sniLIFECYCLE_ACTION action, int enabled) {
  switch (action) {
  case SNI_LIFECYCLE_WAKE:
    return "SERVICE_WAKE";
  case SNI_LIFECYCLE_SLEEP:
    return "SET_RUNTIME manual";
  case SNI_LIFECYCLE_AUTOSTART:
    /* Handled locally via sni_autostart_set_enabled() (XDG autostart entry),
       never through daemon IPC. */
    return NULL;
  case SNI_LIFECYCLE_SYSTEMD_UNIT:
    return enabled ? "UNIT_BOOT_ENABLE 1" : "UNIT_BOOT_ENABLE 0";
  }
  return NULL;
}

static void sni_signal_handler(int sig) {
  if (g_sig_pipe[1] >= 0) {
    unsigned char byte = (unsigned char)(sig & 0xff);
    ssize_t ignored = write(g_sig_pipe[1], &byte, 1);
    (void)ignored;
  }
}

int sni_signal_pipe_open(void) {
  if (g_sig_pipe[0] >= 0)
    return g_sig_pipe[0];
  if (pipe2(g_sig_pipe, O_NONBLOCK | O_CLOEXEC) != 0) {
    g_sig_pipe[0] = -1;
    g_sig_pipe[1] = -1;
    return -1;
  }
  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = sni_signal_handler;
  sa.sa_flags = SA_RESTART;
  (void)sigaction(SIGTERM, &sa, NULL);
  (void)sigaction(SIGINT, &sa, NULL);
  return g_sig_pipe[0];
}

int sni_signal_pipe_fd(void) { return g_sig_pipe[0]; }

int sni_signal_pipe_drain(void) {
  if (g_sig_pipe[0] < 0)
    return 0;
  unsigned char buf[32];
  int total = 0;
  for (;;) {
    ssize_t n = read(g_sig_pipe[0], buf, sizeof(buf));
    if (n <= 0)
      break;
    total += (int)n;
  }
  return total;
}

void sni_signal_pipe_close(void) {
  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = SIG_DFL;
  (void)sigaction(SIGTERM, &sa, NULL);
  (void)sigaction(SIGINT, &sa, NULL);
  if (g_sig_pipe[0] >= 0) {
    close(g_sig_pipe[0]);
    g_sig_pipe[0] = -1;
  }
  if (g_sig_pipe[1] >= 0) {
    close(g_sig_pipe[1]);
    g_sig_pipe[1] = -1;
  }
}

int sni_instance_socket_path(const char *app_tag, char *out, size_t out_sz) {
  if (!app_tag || !app_tag[0] || !out || out_sz == 0)
    return ERR_INVALID_ARGS;
  const char *runtime = getenv("XDG_RUNTIME_DIR");
  int len = 0;
  if (runtime && runtime[0]) {
    len = printf_sn(out, out_sz, "%s/x3d-toggle-%s.sock", runtime, app_tag);
  } else {
    len = printf_sn(out, out_sz, "/tmp/x3d-toggle-%s-%lu.sock", app_tag,
                    (unsigned long)geteuid());
  }
  return (len > 0 && (size_t)len < out_sz) ? ERR_SUCCESS : ERR_LONG;
}

int sni_instance_try_activate(const char *app_tag, const char *msg) {
  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  if (sni_instance_socket_path(app_tag, addr.sun_path,
                               sizeof(addr.sun_path)) != ERR_SUCCESS)
    return 0;
  int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0)
    return 0;
  if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
    close(fd);
    return 0;
  }
  const char *wire = (msg && msg[0]) ? msg : "RAISE\n";
  ssize_t ignored = write(fd, wire, strlen(wire));
  (void)ignored;
  close(fd);
  return 1;
}

int sni_instance_listen(sniINSTANCE *inst, const char *app_tag) {
  if (!inst)
    return -1;
  inst->listen_fd = -1;
  inst->socket_path[0] = '\0';
  if (sni_instance_socket_path(app_tag, inst->socket_path,
                               sizeof(inst->socket_path)) != ERR_SUCCESS)
    return -1;

  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (fd < 0)
    return -1;

  (void)unlink(inst->socket_path);
  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  sni_copy_str(addr.sun_path, sizeof(addr.sun_path), inst->socket_path);
  if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
      listen(fd, 4) != 0) {
    close(fd);
    inst->socket_path[0] = '\0';
    return -1;
  }
  (void)chmod(inst->socket_path, 0600);
  inst->listen_fd = fd;
  return fd;
}

int sni_instance_accept_cmd(sniINSTANCE *inst, char *out, size_t out_sz) {
  if (!inst || inst->listen_fd < 0 || !out || out_sz == 0)
    return 0;
  out[0] = '\0';
  int client = accept(inst->listen_fd, NULL, NULL);
  if (client < 0)
    return 0;
  ssize_t n = read(client, out, out_sz - 1);
  close(client);
  if (n <= 0) {
    out[0] = '\0';
    return 0;
  }
  out[n] = '\0';
  while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r'))
    out[--n] = '\0';
  return 1;
}

void sni_instance_close(sniINSTANCE *inst) {
  if (!inst)
    return;
  if (inst->listen_fd >= 0) {
    close(inst->listen_fd);
    inst->listen_fd = -1;
  }
  if (inst->socket_path[0]) {
    (void)unlink(inst->socket_path);
    inst->socket_path[0] = '\0';
  }
}

typedef void (*sni_line_cb)(const char *line, void *ctx);

static int sni_stream_lines(const char *path, sni_line_cb cb, void *ctx) {
  if (!path || !path[0] || !cb)
    return 0;
  int fd = open(path, O_RDONLY);
  if (fd < 0)
    return 0;

  char chunk[8192];
  char line[512];
  size_t line_len = 0;
  int overflow = 0;

  for (;;) {
    ssize_t n = read(fd, chunk, sizeof(chunk));
    if (n <= 0)
      break;
    for (ssize_t i = 0; i < n; i++) {
      char ch = chunk[i];
      if (ch == '\r')
        continue;
      if (ch == '\n') {
        if (!overflow) {
          while (line_len > 0 &&
                 (line[line_len - 1] == ' ' || line[line_len - 1] == '\t')) {
            line_len--;
          }
          if (line_len > 0) {
            line[line_len] = '\0';
            cb(line, ctx);
          }
        }
        line_len = 0;
        overflow = 0;
      } else {
        if (line_len < sizeof(line) - 1)
          line[line_len++] = ch;
        else
          overflow = 1;
      }
    }
  }
  close(fd);

  if (!overflow && line_len > 0) {
    while (line_len > 0 &&
           (line[line_len - 1] == ' ' || line[line_len - 1] == '\t')) {
      line_len--;
    }
    if (line_len > 0) {
      line[line_len] = '\0';
      cb(line, ctx);
    }
  }
  return 1;
}

static int sni_resolve_config_dir(char *out, size_t out_sz) {
  if (!out || out_sz == 0)
    return 0;
  const char *xdg_cfg = getenv("XDG_CONFIG_HOME");
  if (xdg_cfg && xdg_cfg[0]) {
    int n = printf_sn(out, out_sz, "%s", xdg_cfg);
    return (n > 0 && (size_t)n < out_sz) ? 1 : 0;
  }
  const char *home = getenv("HOME");
  if (home && home[0]) {
    int n = printf_sn(out, out_sz, "%s/.config", home);
    return (n > 0 && (size_t)n < out_sz) ? 1 : 0;
  }
  return 0;
}

typedef struct {
  int id;
  int location;
  int last_screen;
  int is_panel;
  int has_systray;
  int thickness;
  int floating;
  int visibility;
} sniPLASMA_CONT;

#define SNI_MAX_PLASMA_CONTS 128

static int plasma_loc_to_edge(int loc, sniPANEL_EDGE *out) {
  if (!out)
    return 0;
  switch (loc) {
  case 3:
    *out = SNI_PANEL_TOP;
    return 1;
  case 4:
    *out = SNI_PANEL_BOTTOM;
    return 1;
  case 5:
    *out = SNI_PANEL_LEFT;
    return 1;
  case 6:
    *out = SNI_PANEL_RIGHT;
    return 1;
  default:
    return 0;
  }
}

static sniPLASMA_CONT *find_cont(sniPLASMA_CONT *arr, size_t count, int id) {
  for (size_t i = 0; i < count; i++) {
    if (arr[i].id == id)
      return &arr[i];
  }
  return NULL;
}

static sniPLASMA_CONT *find_or_add_cont(sniPLASMA_CONT *arr, size_t *count,
                                        size_t cap, int id) {
  sniPLASMA_CONT *existing = find_cont(arr, *count, id);
  if (existing)
    return existing;
  if (*count >= cap)
    return NULL;
  sniPLASMA_CONT *c = &arr[(*count)++];
  memset(c, 0, sizeof(*c));
  c->id = id;
  c->last_screen = -1;
  return c;
}

typedef struct {
  sniPLASMA_CONT conts[SNI_MAX_PLASMA_CONTS];
  size_t count;
  int cur_id;
  int cur_is_root;
  int cur_is_defaults;
} sniPLASMA_PARSE_CTX;

static void parse_appletsrc_line(const char *line, void *opaque) {
  sniPLASMA_PARSE_CTX *ctx = (sniPLASMA_PARSE_CTX *)opaque;
  if (line[0] == '[') {
    ctx->cur_id = -1;
    ctx->cur_is_root = 0;
    if (strncmp(line, "[Containments][", 15) == 0) {
      const char *num = line + 15;
      int id = 0;
      size_t digits = 0;
      while (num[digits] >= '0' && num[digits] <= '9') {
        id = id * 10 + (num[digits] - '0');
        digits++;
      }
      if (digits > 0 && num[digits] == ']') {
        ctx->cur_id = id;
        ctx->cur_is_root = (num[digits + 1] == '\0');
      }
    }
    return;
  }

  if (ctx->cur_id < 0)
    return;
  sniPLASMA_CONT *c =
      find_or_add_cont(ctx->conts, &ctx->count, SNI_MAX_PLASMA_CONTS, ctx->cur_id);
  if (!c)
    return;

  if (ctx->cur_is_root) {
    if (strncmp(line, "location=", 9) == 0) {
      c->location = atoi(line + 9);
    } else if (strncmp(line, "lastScreen=", 11) == 0) {
      c->last_screen = atoi(line + 11);
    } else if (strcmp(line, "plugin=org.kde.panel") == 0) {
      c->is_panel = 1;
    } else if (strcmp(line, "plugin=org.kde.plasma.private.systemtray") == 0) {
      c->has_systray = 1;
    }
  } else {
    if (strcmp(line, "plugin=org.kde.plasma.systemtray") == 0)
      c->has_systray = 1;
  }
}

static void parse_plasmashellrc_line(const char *line, void *opaque) {
  sniPLASMA_PARSE_CTX *ctx = (sniPLASMA_PARSE_CTX *)opaque;
  if (line[0] == '[') {
    ctx->cur_id = -1;
    ctx->cur_is_defaults = 0;
    if (strncmp(line, "[PlasmaViews][Panel ", 20) == 0) {
      const char *num = line + 20;
      int id = 0;
      size_t digits = 0;
      while (num[digits] >= '0' && num[digits] <= '9') {
        id = id * 10 + (num[digits] - '0');
        digits++;
      }
      if (digits > 0 && num[digits] == ']') {
        const char *rest = num + digits + 1;
        if (rest[0] == '\0') {
          ctx->cur_id = id;
          ctx->cur_is_defaults = 0;
        } else if (strcmp(rest, "[Defaults]") == 0) {
          ctx->cur_id = id;
          ctx->cur_is_defaults = 1;
        }
      }
    }
    return;
  }

  if (ctx->cur_id < 0)
    return;
  sniPLASMA_CONT *c = find_cont(ctx->conts, ctx->count, ctx->cur_id);
  if (!c)
    return;

  if (ctx->cur_is_defaults) {
    if (strncmp(line, "thickness=", 10) == 0) {
      int t = atoi(line + 10);
      if (t > 0 && c->thickness == 0)
        c->thickness = t;
    }
  } else {
    if (strncmp(line, "floating=", 9) == 0) {
      c->floating = atoi(line + 9) != 0 ? 1 : 0;
    } else if (strncmp(line, "panelVisibility=", 16) == 0) {
      c->visibility = atoi(line + 16);
    } else if (strncmp(line, "thickness=", 10) == 0) {
      int t = atoi(line + 10);
      if (t > 0)
        c->thickness = t;
    }
  }
}

static const sniPLASMA_CONT *select_plasma_panel(const sniPLASMA_PARSE_CTX *ctx,
                                                 sniPANEL_EDGE *edge_out) {
  sniPANEL_EDGE tmp = SNI_PANEL_BOTTOM;
  /* Priority 1: panel + systray on screen 0 */
  for (size_t i = 0; i < ctx->count; i++) {
    const sniPLASMA_CONT *c = &ctx->conts[i];
    if (c->is_panel && c->has_systray && c->last_screen == 0 &&
        plasma_loc_to_edge(c->location, &tmp)) {
      *edge_out = tmp;
      return c;
    }
  }
  /* Priority 2: any panel + systray */
  for (size_t i = 0; i < ctx->count; i++) {
    const sniPLASMA_CONT *c = &ctx->conts[i];
    if (c->is_panel && c->has_systray &&
        plasma_loc_to_edge(c->location, &tmp)) {
      *edge_out = tmp;
      return c;
    }
  }
  /* Priority 3: any containment with systray */
  for (size_t i = 0; i < ctx->count; i++) {
    const sniPLASMA_CONT *c = &ctx->conts[i];
    if (c->has_systray && plasma_loc_to_edge(c->location, &tmp)) {
      *edge_out = tmp;
      return c;
    }
  }
  /* Priority 4: panel on screen 0 */
  for (size_t i = 0; i < ctx->count; i++) {
    const sniPLASMA_CONT *c = &ctx->conts[i];
    if (c->is_panel && c->last_screen == 0 &&
        plasma_loc_to_edge(c->location, &tmp)) {
      *edge_out = tmp;
      return c;
    }
  }
  /* Priority 5: any panel */
  for (size_t i = 0; i < ctx->count; i++) {
    const sniPLASMA_CONT *c = &ctx->conts[i];
    if (c->is_panel && plasma_loc_to_edge(c->location, &tmp)) {
      *edge_out = tmp;
      return c;
    }
  }
  return NULL;
}

int sni_parse_plasma_panel_geometry_files(const char *appletsrc_path,
                                          const char *plasmashellrc_path,
                                          sniPANEL_GEOMETRY *out) {
  if (!appletsrc_path || !appletsrc_path[0] || !out)
    return 0;

  sniPLASMA_PARSE_CTX ctx;
  memset(&ctx, 0, sizeof(ctx));
  ctx.cur_id = -1;

  if (!sni_stream_lines(appletsrc_path, parse_appletsrc_line, &ctx))
    return 0;

  if (plasmashellrc_path && plasmashellrc_path[0]) {
    ctx.cur_id = -1;
    ctx.cur_is_defaults = 0;
    (void)sni_stream_lines(plasmashellrc_path, parse_plasmashellrc_line, &ctx);
  }

  sniPANEL_EDGE edge = SNI_PANEL_BOTTOM;
  const sniPLASMA_CONT *chosen = select_plasma_panel(&ctx, &edge);
  if (!chosen)
    return 0;

  memset(out, 0, sizeof(*out));
  out->edge = edge;
  out->panel_id = chosen->id;
  out->thickness = chosen->thickness;
  out->floating = chosen->floating;
  out->visibility = chosen->visibility;
  out->any_non_exclusive = (chosen->visibility != 0) ? 1 : 0;
  out->from_plasma = 1;

  for (size_t i = 0; i < ctx.count; i++) {
    const sniPLASMA_CONT *c = &ctx.conts[i];
    sniPANEL_EDGE ce = SNI_PANEL_BOTTOM;
    if (!c->has_systray || !plasma_loc_to_edge(c->location, &ce) || ce != edge)
      continue;
    if (c->visibility != 0)
      out->any_non_exclusive = 1;
    if (out->thickness == 0 && c->thickness > 0) {
      out->thickness = c->thickness;
      out->floating = c->floating;
    }
  }
  return 1;
}

int sni_parse_plasma_panel_edge_file(const char *path,
                                     sniPANEL_EDGE *edge_out) {
  if (!path || !path[0] || !edge_out)
    return 0;
  sniPANEL_GEOMETRY geom;
  if (!sni_parse_plasma_panel_geometry_files(path, NULL, &geom))
    return 0;
  *edge_out = geom.edge;
  return 1;
}

void sni_detect_panel_geometry(int top_inset, int bottom_inset, int left_inset,
                               int right_inset, sniPANEL_GEOMETRY *out) {
  if (!out)
    return;
  memset(out, 0, sizeof(*out));
  out->edge = SNI_PANEL_BOTTOM;

  char cfg_dir[384];
  if (sni_resolve_config_dir(cfg_dir, sizeof(cfg_dir))) {
    char applets[512];
    char shellrc[512];
    int n1 = printf_sn(applets, sizeof(applets),
                       "%s/plasma-org.kde.plasma.desktop-appletsrc", cfg_dir);
    int n2 =
        printf_sn(shellrc, sizeof(shellrc), "%s/plasmashellrc", cfg_dir);
    if (n1 > 0 && (size_t)n1 < sizeof(applets) &&
        sni_parse_plasma_panel_geometry_files(
            applets, (n2 > 0 && (size_t)n2 < sizeof(shellrc)) ? shellrc : NULL,
            out)) {
      return;
    }
  }

  int best = 0;
  sniPANEL_EDGE edge = SNI_PANEL_BOTTOM;
  if (top_inset > best) {
    best = top_inset;
    edge = SNI_PANEL_TOP;
  }
  if (bottom_inset > best) {
    best = bottom_inset;
    edge = SNI_PANEL_BOTTOM;
  }
  if (left_inset > best) {
    best = left_inset;
    edge = SNI_PANEL_LEFT;
  }
  if (right_inset > best) {
    best = right_inset;
    edge = SNI_PANEL_RIGHT;
  }
  if (best > 0) {
    out->edge = edge;
    return;
  }

  const char *desktop = getenv("XDG_CURRENT_DESKTOP");
  if (desktop && strstr(desktop, "GNOME") != NULL)
    out->edge = SNI_PANEL_TOP;
  else
    out->edge = SNI_PANEL_BOTTOM;
}

sniPANEL_EDGE sni_detect_panel_edge(int top_inset, int bottom_inset,
                                    int left_inset, int right_inset) {
  sniPANEL_GEOMETRY geom;
  sni_detect_panel_geometry(top_inset, bottom_inset, left_inset, right_inset,
                            &geom);
  return geom.edge;
}

static void sni_ensure_parent_dirs(const char *file_path) {
  if (!file_path || !file_path[0])
    return;
  char dir[512];
  sni_copy_str(dir, sizeof(dir), file_path);
  char *slash = strrchr(dir, '/');
  if (!slash || slash == dir)
    return;
  *slash = '\0';
  for (char *p = dir + 1; *p; p++) {
    if (*p == '/') {
      *p = '\0';
      (void)mkdir(dir, 0700);
      *p = '/';
    }
  }
  (void)mkdir(dir, 0700);
}

int sni_config_path(char *out, size_t out_sz) {
  if (!out || out_sz == 0)
    return ERR_INVALID_ARGS;
  char cfg_dir[384];
  if (!sni_resolve_config_dir(cfg_dir, sizeof(cfg_dir)))
    return ERR_MISSING;
  int n = printf_sn(out, out_sz, "%s/x3d-toggle/sni.conf", cfg_dir);
  return (n > 0 && (size_t)n < out_sz) ? ERR_SUCCESS : ERR_LONG;
}

typedef struct {
  int in_sni_section;
  sniTHEME_MODE mode;
} sniCONFIG_PARSE_CTX;

static void parse_sni_config_line(const char *line, void *opaque) {
  sniCONFIG_PARSE_CTX *ctx = (sniCONFIG_PARSE_CTX *)opaque;
  while (*line == ' ' || *line == '\t')
    line++;
  if (!line[0] || line[0] == '#' || line[0] == ';')
    return;
  if (line[0] == '[') {
    ctx->in_sni_section = (strcmp(line, "[sni]") == 0);
    return;
  }
  if (!ctx->in_sni_section)
    return;

  const char *eq = strchr(line, '=');
  if (!eq || eq == line)
    return;
  const char *kend = eq;
  while (kend > line && (kend[-1] == ' ' || kend[-1] == '\t'))
    kend--;
  size_t klen = (size_t)(kend - line);
  if (klen != 10 || strncmp(line, "theme_mode", 10) != 0)
    return;

  const char *val = eq + 1;
  while (*val == ' ' || *val == '\t')
    val++;
  size_t vlen = strlen(val);
  while (vlen > 0 && (val[vlen - 1] == ' ' || val[vlen - 1] == '\t'))
    vlen--;
  if (vlen >= 2 && ((val[0] == '"' && val[vlen - 1] == '"') ||
                    (val[0] == '\'' && val[vlen - 1] == '\''))) {
    val++;
    vlen -= 2;
  }
  if ((vlen == 4 && strncmp(val, "user", 4) == 0) ||
      (vlen == 1 && val[0] == '1')) {
    ctx->mode = SNI_THEME_USER;
  } else if ((vlen == 6 && strncmp(val, "system", 6) == 0) ||
             (vlen == 1 && val[0] == '0')) {
    ctx->mode = SNI_THEME_SYSTEM;
  }
}

sniTHEME_MODE sni_config_load_theme_mode(const char *path_override) {
  char path[512];
  if (path_override && path_override[0]) {
    sni_copy_str(path, sizeof(path), path_override);
  } else if (sni_config_path(path, sizeof(path)) != ERR_SUCCESS) {
    return SNI_THEME_SYSTEM;
  }

  sniCONFIG_PARSE_CTX ctx;
  ctx.in_sni_section = 0;
  ctx.mode = SNI_THEME_SYSTEM;
  (void)sni_stream_lines(path, parse_sni_config_line, &ctx);
  return ctx.mode;
}

int sni_config_save_theme_mode(const char *path_override, sniTHEME_MODE mode) {
  char path[512];
  if (path_override && path_override[0]) {
    sni_copy_str(path, sizeof(path), path_override);
  } else {
    int rc = sni_config_path(path, sizeof(path));
    if (rc != ERR_SUCCESS)
      return rc;
  }

  sni_ensure_parent_dirs(path);

  char tmp[576];
  int tlen = printf_sn(tmp, sizeof(tmp), "%s.tmp.%d", path, (int)getpid());
  if (tlen <= 0 || (size_t)tlen >= sizeof(tmp))
    return ERR_LONG;

  char body[96];
  const char *mode_str = (mode == SNI_THEME_USER) ? "user" : "system";
  int blen =
      printf_sn(body, sizeof(body), "[sni]\ntheme_mode = \"%s\"\n", mode_str);
  if (blen <= 0 || (size_t)blen >= sizeof(body))
    return ERR_LONG;

  int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (fd < 0)
    return ERR_IO;
  ssize_t written = write(fd, body, (size_t)blen);
  if (written != blen || close(fd) != 0 || chmod(tmp, 0600) != 0 ||
      rename(tmp, path) != 0) {
    (void)unlink(tmp);
    return ERR_IO;
  }
  return ERR_SUCCESS;
}

int sni_autostart_path(char *out, size_t out_sz) {
  if (!out || out_sz == 0)
    return ERR_INVALID_ARGS;
  char cfg_dir[384];
  if (!sni_resolve_config_dir(cfg_dir, sizeof(cfg_dir)))
    return ERR_MISSING;
  int n =
      printf_sn(out, out_sz, "%s/autostart/x3d-toggle-sni.desktop", cfg_dir);
  return (n > 0 && (size_t)n < out_sz) ? ERR_SUCCESS : ERR_LONG;
}

typedef struct {
  int in_entry;
  int hidden;
  int gnome_disabled;
} sniAUTOSTART_PARSE_CTX;

static void parse_autostart_line(const char *line, void *opaque) {
  sniAUTOSTART_PARSE_CTX *ctx = (sniAUTOSTART_PARSE_CTX *)opaque;
  while (*line == ' ' || *line == '\t')
    line++;
  if (!line[0] || line[0] == '#' || line[0] == ';')
    return;
  if (line[0] == '[') {
    ctx->in_entry = (strcmp(line, "[Desktop Entry]") == 0);
    return;
  }
  if (!ctx->in_entry)
    return;

  const char *eq = strchr(line, '=');
  if (!eq || eq == line)
    return;
  const char *kend = eq;
  while (kend > line && (kend[-1] == ' ' || kend[-1] == '\t'))
    kend--;
  size_t klen = (size_t)(kend - line);

  const char *val = eq + 1;
  while (*val == ' ' || *val == '\t')
    val++;
  size_t vlen = strlen(val);
  while (vlen > 0 && (val[vlen - 1] == ' ' || val[vlen - 1] == '\t'))
    vlen--;

  if (klen == 6 && strncmp(line, "Hidden", 6) == 0) {
    if ((vlen == 4 && strncasecmp(val, "true", 4) == 0) ||
        (vlen == 1 && val[0] == '1'))
      ctx->hidden = 1;
    else if ((vlen == 5 && strncasecmp(val, "false", 5) == 0) ||
             (vlen == 1 && val[0] == '0'))
      ctx->hidden = 0;
  } else if (klen == 25 &&
             strncmp(line, "X-GNOME-Autostart-enabled", 25) == 0) {
    if ((vlen == 5 && strncasecmp(val, "false", 5) == 0) ||
        (vlen == 1 && val[0] == '0'))
      ctx->gnome_disabled = 1;
    else if ((vlen == 4 && strncasecmp(val, "true", 4) == 0) ||
             (vlen == 1 && val[0] == '1'))
      ctx->gnome_disabled = 0;
  }
}

int sni_autostart_is_enabled(const char *path_override) {
  char path[512];
  if (path_override && path_override[0]) {
    sni_copy_str(path, sizeof(path), path_override);
  } else if (sni_autostart_path(path, sizeof(path)) != ERR_SUCCESS) {
    return 0;
  }

  struct stat st;
  if (lstat(path, &st) != 0 || !S_ISREG(st.st_mode))
    return 0;

  sniAUTOSTART_PARSE_CTX ctx;
  ctx.in_entry = 0;
  ctx.hidden = 0;
  ctx.gnome_disabled = 0;
  if (!sni_stream_lines(path, parse_autostart_line, &ctx))
    return 0;
  return (!ctx.hidden && !ctx.gnome_disabled) ? 1 : 0;
}

static const char *sni_autostart_resolve_exec(const char *preferred_backend) {
  if (preferred_backend && strcmp(preferred_backend, "gtk4") == 0) {
    if (access("/usr/bin/x3d-toggle-gtk4", X_OK) == 0)
      return "/usr/bin/x3d-toggle-gtk4 --tray";
    if (access("/usr/bin/x3d-toggle-qt6", X_OK) == 0)
      return "/usr/bin/x3d-toggle-qt6 --tray";
    return "/usr/bin/x3d-toggle-gtk4 --tray";
  }
  if (access("/usr/bin/x3d-toggle-qt6", X_OK) == 0)
    return "/usr/bin/x3d-toggle-qt6 --tray";
  if (access("/usr/bin/x3d-toggle-gtk4", X_OK) == 0)
    return "/usr/bin/x3d-toggle-gtk4 --tray";
  return "/usr/bin/x3d-toggle-qt6 --tray";
}

int sni_autostart_set_enabled(const char *path_override, int enabled,
                              const char *preferred_backend) {
  char path[512];
  if (path_override && path_override[0]) {
    sni_copy_str(path, sizeof(path), path_override);
  } else {
    int rc = sni_autostart_path(path, sizeof(path));
    if (rc != ERR_SUCCESS)
      return rc;
  }

  struct stat st;
  if (!enabled) {
    if (lstat(path, &st) != 0)
      return errno == ENOENT ? ERR_SUCCESS : ERR_IO;
    if (S_ISLNK(st.st_mode) || S_ISDIR(st.st_mode))
      return ERR_IO;
    return (unlink(path) == 0 || errno == ENOENT) ? ERR_SUCCESS : ERR_IO;
  }

  sni_ensure_parent_dirs(path);
  char dir[512];
  sni_copy_str(dir, sizeof(dir), path);
  char *slash = strrchr(dir, '/');
  if (slash && slash > dir) {
    *slash = '\0';
    struct stat pst;
    if (stat(dir, &pst) != 0 || !S_ISDIR(pst.st_mode))
      return ERR_IO;
  }

  if (lstat(path, &st) == 0 && (S_ISLNK(st.st_mode) || S_ISDIR(st.st_mode)))
    return ERR_IO;

  const char *exec_cmd = sni_autostart_resolve_exec(preferred_backend);
  char body[512];
  int blen = printf_sn(body, sizeof(body),
                       "[Desktop Entry]\n"
                       "Type=Application\n"
                       "Name=X3D Toggle System Tray\n"
                       "Comment=AMD 3D V-Cache Optimizer Status Notifier\n"
                       "Exec=%s\n"
                       "Icon=x3d-toggle-symbolic\n"
                       "Terminal=false\n"
                       "NoDisplay=true\n"
                       "Hidden=false\n"
                       "X-GNOME-Autostart-enabled=true\n",
                       exec_cmd);
  if (blen <= 0 || (size_t)blen >= sizeof(body))
    return ERR_LONG;

  char tmp[576];
  int tlen = printf_sn(tmp, sizeof(tmp), "%s.tmp.%d", path, (int)getpid());
  if (tlen <= 0 || (size_t)tlen >= sizeof(tmp))
    return ERR_LONG;

  int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (fd < 0)
    return ERR_IO;
  ssize_t written = write(fd, body, (size_t)blen);
  if (written != blen || close(fd) != 0 || chmod(tmp, 0600) != 0 ||
      rename(tmp, path) != 0) {
    (void)unlink(tmp);
    return ERR_IO;
  }
  return ERR_SUCCESS;
}

int sni_plasmoid_lock_path(char *out, size_t out_sz) {
  if (!out || out_sz == 0)
    return ERR_INVALID_ARGS;
  const char *runtime = getenv("XDG_RUNTIME_DIR");
  int n = 0;
  if (runtime && runtime[0]) {
    n = printf_sn(out, out_sz, "%s/x3d-toggle/plasmoid.lock", runtime);
  } else {
    n = printf_sn(out, out_sz, "/tmp/x3d-toggle-%lu/plasmoid.lock",
                  (unsigned long)geteuid());
  }
  return (n > 0 && (size_t)n < out_sz) ? ERR_SUCCESS : ERR_LONG;
}

int sni_plasmoid_lock_acquire(void) {
  char path[256];
  if (sni_plasmoid_lock_path(path, sizeof(path)) != ERR_SUCCESS)
    return -1;
  sni_ensure_parent_dirs(path);
  int fd = open(path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
  if (fd < 0)
    return -1;
  if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
    close(fd);
    return -1;
  }
  return fd;
}

void sni_plasmoid_lock_release(int fd) {
  if (fd < 0)
    return;
  char path[256];
  if (sni_plasmoid_lock_path(path, sizeof(path)) == ERR_SUCCESS)
    (void)unlink(path);
  (void)flock(fd, LOCK_UN);
  close(fd);
}

int sni_plasmoid_is_active(void) {
  char path[256];
  if (sni_plasmoid_lock_path(path, sizeof(path)) != ERR_SUCCESS)
    return 0;
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return 0;
  if (flock(fd, LOCK_EX | LOCK_NB) == 0) {
    (void)flock(fd, LOCK_UN);
    close(fd);
    return 0;
  }
  int locked = (errno == EWOULDBLOCK || errno == EAGAIN) ? 1 : 0;
  close(fd);
  return locked;
}
