#include "client.h"
#include "detached.h"
#include "frame.h"
#include "view.h"
#include "widgets.h"

#include "card_loader.h"
#include "error.h"
#include "gtk_zenity.h"
#include "ipc_proto.h"
#include "libc.h"
#include "sni_core.h"

extern char **environ;

static guiIPC *g_ipc;
static cardREGISTRY g_cards;
static gtkVIEW *g_view;
static frameSTATE *g_frame;
static fdWATCH *g_sig_watch;
static bool g_pin_desktop;
static bool g_tray_mode;
static bool g_cards_initialized;
static cardLOAD_REPORT g_load_report;

static void show_toast(const char *message);

static bool on_signal_fd(int fd, void *userdata) {
  (void)fd;
  (void)userdata;
  if (sni_signal_pipe_drain() > 0 && g_frame)
    frame_request_explicit_exit(g_frame);
  return false;
}

static bool on_external_dialog(dialogEXTERNAL_KIND kind, gtkWINDOW *parent,
                               const char *payload, void *userdata) {
  (void)parent;
  (void)userdata;
  if (!payload || strlen(payload) > GTK_ZENITY_PAYLOAD_MAX ||
      access("/usr/bin/x3d-toggle-zenity", X_OK) != 0)
    return false;
  const char *operation = "message";
  if (kind == DIALOG_EXTERNAL_TERMINAL)
    operation = "terminal";
  else if (kind == DIALOG_EXTERNAL_TEXT)
    operation = "text";

  pid_t first = fork();
  if (first < 0)
    return false;
  if (first == 0) {
    pid_t second = fork();
    if (second == 0) {
      char *argv[] = {
          (char *)"/usr/bin/x3d-toggle-zenity",
          (char *)"--title", (char *)"X3D Toggle",
          (char *)operation, (char *)"--payload", (char *)payload,
          NULL};
      execve(argv[0], argv, environ);
      _exit(127);
    }
    _exit(second < 0 ? 1 : 0);
  }
  return ipc_wait_process(first, 1000) == ERR_SUCCESS;
}

static void show_toast(const char *message) {
  if (g_view && message)
    (void)toast_show(view_toast(g_view), message, 4000);
}

static void report_card_diagnostics(void) {
  if (!g_load_report.diagnostic_count)
    return;
  const cardLOAD_DIAGNOSTIC *first =
      card_loader_diagnostic_at(&g_load_report, 0);
  if (first) {
    char message[256];
    int length = snprintf(message, sizeof(message),
                           "Custom card skipped: %s (%s)", first->path,
                           first->message);
    if (length > 0)
      show_toast(message);
  }
}

static void on_app_activate(gtkAPP *app, void *userdata) {
  (void)userdata;
  if (g_view) {
    if (g_pin_desktop) {
      (void)detached_start(g_view, g_ipc);
      frame_request_navigate(g_frame, detached_primary_page(), true);
      g_pin_desktop = false;
      shell_present(g_view);
      return;
    }
    if (g_tray_mode) {
      g_tray_mode = false;
      frame_sni_toggle_popover(g_frame);
      return;
    }
    frame_raise_main_window(g_frame);
    return;
  }
  if (!app_types_register() || !theme_init()) {
    fprintf(stderr, "x3d-toggle-gtk4: failed to initialize GTK facade\n");
    return;
  }
  dialog_external_set(on_external_dialog, NULL);
  g_ipc = client_new();
  if (!g_ipc) {
    fprintf(stderr, "x3d-toggle-gtk4: failed to allocate frontend state\n");
    return;
  }
  cards_init(&g_cards);
  g_cards_initialized = true;
  detached_attach_registry(&g_cards);
  if (card_loader_load_default(&g_cards, &g_load_report) == ERR_SUCCESS) {
    /* Diagnostics remain visible; a failed optional card is not fatal. */
  }
  themePREFS prefs;
  client_load_theme_prefs(&prefs);
  themeVIEW_PREFS facade = {
      .theme_index = prefs.theme_index,
      .color_index = prefs.color_index,
      .font_index = prefs.font_index,
      .font_size_pt = prefs.font_size_pt,
      .update_interval_ms = prefs.update_interval_ms,
  };
  (void)theme_apply(&facade);

  g_view = view_build(app);
  if (!g_view) {
    fprintf(stderr, "x3d-toggle-gtk4: failed to build root window\n");
    return;
  }
  g_frame = frame_new(g_ipc, &g_cards, g_view);
  if (!g_frame) {
    fprintf(stderr, "x3d-toggle-gtk4: failed to build controller\n");
    return;
  }

  frame_set_sni_tray_mode(g_frame, app, g_tray_mode);
  int sig_fd = sni_signal_pipe_open();
  if (sig_fd >= 0)
    g_sig_watch = fd_watch_add(sig_fd, on_signal_fd, NULL, NULL);

  report_card_diagnostics();
  if (g_pin_desktop) {
    (void)detached_start(g_view, g_ipc);
    frame_request_navigate(g_frame, detached_primary_page(), true);
    g_pin_desktop = false;
  } else if (!g_tray_mode) {
    shell_present(g_view);
  }
  g_tray_mode = false;
}

static int on_app_command_line(gtkAPP *app, int argc, char **argv,
                               void *userdata) {
  (void)app;
  (void)userdata;
  g_pin_desktop = false;
  g_tray_mode = false;
  for (int index = 1; index < argc; index++) {
    if (strcmp(argv[index], "--pin-desktop") == 0)
      g_pin_desktop = true;
    else if (strcmp(argv[index], "--tray") == 0)
      g_tray_mode = true;
    else
      return 1;
  }
  return 0;
}

static void on_app_shutdown(gtkAPP *app, void *userdata) {
  (void)app;
  (void)userdata;
  if (g_sig_watch) {
    fd_watch_remove(g_sig_watch);
    g_sig_watch = NULL;
  }
  sni_signal_pipe_close();
  detached_shutdown();
  dialog_external_set(NULL, NULL);
  frame_free(g_frame);
  g_frame = NULL;
  view_free(g_view);
  g_view = NULL;
  if (g_cards_initialized) {
    cards_shutdown(&g_cards);
    g_cards_initialized = false;
  }
  client_free(g_ipc);
  g_ipc = NULL;
  theme_shutdown();
}

static int parse_arguments(int argc, char **argv) {
  for (int index = 1; index < argc; index++) {
    if (strcmp(argv[index], "--pin-desktop") == 0) {
      g_pin_desktop = true;
    } else if (strcmp(argv[index], "--tray") == 0) {
      g_tray_mode = true;
    } else if (strcmp(argv[index], "--help") == 0 ||
               strcmp(argv[index], "-h") == 0) {
      printf("Usage: x3d-toggle-gtk4 [--pin-desktop] [--tray] [--version]\n");
      return 1;
    } else if (strcmp(argv[index], "--version") == 0) {
      printf("x3d-toggle-gtk4 development build\n");
      return 1;
    } else {
      fprintf(stderr, "x3d-toggle-gtk4: unknown option: %s\n", argv[index]);
      return -1;
    }
  }
  return 0;
}

int main(int argc, char **argv) {
  int arguments = parse_arguments(argc, argv);
  if (arguments != 0)
    return arguments > 0 ? 0 : 1;
  appCALLBACKS callbacks = {
      .activate = on_app_activate,
      .shutdown = on_app_shutdown,
      .command_line = on_app_command_line,
  };
  gtkAPP *app = app_new("org.x3dtoggle.gui", &callbacks);
  if (!app)
    return 1;
  int status = app_run(app, argc, argv);
  app_unref(app);
  return status;
}
