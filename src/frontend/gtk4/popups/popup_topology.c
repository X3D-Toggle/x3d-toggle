#include "popup_topology.h"

#include "error.h"
#include "libc.h"

/* ── 1. Per-Core Frequency Floor (amd_pstate_floor_freq) PopUp ── */

typedef struct floorPOPUP_S floorPOPUP;

typedef struct {
  floorPOPUP *popup;
  int core_idx;
} floorCORE;

struct floorPOPUP_S {
  gtkWINDOW *window;
  guiIPC *ipc;
  gtkWIDGET *sp_all;
  gtkWIDGET *status;
  gtkWIDGET *spins[64];
  floorCORE cores[64];
  int core_count;
  size_t pending;
  bool closed;
};

static void on_floor_result(const clientJOB_RESULT *result, void *userdata) {
  floorPOPUP *popup = userdata;
  if (!popup)
    return;
  if (popup->pending > 0)
    popup->pending--;
  if (popup->closed) {
    if (popup->pending == 0)
      free(popup);
    return;
  }
  if (!result || result->error != ERR_SUCCESS) {
    control_label_set_text(
        popup->status, "Frequency floor update failed (runtime IPC error).");
    return;
  }
  control_label_set_text(popup->status, "Frequency floor applied.");
  if (popup->pending == 0)
    (void)client_queue_refresh(popup->ipc, NULL, NULL);
}

static void on_floor_all_clicked(gtkWIDGET *btn, void *userdata) {
  (void)btn;
  floorPOPUP *popup = userdata;
  if (!popup || !popup->ipc)
    return;
  int mhz = widget_get_int(popup->sp_all);
  char cmd[96];
  snprintf(cmd, sizeof(cmd), "SET_FLOOR_FREQ all %d", mhz * 1000);
  if (client_queue_command(popup->ipc, 210, cmd, on_floor_result, popup)) {
    popup->pending++;
    control_label_set_text(popup->status, "Applying floor to all cores...");
  }
}

static void on_floor_core_changed(gtkWIDGET *sp, void *userdata) {
  floorCORE *core = userdata;
  if (!core || !core->popup || !core->popup->ipc || core->popup->closed)
    return;
  int mhz = widget_get_int(sp);
  char cmd[96];
  snprintf(cmd, sizeof(cmd), "SET_FLOOR_FREQ %d %d", core->core_idx,
           mhz * 1000);
  if (client_queue_command(core->popup->ipc, 211 + core->core_idx, cmd,
                           on_floor_result, core->popup)) {
    core->popup->pending++;
  }
}

static void on_floor_close(gtkWIDGET *btn, void *userdata) {
  (void)btn;
  floorPOPUP *popup = userdata;
  if (!popup)
    return;
  popup->closed = true;
  window_close(popup->window);
  if (popup->pending == 0)
    free(popup);
}

void popup_topology_show_floor_freq(gtkWINDOW *parent, guiIPC *ipc) {
  gtkWIDGET *body = NULL;
  gtkWINDOW *win = popups_create_shell(
      parent, "Per-Core Frequency Floor (amd_pstate_floor_freq)", 560, 480,
      true, &body);
  if (!win || !body)
    return;

  floorPOPUP *popup = calloc(1, sizeof(*popup));
  if (!popup)
    return;
  popup->window = win;
  popup->ipc = ipc;

  gtkWIDGET *note = control_label_new(
      "Set minimum nonlinear frequency floor (MHz) per logical CPU.");
  widget_set_css_class(note, "x3d-gpu-subtitle");
  widget_append(body, note);

  const modelSTATE *model = client_model_const(ipc);
  int ccd1 = model ? model->ccd1_start : 0;
  int total = model ? model->total_cores : 0;
  if (total <= 0) {
    long nproc = sysconf(_SC_NPROCESSORS_ONLN);
    total = (nproc > 0) ? (int)nproc : 16;
  }
  if (total > 64)
    total = 64;
  popup->core_count = total;

  gtkWIDGET *card = card_current_new("PER-CORE FLOOR (MHZ)", false);
  gtkWIDGET *cbody = card_current_body(card);

  gtkWIDGET *all_box = control_box_new(false, 8);
  int first_mhz = 400;
  if (model && model->floor.count > 0 && model->floor.khz[0] >= 400000)
    first_mhz = model->floor.khz[0] / 1000;
  popup->sp_all = control_number_new(400, 5800, 50, first_mhz);
  gtkWIDGET *btn_all = control_button_new("Apply All");
  widget_set_css_class(btn_all, "x3d-cta-btn");
  widget_connect_clicked(btn_all, on_floor_all_clicked, popup);
  widget_append(all_box, popup->sp_all);
  widget_append(all_box, btn_all);
  widget_append(cbody, control_form_row_new("All Cores (Quick Set)",
                                            "Apply floor frequency globally",
                                            all_box));

  for (int i = 0; i < total; i++) {
    char title[64];
    snprintf(title, sizeof(title), "CPU %02d (%s)", i,
             (ccd1 > 0 && i >= ccd1) ? "CCD1" : "CCD0");
    int cur_mhz = 400;
    if (model && model->floor.count > 0) {
      for (size_t j = 0; j < model->floor.count; j++) {
        if (model->floor.core[j] == i && model->floor.khz[j] >= 400000) {
          cur_mhz = model->floor.khz[j] / 1000;
          break;
        }
      }
    }
    gtkWIDGET *sp = control_number_new(400, 5800, 50, cur_mhz);
    popup->spins[i] = sp;
    popup->cores[i].popup = popup;
    popup->cores[i].core_idx = i;
    widget_connect_changed(sp, on_floor_core_changed, &popup->cores[i]);
    widget_append(cbody, control_form_row_new(title, NULL, sp));
  }
  widget_append(body, card);

  popup->status = control_label_new(
      model && model->floor.valid
          ? "Ready"
          : "Floor state unavailable; connect to runtime service before "
            "applying.");
  widget_set_css_class(popup->status, "x3d-gpu-subtitle");
  widget_append(body, popup->status);

  gtkWIDGET *close_btn = control_button_new("Done");
  widget_set_css_class(close_btn, "x3d-primary");
  widget_set_align(close_btn, CONTROL_ALIGN_END, CONTROL_ALIGN_CENTER);
  widget_connect_clicked(close_btn, on_floor_close, popup);
  widget_append(body, close_btn);

  window_present(win);
}

/* ── 2. Topology Pin/Bind Map PopUp (Polls PREFCORE_RANKS via IPC) ── */

typedef struct {
  gtkWINDOW *window;
  guiIPC *ipc;
  topologyMASK_CALLBACK on_changed;
  void *cb_userdata;
  gtkWIDGET *prefcore_lbl;
  gtkWIDGET *core_grid;
  int total_cores;
  timerSTATE *timer;
  size_t pending;
  bool closed;
} topoPOPUP;

static bool mask_contains_core(const char *mask, int core) {
  if (!mask || !mask[0] || strcmp(mask, "none") == 0)
    return false;
  char copy[256];
  size_t len = strlen(mask);
  if (len >= sizeof(copy))
    len = sizeof(copy) - 1;
  memcpy(copy, mask, len);
  copy[len] = '\0';

  char *tok = copy;
  while (tok && *tok) {
    char *comma = strchr(tok, ',');
    if (comma)
      *comma = '\0';
    char *hy = strchr(tok, '-');
    if (hy) {
      int a = atoi(tok);
      int b = atoi(hy + 1);
      if (core >= a && core <= b)
        return true;
    } else if (tok[0] >= '0' && tok[0] <= '9' && atoi(tok) == core) {
      return true;
    }
    tok = comma ? comma + 1 : NULL;
  }
  return false;
}

static void on_topo_apply_result(const clientJOB_RESULT *result,
                                 void *userdata) {
  (void)result;
  topoPOPUP *ctx = userdata;
  if (!ctx)
    return;
  if (ctx->pending > 0)
    ctx->pending--;
  if (ctx->closed && ctx->pending == 0)
    free(ctx);
}

static void on_topo_core_changed(gtkWIDGET *btn, void *userdata) {
  (void)btn;
  topoPOPUP *ctx = userdata;
  if (!ctx || !ctx->core_grid || ctx->closed)
    return;

  char mask[256] = {0};
  size_t pos = 0;
  for (int i = 0; i < ctx->total_cores; i++) {
    gtkWIDGET *w = control_grid_child_at(ctx->core_grid, i % 8, i / 8);
    if (w && widget_get_active(w)) {
      int written = snprintf(mask + pos, sizeof(mask) - pos, "%s%d",
                             pos > 0 ? "," : "", i);
      if (written > 0 && pos + (size_t)written < sizeof(mask))
        pos += (size_t)written;
    }
  }
  const char *final_mask = pos > 0 ? mask : "none";
  if (ctx->on_changed) {
    ctx->on_changed(final_mask, ctx->cb_userdata);
  } else if (ctx->ipc) {
    const modelSTATE *model = client_model_const(ctx->ipc);
    const char *fm = (model && model->frequency_mask[0]) ? model->frequency_mask
                                                         : "none";
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "SET_AFFINITY_CONFIG %s %s", final_mask, fm);
    if (client_queue_command(ctx->ipc, 215, cmd, on_topo_apply_result, ctx))
      ctx->pending++;
  }
}

static void on_prefcore_result(const clientJOB_RESULT *result, void *userdata) {
  topoPOPUP *ctx = userdata;
  if (!ctx)
    return;
  if (ctx->pending > 0)
    ctx->pending--;
  if (ctx->closed) {
    if (ctx->pending == 0)
      free(ctx);
    return;
  }
  if (!result || result->error != ERR_SUCCESS || !result->response[0]) {
    control_label_set_text(
        ctx->prefcore_lbl,
        "amd_pstate_prefcore_ranking: Not exposed on active kernel");
    return;
  }

  const char *sup = strstr(result->response, "SUPPORTED=");
  const char *ranks_p = strstr(result->response, "RANKS=");
  if (!sup || atoi(sup + 10) == 0 || !ranks_p) {
    control_label_set_text(
        ctx->prefcore_lbl,
        "amd_pstate_prefcore_ranking: Not exposed on active kernel");
    return;
  }

  char text[1024] = {0};
  size_t pos = 0;
  const char *p = ranks_p + 6;
  int idx = 0;
  while (*p && *p != '|' && idx < 64 && pos + 16 < sizeof(text)) {
    int rank = atoi(p);
    int w = snprintf(text + pos, sizeof(text) - pos, "C%02d: %3d%s", idx, rank,
                     ((idx + 1) % 4 == 0) ? "\n" : "   ");
    if (w > 0 && pos + (size_t)w < sizeof(text))
      pos += (size_t)w;
    idx++;
    const char *comma = strchr(p, ',');
    const char *bar = strchr(p, '|');
    if (!comma || (bar && bar < comma))
      break;
    p = comma + 1;
  }
  control_label_set_text(
      ctx->prefcore_lbl,
      idx > 0 ? text
              : "amd_pstate_prefcore_ranking: Not exposed on active kernel");
}

static bool topo_poll_cb(void *userdata) {
  topoPOPUP *ctx = userdata;
  if (!ctx || ctx->closed || !ctx->ipc)
    return false;
  if (ctx->pending == 0 &&
      client_queue_command(ctx->ipc, 214, "PREFCORE_RANKS", on_prefcore_result,
                           ctx)) {
    ctx->pending++;
  }
  return true;
}

static void on_topo_close(gtkWIDGET *btn, void *userdata) {
  (void)btn;
  topoPOPUP *ctx = userdata;
  if (!ctx)
    return;
  ctx->closed = true;
  if (ctx->timer) {
    timer_remove(ctx->timer);
    ctx->timer = NULL;
  }
  window_close(ctx->window);
  if (ctx->pending == 0)
    free(ctx);
}

void popup_topology_show_map_with_callback(gtkWINDOW *parent, guiIPC *ipc,
                                           const char *initial_mask,
                                           topologyMASK_CALLBACK on_changed,
                                           void *userdata) {
  gtkWIDGET *body = NULL;
  gtkWINDOW *win = popups_create_shell(parent, "Topology Pin / Bind Map", 640,
                                       520, false, &body);
  if (!win || !body)
    return;

  topoPOPUP *ctx = calloc(1, sizeof(*ctx));
  if (!ctx)
    return;
  ctx->window = win;
  ctx->ipc = ipc;
  ctx->on_changed = on_changed;
  ctx->cb_userdata = userdata;

  gtkWIDGET *rank_card = card_current_new(
      "AMD_PSTATE_PREFCORE_RANKING (LIVE CPPC RANK PER CORE)", false);
  ctx->prefcore_lbl =
      control_label_new("Probing CPPC preferred-core rankings...");
  widget_set_css_class(ctx->prefcore_lbl, "x3d-value");
  widget_append(card_current_body(rank_card), ctx->prefcore_lbl);
  widget_append(body, rank_card);

  gtkWIDGET *pin_card =
      card_current_new("CORE PIN MAP (ACTIVE = CACHE / PRIMARY SET)", false);
  gtkWIDGET *grid = control_grid_new();
  control_grid_set_spacing(grid, 6, 6);
  control_grid_set_homogeneous(grid, true, false);
  ctx->core_grid = grid;

  const modelSTATE *model = client_model_const(ipc);
  int total = model ? model->total_cores : 0;
  if (total <= 0) {
    long nproc = sysconf(_SC_NPROCESSORS_ONLN);
    total = (nproc > 0) ? (int)nproc : 16;
  }
  if (total > 64)
    total = 64;
  ctx->total_cores = total;

  const char *active_mask =
      (initial_mask && initial_mask[0] && strcasecmp(initial_mask, "Auto") != 0)
          ? initial_mask
          : (model && model->cache_mask[0] ? model->cache_mask : "none");

  for (int i = 0; i < total; i++) {
    char lbl[16];
    snprintf(lbl, sizeof(lbl), "C%d", i);
    gtkWIDGET *tb = control_toggle_new(lbl);
    if (mask_contains_core(active_mask, i))
      widget_set_active(tb, true);
    widget_connect_changed(tb, on_topo_core_changed, ctx);
    control_grid_attach(grid, tb, (unsigned)(i % 8), (unsigned)(i / 8), 1, 1);
  }

  widget_append(card_current_body(pin_card), grid);
  widget_append(body, pin_card);

  gtkWIDGET *close_btn = control_button_new("Close Window");
  widget_set_css_class(close_btn, "x3d-primary");
  widget_set_align(close_btn, CONTROL_ALIGN_END, CONTROL_ALIGN_CENTER);
  widget_connect_clicked(close_btn, on_topo_close, ctx);
  widget_append(body, close_btn);

  topo_poll_cb(ctx);
  ctx->timer = timer_add(1000, true, topo_poll_cb, ctx, NULL);
  window_present(win);
}

void popup_topology_show_map(gtkWINDOW *parent, guiIPC *ipc) {
  popup_topology_show_map_with_callback(parent, ipc, NULL, NULL, NULL);
}
