/* Master CLI Dialog Controller for the X3D Toggle Project
 * `dialog.c`
 * Implements the MVC-compliant View (Monitor Loop) and Controller (Dispatcher)
 * for the standalone status window.
 */

#include "config.h"
#include "xui.h"
#include "cli.h"
#include "ipc.h"
#include "irq.h"
#include "status.h"
#include "xui_adapter.h"

typedef enum {
  STATUS_HUMAN = 0,
  STATUS_JSON,
  STATUS_PORCELAIN
} StatusFormat;

static volatile sig_atomic_t watch_stop = 0;

static StatusFormat status_format(int argc, char *argv[]) {
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--json") == 0)
      return STATUS_JSON;
    if (strcmp(argv[i], "--porcelain") == 0)
      return STATUS_PORCELAIN;
  }
  if (!isatty(FILENO_STDOUT) || !isatty(FILENO_STDIN))
    return STATUS_PORCELAIN;
  return STATUS_HUMAN;
}

static void json_string(const char *value) {
  static const char hex[] = "0123456789abcdef";
  write(1, "\"", 1);
  if (value) {
    for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
      switch (*p) {
      case '"':
        write(1, "\\\"", 2);
        break;
      case '\\':
        write(1, "\\\\", 2);
        break;
      case '\n':
        write(1, "\\n", 2);
        break;
      case '\r':
        write(1, "\\r", 2);
        break;
      case '\t':
        write(1, "\\t", 2);
        break;
      default:
        if (*p < 0x20) {
          char esc[] = {'\\', 'u', '0', '0', hex[(*p >> 4) & 0x0f],
                        hex[*p & 0x0f]};
          write(1, esc, sizeof(esc));
        } else {
          write(1, p, 1);
        }
      }
    }
  }
  write(1, "\"", 1);
}

static void json_field(int *first, const char *key, const char *value) {
  if (!*first)
    write(1, ",", 1);
  *first = 0;
  json_string(key);
  write(1, ":", 1);
  json_string(value);
}

static void json_bool_field(int *first, const char *key, int value) {
  if (!*first)
    write(1, ",", 1);
  *first = 0;
  json_string(key);
  write(1, ":", 1);
  if (value)
    write(1, "true", 4);
  else
    write(1, "false", 5);
}

static void status_print_json(const Status *st, const char *bpf_health,
                              const char *gpu_irq, const char *irqbal) {
  int first = 1;
  write(1, "{", 1);
  json_field(&first, "service", st->d_mode);
  json_field(&first, "runtime_state", st->runtime_state);
  json_field(&first, "ipc", st->ipc_status);
  json_field(&first, "ebpf", bpf_health);
  json_field(&first, "scheduler", st->ebpf_status);
  json_field(&first, "vcache", st->c_mode);
  json_field(&first, "boost", st->st_buff);
  json_field(&first, "ccd", st->ccd_state);
  json_field(&first, "ccd0", st->st_buff_ccd0);
  json_field(&first, "ccd1", st->st_buff_ccd1);
  json_field(&first, "driver", st->d_buff);
  json_field(&first, "epp", st->epp);
  json_field(&first, "governor", st->gov);
  json_field(&first, "smt", st->smt);
  json_field(&first, "platform", st->plat);
  json_field(&first, "gpu_irq_steering", gpu_irq);
  json_field(&first, "irqbalance", irqbal);
  json_bool_field(&first, "irqbalance_active", st->conflicts.irqbalance_active);
  json_bool_field(&first, "ananicy_cpp_active",
                  st->conflicts.ananicy_cpp_active);
  json_bool_field(&first, "gamemode_renice_active",
                  st->conflicts.gamemode_renice_active);
  json_bool_field(&first, "sched_ext_supported", st->sched_ext.supported);
  json_bool_field(&first, "sched_ext_active", st->sched_ext.active);
  json_bool_field(&first, "sched_ext_partial", st->sched_ext.partial);
  json_field(&first, "sched_ext_ops",
             st->sched_ext.active ? st->sched_ext.ops : "");
  char refresh[32];
  printf_sn(refresh, sizeof(refresh), "%.1f", st->refresh_interval);
  json_field(&first, "refresh_interval", refresh);
  write(1, "}\n", 2);
}

static void status_print_porcelain(const Status *st, const char *bpf_health,
                                   const char *gpu_irq, const char *irqbal) {
  static const char *const keys[] = {
      "service",  "runtime_state", "ipc",      "ebpf",
      "scheduler","vcache",        "boost",    "ccd",
      "ccd0",     "ccd1",          "driver",   "epp",
      "governor", "smt",           "platform", "gpu_irq_steering",
      "irqbalance"};
  const char *values[] = {
      st->d_mode,       st->runtime_state, st->ipc_status, bpf_health,
      st->ebpf_status,  st->c_mode,       st->st_buff,   st->ccd_state,
      st->st_buff_ccd0, st->st_buff_ccd1, st->d_buff,    st->epp,
      st->gov,          st->smt,          st->plat,      gpu_irq,
      irqbal};
  char line[512];
  char refresh[32];
  printf_sn(refresh, sizeof(refresh), "%.1f", st->refresh_interval);
  for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
    int len = printf_sn(line, sizeof(line), "%s=%s\n", keys[i], values[i]);
    write(1, line, (size_t)len);
  }
  int len = printf_sn(line, sizeof(line),
                      "irqbalance_active=%d\n"
                      "ananicy_cpp_active=%d\n"
                      "gamemode_renice_active=%d\n"
                      "sched_ext_supported=%d\n"
                      "sched_ext_active=%d\n"
                      "sched_ext_partial=%d\n"
                      "sched_ext_ops=%s\n"
                      "refresh_interval=%s\n",
                      st->conflicts.irqbalance_active,
                      st->conflicts.ananicy_cpp_active,
                      st->conflicts.gamemode_renice_active,
                      st->sched_ext.supported, st->sched_ext.active,
                      st->sched_ext.partial,
                      st->sched_ext.active ? st->sched_ext.ops : "", refresh);
  write(1, line, (size_t)len);
}

static void watch_signal(int signum) {
  (void)signum;
  watch_stop = 1;
}

static void wire_print_porcelain(const char *payload) {
  const char *p = payload;
  while (p && *p) {
    const char *eq = strchr(p, '=');
    const char *end = strchr(p, '|');
    if (!eq || (end && eq > end))
      break;
    for (const char *q = p; q < eq; q++) {
      char c = (*q >= 'A' && *q <= 'Z') ? (char)(*q - 'A' + 'a') : *q;
      write(1, &c, 1);
    }
    write(1, "=", 1);
    const char *value_end = end ? end : p + strlen(p);
    write(1, eq + 1, (size_t)(value_end - (eq + 1)));
    write(1, "\n", 1);
    if (!end)
      break;
    p = end + 1;
  }
}

static void wire_print_json(const char *payload) {
  static const char prefix[] = "{\"type\":\"status\"";
  write(1, prefix, sizeof(prefix) - 1);
  int first = 0;
  const char *p = payload;
  while (p && *p) {
    const char *eq = strchr(p, '=');
    const char *end = strchr(p, '|');
    if (!eq || (end && eq > end))
      break;

    char key[64];
    size_t key_len = (size_t)(eq - p);
    if (key_len >= sizeof(key))
      key_len = sizeof(key) - 1;
    for (size_t i = 0; i < key_len; i++)
      key[i] = (p[i] >= 'A' && p[i] <= 'Z') ? (char)(p[i] - 'A' + 'a')
                                            : p[i];
    key[key_len] = '\0';

    const char *value_end = end ? end : p + strlen(p);
    char value[512];
    size_t value_len = (size_t)(value_end - (eq + 1));
    if (value_len >= sizeof(value))
      value_len = sizeof(value) - 1;
    memcpy(value, eq + 1, value_len);
    value[value_len] = '\0';
    json_field(&first, key, value);
    if (!end)
      break;
    p = end + 1;
  }
  write(1, "}\n", 2);
}

static void watch_print_error(StatusFormat format, int error) {
  if (format != STATUS_JSON && format != STATUS_PORCELAIN)
    return;
  char line[160];
  int len;
  if (format == STATUS_JSON) {
    len = printf_sn(
        line, sizeof(line),
        "{\"type\":\"error\",\"ipc\":\"SOCKET OFFLINE\",\"code\":%d}\n",
        error);
  } else {
    len = printf_sn(line, sizeof(line),
                    "type=error\nipc=SOCKET OFFLINE\ncode=%d\n", error);
  }
  if (len > 0)
    write(1, line, (size_t)len);
}

static int dialog_open(void) {
  int fd = open("/proc", O_RDONLY);
  if (fd < 0)
    return 0;

  char buf[4096];
  int nread;
  int found = 0;

  while ((nread = getdents64(fd, (struct linux_dirent64 *)buf, sizeof(buf))) >
         0) {
    for (int bpos = 0; bpos < nread;) {
      struct linux_dirent64 *d = (struct linux_dirent64 *)(buf + bpos);
      if (d->d_name[0] >= '0' && d->d_name[0] <= '9') {
        char path[256], cmdline[256];
        printf_sn(path, sizeof(path), "/proc/%s/cmdline", d->d_name);
        int cfd = open(path, O_RDONLY);
        if (cfd >= 0) {
          ssize_t n = read(cfd, cmdline, sizeof(cmdline) - 1);
          if (n > 0) {
            cmdline[n] = '\0';
            for (int i = 0; i < n - 1; i++)
              if (cmdline[i] == '\0')
                cmdline[i] = ' ';
            if (strstr(cmdline, "x3d-toggle monitor"))
              found = 1;
          }
          close(cfd);
        }
      }
      if (found)
        break;
      bpos += d->d_reclen;
    }
    if (found)
      break;
  }
  close(fd);
  return found;
}

int cli_status_monitor(int argc, char *argv[]) {
  (void)argc;
  (void)argv;
  RuntimeConfig cfg;
  config_load(&cfg);

  Status st;

  int tty = isatty(FILENO_STDOUT);
  if (tty)
    write(1, "\x1b[?25l", 6);

  while (1) {
    if (service_status(&st) != 0) {
      break;
    }

    if (tty)
      write(1, "\x1b[H\x1b[2J", 7);

    printf_br();
    const char *bpf_health = diag_ebpf();
    int use_emoji = xui_use_emoji();

    if (use_emoji) {
      printf_step(
          "${COLOR_CYAN}%s${COLOR_RESET}  Service Status: ${COLOR_CYAN}%s",
          st.d_icon, st.d_mode);
      printf_step("${TOOLS}  IPC Status:     ${COLOR_CYAN}%s", st.ipc_status);
      printf_step("${SCHED}  eBPF Health:    ${COLOR_CYAN}%s", bpf_health);
      printf_step("${SCHED}  Scheduler Mode: ${COLOR_CYAN}%s", st.ebpf_status);
      printf_step("===========================================");
      printf_step("${COLOR_CYAN}%s  v-Cache Mode:   ${COLOR_CYAN}%s", st.c_icon,
                  st.c_mode);
      printf_step("${BOOST}  Boost Mode:     ${COLOR_CYAN}%s", st.st_buff);
      printf_step("${COLOR_CYAN}%s  CCD State:      ${COLOR_CYAN}%s", st.ccd_icon,
                  st.ccd_state);
      printf_br();
      printf_step("${CCD0}  CCD0 Status:    ${COLOR_CYAN}%s", st.st_buff_ccd0);
      printf_step("${CCD1}  CCD1 Status:    ${COLOR_CYAN}%s", st.st_buff_ccd1);
      printf_step("===========================================");
      printf_step("${DRIVER}  Driver Mode:    ${COLOR_CYAN}%s", st.d_buff);
      printf_step("${EPP}  EPP Profile:    ${COLOR_CYAN}%s", st.epp);
      printf_step("${GOV}  Governor:       ${COLOR_CYAN}%s", st.gov);
      printf_br();
      printf_step("${SMT}  SMT Status:     ${COLOR_CYAN}%s", st.smt);
      printf_step("${PLAT}  Platform:       ${COLOR_CYAN}%s", st.plat);
    } else {
      printf_step("Service Status: ${COLOR_CYAN}%s", st.d_mode);
      printf_step("IPC Status:     ${COLOR_CYAN}%s", st.ipc_status);
      printf_step("eBPF Health:    ${COLOR_CYAN}%s", bpf_health);
      printf_step("Scheduler Mode: ${COLOR_CYAN}%s", st.ebpf_status);
      printf_step("===========================================");
      printf_step("v-Cache Mode:   ${COLOR_CYAN}%s", st.c_mode);
      printf_step("Boost Mode:     ${COLOR_CYAN}%s", st.st_buff);
      printf_step("CCD State:      ${COLOR_CYAN}%s", st.ccd_state);
      printf_br();
      printf_step("CCD0 Status:    ${COLOR_CYAN}%s", st.st_buff_ccd0);
      printf_step("CCD1 Status:    ${COLOR_CYAN}%s", st.st_buff_ccd1);
      printf_step("===========================================");
      printf_step("Driver Mode:    ${COLOR_CYAN}%s", st.d_buff);
      printf_step("EPP Profile:    ${COLOR_CYAN}%s", st.epp);
      printf_step("Governor:       ${COLOR_CYAN}%s", st.gov);
      printf_br();
      printf_step("SMT Status:     ${COLOR_CYAN}%s", st.smt);
      printf_step("Platform:       ${COLOR_CYAN}%s", st.plat);
    }
    printf_br();
    printf_step("2,${COLOR_DIM}(Heartbeat: %.1fs)", st.refresh_interval);

    long ns = (long)(st.refresh_interval * 1000000000.0);
    struct timespec ts;
    ts.tv_sec = (time_t)(st.refresh_interval);
    ts.tv_nsec = ns % 1000000000L;
    nanosleep(&ts, NULL);
  }

  if (tty)
    write(1, "\x1b[?25h", 6);
  return 0;
}

int cli_status_dialog(int argc, char *argv[]) {
  for (int i = 0; i < argc; i++) {
    if (strcmp(argv[i], "--loop") == 0) {
      return cli_status_monitor(argc, argv);
    }
  }

  if (dialog_open()) {
    journal_info(STATE_ACTIVE);
    return ERR_SUCCESS;
  }

  const char *terminals[] = {"konsole",   "gnome-terminal", "xfce4-terminal",
                             "alacritty", "kitty",          "xterm",
                             NULL};
  const char *term = NULL;

  for (int i = 0; terminals[i] != NULL; i++) {
    char path[128];
    const char *search_paths[] = {"/usr/bin/", "/bin/", "/usr/local/bin/"};
    for (int j = 0; j < 3; j++) {
      printf_sn(path, sizeof(path), "%s%s", search_paths[j], terminals[i]);
      if (access(path, X_OK) == 0) {
        term = terminals[i];
        break;
      }
    }
    if (term)
      break;
  }

  if (!term) {
    return cli_diag_status(argc, argv);
  }

  pid_t pid = fork();
  if (pid == 0) {
    char *env[] = {NULL};
    char *a[16];
    int idx = 0;
    char full_path[128];
    printf_sn(full_path, 128, "/usr/bin/%s", term);

    a[idx++] = (char *)term;
    if (strcmp(term, "konsole") == 0) {
      a[idx++] = (char *)"--qwindowgeometry";
      a[idx++] = (char *)"500x400";
      a[idx++] = (char *)"--title";
      a[idx++] = (char *)"X3D Status";
      a[idx++] = (char *)"-e";
      a[idx++] = (char *)"x3d-toggle";
      a[idx++] = (char *)"monitor";
      a[idx++] = (char *)"--loop";
    } else if (strcmp(term, "gnome-terminal") == 0) {
      a[idx++] = (char *)"--title=X3D Status";
      a[idx++] = (char *)"--geometry=50x15";
      a[idx++] = (char *)"--";
      a[idx++] = (char *)"x3d-toggle";
      a[idx++] = (char *)"monitor";
      a[idx++] = (char *)"--loop";
    } else {
      a[idx++] = (char *)"-T";
      a[idx++] = (char *)"X3D Status";
      a[idx++] = (char *)"-e";
      a[idx++] = (char *)"x3d-toggle";
      a[idx++] = (char *)"monitor";
      a[idx++] = (char *)"--loop";
    }
    a[idx] = NULL;
    execve(full_path, a, env);
    _exit(1);
  }

  printf_step("${ALRIGHT} Launching dynamic status monitor via %s...", term);
  return 0;
}

static void status_print_row_color(int show_emoji, const char *icon,
                                   const char *label, const char *color,
                                   const XuiStyle *style, const char *value) {
  const char *c = color ? color : "";
  const char *r = c[0] ? style->reset : "";
  if (show_emoji && icon && icon[0]) {
    printf_step("%s  %-16s %s%s%s%s", icon, label, c, value, r, style->br);
  } else {
    printf_step("%-16s %s%s%s%s", label, c, value, r, style->br);
  }
}

static void status_print_row(int show_emoji, const char *icon,
                             const char *label, const XuiStyle *style,
                             const char *value) {
  status_print_row_color(show_emoji, icon, label, style->cyan, style, value);
}

int cli_diag_status(int argc, char *argv[]) {
  int is_gui = 0;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--gui") == 0)
      is_gui = 1;
  }
  StatusFormat format = status_format(argc, argv);

  Status st;
  if (service_status(&st) != ERR_SUCCESS) {
    if (format == STATUS_JSON || format == STATUS_PORCELAIN)
      watch_print_error(format, ERR_STATUS);
    else
      journal_error(ERR_STATUS);
    return ERR_STATUS;
  }

  const char *bpf_health = diag_ebpf();
  char gpu_irq[64] = "UNAVAILABLE";
  int irqbal_active = st.conflicts.irqbalance_active;
  (void)irq_gpu_audit(gpu_irq, sizeof(gpu_irq), NULL);
  const char *irqbal =
      irqbal_active ? "ACTIVE (May Override Steering)" : "INACTIVE";
  if (format == STATUS_JSON) {
    status_print_json(&st, bpf_health, gpu_irq, irqbal);
    return ERR_SUCCESS;
  }
  if (format == STATUS_PORCELAIN) {
    status_print_porcelain(&st, bpf_health, gpu_irq, irqbal);
    return ERR_SUCCESS;
  }

  buffer_set();
  XuiStyle style = xui_adapter_style();
  int show_emoji = is_gui || xui_use_emoji();

  if (is_gui)
    printf_string("<html><pre>");

  status_print_row(show_emoji, st.d_icon, "Service Status:", &style, st.d_mode);
  status_print_row(show_emoji, TOOLS, "IPC Status:", &style, st.ipc_status);
  status_print_row(show_emoji, SCHED, "eBPF Health:", &style, bpf_health);
  status_print_row(show_emoji, SCHED, "Scheduler Mode:", &style,
                   st.ebpf_status);
  if (st.sched_ext.active) {
    char scx_line[160];
    const char *ops = st.sched_ext.ops[0] ? st.sched_ext.ops : "unknown";
    if (st.sched_ext.partial) {
      printf_sn(scx_line, sizeof(scx_line),
                "sched_ext (%s, Partial) [BORE Active for Fair Class]", ops);
      status_print_row_color(show_emoji, SCHED, "Host Scheduler:", style.cyan,
                             &style, scx_line);
    } else {
      printf_sn(scx_line, sizeof(scx_line),
                "sched_ext (%s) [BORE Bypassed]", ops);
      status_print_row_color(show_emoji, WARN, "Host Scheduler:", style.warn,
                             &style, scx_line);
    }
  }
  printf_step("========================================");
  status_print_row(show_emoji, st.c_icon, "v-Cache Mode:", &style, st.c_mode);
  status_print_row(show_emoji, BOOST, "Boost Mode:", &style, st.st_buff);
  status_print_row(show_emoji, st.ccd_icon, "CCD State:", &style, st.ccd_state);
  if (is_gui)
    printf_step("%s", style.br);
  else
    printf_br();
  status_print_row(show_emoji, CCD0, "CCD0 Status:", &style, st.st_buff_ccd0);
  status_print_row(show_emoji, CCD1, "CCD1 Status:", &style, st.st_buff_ccd1);
  printf_step("========================================");
  status_print_row(show_emoji, DRIVER, "Driver Mode:", &style, st.d_buff);
  status_print_row(show_emoji, EPP, "EPP Profile:", &style, st.epp);
  status_print_row(show_emoji, GOV, "Governor:", &style, st.gov);
  if (is_gui)
    printf_step("%s", style.br);
  else
    printf_br();
  status_print_row(show_emoji, SMT, "SMT Status:", &style, st.smt);
  status_print_row(show_emoji, PLAT, "Platform:", &style, st.plat);
  status_print_row(show_emoji, SHIELD, "GPU IRQs:", &style, gpu_irq);
  status_print_row_color(show_emoji, irqbal_active ? WARN : GEAR,
                         "IRQ Balance:",
                         irqbal_active ? style.warn : style.dim, &style,
                         irqbal);
  if (st.conflicts.ananicy_cpp_active) {
    status_print_row_color(show_emoji, WARN, "Ananicy-CPP:", style.warn,
                           &style,
                           "ACTIVE (May Override Nice/I/O Rules)");
  }
  if (st.conflicts.gamemode_renice_active) {
    status_print_row_color(show_emoji, WARN, "GameMode Renice:", style.warn,
                           &style,
                           "ACTIVE (May Override Process Nice)");
  }
  if (!is_gui) {
    printf_br();
    printf_step("To view list of commands, run: x3d-toggle help");
  }

  buffer_flush();

  if (is_gui)
    printf_string("</pre></html>");

  return ERR_SUCCESS;
}

int cli_status_watch(int argc, char *argv[]) {
  StatusFormat format = status_format(argc, argv);
  int fd = ipc_open_subscription("STATUS", IPC_IO_TIMEOUT_MS);
  if (fd < 0) {
    watch_print_error(format, fd);
    return fd;
  }

  struct sigaction action;
  struct sigaction previous_int;
  struct sigaction previous_term;
  memset(&action, 0, sizeof(action));
  action.sa_handler = watch_signal;
  sigemptyset(&action.sa_mask);
  sigaction(SIGINT, &action, &previous_int);
  sigaction(SIGTERM, &action, &previous_term);
  watch_stop = 0;

  while (!watch_stop) {
    struct pollfd pfd = {.fd = fd, .events = POLLIN, .revents = 0};
    int ready = poll(&pfd, 1, IPC_SUBSCRIBER_TIMEOUT_MS);
    if (watch_stop)
      break;
    if (ready == 0) {
      char snapshot[IPC_RESPONSE_MAX] = {0};
      if (ipc_socket_request("STATUS", snapshot, sizeof(snapshot),
                             IPC_IO_TIMEOUT_MS,
                             IPC_REQUEST_QUIET | IPC_REQUEST_NO_RECOVERY) !=
          ERR_SUCCESS) {
        watch_print_error(format, ERR_IPC);
        close(fd);
        sigaction(SIGINT, &previous_int, NULL);
        sigaction(SIGTERM, &previous_term, NULL);
        return ERR_IPC;
      }
      if (format == STATUS_JSON)
        wire_print_json(snapshot);
      else
        wire_print_porcelain(snapshot);
      continue;
    }
    if (ready < 0 || (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) {
      watch_print_error(format, ERR_IPC);
      close(fd);
      sigaction(SIGINT, &previous_int, NULL);
      sigaction(SIGTERM, &previous_term, NULL);
      return ERR_IPC;
    }

    char frame[IPC_RESPONSE_MAX];
    int read_rc =
        ipc_read_frame(fd, frame, sizeof(frame), IPC_IO_TIMEOUT_MS);
    if (read_rc != ERR_SUCCESS) {
      watch_print_error(format, read_rc);
      close(fd);
      sigaction(SIGINT, &previous_int, NULL);
      sigaction(SIGTERM, &previous_term, NULL);
      return read_rc;
    }
    const char *prefix = "EVENT STATUS ";
    if (strncmp(frame, prefix, strlen(prefix)) != 0)
      continue;
    char *payload = frame + strlen(prefix);
    payload[strcspn(payload, "\r\n")] = '\0';
    if (format == STATUS_JSON)
      wire_print_json(payload);
    else
      wire_print_porcelain(payload);
    if (format == STATUS_HUMAN)
      printf_br();
  }

  close(fd);
  sigaction(SIGINT, &previous_int, NULL);
  sigaction(SIGTERM, &previous_term, NULL);
  return ERR_SUCCESS;
}

int cli_status_owl(int argc, char *argv[]) {
  return cli_status_dialog(argc, argv);
}

/* end of DIALOG.C */
