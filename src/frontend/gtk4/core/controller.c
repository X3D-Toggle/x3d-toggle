#include "controller.h"

static void on_navigation(const char *page_id, void *userdata) {
  frame_request_navigate(userdata, page_id, false);
}

static bool on_action(uiSHELL_ACTION action, void *userdata) {
  return frame_handle_shell_action(userdata, action);
}

static bool on_close(void *userdata) {
  return frame_handle_close(userdata);
}

void controller_bind(frameSTATE *frame) {
  if (!frame)
    return;
  gtkVIEW *view = frame_get_view(frame);
  ui_shell_connect_navigation(view, on_navigation, frame);
  ui_shell_connect_action(view, on_action, frame);
  ui_shell_connect_close(view, on_close, frame);
}
