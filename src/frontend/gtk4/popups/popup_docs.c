#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "popup_docs.h"

#include "error.h"
#include "libc.h"

static void close_window(gtkWIDGET *button, void *userdata) {
  (void)button;
  window_close(userdata);
}

/* ── 1. Hardware 'Dry Run' Validator PopUp ────────────────────── */

static const char *const k_dry_targets[] = {
    "mode cache",
    "mode frequency",
    "mode dual",
    "mode reset",
    "NET_APPLY_PRESET throughput",
    "SET_DYNAMIC_EPP 1",
    "SET_DMA_LATENCY 1",
    "UNIT_BOOT_ENABLE 1",
    "PROFILE load",
    "PROC_RULE apply",
    "EMERGENCY OVERRIDE",
};

typedef struct {
  gtkWINDOW *window;
  guiIPC *ipc;
  gtkWIDGET *dd_target;
  gtkWIDGET *text;
  gtkWIDGET *run_btn;
  size_t pending;
  bool closed;
} dryPOPUP;

static void close_dry(gtkWIDGET *button, void *userdata) {
  (void)button;
  dryPOPUP *popup = userdata;
  if (!popup)
    return;
  popup->closed = true;
  window_close(popup->window);
  if (popup->pending == 0)
    free(popup);
}

static void on_dry_result(const clientJOB_RESULT *result, void *userdata) {
  dryPOPUP *popup = userdata;
  if (!popup)
    return;
  if (popup->pending > 0)
    popup->pending--;
  if (popup->closed) {
    if (popup->pending == 0)
      free(popup);
    return;
  }
  widget_set_sensitive(popup->run_btn, true);
  widget_set_text(
      popup->text,
      result && result->error == ERR_SUCCESS && result->response[0]
          ? result->response
          : "Dry-run failed; no hardware or service state was changed.");
}

static void on_dry_run_clicked(gtkWIDGET *btn, void *userdata) {
  (void)btn;
  dryPOPUP *popup = userdata;
  if (!popup || popup->pending || !popup->ipc)
    return;
  unsigned idx = widget_get_selected(popup->dd_target);
  const char *target =
      idx < (sizeof(k_dry_targets) / sizeof(k_dry_targets[0]))
          ? k_dry_targets[idx]
          : "mode cache";
  char cmd[128];
  snprintf(cmd, sizeof(cmd), "DRY_RUN %s", target);
  widget_set_sensitive(popup->run_btn, false);
  widget_set_text(popup->text, "Simulating transition...");
  if (!client_queue_command(popup->ipc, 240, cmd, on_dry_result, popup)) {
    widget_set_sensitive(popup->run_btn, true);
    widget_set_text(popup->text, "Dry-run could not be queued.");
  } else {
    popup->pending++;
  }
}

void popup_docs_show_dry_run(gtkWINDOW *parent, guiIPC *ipc) {
  gtkWIDGET *body = NULL;
  gtkWINDOW *win = popups_create_shell(
      parent, "Hardware 'Dry Run' Validator", 600, 440, true, &body);
  if (!win || !body)
    return;

  dryPOPUP *popup = calloc(1, sizeof(*popup));
  if (!popup)
    return;
  popup->window = win;
  popup->ipc = ipc;

  popup->dd_target = control_dropdown_new(
      k_dry_targets, sizeof(k_dry_targets) / sizeof(k_dry_targets[0]));
  widget_set_expand(popup->dd_target, true, false);
  popup->run_btn = control_button_new("Simulate Transition");
  widget_set_css_class(popup->run_btn, "x3d-primary");
  widget_connect_clicked(popup->run_btn, on_dry_run_clicked, popup);

  gtkWIDGET *top = control_box_new(false, 10);
  widget_append(top, popup->dd_target);
  widget_append(top, popup->run_btn);
  widget_append(body, top);

  popup->text = control_text_view_new("Simulating transition...", false);
  widget_set_css_class(popup->text, "x3d-value");
  gtkWIDGET *scroll = control_scrolled_new(popup->text);
  widget_set_css_class(scroll, "x3d-extras-frame");
  widget_set_size_request(scroll, -1, 240);
  widget_append(body, scroll);

  gtkWIDGET *close_btn = control_button_new("Close");
  widget_set_css_class(close_btn, "x3d-cta-btn");
  widget_set_align(close_btn, CONTROL_ALIGN_END, CONTROL_ALIGN_CENTER);
  widget_connect_clicked(close_btn, close_dry, popup);
  widget_append(body, close_btn);

  window_present(win);
  on_dry_run_clicked(NULL, popup);
}

/* ── 2. Journal Maintenance PopUps ────────────────────────────── */

void popup_docs_show_journal_maint(gtkWINDOW *parent, bool rotate) {
  gtkWIDGET *body = NULL;
  gtkWINDOW *win = popups_create_shell(
      parent, rotate ? "Manual Log Rotation" : "Archive Session Logs", 460,
      240, true, &body);
  if (!win || !body)
    return;

  gtkWIDGET *card = card_current_new(
      rotate ? "MANUAL LOG ROTATION" : "ARCHIVE SESSION LOGS", false);
  gtkWIDGET *lbl = control_label_new(
      rotate
          ? "Manual journal rotation is managed by systemd-journald / runtime "
            "retention settings. Configure Retention Days and Max Size (MB) in "
            "Journal Rotation Settings."
          : "Session log archival is unavailable directly from the sandboxed "
            "GTK frontend; use `journalctl -u x3d-toggle.service` to export "
            "logs.");
  widget_append(card_current_body(card), lbl);
  widget_append(body, card);

  gtkWIDGET *close_btn = control_button_new("Close");
  widget_set_css_class(close_btn, "x3d-primary");
  widget_set_align(close_btn, CONTROL_ALIGN_END, CONTROL_ALIGN_CENTER);
  widget_connect_clicked(close_btn, close_window, win);
  widget_append(body, close_btn);

  window_present(win);
}

/* ── 3. Document Viewer PopUp ─────────────────────────────────── */

static void build_insults_text(char *out, size_t out_size) {
  char *src = malloc(65536);
  if (!src) {
    snprintf(out, out_size, "Unable to allocate insult buffer.");
    return;
  }
  if (!resource_read_text("/org/x3d-toggle/gui/misc.c", src, 65536)) {
    free(src);
    snprintf(out, out_size, "Great Book of Insults resource unavailable.");
    return;
  }

  size_t pos = 0;
  int hdr = snprintf(out, out_size,
                     "# X3D Toggle — The Great Book of Insults\n\n");
  if (hdr > 0 && (size_t)hdr < out_size)
    pos = (size_t)hdr;

  const char *arr = strstr(src, "insults[]");
  const char *p = arr ? strchr(arr, '{') : NULL;
  const char *end = p ? strstr(p, "};") : NULL;
  while (p && end && p < end) {
    const char *q1 = strchr(p, '"');
    if (!q1 || q1 >= end)
      break;
    q1++;
    char line[512];
    size_t lpos = 0;
    const char *cur = q1;
    while (cur < end && *cur && *cur != '"') {
      if (*cur == '\\' && cur + 1 < end) {
        cur++;
        char esc = *cur;
        if (esc == 'n')
          esc = ' ';
        else if (esc == 't')
          esc = ' ';
        if (lpos + 1 < sizeof(line))
          line[lpos++] = esc;
      } else {
        if (lpos + 1 < sizeof(line))
          line[lpos++] = *cur;
      }
      cur++;
    }
    line[lpos] = '\0';
    if (lpos > 0 && pos + lpos + 8 < out_size) {
      int w = snprintf(out + pos, out_size - pos, "- %s\n", line);
      if (w > 0 && pos + (size_t)w < out_size)
        pos += (size_t)w;
    }
    p = (cur < end && *cur == '"') ? cur + 1 : end;
  }
  free(src);
}

static void load_doc_into_view(gtkWIDGET *view, unsigned index) {
  if (!view)
    return;
  if (index == 1) {
    static const char k_help[] =
        "# X3D Toggle — Quick Help & Usage Guide\n\n"
        "- **Dashboard:** Live status widgets for Service, Hardware Modes, "
        "System Profile, and SMU/RAPL Power & Current telemetry.\n"
        "- **Staged Widgets:** Edit fields freely; click **Apply** to commit, "
        "**Cancel** to restore active runtime values, or **Default** to load "
        "stock values without committing.\n"
        "- **Immediate Widgets:** Hardware Modes & Lifecycle actions take "
        "effect immediately on press.\n"
        "- **Per-Process Policies:** Configure default `x3d-run` profiles "
        "(`gaming`, `unrestricted`, `frequency`, `workstation`) in **Profile "
        "Manager**.\n\n"
        "## CLI Quick Reference\n\n"
        "```bash\n"
        "x3d-toggle cache               # Prioritize 3D V-Cache CCD (Rabbit)\n"
        "x3d-toggle cache --no-irq      # Cache CCD without GPU IRQ steering\n"
        "x3d-toggle frequency           # Prioritize Frequency CCD (Cheetah)\n"
        "x3d-toggle dual                # Unpark both CCDs (Bear)\n"
        "x3d-toggle auto                # Return to native CPPC control\n"
        "x3d-toggle status              # Print live runtime service & CCD snapshot\n"
        "x3d-run --profile gaming -- %command%\n"
        "```\n";
    control_text_view_set_markdown(view, k_help);
    return;
  }

  char *buf = malloc(131072);
  if (!buf)
    return;

  if (index == 2) {
    build_insults_text(buf, 131072);
    control_text_view_set_markdown(view, buf);
    free(buf);
    return;
  }

  const char *res_path = "/org/x3d-toggle/gui/README.md";
  bool is_markdown = true;
  switch (index) {
  case 0:
    res_path = "/org/x3d-toggle/gui/README.md";
    break;
  case 3:
    res_path = "/org/x3d-toggle/gui/x3d-toggle.1.md";
    break;
  case 4:
    res_path = "/org/x3d-toggle/gui/ARCHITECTURE.md";
    break;
  case 5:
    res_path = "/org/x3d-toggle/gui/CUSTOM_CARDS.md";
    break;
  case 6:
    res_path = "/org/x3d-toggle/gui/DISCLAIMER";
    is_markdown = false;
    break;
  case 7:
    res_path = "/org/x3d-toggle/gui/LICENSE";
    is_markdown = false;
    break;
  default:
    break;
  }

  if (resource_read_text(res_path, buf, 131072)) {
    if (is_markdown)
      control_text_view_set_markdown(view, buf);
    else
      control_text_view_set_plain(view, buf);
  } else {
    control_text_view_set_plain(view, "Document resource not found.");
  }
  free(buf);
}

static void on_doc_dd_changed(gtkWIDGET *dd, void *userdata) {
  load_doc_into_view(userdata, widget_get_selected(dd));
}

void popup_docs_show_viewer(gtkWINDOW *parent) {
  static const char *const k_docs[] = {"README",
                                       "Help",
                                       "Great Book of Insults",
                                       "Manpage (x3d-toggle.1)",
                                       "Architecture",
                                       "Custom Cards",
                                       "Disclaimer",
                                       "License (GPLv3)"};
  gtkWIDGET *dd =
      control_dropdown_new(k_docs, sizeof(k_docs) / sizeof(k_docs[0]));
  gtkWIDGET *body = NULL;
  gtkWINDOW *win = window_new_with_header_widget(
      parent, "X3D Toggle — Document Viewer", 820, 620, false, dd, &body);
  if (!win || !body)
    return;

  gtkWIDGET *tv = control_text_view_new("", false);
  gtkWIDGET *scroll = control_scrolled_new(tv);
  widget_set_css_class(scroll, "x3d-extras-frame");
  widget_set_expand(scroll, true, true);
  widget_append(body, scroll);

  widget_connect_changed(dd, on_doc_dd_changed, tv);
  load_doc_into_view(tv, 0);
  window_present(win);
}

/* ── 4. Safe Fixed-Command Capture & File Tail Helpers ────────── */

static long long docs_now_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
    return 0;
  return (long long)ts.tv_sec * 1000LL + (long long)(ts.tv_nsec / 1000000L);
}

static int capture_fixed_cmd(const char *path, char *const argv[], char *out,
                             size_t out_size, int timeout_ms,
                             bool merge_stderr) {
  if (out && out_size > 0)
    out[0] = '\0';
  if (!path || path[0] != '/' || !argv || !argv[0] || access(path, X_OK) != 0)
    return -1;

  int fds[2];
  if (pipe(fds) != 0)
    return -1;

  pid_t pid = fork();
  if (pid < 0) {
    close(fds[0]);
    close(fds[1]);
    return -1;
  }
  if (pid == 0) {
    close(fds[0]);
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      if (!merge_stderr)
        dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO)
        close(devnull);
    }
    dup2(fds[1], STDOUT_FILENO);
    if (merge_stderr)
      dup2(fds[1], STDERR_FILENO);
    if (fds[1] > STDERR_FILENO)
      close(fds[1]);
    execv(path, argv);
    _exit(127);
  }
  close(fds[1]);

  int flags = fcntl(fds[0], F_GETFL, 0);
  if (flags >= 0)
    (void)fcntl(fds[0], F_SETFL, flags | O_NONBLOCK);

  size_t total = 0;
  long long deadline = docs_now_ms() + (timeout_ms > 0 ? timeout_ms : 1500);
  char sink[512];
  for (;;) {
    long long rem = deadline - docs_now_ms();
    if (rem <= 0)
      break;
    struct pollfd pfd = {.fd = fds[0], .events = POLLIN | POLLHUP};
    int pr = poll(&pfd, 1, (int)(rem > 200 ? 200 : rem));
    if (pr < 0) {
      if (errno == EINTR)
        continue;
      break;
    }
    if (pr == 0)
      continue;
    for (;;) {
      char *dst = (out && total + 1 < out_size) ? (out + total) : sink;
      size_t cap =
          (out && total + 1 < out_size) ? (out_size - 1 - total) : sizeof(sink);
      ssize_t n = read(fds[0], dst, cap);
      if (n > 0) {
        if (out && dst != sink)
          total += (size_t)n;
      } else if (n == 0) {
        goto done_read;
      } else {
        if (errno == EAGAIN || errno == EWOULDBLOCK)
          break;
        goto done_read;
      }
    }
    if (pfd.revents & POLLHUP)
      break;
  }

done_read:
  close(fds[0]);
  if (out && out_size > 0)
    out[total] = '\0';

  int status = 0;
  pid_t done = 0;
  for (int i = 0; i < 10; i++) {
    done = waitpid(pid, &status, WNOHANG);
    if (done == pid || done < 0)
      break;
    struct timespec ts = {.tv_sec = 0, .tv_nsec = 20000000L};
    nanosleep(&ts, NULL);
  }
  if (done != pid) {
    kill(pid, SIGKILL);
    (void)waitpid(pid, &status, 0);
    return -1;
  }
  return (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 0 : 1;
}

static bool read_file_tail(const char *path, char *out, size_t out_size) {
  if (!path || !out || out_size < 2)
    return false;
  out[0] = '\0';
  int fd = open(path, O_RDONLY);
  if (fd < 0)
    return false;
  struct stat st;
  if (fstat(fd, &st) == 0 && st.st_size > (off_t)(out_size - 1)) {
    off_t offset = st.st_size - (off_t)(out_size - 1);
    if (lseek(fd, offset, SEEK_SET) >= 0) {
      /* Advance past partial first line */
      char ch = 0;
      while (read(fd, &ch, 1) == 1 && ch != '\n') {
      }
    }
  }
  size_t total = 0;
  while (total + 1 < out_size) {
    ssize_t n = read(fd, out + total, out_size - 1 - total);
    if (n <= 0)
      break;
    total += (size_t)n;
  }
  close(fd);
  out[total] = '\0';
  return true;
}

static bool debug_unit_ctl(const char *verb) {
  if (!verb ||
      (access("/usr/lib/systemd/system/x3d-toggle-debug.service", F_OK) != 0 &&
       access("/etc/systemd/system/x3d-toggle-debug.service", F_OK) != 0))
    return false;
  char *argv[] = {(char *)"/usr/bin/systemctl", (char *)verb,
                  (char *)"x3d-toggle-debug.service", NULL};
  return capture_fixed_cmd("/usr/bin/systemctl", argv, NULL, 0, 2000, false) ==
         0;
}

/* ── 5. Real-Time Observer PopUp ──────────────────────────────── */

typedef struct {
  gtkWINDOW *window;
  guiIPC *ipc;
  gtkWIDGET *dd_mode;
  gtkWIDGET *lbl_status;
  gtkWIDGET *text;
  gtkWIDGET *btn_pause;
  timerSTATE *timer;
  bool paused;
  bool started_debug_unit;
  bool debug_unit_active;
} observerPOPUP;

static void observer_refresh_now(observerPOPUP *obs) {
  if (!obs || !obs->text)
    return;

  unsigned mode = widget_get_selected(obs->dd_mode);
  const modelSTATE *m = obs->ipc ? client_model_const(obs->ipc) : NULL;

  char hdr[256];
  snprintf(hdr, sizeof(hdr),
           "Service: %s  |  Mode: %s  |  eBPF: %s (%s tracked)  |  "
           "Debug Unit: %s  |  %s",
           (m && m->service[0]) ? m->service : "UNKNOWN",
           (m && m->vcache[0]) ? m->vcache : "N/A",
           (m && m->ebpf[0]) ? m->ebpf : "N/A",
           (m && m->det_tracked[0]) ? m->det_tracked : "0",
           obs->debug_unit_active ? "ACTIVE" : "INACTIVE",
           obs->paused ? "PAUSED" : "LIVE (1s)");
  if (obs->lbl_status)
    control_label_set_text(obs->lbl_status, hdr);

  char *audit = calloc(1, 24576);
  char *journal = calloc(1, 24576);
  char *combined = calloc(1, 51200);
  if (!audit || !journal || !combined) {
    free(audit);
    free(journal);
    free(combined);
    return;
  }

  bool has_audit = false;
  if (mode == 0 || mode == 1)
    has_audit = read_file_tail("/var/log/x3d-toggle/audits/debug-current.audit",
                               audit, 24576);

  bool has_journal = false;
  if (mode == 0 || mode == 2) {
    char *jargv[] = {(char *)"/usr/bin/journalctl", (char *)"-u",
                     (char *)"x3d-toggle.service",  (char *)"-n",
                     (char *)(mode == 2 ? "120" : "45"),
                     (char *)"--no-pager",          NULL};
    has_journal =
        capture_fixed_cmd("/usr/bin/journalctl", jargv, journal, 24576, 1500,
                          true) == 0;
  }

  if (mode == 1) {
    if (has_audit && audit[0])
      snprintf(combined, 51200, "%s", audit);
    else
      snprintf(combined, 51200,
               "Debug observer audit stream (/var/log/x3d-toggle/audits/"
               "debug-current.audit) has no output yet.\n"
               "Ensure x3d-toggle-debug.service is installed (dev build) and "
               "running.");
  } else if (mode == 2) {
    if (has_journal && journal[0])
      snprintf(combined, 51200, "%s", journal);
    else
      snprintf(combined, 51200,
               "No entries returned by `journalctl -u x3d-toggle.service`.");
  } else {
    snprintf(combined, 51200,
             "=== RUNTIME SERVICE JOURNAL (x3d-toggle.service) ===\n%s\n"
             "=== REAL-TIME OBSERVER & eBPF AUDIT STREAM ===\n%s",
             (has_journal && journal[0]) ? journal : "(no journal entries)\n",
             (has_audit && audit[0])
                 ? audit
                 : (obs->debug_unit_active
                        ? "(waiting for observer events...)\n"
                        : "(x3d-toggle-debug.service unavailable; showing "
                          "service journal)\n"));
  }

  widget_set_text(obs->text, combined);
  if (!obs->paused)
    control_text_view_scroll_end(obs->text);

  free(audit);
  free(journal);
  free(combined);
}

static bool observer_tick(void *userdata) {
  observerPOPUP *obs = userdata;
  if (!obs)
    return false;
  if (!obs->paused)
    observer_refresh_now(obs);
  return true;
}

static void on_observer_mode_changed(gtkWIDGET *dd, void *userdata) {
  (void)dd;
  observer_refresh_now(userdata);
}

static void on_observer_pause_clicked(gtkWIDGET *btn, void *userdata) {
  observerPOPUP *obs = userdata;
  if (!obs)
    return;
  obs->paused = !obs->paused;
  widget_set_text(btn, obs->paused ? "Resume" : "Pause");
  observer_refresh_now(obs);
}

static void on_observer_refresh_clicked(gtkWIDGET *btn, void *userdata) {
  (void)btn;
  observer_refresh_now(userdata);
}

static void on_observer_destroy(void *userdata) {
  observerPOPUP *obs = userdata;
  if (!obs)
    return;
  if (obs->timer) {
    timer_remove(obs->timer);
    obs->timer = NULL;
  }
  if (obs->started_debug_unit)
    (void)debug_unit_ctl("stop");
  free(obs);
}

void popup_docs_show_observer(gtkWINDOW *parent, guiIPC *ipc) {
  static const char *const k_modes[] = {
      "Live Combined (Journal + Observer)",
      "Observer & eBPF Audit Stream",
      "Runtime Service Journal",
  };
  gtkWIDGET *dd =
      control_dropdown_new(k_modes, sizeof(k_modes) / sizeof(k_modes[0]));
  gtkWIDGET *body = NULL;
  gtkWINDOW *win = window_new_with_header_widget(
      parent, "X3D Toggle — Real-Time Observer", 820, 560, false, dd, &body);
  if (!win || !body)
    return;

  observerPOPUP *obs = calloc(1, sizeof(*obs));
  if (!obs)
    return;
  obs->window = win;
  obs->ipc = ipc;
  obs->dd_mode = dd;

  /* Start x3d-toggle-debug.service when installed so eBPF/audit events stream
   * into /var/log/x3d-toggle/audits/debug-current.audit while open. */
  if (debug_unit_ctl("start")) {
    obs->started_debug_unit = true;
    obs->debug_unit_active = true;
  } else {
    char *chk[] = {(char *)"/usr/bin/systemctl", (char *)"is-active",
                   (char *)"--quiet", (char *)"x3d-toggle-debug.service", NULL};
    obs->debug_unit_active =
        capture_fixed_cmd("/usr/bin/systemctl", chk, NULL, 0, 1000, false) == 0;
  }

  obs->lbl_status = control_label_new("Initializing Real-Time Observer...");
  widget_set_css_class(obs->lbl_status, "x3d-value");
  widget_set_align(obs->lbl_status, CONTROL_ALIGN_START, CONTROL_ALIGN_CENTER);
  widget_append(body, obs->lbl_status);

  obs->text = control_text_view_new("Loading live stream...", false);
  widget_set_css_class(obs->text, "x3d-value");
  gtkWIDGET *scroll = control_scrolled_new(obs->text);
  widget_set_css_class(scroll, "x3d-extras-frame");
  widget_set_expand(scroll, true, true);
  widget_append(body, scroll);

  gtkWIDGET *actions = control_box_new(false, 10);
  widget_set_align(actions, CONTROL_ALIGN_END, CONTROL_ALIGN_CENTER);
  obs->btn_pause = control_button_new("Pause");
  gtkWIDGET *btn_refresh = control_button_new("Refresh");
  gtkWIDGET *btn_close = control_button_new("Close");
  widget_set_css_class(btn_close, "x3d-primary");
  widget_connect_clicked(obs->btn_pause, on_observer_pause_clicked, obs);
  widget_connect_clicked(btn_refresh, on_observer_refresh_clicked, obs);
  widget_connect_clicked(btn_close, close_window, win);
  widget_append(actions, obs->btn_pause);
  widget_append(actions, btn_refresh);
  widget_append(actions, btn_close);
  widget_append(body, actions);

  widget_connect_changed(dd, on_observer_mode_changed, obs);
  window_connect_destroy(win, on_observer_destroy, obs);
  obs->timer = timer_add(1000, true, observer_tick, obs, NULL);

  observer_refresh_now(obs);
  window_present(win);
}

/* ── 6. CoreDump Analysis PopUp ───────────────────────────────── */

static void load_coredumps_into_view(gtkWIDGET *tv) {
  if (!tv)
    return;
  char *list_out = calloc(1, 16384);
  char *info_out = calloc(1, 32768);
  char *saved_out = calloc(1, 16384);
  char *combined = calloc(1, 65536);
  if (!list_out || !info_out || !saved_out || !combined) {
    free(list_out);
    free(info_out);
    free(saved_out);
    free(combined);
    return;
  }

  char *list_argv[] = {(char *)"/usr/bin/coredumpctl", (char *)"list",
                       (char *)"--no-pager",           (char *)"x3d-toggle-runtime",
                       NULL};
  int list_rc = capture_fixed_cmd("/usr/bin/coredumpctl", list_argv, list_out,
                                  16384, 2000, true);

  char *info_argv[] = {(char *)"/usr/bin/coredumpctl", (char *)"info",
                       (char *)"--no-pager",           (char *)"x3d-toggle-runtime",
                       NULL};
  int info_rc = capture_fixed_cmd("/usr/bin/coredumpctl", info_argv, info_out,
                                  32768, 2500, true);

  bool has_saved = read_file_tail(
      "/var/log/x3d-toggle/coredumps/latest_coredump.txt", saved_out, 16384);

  if (list_rc < 0) {
    snprintf(combined, 65536,
             "coredumpctl is not installed on this system.\n\n%s%s",
             has_saved && saved_out[0]
                 ? "=== SAVED REPORT (/var/log/x3d-toggle/coredumps/latest_coredump.txt) ===\n"
                 : "",
             has_saved && saved_out[0] ? saved_out : "");
  } else if (list_rc != 0 && !has_saved) {
    snprintf(combined, 65536,
             "No crash dumps recorded for x3d-toggle-runtime.\n\n"
             "coredumpctl output:\n%s",
             list_out[0] ? list_out : "(empty)\n");
  } else {
    snprintf(combined, 65536,
             "=== COREDUMP LIST (coredumpctl list x3d-toggle-runtime) ===\n%s\n"
             "=== LATEST COREDUMP INFO ===\n%s%s%s",
             list_out[0] ? list_out : "(none)\n",
             (info_rc == 0 && info_out[0]) ? info_out : "(no detailed info)\n",
             (has_saved && saved_out[0])
                 ? "\n=== ARCHIVED REPORT (/var/log/x3d-toggle/coredumps/latest_coredump.txt) ===\n"
                 : "",
             (has_saved && saved_out[0]) ? saved_out : "");
  }

  widget_set_text(tv, combined);
  free(list_out);
  free(info_out);
  free(saved_out);
  free(combined);
}

static void on_coredump_refresh_clicked(gtkWIDGET *btn, void *userdata) {
  (void)btn;
  load_coredumps_into_view(userdata);
}

void popup_docs_show_coredumps(gtkWINDOW *parent) {
  gtkWIDGET *body = NULL;
  gtkWINDOW *win = window_new_with_header_widget(
      parent, "X3D Toggle — CoreDump Analysis", 800, 540, false, NULL, &body);
  if (!win || !body)
    return;

  gtkWIDGET *tv = control_text_view_new("Scanning crash dumps...", false);
  widget_set_css_class(tv, "x3d-value");
  gtkWIDGET *scroll = control_scrolled_new(tv);
  widget_set_css_class(scroll, "x3d-extras-frame");
  widget_set_expand(scroll, true, true);
  widget_append(body, scroll);

  gtkWIDGET *actions = control_box_new(false, 10);
  widget_set_align(actions, CONTROL_ALIGN_END, CONTROL_ALIGN_CENTER);
  gtkWIDGET *btn_refresh = control_button_new("Refresh");
  gtkWIDGET *btn_close = control_button_new("Close");
  widget_set_css_class(btn_close, "x3d-primary");
  widget_connect_clicked(btn_refresh, on_coredump_refresh_clicked, tv);
  widget_connect_clicked(btn_close, close_window, win);
  widget_append(actions, btn_refresh);
  widget_append(actions, btn_close);
  widget_append(body, actions);

  load_coredumps_into_view(tv);
  window_present(win);
}
