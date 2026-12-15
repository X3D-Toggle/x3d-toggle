#include "popup_style.h"

#include "card_switcher.h"
#include "error.h"
#include "libc.h"
#include "sni_core.h"
#include "telemetry_visual.h"

/* ── 1. KDE6 SNI Style PopUp ──────────────────────────────────── */

typedef struct {
  gtkWINDOW *window;
  guiIPC *ipc;
  gtkWIDGET *dd_style;
  gtkWIDGET *tb_badge;
  gtkWIDGET *tb_tooltip;
  size_t pending;
  bool closed;
} sniPOPUP;

static void on_sni_result(const clientJOB_RESULT *result, void *userdata) {
  sniPOPUP *popup = userdata;
  if (!popup)
    return;
  if (popup->pending > 0)
    popup->pending--;
  if (result && result->error == ERR_SUCCESS && popup->pending == 0 &&
      popup->ipc)
    (void)client_queue_refresh(popup->ipc, NULL, NULL);
  if (popup->closed && popup->pending == 0)
    free(popup);
}

static void on_sni_style_changed(gtkWIDGET *w, void *userdata) {
  sniPOPUP *popup = userdata;
  if (!popup || !popup->ipc || popup->closed)
    return;
  unsigned idx = widget_get_selected(w) ? 1u : 0u;
  (void)sni_config_save_theme_mode(
      NULL, idx ? SNI_THEME_USER : SNI_THEME_SYSTEM);
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "DESKTOP_SET SNI_THEME_MODE %u", idx);
  if (client_queue_command(popup->ipc, 231, cmd, on_sni_result, popup))
    popup->pending++;
}

static void on_sni_badge_changed(gtkWIDGET *w, void *userdata) {
  sniPOPUP *popup = userdata;
  if (!popup || !popup->ipc || popup->closed)
    return;
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "DESKTOP_SET SNI_BADGE %d",
           widget_get_active(w) ? 1 : 0);
  if (client_queue_command(popup->ipc, 232, cmd, on_sni_result, popup))
    popup->pending++;
}

static void on_sni_tip_changed(gtkWIDGET *w, void *userdata) {
  sniPOPUP *popup = userdata;
  if (!popup || !popup->ipc || popup->closed)
    return;
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "DESKTOP_SET SNI_TOOLTIP %d",
           widget_get_active(w) ? 1 : 0);
  if (client_queue_command(popup->ipc, 233, cmd, on_sni_result, popup))
    popup->pending++;
}

static void on_sni_close(gtkWIDGET *btn, void *userdata) {
  (void)btn;
  sniPOPUP *popup = userdata;
  if (!popup)
    return;
  popup->closed = true;
  window_close(popup->window);
  if (popup->pending == 0)
    free(popup);
}

void popup_style_show_kde_sni(gtkWINDOW *parent, guiIPC *ipc) {
  gtkWIDGET *body = NULL;
  gtkWINDOW *win = popups_create_shell(
      parent, "KDE6 SNI System Tray Style", 460, 320, true, &body);
  if (!win || !body)
    return;

  sniPOPUP *popup = calloc(1, sizeof(*popup));
  if (!popup)
    return;
  popup->window = win;
  popup->ipc = ipc;

  const modelSTATE *model = client_model_const(ipc);
  const desktopSTATE *desk = (model && model->desktop.valid) ? &model->desktop
                                                             : NULL;

  gtkWIDGET *card = card_current_new("TRAY APPEARANCE", false);
  gtkWIDGET *cbody = card_current_body(card);

  static const char *const k_themes[] = {
      "System Theme", "User-Defined Theme"};
  popup->dd_style =
      control_dropdown_new(k_themes, sizeof(k_themes) / sizeof(k_themes[0]));
  unsigned initial_mode =
      desk ? (desk->sni_theme_mode ? 1u : 0u)
           : (sni_config_load_theme_mode(NULL) == SNI_THEME_USER ? 1u : 0u);
  widget_set_selected(popup->dd_style, initial_mode);
  widget_connect_changed(popup->dd_style, on_sni_style_changed, popup);
  widget_append(cbody, control_form_row_new("Tray & Popover Theme",
                                            "StatusNotifierItem popover appearance",
                                            popup->dd_style));

  popup->tb_badge = control_toggle_new("Active Mode Badge");
  widget_set_active(popup->tb_badge, desk ? desk->sni_badge != 0 : true);
  widget_connect_changed(popup->tb_badge, on_sni_badge_changed, popup);

  popup->tb_tooltip = control_toggle_new("Live Telemetry Tooltip");
  widget_set_active(popup->tb_tooltip, desk ? desk->sni_tooltip != 0 : true);
  widget_connect_changed(popup->tb_tooltip, on_sni_tip_changed, popup);

  gtkWIDGET *titems[] = {popup->tb_badge, popup->tb_tooltip};
  gtkWIDGET *tgrid = control_grid_new();
  control_grid_pack_centered(tgrid, titems, 2);
  widget_set_margins(tgrid, 0, 0, 8, 0);
  widget_append(cbody, tgrid);

  widget_append(body, card);

  gtkWIDGET *close_btn = control_button_new("Done");
  widget_set_css_class(close_btn, "x3d-primary");
  widget_set_align(close_btn, CONTROL_ALIGN_END, CONTROL_ALIGN_CENTER);
  widget_connect_clicked(close_btn, on_sni_close, popup);
  widget_append(body, close_btn);

  window_present(win);
}

/* ── 2. Desktop Widgets Configuration PopUp ───────────────────── */

typedef struct {
  gtkWINDOW *window;
  guiIPC *ipc;
  gtkWIDGET *tb_pin;
  gtkWIDGET *tb_plas;
  gtkWIDGET *tb_sni;
  size_t pending;
  bool closed;
} desktopWIDGETS_POPUP;

static void on_dw_result(const clientJOB_RESULT *result, void *userdata) {
  desktopWIDGETS_POPUP *popup = userdata;
  if (!popup)
    return;
  if (popup->pending > 0)
    popup->pending--;
  if (result && result->error == ERR_SUCCESS && popup->pending == 0 &&
      popup->ipc)
    (void)client_queue_refresh(popup->ipc, NULL, NULL);
  if (popup->closed && popup->pending == 0)
    free(popup);
}

static void on_dw_pin_changed(gtkWIDGET *w, void *userdata) {
  desktopWIDGETS_POPUP *popup = userdata;
  if (!popup || !popup->ipc || popup->closed)
    return;
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "DESKTOP_SET PINNED %d",
           widget_get_active(w) ? 1 : 0);
  if (client_queue_command(popup->ipc, 234, cmd, on_dw_result, popup))
    popup->pending++;
}

static void on_dw_plas_changed(gtkWIDGET *w, void *userdata) {
  desktopWIDGETS_POPUP *popup = userdata;
  if (!popup || !popup->ipc || popup->closed)
    return;
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "DESKTOP_SET PLASMOID %d",
           widget_get_active(w) ? 1 : 0);
  if (client_queue_command(popup->ipc, 235, cmd, on_dw_result, popup))
    popup->pending++;
}

static void on_dw_sni_changed(gtkWIDGET *w, void *userdata) {
  desktopWIDGETS_POPUP *popup = userdata;
  if (!popup || !popup->ipc || popup->closed)
    return;
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "DESKTOP_SET SNI %d",
           widget_get_active(w) ? 1 : 0);
  if (client_queue_command(popup->ipc, 236, cmd, on_dw_result, popup))
    popup->pending++;
}

static void on_dw_close(gtkWIDGET *btn, void *userdata) {
  (void)btn;
  desktopWIDGETS_POPUP *popup = userdata;
  if (!popup)
    return;
  popup->closed = true;
  window_close(popup->window);
  if (popup->pending == 0)
    free(popup);
}

void popup_style_show_desktop_widgets(gtkWINDOW *parent, guiIPC *ipc) {
  gtkWIDGET *body = NULL;
  gtkWINDOW *win = popups_create_shell(
      parent, "Desktop Widgets (GTK4 Pinned & KDE6 Plasmoid)", 540, 380, true,
      &body);
  if (!win || !body)
    return;

  desktopWIDGETS_POPUP *popup = calloc(1, sizeof(*popup));
  if (!popup)
    return;
  popup->window = win;
  popup->ipc = ipc;

  const modelSTATE *model = client_model_const(ipc);
  const desktopSTATE *desk = (model && model->desktop.valid) ? &model->desktop
                                                             : NULL;

  gtkWIDGET *card = card_current_new("WIDGET MODULES & PATHWAYS", false);
  gtkWIDGET *cbody = card_current_body(card);

  gtkWIDGET *desc = control_label_new(
      "Select which desktop integration pathways are active for the detached "
      "GTK4 'Pin to Desktop' window, KDE6 Plasma Widget (Plasmoid), and "
      "StatusNotifierItem tray icon.");
  widget_set_css_class(desc, "x3d-gpu-subtitle");
  widget_append(cbody, desc);

  popup->tb_pin = control_toggle_new("Pinned GTK4 Window");
  popup->tb_plas = control_toggle_new("KDE6 Plasma Widget");
  popup->tb_sni = control_toggle_new("Status Notifier Item");
  widget_set_active(popup->tb_pin, desk && desk->pinned);
  widget_set_active(popup->tb_plas, desk && desk->plasmoid);
  widget_set_active(popup->tb_sni, desk && desk->sni);
  widget_connect_changed(popup->tb_pin, on_dw_pin_changed, popup);
  widget_connect_changed(popup->tb_plas, on_dw_plas_changed, popup);
  widget_connect_changed(popup->tb_sni, on_dw_sni_changed, popup);

  gtkWIDGET *items[] = {popup->tb_pin, popup->tb_plas, popup->tb_sni};
  gtkWIDGET *grid = control_grid_new();
  control_grid_pack_centered(grid, items, 3);
  widget_set_margins(grid, 0, 0, 8, 0);
  widget_append(cbody, grid);

  widget_append(body, card);

  gtkWIDGET *close_btn = control_button_new("Done");
  widget_set_css_class(close_btn, "x3d-primary");
  widget_set_align(close_btn, CONTROL_ALIGN_END, CONTROL_ALIGN_CENTER);
  widget_connect_clicked(close_btn, on_dw_close, popup);
  widget_append(body, close_btn);

  window_present(win);
}

/* ── 3. Live Telemetry Visualizer PopUp (7 Modes via Cairo) ───── */

typedef struct {
  guiIPC *ipc;
  telemetryKIND kind;
  unsigned cpu_scope_idx;
  bool has_gpu;
  gpuINFO gpu;
  gpuDEVICE gpus[16];
  size_t gpu_count;
  unsigned gpu_index;
} telemetrySAMPLER_CTX;

static void on_cpu_scope_changed(unsigned selected_index, void *userdata) {
  telemetrySAMPLER_CTX *ctx = userdata;
  if (ctx)
    ctx->cpu_scope_idx = selected_index;
}

static void on_gpu_scope_changed(unsigned selected_index, void *userdata) {
  telemetrySAMPLER_CTX *ctx = userdata;
  if (ctx && selected_index < ctx->gpu_count)
    ctx->gpu_index = selected_index;
}

static bool copy_visual_data(const visualDATA *src, telemetryVISUAL_DATA *dst) {
  if (!src || !dst)
    return false;
  memset(dst, 0, sizeof(*dst));
  snprintf(dst->subtitle, sizeof(dst->subtitle), "%s", src->subtitle);
  dst->row_count = src->row_count < TELEMETRY_VISUAL_MAX_ROWS
                       ? src->row_count
                       : TELEMETRY_VISUAL_MAX_ROWS;
  dst->key_column_width = src->key_column_width;
  for (size_t i = 0; i < dst->row_count; i++) {
    snprintf(dst->row_keys[i], sizeof(dst->row_keys[i]), "%s",
             src->row_keys[i]);
    snprintf(dst->row_values[i], sizeof(dst->row_values[i]), "%s",
             src->row_values[i]);
  }
  dst->metric_count = src->metric_count < TELEMETRY_VISUAL_MAX_METRICS
                          ? src->metric_count
                          : TELEMETRY_VISUAL_MAX_METRICS;
  for (size_t i = 0; i < dst->metric_count; i++) {
    snprintf(dst->metrics[i].name, sizeof(dst->metrics[i].name), "%s",
             src->metrics[i].name);
    snprintf(dst->metrics[i].unit, sizeof(dst->metrics[i].unit), "%s",
             src->metrics[i].unit);
    dst->metrics[i].value = src->metrics[i].value;
    dst->metrics[i].maximum = src->metrics[i].maximum;
  }
  return true;
}

static bool sample_visual_data(telemetryVISUAL_DATA *out, void *userdata) {
  telemetrySAMPLER_CTX *ctx = userdata;
  if (!ctx || !out)
    return false;

  visualDATA data;
  if (ctx->kind == TELEMETRY_CPU) {
    if (!telemetry_visual_build_cpu(client_model_const(ctx->ipc),
                                    ctx->cpu_scope_idx, &data))
      return false;
    return copy_visual_data(&data, out);
  }

  if (ctx->kind == TELEMETRY_GPU) {
    gpuDEVICE dev;
    memset(&dev, 0, sizeof(dev));
    const gpuDEVICE *dev_ptr = NULL;
    if (ctx->gpu_count > 0 && ctx->gpu_index < ctx->gpu_count) {
      dev_ptr = &ctx->gpus[ctx->gpu_index];
    } else if (ctx->has_gpu) {
      snprintf(dev.hwmon_path, sizeof(dev.hwmon_path), "%s",
               ctx->gpu.hwmon_path);
      snprintf(dev.card_name, sizeof(dev.card_name), "%s", ctx->gpu.card_name);
      snprintf(dev.pci_slot, sizeof(dev.pci_slot), "%s", ctx->gpu.pci_slot);
      snprintf(dev.label, sizeof(dev.label), "%s", ctx->gpu.label);
      dev.is_discrete = ctx->gpu.is_discrete;
      dev_ptr = &dev;
    }
    if (!telemetry_visual_build_gpu(dev_ptr, &data))
      return false;
    return copy_visual_data(&data, out);
  }

  if (!telemetry_visual_build_aod(client_model_const(ctx->ipc), &data))
    return false;
  return copy_visual_data(&data, out);
}

void popup_style_show_telemetry(gtkWINDOW *parent, guiIPC *ipc,
                                telemetryKIND kind, const gpuINFO *gpu) {
  const char *title = "Live Telemetry Popout";
  if (kind == TELEMETRY_CPU)
    title = "CPU Live Telemetry Visualizer";
  else if (kind == TELEMETRY_GPU)
    title = "GPU Live Telemetry Visualizer";
  else if (kind == TELEMETRY_AOD)
    title = "AOD Power & Current Visualizer";

  telemetrySAMPLER_CTX *ctx = calloc(1, sizeof(*ctx));
  if (!ctx)
    return;
  ctx->ipc = ipc;
  ctx->kind = kind;
  if (gpu) {
    ctx->has_gpu = true;
    ctx->gpu = *gpu;
  }

  unsigned interval = ipc ? client_get_update_interval_ms(ipc) : 500;
  gtkWINDOW *win = NULL;
  if (kind == TELEMETRY_CPU) {
    int cores = cpu_telemetry_core_count(client_model_const(ipc));
    size_t scope_count = (size_t)cores + 2;
    char (*label_bufs)[24] = calloc(scope_count, sizeof(*label_bufs));
    const char **labels = calloc(scope_count, sizeof(*labels));
    if (label_bufs && labels) {
      snprintf(label_bufs[0], sizeof(label_bufs[0]), "All Cores");
      snprintf(label_bufs[1], sizeof(label_bufs[1]), "Per Die");
      labels[0] = label_bufs[0];
      labels[1] = label_bufs[1];
      for (int i = 0; i < cores; i++) {
        snprintf(label_bufs[2 + i], sizeof(label_bufs[2 + i]), "Core #%d", i);
        labels[2 + i] = label_bufs[2 + i];
      }
      win = window_telemetry_visualizer_new_scoped(
          parent, title, interval, labels, scope_count, 0, on_cpu_scope_changed,
          sample_visual_data, ctx, free);
    }
    free(labels);
    free(label_bufs);
  } else if (kind == TELEMETRY_GPU) {
    unsigned preferred = 0;
    ctx->gpu_count = gpu_telemetry_discover(ctx->gpus, 16, &preferred);
    unsigned initial_idx = preferred < ctx->gpu_count ? preferred : 0;
    if (gpu) {
      bool matched = false;
      for (size_t i = 0; i < ctx->gpu_count; i++) {
        if ((gpu->hwmon_path[0] &&
             strcmp(ctx->gpus[i].hwmon_path, gpu->hwmon_path) == 0) ||
            (gpu->card_name[0] &&
             strcmp(ctx->gpus[i].card_name, gpu->card_name) == 0) ||
            (gpu->pci_slot[0] &&
             strcmp(ctx->gpus[i].pci_slot, gpu->pci_slot) == 0)) {
          initial_idx = (unsigned)i;
          matched = true;
          break;
        }
      }
      if (!matched && ctx->gpu_count < 16) {
        gpuDEVICE *dst = &ctx->gpus[ctx->gpu_count];
        memset(dst, 0, sizeof(*dst));
        snprintf(dst->hwmon_path, sizeof(dst->hwmon_path), "%s",
                 gpu->hwmon_path);
        snprintf(dst->card_name, sizeof(dst->card_name), "%s", gpu->card_name);
        snprintf(dst->pci_slot, sizeof(dst->pci_slot), "%s", gpu->pci_slot);
        snprintf(dst->label, sizeof(dst->label), "%s",
                 gpu->label[0] ? gpu->label : gpu->card_name);
        dst->is_discrete = gpu->is_discrete;
        initial_idx = (unsigned)ctx->gpu_count;
        ctx->gpu_count++;
      }
    }
    ctx->gpu_index = initial_idx;
    if (ctx->gpu_count > 0) {
      const char *labels[16];
      for (size_t i = 0; i < ctx->gpu_count; i++) {
        labels[i] = ctx->gpus[i].label[0] ? ctx->gpus[i].label
                                          : ctx->gpus[i].card_name;
      }
      win = window_telemetry_visualizer_new_scoped(
          parent, title, interval, labels, ctx->gpu_count, ctx->gpu_index,
          on_gpu_scope_changed, sample_visual_data, ctx, free);
    }
  }
  if (!win) {
    win = window_telemetry_visualizer_new(parent, title, interval,
                                          sample_visual_data, ctx, free);
  }
  if (!win) {
    free(ctx);
    return;
  }
  window_present(win);
}

/* ── 4. Hardware Modes PopOut Menu ──────────────────────────── */

struct hwMODES_POPUP_S;

typedef struct {
  struct hwMODES_POPUP_S *popup;
  size_t index;
} hwMODES_BTN_CTX;

typedef struct hwMODES_POPUP_S {
  gtkWINDOW *window;
  guiIPC *ipc;
  gtkWIDGET *btns[MODE_COUNT];
  const char *commands[MODE_COUNT];
  hwMODES_BTN_CTX btn_ctxs[MODE_COUNT];
  size_t count;
  bool closed;
  bool suppressing;
  int pending_jobs;
  void (*on_applied)(void *userdata);
  void *userdata;
} hwMODES_POPUP;

static void hw_popup_destroy(void *userdata) {
  hwMODES_POPUP *popup = userdata;
  if (!popup)
    return;
  popup->closed = true;
  popup->window = NULL;
  if (popup->pending_jobs <= 0)
    free(popup);
}

static void hw_popup_set_buttons_sensitive(hwMODES_POPUP *popup,
                                           bool sensitive) {
  if (!popup || popup->closed)
    return;
  for (size_t i = 0; i < popup->count; i++) {
    if (popup->btns[i])
      widget_set_sensitive(popup->btns[i], sensitive);
  }
}

static void on_hw_popup_result(const clientJOB_RESULT *result, void *userdata) {
  hwMODES_POPUP *popup = userdata;
  if (!popup)
    return;
  popup->pending_jobs--;
  if (popup->closed) {
    if (popup->pending_jobs <= 0)
      free(popup);
    return;
  }
  if (!result || result->error != ERR_SUCCESS) {
    hw_popup_set_buttons_sensitive(popup, true);
    return;
  }
  if (popup->on_applied)
    popup->on_applied(popup->userdata);
  if (popup->window)
    window_close(popup->window);
}

static void on_hw_popup_mode_clicked(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  hwMODES_BTN_CTX *bctx = userdata;
  if (!bctx || !bctx->popup || bctx->popup->closed || bctx->popup->suppressing)
    return;
  hwMODES_POPUP *popup = bctx->popup;
  if (bctx->index >= popup->count || !popup->commands[bctx->index])
    return;
  hw_popup_set_buttons_sensitive(popup, false);
  popup->pending_jobs++;
  if (!client_queue_command(popup->ipc, 10, popup->commands[bctx->index],
                            on_hw_popup_result, popup)) {
    popup->pending_jobs--;
    hw_popup_set_buttons_sensitive(popup, true);
  }
}

static void on_hw_popup_close(gtkWIDGET *btn, void *userdata) {
  (void)btn;
  hwMODES_POPUP *popup = userdata;
  if (popup && popup->window)
    window_close(popup->window);
}

static bool hw_mode_matches_vcache(const char *id, const char *vcache_upper) {
  if (!id || !vcache_upper || !vcache_upper[0])
    return false;
  if (strcmp(id, "dual") == 0)
    return strstr(vcache_upper, "DUAL") != NULL;
  if (strcmp(id, "cache") == 0)
    return strstr(vcache_upper, "CACHE") != NULL &&
           strstr(vcache_upper, "DUAL") == NULL;
  if (strcmp(id, "frequency") == 0)
    return strstr(vcache_upper, "FREQUENCY") != NULL;
  if (strcmp(id, "default") == 0)
    return strstr(vcache_upper, "DEFAULT") != NULL;
  if (strcmp(id, "auto") == 0)
    return strstr(vcache_upper, "AUTO") != NULL ||
           strstr(vcache_upper, "CPPC") != NULL;
  return false;
}

void popup_style_show_hardware_modes(gtkWINDOW *parent, guiIPC *ipc,
                                     void (*on_applied)(void *userdata),
                                     void *userdata) {
  const cardSPEC *spec = card_switcher_spec();
  if (!parent || !spec)
    return;

  gtkWIDGET *body = NULL;
  gtkWINDOW *win =
      popups_create_shell(parent, "Hardware Modes", 520, 290, true, &body);
  if (!win || !body)
    return;

  hwMODES_POPUP *popup = calloc(1, sizeof(*popup));
  if (!popup) {
    window_close(win);
    return;
  }
  popup->window = win;
  popup->ipc = ipc;
  popup->on_applied = on_applied;
  popup->userdata = userdata;

  const modelSTATE *model = client_model_const(ipc);
  const char *vcache = (model && model->connected) ? model->vcache : "";

  gtkWIDGET *imm = immediate_new("SELECT HARDWARE MODE (APPLIES IMMEDIATELY)");
  popup->suppressing = true;
  for (size_t i = 0; i < spec->item_count && i < MODE_COUNT; i++) {
    const cardITEM *item = &spec->items[i];
    const char *label =
        (item->id && strcmp(item->id, "auto") == 0) ? "Auto/Reset" : item->label;
    gtkWIDGET *btn = control_toggle_new(label);
    bool active = hw_mode_matches_vcache(item->id, vcache);
    if (active)
      widget_set_css_class(btn, "x3d-mode-active");
    widget_set_active(btn, active);
    popup->btns[popup->count] = btn;
    popup->commands[popup->count] = item->apply_command;
    popup->btn_ctxs[popup->count].popup = popup;
    popup->btn_ctxs[popup->count].index = popup->count;
    widget_connect_clicked(btn, on_hw_popup_mode_clicked,
                           &popup->btn_ctxs[popup->count]);
    popup->count++;
  }
  popup->suppressing = false;
  immediate_set_grid_items(imm, popup->btns, popup->count);
  widget_append(body, imm);

  gtkWIDGET *close_btn = control_button_new("Close");
  widget_set_css_class(close_btn, "x3d-cta-btn");
  widget_set_align(close_btn, CONTROL_ALIGN_END, CONTROL_ALIGN_CENTER);
  widget_connect_clicked(close_btn, on_hw_popup_close, popup);
  widget_append(body, close_btn);

  window_connect_destroy(win, hw_popup_destroy, popup);
  window_present(win);
}
