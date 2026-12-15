#include "popup_docs.h"

#include "error.h"

#include <stdio.h>
#include <stdlib.h>

static void close_popup(uiWIDGET *button, void *userdata) {
  (void)button;
  ui_window_close(userdata);
}

static void present_text(uiWINDOW *parent, const char *title, const char *text) {
  uiWIDGET *content = NULL;
  uiWINDOW *window =
      popups_create_shell(parent, title, 760, 620, true, &content);
  if (!window || !content)
    return;
  ui_widget_append(content, ui_scrolled_new(ui_text_view_new(text, false)));
  uiWIDGET *close = ui_button_new("Close");
  ui_widget_connect_clicked(close, close_popup, window);
  ui_widget_append(content, close);
  ui_window_present(window);
}

void popup_docs_show_dry_run(uiWINDOW *parent, guiIPC *ipc, StubState *stubs) {
  char output[4096] = "Dry-run is unavailable.";
  if (stubs && ipc &&
      stubs_core_dry_run(stubs, ipc_model_const(ipc), "current-state",
                         output, sizeof(output)) != ERR_SUCCESS) {
    snprintf(output, sizeof(output),
             "Dry-run could not be produced from the current model state.");
  }
  present_text(parent, "Hardware Dry Run", output);
}

void popup_docs_show_journal_maint(uiWINDOW *parent, bool rotate) {
  present_text(parent, rotate ? "Rotate Journal" : "Archive Session",
               rotate
                   ? "Manual journal rotation is unavailable to the GTK "
                     "frontend until its backend command is implemented."
                   : "Session archive is unavailable to the GTK frontend "
                     "until its backend command is implemented.");
}

void popup_docs_show_viewer(uiWINDOW *parent) {
  char *text = malloc(65536);
  if (!text)
    return;
  if (!ui_resource_read_text("/org/x3d-toggle/gui/README.md", text, 65536))
    snprintf(text, 65536, "Documentation resource is unavailable.");
  present_text(parent, "Documentation", text);
  free(text);
}
