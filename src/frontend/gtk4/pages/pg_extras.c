#include "pg_extras.h"

#include "../core/popups.h"
#include "../core/widgets.h"
#include "buttons.h"
#include "pg_common.h"
#include "pg_ycruncher.h"
#include "ycruncher_facade.h"

#ifndef PACKAGE_VERSION_STR
#define PACKAGE_VERSION_STR "2.2.0"
#endif

static const char *const k_themes[] = {"Default (X3D Obsidian)",
                                       "Imperial (Shiar Dark & Gold)",
                                       "Breeze Slate & Blue",
                                       "Light",
                                       "Dark",
                                       "System (Match GTK / Portal)"};
static const char *const k_colors[] = {"Theme Default",    "Ryzen Ember",
                                       "Imperial Gold",    "Plasma Blue",
                                       "Cyber Cyan",       "Terminal Emerald"};
static const char *const k_fonts[] = {"Theme Default", "Inter", "System Sans",
                                      "Monospace", "Cinzel"};
static const char *const k_card_columns[] = {"1 Column", "2 Columns",
                                             "3 Columns", "4 Columns"};
static const char *const k_launch_modes[] = {"Advanced UX (GTK4 / Qt6)",
                                             "Simple GUI (KDialog / Zenity)"};

static struct {
  pgCTX ctx;
  gtkWIDGET *root;

  gtkWIDGET *stg_theme;
  gtkWIDGET *dd_theme_main;
  gtkWIDGET *dd_theme_color;
  gtkWIDGET *dd_theme_font;
  gtkWIDGET *sp_theme_size;
  gtkWIDGET *sp_update_interval_ms;

  gtkWIDGET *stg_card_behavior;
  gtkWIDGET *dd_card_columns;
  gtkWIDGET *tb_card_reposition;

  gtkWIDGET *stg_launcher;
  gtkWIDGET *dd_default_launch;
  unsigned saved_launch_index;

  gtkWIDGET *tb_adv_options;
  gtkWIDGET *tb_yc_enable;
  gtkWIDGET *tb_dev_mode;
  bool suppress_live_toggles;

  gtkWIDGET *card_yc_bin;
  gtkWIDGET *ent_yc_path;
  gtkWIDGET *lbl_yc_status;
} g_ext;

static void load_theme_controls(void) {
  if (!g_ext.stg_theme)
    return;
  themePREFS prefs;
  client_load_theme_prefs(&prefs);
  staged_set_syncing(g_ext.stg_theme, true);
  widget_set_selected(g_ext.dd_theme_main, prefs.theme_index);
  widget_set_selected(g_ext.dd_theme_color, prefs.color_index);
  widget_set_selected(g_ext.dd_theme_font, prefs.font_index);
  widget_set_int(g_ext.sp_theme_size, prefs.font_size_pt);
  widget_set_int(g_ext.sp_update_interval_ms, (int)prefs.update_interval_ms);
  staged_set_syncing(g_ext.stg_theme, false);
}

static void on_theme_default(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  widget_set_selected(g_ext.dd_theme_main, 0);
  widget_set_selected(g_ext.dd_theme_color, 0);
  widget_set_selected(g_ext.dd_theme_font, 0);
  widget_set_int(g_ext.sp_theme_size, 11);
  widget_set_int(g_ext.sp_update_interval_ms, 500);
}

static void on_theme_cancel(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  load_theme_controls();
}

static void load_card_behavior_controls(void) {
  if (!g_ext.stg_card_behavior)
    return;
  themePREFS prefs;
  client_load_theme_prefs(&prefs);
  unsigned cols = prefs.card_columns;
  if (cols < 1 || cols > 4)
    cols = 2;
  staged_set_syncing(g_ext.stg_card_behavior, true);
  widget_set_selected(g_ext.dd_card_columns, cols - 1);
  widget_set_active(g_ext.tb_card_reposition, prefs.card_reposition);
  staged_set_syncing(g_ext.stg_card_behavior, false);
}

static void on_card_behavior_default(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  widget_set_selected(g_ext.dd_card_columns, 1); /* 2 Columns */
  widget_set_active(g_ext.tb_card_reposition, true);
}

static void on_card_behavior_cancel(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  load_card_behavior_controls();
}

static void on_launcher_loaded(const clientJOB_RESULT *result, void *userdata) {
  (void)userdata;
  if (!g_ext.stg_launcher || staged_get_dirty(g_ext.stg_launcher))
    return;
  unsigned idx = 0;
  if (result && result->error == ERR_SUCCESS &&
      strcmp(result->response, "gui") == 0)
    idx = 1;
  g_ext.saved_launch_index = idx;
  staged_set_syncing(g_ext.stg_launcher, true);
  widget_set_selected(g_ext.dd_default_launch, idx);
  staged_set_syncing(g_ext.stg_launcher, false);
}

static void load_launcher_controls(void) {
  if (!g_ext.stg_launcher)
    return;
  staged_set_syncing(g_ext.stg_launcher, true);
  widget_set_selected(g_ext.dd_default_launch, g_ext.saved_launch_index);
  staged_set_syncing(g_ext.stg_launcher, false);
  if (g_ext.ctx.ipc)
    (void)client_queue_command(g_ext.ctx.ipc, 0, "GET_CONFIG DEFAULT_LAUNCH",
                               on_launcher_loaded, NULL);
}

static void on_launcher_default(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  widget_set_selected(g_ext.dd_default_launch, 0);
}

static void on_launcher_cancel(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  load_launcher_controls();
}

static void on_launcher_applied(const clientJOB_RESULT *result,
                                void *userdata) {
  (void)userdata;
  if (!result || result->error != ERR_SUCCESS) {
    pg_notify(&g_ext.ctx, "Failed to save default launch interface");
    return;
  }
  pg_notify(&g_ext.ctx, "Default CLI launch interface updated");
}

static bool on_launcher_apply(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  unsigned idx = widget_get_selected(g_ext.dd_default_launch);
  const char *mode = (idx == 1) ? "gui" : "ux";
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "SET_CONFIG DEFAULT_LAUNCH %s", mode);
  if (!g_ext.ctx.ipc ||
      !client_queue_command(g_ext.ctx.ipc, 0, cmd, on_launcher_applied, NULL)) {
    pg_notify(&g_ext.ctx, "Runtime IPC unavailable");
    return false;
  }
  (void)client_queue_command(g_ext.ctx.ipc, 0, "CONFIG_SYNC", NULL, NULL);
  g_ext.saved_launch_index = (idx == 1) ? 1U : 0U;
  return true;
}

static bool on_card_behavior_apply(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  themePREFS prefs;
  client_load_theme_prefs(&prefs);
  unsigned cols = widget_get_selected(g_ext.dd_card_columns) + 1;
  if (cols < 1 || cols > 4)
    cols = 2;
  bool reposition = widget_get_active(g_ext.tb_card_reposition);
  prefs.card_columns = cols;
  prefs.card_reposition = reposition;
  if (!client_save_theme_prefs(&prefs)) {
    pg_notify(&g_ext.ctx, "Failed to write ~/.config/x3d-toggle/gui.conf");
    return false;
  }
  client_set_card_columns(g_ext.ctx.ipc, cols);
  client_set_card_reposition(g_ext.ctx.ipc, reposition);
  widgets_set_card_columns(cols);
  widgets_set_card_reposition(reposition);
  pg_notify(&g_ext.ctx, "Card behavior updated");
  return true;
}

static bool on_theme_apply(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  themePREFS prefs;
  client_load_theme_prefs(&prefs);
  prefs.theme_index = widget_get_selected(g_ext.dd_theme_main);
  prefs.color_index = widget_get_selected(g_ext.dd_theme_color);
  prefs.font_index = widget_get_selected(g_ext.dd_theme_font);
  prefs.font_size_pt = widget_get_int(g_ext.sp_theme_size);
  prefs.update_interval_ms =
      (unsigned)widget_get_int(g_ext.sp_update_interval_ms);
  themeVIEW_PREFS view_prefs = {
      .theme_index = prefs.theme_index,
      .color_index = prefs.color_index,
      .font_index = prefs.font_index,
      .font_size_pt = prefs.font_size_pt,
      .update_interval_ms = prefs.update_interval_ms,
  };
  (void)theme_apply(&view_prefs);
  client_set_update_interval_ms(g_ext.ctx.ipc, prefs.update_interval_ms);
  if (!client_save_theme_prefs(&prefs)) {
    pg_notify(&g_ext.ctx, "Failed to write ~/.config/x3d-toggle/gui.conf");
    return false;
  }
  pg_notify(&g_ext.ctx, "Interface theme applied");
  return true;
}

static void sync_dev_mode_toggle(void);

static void on_adv_result(const clientJOB_RESULT *result, void *userdata) {
  (void)userdata;
  if (!result || result->error != ERR_SUCCESS) {
    pg_notify(&g_ext.ctx, "Failed to persist Advanced Options state");
    sync_dev_mode_toggle();
    return;
  }
  if (g_ext.ctx.poll_dashboard_now)
    g_ext.ctx.poll_dashboard_now(g_ext.ctx.frame);
}

static void on_adv_options_changed(gtkWIDGET *tb, void *d) {
  (void)d;
  if (g_ext.suppress_live_toggles)
    return;
  bool enabled = widget_get_active(tb);
  client_set_adv_enabled(g_ext.ctx.ipc, enabled);
  if (g_ext.ctx.sync_sidebar_gating)
    g_ext.ctx.sync_sidebar_gating(g_ext.ctx.frame);
  const buttonSPEC *btn = button_find("advanced");
  if (btn)
    (void)client_queue_button(g_ext.ctx.ipc, btn, enabled, false,
                              on_adv_result, NULL);
}

static void on_yc_enable_changed(gtkWIDGET *tb, void *d) {
  (void)d;
  if (g_ext.suppress_live_toggles)
    return;
  bool enabled = widget_get_active(tb);
  (void)yc_state_set_enabled(enabled);
  if (g_ext.ctx.sync_sidebar_gating)
    g_ext.ctx.sync_sidebar_gating(g_ext.ctx.frame);
}

static void on_dev_mode_result(const clientJOB_RESULT *result, void *userdata) {
  (void)userdata;
  if (!result || result->error != ERR_SUCCESS)
    pg_notify(&g_ext.ctx, "Failed to persist Developer Options state");
}

static void on_dev_mode_changed(gtkWIDGET *tb, void *d) {
  (void)d;
  if (g_ext.suppress_live_toggles)
    return;
  bool active = widget_get_active(tb);
  client_set_dev_enabled(g_ext.ctx.ipc, active);
  sync_dev_mode_toggle();
  if (g_ext.ctx.sync_sidebar_gating)
    g_ext.ctx.sync_sidebar_gating(g_ext.ctx.frame);
  const buttonSPEC *btn = button_find("developer");
  if (btn)
    (void)client_queue_button(g_ext.ctx.ipc, btn, active, false,
                              on_dev_mode_result, NULL);
}

static void sync_dev_mode_toggle(void) {
  bool dev = client_get_dev_enabled(g_ext.ctx.ipc);
  bool adv = client_get_adv_enabled(g_ext.ctx.ipc);
  bool show_yc = yc_build_verified() && dev;
  g_ext.suppress_live_toggles = true;
  if (g_ext.tb_dev_mode)
    widget_set_active(g_ext.tb_dev_mode, dev);
  if (g_ext.tb_adv_options)
    widget_set_active(g_ext.tb_adv_options, adv);
  if (g_ext.tb_yc_enable) {
    widget_set_visible(g_ext.tb_yc_enable, show_yc);
    widget_set_active(g_ext.tb_yc_enable, yc_state_is_enabled());
  }
  if (g_ext.card_yc_bin)
    widget_set_visible(g_ext.card_yc_bin, show_yc);
  g_ext.suppress_live_toggles = false;
}

static void sync_ycruncher_controls(const ycBINARY_VIEW *opt_view) {
  if (!g_ext.ent_yc_path || !g_ext.lbl_yc_status)
    return;
  ycBINARY_VIEW bv;
  if (opt_view) {
    bv = *opt_view;
  } else {
    ycSTATE st;
    (void)yc_state_load(&st);
    yc_facade_format_binary(&st, &bv);
  }
  widget_set_text(g_ext.ent_yc_path, bv.binary_path);
  control_label_set_text(g_ext.lbl_yc_status, bv.extras_status);
}

static void on_yc_file_picked(const char *path, void *userdata) {
  (void)userdata;
  if (path && path[0] && g_ext.ent_yc_path)
    widget_set_text(g_ext.ent_yc_path, path);
}

static void on_yc_browse_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  char current[YC_PATH_MAX] = {0};
  if (g_ext.ent_yc_path)
    (void)widget_get_text(g_ext.ent_yc_path, current, sizeof(current));
  dialog_file_pick(g_ext.ctx.parent, "Select y-cruncher Binary",
                   FILE_PICK_OPEN, current[0] ? current : NULL,
                   on_yc_file_picked, NULL);
}

static void on_yc_validate_apply(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  char path[YC_PATH_MAX] = {0};
  if (g_ext.ent_yc_path)
    (void)widget_get_text(g_ext.ent_yc_path, path, sizeof(path));
  ycBINARY_VIEW bv;
  (void)yc_facade_extras_validate_apply(pg_ycruncher_facade(), path, &bv, NULL);
  sync_ycruncher_controls(&bv);
  if (g_ext.ctx.sync_sidebar_gating)
    g_ext.ctx.sync_sidebar_gating(g_ext.ctx.frame);
}

static void on_yc_reprobe(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  ycBINARY_VIEW bv;
  (void)yc_facade_extras_reprobe(pg_ycruncher_facade(), &bv, NULL);
  sync_ycruncher_controls(&bv);
  if (g_ext.ctx.sync_sidebar_gating)
    g_ext.ctx.sync_sidebar_gating(g_ext.ctx.frame);
}

static void on_doc_viewer_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  popups_show_doc_viewer(g_ext.ctx.parent);
}

static void on_about_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  app_open_uri(g_ext.ctx.parent, "https://github.com/X3D-Toggle");
}

static void on_emergency_result(const clientJOB_RESULT *result,
                                void *userdata) {
  (void)userdata;
  if (!result || result->error != ERR_SUCCESS) {
    pg_notify(&g_ext.ctx, "Emergency Override failed (runtime IPC error)");
    return;
  }
  pg_notify(&g_ext.ctx, "Emergency Override executed");
  if (g_ext.ctx.poll_dashboard_now)
    g_ext.ctx.poll_dashboard_now(g_ext.ctx.frame);
}

static void on_emergency_confirmed(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  const buttonSPEC *btn = button_find("emergency-override");
  if (!btn || !client_queue_button(g_ext.ctx.ipc, btn, true, true,
                                   on_emergency_result, NULL))
    pg_notify(&g_ext.ctx, "Emergency Override could not be queued");
}

static gtkWIDGET *build(const pgCTX *ctx) {
  g_ext.ctx = *ctx;
  gtkWIDGET *page = view_add_page(ctx->view, "extras", "Extras");
  if (!page)
    return NULL;
  g_ext.root = page;

  gtkWIDGET *card_grid =
      control_card_grid_new(client_get_card_columns(ctx->ipc));
  widget_set_expand(card_grid, true, true);
  widget_append(page, card_grid);

  gtkWIDGET *stg_thm = staged_new("INTERFACE THEME", false);
  g_ext.stg_theme = stg_thm;
  gtkWIDGET *tbody = staged_body(stg_thm);

  g_ext.dd_theme_main = control_dropdown_new(k_themes, PG_COUNT(k_themes));
  g_ext.dd_theme_color = control_dropdown_new(k_colors, PG_COUNT(k_colors));
  g_ext.dd_theme_font = control_dropdown_new(k_fonts, PG_COUNT(k_fonts));
  g_ext.sp_theme_size = control_number_new(9, 18, 1, 11);
  g_ext.sp_update_interval_ms = control_number_new(250, 5000, 250, 500);

  widget_append(tbody,
                control_form_row_new("Main Theme", NULL, g_ext.dd_theme_main));
  widget_append(tbody,
                control_form_row_new("Color", NULL, g_ext.dd_theme_color));
  widget_append(tbody, control_form_row_new("Font", NULL, g_ext.dd_theme_font));
  widget_append(tbody,
                control_form_row_new("Size (ptx)", NULL, g_ext.sp_theme_size));
  widget_append(tbody, control_form_row_new("Widget Update Interval (ms)", NULL,
                                            g_ext.sp_update_interval_ms));

  staged_watch_control(stg_thm, g_ext.dd_theme_main);
  staged_watch_control(stg_thm, g_ext.dd_theme_color);
  staged_watch_control(stg_thm, g_ext.dd_theme_font);
  staged_watch_control(stg_thm, g_ext.sp_theme_size);
  staged_watch_control(stg_thm, g_ext.sp_update_interval_ms);
  control_card_grid_append(card_grid, stg_thm);

  staged_connect_default(stg_thm, on_theme_default, NULL);
  staged_connect_cancel(stg_thm, on_theme_cancel, NULL);
  staged_connect_apply(stg_thm, on_theme_apply, NULL);

  gtkWIDGET *stg_cb = staged_new("CARD BEHAVIOR", false);
  g_ext.stg_card_behavior = stg_cb;
  gtkWIDGET *cb_body = staged_body(stg_cb);
  g_ext.dd_card_columns =
      control_dropdown_new(k_card_columns, PG_COUNT(k_card_columns));
  widget_append(cb_body, control_form_row_new("Number of columns per page",
                                              NULL, g_ext.dd_card_columns));
  g_ext.tb_card_reposition = control_toggle_new("Card Repositioning");
  gtkWIDGET *cb_items[] = {g_ext.tb_card_reposition};
  staged_set_grid_items(stg_cb, cb_items, PG_COUNT(cb_items));
  staged_watch_control(stg_cb, g_ext.dd_card_columns);
  staged_watch_control(stg_cb, g_ext.tb_card_reposition);
  control_card_grid_append(card_grid, stg_cb);

  staged_connect_default(stg_cb, on_card_behavior_default, NULL);
  staged_connect_cancel(stg_cb, on_card_behavior_cancel, NULL);
  staged_connect_apply(stg_cb, on_card_behavior_apply, NULL);

  const cardSPEC *ln_spec = card_launcher_spec();
  gtkWIDGET *stg_ln = staged_new(
      ln_spec && ln_spec->title ? ln_spec->title : "DEFAULT FRONTEND", false);
  g_ext.stg_launcher = stg_ln;
  gtkWIDGET *ln_body = staged_body(stg_ln);
  g_ext.dd_default_launch =
      control_dropdown_new(k_launch_modes, PG_COUNT(k_launch_modes));
  widget_append(
      ln_body,
      control_form_row_new(
          ln_spec && ln_spec->item_count > 0 && ln_spec->items[0].label
              ? ln_spec->items[0].label
              : "UX Interface",
          NULL, g_ext.dd_default_launch));
  staged_watch_control(stg_ln, g_ext.dd_default_launch);
  control_card_grid_append(card_grid, stg_ln);
  staged_connect_default(stg_ln, on_launcher_default, NULL);
  staged_connect_cancel(stg_ln, on_launcher_cancel, NULL);
  staged_connect_apply(stg_ln, on_launcher_apply, NULL);

  gtkWIDGET *imm_yc = immediate_new("Y-CRUNCHER BINARY PATH");
  g_ext.card_yc_bin = imm_yc;
  gtkWIDGET *yc_body = immediate_body(imm_yc);
  gtkWIDGET *yc_pick_row = control_box_new(false, 8);
  g_ext.ent_yc_path = control_entry_new("Exact path to y-cruncher binary");
  widget_set_expand(g_ext.ent_yc_path, true, false);
  gtkWIDGET *btn_yc_browse = control_button_new("Browse...");
  widget_connect_clicked(btn_yc_browse, on_yc_browse_clicked, NULL);
  widget_append(yc_pick_row, g_ext.ent_yc_path);
  widget_append(yc_pick_row, btn_yc_browse);
  widget_append(yc_body, control_form_row_new(
                             "Custom Binary Path",
                             "Persists ycruncher_binary_path and gates the y-cruncher navigator without runtime scans.",
                             yc_pick_row));
  g_ext.lbl_yc_status = pg_value_label("");
  control_label_set_selectable(g_ext.lbl_yc_status, true);
  widget_append(yc_body, control_form_row_new("Status Readout", NULL,
                                              g_ext.lbl_yc_status));
  gtkWIDGET *btn_yc_apply = control_action_button_new("Validate & Apply");
  gtkWIDGET *btn_yc_reprobe =
      control_button_new("Re-run Install Probe / Clear Override");
  widget_connect_clicked(btn_yc_apply, on_yc_validate_apply, NULL);
  widget_connect_clicked(btn_yc_reprobe, on_yc_reprobe, NULL);
  gtkWIDGET *yc_actions[] = {btn_yc_apply, btn_yc_reprobe};
  immediate_set_action_bar(imm_yc, yc_actions, PG_COUNT(yc_actions));
  control_card_grid_append(card_grid, imm_yc);

  gtkWIDGET *imm_doc = immediate_new("DOCUMENTATION & LORE");
  gtkWIDGET *btn_doc = control_popup_button_new("Document Viewer");
  gtkWIDGET *ditems[] = {btn_doc};
  immediate_set_action_bar(imm_doc, ditems, PG_COUNT(ditems));
  control_card_grid_append(card_grid, imm_doc);
  widget_connect_clicked(btn_doc, on_doc_viewer_clicked, NULL);

  gtkWIDGET *danger = danger_new(
      NULL,
      "Resets all hardware and runtime states to stock defaults, returns CCD "
      "and CPPC control to native kernel drivers, and erases saved profiles.",
      "EMERGENCY OVERRIDE", "Execute Emergency Override?",
      "This will reset all states to hardware defaults, return control to "
      "native kernel drivers, and erase saved profiles. Proceed?");
  control_card_grid_append_named(card_grid, danger, "emergency-override");
  danger_connect_confirmed(danger, on_emergency_confirmed, NULL);

  gtkWIDGET *gates = card_current_new(NULL, false);
  gtkWIDGET *gbody = card_current_body(gates);

  gtkWIDGET *gates_grid = control_grid_new();
  control_grid_set_homogeneous(gates_grid, true, false);
  control_grid_set_spacing(gates_grid, 10, 0);
  widget_set_expand(gates_grid, true, false);

  g_ext.tb_adv_options = control_toggle_new("Advanced Options");
  widget_set_expand(g_ext.tb_adv_options, true, false);
  widget_connect_changed(g_ext.tb_adv_options, on_adv_options_changed, NULL);

  g_ext.tb_dev_mode = control_toggle_new("Developer Options");
  widget_set_expand(g_ext.tb_dev_mode, true, false);
  widget_connect_changed(g_ext.tb_dev_mode, on_dev_mode_changed, NULL);

  gtkWIDGET *yc_slot = control_box_new(false, 0);
  widget_set_expand(yc_slot, true, false);
  g_ext.tb_yc_enable = control_toggle_new("Y-Cruncher");
  widget_set_expand(g_ext.tb_yc_enable, true, false);
  widget_connect_changed(g_ext.tb_yc_enable, on_yc_enable_changed, NULL);
  widget_append(yc_slot, g_ext.tb_yc_enable);

  control_grid_attach(gates_grid, g_ext.tb_adv_options, 0, 0, 1, 1);
  control_grid_attach(gates_grid, g_ext.tb_dev_mode, 1, 0, 1, 1);
  control_grid_attach(gates_grid, yc_slot, 2, 0, 1, 1);
  widget_append(gbody, gates_grid);

  control_card_grid_append_named(card_grid, gates, "developer-options");

  widgets_register_page_root(CARD_PAGE_EXTRAS, page);
  widgets_register_card_grid(CARD_PAGE_EXTRAS, card_grid);
  widgets_append_dropin_cards(ctx, CARD_PAGE_EXTRAS, card_grid);

  gtkWIDGET *about = card_current_new("ABOUT", true);
  gtkWIDGET *about_lbl = pg_value_label(
      "  X3D Toggle  v" PACKAGE_VERSION_STR "  •  Author: Pyrotiger\n"
      "  Release Year: 2026  •  License: GPLv3");
  widget_append(card_current_body(about), about_lbl);
  gtkWIDGET *yc_notice = pg_subtitle_label(yc_license_disclaimer());
  widget_append(card_current_body(about), yc_notice);
  card_current_set_hover_hint(
      about, "Click to view the repository for the project.");
  card_current_connect_activated(about, on_about_clicked, NULL);
  widget_set_expand(about, true, false);
  widget_set_align(about, CONTROL_ALIGN_FILL, CONTROL_ALIGN_END);
  widget_set_margins(about, 0, 0, 6, 0);
  widget_append(page, about);
  widget_tree_connect_dirty(page, ctx->notify_dirty, ctx->notify_dirty_data);
  load_theme_controls();
  load_card_behavior_controls();
  load_launcher_controls();
  sync_dev_mode_toggle();
  sync_ycruncher_controls(NULL);
  return page;
}

static void refresh(const pgCTX *ctx) {
  if (ctx)
    g_ext.ctx = *ctx;
  if (!staged_get_dirty(g_ext.stg_theme))
    load_theme_controls();
  if (!staged_get_dirty(g_ext.stg_card_behavior))
    load_card_behavior_controls();
  if (!staged_get_dirty(g_ext.stg_launcher))
    load_launcher_controls();
  sync_dev_mode_toggle();
  sync_ycruncher_controls(NULL);
  widgets_refresh_dropin_cards(CARD_PAGE_EXTRAS);
}

static bool has_dirty(void) { return widgets_page_has_dirty(CARD_PAGE_EXTRAS); }
static bool has_staged(void) {
  return widgets_page_has_staged(CARD_PAGE_EXTRAS);
}
static bool apply_all(void) { return widgets_page_apply_all(CARD_PAGE_EXTRAS); }
static void cancel_all(void) { widgets_page_cancel_all(CARD_PAGE_EXTRAS); }
static void default_all(void) { widgets_page_default_all(CARD_PAGE_EXTRAS); }

const pgMODULE *pg_extras_get_module(void) {
  static const pgMODULE module = {
      .id = "extras",
      .title = "Extras",
      .build = build,
      .refresh = refresh,
      .activate = refresh,
      .has_dirty = has_dirty,
      .has_staged = has_staged,
      .apply_all = apply_all,
      .cancel_all = cancel_all,
      .default_all = default_all,
  };
  return &module;
}
