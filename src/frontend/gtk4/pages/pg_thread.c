#include "pg_thread.h"

#include "../core/popups.h"
#include "../core/widgets.h"
#include "pg_common.h"

static const char *const k_aff_levels[] = {"Auto", "By Die", "Manual"};

static struct {
  pgCTX ctx;
  gtkWIDGET *root;
  gtkWIDGET *lbl_irq_cells[8];

  gtkWIDGET *card_irq_conflict;
  gtkWIDGET *stg_irq_vectors;
  gtkWIDGET *tb_irq_enable;
  gtkWIDGET *tb_irq_gpu;
  gtkWIDGET *tb_irq_nvme;
  gtkWIDGET *tb_irq_usb;
  gtkWIDGET *tb_irq_nic;
  gtkWIDGET *tb_irq_audio;

  gtkWIDGET *stg_topology_map;
  gtkWIDGET *dd_affinity_level;
  gtkWIDGET *lbl_topology_summary;
  char staged_topo_mask[256];
} g_thr;

static bool extract_kv(const char *payload, const char *key, char *out,
                       size_t out_size) {
  if (!payload || !key || !out || out_size == 0)
    return false;
  size_t klen = strlen(key);
  const char *p = payload;
  while (*p) {
    const char *sep = strchr(p, '|');
    size_t seg_len = sep ? (size_t)(sep - p) : strlen(p);
    if (seg_len > klen + 1 && strncmp(p, key, klen) == 0 && p[klen] == '=') {
      size_t vlen = seg_len - klen - 1;
      if (vlen >= out_size)
        vlen = out_size - 1;
      memcpy(out, p + klen + 1, vlen);
      out[vlen] = '\0';
      return true;
    }
    if (!sep)
      break;
    p = sep + 1;
  }
  return false;
}

static void render_irq_cells(bool enabled, const char *gpu, const char *nvme,
                             const char *usb, const char *nic,
                             const char *audio, const char *steer,
                             const char *irqbal) {
  static const char *const keys[8] = {"IRQ Affinity", "GPU",
                                      "NVMe",         "USB",
                                      "NIC",          "Audio",
                                      "GPU IRQ",      "IRQ Balance"};
  const char *vals[8] = {
      enabled ? "Enabled" : "Disabled",
      gpu && gpu[0] ? gpu : "Unbound",
      nvme && nvme[0] ? nvme : "Unbound",
      usb && usb[0] ? usb : "Unbound",
      nic && nic[0] ? nic : "Unbound",
      audio && audio[0] ? audio : "Unbound",
      steer && steer[0] ? steer : "Unknown",
      irqbal && irqbal[0] ? irqbal : "Unknown",
  };
  for (int i = 0; i < 8; i++) {
    if (g_thr.lbl_irq_cells[i])
      control_label_set_kv_inline(g_thr.lbl_irq_cells[i], keys[i], vals[i]);
  }
}

static void on_irq_status_result(const clientJOB_RESULT *result,
                                 void *userdata) {
  (void)userdata;
  if (!result || result->error != ERR_SUCCESS || !result->response[0]) {
    render_irq_cells(false, "Unbound", "Unbound", "Unbound", "Unbound",
                     "Unbound", "Unknown", "Unknown");
    return;
  }
  char en_s[16] = {0};
  char gpu[64] = "Unbound", nvme[64] = "Unbound", usb[64] = "Unbound",
       nic[64] = "Unbound", audio[64] = "Unbound", steer[64] = "Unknown",
       irqbal[64] = "Unknown";
  bool enabled =
      extract_kv(result->response, "EN", en_s, sizeof(en_s)) && atoi(en_s) != 0;
  (void)extract_kv(result->response, "GPU", gpu, sizeof(gpu));
  (void)extract_kv(result->response, "NVME", nvme, sizeof(nvme));
  (void)extract_kv(result->response, "USB", usb, sizeof(usb));
  (void)extract_kv(result->response, "NIC", nic, sizeof(nic));
  (void)extract_kv(result->response, "AUDIO", audio, sizeof(audio));
  (void)extract_kv(result->response, "STEER", steer, sizeof(steer));
  (void)extract_kv(result->response, "IRQBAL", irqbal, sizeof(irqbal));
  render_irq_cells(enabled, gpu, nvme, usb, nic, audio, steer, irqbal);
}

static void update_topo_summary(void) {
  if (!g_thr.lbl_topology_summary)
    return;
  char text[320];
  snprintf(text, sizeof(text), "Staged Pin Mask: %s",
           g_thr.staged_topo_mask[0] ? g_thr.staged_topo_mask : "Auto");
  control_label_set_text(g_thr.lbl_topology_summary, text);
}

static void sync_irq_conflict_badge(void) {
  if (!g_thr.card_irq_conflict)
    return;
  const modelSTATE *model = client_model_const(g_thr.ctx.ipc);
  widget_set_visible(g_thr.card_irq_conflict,
                     model && model->irqbalance_active != 0);
}

static void on_thread_snapshot(const clientPAGE_SNAPSHOT *snapshot,
                               void *userdata) {
  bool force = userdata != NULL;
  if (!snapshot || !g_thr.ctx.cards)
    return;

  if (force || !staged_get_dirty(g_thr.stg_irq_vectors)) {
    staged_set_syncing(g_thr.stg_irq_vectors, true);
    widget_set_active(
        g_thr.tb_irq_enable,
        widgets_text_is_true(widgets_snapshot_text(
            snapshot, g_thr.ctx.cards, "irq-vectors", "irq-enable")));
    widget_set_active(
        g_thr.tb_irq_gpu,
        widgets_text_is_true(widgets_snapshot_text(
            snapshot, g_thr.ctx.cards, "irq-vectors", "irq-gpu")));
    widget_set_active(
        g_thr.tb_irq_nvme,
        widgets_text_is_true(widgets_snapshot_text(
            snapshot, g_thr.ctx.cards, "irq-vectors", "irq-nvme")));
    widget_set_active(
        g_thr.tb_irq_usb,
        widgets_text_is_true(widgets_snapshot_text(
            snapshot, g_thr.ctx.cards, "irq-vectors", "irq-usb")));
    widget_set_active(
        g_thr.tb_irq_nic,
        widgets_text_is_true(widgets_snapshot_text(
            snapshot, g_thr.ctx.cards, "irq-vectors", "irq-nic")));
    widget_set_active(
        g_thr.tb_irq_audio,
        widgets_text_is_true(widgets_snapshot_text(
            snapshot, g_thr.ctx.cards, "irq-vectors", "irq-audio")));
    staged_set_syncing(g_thr.stg_irq_vectors, false);
  }

  if (force || !staged_get_dirty(g_thr.stg_topology_map)) {
    const char *lvl = widgets_snapshot_text(
        snapshot, g_thr.ctx.cards, "irq-affinity-topology", "affinity-level");
    const char *mask = widgets_snapshot_text(
        snapshot, g_thr.ctx.cards, "irq-affinity-topology", "cache-mask");
    unsigned idx = 0;
    if (lvl) {
      if (strcmp(lvl, "1") == 0 || strcasecmp(lvl, "by die") == 0 ||
          strcasecmp(lvl, "die") == 0)
        idx = 1;
      else if (strcmp(lvl, "2") == 0 || strcasecmp(lvl, "manual") == 0)
        idx = 2;
    }
    staged_set_syncing(g_thr.stg_topology_map, true);
    widget_set_selected(g_thr.dd_affinity_level, idx);
    if (mask && mask[0] && strcmp(mask, "none") != 0)
      pg_copy(g_thr.staged_topo_mask, sizeof(g_thr.staged_topo_mask), mask);
    else {
      const modelSTATE *model = client_model_const(g_thr.ctx.ipc);
      pg_copy(g_thr.staged_topo_mask, sizeof(g_thr.staged_topo_mask),
              (model && model->cache_mask[0]) ? model->cache_mask : "Auto");
    }
    update_topo_summary();
    staged_set_syncing(g_thr.stg_topology_map, false);
  }
}

static void on_irq_default(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  widget_set_active(g_thr.tb_irq_enable, false);
  widget_set_active(g_thr.tb_irq_gpu, false);
  widget_set_active(g_thr.tb_irq_nvme, false);
  widget_set_active(g_thr.tb_irq_usb, false);
  widget_set_active(g_thr.tb_irq_nic, false);
  widget_set_active(g_thr.tb_irq_audio, false);
}

static void on_irq_cancel(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  (void)widgets_request_snapshot(&g_thr.ctx, CARD_PAGE_THREAD,
                                 on_thread_snapshot, (void *)1);
}

static void on_irq_applied(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  (void)client_queue_command(g_thr.ctx.ipc, 41, "IRQ_STATUS",
                             on_irq_status_result, NULL);
}

static bool on_irq_apply(gtkWIDGET *w, void *d) {
  (void)d;
  bool en = widget_get_active(g_thr.tb_irq_enable);
  char c_en[48], c_gpu[48], c_nvme[48], c_usb[48], c_nic[48], c_aud[48];
  snprintf(c_en, sizeof(c_en), "SET_CONFIG IRQ_ENABLE %d", en ? 1 : 0);
  snprintf(c_gpu, sizeof(c_gpu), "SET_CONFIG IRQ_GPU %d",
           widget_get_active(g_thr.tb_irq_gpu) ? 1 : 0);
  snprintf(c_nvme, sizeof(c_nvme), "SET_CONFIG IRQ_NVME %d",
           widget_get_active(g_thr.tb_irq_nvme) ? 1 : 0);
  snprintf(c_usb, sizeof(c_usb), "SET_CONFIG IRQ_USB %d",
           widget_get_active(g_thr.tb_irq_usb) ? 1 : 0);
  snprintf(c_nic, sizeof(c_nic), "SET_CONFIG IRQ_NIC %d",
           widget_get_active(g_thr.tb_irq_nic) ? 1 : 0);
  snprintf(c_aud, sizeof(c_aud), "SET_CONFIG IRQ_AUDIO %d",
           widget_get_active(g_thr.tb_irq_audio) ? 1 : 0);
  const char *cmds[] = {c_en,  c_gpu, c_nvme,
                        c_usb, c_nic, c_aud,
                        en ? "IRQ_BIND" : "IRQ_RESET"};
  return widgets_queue_staged_commands(&g_thr.ctx, w, cmds, PG_COUNT(cmds),
                                       on_irq_applied, NULL);
}

static void on_topo_mask_changed(const char *mask, void *userdata) {
  (void)userdata;
  pg_copy(g_thr.staged_topo_mask, sizeof(g_thr.staged_topo_mask),
          (mask && mask[0]) ? mask : "none");
  update_topo_summary();
  staged_set_dirty(g_thr.stg_topology_map, true);
}

static void on_topo_popup_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  popups_show_topology_map_with_callback(g_thr.ctx.parent, g_thr.ctx.ipc,
                                         g_thr.staged_topo_mask,
                                         on_topo_mask_changed, NULL);
}

static void on_topo_default(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  widget_set_selected(g_thr.dd_affinity_level, 0);
  const modelSTATE *model = client_model_const(g_thr.ctx.ipc);
  pg_copy(g_thr.staged_topo_mask, sizeof(g_thr.staged_topo_mask),
          (model && model->cache_mask[0]) ? model->cache_mask : "none");
  update_topo_summary();
}

static void on_topo_cancel(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  (void)widgets_request_snapshot(&g_thr.ctx, CARD_PAGE_THREAD,
                                 on_thread_snapshot, (void *)1);
}

static bool on_topo_apply(gtkWIDGET *w, void *d) {
  (void)d;
  const char *cm = (g_thr.staged_topo_mask[0] &&
                    strcasecmp(g_thr.staged_topo_mask, "Auto") != 0)
                       ? g_thr.staged_topo_mask
                       : "none";
  const modelSTATE *model = client_model_const(g_thr.ctx.ipc);
  const char *fm = (model && model->frequency_mask[0]) ? model->frequency_mask
                                                       : "none";
  unsigned lvl = widget_get_selected(g_thr.dd_affinity_level);

  char c_aff[512], c_cm[320], c_fm[320], c_lvl[64];
  snprintf(c_aff, sizeof(c_aff), "SET_AFFINITY_CONFIG %s %s", cm, fm);
  snprintf(c_cm, sizeof(c_cm), "SET_CONFIG AFFINITY_MASK %s", cm);
  snprintf(c_fm, sizeof(c_fm), "SET_CONFIG AFFINITY_FREQ_MASK %s", fm);
  snprintf(c_lvl, sizeof(c_lvl), "SET_CONFIG AFFINITY_LEVEL %u", lvl);

  const char *cmds[] = {c_aff, c_cm, c_fm, c_lvl};
  return widgets_queue_staged_commands(&g_thr.ctx, w, cmds, PG_COUNT(cmds),
                                       NULL, NULL);
}

static gtkWIDGET *build(const pgCTX *ctx) {
  g_thr.ctx = *ctx;
  gtkWIDGET *page = view_add_page(ctx->view, "threads", "Thread Settings");
  if (!page)
    return NULL;
  g_thr.root = page;

  g_thr.card_irq_conflict = card_current_new(NULL, false);
  widget_set_css_class(g_thr.card_irq_conflict, "warning-widget");
  gtkWIDGET *lbl_irq_conf = control_label_new(
      "⚠ irqbalance.service is active — may override GPU and peripheral IRQ "
      "affinity steering.");
  widget_set_css_class(lbl_irq_conf, "x3d-gpu-subtitle");
  widget_append(card_current_body(g_thr.card_irq_conflict), lbl_irq_conf);
  widget_set_visible(g_thr.card_irq_conflict, false);
  widget_append(page, g_thr.card_irq_conflict);

  gtkWIDGET *banner =
      card_current_new("LIVE IRQ / CCD VERIFICATION READOUT", false);
  widget_set_css_class(banner, "x3d-banner-widget");
  gtkWIDGET *irq_grid = control_grid_new();
  control_grid_set_homogeneous(irq_grid, true, false);
  control_grid_set_spacing(irq_grid, 12, 4);
  for (int i = 0; i < 8; i++) {
    g_thr.lbl_irq_cells[i] = pg_value_label("...");
    control_label_set_ellipsize(g_thr.lbl_irq_cells[i], true);
    control_grid_attach(irq_grid, g_thr.lbl_irq_cells[i], (unsigned)(i % 3),
                        (unsigned)(i / 3), 1, 1);
  }
  render_irq_cells(false, "Unbound", "Unbound", "Unbound", "Unbound",
                   "Unbound", "Unknown", "Unknown");
  widget_append(card_current_body(banner), irq_grid);
  widget_append(page, banner);

  gtkWIDGET *card_grid =
      control_card_grid_new(client_get_card_columns(ctx->ipc));
  widget_append(page, card_grid);

  gtkWIDGET *stg_irq = staged_new("IRQ VECTORS", false);
  g_thr.stg_irq_vectors = stg_irq;
  widget_append(staged_body(stg_irq),
                control_subsection_label_new("Hardware Affinity Controls"));

  g_thr.tb_irq_enable = control_toggle_new("IRQ Subsystem");
  g_thr.tb_irq_gpu = control_toggle_new("GPU Interrupts");
  g_thr.tb_irq_nvme = control_toggle_new("NVMe Storage");
  g_thr.tb_irq_usb = control_toggle_new("USB Controllers");
  g_thr.tb_irq_nic = control_toggle_new("Network Interfaces");
  g_thr.tb_irq_audio = control_toggle_new("Audio Devices");

  gtkWIDGET *irq_items[] = {g_thr.tb_irq_enable, g_thr.tb_irq_gpu,
                            g_thr.tb_irq_nvme,   g_thr.tb_irq_usb,
                            g_thr.tb_irq_nic,    g_thr.tb_irq_audio};
  staged_set_grid_items(stg_irq, irq_items, PG_COUNT(irq_items));
  for (size_t i = 0; i < PG_COUNT(irq_items); i++)
    staged_watch_control(stg_irq, irq_items[i]);
  control_card_grid_append(card_grid, stg_irq);

  staged_connect_default(stg_irq, on_irq_default, NULL);
  staged_connect_cancel(stg_irq, on_irq_cancel, NULL);
  staged_connect_apply(stg_irq, on_irq_apply, NULL);

  gtkWIDGET *stg_topo = staged_new("PINNING / AFFINITY TOPOLOGY MAP", false);
  g_thr.stg_topology_map = stg_topo;
  gtkWIDGET *topo_body = staged_body(stg_topo);

  g_thr.dd_affinity_level =
      control_dropdown_new(k_aff_levels, PG_COUNT(k_aff_levels));
  widget_append(topo_body,
                control_form_row_new("Affinity Level",
                                     "Thread placement strategy across CCDs",
                                     g_thr.dd_affinity_level));
  staged_watch_control(stg_topo, g_thr.dd_affinity_level);

  g_thr.lbl_topology_summary = pg_subtitle_label("Staged Pin Mask: Auto");
  widget_append(topo_body, g_thr.lbl_topology_summary);

  gtkWIDGET *btn_topo = control_popup_button_new("Topology Pin/Bind Map");
  gtkWIDGET *topo_items[] = {btn_topo};
  staged_set_action_bar(stg_topo, topo_items, PG_COUNT(topo_items));
  control_card_grid_append(card_grid, stg_topo);

  widget_connect_clicked(btn_topo, on_topo_popup_clicked, NULL);
  staged_connect_default(stg_topo, on_topo_default, NULL);
  staged_connect_cancel(stg_topo, on_topo_cancel, NULL);
  staged_connect_apply(stg_topo, on_topo_apply, NULL);

  widgets_register_page_root(CARD_PAGE_THREAD, page);
  widgets_register_card_grid(CARD_PAGE_THREAD, card_grid);
  widgets_append_dropin_cards(ctx, CARD_PAGE_THREAD, card_grid);
  widget_tree_connect_dirty(page, ctx->notify_dirty, ctx->notify_dirty_data);
  sync_irq_conflict_badge();
  return page;
}

static void refresh(const pgCTX *ctx) {
  if (ctx)
    g_thr.ctx = *ctx;
  sync_irq_conflict_badge();
}

static void activate(const pgCTX *ctx) {
  refresh(ctx);
  (void)client_queue_command(g_thr.ctx.ipc, 41, "IRQ_STATUS",
                             on_irq_status_result, NULL);
  (void)widgets_request_snapshot(&g_thr.ctx, CARD_PAGE_THREAD,
                                 on_thread_snapshot, NULL);
  widgets_refresh_dropin_cards(CARD_PAGE_THREAD);
}

static bool has_dirty(void) { return widgets_page_has_dirty(CARD_PAGE_THREAD); }
static bool has_staged(void) {
  return widgets_page_has_staged(CARD_PAGE_THREAD);
}
static bool apply_all(void) { return widgets_page_apply_all(CARD_PAGE_THREAD); }
static void cancel_all(void) { widgets_page_cancel_all(CARD_PAGE_THREAD); }
static void default_all(void) { widgets_page_default_all(CARD_PAGE_THREAD); }

const pgMODULE *pg_thread_get_module(void) {
  static const pgMODULE module = {
      .id = "threads",
      .title = "Thread Settings",
      .is_subnav = true,
      .initially_hidden = true,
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
