#include "pg_dev.h"

#include "../core/popups.h"
#include "../core/widgets.h"
#include "buttons.h"
#include "pg_common.h"

static const char *const k_clang_labels[7] = {
    "Diagnostics", "Bugprone",    "Modernize", "Readability",
    "Performance", "Portability", "Analyzer"};
static const char *const k_clang_keys[7] = {
    "LINT_CLANG_DIAGNOSTIC",  "LINT_CLANG_BUGPRONE",  "LINT_CLANG_MODERNIZE",
    "LINT_CLANG_READABILITY", "LINT_CLANG_PERFORMANCE",
    "LINT_CLANG_PORTABILITY", "LINT_CLANG_ANALYZER"};
static const char *const k_clang_ids[7] = {
    "diagnostics", "bugprone",    "modernize", "readability",
    "performance", "portability", "analyzer"};

static const char *const k_cpp_labels[7] = {
    "All Cppcheck Checks",    "Warning Messages",
    "Coding Style Checks",    "Performance Suggestions",
    "Portability Warnings",   "Informational Messages",
    "Unused Functions and Variables"};
static const char *const k_cpp_keys[7] = {
    "LINT_CPPCHECK_ALL",         "LINT_CPPCHECK_WARNING",
    "LINT_CPPCHECK_STYLE",       "LINT_CPPCHECK_PERFORMANCE",
    "LINT_CPPCHECK_PORTABILITY", "LINT_CPPCHECK_INFORMATION",
    "LINT_CPPCHECK_UNUSED"};
static const char *const k_cpp_ids[7] = {
    "all",         "warning",     "style", "performance",
    "portability", "information", "unused"};

static const char *const k_vmodes[3] = {"full", "summary", "disabled"};
static const char *const k_vkinds[5] = {"all", "definite", "indirect",
                                        "possible", "reachable"};

static struct {
  pgCTX ctx;
  gtkWIDGET *root;

  gtkWIDGET *tb_clang[7];
  gtkWIDGET *tb_cppcheck[7];
  gtkWIDGET *dd_valgrind_mode;
  gtkWIDGET *dd_valgrind_kinds;
  gtkWIDGET *tb_valgrind_origins;
  gtkWIDGET *tb_debug_logging;

  gtkWIDGET *stg_journal_rot;
  gtkWIDGET *sp_journal_keep;
  gtkWIDGET *ent_journal_max_mb;

  gtkWIDGET *tb_audit_latency_timer;

  gtkWIDGET *tb_force_unsupported;

  bool suppress_live_toggles;
} g_dev;

static void on_dev_snapshot(const clientPAGE_SNAPSHOT *snapshot,
                            void *userdata) {
  bool force = userdata != NULL;
  if (!snapshot || !g_dev.ctx.cards)
    return;

  g_dev.suppress_live_toggles = true;
  for (int i = 0; i < 7; i++) {
    const char *cv = widgets_snapshot_text(snapshot, g_dev.ctx.cards,
                                           "clang-tidy", k_clang_ids[i]);
    const char *pv = widgets_snapshot_text(snapshot, g_dev.ctx.cards,
                                           "cppcheck", k_cpp_ids[i]);
    widget_set_active(g_dev.tb_clang[i], widgets_text_is_true(cv));
    widget_set_active(g_dev.tb_cppcheck[i], widgets_text_is_true(pv));
  }
  const char *vm =
      widgets_snapshot_text(snapshot, g_dev.ctx.cards, "valgrind", "mode");
  const char *vk =
      widgets_snapshot_text(snapshot, g_dev.ctx.cards, "valgrind", "kinds");
  const char *vo =
      widgets_snapshot_text(snapshot, g_dev.ctx.cards, "valgrind", "origins");
  const char *dbg = widgets_snapshot_text(snapshot, g_dev.ctx.cards,
                                          "journal-audits", "debug-logging");
  const char *lat = widgets_snapshot_text(snapshot, g_dev.ctx.cards,
                                          "journal-audits", "latency-timer");

  widget_set_selected(g_dev.dd_valgrind_mode,
                      pg_index_of(k_vmodes, PG_COUNT(k_vmodes), vm));
  widget_set_selected(g_dev.dd_valgrind_kinds,
                      pg_index_of(k_vkinds, PG_COUNT(k_vkinds), vk));
  widget_set_active(g_dev.tb_valgrind_origins, widgets_text_is_true(vo));
  widget_set_active(g_dev.tb_debug_logging, widgets_text_is_true(dbg));
  widget_set_active(g_dev.tb_force_unsupported,
                    client_get_force_unsupported(g_dev.ctx.ipc));
  const modelSTATE *model = client_model_const(g_dev.ctx.ipc);
  widget_set_active(g_dev.tb_audit_latency_timer,
                    (model && model->policy.valid)
                        ? model->policy.latency_timer_enabled != 0
                        : widgets_text_is_true(lat));
  g_dev.suppress_live_toggles = false;

  if (force || !staged_get_dirty(g_dev.stg_journal_rot)) {
    const char *jk = widgets_snapshot_text(snapshot, g_dev.ctx.cards,
                                           "journal-audits", "journal-keep");
    const char *jm = widgets_snapshot_text(snapshot, g_dev.ctx.cards,
                                           "journal-audits", "journal-size");
    staged_set_syncing(g_dev.stg_journal_rot, true);
    widget_set_int(g_dev.sp_journal_keep, (jk && jk[0]) ? atoi(jk) : 7);
    widget_set_text(g_dev.ent_journal_max_mb, (jm && jm[0]) ? jm : "10");
    staged_set_syncing(g_dev.stg_journal_rot, false);
  }
}

static void on_simple_result(const clientJOB_RESULT *result, void *userdata) {
  const char *err_msg = userdata;
  if (!result || result->error != ERR_SUCCESS)
    pg_notify(&g_dev.ctx, err_msg ? err_msg : "Developer update failed");
}

static void on_lint_toggle(gtkWIDGET *tb, void *userdata) {
  if (g_dev.suppress_live_toggles)
    return;
  const char *key = userdata;
  if (!key)
    return;
  char cmd[128];
  snprintf(cmd, sizeof(cmd), "SET_CONFIG %s %s", key,
           widget_get_active(tb) ? "enabled" : "disabled");
  (void)client_queue_command(g_dev.ctx.ipc, 80, cmd, on_simple_result,
                             "Failed to persist linter option");
}

static void on_val_mode_changed(gtkWIDGET *dd, void *d) {
  (void)d;
  if (g_dev.suppress_live_toggles)
    return;
  unsigned idx = widget_get_selected(dd);
  if (idx < PG_COUNT(k_vmodes)) {
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "SET_CONFIG LINT_VALGRIND_MODE %s",
             k_vmodes[idx]);
    (void)client_queue_command(g_dev.ctx.ipc, 81, cmd, on_simple_result,
                               "Failed to update Valgrind mode");
  }
}

static void on_val_kinds_changed(gtkWIDGET *dd, void *d) {
  (void)d;
  if (g_dev.suppress_live_toggles)
    return;
  unsigned idx = widget_get_selected(dd);
  if (idx < PG_COUNT(k_vkinds)) {
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "SET_CONFIG LINT_VALGRIND_KINDS %s",
             k_vkinds[idx]);
    (void)client_queue_command(g_dev.ctx.ipc, 82, cmd, on_simple_result,
                               "Failed to update Valgrind leak kinds");
  }
}

static void on_dev_observer_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  popups_show_observer(g_dev.ctx.parent, g_dev.ctx.ipc);
}

static void on_dev_coredump_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  popups_show_coredumps(g_dev.ctx.parent);
}

static void on_analyzer_clicked(gtkWIDGET *w, void *userdata) {
  (void)w;
  const char *tool = userdata;
  char msg[160];
  snprintf(msg, sizeof(msg),
           "%s options saved to config; run `make audit-%s` in the source tree",
           tool ? tool : "Analyzer",
           (tool && strcasecmp(tool, "Clang-Tidy") == 0) ? "clang"
           : (tool && strcasecmp(tool, "Cppcheck") == 0) ? "cppcheck"
                                                         : "valgrind");
  pg_notify(&g_dev.ctx, msg);
}

static void on_dbg_log_changed(gtkWIDGET *tb, void *d) {
  (void)d;
  if (g_dev.suppress_live_toggles)
    return;
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "SET_CONFIG DEBUG_ENABLE %d",
           widget_get_active(tb) ? 1 : 0);
  (void)client_queue_command(g_dev.ctx.ipc, 83, cmd, on_simple_result,
                             "Failed to toggle debug logging");
}

static void on_journal_arch_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  popups_show_journal_maint(g_dev.ctx.parent, false);
}

static void on_journal_rot_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  popups_show_journal_maint(g_dev.ctx.parent, true);
}

static void on_jrot_default(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  widget_set_int(g_dev.sp_journal_keep, 7);
  widget_set_text(g_dev.ent_journal_max_mb, "10");
}

static void on_jrot_cancel(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  (void)widgets_request_snapshot(&g_dev.ctx, CARD_PAGE_DEVELOPER,
                                 on_dev_snapshot, (void *)1);
}

static bool on_jrot_apply(gtkWIDGET *w, void *d) {
  (void)d;
  char c_keep[64], c_mb[96], mb[32] = {0};
  snprintf(c_keep, sizeof(c_keep), "SET_CONFIG JOURNAL_KEEP %d",
           widget_get_int(g_dev.sp_journal_keep));
  (void)widget_get_text(g_dev.ent_journal_max_mb, mb, sizeof(mb));
  snprintf(c_mb, sizeof(c_mb), "SET_CONFIG JOURNAL_MAX_MB %s",
           mb[0] ? mb : "10");
  const char *cmds[] = {c_keep, c_mb};
  return widgets_queue_staged_commands(&g_dev.ctx, w, cmds, PG_COUNT(cmds),
                                       NULL, NULL);
}

static void on_audit_lat_changed(gtkWIDGET *tb, void *d) {
  (void)d;
  if (g_dev.suppress_live_toggles)
    return;
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "SET_LATENCY_TIMER %d",
           widget_get_active(tb) ? 1 : 0);
  (void)client_queue_command(g_dev.ctx.ipc, 84, cmd, on_simple_result,
                             "Failed to update switching latency timer");
}

static void on_audit_dry_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  popups_show_dry_run(g_dev.ctx.parent, g_dev.ctx.ipc);
}

static void on_force_unsupported_changed(gtkWIDGET *tb, void *d) {
  (void)d;
  if (g_dev.suppress_live_toggles)
    return;
  bool force = widget_get_active(tb);
  client_set_force_unsupported(g_dev.ctx.ipc, force);
  widgets_sync_caps(g_dev.ctx.ipc);
  if (g_dev.ctx.sync_sidebar_gating)
    g_dev.ctx.sync_sidebar_gating(g_dev.ctx.frame);
  char cmd[96];
  snprintf(cmd, sizeof(cmd), "SET_CONFIG FORCE_UNSUPPORTED_DISPLAY %d",
           force ? 1 : 0);
  (void)client_queue_command(g_dev.ctx.ipc, 85, cmd, on_simple_result,
                             "Failed to persist Expose Unsupported Options");
}

static gtkWIDGET *build(const pgCTX *ctx) {
  g_dev.ctx = *ctx;
  gtkWIDGET *page = view_add_page(ctx->view, "developer", "Developer Options");
  if (!page)
    return NULL;
  g_dev.root = page;

  gtkWIDGET *card_grid =
      control_card_grid_new(client_get_card_columns(ctx->ipc));
  widget_append(page, card_grid);

  gtkWIDGET *imm_obs = immediate_new("LIVE DIAGNOSTICS & CRASH DUMPS");
  gtkWIDGET *btn_obs = control_action_button_new("Real-Time Observer");
  gtkWIDGET *btn_cd = control_action_button_new("Analyze Crash CoreDumps");
  gtkWIDGET *obs_actions[] = {btn_obs, btn_cd};
  immediate_set_action_bar(imm_obs, obs_actions, PG_COUNT(obs_actions));
  control_card_grid_append(card_grid, imm_obs);
  widget_connect_clicked(btn_obs, on_dev_observer_clicked, NULL);
  widget_connect_clicked(btn_cd, on_dev_coredump_clicked, NULL);

  gtkWIDGET *imm_ctrl = immediate_new("DEBUG & UI OVERRIDES");
  g_dev.tb_force_unsupported = control_toggle_new("Expose Unsupported Options");
  g_dev.tb_debug_logging = control_toggle_new("Debug Logging");
  gtkWIDGET *ctrl_items[] = {g_dev.tb_force_unsupported,
                             g_dev.tb_debug_logging};
  immediate_set_grid_items(imm_ctrl, ctrl_items, PG_COUNT(ctrl_items));
  control_card_grid_append(card_grid, imm_ctrl);
  widget_connect_changed(g_dev.tb_force_unsupported,
                         on_force_unsupported_changed, NULL);
  widget_connect_changed(g_dev.tb_debug_logging, on_dbg_log_changed, NULL);

  gtkWIDGET *imm_clang = immediate_new("CLANG-TIDY STATIC ANALYSIS");
  gtkWIDGET *clang_items[7];
  for (int i = 0; i < 7; i++) {
    clang_items[i] = control_toggle_new(k_clang_labels[i]);
    g_dev.tb_clang[i] = clang_items[i];
    widget_connect_changed(clang_items[i], on_lint_toggle,
                           (void *)k_clang_keys[i]);
  }
  immediate_set_grid_items(imm_clang, clang_items, PG_COUNT(clang_items));
  gtkWIDGET *btn_clang = control_action_button_new("Analyze and Present Report");
  gtkWIDGET *clang_actions[] = {btn_clang};
  immediate_set_action_bar(imm_clang, clang_actions, PG_COUNT(clang_actions));
  control_card_grid_append(card_grid, imm_clang);
  widget_connect_clicked(btn_clang, on_analyzer_clicked, "Clang-Tidy");

  gtkWIDGET *imm_cpp = immediate_new("CPPCHECK BUG HUNTING");
  gtkWIDGET *cpp_items[7];
  for (int i = 0; i < 7; i++) {
    cpp_items[i] = control_toggle_new(k_cpp_labels[i]);
    g_dev.tb_cppcheck[i] = cpp_items[i];
    widget_connect_changed(cpp_items[i], on_lint_toggle, (void *)k_cpp_keys[i]);
  }
  immediate_set_grid_items(imm_cpp, cpp_items, PG_COUNT(cpp_items));
  gtkWIDGET *btn_cpp = control_action_button_new("Analyze and Present Report");
  gtkWIDGET *cpp_actions[] = {btn_cpp};
  immediate_set_action_bar(imm_cpp, cpp_actions, PG_COUNT(cpp_actions));
  control_card_grid_append(card_grid, imm_cpp);
  widget_connect_clicked(btn_cpp, on_analyzer_clicked, "Cppcheck");

  gtkWIDGET *imm_val = immediate_new("VALGRIND RUNTIME ANALYSIS");
  gtkWIDGET *vbody = immediate_body(imm_val);
  g_dev.dd_valgrind_mode = control_dropdown_new(k_vmodes, PG_COUNT(k_vmodes));
  g_dev.dd_valgrind_kinds = control_dropdown_new(k_vkinds, PG_COUNT(k_vkinds));
  widget_append(vbody, control_form_row_new("Analysis Mode",
                                            "full / summary / disabled",
                                            g_dev.dd_valgrind_mode));
  widget_append(vbody, control_form_row_new("Leak Kinds",
                                            "Target leak classifications",
                                            g_dev.dd_valgrind_kinds));

  g_dev.tb_valgrind_origins =
      control_toggle_new("High CPU Overhead / Origin Tracking");
  gtkWIDGET *vitems[] = {g_dev.tb_valgrind_origins};
  immediate_set_grid_items(imm_val, vitems, PG_COUNT(vitems));
  gtkWIDGET *btn_val = control_action_button_new("Analyze and Present Report");
  gtkWIDGET *vactions[] = {btn_val};
  immediate_set_action_bar(imm_val, vactions, PG_COUNT(vactions));
  control_card_grid_append(card_grid, imm_val);

  widget_connect_changed(g_dev.dd_valgrind_mode, on_val_mode_changed, NULL);
  widget_connect_changed(g_dev.dd_valgrind_kinds, on_val_kinds_changed, NULL);
  widget_connect_changed(g_dev.tb_valgrind_origins, on_lint_toggle,
                         "LINT_VALGRIND_ORIGINS");
  widget_connect_clicked(btn_val, on_analyzer_clicked, "Valgrind");

  gtkWIDGET *imm_jm = immediate_new("JOURNAL MAINTENANCE");
  gtkWIDGET *btn_ja = control_action_button_new("Archive Session");
  gtkWIDGET *btn_jr = control_action_button_new("Manual Rotation");
  gtkWIDGET *jmitems[] = {btn_ja, btn_jr};
  immediate_set_action_bar(imm_jm, jmitems, PG_COUNT(jmitems));
  control_card_grid_append(card_grid, imm_jm);
  widget_connect_clicked(btn_ja, on_journal_arch_clicked, NULL);
  widget_connect_clicked(btn_jr, on_journal_rot_clicked, NULL);

  gtkWIDGET *stg_jr = staged_new("JOURNAL ROTATION SETTINGS", false);
  g_dev.stg_journal_rot = stg_jr;
  gtkWIDGET *jrbody = staged_body(stg_jr);
  g_dev.sp_journal_keep = control_number_new(1, 365, 1, 7);
  g_dev.ent_journal_max_mb = control_entry_new("10");
  widget_set_size_request(g_dev.ent_journal_max_mb, 90, -1);
  widget_append(jrbody,
                control_form_row_new("Retention Days",
                                     "Daily log archives retained (1–30)",
                                     g_dev.sp_journal_keep));
  widget_append(jrbody,
                control_form_row_new("Max Size (MB)",
                                     "Maximum log size before rotation",
                                     g_dev.ent_journal_max_mb));
  staged_watch_control(stg_jr, g_dev.sp_journal_keep);
  staged_watch_control(stg_jr, g_dev.ent_journal_max_mb);
  control_card_grid_append(card_grid, stg_jr);

  staged_connect_default(stg_jr, on_jrot_default, NULL);
  staged_connect_cancel(stg_jr, on_jrot_cancel, NULL);
  staged_connect_apply(stg_jr, on_jrot_apply, NULL);

  gtkWIDGET *imm_aud = immediate_new("AUDITS");
  widget_append(
      immediate_body(imm_aud),
      control_live_toggle_row_new("Timer Measuring Switching Latency",
                                  "Measure kernel/sysfs CCD transition latency",
                                  &g_dev.tb_audit_latency_timer));
  gtkWIDGET *btn_dry = control_action_button_new("Hardware 'Dry Run' Mode");
  gtkWIDGET *aitems[] = {btn_dry};
  immediate_set_action_bar(imm_aud, aitems, PG_COUNT(aitems));
  control_card_grid_append(card_grid, imm_aud);

  widget_connect_changed(g_dev.tb_audit_latency_timer, on_audit_lat_changed,
                         NULL);
  widget_connect_clicked(btn_dry, on_audit_dry_clicked, NULL);

  widgets_register_page_root(CARD_PAGE_DEVELOPER, page);
  widgets_register_card_grid(CARD_PAGE_DEVELOPER, card_grid);
  widgets_append_dropin_cards(ctx, CARD_PAGE_DEVELOPER, card_grid);
  widget_tree_connect_dirty(page, ctx->notify_dirty, ctx->notify_dirty_data);
  return page;
}

static void refresh(const pgCTX *ctx) {
  if (ctx)
    g_dev.ctx = *ctx;
}

static void activate(const pgCTX *ctx) {
  refresh(ctx);
  (void)widgets_request_snapshot(&g_dev.ctx, CARD_PAGE_DEVELOPER,
                                 on_dev_snapshot, NULL);
  widgets_refresh_dropin_cards(CARD_PAGE_DEVELOPER);
}

static bool has_dirty(void) {
  return widgets_page_has_dirty(CARD_PAGE_DEVELOPER);
}
static bool has_staged(void) {
  return widgets_page_has_staged(CARD_PAGE_DEVELOPER);
}
static bool apply_all(void) {
  return widgets_page_apply_all(CARD_PAGE_DEVELOPER);
}
static void cancel_all(void) { widgets_page_cancel_all(CARD_PAGE_DEVELOPER); }
static void default_all(void) { widgets_page_default_all(CARD_PAGE_DEVELOPER); }

const pgMODULE *pg_dev_get_module(void) {
  static const pgMODULE module = {
      .id = "developer",
      .title = "Developer Options",
      .is_subnav = true,
      .initially_hidden = true,
      .divider_after = true,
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
