#include "detached.h"
#include "frame.h"
#include "ipc.h"
#include "view.h"
#include "widgets.h"

#include "card_loader.h"
#include "error.h"
#include "gtk_zenity.h"
#include "ipc_proto.h"

#include <stdio.h>
#include <string.h>

extern char **environ;

static guiIPC *g_ipc;
static cardREGISTRY g_cards;
static StubState g_stubs;
static gtkVIEW *g_view;
static frameSTATE *g_frame;
static bool g_pin_desktop;
static bool g_cards_initialized;
static cardLOAD_REPORT g_load_report;

static void show_toast(const char *message);

static bool on_external_dialog(uiEXTERNAL_DIALOG_KIND kind, uiWINDOW *parent,
                               const char *payload, void *userdata) {
  (void)parent;
  (void)userdata;
  if (!payload || strlen(payload) > GTK_ZENITY_PAYLOAD_MAX ||
      access("/usr/bin/x3d-toggle-zenity", X_OK) != 0)
    return false;
  const char *operation = "message";
  if (kind == UI_EXTERNAL_DIALOG_TERMINAL)
    operation = "terminal";
  else if (kind == UI_EXTERNAL_DIALOG_TEXT)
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
    (void)ui_toast_show(view_toast(g_view), message, 4000);
}

static void on_stub_notify(void *context, const char *message) {
  (void)context;
  show_toast(message);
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

static void on_app_activate(uiAPP *app, void *userdata) {
  (void)userdata;
  if (g_view) {
    if (g_pin_desktop) {
      (void)detached_start(g_view, g_ipc);
      frame_request_navigate(g_frame, detached_primary_page(), true);
      g_pin_desktop = false;
    }
    ui_shell_present(g_view);
    return;
  }
  if (!ui_types_register() || !ui_theme_init()) {
    fprintf(stderr, "x3d-toggle-gui: failed to initialize GTK facade\n");
    return;
  }
  ui_external_dialog_set(on_external_dialog, NULL);
  g_ipc = ipc_new();
  if (!g_ipc) {
    fprintf(stderr, "x3d-toggle-gui: failed to allocate frontend state\n");
    return;
  }
  cards_init(&g_cards);
  g_cards_initialized = true;
  detached_attach_registry(&g_cards);
  if (card_loader_load_default(&g_cards, &g_load_report) == ERR_SUCCESS) {
    /* Diagnostics remain visible; a failed optional card is not fatal. */
  }
  stubs_core_init(&g_stubs, on_stub_notify, NULL);

  themePREFS prefs;
  ipc_load_theme_prefs(&prefs);
  uiTHEME_PREFS facade = {
      .theme_index = prefs.theme_index,
      .color_index = prefs.color_index,
      .font_index = prefs.font_index,
      .font_size_pt = prefs.font_size_pt,
      .update_interval_ms = prefs.update_interval_ms,
  };
  (void)ui_theme_apply(&facade);

  g_view = view_build(app);
  if (!g_view) {
    fprintf(stderr, "x3d-toggle-gui: failed to build root window\n");
    return;
  }
  g_frame = frame_new(g_ipc, &g_cards, &g_stubs, g_view);
  if (!g_frame) {
    fprintf(stderr, "x3d-toggle-gui: failed to build controller\n");
    return;
  }
  report_card_diagnostics();
  if (g_pin_desktop) {
    (void)detached_start(g_view, g_ipc);
    frame_request_navigate(g_frame, detached_primary_page(), true);
    g_pin_desktop = false;
  } else {
    ui_shell_present(g_view);
  }
}

static int on_app_command_line(uiAPP *app, int argc, char **argv,
                               void *userdata) {
  (void)app;
  (void)userdata;
  g_pin_desktop = false;
  for (int index = 1; index < argc; index++) {
    if (strcmp(argv[index], "--pin-desktop") == 0)
      g_pin_desktop = true;
    else
      return 1;
  }
  return 0;
}

static void on_app_shutdown(uiAPP *app, void *userdata) {
  (void)app;
  (void)userdata;
  detached_shutdown();
  ui_external_dialog_set(NULL, NULL);
  frame_free(g_frame);
  g_frame = NULL;
  view_free(g_view);
  g_view = NULL;
  if (g_cards_initialized) {
    cards_shutdown(&g_cards);
    g_cards_initialized = false;
  }
  ipc_free(g_ipc);
  g_ipc = NULL;
  ui_theme_shutdown();
}

static int parse_arguments(int argc, char **argv) {
  for (int index = 1; index < argc; index++) {
    if (strcmp(argv[index], "--pin-desktop") == 0) {
      g_pin_desktop = true;
    } else if (strcmp(argv[index], "--help") == 0 ||
               strcmp(argv[index], "-h") == 0) {
      printf("Usage: x3d-toggle-gui [--pin-desktop] [--version]\n");
      return 1;
    } else if (strcmp(argv[index], "--version") == 0) {
      printf("x3d-toggle-gui development build\n");
      return 1;
    } else {
      fprintf(stderr, "x3d-toggle-gui: unknown option: %s\n", argv[index]);
      return -1;
    }
  }
  return 0;
}

int main(int argc, char **argv) {
  int arguments = parse_arguments(argc, argv);
  if (arguments != 0)
    return arguments > 0 ? 0 : 1;
  uiAPP_CALLBACKS callbacks = {
      .activate = on_app_activate,
      .shutdown = on_app_shutdown,
      .command_line = on_app_command_line,
  };
  uiAPP *app = ui_app_new("org.x3dtoggle.gui", &callbacks);
  if (!app)
    return 1;
  int status = ui_app_run(app, argc, argv);
  ui_app_unref(app);
  return status;
}
