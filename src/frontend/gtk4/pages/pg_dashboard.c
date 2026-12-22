#include "pg_dashboard.h"

#include "../core/popups.h"
#include "../core/widgets.h"
#include "pg_common.h"

static struct {
  pgCTX ctx;
  gtkWIDGET *root;
  gtkWIDGET *lbl_service;
  gtkWIDGET *lbl_hardware;
  gtkWIDGET *lbl_system;
  gtkWIDGET *lbl_aod;
} g_dash;

static void format_amps(char *out, size_t size, int has, double value,
                        double limit) {
  if (!has)
    pg_copy(out, size, "N/A");
  else if (limit > 0.0)
    snprintf(out, size, "%.1f A / %.0f A", value, limit);
  else
    snprintf(out, size, "%.1f A", value);
}

static void render(void) {
  const modelSTATE *model = client_model_const(g_dash.ctx.ipc);
  if (!model || !g_dash.lbl_service)
    return;
  bool online = model->connected != 0;

  char sock_status[64] = {0};
  (void)model_lookup(model, "IPC", sock_status, sizeof(sock_status));

  char sched_mode[128] = {0};
  model_format_scheduler_mode(model, sched_mode, sizeof(sched_mode));

  controlKV_ROW service_rows[] = {
      {"Service Status", online ? pg_or(model->service, "ACTIVE") : "STOPPED"},
      {"IPC Status",
       online ? pg_or(sock_status, "SOCKET ONLINE") : "SOCKET OFFLINE"},
      {"eBPF Health", online ? pg_or(model->ebpf, "N/A") : "INACTIVE"},
      {"Process Tracked", online ? pg_or(model->det_tracked, "0") : "0"},
      {"Scheduler Mode", sched_mode},
  };
  control_label_set_kv_rows(g_dash.lbl_service, service_rows,
                            PG_COUNT(service_rows), 2, 17);

  controlKV_ROW hw_rows[] = {
      {"v-Cache Mode", pg_or(model->vcache, "N/A")},
      {"Boost Mode", pg_or(model->boost, "N/A")},
      {"CCD State", pg_or(model->ccd, "N/A")},
      {"CCD0 State", pg_or(model->ccd0, "N/A")},
      {"CCD1 State", pg_or(model->ccd1, "N/A")},
  };
  control_label_set_kv_rows(g_dash.lbl_hardware, hw_rows, PG_COUNT(hw_rows), 2,
                            16);

  controlKV_ROW sys_rows[6];
  size_t sys_count = 0;
  sys_rows[sys_count++] =
      (controlKV_ROW){"Driver Mode", pg_or(model->driver, "N/A")};
  sys_rows[sys_count++] =
      (controlKV_ROW){"EPP Profile", pg_or(model->epp, "N/A")};
  if (model_dynamic_epp_visible(model)) {
    sys_rows[sys_count++] =
        (controlKV_ROW){"Dynamic EPP", model_dynamic_epp_label(model)};
  }
  sys_rows[sys_count++] =
      (controlKV_ROW){"Governor", pg_or(model->governor, "N/A")};
  sys_rows[sys_count++] =
      (controlKV_ROW){"SMT Status", pg_or(model->smt, "N/A")};
  sys_rows[sys_count++] =
      (controlKV_ROW){"Platform", pg_or(model->platform, "N/A")};
  control_label_set_kv_rows(g_dash.lbl_system, sys_rows, sys_count, 2, 16);

  const AodLiveStats *live = &model->aod_live;
  char ppt[96], tdc[96], edc[96], mem[96];
  if (pg_text_valid(model->ppt))
    pg_copy(ppt, sizeof(ppt), model->ppt);
  else if (live->has_ppt && live->ppt_lim_w > 0.0)
    snprintf(ppt, sizeof(ppt), "%.1f W / %.0f W", live->ppt_val_w,
             live->ppt_lim_w);
  else if (live->has_ppt)
    snprintf(ppt, sizeof(ppt), "%.1f W", live->ppt_val_w);
  else
    pg_copy(ppt, sizeof(ppt), "N/A");
  if (pg_text_valid(model->tdc))
    pg_copy(tdc, sizeof(tdc), model->tdc);
  else
    format_amps(tdc, sizeof(tdc), live->has_tdc, live->tdc_val_a,
                live->tdc_lim_a);
  if (pg_text_valid(model->edc))
    pg_copy(edc, sizeof(edc), model->edc);
  else
    format_amps(edc, sizeof(edc), live->has_edc, live->edc_val_a,
                live->edc_lim_a);
  if (pg_text_valid(model->mem))
    pg_copy(mem, sizeof(mem), model->mem);
  else if (live->has_mem)
    snprintf(mem, sizeof(mem), "%d MT/s", live->mem_mhz * 2);
  else
    pg_copy(mem, sizeof(mem), "N/A");
  bool aod_on = model->aod_supported || live->wmi_online;
  const char *throttled = pg_text_valid(model->cpu_throttled)
                              ? model->cpu_throttled
                              : (live->cpu_throttled ? "Yes" : "No");
  controlKV_ROW aod_rows[] = {
      {"PPT", ppt},
      {"TDC", tdc},
      {"EDC", edc},
      {"DRAM Speed", mem},
      {"CPU Throttled", throttled},
      {"AOD Status", aod_on ? "ONLINE" : "OFFLINE"},
  };
  control_label_set_kv_rows(g_dash.lbl_aod, aod_rows, PG_COUNT(aod_rows), 2,
                            16);
}

static void on_service_activated(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  if (g_dash.ctx.request_navigate)
    g_dash.ctx.request_navigate(g_dash.ctx.frame, "service_behavior_view",
                                true);
}

static void on_hw_modes_applied(void *userdata) {
  (void)userdata;
  if (g_dash.ctx.poll_dashboard_now)
    g_dash.ctx.poll_dashboard_now(g_dash.ctx.frame);
}

static void on_hw_activated(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  popups_show_hardware_modes(g_dash.ctx.parent, g_dash.ctx.ipc,
                             on_hw_modes_applied, NULL);
}

static void on_sys_activated(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  if (g_dash.ctx.request_navigate)
    g_dash.ctx.request_navigate(g_dash.ctx.frame, "system_profile_view", true);
}

static void on_aod_activated(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  popups_show_telemetry(g_dash.ctx.parent, g_dash.ctx.ipc, TELEMETRY_AOD,
                        NULL);
}

static gtkWIDGET *status_card(const char *title, const char *placeholder,
                              gtkWIDGET **label_out, widgetCALLBACK activated) {
  gtkWIDGET *card = card_current_new(title, true);
  widget_set_expand(card, true, false);
  widget_set_align(card, CONTROL_ALIGN_FILL, CONTROL_ALIGN_FILL);
  gtkWIDGET *label = pg_value_label(placeholder);
  widget_append(card_current_body(card), label);
  card_current_connect_activated(card, activated, NULL);
  *label_out = label;
  return card;
}

static gtkWIDGET *build(const pgCTX *ctx) {
  g_dash.ctx = *ctx;
  gtkWIDGET *root = view_add_page(ctx->view, "dashboard", NULL);
  if (!root)
    return NULL;
  g_dash.root = root;
  widget_set_expand(root, true, true);

  gtkWIDGET *hero = control_box_new(true, 0);
  widget_set_css_class(hero, "x3d-hero");
  widget_set_expand(hero, true, false);
  widget_append(root, hero);

  gtkWIDGET *grid = control_grid_new();
  control_grid_set_homogeneous(grid, true, false);
  control_grid_set_spacing(grid, 14, 14);
  widget_set_expand(grid, true, false);
  widget_set_align(grid, CONTROL_ALIGN_FILL, CONTROL_ALIGN_START);

  control_grid_attach(
      grid,
      status_card("SERVICE STATUS", "Connecting to runtime service...",
                  &g_dash.lbl_service, on_service_activated),
      0, 0, 1, 1);
  control_grid_attach(grid,
                      status_card("HARDWARE STATUS", "Probing CCD topology...",
                                  &g_dash.lbl_hardware, on_hw_activated),
                      1, 0, 1, 1);
  control_grid_attach(grid,
                      status_card("SYSTEM PROFILE", "Reading amd_pstate...",
                                  &g_dash.lbl_system, on_sys_activated),
                      0, 1, 1, 1);
  control_grid_attach(grid,
                      status_card("POWER & CURRENT LIMITS STATUS",
                                  "Probing SMU / RAPL...", &g_dash.lbl_aod,
                                  on_aod_activated),
                      1, 1, 1, 1);
  widget_append(root, grid);

  widgets_register_page_root(CARD_PAGE_DASHBOARD, root);
  widgets_append_dropin_cards(ctx, CARD_PAGE_DASHBOARD, root);
  render();
  return root;
}

static void refresh(const pgCTX *ctx) {
  if (ctx)
    g_dash.ctx = *ctx;
  render();
  widgets_refresh_dropin_cards(CARD_PAGE_DASHBOARD);
}

static bool has_dirty(void) {
  return widgets_page_has_dirty(CARD_PAGE_DASHBOARD);
}
static bool has_staged(void) {
  return widgets_page_has_staged(CARD_PAGE_DASHBOARD);
}
static bool apply_all(void) {
  return widgets_page_apply_all(CARD_PAGE_DASHBOARD);
}
static void cancel_all(void) { widgets_page_cancel_all(CARD_PAGE_DASHBOARD); }
static void default_all(void) {
  widgets_page_default_all(CARD_PAGE_DASHBOARD);
}

const pgMODULE *pg_dashboard_get_module(void) {
  static const pgMODULE module = {
      .id = "dashboard",
      .title = "Dashboard",
      .build = build,
      .refresh = refresh,
      .has_dirty = has_dirty,
      .has_staged = has_staged,
      .apply_all = apply_all,
      .cancel_all = cancel_all,
      .default_all = default_all,
  };
  return &module;
}
