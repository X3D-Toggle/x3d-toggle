#include "popup_topology.h"

#include <stdio.h>

static void close_popup(uiWIDGET *button, void *userdata) {
  (void)button;
  ui_window_close(userdata);
}

static void finish_window(uiWINDOW *window, uiWIDGET *content) {
  uiWIDGET *close = ui_button_new("Close");
  ui_widget_connect_clicked(close, close_popup, window);
  ui_widget_append(content, close);
  ui_window_present(window);
}

void popup_topology_show_floor_freq(uiWINDOW *parent, StubState *stubs) {
  uiWIDGET *content = NULL;
  uiWINDOW *window =
      popups_create_shell(parent, "Per-Core Floor Frequency", 680, 520, true,
                          &content);
  if (!window || !content)
    return;
  char text[4096] = "Phase 8 floor-frequency controls are not available yet.";
  if (stubs) {
    char line[96];
    size_t used = 0;
    for (size_t core = 0; core < STUB_MAX_CORES; core++) {
      if (stubs->floor_freq_khz[core] == 0)
        continue;
      int length = snprintf(line, sizeof(line), "Core %zu: %d kHz\n", core,
                            stubs->floor_freq_khz[core]);
      if (length <= 0 || used + (size_t)length >= sizeof(text))
        break;
      if (used == 0) {
        text[0] = '\0';
        used = 0;
      }
      memcpy(text + used, line, (size_t)length);
      used += (size_t)length;
      text[used] = '\0';
    }
  }
  ui_widget_append(content, ui_scrolled_new(ui_text_view_new(text, false)));
  finish_window(window, content);
}

void popup_topology_show_map(uiWINDOW *parent, guiIPC *ipc, StubState *stubs) {
  (void)stubs;
  uiWIDGET *content = NULL;
  uiWINDOW *window = popups_create_shell(
      parent, "CCD / Die Topology", 760, 560, true, &content);
  if (!window || !content)
    return;
  const modelSTATE *model = ipc_model_const(ipc);
  char text[2048];
  if (!model || !model->connected) {
    snprintf(text, sizeof(text),
             "Topology is unavailable while the runtime is offline.\n"
             "The last topology state is retained by the model.");
  } else {
    snprintf(text, sizeof(text),
             "Cache mask: %s\nFrequency mask: %s\nCCD0: %s\nCCD1: %s\n"
             "CCD1 start core: %d\nTotal cores: %d\n",
             model->cache_mask[0] ? model->cache_mask : "N/A",
             model->frequency_mask[0] ? model->frequency_mask : "N/A",
             model->ccd0[0] ? model->ccd0 : "N/A",
             model->ccd1[0] ? model->ccd1 : "N/A", model->ccd1_start,
             model->total_cores);
  }
  ui_widget_append(content, ui_scrolled_new(ui_text_view_new(text, false)));
  finish_window(window, content);
}
