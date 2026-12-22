#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "pg_cpu.h"

#include "../core/popups.h"
#include "../core/widgets.h"
#include "config.h"
#include "cpu_telemetry.h"
#include "pg_common.h"

static const cardITEM *sys_spec_item(const char *id) {
  const cardSPEC *spec = card_system_spec();
  if (!spec || !id)
    return NULL;
  for (size_t i = 0; i < spec->item_count; i++) {
    if (spec->items[i].id && strcmp(spec->items[i].id, id) == 0)
      return &spec->items[i];
  }
  return NULL;
}

static gtkWIDGET *make_spec_dropdown(const char *item_id) {
  const cardITEM *item = sys_spec_item(item_id);
  const char *labels[CARD_MAX_OPTIONS];
  size_t count = 0;
  if (item && item->options) {
    count = item->option_count < CARD_MAX_OPTIONS ? item->option_count
                                                  : CARD_MAX_OPTIONS;
    for (size_t i = 0; i < count; i++)
      labels[i] = item->options[i].label;
  }
  return control_dropdown_new(labels, count);
}

static unsigned sys_option_index(const char *item_id, const char *val) {
  const cardITEM *item = sys_spec_item(item_id);
  if (!item || !item->options || !val)
    return 0;
  for (size_t i = 0; i < item->option_count; i++) {
    if (item->options[i].value && strcmp(item->options[i].value, val) == 0)
      return (unsigned)i;
  }
  return 0;
}

static const char *sys_option_value(const char *item_id, unsigned idx,
                                    const char *fallback) {
  const cardITEM *item = sys_spec_item(item_id);
  if (item && item->options && idx < item->option_count &&
      item->options[idx].value) {
    return item->options[idx].value;
  }
  return fallback;
}

static const char *sys_item_label(const char *item_id, const char *fallback) {
  const cardITEM *item = sys_spec_item(item_id);
  return (item && item->label) ? item->label : fallback;
}

static const char *const k_hw_labels[6] = {"Cache",      "Cache (--no-irq)",
                                           "Frequency",  "Dual",
                                           "Default",    "Auto/Reset"};
static const char *const k_hw_cmds[6] = {"cache",         "cache --no-irq",
                                         "frequency",     "dual",
                                         "default",       "auto"};

typedef struct {
  const char *mode_cmd;
  bool standalone;
} hwMODE_ACTION;

static hwMODE_ACTION g_cpu_hw_actions[6];
static hwMODE_ACTION g_standalone_hw_actions[6];

static struct {
  pgCTX ctx;
  gtkWIDGET *cpu_root;
  gtkWIDGET *hw_standalone_root;
  gtkWIDGET *sp_standalone_root;

  gtkWIDGET *lbl_cpu_meta;
  gtkWIDGET *lbl_cpu_telemetry;

  gtkWIDGET *stg_cpu_sysprof;
  gtkWIDGET *dd_cpu_pstate;
  gtkWIDGET *dd_cpu_gov;
  gtkWIDGET *dd_cpu_epp;
  gtkWIDGET *tb_cpu_dynepp;
  gtkWIDGET *tb_cpu_boost;

  gtkWIDGET *cpu_mode_btns[6];
  gtkWIDGET *hw_standalone_btns[6];

  gtkWIDGET *stg_sp_standalone;
  gtkWIDGET *dd_sp_pstate;
  gtkWIDGET *dd_sp_gov;
  gtkWIDGET *dd_sp_epp;
  gtkWIDGET *tb_sp_dynepp;
  gtkWIDGET *tb_sp_boost;

  bool suppress_hw_mode_btns;
  timerSTATE *cpu_timer;
} g_cpu;

static void sample_cpu_telemetry(guiIPC *ipc, cpuTELEMETRY *out) {
  cpu_telemetry_sample(client_model_const(ipc), out);
}

static void refresh_telemetry_card(void) {
  if (!g_cpu.lbl_cpu_meta || !g_cpu.lbl_cpu_telemetry)
    return;
  cpuTELEMETRY t;
  sample_cpu_telemetry(g_cpu.ctx.ipc, &t);

  char meta[256];
  snprintf(meta, sizeof(meta), "%s  •  %s", t.model_name, t.topology);
  control_label_set_text(g_cpu.lbl_cpu_meta, meta);

  controlKV_ROW rows[] = {
      {"CPU Load", t.load},
      {"Clocks", t.clocks},
      {"Temperatures", t.temperatures},
      {"Power (PPT)", t.power},
      {"Active Profile", t.profile},
  };
  control_label_set_kv_rows(g_cpu.lbl_cpu_telemetry, rows, PG_COUNT(rows), 2,
                            16);
}

static void sync_sysprof_controls(gtkWIDGET *dd_ps, gtkWIDGET *dd_gov,
                                  gtkWIDGET *dd_epp, gtkWIDGET *tb_dyn,
                                  gtkWIDGET *tb_bst, gtkWIDGET *stg,
                                  bool use_defaults) {
  if (!stg)
    return;
  char pstate[64] = "active";
  char gov[64] = "powersave";
  char epp[64] = "balance_performance";
  bool dyn_epp = false;
  bool boost = true;

  if (!use_defaults) {
    const modelSTATE *model = client_model_const(g_cpu.ctx.ipc);
    if (model && model->connected) {
      if (pg_text_valid(model->driver)) {
        pg_copy(pstate, sizeof(pstate), model->driver);
        pg_lower(pstate);
      }
      if (pg_text_valid(model->governor)) {
        pg_copy(gov, sizeof(gov), model->governor);
        pg_lower(gov);
      }
      if (pg_text_valid(model->epp)) {
        pg_copy(epp, sizeof(epp), model->epp);
        pg_lower(epp);
        if (strcmp(epp, "default") == 0)
          pg_copy(epp, sizeof(epp), "performance");
      }
      boost = strcasecmp(model->boost, "ENABLED") == 0;
      if (pg_text_valid(model->dynamic_epp) &&
          strcasecmp(model->dynamic_epp, "UNSUPPORTED") != 0) {
        dyn_epp = widgets_text_is_true(model->dynamic_epp);
      } else if (model->policy.valid) {
        dyn_epp = model->policy.dynamic_epp != 0;
      }
    }
  }

  staged_set_syncing(stg, true);
  widget_set_selected(dd_ps, sys_option_index("driver", pstate));
  widget_set_selected(dd_gov, sys_option_index("governor", gov));
  widget_set_selected(dd_epp, sys_option_index("epp", epp));
  widget_set_active(tb_dyn, dyn_epp);
  widget_set_sensitive(dd_epp, !dyn_epp);
  widget_set_active(tb_bst, boost);
  staged_set_syncing(stg, false);
}

static void on_sp_standalone_applied(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  if (g_cpu.ctx.perform_switch)
    g_cpu.ctx.perform_switch(g_cpu.ctx.frame, "dashboard", true);
}

static bool apply_sysprof_widgets(gtkWIDGET *stg, gtkWIDGET *dd_ps,
                                  gtkWIDGET *dd_gov, gtkWIDGET *dd_epp,
                                  gtkWIDGET *tb_dyn, gtkWIDGET *tb_bst,
                                  bool standalone) {
  unsigned pi = widget_get_selected(dd_ps);
  unsigned gi = widget_get_selected(dd_gov);
  unsigned ei = widget_get_selected(dd_epp);
  const char *ps = sys_option_value("driver", pi, "active");
  const char *gv = sys_option_value("governor", gi, "powersave");
  const char *ep = sys_option_value("epp", ei, "performance");
  bool dyn = widget_get_active(tb_dyn);
  bool bst = widget_get_active(tb_bst);

  if (strcmp(ps, "active") == 0 && strcmp(ep, "performance") != 0 &&
      strcmp(gv, "performance") == 0) {
    gv = "powersave";
  }

  char cmd_ps[96], cmd_gv[96], cmd_ep[96], cmd_bst[64], cmd_dyn[64];
  const char *cmds[5];
  size_t count = 0;

  snprintf(cmd_ps, sizeof(cmd_ps), "SET_PSTATE %s", ps);
  cmds[count++] = cmd_ps;

  snprintf(cmd_gv, sizeof(cmd_gv), "SET_GOVERNOR %s", gv);
  cmds[count++] = cmd_gv;

  if (!dyn) {
    snprintf(cmd_ep, sizeof(cmd_ep), "SET_EPP %s", ep);
    cmds[count++] = cmd_ep;
  }

  snprintf(cmd_bst, sizeof(cmd_bst), "SET_BOOST %s", bst ? "on" : "off");
  cmds[count++] = cmd_bst;

  if (client_has_cap(g_cpu.ctx.ipc, CAP_DYNAMIC_EPP)) {
    snprintf(cmd_dyn, sizeof(cmd_dyn), "SET_DYNAMIC_EPP %d", dyn ? 1 : 0);
    cmds[count++] = cmd_dyn;
  }

  return widgets_queue_staged_commands(
      &g_cpu.ctx, stg, cmds, count,
      standalone ? on_sp_standalone_applied : NULL, NULL);
}

static void highlight_hw_mode(const char *mode_upper) {
  if (!mode_upper)
    return;
  g_cpu.suppress_hw_mode_btns = true;
  static const char *const keys[6] = {"CACHE",   "CACHE --NO-IRQ",
                                      "FREQUENCY", "DUAL",
                                      "DEFAULT", "AUTO"};
  for (int i = 0; i < 6; i++) {
    bool match = (i == 0)
                     ? (strstr(mode_upper, "CACHE") != NULL &&
                        strstr(mode_upper, "--NO-IRQ") == NULL)
                     : (strstr(mode_upper, keys[i]) != NULL);
    if (g_cpu.cpu_mode_btns[i]) {
      pg_set_active_class(g_cpu.cpu_mode_btns[i], match);
      widget_set_active(g_cpu.cpu_mode_btns[i], match);
    }
    if (g_cpu.hw_standalone_btns[i]) {
      pg_set_active_class(g_cpu.hw_standalone_btns[i], match);
      widget_set_active(g_cpu.hw_standalone_btns[i], match);
    }
  }
  g_cpu.suppress_hw_mode_btns = false;
}

static void on_hw_mode_result(const clientJOB_RESULT *result, void *userdata) {
  const hwMODE_ACTION *action = userdata;
  if (!result || result->error != ERR_SUCCESS) {
    pg_notify(&g_cpu.ctx, "Failed to switch Hardware Mode (runtime IPC error)");
    const modelSTATE *model = client_model_const(g_cpu.ctx.ipc);
    if (model && model->vcache[0])
      highlight_hw_mode(model->vcache);
    return;
  }
  if (action && action->mode_cmd) {
    char upper[32];
    pg_copy(upper, sizeof(upper), action->mode_cmd);
    for (size_t i = 0; upper[i]; i++)
      upper[i] = (char)toupper((unsigned char)upper[i]);
    highlight_hw_mode(upper);
  }
  if (g_cpu.ctx.poll_dashboard_now)
    g_cpu.ctx.poll_dashboard_now(g_cpu.ctx.frame);
  if (action && action->standalone && g_cpu.ctx.perform_switch)
    g_cpu.ctx.perform_switch(g_cpu.ctx.frame, "dashboard", true);
}

static void on_hw_mode_clicked(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  if (g_cpu.suppress_hw_mode_btns)
    return;
  hwMODE_ACTION *action = userdata;
  if (!action || !action->mode_cmd)
    return;
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "SET_MODE %s", action->mode_cmd);
  if (!client_queue_command(g_cpu.ctx.ipc, 10, cmd, on_hw_mode_result, action))
    pg_notify(&g_cpu.ctx, "Hardware mode request could not be queued");
}

static void on_cpu_dash_activated(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  popups_show_telemetry(g_cpu.ctx.parent, g_cpu.ctx.ipc, TELEMETRY_CPU, NULL);
}

static void on_dynepp_cpu_changed(gtkWIDGET *tb, void *d) {
  (void)d;
  widget_set_sensitive(g_cpu.dd_cpu_epp, !widget_get_active(tb));
}

static void on_dynepp_sp_changed(gtkWIDGET *tb, void *d) {
  (void)d;
  widget_set_sensitive(g_cpu.dd_sp_epp, !widget_get_active(tb));
}

static void on_cpu_sysprof_default(gtkWIDGET *w, void *d) {
  (void)d;
  sync_sysprof_controls(g_cpu.dd_cpu_pstate, g_cpu.dd_cpu_gov, g_cpu.dd_cpu_epp,
                        g_cpu.tb_cpu_dynepp, g_cpu.tb_cpu_boost, w, true);
}

static void on_cpu_sysprof_cancel(gtkWIDGET *w, void *d) {
  (void)d;
  sync_sysprof_controls(g_cpu.dd_cpu_pstate, g_cpu.dd_cpu_gov, g_cpu.dd_cpu_epp,
                        g_cpu.tb_cpu_dynepp, g_cpu.tb_cpu_boost, w, false);
}

static bool on_cpu_sysprof_apply(gtkWIDGET *w, void *d) {
  (void)d;
  return apply_sysprof_widgets(w, g_cpu.dd_cpu_pstate, g_cpu.dd_cpu_gov,
                               g_cpu.dd_cpu_epp, g_cpu.tb_cpu_dynepp,
                               g_cpu.tb_cpu_boost, false);
}

static void on_sp_standalone_default(gtkWIDGET *w, void *d) {
  (void)d;
  sync_sysprof_controls(g_cpu.dd_sp_pstate, g_cpu.dd_sp_gov, g_cpu.dd_sp_epp,
                        g_cpu.tb_sp_dynepp, g_cpu.tb_sp_boost, w, true);
}

static void on_sp_standalone_cancel(gtkWIDGET *w, void *d) {
  (void)d;
  sync_sysprof_controls(g_cpu.dd_sp_pstate, g_cpu.dd_sp_gov, g_cpu.dd_sp_epp,
                        g_cpu.tb_sp_dynepp, g_cpu.tb_sp_boost, w, false);
}

static bool on_sp_standalone_apply(gtkWIDGET *w, void *d) {
  (void)d;
  return apply_sysprof_widgets(w, g_cpu.dd_sp_pstate, g_cpu.dd_sp_gov,
                               g_cpu.dd_sp_epp, g_cpu.tb_sp_dynepp,
                               g_cpu.tb_sp_boost, true);
}

static void on_sp_standalone_close(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  if (g_cpu.ctx.perform_switch)
    g_cpu.ctx.perform_switch(g_cpu.ctx.frame, "dashboard", true);
}

static void on_back_to_dash(gtkWIDGET *btn, void *d) {
  (void)btn;
  (void)d;
  if (g_cpu.ctx.request_navigate)
    g_cpu.ctx.request_navigate(g_cpu.ctx.frame, "dashboard", true);
}

static void on_floor_clicked(gtkWIDGET *btn, void *d) {
  (void)btn;
  (void)d;
  popups_show_floor_freq(g_cpu.ctx.parent, g_cpu.ctx.ipc);
}

static void on_profile_mgmt_clicked(gtkWIDGET *btn, void *d) {
  (void)btn;
  (void)d;
  popups_show_profile_mgmt(g_cpu.ctx.parent, g_cpu.ctx.ipc);
}

static bool cpu_timer_cb(void *userdata) {
  (void)userdata;
  const char *vis = view_visible_page(g_cpu.ctx.view);
  if (!vis || strcmp(vis, "cpu") != 0) {
    g_cpu.cpu_timer = NULL;
    return false;
  }
  refresh_telemetry_card();
  return true;
}

static gtkWIDGET *build(const pgCTX *ctx) {
  g_cpu.ctx = *ctx;
  popups_register_samplers(sample_cpu_telemetry, NULL);

  /* 1. Main CPU Page */
  gtkWIDGET *page = view_add_page(ctx->view, "cpu", "CPU");
  if (!page)
    return NULL;
  g_cpu.cpu_root = page;

  gtkWIDGET *w_dash = card_current_new("CPU DASHBOARD", true);
  gtkWIDGET *btn_live = control_popup_button_new("Live CPU Stats");
  widget_set_css_class(btn_live, "x3d-live-stats-pill");
  widget_connect_clicked(btn_live, on_cpu_dash_activated, NULL);
  card_current_add_header_suffix(w_dash, btn_live);
  gtkWIDGET *cbody = card_current_body(w_dash);
  g_cpu.lbl_cpu_meta = pg_subtitle_label("Probing Ryzen CPU topology...");
  g_cpu.lbl_cpu_telemetry = pg_value_label("Sampling CPU telemetry...");
  widget_append(cbody, g_cpu.lbl_cpu_meta);
  widget_append(cbody, g_cpu.lbl_cpu_telemetry);
  widget_append(page, w_dash);
  card_current_connect_activated(w_dash, on_cpu_dash_activated, NULL);

  gtkWIDGET *card_grid =
      control_card_grid_new(client_get_card_columns(ctx->ipc));
  widget_append(page, card_grid);

  const cardSPEC *sys_spec = card_system_spec();
  gtkWIDGET *stg = staged_new(
      sys_spec && sys_spec->title ? sys_spec->title : "SYSTEM PROFILE", false);
  g_cpu.stg_cpu_sysprof = stg;
  gtkWIDGET *body = staged_body(stg);

  g_cpu.dd_cpu_pstate = make_spec_dropdown("driver");
  g_cpu.dd_cpu_gov = make_spec_dropdown("governor");
  g_cpu.dd_cpu_epp = make_spec_dropdown("epp");

  widget_append(
      body, control_form_row_new(
                sys_item_label("driver", "Driver Mode"),
                "amd_pstate operational mode (active / passive / guided)",
                g_cpu.dd_cpu_pstate));
  widget_append(body, control_form_row_new(
                          sys_item_label("governor", "Scaling Governor"),
                          "CPUFreq scaling policy", g_cpu.dd_cpu_gov));
  widget_append(
      body,
      control_form_row_new(
          sys_item_label("epp", "EPP Profile"),
          "Energy Performance Preference (locked when Dynamic EPP is enabled)",
          g_cpu.dd_cpu_epp));

  gtkWIDGET *dynepp =
      control_toggle_new(sys_item_label("dynamic-epp", "Dynamic EPP"));
  gtkWIDGET *boost =
      control_toggle_new(sys_item_label("boost", "Precision Boost"));
  gtkWIDGET *floor_btn = control_popup_button_new(
      sys_item_label("floor-frequency", "Per-Core Frequency Floor"));
  widgets_bind_cap(dynepp, CAP_DYNAMIC_EPP);
  widgets_bind_cap(floor_btn, CAP_FLOOR_FREQ);

  g_cpu.tb_cpu_dynepp = dynepp;
  g_cpu.tb_cpu_boost = boost;

  gtkWIDGET *grid_items[] = {dynepp};
  staged_set_grid_items(stg, grid_items, PG_COUNT(grid_items));

  gtkWIDGET *btn_save =
      control_button_new(sys_item_label("save-profile", "Save Profile"));
  gtkWIDGET *btn_load =
      control_button_new(sys_item_label("load-profile", "Load Profile"));
  widget_set_css_class(btn_save, "x3d-cta-btn");
  widget_set_css_class(btn_load, "x3d-cta-btn");
  widget_set_expand(btn_save, true, false);
  widget_set_expand(btn_load, true, false);

  gtkWIDGET *boost_row = control_grid_new();
  control_grid_set_homogeneous(boost_row, true, false);
  control_grid_set_spacing(boost_row, 10, 0);
  widget_set_expand(boost_row, true, false);
  widget_set_expand(boost, true, false);
  gtkWIDGET *boost_spacer = control_box_new(false, 0);
  widget_set_expand(boost_spacer, true, false);
  gtkWIDGET *prof_sub = control_grid_new();
  control_grid_set_homogeneous(prof_sub, true, false);
  control_grid_set_spacing(prof_sub, 8, 0);
  widget_set_expand(prof_sub, true, false);
  control_grid_attach(prof_sub, btn_save, 0, 0, 1, 1);
  control_grid_attach(prof_sub, btn_load, 1, 0, 1, 1);
  control_grid_attach(boost_row, boost, 0, 0, 1, 1);
  control_grid_attach(boost_row, boost_spacer, 1, 0, 1, 1);
  control_grid_attach(boost_row, prof_sub, 2, 0, 1, 1);
  widget_append(body, boost_row);

  gtkWIDGET *action_items[] = {floor_btn};
  staged_set_action_bar(stg, action_items, PG_COUNT(action_items));

  staged_watch_control(stg, g_cpu.dd_cpu_pstate);
  staged_watch_control(stg, g_cpu.dd_cpu_gov);
  staged_watch_control(stg, g_cpu.dd_cpu_epp);
  staged_watch_control(stg, dynepp);
  staged_watch_control(stg, boost);
  control_card_grid_append_named(card_grid, stg, "system-profile");

  widget_connect_changed(dynepp, on_dynepp_cpu_changed, NULL);
  staged_connect_default(stg, on_cpu_sysprof_default, NULL);
  staged_connect_cancel(stg, on_cpu_sysprof_cancel, NULL);
  staged_connect_apply(stg, on_cpu_sysprof_apply, NULL);
  widget_connect_clicked(floor_btn, on_floor_clicked, NULL);
  widget_connect_clicked(btn_save, on_profile_mgmt_clicked, NULL);
  widget_connect_clicked(btn_load, on_profile_mgmt_clicked, NULL);

  gtkWIDGET *imm = immediate_new("HARDWARE MODES");
  for (int i = 0; i < 6; i++) {
    g_cpu_hw_actions[i].mode_cmd = k_hw_cmds[i];
    g_cpu_hw_actions[i].standalone = false;
    g_cpu.cpu_mode_btns[i] = control_toggle_new(k_hw_labels[i]);
    widget_connect_clicked(g_cpu.cpu_mode_btns[i], on_hw_mode_clicked,
                           &g_cpu_hw_actions[i]);
  }
  immediate_set_grid_items(imm, g_cpu.cpu_mode_btns, 6);
  control_card_grid_append(card_grid, imm);

  /* 2. Standalone View: Hardware Modes */
  gtkWIDGET *hw_page =
      view_add_page(ctx->view, "hardware_modes_view", "Hardware Modes");
  g_cpu.hw_standalone_root = hw_page;
  gtkWIDGET *hw_imm = immediate_new(
      "SELECT HARDWARE MODE (APPLIES IMMEDIATELY & CLOSES VIEW)");
  for (int i = 0; i < 6; i++) {
    g_standalone_hw_actions[i].mode_cmd = k_hw_cmds[i];
    g_standalone_hw_actions[i].standalone = true;
    g_cpu.hw_standalone_btns[i] = control_toggle_new(k_hw_labels[i]);
    widget_connect_clicked(g_cpu.hw_standalone_btns[i], on_hw_mode_clicked,
                           &g_standalone_hw_actions[i]);
  }
  immediate_set_grid_items(hw_imm, g_cpu.hw_standalone_btns, 6);
  widget_append(hw_page, hw_imm);

  gtkWIDGET *btn_hw_close = control_button_new("Close");
  widget_set_css_class(btn_hw_close, "x3d-cta-btn");
  widget_set_align(btn_hw_close, CONTROL_ALIGN_END, CONTROL_ALIGN_CENTER);
  widget_connect_clicked(btn_hw_close, on_back_to_dash, NULL);
  widget_append(hw_page, btn_hw_close);

  /* 3. Standalone View: System Profile */
  gtkWIDGET *sp_page =
      view_add_page(ctx->view, "system_profile_view", "System Profile");
  g_cpu.sp_standalone_root = sp_page;
  gtkWIDGET *sp_stg = staged_new(
      sys_spec && sys_spec->title ? sys_spec->title : "SYSTEM PROFILE", true);
  g_cpu.stg_sp_standalone = sp_stg;
  gtkWIDGET *sp_body = staged_body(sp_stg);

  g_cpu.dd_sp_pstate = make_spec_dropdown("driver");
  g_cpu.dd_sp_gov = make_spec_dropdown("governor");
  g_cpu.dd_sp_epp = make_spec_dropdown("epp");

  widget_append(sp_body, control_form_row_new(
                             sys_item_label("driver", "Driver Mode"),
                             "amd_pstate operational mode (active / passive / guided)",
                             g_cpu.dd_sp_pstate));
  widget_append(sp_body, control_form_row_new(
                             sys_item_label("governor", "Scaling Governor"),
                             "CPUFreq scaling policy", g_cpu.dd_sp_gov));
  widget_append(
      sp_body,
      control_form_row_new(
          sys_item_label("epp", "EPP Profile"),
          "Energy Performance Preference (locked when Dynamic EPP is enabled)",
          g_cpu.dd_sp_epp));

  gtkWIDGET *sp_dynepp =
      control_toggle_new(sys_item_label("dynamic-epp", "Dynamic EPP"));
  gtkWIDGET *sp_boost =
      control_toggle_new(sys_item_label("boost", "Precision Boost"));
  gtkWIDGET *sp_floor = control_popup_button_new(
      sys_item_label("floor-frequency", "Per-Core Frequency Floor"));
  widgets_bind_cap(sp_dynepp, CAP_DYNAMIC_EPP);
  widgets_bind_cap(sp_floor, CAP_FLOOR_FREQ);

  g_cpu.tb_sp_dynepp = sp_dynepp;
  g_cpu.tb_sp_boost = sp_boost;

  gtkWIDGET *sp_grid_items[] = {sp_dynepp};
  staged_set_grid_items(sp_stg, sp_grid_items, PG_COUNT(sp_grid_items));
  gtkWIDGET *sp_boost_row = control_grid_new();
  control_grid_set_homogeneous(sp_boost_row, true, false);
  control_grid_set_spacing(sp_boost_row, 10, 0);
  widget_set_expand(sp_boost_row, true, false);
  widget_set_expand(sp_boost, true, false);
  gtkWIDGET *sp_spacer1 = control_box_new(false, 0);
  gtkWIDGET *sp_spacer2 = control_box_new(false, 0);
  widget_set_expand(sp_spacer1, true, false);
  widget_set_expand(sp_spacer2, true, false);
  control_grid_attach(sp_boost_row, sp_boost, 0, 0, 1, 1);
  control_grid_attach(sp_boost_row, sp_spacer1, 1, 0, 1, 1);
  control_grid_attach(sp_boost_row, sp_spacer2, 2, 0, 1, 1);
  widget_append(sp_body, sp_boost_row);
  gtkWIDGET *sp_action_items[] = {sp_floor};
  staged_set_action_bar(sp_stg, sp_action_items, PG_COUNT(sp_action_items));

  staged_watch_control(sp_stg, g_cpu.dd_sp_pstate);
  staged_watch_control(sp_stg, g_cpu.dd_sp_gov);
  staged_watch_control(sp_stg, g_cpu.dd_sp_epp);
  staged_watch_control(sp_stg, sp_dynepp);
  staged_watch_control(sp_stg, sp_boost);
  widget_append(sp_page, sp_stg);

  widget_connect_changed(sp_dynepp, on_dynepp_sp_changed, NULL);
  staged_connect_default(sp_stg, on_sp_standalone_default, NULL);
  staged_connect_cancel(sp_stg, on_sp_standalone_cancel, NULL);
  staged_connect_apply(sp_stg, on_sp_standalone_apply, NULL);
  staged_connect_close(sp_stg, on_sp_standalone_close, NULL);
  widget_connect_clicked(sp_floor, on_floor_clicked, NULL);

  widgets_register_page_root(CARD_PAGE_CPU, page);
  widgets_register_card_grid(CARD_PAGE_CPU, card_grid);
  widgets_append_dropin_cards(ctx, CARD_PAGE_CPU, card_grid);
  widget_tree_connect_dirty(g_cpu.cpu_root, ctx->notify_dirty,
                            ctx->notify_dirty_data);
  widget_tree_connect_dirty(g_cpu.sp_standalone_root, ctx->notify_dirty,
                            ctx->notify_dirty_data);
  widgets_sync_caps(ctx->ipc);
  return g_cpu.cpu_root;
}

static void deactivate(const pgCTX *ctx) {
  (void)ctx;
  if (g_cpu.cpu_timer) {
    timer_remove(g_cpu.cpu_timer);
    g_cpu.cpu_timer = NULL;
  }
}

static void refresh(const pgCTX *ctx) {
  if (ctx)
    g_cpu.ctx = *ctx;
  const char *vis = view_visible_page(g_cpu.ctx.view);
  if (vis && strcmp(vis, "system_profile_view") == 0) {
    if (!staged_get_dirty(g_cpu.stg_sp_standalone)) {
      sync_sysprof_controls(g_cpu.dd_sp_pstate, g_cpu.dd_sp_gov,
                            g_cpu.dd_sp_epp, g_cpu.tb_sp_dynepp,
                            g_cpu.tb_sp_boost, g_cpu.stg_sp_standalone, false);
    }
  } else if (!vis || strcmp(vis, "cpu") == 0) {
    if (!staged_get_dirty(g_cpu.stg_cpu_sysprof)) {
      sync_sysprof_controls(g_cpu.dd_cpu_pstate, g_cpu.dd_cpu_gov,
                            g_cpu.dd_cpu_epp, g_cpu.tb_cpu_dynepp,
                            g_cpu.tb_cpu_boost, g_cpu.stg_cpu_sysprof, false);
    }
    refresh_telemetry_card();
    widgets_refresh_dropin_cards(CARD_PAGE_CPU);
  }
  const modelSTATE *model = client_model_const(g_cpu.ctx.ipc);
  if (model && model->vcache[0])
    highlight_hw_mode(model->vcache);
}

static void activate(const pgCTX *ctx) {
  if (ctx)
    g_cpu.ctx = *ctx;
  deactivate(ctx);
  refresh(ctx);
  const char *vis = view_visible_page(g_cpu.ctx.view);
  if (vis && strcmp(vis, "cpu") == 0) {
    unsigned ms = client_get_update_interval_ms(g_cpu.ctx.ipc);
    g_cpu.cpu_timer =
        timer_add(ms >= 250 ? ms : 500, true, cpu_timer_cb, NULL, NULL);
  }
}

static void on_interval_changed(const pgCTX *ctx, unsigned interval_ms) {
  (void)ctx;
  if (g_cpu.cpu_timer) {
    timer_remove(g_cpu.cpu_timer);
    g_cpu.cpu_timer = timer_add(interval_ms >= 250 ? interval_ms : 500, true,
                                cpu_timer_cb, NULL, NULL);
  }
}

static gtkWIDGET *active_subroot(void) {
  const char *vis = view_visible_page(g_cpu.ctx.view);
  if (vis && strcmp(vis, "system_profile_view") == 0)
    return g_cpu.sp_standalone_root;
  if (vis && strcmp(vis, "hardware_modes_view") == 0)
    return g_cpu.hw_standalone_root;
  return g_cpu.cpu_root;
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

const pgMODULE *pg_cpu_get_module(void) {
  static const pgMODULE module = {
      .id = "cpu",
      .title = "CPU",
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
      .highlight_hw_mode = highlight_hw_mode,
  };
  return &module;
}
