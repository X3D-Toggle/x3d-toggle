#include "pg_profile.h"

#include "../core/popups.h"
#include "../core/widgets.h"
#include "cards.h"
#include "pg_common.h"

static const char *const k_run_policy_labels[] = {
    "Gaming (V-Cache CCD • nice -5 • BE/0)",
    "Unrestricted (All Cores Free • nice -1 • BE/0)",
    "Frequency (Freq CCD • nice 0 • BE/0)",
    "Workstation (Freq CCD • SCHED_BATCH • nice +5 • BE/4)"};
static const char *const k_run_policy_values[] = {
    "gaming", "unrestricted", "frequency", "workstation"};
static const char *const k_proc_policies[] = {"Cache CCD (CCD0)",
                                              "Frequency CCD (CCD1)"};

static struct {
  pgCTX ctx;
  gtkWIDGET *root;

  gtkWIDGET *card_policy_conflict;
  gtkWIDGET *lbl_policy_conflict;
  gtkWIDGET *stg_run_policy;
  gtkWIDGET *dd_run_default_policy;
  gtkWIDGET *tb_run_global_mode;
  gtkWIDGET *tb_run_no_irq;

  bool policy_sync_valid;
  unsigned policy_sync_default;
  bool policy_sync_global;
  bool policy_sync_no_irq;

  gtkWIDGET *stg_proc_profile;
  gtkWIDGET *ent_proc_name;
  gtkWIDGET *dd_proc_policy;
  gtkWIDGET *lb_proc_rules;

  gtkWIDGET *stg_games_profile;
  gtkWIDGET *ent_game_name;
  gtkWIDGET *lb_games_usr;
  gtkWIDGET *lbl_games_sys_summary;
} g_prf;

static bool valid_token(const char *value) {
  size_t length = value ? strlen(value) : 0;
  if (length == 0 || length >= 96)
    return false;
  for (size_t i = 0; i < length; i++) {
    unsigned char ch = (unsigned char)value[i];
    if (!(('A' <= ch && ch <= 'Z') || ('a' <= ch && ch <= 'z') ||
          ('0' <= ch && ch <= '9') || ch == '.' || ch == '_' || ch == '-'))
      return false;
  }
  return true;
}

static void on_proc_list_result(const clientJOB_RESULT *result,
                                void *userdata) {
  (void)userdata;
  if (!g_prf.lb_proc_rules)
    return;
  control_list_box_clear(g_prf.lb_proc_rules);
  if (!result || result->error != ERR_SUCCESS || !result->response[0] ||
      strcmp(result->response, "EMPTY") == 0 ||
      strcmp(result->response, "ERR") == 0) {
    widget_set_visible(g_prf.lb_proc_rules, false);
    return;
  }
  size_t rows = 0;
  char copy[IPC_RESPONSE_MAX];
  pg_copy(copy, sizeof(copy), result->response);
  char *line = copy;
  while (line && *line) {
    char *nl = strchr(line, '\n');
    if (nl)
      *nl = '\0';
    char *eq = strchr(line, '=');
    if (eq && eq > line) {
      *eq = '\0';
      const char *proc = line;
      const char *route = eq + 1;
      char display[192];
      snprintf(display, sizeof(display), "%s -> %s", proc,
               strcasecmp(route, "frequency") == 0 ? "Frequency CCD (CCD1)"
                                                   : "Cache CCD (CCD0)");
      control_list_box_append_row(g_prf.lb_proc_rules, proc, display);
      rows++;
    }
    line = nl ? nl + 1 : NULL;
  }
  widget_set_visible(g_prf.lb_proc_rules, rows > 0);
}

static void on_games_list_result(const clientJOB_RESULT *result,
                                 void *userdata) {
  (void)userdata;
  if (!g_prf.lb_games_usr || !g_prf.lbl_games_sys_summary)
    return;
  control_list_box_clear(g_prf.lb_games_usr);
  unsigned sys_count = 0;
  unsigned usr_count = 0;

  if (result && result->error == ERR_SUCCESS && result->response[0] &&
      strcmp(result->response, "EMPTY") != 0 &&
      strcmp(result->response, "ERR") != 0) {
    char copy[IPC_RESPONSE_MAX];
    pg_copy(copy, sizeof(copy), result->response);
    char *line = copy;
    while (line && *line) {
      char *nl = strchr(line, '\n');
      if (nl)
        *nl = '\0';
      while (*line == ' ' || *line == '\t')
        line++;
      if (line[0] == 'S' && line[1] == ':' && line[2] != '\0') {
        sys_count++;
      } else if (line[0] == 'U' && line[1] == ':' && line[2] != '\0') {
        control_list_box_append_row(g_prf.lb_games_usr, line + 2, line + 2);
        usr_count++;
      }
      line = nl ? nl + 1 : NULL;
    }
  }

  char summary[192];
  snprintf(summary, sizeof(summary),
           "System Curated Triggers ([GAMES_SYS]): %u active entries  •  User "
           "Triggers ([GAMES_USR]): %u",
           sys_count, usr_count);
  control_label_set_text(g_prf.lbl_games_sys_summary, summary);
  widget_set_visible(g_prf.lb_games_usr, usr_count > 0);
}

static void sync_policy_conflict_badge(void) {
  if (!g_prf.card_policy_conflict || !g_prf.lbl_policy_conflict)
    return;
  const modelSTATE *model = client_model_const(g_prf.ctx.ipc);
  bool ananicy = model && model->ananicy_cpp_active != 0;
  bool gamemode = model && model->gamemode_renice_active != 0;
  bool any = ananicy || gamemode;
  widget_set_visible(g_prf.card_policy_conflict, any);
  if (!any)
    return;
  if (ananicy && gamemode) {
    control_label_set_text(
        g_prf.lbl_policy_conflict,
        "⚠ ananicy-cpp & GameMode renice active — may override process nice / "
        "I/O rules (set renice=0 in gamemode.ini)");
  } else if (ananicy) {
    control_label_set_text(
        g_prf.lbl_policy_conflict,
        "⚠ ananicy-cpp.service is active — may override process nice and I/O "
        "priority rules");
  } else {
    control_label_set_text(
        g_prf.lbl_policy_conflict,
        "⚠ GameMode renice is active — set renice=0 in gamemode.ini to avoid "
        "process nice priority conflicts");
  }
}

static void on_profile_snapshot(const clientPAGE_SNAPSHOT *snapshot,
                                void *userdata) {
  bool force = userdata != NULL;
  if (!snapshot || !g_prf.ctx.cards || !g_prf.stg_run_policy)
    return;
  if (!force && staged_get_dirty(g_prf.stg_run_policy))
    return;

  const char *def_pol = widgets_snapshot_text(
      snapshot, g_prf.ctx.cards, "process-policies", "default-policy");
  const char *glob = widgets_snapshot_text(
      snapshot, g_prf.ctx.cards, "process-policies", "global-mode");
  const char *noir = widgets_snapshot_text(
      snapshot, g_prf.ctx.cards, "process-policies", "no-irq");

  unsigned pol_idx = pg_index_of(k_run_policy_values,
                                 PG_COUNT(k_run_policy_values), def_pol);
  bool glob_val = widgets_text_is_true(glob);
  bool noir_val = widgets_text_is_true(noir);

  staged_set_syncing(g_prf.stg_run_policy, true);
  widget_set_selected(g_prf.dd_run_default_policy, pol_idx);
  widget_set_active(g_prf.tb_run_global_mode, glob_val);
  widget_set_active(g_prf.tb_run_no_irq, noir_val);
  staged_set_syncing(g_prf.stg_run_policy, false);

  g_prf.policy_sync_valid = true;
  g_prf.policy_sync_default = pol_idx;
  g_prf.policy_sync_global = glob_val;
  g_prf.policy_sync_no_irq = noir_val;
}

static void on_run_policy_default(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  widget_set_selected(g_prf.dd_run_default_policy, 0);
  widget_set_active(g_prf.tb_run_global_mode, false);
  widget_set_active(g_prf.tb_run_no_irq, false);
}

static void on_run_policy_cancel(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  (void)widgets_request_snapshot(&g_prf.ctx, CARD_PAGE_PROFILE,
                                 on_profile_snapshot, (void *)1);
}

static void on_run_policy_apply_done(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  (void)widgets_request_snapshot(&g_prf.ctx, CARD_PAGE_PROFILE,
                                 on_profile_snapshot, (void *)1);
}

static bool on_run_policy_apply(gtkWIDGET *w, void *d) {
  (void)d;
  widgetOP ops[3];
  size_t n = 0;
  bool all = !g_prf.policy_sync_valid;

  unsigned pi = widget_get_selected(g_prf.dd_run_default_policy);
  if (all || pi != g_prf.policy_sync_default)
    widgets_op_item(&ops[n++], "process-policies", "default-policy",
                    pi < PG_COUNT(k_run_policy_values)
                        ? k_run_policy_values[pi]
                        : "gaming");

  bool glob = widget_get_active(g_prf.tb_run_global_mode);
  if (all || glob != g_prf.policy_sync_global)
    widgets_op_item(&ops[n++], "process-policies", "global-mode",
                    glob ? "1" : "0");

  bool noir = widget_get_active(g_prf.tb_run_no_irq);
  if (all || noir != g_prf.policy_sync_no_irq)
    widgets_op_item(&ops[n++], "process-policies", "no-irq",
                    noir ? "1" : "0");

  if (n == 0) {
    staged_set_dirty(w, false);
    if (g_prf.ctx.notify_dirty)
      g_prf.ctx.notify_dirty(w, g_prf.ctx.notify_dirty_data);
    pg_notify(&g_prf.ctx, "No changes to apply");
    return true;
  }

  return widgets_queue_staged_ops(&g_prf.ctx, w, ops, n,
                                  on_run_policy_apply_done, NULL);
}

static void reload_lists(void) {
  (void)client_queue_command(g_prf.ctx.ipc, 60, "PROC_RULE list",
                             on_proc_list_result, NULL);
  (void)client_queue_command(g_prf.ctx.ipc, 61, "GAMES_LIST",
                             on_games_list_result, NULL);
}

static void on_proc_mutation_result(const clientJOB_RESULT *result,
                                    void *userdata) {
  const char *msg = userdata;
  if (!result || result->error != ERR_SUCCESS) {
    pg_notify(&g_prf.ctx, "Process rule update failed (runtime IPC error)");
    return;
  }
  pg_notify(&g_prf.ctx, msg ? msg : "Process rules updated");
  (void)client_queue_command(g_prf.ctx.ipc, 60, "PROC_RULE list",
                             on_proc_list_result, NULL);
}

static void on_proc_add_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  char name[128] = {0};
  if (!widget_get_text(g_prf.ent_proc_name, name, sizeof(name)) ||
      !valid_token(name)) {
    pg_notify(&g_prf.ctx, "Enter a valid process executable name");
    return;
  }
  const char *route =
      widget_get_selected(g_prf.dd_proc_policy) == 1 ? "frequency" : "cache";
  char cmd[192];
  snprintf(cmd, sizeof(cmd), "PROC_RULE add %s %s", name, route);
  if (client_queue_command(g_prf.ctx.ipc, 62, cmd, on_proc_mutation_result,
                           "Process rule added")) {
    widget_set_text(g_prf.ent_proc_name, "");
    staged_set_dirty(g_prf.stg_proc_profile, true);
  }
}

static void on_proc_rem_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  char name[128] = {0};
  if (!control_list_box_selected_id(g_prf.lb_proc_rules, name, sizeof(name))) {
    pg_notify(&g_prf.ctx, "Select a process rule to remove");
    return;
  }
  char cmd[192];
  snprintf(cmd, sizeof(cmd), "PROC_RULE remove %s", name);
  if (client_queue_command(g_prf.ctx.ipc, 63, cmd, on_proc_mutation_result,
                           "Process rule removed")) {
    staged_set_dirty(g_prf.stg_proc_profile, true);
  }
}

static void on_game_mutation_result(const clientJOB_RESULT *result,
                                    void *userdata) {
  const char *msg = userdata;
  if (!result || result->error != ERR_SUCCESS) {
    pg_notify(&g_prf.ctx, "Game trigger update failed (runtime IPC error)");
    return;
  }
  pg_notify(&g_prf.ctx, msg ? msg : "Game triggers updated");
  (void)client_queue_command(g_prf.ctx.ipc, 61, "GAMES_LIST",
                             on_games_list_result, NULL);
}

static void on_game_add_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  char name[128] = {0};
  if (!widget_get_text(g_prf.ent_game_name, name, sizeof(name)) ||
      !valid_token(name)) {
    pg_notify(&g_prf.ctx, "Enter a valid game executable substring");
    return;
  }
  char cmd[192];
  snprintf(cmd, sizeof(cmd), "GAME_ADD %s", name);
  if (client_queue_command(g_prf.ctx.ipc, 64, cmd, on_game_mutation_result,
                           "Game trigger added")) {
    widget_set_text(g_prf.ent_game_name, "");
    staged_set_dirty(g_prf.stg_games_profile, true);
  }
}

static void on_game_rem_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  char name[128] = {0};
  if (!control_list_box_selected_id(g_prf.lb_games_usr, name, sizeof(name))) {
    pg_notify(&g_prf.ctx, "Select a user game trigger to remove");
    return;
  }
  char cmd[192];
  snprintf(cmd, sizeof(cmd), "GAME_REMOVE %s", name);
  if (client_queue_command(g_prf.ctx.ipc, 65, cmd, on_game_mutation_result,
                           "Game trigger removed")) {
    staged_set_dirty(g_prf.stg_games_profile, true);
  }
}

static bool on_sync_apply(gtkWIDGET *w, void *d) {
  (void)d;
  const char *cmds[] = {"CONFIG_SYNC"};
  return widgets_queue_staged_commands(&g_prf.ctx, w, cmds, PG_COUNT(cmds),
                                       NULL, NULL);
}

static void on_prof_cancel(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  reload_lists();
}

static void on_mgmt_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  popups_show_profile_mgmt(g_prf.ctx.parent, g_prf.ctx.ipc);
}

static void on_games_list_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  popups_show_games_list(g_prf.ctx.parent, g_prf.ctx.ipc);
}

static gtkWIDGET *build(const pgCTX *ctx) {
  g_prf.ctx = *ctx;
  gtkWIDGET *page = view_add_page(ctx->view, "profiles", "Profile Manager");
  if (!page)
    return NULL;
  g_prf.root = page;

  g_prf.card_policy_conflict = card_current_new(NULL, false);
  widget_set_css_class(g_prf.card_policy_conflict, "warning-widget");
  g_prf.lbl_policy_conflict = control_label_new("");
  widget_set_css_class(g_prf.lbl_policy_conflict, "x3d-gpu-subtitle");
  widget_append(card_current_body(g_prf.card_policy_conflict),
                g_prf.lbl_policy_conflict);
  widget_set_visible(g_prf.card_policy_conflict, false);
  widget_append(page, g_prf.card_policy_conflict);

  gtkWIDGET *card_grid =
      control_card_grid_new(client_get_card_columns(ctx->ipc));
  widget_append(page, card_grid);

  /* 0. Per-Process Workload Policies (shared card_policy_spec) */
  gtkWIDGET *stg_pol = staged_new("PER-PROCESS WORKLOAD POLICIES", false);
  g_prf.stg_run_policy = stg_pol;
  gtkWIDGET *pol_body = staged_body(stg_pol);

  g_prf.dd_run_default_policy =
      control_dropdown_new(k_run_policy_labels, PG_COUNT(k_run_policy_labels));
  widget_append(
      pol_body,
      control_form_row_new(
          "Default Run Policy",
          "Profile applied by x3d-run when no rule or --profile flag is given",
          g_prf.dd_run_default_policy));

  g_prf.tb_run_global_mode = control_toggle_new("Global Wrapper (--global)");
  g_prf.tb_run_no_irq = control_toggle_new("Bypass GPU IRQs (--no-irq)");
  gtkWIDGET *pol_items[] = {g_prf.tb_run_global_mode, g_prf.tb_run_no_irq};
  staged_set_grid_items(stg_pol, pol_items, PG_COUNT(pol_items));
  staged_watch_control(stg_pol, g_prf.dd_run_default_policy);
  staged_watch_control(stg_pol, g_prf.tb_run_global_mode);
  staged_watch_control(stg_pol, g_prf.tb_run_no_irq);
  control_card_grid_append(card_grid, stg_pol);

  staged_connect_default(stg_pol, on_run_policy_default, NULL);
  staged_connect_cancel(stg_pol, on_run_policy_cancel, NULL);
  staged_connect_apply(stg_pol, on_run_policy_apply, NULL);

  /* 1. Process Profile */
  gtkWIDGET *stg_proc = staged_new("PROCESS PROFILE", false);
  g_prf.stg_proc_profile = stg_proc;
  gtkWIDGET *pbody = staged_body(stg_proc);

  gtkWIDGET *prow_in = control_box_new(false, 8);
  g_prf.ent_proc_name =
      control_entry_new("Process executable (e.g. blender)");
  g_prf.dd_proc_policy =
      control_dropdown_new(k_proc_policies, PG_COUNT(k_proc_policies));
  widget_append(prow_in, g_prf.ent_proc_name);
  widget_append(prow_in, g_prf.dd_proc_policy);
  widget_append(pbody, prow_in);

  gtkWIDGET *prow_btns = control_box_new(false, 8);
  gtkWIDGET *btn_padd = control_button_new("Add");
  gtkWIDGET *btn_prem = control_button_new("Remove Selected");
  widget_set_css_class(btn_padd, "x3d-cta-btn");
  widget_set_css_class(btn_prem, "x3d-cta-btn");
  widget_append(prow_btns, btn_padd);
  widget_append(prow_btns, btn_prem);
  widget_append(pbody, prow_btns);

  g_prf.lb_proc_rules = control_list_box_new();
  widget_set_visible(g_prf.lb_proc_rules, false);
  widget_append(pbody, g_prf.lb_proc_rules);
  control_card_grid_append(card_grid, stg_proc);

  widget_connect_clicked(btn_padd, on_proc_add_clicked, NULL);
  widget_connect_clicked(btn_prem, on_proc_rem_clicked, NULL);
  staged_connect_apply(stg_proc, on_sync_apply, NULL);
  staged_connect_cancel(stg_proc, on_prof_cancel, NULL);

  /* 2. Games Profile */
  gtkWIDGET *stg_games = staged_new("GAMES PROFILE", false);
  g_prf.stg_games_profile = stg_games;
  gtkWIDGET *gbody = staged_body(stg_games);

  g_prf.lbl_games_sys_summary =
      pg_subtitle_label("System Curated Triggers ([GAMES_SYS]): 0 active "
                        "entries  •  User Triggers ([GAMES_USR]): 0");
  widget_append(gbody, g_prf.lbl_games_sys_summary);

  g_prf.ent_game_name =
      control_entry_new("Game executable substring (e.g. cyberpunk2077)");
  widget_append(gbody, g_prf.ent_game_name);

  gtkWIDGET *grow_btns = control_box_new(false, 8);
  gtkWIDGET *btn_gadd = control_button_new("Add Trigger");
  gtkWIDGET *btn_grem = control_button_new("Remove Selected");
  widget_set_css_class(btn_gadd, "x3d-cta-btn");
  widget_set_css_class(btn_grem, "x3d-cta-btn");
  widget_append(grow_btns, btn_gadd);
  widget_append(grow_btns, btn_grem);
  widget_append(gbody, grow_btns);

  g_prf.lb_games_usr = control_list_box_new();
  widget_set_visible(g_prf.lb_games_usr, false);
  widget_append(gbody, g_prf.lb_games_usr);

  gtkWIDGET *btn_glist = control_popup_button_new("Games List");
  gtkWIDGET *gitems[] = {btn_glist};
  staged_set_action_bar(stg_games, gitems, PG_COUNT(gitems));
  control_card_grid_append(card_grid, stg_games);

  widget_connect_clicked(btn_gadd, on_game_add_clicked, NULL);
  widget_connect_clicked(btn_grem, on_game_rem_clicked, NULL);
  widget_connect_clicked(btn_glist, on_games_list_clicked, NULL);
  staged_connect_apply(stg_games, on_sync_apply, NULL);
  staged_connect_cancel(stg_games, on_prof_cancel, NULL);

  /* 3. Profile Snapshot Management */
  gtkWIDGET *mgmt_imm = immediate_new("PROFILE SNAPSHOT MANAGEMENT");
  gtkWIDGET *btn_mgmt = control_popup_button_new("Management");
  gtkWIDGET *mitems[] = {btn_mgmt};
  immediate_set_action_bar(mgmt_imm, mitems, PG_COUNT(mitems));
  control_card_grid_append(card_grid, mgmt_imm);
  widget_connect_clicked(btn_mgmt, on_mgmt_clicked, NULL);

  widgets_register_page_root(CARD_PAGE_PROFILE, page);
  widgets_register_card_grid(CARD_PAGE_PROFILE, card_grid);
  widgets_append_dropin_cards(ctx, CARD_PAGE_PROFILE, card_grid);
  widget_tree_connect_dirty(page, ctx->notify_dirty, ctx->notify_dirty_data);
  sync_policy_conflict_badge();
  return page;
}

static void refresh(const pgCTX *ctx) {
  if (ctx)
    g_prf.ctx = *ctx;
  sync_policy_conflict_badge();
}

static void activate(const pgCTX *ctx) {
  refresh(ctx);
  reload_lists();
  (void)widgets_request_snapshot(&g_prf.ctx, CARD_PAGE_PROFILE,
                                 on_profile_snapshot, NULL);
  widgets_refresh_dropin_cards(CARD_PAGE_PROFILE);
}

static bool has_dirty(void) {
  return widgets_page_has_dirty(CARD_PAGE_PROFILE);
}
static bool has_staged(void) {
  return widgets_page_has_staged(CARD_PAGE_PROFILE);
}
static bool apply_all(void) {
  return widgets_page_apply_all(CARD_PAGE_PROFILE);
}
static void cancel_all(void) { widgets_page_cancel_all(CARD_PAGE_PROFILE); }
static void default_all(void) { widgets_page_default_all(CARD_PAGE_PROFILE); }

const pgMODULE *pg_profile_get_module(void) {
  static const pgMODULE module = {
      .id = "profiles",
      .title = "Profile Manager",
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
