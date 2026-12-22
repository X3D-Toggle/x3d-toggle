#include "pg_ycruncher.h"

#include "../core/widgets.h"
#include "pg_common.h"

typedef enum {
  YC_WK_NONE = 0,
  YC_WK_DROPDOWN,
  YC_WK_CHECKBOX,
  YC_WK_NUMBER,
  YC_WK_ENTRY
} ycWIDGET_KIND;

static struct {
  pgCTX ctx;
  ycFACADE facade;
  bool facade_ready;
  bool syncing;
  fdWATCH *pipe_watch;
  fdWATCH *aux_watch;

  gtkWIDGET *card_grid;
  gtkWIDGET *cards[YC_CARD_COUNT];
  gtkWIDGET *fields[YC_FIELD_COUNT];
  ycWIDGET_KIND field_kinds[YC_FIELD_COUNT];
  gtkWIDGET *actions[YC_ACT_COUNT];

  gtkWIDGET *row_sqrt_radicand;
  gtkWIDGET *box_swap_paths;
  gtkWIDGET *list_swap_dirs;
  gtkWIDGET *cb_stress_tests[YC_STRESS_MAX];

  gtkWIDGET *lbl_status_badge;
  gtkWIDGET *bar_progress;
  gtkWIDGET *lbl_progress_meta;
  gtkWIDGET *lbl_metric_lbl[4];
  gtkWIDGET *lbl_metric_val[4];
  gtkWIDGET *lbl_metric_det[4];
  gtkWIDGET *lbl_summary_meta;
  gtkWIDGET *exp_raw_log;
  gtkWIDGET *tv_log;
  gtkWIDGET *lbl_binary_badge;
  uint64_t manual_mem_limit;
  bool mem_auto_active;
} g_yc;

static void split_metric_display(const char *raw, char *primary,
                                 size_t primary_sz, char *detail,
                                 size_t detail_sz) {
  snprintf(primary, primary_sz, "--");
  if (detail_sz > 0)
    detail[0] = '\0';
  if (!raw || !raw[0])
    return;
  while (*raw == ' ' || *raw == '\t')
    raw++;
  if (!raw[0] || strcmp(raw, "--") == 0)
    return;
  const char *paren = strchr(raw, '(');
  if (paren && paren > raw) {
    size_t plen = (size_t)(paren - raw);
    while (plen > 0 && (raw[plen - 1] == ' ' || raw[plen - 1] == '\t'))
      plen--;
    if (plen >= primary_sz)
      plen = primary_sz - 1;
    memcpy(primary, raw, plen);
    primary[plen] = '\0';
    const char *d = paren + 1;
    while (*d == ' ' || *d == '\t')
      d++;
    size_t dlen = strlen(d);
    while (dlen > 0 &&
           (d[dlen - 1] == ')' || d[dlen - 1] == ' ' || d[dlen - 1] == '\t'))
      dlen--;
    if (dlen >= detail_sz)
      dlen = detail_sz - 1;
    memcpy(detail, d, dlen);
    detail[dlen] = '\0';
    return;
  }
  const char *plus = strchr(raw, '+');
  if (plus && plus > raw) {
    size_t plen = (size_t)(plus - raw);
    while (plen > 0 && (raw[plen - 1] == ' ' || raw[plen - 1] == '\t'))
      plen--;
    if (plen >= primary_sz)
      plen = primary_sz - 1;
    memcpy(primary, raw, plen);
    primary[plen] = '\0';
    snprintf(detail, detail_sz, "%s", plus);
    return;
  }
  snprintf(primary, primary_sz, "%s", raw);
}

static gtkWIDGET *make_dropdown(ycOPT_GROUP group) {
  size_t count = 0;
  const char *const *labels = yc_facade_options(group, &count);
  return control_dropdown_new(labels, count);
}

static gtkWIDGET *make_button(const ycACTION_DESC *act) {
  if (act->style == YC_BTN_ACTION || act->style == YC_BTN_DANGER)
    return control_action_button_new(act->label);
  return control_button_new(act->label);
}

static void register_field(ycFIELD_ID id, gtkWIDGET *w, ycWIDGET_KIND kind) {
  if (id > YC_FIELD_NONE && id < YC_FIELD_COUNT) {
    g_yc.fields[id] = w;
    g_yc.field_kinds[id] = kind;
  }
}

static bool is_visibility_trigger(ycFIELD_ID id) {
  return id == YC_FIELD_MODE || id == YC_FIELD_MEM_UNIT ||
         id == YC_FIELD_THREADS_AUTO || id == YC_FIELD_AFFINITY_MODE ||
         id == YC_FIELD_CUSTOM_CONST || id == YC_FIELD_CUSTOM_STORAGE;
}

static void detach_watches(void) {
  if (g_yc.pipe_watch) {
    fd_watch_remove(g_yc.pipe_watch);
    g_yc.pipe_watch = NULL;
  }
  if (g_yc.aux_watch) {
    fd_watch_remove(g_yc.aux_watch);
    g_yc.aux_watch = NULL;
  }
}

static bool on_fd_readable(int fd, void *userdata) {
  (void)fd;
  (void)userdata;
  return yc_facade_handle_io(&g_yc.facade);
}

static void apply_visibility(const ycVISIBILITY_VIEW *v) {
  size_t card_count = 0;
  const ycCARD_DESC *cards = yc_facade_layout_cards(&card_count);
  for (size_t i = 0; i < card_count; i++) {
    if (cards[i].mode_filter >= 0 && g_yc.cards[cards[i].id]) {
      widget_set_visible(g_yc.cards[cards[i].id],
                         cards[i].mode_filter == (int)v->active_mode);
    }
  }
  if (g_yc.fields[YC_FIELD_MEM_LIMIT]) {
    bool prev_sync = g_yc.syncing;
    g_yc.syncing = true;
    if (!v->mem_limit_enabled) {
      if (!g_yc.mem_auto_active) {
        int cur = widget_get_int(g_yc.fields[YC_FIELD_MEM_LIMIT]);
        if (cur > 0)
          g_yc.manual_mem_limit = (uint64_t)cur;
      }
      g_yc.mem_auto_active = true;
      widget_set_int(g_yc.fields[YC_FIELD_MEM_LIMIT], (int)v->auto_mem_gib);
      widget_set_sensitive(g_yc.fields[YC_FIELD_MEM_LIMIT], false);
    } else {
      widget_set_sensitive(g_yc.fields[YC_FIELD_MEM_LIMIT], true);
      if (g_yc.mem_auto_active) {
        widget_set_int(g_yc.fields[YC_FIELD_MEM_LIMIT],
                       (int)(g_yc.manual_mem_limit > 0 ? g_yc.manual_mem_limit
                                                       : 4));
        g_yc.mem_auto_active = false;
      }
    }
    g_yc.syncing = prev_sync;
  }
  if (g_yc.fields[YC_FIELD_THREADS_COUNT])
    widget_set_sensitive(g_yc.fields[YC_FIELD_THREADS_COUNT],
                         v->thread_spin_enabled);
  if (g_yc.fields[YC_FIELD_AFFINITY_MASK])
    widget_set_sensitive(g_yc.fields[YC_FIELD_AFFINITY_MASK],
                         v->affinity_mask_enabled);
  if (g_yc.row_sqrt_radicand)
    widget_set_visible(g_yc.row_sqrt_radicand, v->sqrt_radicand_visible);
  if (g_yc.box_swap_paths)
    widget_set_visible(g_yc.box_swap_paths, v->swap_paths_visible);
}

/* ---------- Unified ycFACADE -> GTK4 View Callbacks ---------- */

static void on_binary_changed(const ycBINARY_VIEW *view, void *ctx) {
  (void)ctx;
  if (g_yc.lbl_binary_badge)
    control_label_set_text(g_yc.lbl_binary_badge, view->badge_text);
}

static void on_telemetry_changed(const ycTELEMETRY_VIEW *v, void *ctx) {
  (void)ctx;
  if (g_yc.actions[YC_ACT_START])
    widget_set_sensitive(g_yc.actions[YC_ACT_START], !v->running);
  if (g_yc.actions[YC_ACT_ABORT])
    widget_set_sensitive(g_yc.actions[YC_ACT_ABORT], v->running);
  if (g_yc.lbl_status_badge) {
    control_label_set_text(g_yc.lbl_status_badge, v->status_badge);
    widget_remove_css_class(g_yc.lbl_status_badge, "x3d-badge-pass");
    widget_remove_css_class(g_yc.lbl_status_badge, "x3d-badge-fail");
    widget_remove_css_class(g_yc.lbl_status_badge, "x3d-badge-run");
    if (v->status == YC_STATUS_PASS)
      widget_set_css_class(g_yc.lbl_status_badge, "x3d-badge-pass");
    else if (v->status == YC_STATUS_FAIL)
      widget_set_css_class(g_yc.lbl_status_badge, "x3d-badge-fail");
    else if (v->status == YC_STATUS_RUNNING)
      widget_set_css_class(g_yc.lbl_status_badge, "x3d-badge-run");
  }
  if (g_yc.bar_progress)
    control_progress_bar_set(g_yc.bar_progress, v->progress_fraction,
                             v->progress_text);
  if (g_yc.lbl_progress_meta)
    control_label_set_text(g_yc.lbl_progress_meta, v->meta_text);
  for (size_t i = 0; i < 4; i++) {
    if (g_yc.lbl_metric_lbl[i] && v->tile_labels[i][0])
      control_label_set_text(g_yc.lbl_metric_lbl[i], v->tile_labels[i]);
    char primary[128];
    char detail[128];
    split_metric_display(v->tile_values[i], primary, sizeof(primary), detail,
                         sizeof(detail));
    if (g_yc.lbl_metric_val[i])
      control_label_set_text(g_yc.lbl_metric_val[i], primary);
    if (g_yc.lbl_metric_det[i]) {
      control_label_set_text(g_yc.lbl_metric_det[i], detail);
      widget_set_visible(g_yc.lbl_metric_det[i], detail[0] != '\0');
    }
  }
  if (g_yc.lbl_summary_meta) {
    char meta[768] = {0};
    bool has_chk = v->result_values[5][0] &&
                   strcmp(v->result_values[5], "--") != 0;
    if (has_chk && v->hw_inline_summary[0]) {
      snprintf(meta, sizeof(meta), "Validation: %s\n%s", v->result_values[5],
               v->hw_inline_summary);
    } else if (has_chk) {
      snprintf(meta, sizeof(meta), "Validation: %s", v->result_values[5]);
    } else if (v->hw_inline_summary[0]) {
      snprintf(meta, sizeof(meta), "%s", v->hw_inline_summary);
    }
    control_label_set_text(g_yc.lbl_summary_meta, meta);
    widget_set_visible(g_yc.lbl_summary_meta, meta[0] != '\0');
  }
}

static void on_log_output(const char *text, size_t len, bool clear_first,
                          void *ctx) {
  (void)ctx;
  if (!g_yc.tv_log)
    return;
  if (clear_first)
    control_text_view_set_plain(g_yc.tv_log, "");
  if (text && len > 0) {
    char buf[YC_LOG_CHUNK_MAX + 1];
    size_t n = len < YC_LOG_CHUNK_MAX ? len : YC_LOG_CHUNK_MAX;
    memcpy(buf, text, n);
    buf[n] = '\0';
    control_text_view_append(g_yc.tv_log, buf);
  }
}

static void on_config_changed(const ycCONFIG *c, const ycVISIBILITY_VIEW *v,
                              void *ctx) {
  (void)ctx;
  g_yc.syncing = true;
  for (int f = YC_FIELD_NONE + 1; f < YC_FIELD_COUNT; f++) {
    gtkWIDGET *w = g_yc.fields[f];
    if (!w)
      continue;
    switch (g_yc.field_kinds[f]) {
    case YC_WK_DROPDOWN:
      widget_set_selected(w, (unsigned)yc_facade_get_field_int(c, (ycFIELD_ID)f));
      break;
    case YC_WK_CHECKBOX:
      widget_set_active(w, yc_facade_get_field_bool(c, (ycFIELD_ID)f));
      break;
    case YC_WK_NUMBER:
      widget_set_int(w, yc_facade_get_field_int(c, (ycFIELD_ID)f));
      break;
    case YC_WK_ENTRY: {
      char buf[YC_PATH_MAX];
      yc_facade_get_field_text(c, (ycFIELD_ID)f, buf, sizeof(buf));
      widget_set_text(w, buf);
      break;
    }
    default:
      break;
    }
  }
  if (g_yc.list_swap_dirs) {
    control_list_box_clear(g_yc.list_swap_dirs);
    for (size_t i = 0; i < c->swap_dir_count; i++) {
      char id[16];
      snprintf(id, sizeof(id), "%zu", i);
      control_list_box_append_row(g_yc.list_swap_dirs, id, c->swap_dirs[i]);
    }
  }
  for (size_t i = 0; i < yc_stress_test_count() && i < YC_STRESS_MAX; i++) {
    if (g_yc.cb_stress_tests[i])
      widget_set_active(g_yc.cb_stress_tests[i],
                        (c->stress_tests_mask & (1u << i)) != 0);
  }
  g_yc.manual_mem_limit = c->mem_limit_value > 0 ? c->mem_limit_value : 4;
  g_yc.mem_auto_active = (c->mem_unit == YC_MEM_AUTO);
  apply_visibility(v);
  g_yc.syncing = false;
}

static void on_watches_changed(int pipe_fd, int aux_fd, void *ctx) {
  (void)ctx;
  detach_watches();
  if (pipe_fd >= 0)
    g_yc.pipe_watch = fd_watch_add(pipe_fd, on_fd_readable, NULL, NULL);
  if (aux_fd >= 0)
    g_yc.aux_watch = fd_watch_add(aux_fd, on_fd_readable, NULL, NULL);
}

static void on_notify(const char *msg, void *ctx) {
  (void)ctx;
  pg_notify(&g_yc.ctx, msg);
}

static void push_ui_config(void) {
  ycCONFIG c = *yc_facade_config(&g_yc.facade);
  if (g_yc.fields[YC_FIELD_MEM_UNIT]) {
    yc_facade_set_field_int(
        &c, YC_FIELD_MEM_UNIT,
        (int)widget_get_selected(g_yc.fields[YC_FIELD_MEM_UNIT]));
  }
  for (int f = YC_FIELD_NONE + 1; f < YC_FIELD_COUNT; f++) {
    if (f == YC_FIELD_MEM_UNIT)
      continue;
    if (f == YC_FIELD_MEM_LIMIT && c.mem_unit == YC_MEM_AUTO) {
      c.mem_limit_value =
          g_yc.manual_mem_limit > 0 ? g_yc.manual_mem_limit : 4;
      continue;
    }
    gtkWIDGET *w = g_yc.fields[f];
    if (!w)
      continue;
    switch (g_yc.field_kinds[f]) {
    case YC_WK_DROPDOWN:
      yc_facade_set_field_int(&c, (ycFIELD_ID)f, (int)widget_get_selected(w));
      break;
    case YC_WK_CHECKBOX:
      yc_facade_set_field_bool(&c, (ycFIELD_ID)f, widget_get_active(w));
      break;
    case YC_WK_NUMBER: {
      int nv = widget_get_int(w);
      yc_facade_set_field_int(&c, (ycFIELD_ID)f, nv);
      if (f == YC_FIELD_MEM_LIMIT && nv > 0)
        g_yc.manual_mem_limit = (uint64_t)nv;
      break;
    }
    case YC_WK_ENTRY: {
      char buf[YC_PATH_MAX] = {0};
      (void)widget_get_text(w, buf, sizeof(buf));
      yc_facade_set_field_text(&c, (ycFIELD_ID)f, buf);
      break;
    }
    default:
      break;
    }
  }
  c.stress_tests_mask = 0;
  for (size_t i = 0; i < yc_stress_test_count() && i < YC_STRESS_MAX; i++) {
    if (g_yc.cb_stress_tests[i] && widget_get_active(g_yc.cb_stress_tests[i]))
      c.stress_tests_mask |= (1u << i);
  }
  const modelSTATE *m = client_model_const(g_yc.ctx.ipc);
  if (m)
    yc_facade_sync_topology(&g_yc.facade, m->cache_mask, m->frequency_mask);
  yc_facade_set_config(&g_yc.facade, &c);
}

/* ---------- Unified Action & Field Signal Dispatch ---------- */

static void on_cond(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  if (g_yc.syncing)
    return;
  push_ui_config();
  ycVISIBILITY_VIEW vis;
  yc_facade_compute_visibility(yc_facade_config(&g_yc.facade), &vis);
  apply_visibility(&vis);
}

static void on_export_done(const char *p, void *d) {
  (void)d;
  push_ui_config();
  (void)yc_facade_export_cfg(&g_yc.facade, p);
}

static void on_load_done(const char *p, void *d) {
  (void)d;
  (void)yc_facade_load_cfg(&g_yc.facade, p);
}

static void on_swap_picked(const char *p, void *d) {
  (void)d;
  (void)yc_facade_swap_add(&g_yc.facade, p);
}

static void on_entry_picked(const char *p, void *d) {
  if (p && p[0] && d)
    widget_set_text((gtkWIDGET *)d, p);
}

static void on_action(gtkWIDGET *w, void *d) {
  (void)w;
  ycACTION_ID act = (ycACTION_ID)(uintptr_t)d;
  char dir[YC_PATH_MAX];
  switch (act) {
  case YC_ACT_START:
    push_ui_config();
    (void)yc_facade_start_run(&g_yc.facade);
    break;
  case YC_ACT_ABORT:
    yc_facade_abort(&g_yc.facade);
    break;
  case YC_ACT_EXPORT_CFG:
    (void)yc_facade_log_dir(&g_yc.facade, dir, sizeof(dir));
    dialog_file_pick(g_yc.ctx.parent, "Export y-cruncher .cfg Profile",
                     FILE_PICK_SAVE, dir, on_export_done, NULL);
    break;
  case YC_ACT_LOAD_CFG:
    (void)yc_facade_log_dir(&g_yc.facade, dir, sizeof(dir));
    dialog_file_pick(g_yc.ctx.parent, "Load y-cruncher .cfg Profile",
                     FILE_PICK_OPEN, dir, on_load_done, NULL);
    break;
  case YC_ACT_OPEN_LOGS:
    if (yc_facade_log_dir(&g_yc.facade, dir, sizeof(dir))) {
      char uri[YC_PATH_MAX + 16];
      snprintf(uri, sizeof(uri), "file://%s", dir);
      app_open_uri(g_yc.ctx.parent, uri);
    }
    break;
  case YC_ACT_SWAP_ADD:
    dialog_file_pick(g_yc.ctx.parent, "Add RAID-0 Swap Directory",
                     FILE_PICK_FOLDER, NULL, on_swap_picked, NULL);
    break;
  case YC_ACT_SWAP_REMOVE:
    if (g_yc.list_swap_dirs) {
      (void)yc_facade_swap_remove(
          &g_yc.facade, control_list_box_selected_index(g_yc.list_swap_dirs));
    }
    break;
  case YC_ACT_PRESET_ALL:
    yc_facade_apply_preset(&g_yc.facade, YC_PRESET_ALL);
    break;
  case YC_ACT_PRESET_NONE:
    yc_facade_apply_preset(&g_yc.facade, YC_PRESET_NONE);
    break;
  case YC_ACT_PRESET_IMC:
    yc_facade_apply_preset(&g_yc.facade, YC_PRESET_IMC);
    break;
  case YC_ACT_PRESET_VDROOP:
    yc_facade_apply_preset(&g_yc.facade, YC_PRESET_VDROOP);
    break;
  case YC_ACT_VERIFY_BROWSE:
    dialog_file_pick(g_yc.ctx.parent, "Select Validation / Digit File",
                     FILE_PICK_OPEN, NULL, on_entry_picked,
                     g_yc.fields[YC_FIELD_VERIFY_PATH]);
    break;
  case YC_ACT_QUERY_HW:
    push_ui_config();
    (void)yc_facade_query_hw(&g_yc.facade);
    break;
  case YC_ACT_IO_BROWSE:
    dialog_file_pick(g_yc.ctx.parent, "Select Swap Disk I/O Directory",
                     FILE_PICK_FOLDER, NULL, on_entry_picked,
                     g_yc.fields[YC_FIELD_IO_DIR]);
    break;
  case YC_ACT_RUN_IOBENCH:
    push_ui_config();
    (void)yc_facade_run_iobench(&g_yc.facade);
    break;
  default:
    break;
  }
}

/* ---------- Declarative Row & Card Builders ---------- */

static gtkWIDGET *build_row_widget(const ycROW_DESC *r) {
  int max_v = r->dynamic_max_cpus ? (int)yc_logical_cpu_count() : r->max_val;
  int step_v = r->step_val > 0 ? r->step_val : 1;

  switch (r->kind) {
  case YC_ROW_DROPDOWN: {
    gtkWIDGET *dd = make_dropdown(r->opt_group);
    register_field(r->field_a, dd, YC_WK_DROPDOWN);
    if (is_visibility_trigger(r->field_a))
      widget_connect_changed(dd, on_cond, NULL);
    return control_form_row_new(r->title, r->subtitle, dd);
  }
  case YC_ROW_CHECKBOX: {
    gtkWIDGET *cb = control_checkbox_new(r->label_a ? r->label_a : "");
    register_field(r->field_a, cb, YC_WK_CHECKBOX);
    if (is_visibility_trigger(r->field_a))
      widget_connect_changed(cb, on_cond, NULL);
    return control_form_row_new(r->title, r->subtitle, cb);
  }
  case YC_ROW_NUMBER: {
    gtkWIDGET *sp = control_number_new(r->min_val, max_v, step_v, r->min_val);
    register_field(r->field_a, sp, YC_WK_NUMBER);
    gtkWIDGET *row = control_form_row_new(r->title, r->subtitle, sp);
    if (r->field_a == YC_FIELD_CUSTOM_SQRT_RADICAND)
      g_yc.row_sqrt_radicand = row;
    return row;
  }
  case YC_ROW_ENTRY: {
    gtkWIDGET *ent = control_entry_new(r->label_a ? r->label_a : "");
    register_field(r->field_a, ent, YC_WK_ENTRY);
    return control_form_row_new(r->title, r->subtitle, ent);
  }
  case YC_ROW_NUM_DROPDOWN: {
    gtkWIDGET *box = control_box_new(false, 8);
    widget_set_align(box, CONTROL_ALIGN_END, CONTROL_ALIGN_CENTER);
    gtkWIDGET *sp = control_number_new(r->min_val, max_v, step_v, r->min_val);
    gtkWIDGET *dd = make_dropdown(r->opt_group);
    widget_set_expand(sp, false, false);
    widget_set_expand(dd, false, false);
    widget_set_size_request(dd, 140, -1);
    register_field(r->field_a, sp, YC_WK_NUMBER);
    register_field(r->field_b, dd, YC_WK_DROPDOWN);
    if (is_visibility_trigger(r->field_b))
      widget_connect_changed(dd, on_cond, NULL);
    widget_append(box, sp);
    widget_append(box, dd);
    return control_form_row_new(r->title, r->subtitle, box);
  }
  case YC_ROW_CHECK_NUMBER: {
    gtkWIDGET *box = control_box_new(false, 10);
    widget_set_align(box, CONTROL_ALIGN_START, CONTROL_ALIGN_CENTER);
    gtkWIDGET *cb = control_checkbox_new(r->label_a ? r->label_a : "");
    gtkWIDGET *sp = control_number_new(r->min_val, max_v, step_v, max_v);
    widget_set_expand(cb, false, false);
    widget_set_expand(sp, false, false);
    register_field(r->field_a, cb, YC_WK_CHECKBOX);
    register_field(r->field_b, sp, YC_WK_NUMBER);
    if (is_visibility_trigger(r->field_a))
      widget_connect_changed(cb, on_cond, NULL);
    widget_append(box, cb);
    widget_append(box, sp);
    return control_form_row_new(r->title, r->subtitle, box);
  }
  case YC_ROW_DROPDOWN_ENTRY: {
    gtkWIDGET *wrap = control_box_new(true, 6);
    gtkWIDGET *dd = make_dropdown(r->opt_group);
    gtkWIDGET *ent = control_entry_new(r->label_b ? r->label_b : "");
    register_field(r->field_a, dd, YC_WK_DROPDOWN);
    register_field(r->field_b, ent, YC_WK_ENTRY);
    if (is_visibility_trigger(r->field_a))
      widget_connect_changed(dd, on_cond, NULL);
    widget_append(wrap, control_form_row_new(r->title, NULL, dd));
    if (r->subtitle && r->subtitle[0])
      widget_append(wrap, pg_subtitle_label(r->subtitle));
    widget_append(wrap, ent);
    return wrap;
  }
  case YC_ROW_DUAL_CHECKBOX: {
    gtkWIDGET *box = control_box_new(false, 12);
    gtkWIDGET *cb_a = control_checkbox_new(r->label_a ? r->label_a : "");
    gtkWIDGET *cb_b = control_checkbox_new(r->label_b ? r->label_b : "");
    register_field(r->field_a, cb_a, YC_WK_CHECKBOX);
    register_field(r->field_b, cb_b, YC_WK_CHECKBOX);
    widget_append(box, cb_a);
    widget_append(box, cb_b);
    return control_form_row_new(r->title, r->subtitle, box);
  }
  case YC_ROW_FILE_PICKER: {
    gtkWIDGET *box = control_box_new(false, 8);
    gtkWIDGET *ent = control_entry_new(r->label_a ? r->label_a : "");
    widget_set_expand(ent, true, false);
    gtkWIDGET *btn = control_button_new("Browse...");
    register_field(r->field_a, ent, YC_WK_ENTRY);
    g_yc.actions[r->action_id] = btn;
    widget_connect_clicked(btn, on_action, (void *)(uintptr_t)r->action_id);
    widget_append(box, ent);
    widget_append(box, btn);
    return control_form_row_new(r->title, r->subtitle, box);
  }
  case YC_ROW_INLINE_ACTION: {
    gtkWIDGET *btn = control_action_button_new(r->label_a ? r->label_a : "");
    g_yc.actions[r->action_id] = btn;
    widget_connect_clicked(btn, on_action, (void *)(uintptr_t)r->action_id);
    return control_form_row_new(r->title, r->subtitle, btn);
  }
  case YC_ROW_SWAP_LIST: {
    gtkWIDGET *box = control_box_new(true, 6);
    widget_append(box, control_subsection_label_new(r->title));
    g_yc.list_swap_dirs = control_list_box_new();
    gtkWIDGET *sc = control_scrolled_new(g_yc.list_swap_dirs);
    widget_set_size_request(sc, -1, 100);
    widget_append(box, sc);
    gtkWIDGET *b_add = control_button_new("Add Directory");
    gtkWIDGET *b_rm = control_button_new("Remove Directory");
    g_yc.actions[YC_ACT_SWAP_ADD] = b_add;
    g_yc.actions[YC_ACT_SWAP_REMOVE] = b_rm;
    widget_connect_clicked(b_add, on_action, (void *)(uintptr_t)YC_ACT_SWAP_ADD);
    widget_connect_clicked(b_rm, on_action,
                           (void *)(uintptr_t)YC_ACT_SWAP_REMOVE);
    gtkWIDGET *swb[] = {b_add, b_rm};
    widget_append(box, control_action_bar_new(swb, PG_COUNT(swb)));
    g_yc.box_swap_paths = box;
    return box;
  }
  case YC_ROW_STRESS_SUITE: {
    gtkWIDGET *box = control_box_new(true, 8);
    widget_append(box, control_subsection_label_new(r->title));
    size_t preset_count = 0;
    const ycACTION_DESC *presets = yc_facade_stress_presets(&preset_count);
    gtkWIDGET *pbtns[YC_CARD_MAX_ACTIONS];
    size_t n = preset_count < YC_CARD_MAX_ACTIONS ? preset_count
                                                  : YC_CARD_MAX_ACTIONS;
    for (size_t i = 0; i < n; i++) {
      pbtns[i] = make_button(&presets[i]);
      g_yc.actions[presets[i].id] = pbtns[i];
      widget_connect_clicked(pbtns[i], on_action,
                             (void *)(uintptr_t)presets[i].id);
    }
    widget_append(box, control_action_bar_new(pbtns, n));
    gtkWIDGET *tg = control_grid_new();
    for (size_t i = 0; i < yc_stress_test_count() && i < YC_STRESS_MAX; i++) {
      g_yc.cb_stress_tests[i] = control_checkbox_new(yc_stress_test_label(i));
      control_grid_attach(tg, g_yc.cb_stress_tests[i], (unsigned)(i % 2),
                          (unsigned)(i / 2), 1, 1);
    }
    widget_append(box, tg);
    return box;
  }
  default:
    return NULL;
  }
}

static gtkWIDGET *build_card(const ycCARD_DESC *cd) {
  if (cd->id == YC_CARD_TELEMETRY) {
    gtkWIDGET *card = card_current_new(cd->title, false);
    gtkWIDGET *body = card_current_body(card);
    widget_set_expand(body, true, true);
    g_yc.lbl_status_badge = pg_value_label("IDLE");
    g_yc.bar_progress = control_progress_bar_new();
    g_yc.lbl_progress_meta = pg_subtitle_label("");
    widget_append(body, g_yc.lbl_status_badge);
    widget_append(body, g_yc.bar_progress);
    widget_append(body, g_yc.lbl_progress_meta);

    gtkWIDGET *tiles = control_grid_new();
    control_grid_set_homogeneous(tiles, true, false);
    control_grid_set_spacing(tiles, 8, 8);
    static const char *const k_tile_titles[4] = {"COMPUTE", "WALL",
                                                 "EFFICIENCY", "PEAK RAM"};
    for (unsigned i = 0; i < 4; i++) {
      gtkWIDGET *tile = control_box_new(true, 2);
      widget_set_css_class(tile, "x3d-metric-tile");
      widget_set_expand(tile, true, false);
      gtkWIDGET *lbl = control_label_new(k_tile_titles[i]);
      widget_set_css_class(lbl, "x3d-metric-label");
      gtkWIDGET *val = control_label_new("--");
      widget_set_css_class(val, "x3d-metric-value");
      control_label_set_selectable(val, true);
      gtkWIDGET *det = control_label_new("");
      widget_set_css_class(det, "x3d-metric-detail");
      control_label_set_selectable(det, true);
      widget_set_visible(det, false);
      widget_append(tile, lbl);
      widget_append(tile, val);
      widget_append(tile, det);
      control_grid_attach(tiles, tile, i % 2, i / 2, 1, 1);
      g_yc.lbl_metric_lbl[i] = lbl;
      g_yc.lbl_metric_val[i] = val;
      g_yc.lbl_metric_det[i] = det;
    }
    widget_append(body, tiles);

    g_yc.lbl_summary_meta = pg_subtitle_label("");
    control_label_set_selectable(g_yc.lbl_summary_meta, true);
    widget_append(body, g_yc.lbl_summary_meta);

    g_yc.tv_log = control_text_view_new("", false);
    gtkWIDGET *lsc = control_scrolled_new(g_yc.tv_log);
    widget_set_size_request(lsc, -1, 200);
    widget_set_expand(lsc, true, true);
    g_yc.exp_raw_log = control_expander_new("Raw Output Log", lsc);
    widget_set_expand(g_yc.exp_raw_log, true, true);
    widget_append(body, g_yc.exp_raw_log);
    return card;
  }

  if (cd->id == YC_CARD_ENGINE) {
    gtkWIDGET *card = card_current_new(cd->title, false);
    g_yc.lbl_binary_badge = pg_value_label("");
    control_label_set_selectable(g_yc.lbl_binary_badge, true);
    widget_append(card_current_body(card), g_yc.lbl_binary_badge);
    gtkWIDGET *disc = pg_subtitle_label(yc_license_disclaimer());
    control_label_set_selectable(disc, true);
    widget_append(card_current_body(card), disc);
    return card;
  }

  gtkWIDGET *card = immediate_new(cd->title);
  gtkWIDGET *body = immediate_body(card);
  widget_set_expand(body, true, true);
  for (size_t i = 0; i < cd->row_count; i++) {
    gtkWIDGET *row = build_row_widget(&cd->rows[i]);
    if (row)
      widget_append(body, row);
  }
  if (cd->action_count > 0) {
    gtkWIDGET *btns[YC_CARD_MAX_ACTIONS];
    size_t n = cd->action_count < YC_CARD_MAX_ACTIONS ? cd->action_count
                                                      : YC_CARD_MAX_ACTIONS;
    for (size_t i = 0; i < n; i++) {
      btns[i] = make_button(&cd->actions[i]);
      g_yc.actions[cd->actions[i].id] = btns[i];
      widget_connect_clicked(btns[i], on_action,
                             (void *)(uintptr_t)cd->actions[i].id);
    }
    immediate_set_action_bar(card, btns, n);
  }
  return card;
}

bool pg_ycruncher_is_available(void) {
  return yc_facade_is_available(g_yc.facade_ready ? &g_yc.facade : NULL);
}

ycFACADE *pg_ycruncher_facade(void) {
  return g_yc.facade_ready ? &g_yc.facade : NULL;
}

static void on_window_maximized(gtkWINDOW *window, bool maximized,
                                void *userdata) {
  (void)window;
  (void)userdata;
  if (g_yc.card_grid)
    control_card_grid_set_expand_cards(g_yc.card_grid, maximized,
                                       g_yc.cards[YC_CARD_TELEMETRY]);
}

static gtkWIDGET *build(const pgCTX *ctx) {
  g_yc.ctx = *ctx;
  gtkWIDGET *page = view_add_page(ctx->view, "ycruncher", "Y-Cruncher");
  if (!page)
    return NULL;

  gtkWIDGET *card_grid =
      control_card_grid_new(client_get_card_columns(ctx->ipc));
  g_yc.card_grid = card_grid;
  widget_set_expand(card_grid, true, true);
  widget_append(page, card_grid);

  size_t card_count = 0;
  const ycCARD_DESC *cards = yc_facade_layout_cards(&card_count);
  gtkWIDGET *footer_card = NULL;
  for (size_t i = 0; i < card_count; i++) {
    gtkWIDGET *card = build_card(&cards[i]);
    g_yc.cards[cards[i].id] = card;
    if (!card)
      continue;
    if (cards[i].id == YC_CARD_ENGINE) {
      footer_card = card;
      continue;
    }
    control_card_grid_append_named(card_grid, card, cards[i].card_id);
  }
  widgets_register_extra_card_grid("ycruncher", card_grid);
  if (ctx->view) {
    gtkWINDOW *win = view_window(ctx->view);
    if (win) {
      window_connect_maximized(win, on_window_maximized, NULL);
      control_card_grid_set_expand_cards(card_grid, window_is_maximized(win),
                                         g_yc.cards[YC_CARD_TELEMETRY]);
    }
  }
  if (footer_card) {
    widget_set_expand(footer_card, true, false);
    widget_set_align(footer_card, CONTROL_ALIGN_FILL, CONTROL_ALIGN_END);
    widget_set_margins(footer_card, 0, 0, 6, 0);
    widget_append(page, footer_card);
  }

  static const ycFACADE_OPS k_ops = {
      .on_binary_changed = on_binary_changed,
      .on_telemetry_changed = on_telemetry_changed,
      .on_log_output = on_log_output,
      .on_config_changed = on_config_changed,
      .on_watches_changed = on_watches_changed,
      .on_notify = on_notify,
  };
  yc_facade_init(&g_yc.facade, &k_ops, NULL);
  g_yc.facade_ready = true;
  return page;
}

static void refresh(const pgCTX *ctx) {
  if (ctx)
    g_yc.ctx = *ctx;
  if (g_yc.facade_ready)
    yc_facade_reload_state(&g_yc.facade);
}

const pgMODULE *pg_ycruncher_get_module(void) {
  static const pgMODULE module = {
      .id = "ycruncher",
      .title = "Y-Cruncher",
      .is_subnav = true,
      .initially_hidden = true,
      .build = build,
      .refresh = refresh,
      .activate = refresh,
  };
  return &module;
}
