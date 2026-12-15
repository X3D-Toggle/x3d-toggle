#include "popup_style.h"

#include "../core/detached.h"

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

void popup_style_show_kde_sni(uiWINDOW *parent, StubState *stubs) {
  uiWIDGET *content = NULL;
  uiWINDOW *window =
      popups_create_shell(parent, "KDE SNI Style", 600, 420, true, &content);
  if (!window || !content)
    return;
  char text[512];
  snprintf(text, sizeof(text),
           "SNI enabled: %s\nBadge: %s\nRich tooltip: %s\nStyle index: %d\n\n"
           "The native Plasma/SNI backend is a Phase 7 feature.",
           stubs && stubs->kde_sni_enabled ? "yes" : "no",
           stubs && stubs->kde_sni_show_badge ? "yes" : "no",
           stubs && stubs->kde_sni_rich_tooltip ? "yes" : "no",
           stubs ? stubs->kde_sni_style_idx : 0);
  ui_widget_append(content, ui_text_view_new(text, false));
  finish_window(window, content);
}

void popup_style_show_desktop_widgets(uiWINDOW *parent, guiIPC *ipc,
                                      StubState *stubs) {
  (void)stubs;
  uiWIDGET *content = NULL;
  uiWINDOW *window =
      popups_create_shell(parent, "Desktop Widgets", 620, 440, true, &content);
  if (!window || !content)
    return;
  char text[512];
  snprintf(text, sizeof(text),
           "GTK pinned desktop: %s\nPrimary mode: x3d-toggle-gui "
           "--pin-desktop\nKDE Plasma widget: unavailable until Phase 7\n\n"
           "Saved files are user-only gui.conf and autostart state; no "
           "privileged files are changed.",
           detached_enabled() ? "enabled" : "disabled");
  ui_widget_append(content, ui_text_view_new(text, false));
  if (ipc)
    ui_widget_append(content,
                     ui_label_new(ipc_model_const(ipc)->connected
                                      ? "Runtime: connected"
                                      : "Runtime: offline"));
  finish_window(window, content);
}

void popup_style_show_telemetry(uiWINDOW *parent, guiIPC *ipc,
                                telemetryKIND kind, const gpuINFO *gpu) {
  uiWIDGET *content = NULL;
  uiWINDOW *window =
      popups_create_shell(parent, "Live Telemetry", 720, 560, true, &content);
  if (!window || !content)
    return;
  char text[2048] = "Telemetry unavailable.";
  if (kind == TELEMETRY_CPU) {
    cpuTELEMETRY sample;
    popups_sample_cpu(ipc, &sample);
    snprintf(text, sizeof(text),
             "CPU load: %s\nClocks: %s\nTemperatures: %s\nPower: %s\n"
             "Active profile: %s\n",
             sample.load, sample.clocks, sample.temperatures, sample.power,
             sample.profile);
  } else if (kind == TELEMETRY_GPU) {
    gpuTELEMETRY sample;
    popups_sample_gpu(gpu, &sample);
    snprintf(text, sizeof(text),
             "GPU: %s\nLoad: %s\nClocks: %s\nMemory: %s\nPower: %s\n"
             "Temperatures: %s\nFan: %s\n",
             gpu && gpu->label[0] ? gpu->label : "Default GPU", sample.load,
             sample.clocks, sample.memory, sample.power, sample.temperatures,
             sample.fan);
  } else {
    const modelSTATE *model = ipc_model_const(ipc);
    snprintf(text, sizeof(text),
             "AOD support: %s\nPackage: %s W\nDie limit: %s A\nMemory: %s MHz\n",
             model && model->aod_supported ? "available" : "unavailable",
             model && model->ppt[0] ? model->ppt : "N/A",
             model && model->tdc[0] ? model->tdc : "N/A",
             model && model->mem[0] ? model->mem : "N/A");
  }
  ui_widget_append(content, ui_scrolled_new(ui_text_view_new(text, false)));
  finish_window(window, content);
}
