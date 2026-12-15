#include "popup_profiles.h"

#include <stdio.h>

static void close_popup(uiWIDGET *button, void *userdata) {
  (void)button;
  ui_window_close(userdata);
}

void popup_profiles_show_mgmt(uiWINDOW *parent, StubState *stubs) {
  uiWIDGET *content = NULL;
  uiWINDOW *window =
      popups_create_shell(parent, "Process Profiles", 680, 560, true, &content);
  if (!window || !content)
    return;
  char text[8192] = "No profile backend is available yet (Phase 8).";
  if (stubs && (stubs->process_rule_count || stubs->saved_profile_count)) {
    char *cursor = text;
    size_t remaining = sizeof(text);
    int length = snprintf(cursor, remaining, "Process rules:\n");
    cursor += length;
    remaining -= (size_t)length;
    for (size_t index = 0; index < stubs->process_rule_count; index++) {
      length =
          snprintf(cursor, remaining, "  - %s\n", stubs->process_rules[index]);
      if (length <= 0 || (size_t)length >= remaining)
        break;
      cursor += length;
      remaining -= (size_t)length;
    }
    if (remaining > 32) {
      length = snprintf(cursor, remaining, "\nSaved profiles:\n");
      cursor += length;
      remaining -= (size_t)length;
    }
    for (size_t index = 0; index < stubs->saved_profile_count; index++) {
      length =
          snprintf(cursor, remaining, "  - %s\n", stubs->saved_profiles[index]);
      if (length <= 0 || (size_t)length >= remaining)
        break;
      cursor += length;
      remaining -= (size_t)length;
    }
  }
  ui_widget_append(content, ui_scrolled_new(ui_text_view_new(text, false)));
  uiWIDGET *close = ui_button_new("Close");
  ui_widget_connect_clicked(close, close_popup, window);
  ui_widget_append(content, close);
  ui_window_present(window);
}
