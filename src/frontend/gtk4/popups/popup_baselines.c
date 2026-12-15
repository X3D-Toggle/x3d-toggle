#include "popup_baselines.h"

#include <stdio.h>

static void close_popup(uiWIDGET *button, void *userdata) {
  (void)button;
  ui_window_close(userdata);
}

void popup_baselines_show_hysteresis(uiWINDOW *parent, StubState *stubs) {
  uiWIDGET *content = NULL;
  uiWINDOW *window =
      popups_create_shell(parent, "Hysteresis Baselines", 620, 420, true,
                          &content);
  if (!window || !content)
    return;
  char text[1024];
  if (stubs)
    snprintf(text, sizeof(text),
             "Start/stop level: %d\nBearing: %.1f ms\nUp threshold: %d%%\n"
             "Down threshold: %d%%\nCooldown: %d s\nSample: %d ms\n\n"
             "Backend application remains disabled until Phase 8.",
             stubs->hyst_start_stop, stubs->hyst_bearing,
             stubs->hyst_up_threshold, stubs->hyst_down_threshold,
             stubs->hyst_cooldown_sec, stubs->hyst_sample_ms);
  else
    snprintf(text, sizeof(text), "Hysteresis state is unavailable.");
  ui_widget_append(content, ui_text_view_new(text, false));
  uiWIDGET *close = ui_button_new("Close");
  ui_widget_connect_clicked(close, close_popup, window);
  ui_widget_append(content, close);
  ui_window_present(window);
}

void popup_baselines_show_aod_restart(uiWINDOW *parent) {
  uiWIDGET *content = NULL;
  uiWINDOW *window =
      popups_create_shell(parent, "AOD Firmware Change", 540, 320, true,
                          &content);
  if (!window || !content)
    return;
  ui_widget_append(
      content,
      ui_label_new("Firmware AOD settings are staged for the next restart. "
                   "The GUI does not reboot or elevate the host."));
  uiWIDGET *close = ui_button_new("Acknowledge");
  ui_widget_connect_clicked(close, close_popup, window);
  ui_widget_append(content, close);
  ui_window_present(window);
}
