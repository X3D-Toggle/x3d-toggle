#include "pg_gpu.h"

#include "../core/popups.h"
#include "../core/widgets.h"
#include "buttons.h"
#include "gpu_telemetry.h"
#include "pg_common.h"

static struct {
  pgCTX ctx;
  gtkWIDGET *root;
  gtkWIDGET *dd_gpu_select;
  gtkWIDGET *lbl_gpu_meta;
  gtkWIDGET *lbl_gpu_telemetry;
  gtkWIDGET *btn_gpu_lact;
  gtkWIDGET *btn_gpu_corectrl;
  gtkWIDGET *lbl_gpu_no_tools;

  gpuINFO *gpus;
  size_t gpu_count;
  bool gpus_probed;
  bool updating_dd;
  timerSTATE *gpu_timer;
} g_gpu;

static size_t discover_gpus(gpuINFO **gpus_out, unsigned *preferred_out) {
  *gpus_out = NULL;
  if (preferred_out)
    *preferred_out = 0;

  gpuDEVICE found[8];
  unsigned pref = 0;
  size_t count = gpu_telemetry_discover(found, PG_COUNT(found), &pref);
  if (count == 0)
    return 0;

  gpuINFO *gpus = calloc(count, sizeof(*gpus));
  if (!gpus)
    return 0;
  for (size_t i = 0; i < count; i++) {
    pg_copy(gpus[i].hwmon_path, sizeof(gpus[i].hwmon_path),
            found[i].hwmon_path);
    pg_copy(gpus[i].card_name, sizeof(gpus[i].card_name), found[i].card_name);
    pg_copy(gpus[i].pci_slot, sizeof(gpus[i].pci_slot), found[i].pci_slot);
    pg_copy(gpus[i].label, sizeof(gpus[i].label), found[i].label);
    gpus[i].is_discrete = found[i].is_discrete;
  }
  if (preferred_out)
    *preferred_out = pref;
  *gpus_out = gpus;
  return count;
}

static void read_gpu_telemetry(const gpuINFO *gpu, gpuTELEMETRY *out) {
  if (!out)
    return;
  memset(out, 0, sizeof(*out));
  gpuDEVICE dev;
  memset(&dev, 0, sizeof(dev));
  if (gpu) {
    pg_copy(dev.hwmon_path, sizeof(dev.hwmon_path), gpu->hwmon_path);
    pg_copy(dev.card_name, sizeof(dev.card_name), gpu->card_name);
    pg_copy(dev.pci_slot, sizeof(dev.pci_slot), gpu->pci_slot);
    pg_copy(dev.label, sizeof(dev.label), gpu->label);
    dev.is_discrete = gpu->is_discrete;
  }
  gpuSAMPLE sample;
  gpu_telemetry_sample(gpu ? &dev : NULL, &sample);
  pg_copy(out->load, sizeof(out->load), sample.load);
  pg_copy(out->clocks, sizeof(out->clocks), sample.clocks);
  pg_copy(out->memory, sizeof(out->memory), sample.memory);
  pg_copy(out->power, sizeof(out->power), sample.power);
  pg_copy(out->temperatures, sizeof(out->temperatures), sample.temperatures);
  pg_copy(out->fan, sizeof(out->fan), sample.fan);
  out->load_percent = sample.load_percent;
  out->sclk_mhz = sample.sclk_mhz;
  out->vram_used_gib = sample.vram_used_gib;
  out->vram_total_gib = sample.vram_total_gib;
  out->power_w = sample.power_w;
  out->power_cap_w = sample.power_cap_w;
  out->temperature_c = sample.temperature_c;
  out->temp_hotspot_c = sample.temp_hotspot_c;
  out->fan_pct = sample.fan_pct;
}

static void refresh_gpu_card(void) {
  if (!g_gpu.lbl_gpu_telemetry)
    return;
  if (!g_gpu.gpus || g_gpu.gpu_count == 0) {
    widget_set_visible(g_gpu.lbl_gpu_meta, false);
    control_label_set_text(g_gpu.lbl_gpu_telemetry,
                           "  No supported AMD GPU detected");
    return;
  }
  unsigned idx = widget_get_selected(g_gpu.dd_gpu_select);
  if (idx >= g_gpu.gpu_count)
    idx = 0;

  const gpuINFO *gpu = &g_gpu.gpus[idx];
  char meta[192];
  snprintf(meta, sizeof(meta), "%s  •  PCI %s", gpu->card_name, gpu->pci_slot);
  control_label_set_text(g_gpu.lbl_gpu_meta, meta);
  widget_set_visible(g_gpu.lbl_gpu_meta, true);

  gpuTELEMETRY tel;
  read_gpu_telemetry(gpu, &tel);
  controlKV_ROW rows[] = {
      {"GPU Load", tel.load},
      {"Clocks", tel.clocks},
      {"VRAM Usage", tel.memory},
      {"Power (PPT)", tel.power},
      {"Temperatures", tel.temperatures},
      {"Fan Speed", tel.fan},
  };
  control_label_set_kv_rows(g_gpu.lbl_gpu_telemetry, rows, PG_COUNT(rows), 2,
                            16);
}

static bool gpu_timer_cb(void *userdata) {
  (void)userdata;
  const char *vis = view_visible_page(g_gpu.ctx.view);
  if (!vis || strcmp(vis, "gpu") != 0) {
    g_gpu.gpu_timer = NULL;
    return false;
  }
  refresh_gpu_card();
  return true;
}

static void on_gpu_dd_changed(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  if (!g_gpu.updating_dd)
    refresh_gpu_card();
}

static void on_gpu_dash_activated(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  const gpuINFO *gpu = NULL;
  if (g_gpu.gpus && g_gpu.gpu_count > 0) {
    unsigned idx = widget_get_selected(g_gpu.dd_gpu_select);
    if (idx >= g_gpu.gpu_count)
      idx = 0;
    gpu = &g_gpu.gpus[idx];
  }
  popups_show_telemetry(g_gpu.ctx.parent, g_gpu.ctx.ipc, TELEMETRY_GPU, gpu);
}

static void on_launcher_result(const clientJOB_RESULT *result, void *userdata) {
  const char *name = userdata;
  if (result && result->error != ERR_SUCCESS) {
    char msg[96];
    snprintf(msg, sizeof(msg), "Failed to launch %s", name ? name : "tool");
    pg_notify(&g_gpu.ctx, msg);
  }
}

static void on_lact_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  const buttonSPEC *btn = button_find("lact");
  if (btn)
    (void)client_queue_button(g_gpu.ctx.ipc, btn, false, false,
                              on_launcher_result, "LACT");
}

static void on_corectrl_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  const buttonSPEC *btn = button_find("corectrl");
  if (btn)
    (void)client_queue_button(g_gpu.ctx.ipc, btn, false, false,
                              on_launcher_result, "CoreCtrl");
}

static gtkWIDGET *build(const pgCTX *ctx) {
  g_gpu.ctx = *ctx;
  popups_register_samplers(NULL, read_gpu_telemetry);

  gtkWIDGET *page = view_add_page(ctx->view, "gpu", "GPU");
  if (!page)
    return NULL;
  g_gpu.root = page;

  gtkWIDGET *w_dash = card_current_new("GPU DASHBOARD", true);
  gtkWIDGET *btn_live = control_popup_button_new("Live GPU Stats");
  widget_set_css_class(btn_live, "x3d-live-stats-pill");
  widget_connect_clicked(btn_live, on_gpu_dash_activated, NULL);
  card_current_add_header_suffix(w_dash, btn_live);
  static const char *const k_placeholder[] = {"Scanning AMD GPUs..."};
  g_gpu.dd_gpu_select = control_dropdown_new(k_placeholder, 1);
  widget_set_visible(g_gpu.dd_gpu_select, false);
  card_current_add_header_suffix(w_dash, g_gpu.dd_gpu_select);

  gtkWIDGET *body = card_current_body(w_dash);
  g_gpu.lbl_gpu_meta = pg_subtitle_label("");
  widget_set_visible(g_gpu.lbl_gpu_meta, false);
  g_gpu.lbl_gpu_telemetry = pg_value_label("Scanning AMD GPUs...");
  widget_append(body, g_gpu.lbl_gpu_meta);
  widget_append(body, g_gpu.lbl_gpu_telemetry);
  widget_append(page, w_dash);

  gtkWIDGET *launch_grid = control_grid_new();
  control_grid_set_homogeneous(launch_grid, true, false);
  control_grid_set_spacing(launch_grid, 10, 0);
  widget_set_expand(launch_grid, true, false);
  g_gpu.btn_gpu_corectrl = control_button_new("CoreCtrl");
  g_gpu.btn_gpu_lact = control_button_new("LACT");
  widget_set_css_class(g_gpu.btn_gpu_corectrl, "x3d-primary");
  widget_set_css_class(g_gpu.btn_gpu_lact, "x3d-primary");
  widget_set_expand(g_gpu.btn_gpu_corectrl, true, false);
  widget_set_expand(g_gpu.btn_gpu_lact, true, false);
  gtkWIDGET *launch_spacer = control_box_new(false, 0);
  widget_set_expand(launch_spacer, true, false);
  gtkWIDGET *cc_slot = control_box_new(false, 0);
  widget_set_expand(cc_slot, true, false);
  widget_append(cc_slot, g_gpu.btn_gpu_corectrl);
  gtkWIDGET *lact_slot = control_box_new(false, 0);
  widget_set_expand(lact_slot, true, false);
  widget_append(lact_slot, g_gpu.btn_gpu_lact);
  control_grid_attach(launch_grid, launch_spacer, 0, 0, 1, 1);
  control_grid_attach(launch_grid, cc_slot, 1, 0, 1, 1);
  control_grid_attach(launch_grid, lact_slot, 2, 0, 1, 1);
  widget_append(page, launch_grid);

  g_gpu.lbl_gpu_no_tools = pg_subtitle_label(
      "No supported GPU launcher installed (LACT, CoreCtrl)");
  widget_set_align(g_gpu.lbl_gpu_no_tools, CONTROL_ALIGN_CENTER,
                   CONTROL_ALIGN_CENTER);
  widget_set_visible(g_gpu.lbl_gpu_no_tools, false);
  widget_append(page, g_gpu.lbl_gpu_no_tools);

  card_current_connect_activated(w_dash, on_gpu_dash_activated, NULL);
  widget_connect_changed(g_gpu.dd_gpu_select, on_gpu_dd_changed, NULL);
  widget_connect_clicked(g_gpu.btn_gpu_lact, on_lact_clicked, NULL);
  widget_connect_clicked(g_gpu.btn_gpu_corectrl, on_corectrl_clicked, NULL);

  widgets_register_page_root(CARD_PAGE_GPU, page);
  widgets_append_dropin_cards(ctx, CARD_PAGE_GPU, page);
  return page;
}

static void deactivate(const pgCTX *ctx) {
  (void)ctx;
  if (g_gpu.gpu_timer) {
    timer_remove(g_gpu.gpu_timer);
    g_gpu.gpu_timer = NULL;
  }
}

static void activate(const pgCTX *ctx) {
  if (ctx)
    g_gpu.ctx = *ctx;
  deactivate(ctx);

  if (!g_gpu.gpus_probed) {
    g_gpu.gpus_probed = true;
    unsigned pref = 0;
    g_gpu.gpu_count = discover_gpus(&g_gpu.gpus, &pref);
    if (g_gpu.gpu_count == 0) {
      widget_set_visible(g_gpu.dd_gpu_select, false);
    } else {
      const char **labels = calloc(g_gpu.gpu_count, sizeof(*labels));
      if (labels) {
        for (size_t i = 0; i < g_gpu.gpu_count; i++)
          labels[i] = g_gpu.gpus[i].label;
        g_gpu.updating_dd = true;
        control_dropdown_set_items(g_gpu.dd_gpu_select, labels,
                                   g_gpu.gpu_count);
        widget_set_selected(g_gpu.dd_gpu_select, pref);
        g_gpu.updating_dd = false;
        free(labels);
      }
      widget_set_visible(g_gpu.dd_gpu_select, true);
    }
  }

  bool force = client_get_force_unsupported(g_gpu.ctx.ipc);
  bool has_lact = force || button_launcher_installed("lact");
  bool has_cc = force || button_launcher_installed("corectrl");
  widget_set_visible(g_gpu.btn_gpu_lact, has_lact);
  widget_set_visible(g_gpu.btn_gpu_corectrl, has_cc);
  widget_set_visible(g_gpu.lbl_gpu_no_tools, !has_lact && !has_cc);

  refresh_gpu_card();
  if (g_gpu.gpu_count > 0) {
    unsigned ms = client_get_update_interval_ms(g_gpu.ctx.ipc);
    g_gpu.gpu_timer =
        timer_add(ms >= 250 ? ms : 500, true, gpu_timer_cb, NULL, NULL);
  }
  widgets_refresh_dropin_cards(CARD_PAGE_GPU);
}

static void refresh(const pgCTX *ctx) {
  if (ctx)
    g_gpu.ctx = *ctx;
  refresh_gpu_card();
  widgets_refresh_dropin_cards(CARD_PAGE_GPU);
}

static void on_interval_changed(const pgCTX *ctx, unsigned interval_ms) {
  (void)ctx;
  if (g_gpu.gpu_timer) {
    timer_remove(g_gpu.gpu_timer);
    g_gpu.gpu_timer = timer_add(interval_ms >= 250 ? interval_ms : 500, true,
                                gpu_timer_cb, NULL, NULL);
  }
}

static bool has_dirty(void) { return widgets_page_has_dirty(CARD_PAGE_GPU); }
static bool has_staged(void) { return widgets_page_has_staged(CARD_PAGE_GPU); }
static bool apply_all(void) { return widgets_page_apply_all(CARD_PAGE_GPU); }
static void cancel_all(void) { widgets_page_cancel_all(CARD_PAGE_GPU); }
static void default_all(void) { widgets_page_default_all(CARD_PAGE_GPU); }

const pgMODULE *pg_gpu_get_module(void) {
  static const pgMODULE module = {
      .id = "gpu",
      .title = "GPU",
      .divider_after = true,
      .build = build,
      .refresh = refresh,
      .activate = activate,
      .deactivate = deactivate,
      .has_dirty = has_dirty,
      .has_staged = has_staged,
      .apply_all = apply_all,
      .cancel_all = cancel_all,
      .default_all = default_all,
      .on_interval_changed = on_interval_changed,
  };
  return &module;
}
