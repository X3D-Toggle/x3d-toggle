#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../src/frontend/gtk4/api/api_internal.h"
#include "../src/frontend/gtk4/core/detached.h"
#include "../src/frontend/gtk4/core/frame.h"
#include "../src/frontend/gtk4/core/ipc.h"
#include "../src/frontend/gtk4/core/view.h"
#include "../src/frontend/gtk4/core/widgets.h"

#include "cards.h"
#include "error.h"
#include "stubs_core.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fail_request(void *context, const char *command, char *response,
                        size_t response_size) {
  (void)context;
  (void)command;
  if (response && response_size)
    response[0] = '\0';
  return ERR_TIMEOUT;
}

static bool path_exists(const char *path) {
  struct stat info;
  return lstat(path, &info) == 0;
}

int main(int argc, char **argv) {
  gtk_test_init(&argc, &argv, NULL);

  char temporary[] = "/tmp/x3d-phase6-XXXXXX";
  assert(mkdtemp(temporary) != NULL);
  assert(setenv("XDG_CONFIG_HOME", temporary, 1) == 0);
  assert(setenv("HOME", temporary, 1) == 0);

  assert(ui_types_register());
  uiAPP_CALLBACKS callbacks = {0};
  uiAPP *app = ui_app_new("org.x3dtoggle.phase6-test", &callbacks);
  assert(app != NULL);
  GError *error = NULL;
  assert(g_application_register(G_APPLICATION(app), NULL, &error));
  assert(error == NULL);
  assert(ui_theme_init());

  guiIPC *ipc = ipc_new();
  assert(ipc != NULL);
  modelSTATE *model = ipc_model(ipc);
  model->request = fail_request;
  model->request_context = NULL;

  cardREGISTRY cards;
  cards_init(&cards);
  assert(cards_count(&cards) == CARD_MAX_BUILTINS);
  char fixture_directory[PATH_MAX];
  char fixture_path[PATH_MAX];
  snprintf(fixture_directory, sizeof(fixture_directory), "%s/x3d-toggle",
           temporary);
  assert(mkdir(fixture_directory, 0700) == 0);
  snprintf(fixture_path, sizeof(fixture_path), "%s/gui.conf",
           fixture_directory);
  FILE *fixture = fopen(fixture_path, "w");
  assert(fixture != NULL);
  assert(fputs("PINNED_ENABLED=1\n"
               "PINNED_MODULES=advanced,cpu\n"
               "PINNED_GEOMETRY=480x360\n",
               fixture) >= 0);
  assert(fclose(fixture) == 0);
  detached_attach_registry(&cards);
  assert(detached_enabled());
  assert(strcmp(detached_primary_page(), "cpu") == 0);

  StubState stubs;
  stubs_core_init(&stubs, NULL, NULL);

  gtkVIEW *view = view_build(app);
  assert(view != NULL);
  frameSTATE *frame = frame_new(ipc, &cards, &stubs, view);
  assert(frame != NULL);
  ui_shell_present(view);
  gtk_test_widget_wait_for_draw(GTK_WIDGET(ui_shell_window(view)));

  assert(strcmp(frame_get_current_page(frame), "dashboard") == 0);
  assert(widgets_page_root(CARD_PAGE_DASHBOARD) != NULL);
  assert(widgets_page_root(CARD_PAGE_CPU) != NULL);
  assert(widgets_page_root(CARD_PAGE_GPU) != NULL);
  assert(widgets_page_root(CARD_PAGE_EXTRAS) != NULL);

  frame_poll_now(frame);
  assert(!ipc_model_const(ipc)->connected);

  frame_request_navigate(frame, "cpu", true);
  assert(strcmp(frame_get_current_page(frame), "cpu") == 0);
  assert(frame_handle_shell_action(frame, UI_SHELL_ACTION_DEFAULT));
  assert(widgets_page_has_dirty(CARD_PAGE_CPU));
  assert(frame_handle_shell_action(frame, UI_SHELL_ACTION_APPLY));
  assert(widgets_page_has_dirty(CARD_PAGE_CPU));
  assert(frame_handle_shell_action(frame, UI_SHELL_ACTION_CANCEL));
  assert(!widgets_page_has_dirty(CARD_PAGE_CPU));
  assert(!frame_handle_close(frame));

  char blocked_autostart[PATH_MAX];
  snprintf(blocked_autostart, sizeof(blocked_autostart), "%s/autostart",
           temporary);
  int blocked = open(blocked_autostart,
                     O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  assert(blocked >= 0);
  assert(close(blocked) == 0);
  assert(!detached_set_enabled(view, ipc, false));
  assert(detached_enabled());
  assert(unlink(blocked_autostart) == 0);

  assert(detached_set_enabled(view, ipc, true));
  assert(detached_enabled());
  char config_path[PATH_MAX];
  char autostart_path[PATH_MAX];
  snprintf(config_path, sizeof(config_path), "%s/x3d-toggle/gui.conf",
           temporary);
  snprintf(autostart_path, sizeof(autostart_path),
           "%s/autostart/x3d-toggle-pinned.desktop", temporary);
  assert(path_exists(config_path));
  assert(path_exists(autostart_path));
  assert(detached_set_enabled(view, ipc, false));
  assert(!detached_enabled());
  assert(!path_exists(autostart_path));

  detached_shutdown();
  frame_free(frame);
  view_free(view);
  cards_shutdown(&cards);
  ipc_free(ipc);
  ui_theme_shutdown();
  ui_app_unref(app);

  (void)unlink(config_path);
  char config_directory[PATH_MAX];
  char autostart_directory[PATH_MAX];
  snprintf(config_directory, sizeof(config_directory), "%s/x3d-toggle",
           temporary);
  snprintf(autostart_directory, sizeof(autostart_directory), "%s/autostart",
           temporary);
  (void)rmdir(config_directory);
  (void)rmdir(autostart_directory);
  (void)rmdir(temporary);
  puts("phase6-frontend-ok");
  return 0;
}
