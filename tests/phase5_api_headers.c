#include "api_headers.h"

static void event_callback(uiWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
}

int main(void) {
  uiAPP_CALLBACKS callbacks = {.activate = NULL, .shutdown = NULL,
                               .userdata = NULL};
  uiTHEME_PREFS theme = {0};
  uiDIALOG_ACTION action = {
      "confirm", "Confirm", UI_DIALOG_CONFIRM, true, true};
  uiWIDGET *widget = NULL;
  event_callback(widget, &callbacks);
  return theme.theme_index + (int)action.choice;
}
