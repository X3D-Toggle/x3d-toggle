#include "pg_service.h"

#include "../core/widgets.h"
#include "buttons.h"
#include "pg_common.h"
#include "pg_widgets.h"
#include "sni_core.h"

static const char *const k_detect_labels[] = {"Strict", "Loose"};
static const char *const k_falls[] = {"default", "cache", "frequency"};
static const char *const k_states[] = {"default", "auto", "manual"};
static const char *const k_lc_labels[4] = {"Wake", "Sleep", "Stop", "Enable"};
static const char *const k_lc_cmds[4] = {"SERVICE_WAKE", "SET_RUNTIME manual",
                                         "SERVICE_DISABLE",
                                         "SET_RUNTIME default"};

typedef struct {
  gtkWIDGET *stg;
  sliderSTATE *sc_polling_interval;
  sliderSTATE *sc_load_threshold;
  gtkWIDGET *tb_watch_mode;
  gtkWIDGET *dd_detection_level;
  gtkWIDGET *dd_fallback_profile;
  gtkWIDGET *dd_runtime_state;
  gtkWIDGET *tb_ebpf_enable;
  gtkWIDGET *tb_systemd_persist;
  gtkWIDGET *tb_adv_options;
} svcBEHAVIOR_CONTROLS;

static struct {
  pgCTX ctx;
  gtkWIDGET *root;
  gtkWIDGET *sb_standalone_root;
  gtkWIDGET *card_conflicts;
  gtkWIDGET *lbl_conflicts;

  svcBEHAVIOR_CONTROLS main;
  svcBEHAVIOR_CONTROLS standalone;
  gtkWIDGET *tb_autostart;
  bool suppress_live_toggles;
} g_svc;

static void sync_behavior_card(svcBEHAVIOR_CONTROLS *c,
                               const clientPAGE_SNAPSHOT *snapshot,
                               bool force) {
  if (!c || !c->stg || !snapshot || !g_svc.ctx.cards)
    return;
  if (!force && staged_get_dirty(c->stg))
    return;

  const char *pv = widgets_snapshot_text(snapshot, g_svc.ctx.cards,
                                         "service-behavior", "polling-interval");
  const char *lv = widgets_snapshot_text(snapshot, g_svc.ctx.cards,
                                         "service-behavior", "load-threshold");
  const char *wm = widgets_snapshot_text(snapshot, g_svc.ctx.cards,
                                         "service-behavior", "irq-watch");
  const char *dl = widgets_snapshot_text(snapshot, g_svc.ctx.cards,
                                         "service-behavior", "detection-level");
  const char *fb = widgets_snapshot_text(snapshot, g_svc.ctx.cards,
                                         "service-behavior", "fallback-profile");
  const char *st = widgets_snapshot_text(snapshot, g_svc.ctx.cards,
                                         "service-behavior", "runtime-state");
  const char *eb = widgets_snapshot_text(snapshot, g_svc.ctx.cards,
                                         "service-behavior", "ebpf");

  staged_set_syncing(c->stg, true);
  control_slider_set_value(c->sc_polling_interval,
                           (pv && pv[0]) ? atof(pv) : 3.0);
  control_slider_set_value(c->sc_load_threshold,
                           (lv && lv[0]) ? atof(lv) : 50.0);
  widget_set_active(c->tb_watch_mode, widgets_text_is_true(wm));
  int det = (dl && dl[0]) ? atoi(dl) : 2;
  widget_set_selected(c->dd_detection_level,
                      (det >= 2 || (dl && strcasecmp(dl, "loose") == 0)) ? 1U
                                                                         : 0U);
  widget_set_selected(c->dd_fallback_profile,
                      pg_index_of(k_falls, PG_COUNT(k_falls), fb));
  widget_set_selected(c->dd_runtime_state,
                      pg_index_of(k_states, PG_COUNT(k_states), st));
  widget_set_active(c->tb_ebpf_enable,
                    (eb && eb[0]) ? widgets_text_is_true(eb) : true);
  staged_set_syncing(c->stg, false);
}

static void on_service_snapshot(const clientPAGE_SNAPSHOT *snapshot,
                                void *userdata) {
  bool force = userdata != NULL;
  sync_behavior_card(&g_svc.main, snapshot, force);
  sync_behavior_card(&g_svc.standalone, snapshot, force);
}

static void sync_conflict_banner(void) {
  if (!g_svc.card_conflicts || !g_svc.lbl_conflicts)
    return;
  const modelSTATE *model = client_model_const(g_svc.ctx.ipc);
  bool irqbal = model && model->irqbalance_active != 0;
  bool ananicy = model && model->ananicy_cpp_active != 0;
  bool gamemode = model && model->gamemode_renice_active != 0;
  bool any = irqbal || ananicy || gamemode;
  widget_set_visible(g_svc.card_conflicts, any);
  if (!any)
    return;

  char body[768] = {0};
  size_t used = 0;
  if (irqbal) {
    int w = snprintf(
        body + used, sizeof(body) - used,
        "%s• irqbalance.service is active — may override GPU and peripheral "
        "IRQ affinity steering.",
        used > 0 ? "\n" : "");
    if (w > 0 && (size_t)w < sizeof(body) - used)
      used += (size_t)w;
  }
  if (ananicy) {
    int w = snprintf(
        body + used, sizeof(body) - used,
        "%s• ananicy-cpp.service is active — may override per-process nice "
        "and I/O priority rules.",
        used > 0 ? "\n" : "");
    if (w > 0 && (size_t)w < sizeof(body) - used)
      used += (size_t)w;
  }
  if (gamemode) {
    int w = snprintf(
        body + used, sizeof(body) - used,
        "%s• gamemoded is active with renice > 0 — may override process nice "
        "priorities. Set renice=0 in gamemode.ini to resolve the priority "
        "conflict without disabling GameMode's screen/sleep inhibition.",
        used > 0 ? "\n" : "");
    if (w > 0 && (size_t)w < sizeof(body) - used)
      used += (size_t)w;
  }
  control_label_set_text(g_svc.lbl_conflicts, body);
}

static void sync_live_rows(void) {
  const modelSTATE *model = client_model_const(g_svc.ctx.ipc);
  bool boot = model && model->policy.valid && model->policy.boot_enabled;
  bool adv = client_get_adv_enabled(g_svc.ctx.ipc);
  bool autostart = sni_autostart_is_enabled(NULL) != 0;
  g_svc.suppress_live_toggles = true;
  if (g_svc.main.tb_systemd_persist)
    widget_set_active(g_svc.main.tb_systemd_persist, boot);
  if (g_svc.main.tb_adv_options)
    widget_set_active(g_svc.main.tb_adv_options, adv);
  if (g_svc.standalone.tb_systemd_persist)
    widget_set_active(g_svc.standalone.tb_systemd_persist, boot);
  if (g_svc.standalone.tb_adv_options)
    widget_set_active(g_svc.standalone.tb_adv_options, adv);
  if (g_svc.tb_autostart)
    widget_set_active(g_svc.tb_autostart, autostart);
  g_svc.suppress_live_toggles = false;
  sync_conflict_banner();
}

static void on_service_default(gtkWIDGET *w, void *d) {
  (void)w;
  svcBEHAVIOR_CONTROLS *c = d ? (svcBEHAVIOR_CONTROLS *)d : &g_svc.main;
  control_slider_set_value(c->sc_polling_interval, 3.0);
  control_slider_set_value(c->sc_load_threshold, 50.0);
  widget_set_active(c->tb_watch_mode, false);
  widget_set_selected(c->dd_detection_level, 1);
  widget_set_selected(c->dd_fallback_profile, 0);
  widget_set_selected(c->dd_runtime_state, 0);
  widget_set_active(c->tb_ebpf_enable, true);
}

static void on_service_cancel(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  (void)widgets_request_snapshot(&g_svc.ctx, CARD_PAGE_SERVICE,
                                 on_service_snapshot, (void *)1);
}

static void on_sb_standalone_applied(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  if (g_svc.ctx.poll_dashboard_now)
    g_svc.ctx.poll_dashboard_now(g_svc.ctx.frame);
  if (g_svc.ctx.perform_switch)
    g_svc.ctx.perform_switch(g_svc.ctx.frame, "dashboard", true);
}

static bool on_service_apply(gtkWIDGET *w, void *d) {
  svcBEHAVIOR_CONTROLS *c = d ? (svcBEHAVIOR_CONTROLS *)d : &g_svc.main;
  bool is_standalone = (c == &g_svc.standalone);
  char c_poll[64], c_load[64], c_watch[64], c_det[64], c_fb[64], c_st[64],
      c_ebpf[64], c_set_rt[64];
  unsigned fb_idx = widget_get_selected(c->dd_fallback_profile);
  unsigned st_idx = widget_get_selected(c->dd_runtime_state);
  const char *fb = fb_idx < PG_COUNT(k_falls) ? k_falls[fb_idx] : "default";
  const char *st = st_idx < PG_COUNT(k_states) ? k_states[st_idx] : "default";

  snprintf(c_poll, sizeof(c_poll), "SET_CONFIG POLLING_INTERVAL %d",
           control_slider_get_int(c->sc_polling_interval));
  snprintf(c_load, sizeof(c_load), "SET_CONFIG LOAD_THRESHOLD %d",
           control_slider_get_int(c->sc_load_threshold));
  snprintf(c_watch, sizeof(c_watch), "SET_CONFIG IRQ_WATCH %d",
           widget_get_active(c->tb_watch_mode) ? 1 : 0);
  snprintf(c_det, sizeof(c_det), "SET_CONFIG DETECTION_LEVEL %d",
           widget_get_selected(c->dd_detection_level) >= 1 ? 2 : 1);
  snprintf(c_fb, sizeof(c_fb), "SET_CONFIG FALLBACK_PROFILE %s", fb);
  snprintf(c_st, sizeof(c_st), "SET_CONFIG RUNTIME_STATE %s", st);
  snprintf(c_ebpf, sizeof(c_ebpf), "SET_CONFIG EBPF_ENABLE %d",
           widget_get_active(c->tb_ebpf_enable) ? 1 : 0);
  snprintf(c_set_rt, sizeof(c_set_rt), "SET_RUNTIME %s", st);

  const char *cmds[] = {c_poll, c_load, c_watch,  c_det,     c_fb,
                        c_st,   c_ebpf, c_set_rt, "CONFIG_SYNC"};
  return widgets_queue_staged_commands(
      &g_svc.ctx, w, cmds, PG_COUNT(cmds),
      is_standalone ? on_sb_standalone_applied : NULL, NULL);
}

static void on_sb_standalone_close(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  if (g_svc.ctx.perform_switch)
    g_svc.ctx.perform_switch(g_svc.ctx.frame, "dashboard", true);
}

static void on_lifecycle_result(const clientJOB_RESULT *result,
                                void *userdata) {
  (void)userdata;
  if (!result || result->error != ERR_SUCCESS) {
    pg_notify(&g_svc.ctx, "Lifecycle command failed (runtime IPC error)");
    return;
  }
  pg_notify(&g_svc.ctx, "Lifecycle command completed");
  if (g_svc.ctx.poll_dashboard_now)
    g_svc.ctx.poll_dashboard_now(g_svc.ctx.frame);
}

static void on_lifecycle_clicked(gtkWIDGET *w, void *userdata) {
  (void)w;
  const char *cmd = userdata;
  if (!cmd || !cmd[0])
    return;
  if (!client_queue_command(g_svc.ctx.ipc, 50, cmd, on_lifecycle_result, NULL))
    pg_notify(&g_svc.ctx, "Lifecycle command could not be queued");
}

static void on_autostart_changed(gtkWIDGET *tb, void *d) {
  (void)d;
  if (g_svc.suppress_live_toggles)
    return;
  bool enabled = widget_get_active(tb);
  if (sni_autostart_set_enabled(NULL, enabled ? 1 : 0, "gtk4") != ERR_SUCCESS) {
    pg_notify(&g_svc.ctx, "Failed to update desktop autostart entry");
    g_svc.suppress_live_toggles = true;
    widget_set_active(tb, sni_autostart_is_enabled(NULL) != 0);
    g_svc.suppress_live_toggles = false;
    return;
  }
  pg_notify(&g_svc.ctx, enabled ? "Desktop autostart enabled"
                                : "Desktop autostart disabled");
  if (g_svc.ctx.poll_dashboard_now)
    g_svc.ctx.poll_dashboard_now(g_svc.ctx.frame);
}

static void on_boot_result(const clientJOB_RESULT *result, void *userdata) {
  (void)userdata;
  if (!result || result->error != ERR_SUCCESS) {
    pg_notify(&g_svc.ctx, "Failed to update systemd boot persistence");
    sync_live_rows();
    return;
  }
  if (g_svc.ctx.poll_dashboard_now)
    g_svc.ctx.poll_dashboard_now(g_svc.ctx.frame);
}

static void on_systemd_persist_changed(gtkWIDGET *tb, void *d) {
  (void)d;
  if (g_svc.suppress_live_toggles)
    return;
  bool active = widget_get_active(tb);
  g_svc.suppress_live_toggles = true;
  if (g_svc.main.tb_systemd_persist && g_svc.main.tb_systemd_persist != tb)
    widget_set_active(g_svc.main.tb_systemd_persist, active);
  if (g_svc.standalone.tb_systemd_persist &&
      g_svc.standalone.tb_systemd_persist != tb)
    widget_set_active(g_svc.standalone.tb_systemd_persist, active);
  g_svc.suppress_live_toggles = false;
  const buttonSPEC *btn = button_find("service-boot");
  if (!btn || !client_queue_button(g_svc.ctx.ipc, btn, active, false,
                                   on_boot_result, NULL)) {
    pg_notify(&g_svc.ctx, "Systemd boot update could not be queued");
    sync_live_rows();
  }
}

static void on_adv_result(const clientJOB_RESULT *result, void *userdata) {
  (void)userdata;
  if (!result || result->error != ERR_SUCCESS) {
    pg_notify(&g_svc.ctx, "Failed to persist Advanced Options state");
    sync_live_rows();
    return;
  }
  if (g_svc.ctx.poll_dashboard_now)
    g_svc.ctx.poll_dashboard_now(g_svc.ctx.frame);
}

static void on_adv_options_changed(gtkWIDGET *tb, void *d) {
  (void)d;
  if (g_svc.suppress_live_toggles)
    return;
  bool enabled = widget_get_active(tb);
  g_svc.suppress_live_toggles = true;
  if (g_svc.main.tb_adv_options && g_svc.main.tb_adv_options != tb)
    widget_set_active(g_svc.main.tb_adv_options, enabled);
  if (g_svc.standalone.tb_adv_options && g_svc.standalone.tb_adv_options != tb)
    widget_set_active(g_svc.standalone.tb_adv_options, enabled);
  g_svc.suppress_live_toggles = false;
  client_set_adv_enabled(g_svc.ctx.ipc, enabled);
  if (g_svc.ctx.sync_sidebar_gating)
    g_svc.ctx.sync_sidebar_gating(g_svc.ctx.frame);
  const buttonSPEC *btn = button_find("advanced");
  if (btn)
    (void)client_queue_button(g_svc.ctx.ipc, btn, enabled, false,
                              on_adv_result, NULL);
}

static gtkWIDGET *build_service_behavior_card(svcBEHAVIOR_CONTROLS *c,
                                              bool standalone) {
  gtkWIDGET *stg = staged_new("SERVICE BEHAVIOR", standalone);
  c->stg = stg;
  gtkWIDGET *body = staged_body(stg);

  c->sc_polling_interval = control_slider_new(1.0, 10.0, 1.0, 3.0, "s");
  c->sc_load_threshold = control_slider_new(10.0, 90.0, 1.0, 50.0, "%");
  c->dd_detection_level =
      control_dropdown_new(k_detect_labels, PG_COUNT(k_detect_labels));
  c->dd_fallback_profile = control_dropdown_new(k_falls, PG_COUNT(k_falls));
  c->dd_runtime_state = control_dropdown_new(k_states, PG_COUNT(k_states));

  widget_append(body, control_form_row_new(
                          "Polling Interval",
                          "Seconds between workload checks (1–10)",
                          control_slider_widget(c->sc_polling_interval)));
  widget_append(body, control_form_row_new(
                          "Load Threshold",
                          "CPU % to trigger throughput mode (10–90)",
                          control_slider_widget(c->sc_load_threshold)));
  widget_append(body, control_form_row_new("Detection Level",
                                           "Strict (Steam/GameMode) or Loose",
                                           c->dd_detection_level));
  widget_append(body, control_form_row_new("Fallback Profile",
                                           "Baseline profile when idle",
                                           c->dd_fallback_profile));
  widget_append(body, control_form_row_new(
                          "State",
                          "Runtime orchestration mode (default / auto / manual)",
                          c->dd_runtime_state));

  c->tb_watch_mode = control_toggle_new("Watch Mode");
  c->tb_ebpf_enable = control_toggle_new("eBPF Scheduler");
  c->tb_systemd_persist = control_toggle_new("Systemd Unit");
  c->tb_adv_options = control_toggle_new("Advanced Options");
  gtkWIDGET *titems[] = {c->tb_watch_mode, c->tb_ebpf_enable,
                         c->tb_systemd_persist, c->tb_adv_options};
  staged_set_grid_items(stg, titems, PG_COUNT(titems));

  staged_watch_control(stg, control_slider_widget(c->sc_polling_interval));
  staged_watch_control(stg, control_slider_widget(c->sc_load_threshold));
  staged_watch_control(stg, c->dd_detection_level);
  staged_watch_control(stg, c->dd_fallback_profile);
  staged_watch_control(stg, c->dd_runtime_state);
  staged_watch_control(stg, c->tb_watch_mode);
  staged_watch_control(stg, c->tb_ebpf_enable);
  widget_connect_changed(c->tb_systemd_persist, on_systemd_persist_changed,
                         NULL);
  widget_connect_changed(c->tb_adv_options, on_adv_options_changed, NULL);

  staged_connect_default(stg, on_service_default, c);
  staged_connect_cancel(stg, on_service_cancel, c);
  staged_connect_apply(stg, on_service_apply, c);
  if (standalone)
    staged_connect_close(stg, on_sb_standalone_close, NULL);
  return stg;
}

static gtkWIDGET *build(const pgCTX *ctx) {
  g_svc.ctx = *ctx;
  gtkWIDGET *page =
      view_add_page(ctx->view, "service_settings", "Service Settings");
  if (!page)
    return NULL;
  g_svc.root = page;

  g_svc.card_conflicts = card_current_new("SERVICE CONFLICTS", false);
  widget_set_css_class(g_svc.card_conflicts, "warning-widget");
  g_svc.lbl_conflicts = control_label_new("");
  widget_set_css_class(g_svc.lbl_conflicts, "x3d-gpu-subtitle");
  widget_append(card_current_body(g_svc.card_conflicts), g_svc.lbl_conflicts);
  widget_set_visible(g_svc.card_conflicts, false);
  widget_append(page, g_svc.card_conflicts);

  gtkWIDGET *card_grid =
      control_card_grid_new(client_get_card_columns(ctx->ipc));
  widget_append(page, card_grid);

  control_card_grid_append(card_grid,
                           build_service_behavior_card(&g_svc.main, false));

  gtkWIDGET *imm = immediate_new("LIFECYCLE MODES");
  gtkWIDGET *lc_btns[5];
  for (int i = 0; i < 4; i++) {
    lc_btns[i] = control_button_new(k_lc_labels[i]);
    widget_set_css_class(lc_btns[i], "x3d-toggle-pill");
    widget_connect_clicked(lc_btns[i], on_lifecycle_clicked,
                           (void *)k_lc_cmds[i]);
  }
  g_svc.tb_autostart = control_toggle_new("Autostart");
  widget_connect_changed(g_svc.tb_autostart, on_autostart_changed, NULL);
  lc_btns[4] = g_svc.tb_autostart;
  immediate_set_grid_items(imm, lc_btns, 5);
  control_card_grid_append(card_grid, imm);

  control_card_grid_append(card_grid, pg_widgets_build_desktop_section(ctx));

  /* Standalone View: Service Behavior (opened from Dashboard Service Status) */
  gtkWIDGET *sb_page =
      view_add_page(ctx->view, "service_behavior_view", "Service Behavior");
  g_svc.sb_standalone_root = sb_page;
  widget_append(sb_page, build_service_behavior_card(&g_svc.standalone, true));

  widgets_register_page_root(CARD_PAGE_SERVICE, page);
  widgets_register_card_grid(CARD_PAGE_SERVICE, card_grid);
  widgets_append_dropin_cards(ctx, CARD_PAGE_SERVICE, card_grid);
  widget_tree_connect_dirty(page, ctx->notify_dirty, ctx->notify_dirty_data);
  widget_tree_connect_dirty(sb_page, ctx->notify_dirty, ctx->notify_dirty_data);
  sync_live_rows();
  pg_widgets_refresh_desktop_section(ctx);
  return page;
}

static void refresh(const pgCTX *ctx) {
  if (ctx)
    g_svc.ctx = *ctx;
  sync_live_rows();
  const char *vis = view_visible_page(g_svc.ctx.view);
  if (!vis || strcmp(vis, "service_settings") == 0)
    pg_widgets_refresh_desktop_section(ctx);
}

static void activate(const pgCTX *ctx) {
  refresh(ctx);
  const char *vis = view_visible_page(g_svc.ctx.view);
  if (!vis || strcmp(vis, "service_settings") == 0)
    widgets_refresh_dropin_cards(CARD_PAGE_SERVICE);
  (void)widgets_request_snapshot(&g_svc.ctx, CARD_PAGE_SERVICE,
                                 on_service_snapshot, NULL);
}

static gtkWIDGET *active_subroot(void) {
  const char *vis = view_visible_page(g_svc.ctx.view);
  if (vis && strcmp(vis, "service_behavior_view") == 0)
    return g_svc.sb_standalone_root;
  return g_svc.root;
}

static bool has_dirty(void) { return widget_tree_has_dirty(active_subroot()); }
static bool has_staged(void) {
  return widget_tree_has_staged(active_subroot());
}
static bool apply_all(void) {
  return widget_tree_apply_dirty(active_subroot());
}
static void cancel_all(void) { widget_tree_cancel_dirty(active_subroot()); }
static void default_all(void) { widget_tree_default_all(active_subroot()); }

const pgMODULE *pg_service_get_module(void) {
  static const pgMODULE module = {
      .id = "service_settings",
      .title = "Service Settings",
      .build = build,
      .refresh = refresh,
      .activate = activate,
      .has_dirty = has_dirty,
      .has_staged = has_staged,
      .apply_all = apply_all,
      .cancel_all = cancel_all,
      .default_all = default_all,
  };
  return &module;
}
