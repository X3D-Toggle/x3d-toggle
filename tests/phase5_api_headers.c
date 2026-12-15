#include "api_headers.h"

static void event_callback(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
}

int main(void) {
  appCALLBACKS callbacks = {.activate = NULL, .shutdown = NULL,
                               .userdata = NULL};
  themeVIEW_PREFS theme = {0};
  dialogACTION action = {
      "confirm", "Confirm", DIALOG_CONFIRM, true, true};
  gtkWIDGET *widget = NULL;
  event_callback(widget, &callbacks);
  return theme.theme_index + (int)action.choice;
}
