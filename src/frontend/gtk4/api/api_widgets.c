#include "api_internal.h"
#include "libc.h"

typedef struct {
  widgetCALLBACK callback;
  void *userdata;
} widgetCALLBACK_CONTEXT;

typedef struct {
  widgetAPPLY_CALLBACK callback;
  void *userdata;
} widgetAPPLY_CONTEXT;

static gtkWIDGET *control_box_root(GtkWidget *widget) {
  return (gtkWIDGET *)widget;
}

GtkWidget *widget_native(gtkWIDGET *widget) { return UI_INTERNAL_WIDGET(widget); }

bool card_current_is_native(const gtkWIDGET *widget) {
  return widget && UI_IS_CURRENT_WIDGET((gpointer)widget);
}

bool staged_is_native(const gtkWIDGET *widget) {
  return widget && UI_IS_STAGED_WIDGET((gpointer)widget);
}

bool immediate_is_native(const gtkWIDGET *widget) {
  return widget && UI_IS_IMMEDIATE_WIDGET((gpointer)widget);
}

bool danger_is_native(const gtkWIDGET *widget) {
  return widget && UI_IS_DANGER_WIDGET((gpointer)widget);
}

stagedWIDGET *staged_native(gtkWIDGET *widget) {
  return staged_is_native(widget) ? UI_STAGED_WIDGET(widget) : NULL;
}

gtkWIDGET *control_grid_new(void) {
  GtkWidget *grid = gtk_grid_new();
  gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);
  gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
  gtk_grid_set_row_spacing(GTK_GRID(grid), 10);
  gtk_widget_set_hexpand(grid, TRUE);
  return control_box_root(grid);
}

void control_grid_attach(gtkWIDGET *grid, gtkWIDGET *item, unsigned column,
                    unsigned row, unsigned width, unsigned height) {
  if (!grid || !item || !GTK_IS_GRID(grid))
    return;
  gtk_grid_attach(GTK_GRID(grid), UI_INTERNAL_WIDGET(item), (int)column,
                  (int)row, (int)width, (int)height);
}

void control_grid_set_homogeneous(gtkWIDGET *grid, bool columns, bool rows) {
  if (!grid || !GTK_IS_GRID(grid))
    return;
  gtk_grid_set_column_homogeneous(GTK_GRID(grid), columns);
  gtk_grid_set_row_homogeneous(GTK_GRID(grid), rows);
}

void control_grid_set_spacing(gtkWIDGET *grid, unsigned column_spacing,
                              unsigned row_spacing) {
  if (!grid || !GTK_IS_GRID(grid))
    return;
  gtk_grid_set_column_spacing(GTK_GRID(grid), column_spacing);
  gtk_grid_set_row_spacing(GTK_GRID(grid), row_spacing);
}

gtkWIDGET *control_grid_child_at(gtkWIDGET *grid, int column, int row) {
  if (!grid || !GTK_IS_GRID(grid))
    return NULL;
  return (gtkWIDGET *)gtk_grid_get_child_at(GTK_GRID(grid), column, row);
}

typedef struct {
  GtkWidget *card;
  int col;
} cardGRID_ENTRY;

typedef struct {
  GtkWidget *root;
  unsigned columns;
  bool reposition_enabled;
  bool has_custom_layout;
  GPtrArray *entries;
  GPtrArray *col_boxes;
  GtkWidget *col_banners[4];
  GtkWidget *dragging_card;
  char *page_key;
  cardORDER_CALLBACK on_reordered;
  void *reordered_userdata;
  bool expand_cards;
  GtkWidget *priority_expand_card;
  bool relayouting;
} cardGRID_STATE;

typedef struct {
  cardGRID_STATE *state;
  GtkWidget *card;
} cardDRAG_CTX;

typedef struct {
  cardGRID_STATE *state;
  GtkWidget *zone;
  unsigned col_index;
} cardCOL_DROP_CTX;

static void card_grid_entry_free(gpointer userdata) {
  cardGRID_ENTRY *entry = userdata;
  if (!entry)
    return;
  if (entry->card)
    g_object_unref(entry->card);
  g_free(entry);
}

static unsigned card_grid_eff_columns(const cardGRID_STATE *state) {
  if (!state)
    return 1;
  unsigned req = state->columns;
  if (req < 1)
    req = 1;
  if (req > 4)
    req = 4;
  return req;
}

static int card_grid_visual_col(const cardGRID_STATE *state,
                                const cardGRID_ENTRY *entry,
                                unsigned fallback_visible_idx) {
  unsigned eff_cols = card_grid_eff_columns(state);
  if (state->has_custom_layout && entry && entry->col >= 0) {
    int c = entry->col;
    if (c >= (int)eff_cols)
      c = (int)(eff_cols - 1);
    return c;
  }
  return (int)(fallback_visible_idx % eff_cols);
}

static void card_grid_materialize_columns(cardGRID_STATE *state) {
  if (!state)
    return;
  unsigned eff_cols = card_grid_eff_columns(state);
  unsigned visible_idx = 0;
  for (guint i = 0; i < state->entries->len; i++) {
    cardGRID_ENTRY *entry = g_ptr_array_index(state->entries, i);
    if (!entry || !entry->card)
      continue;
    if (state->has_custom_layout && entry->col >= 0) {
      if (entry->col >= (int)eff_cols)
        entry->col = (int)(eff_cols - 1);
    } else if (gtk_widget_get_visible(entry->card)) {
      entry->col = (int)(visible_idx % eff_cols);
      visible_idx++;
    } else if (entry->col < 0) {
      entry->col = 0;
    }
  }
  state->has_custom_layout = true;
}

static int card_grid_least_populated_col(const cardGRID_STATE *state) {
  unsigned eff_cols = card_grid_eff_columns(state);
  unsigned counts[4] = {0, 0, 0, 0};
  for (guint i = 0; i < state->entries->len; i++) {
    cardGRID_ENTRY *entry = g_ptr_array_index(state->entries, i);
    if (!entry || !entry->card || !gtk_widget_get_visible(entry->card))
      continue;
    int c = entry->col;
    if (c < 0)
      c = 0;
    if (c >= (int)eff_cols)
      c = (int)(eff_cols - 1);
    counts[c]++;
  }
  unsigned best = 0;
  for (unsigned c = 1; c < eff_cols; c++) {
    if (counts[c] < counts[best])
      best = c;
  }
  return (int)best;
}

static void card_slugify(const char *src, char *out, size_t out_size) {
  if (!out || out_size == 0)
    return;
  out[0] = '\0';
  if (!src || !src[0])
    return;
  size_t pos = 0;
  bool prev_dash = true;
  for (const unsigned char *p = (const unsigned char *)src;
       *p && pos + 1 < out_size; p++) {
    unsigned char c = *p;
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
      out[pos++] = (char)c;
      prev_dash = false;
    } else if (c >= 'A' && c <= 'Z') {
      out[pos++] = (char)(c - 'A' + 'a');
      prev_dash = false;
    } else if (!prev_dash) {
      out[pos++] = '-';
      prev_dash = true;
    }
  }
  while (pos > 0 && out[pos - 1] == '-')
    pos--;
  out[pos] = '\0';
}

static const char *card_ensure_id(GtkWidget *card, const char *explicit_id,
                                  unsigned fallback_index) {
  if (!card)
    return NULL;
  if (explicit_id && explicit_id[0]) {
    char slug[64];
    card_slugify(explicit_id, slug, sizeof(slug));
    if (slug[0]) {
      g_object_set_data_full(G_OBJECT(card), "x3d-card-id", g_strdup(slug),
                             g_free);
      return g_object_get_data(G_OBJECT(card), "x3d-card-id");
    }
  }
  const char *existing = g_object_get_data(G_OBJECT(card), "x3d-card-id");
  if (existing && existing[0])
    return existing;

  const char *raw = NULL;
  GtkWidget *title_lbl = g_object_get_data(G_OBJECT(card), "x3d-title-label");
  if (title_lbl && GTK_IS_LABEL(title_lbl))
    raw = gtk_label_get_text(GTK_LABEL(title_lbl));
  if ((!raw || !raw[0]) && GTK_IS_BUTTON(card)) {
    GtkWidget *btn_lbl = g_object_get_data(G_OBJECT(card), "x3d-btn-label");
    raw = (btn_lbl && GTK_IS_LABEL(btn_lbl))
              ? gtk_label_get_text(GTK_LABEL(btn_lbl))
              : gtk_button_get_label(GTK_BUTTON(card));
  }
  char slug[64] = {0};
  if (raw && raw[0])
    card_slugify(raw, slug, sizeof(slug));
  if (!slug[0])
    g_snprintf(slug, sizeof(slug), "card-%u", fallback_index);
  g_object_set_data_full(G_OBJECT(card), "x3d-card-id", g_strdup(slug), g_free);
  return g_object_get_data(G_OBJECT(card), "x3d-card-id");
}

static bool card_grid_serialize_order(const cardGRID_STATE *state, char *out,
                                      size_t out_size) {
  if (!state || !out || out_size == 0)
    return false;
  out[0] = '\0';
  unsigned eff_cols = card_grid_eff_columns(state);
  size_t used = 0;
  bool any_id = false;
  for (unsigned c = 0; c < eff_cols; c++) {
    if (c > 0) {
      if (used + 1 >= out_size)
        return false;
      out[used++] = '|';
      out[used] = '\0';
    }
    bool first_in_col = true;
    unsigned vis_idx = 0;
    for (guint i = 0; i < state->entries->len; i++) {
      cardGRID_ENTRY *entry = g_ptr_array_index(state->entries, i);
      if (!entry || !entry->card)
        continue;
      bool vis = gtk_widget_get_visible(entry->card);
      int col = card_grid_visual_col(state, entry, vis_idx);
      if (vis)
        vis_idx++;
      if ((unsigned)col != c)
        continue;
      const char *id = g_object_get_data(G_OBJECT(entry->card), "x3d-card-id");
      if (!id || !id[0])
        continue;
      int w = g_snprintf(out + used, out_size - used, "%s%s",
                         first_in_col ? "" : ",", id);
      if (w <= 0 || (size_t)w >= out_size - used)
        return false;
      used += (size_t)w;
      first_in_col = false;
      any_id = true;
    }
  }
  return any_id;
}

static void card_grid_relayout_internal(cardGRID_STATE *state);

static void card_grid_notify_reordered(cardGRID_STATE *state) {
  if (!state || !state->on_reordered || !state->page_key)
    return;
  char spec[1024];
  if (card_grid_serialize_order(state, spec, sizeof(spec)))
    state->on_reordered(state->page_key, spec, state->reordered_userdata);
}

static bool card_grid_move_relative(cardGRID_STATE *state, guint src_idx,
                                    guint dst_idx, bool insert_after) {
  if (!state || src_idx >= state->entries->len ||
      dst_idx >= state->entries->len || src_idx == dst_idx)
    return false;
  card_grid_materialize_columns(state);
  cardGRID_ENTRY *src = g_ptr_array_index(state->entries, src_idx);
  cardGRID_ENTRY *dst = g_ptr_array_index(state->entries, dst_idx);
  if (!src || !dst)
    return false;
  src->col = dst->col;
  guint target = insert_after ? dst_idx + 1 : dst_idx;
  if (src_idx < target) {
    target--;
    for (guint i = src_idx; i < target; i++)
      state->entries->pdata[i] = state->entries->pdata[i + 1];
  } else {
    for (guint i = src_idx; i > target; i--)
      state->entries->pdata[i] = state->entries->pdata[i - 1];
  }
  state->entries->pdata[target] = src;
  card_grid_relayout_internal(state);
  card_grid_notify_reordered(state);
  return true;
}

static bool card_grid_move_to_col_index(cardGRID_STATE *state, guint src_idx,
                                        unsigned col_index) {
  if (!state || src_idx >= state->entries->len)
    return false;
  unsigned eff_cols = card_grid_eff_columns(state);
  if (col_index >= eff_cols)
    col_index = eff_cols - 1;
  card_grid_materialize_columns(state);
  cardGRID_ENTRY *src = g_ptr_array_index(state->entries, src_idx);
  if (!src)
    return false;
  src->col = (int)col_index;
  /* Move src to the end of entries so it lands at the bottom of col_index */
  for (guint i = src_idx; i + 1 < state->entries->len; i++)
    state->entries->pdata[i] = state->entries->pdata[i + 1];
  state->entries->pdata[state->entries->len - 1] = src;
  card_grid_relayout_internal(state);
  card_grid_notify_reordered(state);
  return true;
}

static void card_set_grab_cursor(GtkWidget *card, bool grabbing) {
  if (!card)
    return;
  const char *card_cursor =
      grabbing ? "grabbing"
               : (gtk_widget_has_css_class(card, "clickable") ? "pointer"
                                                              : NULL);
  gtk_widget_set_cursor_from_name(card, card_cursor);
  GtkWidget *handle = g_object_get_data(G_OBJECT(card), "x3d-drag-handle");
  if (handle)
    gtk_widget_set_cursor_from_name(handle, grabbing ? "grabbing" : NULL);
}

static void card_grid_sync_cursors(cardGRID_STATE *state) {
  if (!state || !state->root)
    return;
  if (state->reposition_enabled)
    gtk_widget_add_css_class(state->root, "x3d-reposition-enabled");
  else
    gtk_widget_remove_css_class(state->root, "x3d-reposition-enabled");
  for (guint i = 0; i < state->entries->len; i++) {
    cardGRID_ENTRY *entry = g_ptr_array_index(state->entries, i);
    if (entry && entry->card)
      card_set_grab_cursor(entry->card, false);
  }
}

static bool card_point_in_title_area(GtkWidget *card, double x, double y) {
  if (!card)
    return false;
  GtkWidget *handle = g_object_get_data(G_OBJECT(card), "x3d-drag-handle");
  if (!handle)
    return true;
  GtkWidget *picked = gtk_widget_pick(card, x, y, GTK_PICK_DEFAULT);
  while (picked && picked != card) {
    if (GTK_IS_BUTTON(picked) || GTK_IS_DROP_DOWN(picked) ||
        GTK_IS_SWITCH(picked) || GTK_IS_EDITABLE(picked) ||
        GTK_IS_SCALE(picked) || GTK_IS_SPIN_BUTTON(picked) ||
        GTK_IS_TEXT_VIEW(picked) || GTK_IS_LIST_BOX(picked))
      return false;
    picked = gtk_widget_get_parent(picked);
  }
  graphene_rect_t bounds;
  if (gtk_widget_compute_bounds(handle, card, &bounds)) {
    double bottom = (double)bounds.origin.y + (double)bounds.size.height + 6.0;
    return y >= 0.0 && y <= bottom;
  }
  return y >= 0.0 && y <= 36.0;
}

static void on_card_title_pressed(GtkGestureClick *gesture, int n_press,
                                  double x, double y, gpointer userdata) {
  (void)gesture;
  (void)n_press;
  cardDRAG_CTX *dctx = userdata;
  if (!dctx || !dctx->state || !dctx->card || !dctx->state->reposition_enabled)
    return;
  if (!g_object_get_data(G_OBJECT(dctx->card), "x3d-drag-handle"))
    return;
  if (card_point_in_title_area(dctx->card, x, y))
    card_set_grab_cursor(dctx->card, true);
}

static void on_card_title_released(GtkGestureClick *gesture, int n_press,
                                   double x, double y, gpointer userdata) {
  (void)gesture;
  (void)n_press;
  (void)x;
  (void)y;
  cardDRAG_CTX *dctx = userdata;
  if (!dctx || !dctx->card)
    return;
  if (!dctx->state || dctx->state->dragging_card != dctx->card)
    card_set_grab_cursor(dctx->card, false);
}

static void on_card_title_stopped(GtkGestureClick *gesture, gpointer userdata) {
  (void)gesture;
  cardDRAG_CTX *dctx = userdata;
  if (!dctx || !dctx->card)
    return;
  if (!dctx->state || dctx->state->dragging_card != dctx->card)
    card_set_grab_cursor(dctx->card, false);
}

static GdkContentProvider *on_card_drag_prepare(GtkDragSource *source, double x,
                                                double y, gpointer userdata) {
  (void)source;
  cardDRAG_CTX *dctx = userdata;
  if (!dctx || !dctx->state || !dctx->card || !dctx->state->reposition_enabled)
    return NULL;
  if (!card_point_in_title_area(dctx->card, x, y))
    return NULL;
  const char *id = g_object_get_data(G_OBJECT(dctx->card), "x3d-card-id");
  if (!id || !id[0])
    return NULL;
  dctx->state->dragging_card = dctx->card;
  return gdk_content_provider_new_typed(G_TYPE_STRING, id);
}

static void on_card_drag_begin(GtkDragSource *source, GdkDrag *drag,
                               gpointer userdata) {
  (void)drag;
  cardDRAG_CTX *dctx = userdata;
  if (!dctx || !dctx->card || !dctx->state)
    return;
  GdkPaintable *paintable = gtk_widget_paintable_new(dctx->card);
  if (paintable) {
    gtk_drag_source_set_icon(source, paintable, 24, 18);
    g_object_unref(paintable);
  }
  card_set_grab_cursor(dctx->card, true);
  gtk_widget_add_css_class(dctx->card, "x3d-card-dragging");
  if (dctx->state->root)
    gtk_widget_add_css_class(dctx->state->root, "x3d-grid-dragging");
}

static void on_card_drag_end(GtkDragSource *source, GdkDrag *drag,
                             gboolean delete_data, gpointer userdata) {
  (void)source;
  (void)drag;
  (void)delete_data;
  cardDRAG_CTX *dctx = userdata;
  if (!dctx || !dctx->card || !dctx->state)
    return;
  gtk_widget_remove_css_class(dctx->card, "x3d-card-dragging");
  if (dctx->state->root)
    gtk_widget_remove_css_class(dctx->state->root, "x3d-grid-dragging");
  card_set_grab_cursor(dctx->card, false);
  if (dctx->state->dragging_card == dctx->card)
    dctx->state->dragging_card = NULL;
}

static GdkDragAction on_card_drop_enter(GtkDropTarget *target, double x,
                                        double y, gpointer userdata) {
  (void)target;
  (void)x;
  (void)y;
  cardDRAG_CTX *dctx = userdata;
  if (!dctx || !dctx->state || !dctx->card ||
      !dctx->state->reposition_enabled || !dctx->state->dragging_card ||
      dctx->state->dragging_card == dctx->card)
    return 0;
  gtk_widget_add_css_class(dctx->card, "x3d-card-drop-target");
  return GDK_ACTION_MOVE;
}

static void on_card_drop_leave(GtkDropTarget *target, gpointer userdata) {
  (void)target;
  cardDRAG_CTX *dctx = userdata;
  if (dctx && dctx->card)
    gtk_widget_remove_css_class(dctx->card, "x3d-card-drop-target");
}

static gboolean on_card_drop(GtkDropTarget *target, const GValue *value,
                             double x, double y, gpointer userdata) {
  (void)target;
  (void)value;
  (void)x;
  cardDRAG_CTX *dctx = userdata;
  if (!dctx || !dctx->state || !dctx->card)
    return FALSE;
  gtk_widget_remove_css_class(dctx->card, "x3d-card-drop-target");
  cardGRID_STATE *state = dctx->state;
  if (!state->reposition_enabled || !state->dragging_card ||
      state->dragging_card == dctx->card)
    return FALSE;
  guint src_idx = G_MAXUINT;
  guint dst_idx = G_MAXUINT;
  for (guint i = 0; i < state->entries->len; i++) {
    cardGRID_ENTRY *e = g_ptr_array_index(state->entries, i);
    if (e && e->card == state->dragging_card)
      src_idx = i;
    if (e && e->card == dctx->card)
      dst_idx = i;
  }
  gtk_widget_remove_css_class(state->dragging_card, "x3d-card-dragging");
  if (state->root)
    gtk_widget_remove_css_class(state->root, "x3d-grid-dragging");
  card_set_grab_cursor(state->dragging_card, false);
  state->dragging_card = NULL;
  if (src_idx == G_MAXUINT || dst_idx == G_MAXUINT || src_idx == dst_idx)
    return FALSE;
  int h = gtk_widget_get_height(dctx->card);
  bool after = (h > 0 && y >= (double)h * 0.5);
  return card_grid_move_relative(state, src_idx, dst_idx, after);
}

static GdkDragAction on_col_drop_enter(GtkDropTarget *target, double x,
                                       double y, gpointer userdata) {
  (void)target;
  (void)x;
  (void)y;
  cardCOL_DROP_CTX *cctx = userdata;
  if (!cctx || !cctx->state || !cctx->state->reposition_enabled ||
      !cctx->state->dragging_card)
    return 0;
  if (cctx->zone)
    gtk_widget_add_css_class(cctx->zone, "x3d-card-drop-zone-active");
  return GDK_ACTION_MOVE;
}

static void on_col_drop_leave(GtkDropTarget *target, gpointer userdata) {
  (void)target;
  cardCOL_DROP_CTX *cctx = userdata;
  if (cctx && cctx->zone)
    gtk_widget_remove_css_class(cctx->zone, "x3d-card-drop-zone-active");
}

static gboolean on_col_drop(GtkDropTarget *target, const GValue *value,
                            double x, double y, gpointer userdata) {
  (void)target;
  (void)value;
  (void)x;
  (void)y;
  cardCOL_DROP_CTX *cctx = userdata;
  if (!cctx || !cctx->state)
    return FALSE;
  if (cctx->zone)
    gtk_widget_remove_css_class(cctx->zone, "x3d-card-drop-zone-active");
  cardGRID_STATE *state = cctx->state;
  if (!state->reposition_enabled || !state->dragging_card)
    return FALSE;
  guint src_idx = G_MAXUINT;
  for (guint i = 0; i < state->entries->len; i++) {
    cardGRID_ENTRY *e = g_ptr_array_index(state->entries, i);
    if (e && e->card == state->dragging_card) {
      src_idx = i;
      break;
    }
  }
  gtk_widget_remove_css_class(state->dragging_card, "x3d-card-dragging");
  if (state->root)
    gtk_widget_remove_css_class(state->root, "x3d-grid-dragging");
  card_set_grab_cursor(state->dragging_card, false);
  state->dragging_card = NULL;
  if (src_idx == G_MAXUINT)
    return FALSE;
  return card_grid_move_to_col_index(state, src_idx, cctx->col_index);
}

static void card_grid_attach_dnd(cardGRID_STATE *state, GtkWidget *card) {
  if (!state || !card || g_object_get_data(G_OBJECT(card), "x3d-dnd-bound"))
    return;
  cardDRAG_CTX *dctx = g_new0(cardDRAG_CTX, 1);
  dctx->state = state;
  dctx->card = card;
  g_object_set_data_full(G_OBJECT(card), "x3d-dnd-bound", dctx, g_free);

  GtkGesture *press = gtk_gesture_click_new();
  gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(press), 1);
  gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(press),
                                             GTK_PHASE_CAPTURE);
  g_signal_connect(press, "pressed", G_CALLBACK(on_card_title_pressed), dctx);
  g_signal_connect(press, "released", G_CALLBACK(on_card_title_released), dctx);
  g_signal_connect(press, "stopped", G_CALLBACK(on_card_title_stopped), dctx);
  gtk_widget_add_controller(card, GTK_EVENT_CONTROLLER(press));

  GtkDragSource *drag = gtk_drag_source_new();
  gtk_drag_source_set_actions(drag, GDK_ACTION_MOVE);
  g_signal_connect(drag, "prepare", G_CALLBACK(on_card_drag_prepare), dctx);
  g_signal_connect(drag, "drag-begin", G_CALLBACK(on_card_drag_begin), dctx);
  g_signal_connect(drag, "drag-end", G_CALLBACK(on_card_drag_end), dctx);
  gtk_widget_add_controller(card, GTK_EVENT_CONTROLLER(drag));

  GtkDropTarget *drop = gtk_drop_target_new(G_TYPE_STRING, GDK_ACTION_MOVE);
  g_signal_connect(drop, "enter", G_CALLBACK(on_card_drop_enter), dctx);
  g_signal_connect(drop, "motion", G_CALLBACK(on_card_drop_enter), dctx);
  g_signal_connect(drop, "leave", G_CALLBACK(on_card_drop_leave), dctx);
  g_signal_connect(drop, "drop", G_CALLBACK(on_card_drop), dctx);
  gtk_widget_add_controller(card, GTK_EVENT_CONTROLLER(drop));
}

static void card_grid_relayout_internal(cardGRID_STATE *state) {
  if (!state || !state->root || !GTK_IS_BOX(state->root) || state->relayouting)
    return;
  state->relayouting = true;

  unsigned eff_cols = card_grid_eff_columns(state);

  gtk_widget_remove_css_class(state->root, "x3d-cols-1");
  gtk_widget_remove_css_class(state->root, "x3d-cols-2");
  gtk_widget_remove_css_class(state->root, "x3d-cols-3");
  gtk_widget_remove_css_class(state->root, "x3d-cols-4");
  const char *col_cls = eff_cols == 1   ? "x3d-cols-1"
                        : eff_cols == 2 ? "x3d-cols-2"
                        : eff_cols == 3 ? "x3d-cols-3"
                                        : "x3d-cols-4";
  gtk_widget_add_css_class(state->root, col_cls);
  int spacing = eff_cols >= 3 ? 10 : 12;
  gtk_box_set_spacing(GTK_BOX(state->root), spacing);

  for (unsigned c = 0; c < 4; c++) {
    GtkWidget *banner = state->col_banners[c];
    if (!banner)
      continue;
    GtkWidget *parent = gtk_widget_get_parent(banner);
    if (parent && GTK_IS_BOX(parent))
      gtk_box_remove(GTK_BOX(parent), banner);
  }

  for (guint i = 0; i < state->entries->len; i++) {
    cardGRID_ENTRY *entry = g_ptr_array_index(state->entries, i);
    if (!entry || !entry->card)
      continue;
    GtkWidget *parent = gtk_widget_get_parent(entry->card);
    if (parent && GTK_IS_BOX(parent))
      gtk_box_remove(GTK_BOX(parent), entry->card);
  }

  for (guint i = 0; i < state->col_boxes->len; i++) {
    GtkWidget *col = g_ptr_array_index(state->col_boxes, i);
    if (col) {
      cardCOL_DROP_CTX *cctx =
          g_object_get_data(G_OBJECT(col), "x3d-col-drop-ctx");
      if (cctx) {
        cctx->state = NULL;
        cctx->zone = NULL;
      }
      if (gtk_widget_get_parent(col) == state->root)
        gtk_box_remove(GTK_BOX(state->root), col);
    }
  }
  g_ptr_array_set_size(state->col_boxes, 0);

  for (unsigned c = 0; c < eff_cols; c++) {
    GtkWidget *col = gtk_box_new(GTK_ORIENTATION_VERTICAL, spacing);
    gtk_widget_set_size_request(col, eff_cols > 1 ? 300 : 280, -1);
    gtk_widget_set_hexpand(col, TRUE);
    gtk_widget_set_vexpand(col, TRUE);
    gtk_widget_set_valign(col, GTK_ALIGN_FILL);
    gtk_box_append(GTK_BOX(state->root), col);
    g_ptr_array_add(state->col_boxes, g_object_ref(col));
  }

  for (unsigned c = 0; c < 4; c++) {
    GtkWidget *banner = state->col_banners[c];
    if (!banner)
      continue;
    unsigned target_col = c < eff_cols ? c : (eff_cols - 1);
    gtk_widget_set_valign(banner, GTK_ALIGN_START);
    GtkWidget *col = g_ptr_array_index(state->col_boxes, target_col);
    gtk_box_append(GTK_BOX(col), banner);
  }

  GtkWidget *expand_target[4] = {NULL, NULL, NULL, NULL};
  if (state->expand_cards) {
    unsigned scan_vis = 0;
    for (guint i = 0; i < state->entries->len; i++) {
      cardGRID_ENTRY *entry = g_ptr_array_index(state->entries, i);
      if (!entry || !entry->card || !gtk_widget_get_visible(entry->card))
        continue;
      unsigned target_col =
          (unsigned)card_grid_visual_col(state, entry, scan_vis);
      scan_vis++;
      if (target_col < 4) {
        if (entry->card == state->priority_expand_card)
          expand_target[target_col] = entry->card;
        else if (expand_target[target_col] != state->priority_expand_card)
          expand_target[target_col] = entry->card;
      }
    }
  }

  unsigned visible_idx = 0;
  for (guint i = 0; i < state->entries->len; i++) {
    cardGRID_ENTRY *entry = g_ptr_array_index(state->entries, i);
    if (!entry || !entry->card)
      continue;
    unsigned target_col = 0;
    bool vis = gtk_widget_get_visible(entry->card) != FALSE;
    if (vis) {
      target_col = (unsigned)card_grid_visual_col(state, entry, visible_idx);
      visible_idx++;
    } else if (state->has_custom_layout && entry->col >= 0) {
      target_col = (unsigned)entry->col < eff_cols ? (unsigned)entry->col
                                                   : (eff_cols - 1);
    }
    bool expand = state->expand_cards && vis && target_col < 4 &&
                  entry->card == expand_target[target_col];
    gtk_widget_set_valign(entry->card,
                          expand ? GTK_ALIGN_FILL : GTK_ALIGN_START);
    gtk_widget_set_vexpand(entry->card, expand ? TRUE : FALSE);
    GtkWidget *col = g_ptr_array_index(state->col_boxes, target_col);
    gtk_box_append(GTK_BOX(col), entry->card);
  }

  /* Append an expanding empty-space drop zone at the bottom of every column */
  for (unsigned c = 0; c < eff_cols; c++) {
    GtkWidget *col = g_ptr_array_index(state->col_boxes, c);
    GtkWidget *zone = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    bool col_expands = state->expand_cards && c < 4 && expand_target[c] != NULL;
    gtk_widget_set_hexpand(zone, TRUE);
    gtk_widget_set_vexpand(zone, col_expands ? FALSE : TRUE);
    gtk_widget_set_valign(zone, col_expands ? GTK_ALIGN_END : GTK_ALIGN_FILL);
    gtk_widget_add_css_class(zone, "x3d-card-drop-zone");

    cardCOL_DROP_CTX *cctx = g_new0(cardCOL_DROP_CTX, 1);
    cctx->state = state;
    cctx->zone = zone;
    cctx->col_index = c;
    g_object_set_data_full(G_OBJECT(col), "x3d-col-drop-ctx", cctx, g_free);

    GtkDropTarget *zdrop = gtk_drop_target_new(G_TYPE_STRING, GDK_ACTION_MOVE);
    g_signal_connect(zdrop, "enter", G_CALLBACK(on_col_drop_enter), cctx);
    g_signal_connect(zdrop, "motion", G_CALLBACK(on_col_drop_enter), cctx);
    g_signal_connect(zdrop, "leave", G_CALLBACK(on_col_drop_leave), cctx);
    g_signal_connect(zdrop, "drop", G_CALLBACK(on_col_drop), cctx);
    gtk_widget_add_controller(zone, GTK_EVENT_CONTROLLER(zdrop));

    GtkDropTarget *cdrop = gtk_drop_target_new(G_TYPE_STRING, GDK_ACTION_MOVE);
    g_signal_connect(cdrop, "enter", G_CALLBACK(on_col_drop_enter), cctx);
    g_signal_connect(cdrop, "motion", G_CALLBACK(on_col_drop_enter), cctx);
    g_signal_connect(cdrop, "leave", G_CALLBACK(on_col_drop_leave), cctx);
    g_signal_connect(cdrop, "drop", G_CALLBACK(on_col_drop), cctx);
    gtk_widget_add_controller(col, GTK_EVENT_CONTROLLER(cdrop));

    gtk_box_append(GTK_BOX(col), zone);
  }

  state->relayouting = false;
}

static void on_card_grid_child_visible(GObject *obj, GParamSpec *pspec,
                                       gpointer userdata) {
  (void)obj;
  (void)pspec;
  card_grid_relayout_internal((cardGRID_STATE *)userdata);
}

static void card_grid_state_free(gpointer userdata) {
  cardGRID_STATE *state = userdata;
  if (!state)
    return;
  for (unsigned c = 0; c < 4; c++) {
    if (state->col_banners[c]) {
      g_signal_handlers_disconnect_by_data(state->col_banners[c], state);
      g_object_unref(state->col_banners[c]);
      state->col_banners[c] = NULL;
    }
  }
  if (state->col_boxes) {
    for (guint i = 0; i < state->col_boxes->len; i++) {
      GtkWidget *col = g_ptr_array_index(state->col_boxes, i);
      if (col) {
        cardCOL_DROP_CTX *cctx =
            g_object_get_data(G_OBJECT(col), "x3d-col-drop-ctx");
        if (cctx) {
          cctx->state = NULL;
          cctx->zone = NULL;
        }
      }
    }
    g_ptr_array_unref(state->col_boxes);
  }
  if (state->entries) {
    for (guint i = 0; i < state->entries->len; i++) {
      cardGRID_ENTRY *entry = g_ptr_array_index(state->entries, i);
      if (entry && entry->card) {
        g_signal_handlers_disconnect_by_data(entry->card, state);
        cardDRAG_CTX *dctx =
            g_object_get_data(G_OBJECT(entry->card), "x3d-dnd-bound");
        if (dctx)
          dctx->state = NULL;
      }
    }
    g_ptr_array_unref(state->entries);
  }
  g_free(state->page_key);
  g_free(state);
}

gtkWIDGET *control_card_grid_new(unsigned columns) {
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
  gtk_box_set_homogeneous(GTK_BOX(box), TRUE);
  gtk_widget_set_hexpand(box, TRUE);
  gtk_widget_set_vexpand(box, TRUE);
  gtk_widget_set_valign(box, GTK_ALIGN_FILL);
  gtk_widget_add_css_class(box, "x3d-card-grid");

  cardGRID_STATE *state = g_new0(cardGRID_STATE, 1);
  state->root = box;
  state->columns = columns < 1 ? 1 : (columns > 4 ? 4 : columns);
  state->reposition_enabled = true;
  state->entries = g_ptr_array_new_with_free_func(card_grid_entry_free);
  state->col_boxes = g_ptr_array_new_with_free_func(g_object_unref);
  g_object_set_data_full(G_OBJECT(box), "x3d-card-grid", state,
                         card_grid_state_free);
  card_grid_sync_cursors(state);
  return (gtkWIDGET *)box;
}

void control_card_grid_append_named(gtkWIDGET *card_grid, gtkWIDGET *card,
                                    const char *card_id) {
  GtkWidget *native_grid = UI_INTERNAL_WIDGET(card_grid);
  GtkWidget *native_card = UI_INTERNAL_WIDGET(card);
  if (!native_grid || !native_card)
    return;
  cardGRID_STATE *state =
      g_object_get_data(G_OBJECT(native_grid), "x3d-card-grid");
  if (!state) {
    widget_append(card_grid, card);
    return;
  }
  (void)card_ensure_id(native_card, card_id, state->entries->len);
  cardGRID_ENTRY *entry = g_new0(cardGRID_ENTRY, 1);
  entry->card = g_object_ref_sink(native_card);
  entry->col = state->has_custom_layout ? card_grid_least_populated_col(state)
                                        : -1;
  g_ptr_array_add(state->entries, entry);
  card_grid_attach_dnd(state, native_card);
  card_set_grab_cursor(native_card, false);
  g_signal_connect(native_card, "notify::visible",
                   G_CALLBACK(on_card_grid_child_visible), state);
  card_grid_relayout_internal(state);
}

void control_card_grid_append(gtkWIDGET *card_grid, gtkWIDGET *card) {
  control_card_grid_append_named(card_grid, card, NULL);
}

void control_card_grid_set_column_banner(gtkWIDGET *card_grid, unsigned column,
                                         gtkWIDGET *banner) {
  GtkWidget *native_grid = UI_INTERNAL_WIDGET(card_grid);
  if (!native_grid || column >= 4)
    return;
  cardGRID_STATE *state =
      g_object_get_data(G_OBJECT(native_grid), "x3d-card-grid");
  if (!state)
    return;
  if (state->col_banners[column]) {
    GtkWidget *old = state->col_banners[column];
    g_signal_handlers_disconnect_by_data(old, state);
    GtkWidget *parent = gtk_widget_get_parent(old);
    if (parent && GTK_IS_BOX(parent))
      gtk_box_remove(GTK_BOX(parent), old);
    g_object_unref(old);
    state->col_banners[column] = NULL;
  }
  GtkWidget *native_banner = UI_INTERNAL_WIDGET(banner);
  if (native_banner) {
    state->col_banners[column] = g_object_ref_sink(native_banner);
    g_signal_connect(native_banner, "notify::visible",
                     G_CALLBACK(on_card_grid_child_visible), state);
  }
  card_grid_relayout_internal(state);
}

void control_card_grid_set_columns(gtkWIDGET *card_grid, unsigned columns) {
  GtkWidget *native_grid = UI_INTERNAL_WIDGET(card_grid);
  if (!native_grid)
    return;
  cardGRID_STATE *state =
      g_object_get_data(G_OBJECT(native_grid), "x3d-card-grid");
  if (!state)
    return;
  unsigned clamped = columns < 1 ? 1 : (columns > 4 ? 4 : columns);
  if (state->columns == clamped)
    return;
  state->columns = clamped;
  card_grid_relayout_internal(state);
}

void control_card_grid_set_reposition(gtkWIDGET *card_grid, bool enabled) {
  GtkWidget *native_grid = UI_INTERNAL_WIDGET(card_grid);
  if (!native_grid)
    return;
  cardGRID_STATE *state =
      g_object_get_data(G_OBJECT(native_grid), "x3d-card-grid");
  if (!state)
    return;
  state->reposition_enabled = enabled;
  card_grid_sync_cursors(state);
}

void control_card_grid_set_order(gtkWIDGET *card_grid, const char *order_csv) {
  GtkWidget *native_grid = UI_INTERNAL_WIDGET(card_grid);
  if (!native_grid || !order_csv || !order_csv[0])
    return;
  cardGRID_STATE *state =
      g_object_get_data(G_OBJECT(native_grid), "x3d-card-grid");
  if (!state || state->entries->len == 0)
    return;

  char *copy = g_strdup(order_csv);
  if (!copy)
    return;

  if (strchr(copy, '|') != NULL) {
    /* Column-aware layout: col0_a,col0_b|col1_c|col2_d */
    guint insert_at = 0;
    int col = 0;
    char *col_cursor = copy;
    while (col_cursor && col < 4) {
      char *seg = col_cursor;
      char *pipe = strchr(col_cursor, '|');
      if (pipe) {
        *pipe = '\0';
        col_cursor = pipe + 1;
      } else {
        col_cursor = NULL;
      }
      char *tok_cursor = seg;
      while (tok_cursor && *tok_cursor && insert_at < state->entries->len) {
        char *tok = tok_cursor;
        char *comma = strchr(tok_cursor, ',');
        if (comma) {
          *comma = '\0';
          tok_cursor = comma + 1;
        } else {
          tok_cursor = NULL;
        }
        if (!tok[0])
          continue;
        for (guint i = insert_at; i < state->entries->len; i++) {
          cardGRID_ENTRY *e = g_ptr_array_index(state->entries, i);
          const char *cid = (e && e->card)
                                ? g_object_get_data(G_OBJECT(e->card),
                                                    "x3d-card-id")
                                : NULL;
          if (cid && strcmp(cid, tok) == 0) {
            e->col = col;
            if (i != insert_at) {
              for (guint j = i; j > insert_at; j--)
                state->entries->pdata[j] = state->entries->pdata[j - 1];
              state->entries->pdata[insert_at] = e;
            }
            insert_at++;
            break;
          }
        }
      }
      col++;
    }
    state->has_custom_layout = true;
    /* Assign any new/unsaved cards to the least-populated column */
    for (guint i = insert_at; i < state->entries->len; i++) {
      cardGRID_ENTRY *e = g_ptr_array_index(state->entries, i);
      if (e && e->col < 0)
        e->col = card_grid_least_populated_col(state);
    }
  } else {
    /* Legacy flat comma-separated order */
    guint insert_at = 0;
    char *cursor = copy;
    while (cursor && *cursor && insert_at < state->entries->len) {
      char *tok = cursor;
      char *comma = strchr(cursor, ',');
      if (comma) {
        *comma = '\0';
        cursor = comma + 1;
      } else {
        cursor = NULL;
      }
      if (!tok[0])
        continue;
      for (guint i = insert_at; i < state->entries->len; i++) {
        cardGRID_ENTRY *e = g_ptr_array_index(state->entries, i);
        const char *cid = (e && e->card)
                              ? g_object_get_data(G_OBJECT(e->card),
                                                  "x3d-card-id")
                              : NULL;
        if (cid && strcmp(cid, tok) == 0) {
          if (i != insert_at) {
            for (guint j = i; j > insert_at; j--)
              state->entries->pdata[j] = state->entries->pdata[j - 1];
            state->entries->pdata[insert_at] = e;
          }
          insert_at++;
          break;
        }
      }
    }
    state->has_custom_layout = false;
    for (guint i = 0; i < state->entries->len; i++) {
      cardGRID_ENTRY *e = g_ptr_array_index(state->entries, i);
      if (e)
        e->col = -1;
    }
  }
  g_free(copy);
  card_grid_relayout_internal(state);
}

bool control_card_grid_get_order(const gtkWIDGET *card_grid, char *out,
                                 size_t out_size) {
  GtkWidget *native_grid = UI_INTERNAL_WIDGET(card_grid);
  if (!native_grid)
    return false;
  cardGRID_STATE *state =
      g_object_get_data(G_OBJECT(native_grid), "x3d-card-grid");
  return card_grid_serialize_order(state, out, out_size);
}

bool control_card_grid_move(gtkWIDGET *card_grid, const char *src_id,
                            const char *dst_id) {
  GtkWidget *native_grid = UI_INTERNAL_WIDGET(card_grid);
  if (!native_grid || !src_id || !dst_id)
    return false;
  cardGRID_STATE *state =
      g_object_get_data(G_OBJECT(native_grid), "x3d-card-grid");
  if (!state || !state->reposition_enabled)
    return false;
  guint src_idx = G_MAXUINT;
  guint dst_idx = G_MAXUINT;
  for (guint i = 0; i < state->entries->len; i++) {
    cardGRID_ENTRY *e = g_ptr_array_index(state->entries, i);
    const char *cid = (e && e->card)
                          ? g_object_get_data(G_OBJECT(e->card), "x3d-card-id")
                          : NULL;
    if (cid && strcmp(cid, src_id) == 0)
      src_idx = i;
    if (cid && strcmp(cid, dst_id) == 0)
      dst_idx = i;
  }
  if (src_idx == G_MAXUINT || dst_idx == G_MAXUINT || src_idx == dst_idx)
    return false;
  return card_grid_move_relative(state, src_idx, dst_idx, false);
}

bool control_card_grid_move_to_column(gtkWIDGET *card_grid, const char *src_id,
                                      unsigned column) {
  GtkWidget *native_grid = UI_INTERNAL_WIDGET(card_grid);
  if (!native_grid || !src_id)
    return false;
  cardGRID_STATE *state =
      g_object_get_data(G_OBJECT(native_grid), "x3d-card-grid");
  if (!state || !state->reposition_enabled)
    return false;
  guint src_idx = G_MAXUINT;
  for (guint i = 0; i < state->entries->len; i++) {
    cardGRID_ENTRY *e = g_ptr_array_index(state->entries, i);
    const char *cid = (e && e->card)
                          ? g_object_get_data(G_OBJECT(e->card), "x3d-card-id")
                          : NULL;
    if (cid && strcmp(cid, src_id) == 0) {
      src_idx = i;
      break;
    }
  }
  if (src_idx == G_MAXUINT)
    return false;
  return card_grid_move_to_col_index(state, src_idx, column);
}

void control_card_grid_connect_reordered(gtkWIDGET *card_grid,
                                         const char *page_key,
                                         cardORDER_CALLBACK callback,
                                         void *userdata) {
  GtkWidget *native_grid = UI_INTERNAL_WIDGET(card_grid);
  if (!native_grid)
    return;
  cardGRID_STATE *state =
      g_object_get_data(G_OBJECT(native_grid), "x3d-card-grid");
  if (!state)
    return;
  g_clear_pointer(&state->page_key, g_free);
  state->page_key = (page_key && page_key[0]) ? g_strdup(page_key) : NULL;
  state->on_reordered = callback;
  state->reordered_userdata = userdata;
}

void control_card_grid_relayout(gtkWIDGET *card_grid) {
  GtkWidget *native_grid = UI_INTERNAL_WIDGET(card_grid);
  if (!native_grid)
    return;
  cardGRID_STATE *state =
      g_object_get_data(G_OBJECT(native_grid), "x3d-card-grid");
  if (state)
    card_grid_relayout_internal(state);
}

void control_card_grid_set_expand_cards(gtkWIDGET *card_grid, bool expand,
                                        gtkWIDGET *priority_card) {
  GtkWidget *native_grid = UI_INTERNAL_WIDGET(card_grid);
  if (!native_grid)
    return;
  cardGRID_STATE *state =
      g_object_get_data(G_OBJECT(native_grid), "x3d-card-grid");
  if (!state)
    return;
  GtkWidget *prio = UI_INTERNAL_WIDGET(priority_card);
  if (state->expand_cards == expand && state->priority_expand_card == prio)
    return;
  state->expand_cards = expand;
  state->priority_expand_card = prio;
  card_grid_relayout_internal(state);
}

gtkWIDGET *control_box_new(bool vertical, unsigned spacing) {
  GtkWidget *box =
      gtk_box_new(vertical ? GTK_ORIENTATION_VERTICAL
                           : GTK_ORIENTATION_HORIZONTAL,
                  (int)spacing);
  gtk_widget_set_hexpand(box, true);
  return (gtkWIDGET *)box;
}

gtkWIDGET *control_label_new(const char *text) {
  GtkWidget *label = gtk_label_new(text ? text : "");
  gtk_label_set_wrap(GTK_LABEL(label), true);
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  return (gtkWIDGET *)label;
}

void control_label_set_text(gtkWIDGET *label, const char *text) {
  if (label && GTK_IS_LABEL(label))
    gtk_label_set_text(GTK_LABEL(label), text ? text : "");
}

void control_label_set_kv_rows(gtkWIDGET *label, const controlKV_ROW *rows,
                               size_t count, unsigned indent_spaces,
                               unsigned key_column_width) {
  if (!label || !GTK_IS_LABEL(label))
    return;
  if (!rows || count == 0) {
    gtk_label_set_text(GTK_LABEL(label), "");
    return;
  }
  GString *markup = g_string_new("<span font_family=\"monospace\">");
  for (size_t i = 0; i < count; i++) {
    const char *key = rows[i].key ? rows[i].key : "";
    const char *value = rows[i].value ? rows[i].value : "";
    for (unsigned s = 0; s < indent_spaces; s++)
      g_string_append_c(markup, ' ');
    gchar *esc_key = g_markup_escape_text(key, -1);
    gchar *esc_val = g_markup_escape_text(value, -1);
    g_string_append_printf(markup, "<b>%s:</b>", esc_key);
    size_t key_len = strlen(key) + 1;
    unsigned pad =
        key_column_width > key_len ? (unsigned)(key_column_width - key_len) : 1;
    for (unsigned s = 0; s < pad; s++)
      g_string_append_c(markup, ' ');
    g_string_append(markup, esc_val);
    if (i + 1 < count)
      g_string_append_c(markup, '\n');
    g_free(esc_key);
    g_free(esc_val);
  }
  g_string_append(markup, "</span>");
  gtk_label_set_wrap(GTK_LABEL(label), true);
  gtk_label_set_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
  gtk_widget_set_hexpand(GTK_WIDGET(label), true);
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  gtk_label_set_yalign(GTK_LABEL(label), 0.0f);
  gtk_label_set_markup(GTK_LABEL(label), markup->str);
  g_string_free(markup, TRUE);
}

void control_label_set_kv_inline(gtkWIDGET *label, const char *key,
                                 const char *value) {
  if (!label || !GTK_IS_LABEL(label))
    return;
  gchar *markup = g_markup_printf_escaped(
      "<span font_family=\"monospace\"><b>%s:</b> %s</span>", key ? key : "",
      value ? value : "");
  gtk_label_set_wrap(GTK_LABEL(label), false);
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  gtk_label_set_markup(GTK_LABEL(label), markup);
  g_free(markup);
}

void control_label_set_ellipsize(gtkWIDGET *label, bool enabled) {
  if (!label || !GTK_IS_LABEL(label))
    return;
  gtk_label_set_ellipsize(GTK_LABEL(label),
                          enabled ? PANGO_ELLIPSIZE_END : PANGO_ELLIPSIZE_NONE);
  if (enabled)
    gtk_label_set_wrap(GTK_LABEL(label), false);
}

void control_label_set_selectable(gtkWIDGET *label, bool selectable) {
  if (!label || !GTK_IS_LABEL(label))
    return;
  gtk_label_set_selectable(GTK_LABEL(label), selectable);
}

void control_grid_pack_columns(gtkWIDGET *grid, gtkWIDGET *const *items,
                               size_t item_count, unsigned cols) {
  if (!grid || !GTK_IS_GRID(grid))
    return;
  GtkWidget *native = UI_INTERNAL_WIDGET(grid);
  GtkWidget *child = gtk_widget_get_first_child(native);
  while (child) {
    GtkWidget *next = gtk_widget_get_next_sibling(child);
    gtk_grid_remove(GTK_GRID(native), child);
    child = next;
  }
  if (!items || item_count == 0)
    return;
  if (cols < 1)
    cols = 1;
  if (cols > 3)
    cols = 3;
  gtk_grid_set_column_homogeneous(GTK_GRID(native), TRUE);

  for (size_t index = 0; index < item_count; index++) {
    if (!items[index])
      continue;
    GtkWidget *item = UI_INTERNAL_WIDGET(items[index]);
    gtk_widget_set_hexpand(item, TRUE);
    gtk_grid_attach(GTK_GRID(native), item, (int)(index % cols),
                    (int)(index / cols), 1, 1);
  }
  if (item_count < cols) {
    for (unsigned c = (unsigned)item_count; c < cols; c++) {
      GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
      gtk_widget_set_hexpand(spacer, TRUE);
      gtk_grid_attach(GTK_GRID(native), spacer, (int)c, 0, 1, 1);
    }
  }
}

void control_grid_pack_centered(gtkWIDGET *grid, gtkWIDGET *const *items,
                           size_t item_count) {
  control_grid_pack_columns(grid, items, item_count, 3);
}

struct _currentWIDGET {
  gtkBOX parent_instance;
  GtkWidget *header_box;
  GtkWidget *title_label;
  GtkWidget *body_box;
  bool clickable;
};

enum { CURRENT_SIGNAL_ACTIVATED, CURRENT_SIGNAL_COUNT };
static guint current_signals[CURRENT_SIGNAL_COUNT];

G_DEFINE_TYPE(currentWIDGET, card_current, GTK_TYPE_BOX)

static void on_current_clicked(GtkGestureClick *gesture, int press_count,
                               double x, double y, gpointer userdata) {
  (void)gesture;
  (void)press_count;
  currentWIDGET *self = UI_CURRENT_WIDGET(userdata);
  if (!self->clickable)
    return;
  GtkWidget *picked =
      gtk_widget_pick(GTK_WIDGET(self), x, y, GTK_PICK_DEFAULT);
  while (picked && picked != GTK_WIDGET(self)) {
    if (GTK_IS_BUTTON(picked) || GTK_IS_DROP_DOWN(picked))
      return;
    picked = gtk_widget_get_parent(picked);
  }
  g_signal_emit(self, current_signals[CURRENT_SIGNAL_ACTIVATED], 0);
}

static gboolean on_current_key_pressed(GtkEventControllerKey *controller,
                                       guint keyval, guint keycode,
                                       GdkModifierType state,
                                       gpointer userdata) {
  (void)controller;
  (void)keycode;
  (void)state;
  currentWIDGET *self = UI_CURRENT_WIDGET(userdata);
  if (!self->clickable)
    return false;
  if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter ||
      keyval == GDK_KEY_space) {
    g_signal_emit(self, current_signals[CURRENT_SIGNAL_ACTIVATED], 0);
    return true;
  }
  return false;
}

static void card_current_class_init(currentWIDGETClass *klass) {
  current_signals[CURRENT_SIGNAL_ACTIVATED] =
      g_signal_new("activated", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void card_current_init(currentWIDGET *self) {
  gtk_orientable_set_orientation(GTK_ORIENTABLE(self),
                                 GTK_ORIENTATION_VERTICAL);
  gtk_box_set_spacing(GTK_BOX(self), 8);
  gtk_widget_set_hexpand(GTK_WIDGET(self), TRUE);
  gtk_widget_add_css_class(GTK_WIDGET(self), "current-widget");

  self->header_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  self->title_label = gtk_label_new("");
  gtk_widget_add_css_class(self->title_label, "x3d-widget-title");
  gtk_label_set_xalign(GTK_LABEL(self->title_label), 0.0f);
  gtk_label_set_ellipsize(GTK_LABEL(self->title_label), PANGO_ELLIPSIZE_END);
  gtk_widget_set_hexpand(self->title_label, TRUE);
  gtk_box_append(GTK_BOX(self->header_box), self->title_label);
  GtkWidget *grip = gtk_label_new("⋮⋮");
  gtk_widget_add_css_class(grip, "x3d-drag-grip");
  gtk_widget_set_tooltip_text(grip, "Drag to reposition card");
  gtk_box_append(GTK_BOX(self->header_box), grip);
  g_object_set_data(G_OBJECT(self), "x3d-title-label", self->title_label);
  g_object_set_data(G_OBJECT(self), "x3d-drag-handle", self->header_box);
  gtk_box_append(GTK_BOX(self), self->header_box);

  self->body_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_hexpand(self->body_box, TRUE);
  gtk_box_append(GTK_BOX(self), self->body_box);
}

gtkWIDGET *card_current_new(const char *title, bool clickable) {
  currentWIDGET *self = g_object_new(UI_TYPE_CURRENT_WIDGET, NULL);
  if (title && title[0])
    gtk_label_set_text(GTK_LABEL(self->title_label), title);
  else
    gtk_widget_set_visible(self->header_box, false);
  self->clickable = clickable;
  if (clickable) {
    gtk_widget_add_css_class(GTK_WIDGET(self), "clickable");
    gtk_widget_set_focusable(GTK_WIDGET(self), true);
    gtk_widget_set_cursor_from_name(GTK_WIDGET(self), "pointer");
    GtkGesture *click = gtk_gesture_click_new();
    g_signal_connect(click, "released", G_CALLBACK(on_current_clicked), self);
    gtk_widget_add_controller(GTK_WIDGET(self), GTK_EVENT_CONTROLLER(click));

    GtkEventController *keyboard = gtk_event_controller_key_new();
    g_signal_connect(keyboard, "key-pressed",
                     G_CALLBACK(on_current_key_pressed), self);
    gtk_widget_add_controller(GTK_WIDGET(self), keyboard);
  }
  // cppcheck-suppress memleak
  return (gtkWIDGET *)self;
}

gtkWIDGET *card_current_body(gtkWIDGET *widget) {
  currentWIDGET *self =
      card_current_is_native(widget) ? UI_CURRENT_WIDGET(widget) : NULL;
  return self ? (gtkWIDGET *)self->body_box : NULL;
}

void card_current_add_header_suffix(gtkWIDGET *widget, gtkWIDGET *suffix) {
  currentWIDGET *self =
      card_current_is_native(widget) ? UI_CURRENT_WIDGET(widget) : NULL;
  if (!self || !suffix)
    return;
  gtk_widget_set_visible(self->header_box, true);
  gtk_box_append(GTK_BOX(self->header_box), UI_INTERNAL_WIDGET(suffix));
}

static void free_callback_context(gpointer userdata, GClosure *closure) {
  (void)closure;
  g_free(userdata);
}

static void on_widget_callback(gtkWIDGET *widget, gpointer userdata) {
  widgetCALLBACK_CONTEXT *context = userdata;
  if (context && context->callback)
    context->callback(widget, context->userdata);
}

void card_current_connect_activated(gtkWIDGET *widget,
                                         widgetCALLBACK callback,
                                         void *userdata) {
  if (!card_current_is_native(widget) || !callback)
    return;
  widgetCALLBACK_CONTEXT *context = g_new(widgetCALLBACK_CONTEXT, 1);
  context->callback = callback;
  context->userdata = userdata;
  g_signal_connect_data(widget, "activated", G_CALLBACK(on_widget_callback),
                        context, free_callback_context, 0);
}

static void on_current_hover_enter(GtkEventControllerMotion *controller,
                                   double x, double y, gpointer userdata) {
  (void)controller;
  (void)x;
  (void)y;
  GtkRevealer *rev = GTK_REVEALER(userdata);
  if (rev)
    gtk_revealer_set_reveal_child(rev, TRUE);
}

static void on_current_hover_leave(GtkEventControllerMotion *controller,
                                   gpointer userdata) {
  (void)controller;
  GtkRevealer *rev = GTK_REVEALER(userdata);
  if (rev)
    gtk_revealer_set_reveal_child(rev, FALSE);
}

void card_current_set_hover_hint(gtkWIDGET *widget, const char *hint) {
  if (!card_current_is_native(widget) || !hint || !hint[0])
    return;
  currentWIDGET *self = UI_CURRENT_WIDGET(widget);
  GtkWidget *rev = gtk_revealer_new();
  gtk_revealer_set_transition_type(GTK_REVEALER(rev),
                                   GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
  gtk_revealer_set_transition_duration(GTK_REVEALER(rev), 140);
  gtk_revealer_set_reveal_child(GTK_REVEALER(rev), FALSE);

  GtkWidget *lbl = gtk_label_new(hint);
  gtk_widget_add_css_class(lbl, "x3d-subtitle");
  gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
  gtk_widget_set_margin_top(lbl, 4);
  gtk_widget_set_margin_start(lbl, 8);
  gtk_revealer_set_child(GTK_REVEALER(rev), lbl);
  gtk_box_append(GTK_BOX(self->body_box), rev);

  GtkEventController *motion = gtk_event_controller_motion_new();
  g_signal_connect(motion, "enter", G_CALLBACK(on_current_hover_enter), rev);
  g_signal_connect(motion, "leave", G_CALLBACK(on_current_hover_leave), rev);
  gtk_widget_add_controller(GTK_WIDGET(self), motion);
}

struct _stagedWIDGET {
  gtkBOX parent_instance;
  GtkWidget *header_box;
  GtkWidget *title_label;
  GtkWidget *body_box;
  GtkWidget *grid;
  GtkWidget *action_box;
  GtkWidget *footer_box;
  GtkWidget *left_actions;
  GtkWidget *cta_box;
  GtkWidget *button_default;
  GtkWidget *button_cancel;
  GtkWidget *button_apply;
  GtkWidget *button_close;
  bool dirty;
  bool syncing;
  bool standalone;
};

enum {
  STAGED_PROPERTY_0,
  STAGED_PROPERTY_DIRTY,
  STAGED_PROPERTY_STANDALONE,
  STAGED_PROPERTY_COUNT
};
static GParamSpec *staged_properties[STAGED_PROPERTY_COUNT];

enum {
  STAGED_SIGNAL_DEFAULT,
  STAGED_SIGNAL_CANCEL,
  STAGED_SIGNAL_APPLY,
  STAGED_SIGNAL_CLOSE,
  STAGED_SIGNAL_COUNT
};
static guint staged_signals[STAGED_SIGNAL_COUNT];

G_DEFINE_TYPE(stagedWIDGET, staged, GTK_TYPE_BOX)

static void staged_sync_footer(stagedWIDGET *self) {
  if (!self || !self->footer_box)
    return;
  bool show_left = gtk_widget_get_visible(self->left_actions);
  bool show_footer = self->standalone || show_left;
  gtk_widget_set_visible(self->footer_box, show_footer);
  gtk_widget_set_visible(self->button_default, self->standalone);
  gtk_widget_set_visible(self->button_cancel, self->standalone);
  gtk_widget_set_visible(self->button_apply, self->standalone);
  gtk_widget_set_visible(self->button_close, self->standalone);
}

static gboolean reset_apply_label(gpointer userdata) {
  GtkButton *button = GTK_BUTTON(userdata);
  gtk_button_set_label(button, "Apply");
  g_object_unref(button);
  return G_SOURCE_REMOVE;
}

static void on_staged_default_clicked(GtkButton *button, gpointer userdata) {
  (void)button;
  staged_default((gtkWIDGET *)userdata);
}

static void on_staged_cancel_clicked(GtkButton *button, gpointer userdata) {
  (void)button;
  staged_cancel((gtkWIDGET *)userdata);
}

static void on_staged_apply_clicked(GtkButton *button, gpointer userdata) {
  (void)button;
  (void)staged_apply((gtkWIDGET *)userdata);
}

static gboolean accumulate_apply(GSignalInvocationHint *hint,
                                 GValue *return_value,
                                 const GValue *handler_value,
                                 gpointer userdata) {
  (void)hint;
  (void)userdata;
  bool ok = g_value_get_boolean(handler_value);
  g_value_set_boolean(return_value, ok);
  return ok;
}

static void on_staged_close_clicked(GtkButton *button, gpointer userdata) {
  (void)button;
  stagedWIDGET *self = UI_STAGED_WIDGET(userdata);
  staged_cancel((gtkWIDGET *)self);
  g_signal_emit(self, staged_signals[STAGED_SIGNAL_CLOSE], 0);
}

static void staged_get_property(GObject *object, guint property_id,
                                   GValue *value, GParamSpec *spec) {
  stagedWIDGET *self = UI_STAGED_WIDGET(object);
  if (property_id == STAGED_PROPERTY_DIRTY)
    g_value_set_boolean(value, self->dirty);
  else if (property_id == STAGED_PROPERTY_STANDALONE)
    g_value_set_boolean(value, self->standalone);
  else
    G_OBJECT_WARN_INVALID_PROPERTY_ID(object, property_id, spec);
}

static void staged_set_property(GObject *object, guint property_id,
                                   const GValue *value, GParamSpec *spec) {
  stagedWIDGET *self = UI_STAGED_WIDGET(object);
  if (property_id == STAGED_PROPERTY_DIRTY) {
    staged_set_dirty((gtkWIDGET *)self, g_value_get_boolean(value));
  } else if (property_id == STAGED_PROPERTY_STANDALONE) {
    self->standalone = g_value_get_boolean(value);
    staged_sync_footer(self);
  } else {
    G_OBJECT_WARN_INVALID_PROPERTY_ID(object, property_id, spec);
  }
}

static void staged_class_init(stagedWIDGETClass *klass) {
  GObjectClass *object_class = G_OBJECT_CLASS(klass);
  object_class->get_property = staged_get_property;
  object_class->set_property = staged_set_property;
  staged_properties[STAGED_PROPERTY_DIRTY] =
      g_param_spec_boolean("dirty", "Dirty", "Widget has unapplied edits",
                           FALSE, G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY);
  staged_properties[STAGED_PROPERTY_STANDALONE] =
      g_param_spec_boolean("standalone", "Standalone",
                           "Widget is presented as a standalone view", FALSE,
                           G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY);
  g_object_class_install_properties(object_class, STAGED_PROPERTY_COUNT,
                                    staged_properties);

  staged_signals[STAGED_SIGNAL_DEFAULT] =
      g_signal_new("default", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 0);
  staged_signals[STAGED_SIGNAL_CANCEL] =
      g_signal_new("cancel", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 0);
  staged_signals[STAGED_SIGNAL_APPLY] =
      g_signal_new("apply", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   accumulate_apply, NULL, NULL, G_TYPE_BOOLEAN, 0);
  staged_signals[STAGED_SIGNAL_CLOSE] =
      g_signal_new("close", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void staged_init(stagedWIDGET *self) {
  gtk_orientable_set_orientation(GTK_ORIENTABLE(self),
                                 GTK_ORIENTATION_VERTICAL);
  gtk_box_set_spacing(GTK_BOX(self), 12);
  gtk_widget_set_hexpand(GTK_WIDGET(self), TRUE);
  gtk_widget_add_css_class(GTK_WIDGET(self), "staged-widget");

  self->header_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  self->title_label = gtk_label_new("");
  gtk_widget_add_css_class(self->title_label, "x3d-widget-title");
  gtk_label_set_xalign(GTK_LABEL(self->title_label), 0.0f);
  gtk_label_set_ellipsize(GTK_LABEL(self->title_label), PANGO_ELLIPSIZE_END);
  gtk_widget_set_hexpand(self->title_label, TRUE);
  gtk_box_append(GTK_BOX(self->header_box), self->title_label);
  GtkWidget *grip = gtk_label_new("⋮⋮");
  gtk_widget_add_css_class(grip, "x3d-drag-grip");
  gtk_widget_set_tooltip_text(grip, "Drag to reposition card");
  gtk_box_append(GTK_BOX(self->header_box), grip);
  g_object_set_data(G_OBJECT(self), "x3d-title-label", self->title_label);
  g_object_set_data(G_OBJECT(self), "x3d-drag-handle", self->header_box);
  gtk_box_append(GTK_BOX(self), self->header_box);

  self->body_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  gtk_widget_set_hexpand(self->body_box, TRUE);
  gtk_box_append(GTK_BOX(self), self->body_box);

  self->grid = GTK_WIDGET(control_grid_new());
  gtk_widget_set_visible(self->grid, false);
  gtk_box_append(GTK_BOX(self), self->grid);

  self->action_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_widget_add_css_class(self->action_box, "x3d-action-bar");
  gtk_widget_set_hexpand(self->action_box, TRUE);
  gtk_widget_set_visible(self->action_box, false);
  gtk_box_append(GTK_BOX(self), self->action_box);

  self->footer_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_widget_set_margin_top(self->footer_box, 6);
  gtk_widget_set_hexpand(self->footer_box, TRUE);
  self->left_actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_halign(self->left_actions, GTK_ALIGN_START);
  gtk_widget_set_visible(self->left_actions, false);
  gtk_box_append(GTK_BOX(self->footer_box), self->left_actions);

  GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_widget_set_hexpand(spacer, TRUE);
  gtk_box_append(GTK_BOX(self->footer_box), spacer);

  self->cta_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_halign(self->cta_box, GTK_ALIGN_END);
  gtk_widget_add_css_class(self->cta_box, "x3d-cta-bar");
  self->button_default = gtk_button_new_with_label("Default");
  self->button_cancel = gtk_button_new_with_label("Cancel");
  self->button_apply = gtk_button_new_with_label("Apply");
  self->button_close = gtk_button_new_with_label("Close");
  gtk_widget_add_css_class(self->button_default, "x3d-cta-btn");
  gtk_widget_add_css_class(self->button_cancel, "x3d-cta-btn");
  gtk_widget_add_css_class(self->button_apply, "x3d-primary");
  gtk_widget_add_css_class(self->button_close, "x3d-cta-btn");
  gtk_widget_set_sensitive(self->button_cancel, false);
  gtk_widget_set_sensitive(self->button_apply, false);
  gtk_widget_set_visible(self->button_default, false);
  gtk_widget_set_visible(self->button_cancel, false);
  gtk_widget_set_visible(self->button_apply, false);
  gtk_widget_set_visible(self->button_close, false);
  gtk_widget_set_visible(self->footer_box, false);

  g_signal_connect(self->button_default, "clicked",
                   G_CALLBACK(on_staged_default_clicked), self);
  g_signal_connect(self->button_cancel, "clicked",
                   G_CALLBACK(on_staged_cancel_clicked), self);
  g_signal_connect(self->button_apply, "clicked",
                   G_CALLBACK(on_staged_apply_clicked), self);
  g_signal_connect(self->button_close, "clicked",
                   G_CALLBACK(on_staged_close_clicked), self);
  gtk_box_append(GTK_BOX(self->cta_box), self->button_default);
  gtk_box_append(GTK_BOX(self->cta_box), self->button_cancel);
  gtk_box_append(GTK_BOX(self->cta_box), self->button_apply);
  gtk_box_append(GTK_BOX(self->cta_box), self->button_close);
  gtk_box_append(GTK_BOX(self->footer_box), self->cta_box);
  gtk_box_append(GTK_BOX(self), self->footer_box);
}

gtkWIDGET *staged_new(const char *title, bool standalone) {
  stagedWIDGET *self =
      g_object_new(UI_TYPE_STAGED_WIDGET, "standalone", standalone, NULL);
  if (title && title[0])
    gtk_label_set_text(GTK_LABEL(self->title_label), title);
  else
    gtk_widget_set_visible(self->header_box, false);
  return (gtkWIDGET *)self;
}

gtkWIDGET *staged_body(gtkWIDGET *widget) {
  stagedWIDGET *self = staged_native(widget);
  return self ? (gtkWIDGET *)self->body_box : NULL;
}

void staged_add_header_suffix(gtkWIDGET *widget, gtkWIDGET *suffix) {
  stagedWIDGET *self = staged_native(widget);
  if (!self || !suffix)
    return;
  gtk_widget_set_visible(self->header_box, true);
  gtk_box_append(GTK_BOX(self->header_box), UI_INTERNAL_WIDGET(suffix));
}

void staged_add_left_action(gtkWIDGET *widget, gtkWIDGET *action) {
  stagedWIDGET *self = staged_native(widget);
  if (!self || !action)
    return;
  gtk_widget_set_visible(self->left_actions, true);
  gtk_box_append(GTK_BOX(self->left_actions), UI_INTERNAL_WIDGET(action));
  staged_sync_footer(self);
}

static void label_prevent_word_break(GtkLabel *label);

static void populate_action_box(GtkWidget *box, GtkWidget *grid,
                                gtkWIDGET *const *items, size_t item_count) {
  if (!box || !GTK_IS_BOX(box))
    return;
  GtkWidget *child = gtk_widget_get_first_child(box);
  while (child) {
    GtkWidget *next = gtk_widget_get_next_sibling(child);
    gtk_box_remove(GTK_BOX(box), child);
    child = next;
  }
  gtk_box_set_homogeneous(GTK_BOX(box), FALSE);
  if (item_count > 0) {
    GtkWidget *agrid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(agrid), 10);
    gtk_grid_set_row_spacing(GTK_GRID(agrid), 10);
    gtk_grid_set_column_homogeneous(GTK_GRID(agrid), TRUE);
    gtk_widget_set_hexpand(agrid, TRUE);
    for (size_t i = 0; i < item_count; i++) {
      if (!items || !items[i])
        continue;
      GtkWidget *btn = UI_INTERNAL_WIDGET(items[i]);
      gtk_widget_set_hexpand(btn, TRUE);
      GtkWidget *lbl = g_object_get_data(G_OBJECT(btn), "x3d-btn-label");
      if (lbl && GTK_IS_LABEL(lbl)) {
        gtk_label_set_single_line_mode(GTK_LABEL(lbl), FALSE);
        label_prevent_word_break(GTK_LABEL(lbl));
        gtk_label_set_justify(GTK_LABEL(lbl), GTK_JUSTIFY_CENTER);
      }
      gtk_grid_attach(GTK_GRID(agrid), btn, (int)(i % 3), (int)(i / 3), 1, 1);
    }
    if (item_count < 3) {
      for (unsigned c = (unsigned)item_count; c < 3; c++) {
        GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_set_hexpand(spacer, TRUE);
        gtk_grid_attach(GTK_GRID(agrid), spacer, (int)c, 0, 1, 1);
      }
    }
    gtk_box_append(GTK_BOX(box), agrid);
  }
  if (grid && gtk_widget_get_visible(grid))
    gtk_widget_add_css_class(box, "x3d-action-bar-divided");
  else
    gtk_widget_remove_css_class(box, "x3d-action-bar-divided");
  gtk_widget_set_visible(box, item_count > 0);
}

void staged_set_grid_items(gtkWIDGET *widget,
                                     gtkWIDGET *const *items,
                                     size_t item_count) {
  stagedWIDGET *self = staged_native(widget);
  if (!self)
    return;
  control_grid_pack_centered((gtkWIDGET *)self->grid, items, item_count);
  gtk_widget_set_visible(self->grid, item_count > 0);
  if (gtk_widget_get_visible(self->action_box)) {
    if (item_count > 0)
      gtk_widget_add_css_class(self->action_box, "x3d-action-bar-divided");
    else
      gtk_widget_remove_css_class(self->action_box, "x3d-action-bar-divided");
  }
}

void staged_set_action_bar(gtkWIDGET *widget,
                                     gtkWIDGET *const *items,
                                     size_t item_count) {
  stagedWIDGET *self = staged_native(widget);
  if (!self)
    return;
  populate_action_box(self->action_box, self->grid, items, item_count);
}

void staged_set_action_bar_visible(gtkWIDGET *widget, bool visible) {
  stagedWIDGET *self = staged_native(widget);
  if (!self || !self->action_box)
    return;
  gtk_widget_set_visible(self->action_box, visible);
}

static void mark_staged_dirty(stagedWIDGET *self) {
  if (self && !self->syncing)
    staged_set_dirty((gtkWIDGET *)self, true);
}

static void on_watched_notify(GObject *object, GParamSpec *spec,
                              gpointer userdata) {
  (void)object;
  (void)spec;
  mark_staged_dirty(UI_STAGED_WIDGET(userdata));
}

static void on_watched_simple(GtkWidget *widget, gpointer userdata) {
  (void)widget;
  mark_staged_dirty(UI_STAGED_WIDGET(userdata));
}

void staged_watch_control(gtkWIDGET *widget, gtkWIDGET *control) {
  stagedWIDGET *self = staged_native(widget);
  GtkWidget *native = UI_INTERNAL_WIDGET(control);
  if (!self || !native)
    return;
  sliderSTATE *slider_root =
      g_object_get_data(G_OBJECT(native), "ui-slider");
  if (slider_root) {
    g_signal_connect_object(slider_root->range, "value-changed",
                            G_CALLBACK(on_watched_simple), self, 0);
    g_signal_connect_object(G_OBJECT(slider_root->entry), "changed",
                            G_CALLBACK(on_watched_simple), self, 0);
    return;
  }
  if (GTK_IS_TOGGLE_BUTTON(native)) {
    g_signal_connect_object(native, "toggled",
                            G_CALLBACK(on_watched_simple), self, 0);
  } else if (GTK_IS_DROP_DOWN(native)) {
    g_signal_connect_object(native, "notify::selected",
                            G_CALLBACK(on_watched_notify), self, 0);
  } else if (GTK_IS_SPIN_BUTTON(native) || GTK_IS_RANGE(native)) {
    g_signal_connect_object(native, "value-changed",
                            G_CALLBACK(on_watched_simple), self, 0);
    if (GTK_IS_RANGE(native)) {
      sliderSTATE *slider = control_slider_from_native_range(GTK_RANGE(native));
      if (slider && slider->entry)
        g_signal_connect_object(G_OBJECT(slider->entry), "changed",
                                G_CALLBACK(on_watched_simple), self, 0);
    }
  } else if (GTK_IS_EDITABLE(native)) {
    g_signal_connect_object(native, "changed", G_CALLBACK(on_watched_simple),
                            self, 0);
  } else if (GTK_IS_SWITCH(native)) {
    g_signal_connect_object(native, "notify::active",
                            G_CALLBACK(on_watched_notify), self, 0);
  }
}

bool staged_get_syncing(const gtkWIDGET *widget) {
  stagedWIDGET *self = staged_is_native(widget)
                             ? UI_STAGED_WIDGET((gpointer)widget)
                             : NULL;
  return self ? self->syncing : false;
}

void staged_set_syncing(gtkWIDGET *widget, bool syncing) {
  stagedWIDGET *self = staged_native(widget);
  if (self)
    self->syncing = syncing;
}

bool staged_get_dirty(const gtkWIDGET *widget) {
  stagedWIDGET *self = staged_is_native(widget)
                             ? UI_STAGED_WIDGET((gpointer)widget)
                             : NULL;
  return self ? self->dirty : false;
}

void staged_set_dirty(gtkWIDGET *widget, bool dirty) {
  stagedWIDGET *self = staged_native(widget);
  if (!self || self->dirty == dirty)
    return;
  self->dirty = dirty;
  if (dirty)
    gtk_widget_add_css_class(GTK_WIDGET(self), "is-dirty");
  else
    gtk_widget_remove_css_class(GTK_WIDGET(self), "is-dirty");
  gtk_widget_set_sensitive(self->button_cancel, dirty);
  gtk_widget_set_sensitive(self->button_apply, dirty);
  g_object_notify_by_pspec(G_OBJECT(self),
                           staged_properties[STAGED_PROPERTY_DIRTY]);
}

bool staged_apply(gtkWIDGET *widget) {
  stagedWIDGET *self = staged_native(widget);
  if (!self)
    return false;
  gboolean ok = TRUE;
  if (g_signal_has_handler_pending(
          self, staged_signals[STAGED_SIGNAL_APPLY], 0, false)) {
    ok = FALSE;
    g_signal_emit(self, staged_signals[STAGED_SIGNAL_APPLY], 0, &ok);
  }
  if (!ok) {
    gtk_button_set_label(GTK_BUTTON(self->button_apply), "Failed");
    g_timeout_add(1500, reset_apply_label,
                  g_object_ref(self->button_apply));
    return false;
  }
  staged_set_dirty(widget, false);
  gtk_button_set_label(GTK_BUTTON(self->button_apply), "Applied!");
  g_timeout_add(1200, reset_apply_label, g_object_ref(self->button_apply));
  return true;
}

void staged_cancel(gtkWIDGET *widget) {
  stagedWIDGET *self = staged_native(widget);
  if (!self)
    return;
  self->syncing = true;
  g_signal_emit(self, staged_signals[STAGED_SIGNAL_CANCEL], 0);
  self->syncing = false;
  staged_set_dirty(widget, false);
}

void staged_default(gtkWIDGET *widget) {
  stagedWIDGET *self = staged_native(widget);
  if (!self)
    return;
  self->syncing = true;
  g_signal_emit(self, staged_signals[STAGED_SIGNAL_DEFAULT], 0);
  self->syncing = false;
  staged_set_dirty(widget, true);
}

static void on_staged_callback(stagedWIDGET *self, gpointer userdata) {
  widgetCALLBACK_CONTEXT *context = userdata;
  if (context && context->callback)
    context->callback((gtkWIDGET *)self, context->userdata);
}

static gboolean on_apply_callback(stagedWIDGET *self, gpointer userdata) {
  widgetAPPLY_CONTEXT *context = userdata;
  return context && context->callback
             ? context->callback((gtkWIDGET *)self, context->userdata)
             : true;
}

void staged_connect_default(gtkWIDGET *widget,
                                      widgetCALLBACK callback,
                                      void *userdata) {
  if (!staged_is_native(widget) || !callback)
    return;
  widgetCALLBACK_CONTEXT *context = g_new(widgetCALLBACK_CONTEXT, 1);
  context->callback = callback;
  context->userdata = userdata;
  g_signal_connect_data(widget, "default", G_CALLBACK(on_staged_callback),
                        context, free_callback_context, 0);
}

void staged_connect_cancel(gtkWIDGET *widget,
                                     widgetCALLBACK callback,
                                     void *userdata) {
  if (!staged_is_native(widget) || !callback)
    return;
  widgetCALLBACK_CONTEXT *context = g_new(widgetCALLBACK_CONTEXT, 1);
  context->callback = callback;
  context->userdata = userdata;
  g_signal_connect_data(widget, "cancel", G_CALLBACK(on_staged_callback),
                        context, free_callback_context, 0);
}

void staged_connect_apply(gtkWIDGET *widget,
                                    widgetAPPLY_CALLBACK callback,
                                    void *userdata) {
  if (!staged_is_native(widget) || !callback)
    return;
  widgetAPPLY_CONTEXT *context = g_new(widgetAPPLY_CONTEXT, 1);
  context->callback = callback;
  context->userdata = userdata;
  g_signal_connect_data(widget, "apply", G_CALLBACK(on_apply_callback),
                        context, free_callback_context, 0);
}

void staged_connect_close(gtkWIDGET *widget,
                                    widgetCALLBACK callback,
                                    void *userdata) {
  if (!staged_is_native(widget) || !callback)
    return;
  widgetCALLBACK_CONTEXT *context = g_new(widgetCALLBACK_CONTEXT, 1);
  context->callback = callback;
  context->userdata = userdata;
  g_signal_connect_data(widget, "close", G_CALLBACK(on_staged_callback),
                        context, free_callback_context, 0);
}

static void on_dirty_callback(GObject *object, GParamSpec *spec,
                              gpointer userdata) {
  (void)spec;
  widgetCALLBACK_CONTEXT *context = userdata;
  if (context && context->callback)
    context->callback((gtkWIDGET *)object, context->userdata);
}

void staged_connect_dirty(gtkWIDGET *widget,
                                    widgetCALLBACK callback,
                                    void *userdata) {
  if (!staged_is_native(widget) || !callback)
    return;
  widgetCALLBACK_CONTEXT *context = g_new(widgetCALLBACK_CONTEXT, 1);
  context->callback = callback;
  context->userdata = userdata;
  g_signal_connect_data(widget, "notify::dirty",
                        G_CALLBACK(on_dirty_callback), context,
                        free_callback_context, 0);
}

struct _immediateWIDGET {
  gtkBOX parent_instance;
  GtkWidget *title_label;
  GtkWidget *body_box;
  GtkWidget *grid;
  GtkWidget *action_box;
};

G_DEFINE_TYPE(immediateWIDGET, immediate, GTK_TYPE_BOX)

static void immediate_class_init(immediateWIDGETClass *klass) {
  (void)klass;
}

static void immediate_init(immediateWIDGET *self) {
  gtk_orientable_set_orientation(GTK_ORIENTABLE(self),
                                 GTK_ORIENTATION_VERTICAL);
  gtk_box_set_spacing(GTK_BOX(self), 10);
  gtk_widget_set_hexpand(GTK_WIDGET(self), TRUE);
  gtk_widget_add_css_class(GTK_WIDGET(self), "immediate-widget");

  GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  self->title_label = gtk_label_new("");
  gtk_widget_add_css_class(self->title_label, "x3d-widget-title");
  gtk_label_set_xalign(GTK_LABEL(self->title_label), 0.0f);
  gtk_label_set_ellipsize(GTK_LABEL(self->title_label), PANGO_ELLIPSIZE_END);
  gtk_widget_set_hexpand(self->title_label, TRUE);
  gtk_box_append(GTK_BOX(hdr), self->title_label);
  GtkWidget *grip = gtk_label_new("⋮⋮");
  gtk_widget_add_css_class(grip, "x3d-drag-grip");
  gtk_widget_set_tooltip_text(grip, "Drag to reposition card");
  gtk_box_append(GTK_BOX(hdr), grip);
  g_object_set_data(G_OBJECT(self), "x3d-title-label", self->title_label);
  g_object_set_data(G_OBJECT(self), "x3d-drag-handle", hdr);
  gtk_box_append(GTK_BOX(self), hdr);
  self->body_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  gtk_widget_set_hexpand(self->body_box, TRUE);
  gtk_box_append(GTK_BOX(self), self->body_box);
  self->grid = GTK_WIDGET(control_grid_new());
  gtk_widget_set_visible(self->grid, false);
  gtk_box_append(GTK_BOX(self), self->grid);
  self->action_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_widget_add_css_class(self->action_box, "x3d-action-bar");
  gtk_widget_set_hexpand(self->action_box, TRUE);
  gtk_widget_set_visible(self->action_box, false);
  gtk_box_append(GTK_BOX(self), self->action_box);
}

gtkWIDGET *immediate_new(const char *title) {
  immediateWIDGET *self = g_object_new(UI_TYPE_IMMEDIATE_WIDGET, NULL);
  if (title && title[0])
    gtk_label_set_text(GTK_LABEL(self->title_label), title);
  else
    gtk_widget_set_visible(self->title_label, false);
  return (gtkWIDGET *)self;
}

gtkWIDGET *immediate_body(gtkWIDGET *widget) {
  if (!immediate_is_native(widget))
    return NULL;
  return (gtkWIDGET *)UI_IMMEDIATE_WIDGET(widget)->body_box;
}

void immediate_set_grid_items(gtkWIDGET *widget,
                                        gtkWIDGET *const *items,
                                        size_t item_count) {
  if (!immediate_is_native(widget))
    return;
  immediateWIDGET *self = UI_IMMEDIATE_WIDGET(widget);
  control_grid_pack_centered((gtkWIDGET *)self->grid, items, item_count);
  gtk_widget_set_visible(self->grid, item_count > 0);
  if (gtk_widget_get_visible(self->action_box)) {
    if (item_count > 0)
      gtk_widget_add_css_class(self->action_box, "x3d-action-bar-divided");
    else
      gtk_widget_remove_css_class(self->action_box, "x3d-action-bar-divided");
  }
}

void immediate_set_action_bar(gtkWIDGET *widget,
                                        gtkWIDGET *const *items,
                                        size_t item_count) {
  if (!immediate_is_native(widget))
    return;
  immediateWIDGET *self = UI_IMMEDIATE_WIDGET(widget);
  populate_action_box(self->action_box, self->grid, items, item_count);
}

struct _dangerWIDGET {
  gtkBOX parent_instance;
  GtkWidget *header_box;
  GtkWidget *title_label;
  GtkWidget *description_label;
  GtkWidget *action_button;
  char *confirm_heading;
  char *confirm_body;
};

enum { DANGER_SIGNAL_CONFIRMED, DANGER_SIGNAL_COUNT };
static guint danger_signals[DANGER_SIGNAL_COUNT];

G_DEFINE_TYPE(dangerWIDGET, danger, GTK_TYPE_BOX)

static void on_danger_choice(dialogCHOICE choice, void *userdata) {
  dangerWIDGET *self = userdata;
  if (choice == DIALOG_CONFIRM)
    g_signal_emit(self, danger_signals[DANGER_SIGNAL_CONFIRMED], 0);
}

static void on_danger_button_clicked(GtkButton *button, gpointer userdata) {
  (void)button;
  dangerWIDGET *self = UI_DANGER_WIDGET(userdata);
  GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(self));
  dialogACTION actions[] = {
      {"cancel", "Cancel", DIALOG_CANCEL, false, false},
      {"confirm", "Execute Override", DIALOG_CONFIRM, true, true},
  };
  g_object_ref(self);
  dialogSTATE *dialog = dialog_choice(
      root ? (gtkWINDOW *)root : (gtkWINDOW *)self,
      self->confirm_heading ? self->confirm_heading : "Confirm Override?",
      self->confirm_body
          ? self->confirm_body
          : "This action resets all states and cannot be undone.",
      actions, G_N_ELEMENTS(actions), DIALOG_CANCEL, DIALOG_CANCEL,
      on_danger_choice, self, g_object_unref);
  if (!dialog)
    g_object_unref(self);
}

static void danger_finalize(GObject *object) {
  dangerWIDGET *self = UI_DANGER_WIDGET(object);
  g_clear_pointer(&self->confirm_heading, g_free);
  g_clear_pointer(&self->confirm_body, g_free);
  G_OBJECT_CLASS(danger_parent_class)->finalize(object);
}

static void danger_class_init(dangerWIDGETClass *klass) {
  G_OBJECT_CLASS(klass)->finalize = danger_finalize;
  danger_signals[DANGER_SIGNAL_CONFIRMED] =
      g_signal_new("confirmed", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void danger_init(dangerWIDGET *self) {
  gtk_orientable_set_orientation(GTK_ORIENTABLE(self),
                                 GTK_ORIENTATION_VERTICAL);
  gtk_box_set_spacing(GTK_BOX(self), 10);
  gtk_widget_set_hexpand(GTK_WIDGET(self), TRUE);
  gtk_widget_add_css_class(GTK_WIDGET(self), "danger-widget");

  GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  self->header_box = hdr;
  self->title_label = gtk_label_new("EMERGENCY OVERRIDE");
  gtk_widget_add_css_class(self->title_label, "x3d-widget-title");
  gtk_label_set_xalign(GTK_LABEL(self->title_label), 0.0f);
  gtk_label_set_ellipsize(GTK_LABEL(self->title_label), PANGO_ELLIPSIZE_END);
  gtk_widget_set_hexpand(self->title_label, TRUE);
  gtk_box_append(GTK_BOX(hdr), self->title_label);
  GtkWidget *grip = gtk_label_new("⋮⋮");
  gtk_widget_add_css_class(grip, "x3d-drag-grip");
  gtk_widget_set_tooltip_text(grip, "Drag to reposition card");
  gtk_box_append(GTK_BOX(hdr), grip);
  g_object_set_data(G_OBJECT(self), "x3d-title-label", self->title_label);
  g_object_set_data(G_OBJECT(self), "x3d-drag-handle", hdr);
  gtk_box_append(GTK_BOX(self), hdr);
  GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_widget_set_halign(row, GTK_ALIGN_START);
  gtk_widget_set_margin_top(row, 2);
  self->action_button = gtk_button_new_with_label("EMERGENCY OVERRIDE");
  gtk_widget_add_css_class(self->action_button, "x3d-destructive");
  g_signal_connect(self->action_button, "clicked",
                   G_CALLBACK(on_danger_button_clicked), self);
  gtk_box_append(GTK_BOX(row), self->action_button);
  gtk_box_append(GTK_BOX(self), row);

  self->description_label = gtk_label_new("");
  gtk_label_set_wrap(GTK_LABEL(self->description_label), TRUE);
  gtk_label_set_xalign(GTK_LABEL(self->description_label), 0.0f);
  gtk_widget_add_css_class(self->description_label, "x3d-gpu-subtitle");
  gtk_box_append(GTK_BOX(self), self->description_label);
}

gtkWIDGET *danger_new(const char *title, const char *description,
                               const char *button_label,
                               const char *confirm_heading,
                               const char *confirm_body) {
  dangerWIDGET *self = g_object_new(UI_TYPE_DANGER_WIDGET, NULL);
  if (title && title[0]) {
    gtk_label_set_text(GTK_LABEL(self->title_label), title);
  } else {
    gtk_label_set_text(GTK_LABEL(self->title_label), "");
    gtk_widget_set_visible(self->header_box, FALSE);
    g_object_set_data(G_OBJECT(self), "x3d-drag-handle", self);
  }
  if (description)
    gtk_label_set_text(GTK_LABEL(self->description_label), description);
  if (button_label)
    gtk_button_set_label(GTK_BUTTON(self->action_button), button_label);
  g_clear_pointer(&self->confirm_heading, g_free);
  g_clear_pointer(&self->confirm_body, g_free);
  // cppcheck-suppress memleak
  self->confirm_heading = g_strdup(confirm_heading);
  // cppcheck-suppress memleak
  self->confirm_body = g_strdup(confirm_body);
  return (gtkWIDGET *)self;
}

static void on_danger_callback(dangerWIDGET *self, gpointer userdata) {
  widgetCALLBACK_CONTEXT *context = userdata;
  if (context && context->callback)
    context->callback((gtkWIDGET *)self, context->userdata);
}

void danger_connect_confirmed(gtkWIDGET *widget,
                                        widgetCALLBACK callback,
                                        void *userdata) {
  if (!danger_is_native(widget) || !callback)
    return;
  widgetCALLBACK_CONTEXT *context = g_new(widgetCALLBACK_CONTEXT, 1);
  context->callback = callback;
  context->userdata = userdata;
  g_signal_connect_data(widget, "confirmed", G_CALLBACK(on_danger_callback),
                        context, free_callback_context, 0);
}

static void label_prevent_word_break(GtkLabel *label) {
  if (!label)
    return;
  gtk_label_set_wrap(label, TRUE);
  gtk_label_set_wrap_mode(label, PANGO_WRAP_WORD);
  PangoAttrList *attrs = pango_attr_list_new();
  pango_attr_list_insert(attrs, pango_attr_insert_hyphens_new(FALSE));
  gtk_label_set_attributes(label, attrs);
  pango_attr_list_unref(attrs);
}

gtkWIDGET *control_toggle_new(const char *label) {
  GtkWidget *button = gtk_toggle_button_new_with_label(label ? label : "");
  gtk_widget_add_css_class(button, "x3d-toggle-pill");
  GtkWidget *child = gtk_button_get_child(GTK_BUTTON(button));
  if (GTK_IS_LABEL(child)) {
    label_prevent_word_break(GTK_LABEL(child));
    gtk_label_set_justify(GTK_LABEL(child), GTK_JUSTIFY_CENTER);
  }
  return (gtkWIDGET *)button;
}

static gtkWIDGET *new_icon_action_button(const char *label,
                                         const char *icon_name,
                                         const char *css_class) {
  GtkWidget *button = gtk_button_new();
  gtk_widget_add_css_class(button, css_class);
  GtkWidget *content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 7);
  gtk_widget_set_halign(content, GTK_ALIGN_CENTER);
  gtk_widget_set_valign(content, GTK_ALIGN_CENTER);
  if (icon_name && icon_name[0]) {
    GtkWidget *icon = gtk_image_new_from_icon_name(icon_name);
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 14);
    gtk_widget_set_halign(icon, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(icon, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(content), icon);
  }
  const char *text = label ? label : "";
  GtkWidget *lbl = gtk_label_new(text);
  gtk_widget_set_valign(lbl, GTK_ALIGN_CENTER);
  gtk_label_set_yalign(GTK_LABEL(lbl), 0.5f);
  label_prevent_word_break(GTK_LABEL(lbl));
  gtk_label_set_justify(GTK_LABEL(lbl), GTK_JUSTIFY_CENTER);
  gtk_box_append(GTK_BOX(content), lbl);
  gtk_button_set_child(GTK_BUTTON(button), content);
  g_object_set_data(G_OBJECT(button), "x3d-btn-label", lbl);
  return (gtkWIDGET *)button;
}

gtkWIDGET *control_popup_button_new(const char *label) {
  return new_icon_action_button(label, "window-new-symbolic", "x3d-popup-btn");
}

gtkWIDGET *control_action_button_new(const char *label) {
  return new_icon_action_button(label, "media-playback-start-symbolic",
                                "x3d-action-btn");
}

gtkWIDGET *control_action_bar_new(gtkWIDGET *const *buttons, size_t count) {
  GtkWidget *bar = gtk_grid_new();
  gtk_widget_add_css_class(bar, "x3d-action-bar");
  gtk_grid_set_column_spacing(GTK_GRID(bar), 10);
  gtk_grid_set_row_spacing(GTK_GRID(bar), 8);
  gtk_grid_set_column_homogeneous(GTK_GRID(bar), TRUE);
  gtk_widget_set_hexpand(bar, TRUE);
  for (size_t i = 0; i < count; i++) {
    if (!buttons || !buttons[i])
      continue;
    GtkWidget *btn = UI_INTERNAL_WIDGET(buttons[i]);
    gtk_widget_set_hexpand(btn, TRUE);
    gtk_grid_attach(GTK_GRID(bar), btn, (int)(i % 3), (int)(i / 3), 1, 1);
  }
  if (count < 3) {
    for (unsigned c = (unsigned)count; c < 3; c++) {
      GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
      gtk_widget_set_hexpand(spacer, TRUE);
      gtk_grid_attach(GTK_GRID(bar), spacer, (int)c, 0, 1, 1);
    }
  }
  return (gtkWIDGET *)bar;
}

gtkWIDGET *control_button_new(const char *label) {
  GtkWidget *button = gtk_button_new_with_label(label ? label : "");
  GtkWidget *child = gtk_button_get_child(GTK_BUTTON(button));
  if (GTK_IS_LABEL(child))
    gtk_label_set_wrap(GTK_LABEL(child), true);
  return (gtkWIDGET *)button;
}

gtkWIDGET *control_entry_new(const char *placeholder) {
  GtkWidget *entry = gtk_entry_new();
  if (placeholder)
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry), placeholder);
  gtk_editable_set_width_chars(GTK_EDITABLE(entry), 6);
  gtk_widget_set_hexpand(entry, true);
  return (gtkWIDGET *)entry;
}

gtkWIDGET *control_number_new(int minimum, int maximum, int step, int initial) {
  if (maximum <= minimum)
    maximum = minimum + 1;
  GtkWidget *spin =
      gtk_spin_button_new_with_range((double)minimum, (double)maximum,
                                     (double)(step > 0 ? step : 1));
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(spin), (double)initial);
  return (gtkWIDGET *)spin;
}

gtkWIDGET *control_dropdown_new(const char *const *labels, size_t label_count) {
  if (!labels || label_count == 0)
    return NULL;
  GtkStringList *list = gtk_string_list_new(NULL);
  for (size_t index = 0; index < label_count; index++)
    gtk_string_list_append(list, labels[index] ? labels[index] : "");
  GtkWidget *dropdown = gtk_drop_down_new(G_LIST_MODEL(list), NULL);
  gtk_drop_down_set_selected(GTK_DROP_DOWN(dropdown), 0);
  return (gtkWIDGET *)dropdown;
}

static void compact_dd_setup(GtkSignalListItemFactory *factory,
                             GtkListItem *item, gpointer userdata) {
  (void)factory;
  (void)userdata;
  GtkWidget *label = gtk_label_new("");
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  gtk_list_item_set_child(item, label);
}

static void compact_dd_bind_closed(GtkSignalListItemFactory *factory,
                                   GtkListItem *item, gpointer userdata) {
  (void)factory;
  (void)userdata;
  GtkWidget *label = gtk_list_item_get_child(item);
  GtkStringObject *obj = gtk_list_item_get_item(item);
  if (!GTK_IS_LABEL(label) || !GTK_IS_STRING_OBJECT(obj))
    return;
  const char *full = gtk_string_object_get_string(obj);
  const char *paren = full ? strstr(full, " (") : NULL;
  if (paren && paren > full) {
    char *short_lbl = g_strndup(full, (gsize)(paren - full));
    gtk_label_set_text(GTK_LABEL(label), short_lbl);
    g_free(short_lbl);
  } else {
    gtk_label_set_text(GTK_LABEL(label), full ? full : "");
  }
}

static void compact_dd_bind_full(GtkSignalListItemFactory *factory,
                                 GtkListItem *item, gpointer userdata) {
  (void)factory;
  (void)userdata;
  GtkWidget *label = gtk_list_item_get_child(item);
  GtkStringObject *obj = gtk_list_item_get_item(item);
  if (!GTK_IS_LABEL(label) || !GTK_IS_STRING_OBJECT(obj))
    return;
  const char *full = gtk_string_object_get_string(obj);
  gtk_label_set_text(GTK_LABEL(label), full ? full : "");
}

void control_dropdown_set_compact_closed(gtkWIDGET *dropdown) {
  if (!dropdown || !GTK_IS_DROP_DOWN(dropdown))
    return;
  GtkListItemFactory *closed_fac = gtk_signal_list_item_factory_new();
  g_signal_connect(closed_fac, "setup", G_CALLBACK(compact_dd_setup), NULL);
  g_signal_connect(closed_fac, "bind", G_CALLBACK(compact_dd_bind_closed),
                   NULL);
  gtk_drop_down_set_factory(GTK_DROP_DOWN(dropdown), closed_fac);
  g_object_unref(closed_fac);

  GtkListItemFactory *list_fac = gtk_signal_list_item_factory_new();
  g_signal_connect(list_fac, "setup", G_CALLBACK(compact_dd_setup), NULL);
  g_signal_connect(list_fac, "bind", G_CALLBACK(compact_dd_bind_full), NULL);
  gtk_drop_down_set_list_factory(GTK_DROP_DOWN(dropdown), list_fac);
  g_object_unref(list_fac);
}

void control_dropdown_set_items(gtkWIDGET *dropdown, const char *const *labels,
                                size_t label_count) {
  if (!dropdown || !GTK_IS_DROP_DOWN(dropdown))
    return;
  GtkStringList *list = gtk_string_list_new(NULL);
  for (size_t index = 0; labels && index < label_count; index++)
    gtk_string_list_append(list, labels[index] ? labels[index] : "");
  gtk_drop_down_set_model(GTK_DROP_DOWN(dropdown), G_LIST_MODEL(list));
  g_object_unref(list);
  if (label_count > 0)
    gtk_drop_down_set_selected(GTK_DROP_DOWN(dropdown), 0);
}

gtkWIDGET *control_list_box_new(void) {
  GtkWidget *list_box = gtk_list_box_new();
  gtk_list_box_set_selection_mode(GTK_LIST_BOX(list_box), GTK_SELECTION_SINGLE);
  gtk_widget_add_css_class(list_box, "x3d-extras-frame");
  gtk_widget_set_hexpand(list_box, true);
  return (gtkWIDGET *)list_box;
}

void control_list_box_clear(gtkWIDGET *list_box) {
  if (!list_box || !GTK_IS_LIST_BOX(list_box))
    return;
  GtkWidget *child = gtk_widget_get_first_child(GTK_WIDGET(list_box));
  while (child) {
    GtkWidget *next = gtk_widget_get_next_sibling(child);
    gtk_list_box_remove(GTK_LIST_BOX(list_box), child);
    child = next;
  }
}

void control_list_box_append_row(gtkWIDGET *list_box, const char *row_id,
                                 const char *text) {
  if (!list_box || !GTK_IS_LIST_BOX(list_box))
    return;
  GtkWidget *label = gtk_label_new(text ? text : "");
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  gtk_widget_set_margin_start(label, 10);
  gtk_widget_set_margin_top(label, 6);
  gtk_widget_set_margin_bottom(label, 6);
  if (row_id && row_id[0])
    g_object_set_data_full(G_OBJECT(label), "row-id", g_strdup(row_id), g_free);
  gtk_list_box_append(GTK_LIST_BOX(list_box), label);
}

int control_list_box_selected_index(const gtkWIDGET *list_box) {
  GtkWidget *native = UI_INTERNAL_WIDGET(list_box);
  if (!native || !GTK_IS_LIST_BOX(native))
    return -1;
  GtkListBoxRow *row = gtk_list_box_get_selected_row(GTK_LIST_BOX(native));
  return row ? gtk_list_box_row_get_index(row) : -1;
}

bool control_list_box_selected_id(const gtkWIDGET *list_box, char *out,
                                  size_t out_size) {
  if (!out || out_size == 0)
    return false;
  out[0] = '\0';
  GtkWidget *native = UI_INTERNAL_WIDGET(list_box);
  if (!native || !GTK_IS_LIST_BOX(native))
    return false;
  GtkListBoxRow *row = gtk_list_box_get_selected_row(GTK_LIST_BOX(native));
  if (!row)
    return false;
  GtkWidget *child = gtk_list_box_row_get_child(row);
  if (!child)
    return false;
  const char *id = g_object_get_data(G_OBJECT(child), "row-id");
  if (!id && GTK_IS_LABEL(child))
    id = gtk_label_get_text(GTK_LABEL(child));
  if (!id || !id[0])
    return false;
  g_strlcpy(out, id, out_size);
  return true;
}

gtkWIDGET *control_text_view_new(const char *text, bool editable) {
  GtkWidget *view = gtk_text_view_new();
  gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
  gtk_text_view_set_editable(GTK_TEXT_VIEW(view), editable);
  gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(view), editable);
  GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
  gtk_text_buffer_set_text(buffer, text ? text : "", -1);
  gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), true);
  return (gtkWIDGET *)view;
}

static void text_view_scroll_top(GtkTextView *view, GtkTextBuffer *buffer) {
  GtkTextIter start;
  gtk_text_buffer_get_start_iter(buffer, &start);
  gtk_text_buffer_place_cursor(buffer, &start);
  gtk_text_view_scroll_to_iter(view, &start, 0.0, true, 0.0, 0.0);
}

void control_text_view_set_plain(gtkWIDGET *widget, const char *text) {
  if (!widget || !GTK_IS_TEXT_VIEW(UI_INTERNAL_WIDGET(widget)))
    return;
  GtkTextView *view = GTK_TEXT_VIEW(UI_INTERNAL_WIDGET(widget));
  GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
  gtk_text_view_set_monospace(view, true);
  gtk_text_view_set_left_margin(view, 14);
  gtk_text_view_set_right_margin(view, 14);
  gtk_text_view_set_top_margin(view, 12);
  gtk_text_view_set_bottom_margin(view, 14);
  gtk_text_view_set_pixels_inside_wrap(view, 2);
  char *safe = g_utf8_make_valid(text ? text : "", -1);
  gtk_text_buffer_set_text(buffer, safe ? safe : "", -1);
  g_free(safe);
  text_view_scroll_top(view, buffer);
}

void control_text_view_append(gtkWIDGET *widget, const char *text) {
  if (!widget || !text || !text[0] ||
      !GTK_IS_TEXT_VIEW(UI_INTERNAL_WIDGET(widget)))
    return;
  GtkTextView *view = GTK_TEXT_VIEW(UI_INTERNAL_WIDGET(widget));
  GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
  GtkTextIter end;
  gtk_text_buffer_get_end_iter(buffer, &end);
  char *safe = g_utf8_make_valid(text, -1);
  if (safe) {
    gtk_text_buffer_insert(buffer, &end, safe, -1);
    g_free(safe);
  }
  /* Cap buffer size at ~256 KB to keep memory bounded during long runs */
  if (gtk_text_buffer_get_char_count(buffer) > 262144) {
    GtkTextIter start, trim;
    gtk_text_buffer_get_start_iter(buffer, &start);
    gtk_text_buffer_get_iter_at_offset(buffer, &trim, 65536);
    gtk_text_buffer_delete(buffer, &start, &trim);
  }
  control_text_view_scroll_end(widget);
}

gtkWIDGET *control_checkbox_new(const char *label) {
  GtkWidget *cb = gtk_check_button_new_with_label(label ? label : "");
  gtk_widget_set_hexpand(cb, true);
  return (gtkWIDGET *)cb;
}

gtkWIDGET *control_progress_bar_new(void) {
  GtkWidget *bar = gtk_progress_bar_new();
  gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(bar), true);
  gtk_widget_set_hexpand(bar, true);
  return (gtkWIDGET *)bar;
}

void control_progress_bar_set(gtkWIDGET *bar, double fraction,
                              const char *text) {
  GtkWidget *native = UI_INTERNAL_WIDGET(bar);
  if (!native || !GTK_IS_PROGRESS_BAR(native))
    return;
  if (fraction < 0.0) {
    gtk_progress_bar_pulse(GTK_PROGRESS_BAR(native));
  } else {
    if (fraction > 1.0)
      fraction = 1.0;
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(native), fraction);
  }
  if (text)
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(native), text);
}

static GtkTextTag *md_tag(GtkTextBuffer *buffer, const char *name) {
  return gtk_text_tag_table_lookup(gtk_text_buffer_get_tag_table(buffer), name);
}

static void md_ensure_tags(GtkTextBuffer *buffer) {
  if (md_tag(buffer, "md-h1"))
    return;
  GdkRGBA code_bg = {0.5f, 0.5f, 0.5f, 0.18f};
  GdkRGBA block_bg = {0.5f, 0.5f, 0.5f, 0.14f};
  GdkRGBA quote_bg = {0.96f, 0.62f, 0.04f, 0.10f};
  GdkRGBA badge_bg = {0.22f, 0.74f, 0.97f, 0.18f};
  GdkRGBA table_hdr_bg = {0.5f, 0.5f, 0.5f, 0.20f};

  gtk_text_buffer_create_tag(buffer, "md-h1", "weight", PANGO_WEIGHT_BOLD,
                             "scale", 1.55, "pixels-above-lines", 12,
                             "pixels-below-lines", 8, "foreground", "#f59e0b",
                             NULL);
  gtk_text_buffer_create_tag(buffer, "md-h2", "weight", PANGO_WEIGHT_BOLD,
                             "scale", 1.32, "pixels-above-lines", 12,
                             "pixels-below-lines", 6, "foreground", "#38bdf8",
                             NULL);
  gtk_text_buffer_create_tag(buffer, "md-h3", "weight", PANGO_WEIGHT_BOLD,
                             "scale", 1.15, "pixels-above-lines", 10,
                             "pixels-below-lines", 4, NULL);
  gtk_text_buffer_create_tag(buffer, "md-h4", "weight", PANGO_WEIGHT_BOLD,
                             "scale", 1.04, "pixels-above-lines", 8,
                             "pixels-below-lines", 3, NULL);
  gtk_text_buffer_create_tag(buffer, "md-bold", "weight", PANGO_WEIGHT_BOLD,
                             NULL);
  gtk_text_buffer_create_tag(buffer, "md-italic", "style", PANGO_STYLE_ITALIC,
                             NULL);
  gtk_text_buffer_create_tag(buffer, "md-code", "family", "monospace", "scale",
                             0.94, "background-rgba", &code_bg, NULL);
  gtk_text_buffer_create_tag(buffer, "md-codeblock", "family", "monospace",
                             "scale", 0.91, "left-margin", 16, "right-margin",
                             12, "pixels-above-lines", 1, "pixels-below-lines",
                             1, "paragraph-background-rgba", &block_bg, NULL);
  gtk_text_buffer_create_tag(buffer, "md-quote", "left-margin", 16,
                             "right-margin", 12, "pixels-above-lines", 3,
                             "pixels-below-lines", 3,
                             "paragraph-background-rgba", &quote_bg, NULL);
  gtk_text_buffer_create_tag(buffer, "md-alert-note", "weight",
                             PANGO_WEIGHT_BOLD, "foreground", "#38bdf8", NULL);
  gtk_text_buffer_create_tag(buffer, "md-alert-warn", "weight",
                             PANGO_WEIGHT_BOLD, "foreground", "#f59e0b", NULL);
  gtk_text_buffer_create_tag(buffer, "md-alert-caution", "weight",
                             PANGO_WEIGHT_BOLD, "foreground", "#ef4444", NULL);
  gtk_text_buffer_create_tag(buffer, "md-bullet", "left-margin", 18, "indent",
                             -12, "pixels-above-lines", 2, "pixels-below-lines",
                             2, NULL);
  gtk_text_buffer_create_tag(buffer, "md-bullet-2", "left-margin", 36, "indent",
                             -12, "pixels-above-lines", 1, "pixels-below-lines",
                             2, NULL);
  gtk_text_buffer_create_tag(buffer, "md-link", "foreground", "#38bdf8",
                             "underline", PANGO_UNDERLINE_SINGLE, NULL);
  gtk_text_buffer_create_tag(buffer, "md-badge", "family", "monospace", "scale",
                             0.88, "weight", PANGO_WEIGHT_BOLD,
                             "background-rgba", &badge_bg, NULL);
  gtk_text_buffer_create_tag(buffer, "md-hr", "foreground", "#6b7280",
                             "pixels-above-lines", 6, "pixels-below-lines", 6,
                             NULL);
  gtk_text_buffer_create_tag(buffer, "md-table-hdr", "family", "monospace",
                             "scale", 0.92, "weight", PANGO_WEIGHT_BOLD,
                             "left-margin", 8, "paragraph-background-rgba",
                             &table_hdr_bg, NULL);
  gtk_text_buffer_create_tag(buffer, "md-table-row", "family", "monospace",
                             "scale", 0.92, "left-margin", 8, NULL);
  gtk_text_buffer_create_tag(buffer, "md-para", "pixels-above-lines", 2,
                             "pixels-below-lines", 5, NULL);
}

static void md_append(GtkTextBuffer *buffer, const char *text, int len,
                      const char *block_tag, const char *inline_tag) {
  if (!text || len == 0)
    return;
  GtkTextIter end;
  gtk_text_buffer_get_end_iter(buffer, &end);
  int start_offset = gtk_text_iter_get_offset(&end);
  gtk_text_buffer_insert(buffer, &end, text, len);
  GtkTextIter start;
  gtk_text_buffer_get_iter_at_offset(buffer, &start, start_offset);
  gtk_text_buffer_get_end_iter(buffer, &end);
  if (block_tag) {
    GtkTextTag *t = md_tag(buffer, block_tag);
    if (t)
      gtk_text_buffer_apply_tag(buffer, t, &start, &end);
  }
  if (inline_tag) {
    GtkTextTag *t = md_tag(buffer, inline_tag);
    if (t)
      gtk_text_buffer_apply_tag(buffer, t, &start, &end);
  }
}

static const char *md_find_substr(const char *s, const char *end,
                                  const char *needle) {
  size_t nlen = strlen(needle);
  if (nlen == 0)
    return s;
  for (const char *p = s; p + nlen <= end; p++) {
    if (memcmp(p, needle, nlen) == 0)
      return p;
  }
  return NULL;
}

static void md_insert_inline(GtkTextBuffer *buffer, const char *s,
                             const char *end, const char *block_tag,
                             const char *extra_tag) {
  const char *p = s;
  const char *run = s;
  while (p < end) {
    /* Escaped markdown punctuation (e.g., 1\. or \*) */
    if (*p == '\\' && p + 1 < end &&
        strchr("\\`*_{}[]()#+-.!|", p[1]) != NULL) {
      if (p > run)
        md_append(buffer, run, (int)(p - run), block_tag, extra_tag);
      md_append(buffer, p + 1, 1, block_tag, extra_tag);
      p += 2;
      run = p;
      continue;
    }

    /* Inline code: `...` */
    if (*p == '`') {
      const char *close = memchr(p + 1, '`', (size_t)(end - (p + 1)));
      if (close && close > p + 1) {
        if (p > run)
          md_append(buffer, run, (int)(p - run), block_tag, extra_tag);
        md_append(buffer, " ", 1, block_tag, "md-code");
        md_append(buffer, p + 1, (int)(close - (p + 1)), block_tag, "md-code");
        md_append(buffer, " ", 1, block_tag, "md-code");
        p = close + 1;
        run = p;
        continue;
      }
    }

    /* Linked image badge: [![Alt](img)](url) */
    if (p + 3 < end && p[0] == '[' && p[1] == '!' && p[2] == '[') {
      const char *alt_end = memchr(p + 3, ']', (size_t)(end - (p + 3)));
      if (alt_end && alt_end + 1 < end && alt_end[1] == '(') {
        const char *img_end =
            memchr(alt_end + 2, ')', (size_t)(end - (alt_end + 2)));
        if (img_end && img_end + 2 < end && img_end[1] == ']' &&
            img_end[2] == '(') {
          const char *url_end =
              memchr(img_end + 3, ')', (size_t)(end - (img_end + 3)));
          if (url_end) {
            if (p > run)
              md_append(buffer, run, (int)(p - run), block_tag, extra_tag);
            md_append(buffer, " ", 1, block_tag, "md-badge");
            md_append(buffer, p + 3, (int)(alt_end - (p + 3)), block_tag,
                      "md-badge");
            md_append(buffer, " ", 1, block_tag, "md-badge");
            md_append(buffer, "  ", 2, block_tag, NULL);
            p = url_end + 1;
            run = p;
            continue;
          }
        }
      }
    }

    /* Inline image: ![Alt](img) */
    if (p + 2 < end && p[0] == '!' && p[1] == '[') {
      const char *alt_end = memchr(p + 2, ']', (size_t)(end - (p + 2)));
      if (alt_end && alt_end + 1 < end && alt_end[1] == '(') {
        const char *url_end =
            memchr(alt_end + 2, ')', (size_t)(end - (alt_end + 2)));
        if (url_end) {
          if (p > run)
            md_append(buffer, run, (int)(p - run), block_tag, extra_tag);
          if (alt_end > p + 2) {
            md_append(buffer, " ", 1, block_tag, "md-badge");
            md_append(buffer, p + 2, (int)(alt_end - (p + 2)), block_tag,
                      "md-badge");
            md_append(buffer, " ", 1, block_tag, "md-badge");
          }
          p = url_end + 1;
          run = p;
          continue;
        }
      }
    }

    /* Markdown link: [label](url) */
    if (*p == '[') {
      const char *lbl_end = memchr(p + 1, ']', (size_t)(end - (p + 1)));
      if (lbl_end && lbl_end + 1 < end && lbl_end[1] == '(') {
        const char *url_end =
            memchr(lbl_end + 2, ')', (size_t)(end - (lbl_end + 2)));
        if (url_end) {
          if (p > run)
            md_append(buffer, run, (int)(p - run), block_tag, extra_tag);
          md_append(buffer, p + 1, (int)(lbl_end - (p + 1)), block_tag,
                    "md-link");
          p = url_end + 1;
          run = p;
          continue;
        }
      }
    }

    /* Bold: **...** or __...__ */
    if (p + 1 < end &&
        ((p[0] == '*' && p[1] == '*') || (p[0] == '_' && p[1] == '_'))) {
      const char delim[3] = {p[0], p[1], '\0'};
      const char *close = md_find_substr(p + 2, end, delim);
      if (close && close > p + 2) {
        if (p > run)
          md_append(buffer, run, (int)(p - run), block_tag, extra_tag);
        md_insert_inline(buffer, p + 2, close, block_tag, "md-bold");
        p = close + 2;
        run = p;
        continue;
      }
    }

    /* Italic: *...* */
    if (*p == '*' && p + 1 < end && p[1] != '*' && p[1] != ' ') {
      const char *close = memchr(p + 1, '*', (size_t)(end - (p + 1)));
      if (close && close > p + 1 && close[-1] != ' ') {
        if (p > run)
          md_append(buffer, run, (int)(p - run), block_tag, extra_tag);
        md_insert_inline(buffer, p + 1, close, block_tag, "md-italic");
        p = close + 1;
        run = p;
        continue;
      }
    }

    p++;
  }
  if (p > run)
    md_append(buffer, run, (int)(p - run), block_tag, extra_tag);
}

static bool md_is_hr(const char *s, const char *end) {
  int count = 0;
  char marker = 0;
  for (const char *p = s; p < end; p++) {
    if (*p == ' ' || *p == '\t')
      continue;
    if (*p == '-' || *p == '*' || *p == '_') {
      if (marker == 0)
        marker = *p;
      else if (*p != marker)
        return false;
      count++;
    } else {
      return false;
    }
  }
  return count >= 3;
}

static bool md_is_table_sep(const char *s, const char *end) {
  bool saw_dash = false;
  for (const char *p = s; p < end; p++) {
    if (*p == '-')
      saw_dash = true;
    else if (*p != '|' && *p != ':' && *p != ' ' && *p != '\t')
      return false;
  }
  return saw_dash;
}

static void md_append_table_line(GtkTextBuffer *buffer, const char *s,
                                 const char *end, bool is_header) {
  const char *tag = is_header ? "md-table-hdr" : "md-table-row";
  const char *p = s;
  if (p < end && *p == '|')
    p++;
  const char *last = end;
  while (last > p && (last[-1] == ' ' || last[-1] == '\t'))
    last--;
  if (last > p && last[-1] == '|')
    last--;

  bool first = true;
  while (p <= last) {
    const char *bar = memchr(p, '|', (size_t)(last - p));
    const char *cell_end = bar ? bar : last;
    const char *cs = p;
    const char *ce = cell_end;
    while (cs < ce && (*cs == ' ' || *cs == '\t'))
      cs++;
    while (ce > cs && (ce[-1] == ' ' || ce[-1] == '\t'))
      ce--;
    if (!first)
      md_append(buffer, "  │  ", 7, tag, NULL);
    first = false;
    md_insert_inline(buffer, cs, ce, tag, is_header ? "md-bold" : NULL);
    if (!bar)
      break;
    p = bar + 1;
  }
  md_append(buffer, "\n", 1, tag, NULL);
}

void control_text_view_set_markdown(gtkWIDGET *widget, const char *markdown) {
  if (!widget || !GTK_IS_TEXT_VIEW(UI_INTERNAL_WIDGET(widget)))
    return;
  GtkTextView *view = GTK_TEXT_VIEW(UI_INTERNAL_WIDGET(widget));
  GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
  md_ensure_tags(buffer);

  gtk_text_view_set_monospace(view, false);
  gtk_text_view_set_left_margin(view, 18);
  gtk_text_view_set_right_margin(view, 18);
  gtk_text_view_set_top_margin(view, 14);
  gtk_text_view_set_bottom_margin(view, 16);
  gtk_text_view_set_pixels_inside_wrap(view, 3);
  gtk_text_buffer_set_text(buffer, "", 0);

  char *safe = g_utf8_make_valid(markdown ? markdown : "", -1);
  if (!safe)
    return;

  bool in_fence = false;
  bool in_table = false;
  bool last_blank = true;

  const char *cursor = safe;
  while (*cursor) {
    const char *nl = strchr(cursor, '\n');
    const char *line_end = nl ? nl : cursor + strlen(cursor);
    const char *trim_end = line_end;
    while (trim_end > cursor && trim_end[-1] == '\r')
      trim_end--;

    int indent = 0;
    const char *s = cursor;
    while (s < trim_end && (*s == ' ' || *s == '\t')) {
      indent += (*s == '\t') ? 4 : 1;
      s++;
    }

    /* Fenced code block toggle ``` */
    if (trim_end - s >= 3 && s[0] == '`' && s[1] == '`' && s[2] == '`') {
      in_fence = !in_fence;
      in_table = false;
      if (!in_fence && !last_blank) {
        md_append(buffer, "\n", 1, NULL, NULL);
        last_blank = true;
      }
      cursor = nl ? nl + 1 : line_end;
      continue;
    }

    if (in_fence) {
      md_append(buffer, cursor, (int)(trim_end - cursor), "md-codeblock", NULL);
      md_append(buffer, "\n", 1, "md-codeblock", NULL);
      last_blank = false;
      cursor = nl ? nl + 1 : line_end;
      continue;
    }

    /* Blank line */
    if (s == trim_end) {
      in_table = false;
      if (!last_blank) {
        md_append(buffer, "\n", 1, NULL, NULL);
        last_blank = true;
      }
      cursor = nl ? nl + 1 : line_end;
      continue;
    }

    /* Horizontal rule */
    if (md_is_hr(s, trim_end)) {
      in_table = false;
      md_append(buffer,
                "────────────────────────────────────────────────────────\n",
                -1, "md-hr", NULL);
      last_blank = false;
      cursor = nl ? nl + 1 : line_end;
      continue;
    }

    /* ATX Heading: # .. ###### */
    if (*s == '#') {
      int level = 0;
      const char *hp = s;
      while (hp < trim_end && *hp == '#' && level < 6) {
        level++;
        hp++;
      }
      if (hp < trim_end && (*hp == ' ' || *hp == '\t')) {
        in_table = false;
        while (hp < trim_end && (*hp == ' ' || *hp == '\t'))
          hp++;
        const char *he = trim_end;
        while (he > hp && (he[-1] == '#' || he[-1] == ' ' || he[-1] == '\t'))
          he--;
        const char *htag = (level == 1)   ? "md-h1"
                           : (level == 2) ? "md-h2"
                           : (level == 3) ? "md-h3"
                                          : "md-h4";
        md_insert_inline(buffer, hp, he, htag, NULL);
        md_append(buffer, "\n", 1, htag, NULL);
        last_blank = false;
        cursor = nl ? nl + 1 : line_end;
        continue;
      }
    }

    /* Blockquote & GitHub alerts */
    if (*s == '>') {
      in_table = false;
      const char *qp = s + 1;
      if (qp < trim_end && *qp == ' ')
        qp++;
      if (qp == trim_end) {
        md_append(buffer, "▎\n", -1, "md-quote", NULL);
      } else if (trim_end - qp >= 6 && strncmp(qp, "[!NOTE]", 7) == 0) {
        md_append(buffer, "▎ ", -1, "md-quote", "md-alert-note");
        md_append(buffer, "NOTE\n", 5, "md-quote", "md-alert-note");
      } else if (trim_end - qp >= 5 && strncmp(qp, "[!TIP]", 6) == 0) {
        md_append(buffer, "▎ ", -1, "md-quote", "md-alert-note");
        md_append(buffer, "TIP\n", 4, "md-quote", "md-alert-note");
      } else if (trim_end - qp >= 11 && strncmp(qp, "[!IMPORTANT]", 12) == 0) {
        md_append(buffer, "▎ ", -1, "md-quote", "md-alert-warn");
        md_append(buffer, "IMPORTANT\n", 10, "md-quote", "md-alert-warn");
      } else if (trim_end - qp >= 9 && strncmp(qp, "[!WARNING]", 10) == 0) {
        md_append(buffer, "▎ ", -1, "md-quote", "md-alert-warn");
        md_append(buffer, "WARNING\n", 8, "md-quote", "md-alert-warn");
      } else if (trim_end - qp >= 9 && strncmp(qp, "[!CAUTION]", 10) == 0) {
        md_append(buffer, "▎ ", -1, "md-quote", "md-alert-caution");
        md_append(buffer, "CAUTION\n", 8, "md-quote", "md-alert-caution");
      } else {
        md_append(buffer, "▎ ", -1, "md-quote", NULL);
        md_insert_inline(buffer, qp, trim_end, "md-quote", NULL);
        md_append(buffer, "\n", 1, "md-quote", NULL);
      }
      last_blank = false;
      cursor = nl ? nl + 1 : line_end;
      continue;
    }

    /* Markdown Table */
    if (*s == '|' && memchr(s + 1, '|', (size_t)(trim_end - (s + 1))) != NULL) {
      if (md_is_table_sep(s, trim_end)) {
        in_table = true;
      } else {
        md_append_table_line(buffer, s, trim_end, !in_table);
        in_table = true;
        last_blank = false;
      }
      cursor = nl ? nl + 1 : line_end;
      continue;
    }
    in_table = false;

    /* Unordered list item: *, -, + */
    if ((s + 1 < trim_end) && (*s == '*' || *s == '-' || *s == '+') &&
        (s[1] == ' ' || s[1] == '\t')) {
      const char *bp = s + 2;
      while (bp < trim_end && (*bp == ' ' || *bp == '\t'))
        bp++;
      const char *btag = indent >= 2 ? "md-bullet-2" : "md-bullet";
      md_append(buffer, indent >= 2 ? "◦  " : "•  ", -1, btag, NULL);
      md_insert_inline(buffer, bp, trim_end, btag, NULL);
      md_append(buffer, "\n", 1, btag, NULL);
      last_blank = false;
      cursor = nl ? nl + 1 : line_end;
      continue;
    }

    /* Ordered list item: 1. or 1\. */
    if (*s >= '0' && *s <= '9') {
      const char *np = s;
      while (np < trim_end && *np >= '0' && *np <= '9')
        np++;
      const char *after_num = np;
      if (np + 1 < trim_end && np[0] == '\\' && np[1] == '.')
        np += 2;
      else if (np < trim_end && np[0] == '.')
        np += 1;
      if (np > after_num && np < trim_end && (*np == ' ' || *np == '\t')) {
        const char *lp = np + 1;
        while (lp < trim_end && (*lp == ' ' || *lp == '\t'))
          lp++;
        const char *btag = indent >= 2 ? "md-bullet-2" : "md-bullet";
        md_append(buffer, s, (int)(after_num - s), btag, "md-bold");
        md_append(buffer, ". ", 2, btag, "md-bold");
        md_insert_inline(buffer, lp, trim_end, btag, NULL);
        md_append(buffer, "\n", 1, btag, NULL);
        last_blank = false;
        cursor = nl ? nl + 1 : line_end;
        continue;
      }
    }

    /* Normal paragraph line */
    md_insert_inline(buffer, s, trim_end, "md-para", NULL);
    md_append(buffer, "\n", 1, "md-para", NULL);
    last_blank = false;
    cursor = nl ? nl + 1 : line_end;
  }

  g_free(safe);
  text_view_scroll_top(view, buffer);
}

void control_text_view_scroll_end(gtkWIDGET *widget) {
  if (!widget || !GTK_IS_TEXT_VIEW(UI_INTERNAL_WIDGET(widget)))
    return;
  GtkTextView *view = GTK_TEXT_VIEW(UI_INTERNAL_WIDGET(widget));
  GtkTextBuffer *buffer = gtk_text_view_get_buffer(view);
  GtkTextIter end;
  gtk_text_buffer_get_end_iter(buffer, &end);
  gtk_text_view_scroll_to_iter(view, &end, 0.0, false, 0.0, 1.0);
}

gtkWIDGET *control_scrolled_new(gtkWIDGET *child) {
  GtkWidget *scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                 GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
  gtk_widget_set_hexpand(scroll, true);
  gtk_widget_set_vexpand(scroll, true);
  if (child)
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll),
                                  UI_INTERNAL_WIDGET(child));
  return (gtkWIDGET *)scroll;
}

gtkWIDGET *control_expander_new(const char *label, gtkWIDGET *child) {
  GtkWidget *exp = gtk_expander_new(label ? label : "");
  gtk_widget_add_css_class(exp, "x3d-raw-log-expander");
  gtk_widget_set_hexpand(exp, true);
  gtk_expander_set_expanded(GTK_EXPANDER(exp), false);
  if (child)
    gtk_expander_set_child(GTK_EXPANDER(exp), UI_INTERNAL_WIDGET(child));
  return (gtkWIDGET *)exp;
}

static int slider_clamp_snap(GtkRange *range, int raw) {
  GtkAdjustment *adjustment = gtk_range_get_adjustment(range);
  int minimum = (int)llround(gtk_adjustment_get_lower(adjustment));
  int maximum = (int)llround(gtk_adjustment_get_upper(adjustment));
  int step =
      MAX(1, (int)llround(gtk_adjustment_get_step_increment(adjustment)));
  int value = CLAMP(raw, minimum, maximum);
  if (step > 1)
    value = CLAMP(minimum +
                      ((value - minimum + step / 2) / step) * step,
                  minimum, maximum);
  return value;
}

void control_slider_set_bounds(sliderSTATE *slider, double minimum, double maximum,
                          double step) {
  if (!slider || maximum <= minimum)
    return;
  GtkAdjustment *adjustment = gtk_range_get_adjustment(slider->range);
  gtk_adjustment_set_lower(adjustment, minimum);
  gtk_adjustment_set_upper(adjustment, maximum);
  gtk_adjustment_set_step_increment(adjustment, step > 0.0 ? step : 1.0);
}

void control_slider_set_value(sliderSTATE *slider, double value) {
  if (!slider)
    return;
  int clean = slider_clamp_snap(slider->range, (int)llround(value));
  slider->syncing = true;
  gtk_range_set_value(slider->range, (double)clean);
  char text[32];
  g_snprintf(text, sizeof(text), "%d", clean);
  gtk_editable_set_text(slider->entry, text);
  slider->syncing = false;
}

int control_slider_get_int(sliderSTATE *slider) {
  if (!slider)
    return 0;
  int fallback = (int)llround(gtk_range_get_value(slider->range));
  const char *text = gtk_editable_get_text(slider->entry);
  char *end = NULL;
  long parsed = text && text[0] ? strtol(text, &end, 10) : fallback;
  if (end == text)
    parsed = fallback;
  int clean = slider_clamp_snap(slider->range, (int)parsed);
  control_slider_set_value(slider, clean);
  return clean;
}

static void on_slider_range_changed(GtkRange *range, gpointer userdata) {
  sliderSTATE *slider = userdata;
  if (!slider || slider->syncing)
    return;
  int clean =
      slider_clamp_snap(range, (int)llround(gtk_range_get_value(range)));
  slider->syncing = true;
  if ((int)llround(gtk_range_get_value(range)) != clean)
    gtk_range_set_value(range, (double)clean);
  char text[32];
  g_snprintf(text, sizeof(text), "%d", clean);
  gtk_editable_set_text(slider->entry, text);
  slider->syncing = false;
}

static void on_slider_entry_activate(GtkEntry *entry, gpointer userdata) {
  (void)entry;
  sliderSTATE *slider = userdata;
  if (slider && !slider->syncing)
    (void)control_slider_get_int(slider);
}

static void on_slider_focus_leave(GtkEventControllerFocus *focus,
                                  gpointer userdata) {
  (void)focus;
  sliderSTATE *slider = userdata;
  if (slider && !slider->syncing)
    (void)control_slider_get_int(slider);
}

sliderSTATE *control_slider_new(double minimum, double maximum, double step,
                        double initial, const char *unit) {
  if (maximum <= minimum)
    return NULL;
  sliderSTATE *slider = g_new0(sliderSTATE, 1);
  slider->root = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_valign(slider->root, GTK_ALIGN_CENTER);
  GtkWidget *scale =
      gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, minimum, maximum,
                               step > 0.0 ? step : 1.0);
  gtk_scale_set_draw_value(GTK_SCALE(scale), false);
  gtk_widget_set_size_request(scale, 64, -1);
  gtk_widget_set_hexpand(scale, true);
  GtkWidget *entry = gtk_entry_new();
  gtk_editable_set_width_chars(GTK_EDITABLE(entry), 4);
  gtk_editable_set_max_width_chars(GTK_EDITABLE(entry), 6);
  gtk_entry_set_alignment(GTK_ENTRY(entry), 1.0f);
  gtk_entry_set_input_purpose(GTK_ENTRY(entry), GTK_INPUT_PURPOSE_DIGITS);
  slider->range = GTK_RANGE(scale);
  slider->entry = GTK_EDITABLE(entry);
  g_object_set_data(G_OBJECT(slider->range), "ui-slider", slider);
  g_object_set_data_full(G_OBJECT(slider->root), "ui-slider", slider,
                         g_free);
  g_signal_connect(scale, "value-changed",
                   G_CALLBACK(on_slider_range_changed), slider);
  g_signal_connect(entry, "activate", G_CALLBACK(on_slider_entry_activate),
                   slider);
  GtkEventController *focus = gtk_event_controller_focus_new();
  g_signal_connect(focus, "leave", G_CALLBACK(on_slider_focus_leave), slider);
  gtk_widget_add_controller(entry, focus);
  control_slider_set_value(slider, initial);
  gtk_box_append(GTK_BOX(slider->root), scale);
  gtk_box_append(GTK_BOX(slider->root), entry);
  if (unit && unit[0]) {
    GtkWidget *unit_label = gtk_label_new(unit);
    gtk_widget_add_css_class(unit_label, "x3d-gpu-subtitle");
    gtk_label_set_xalign(GTK_LABEL(unit_label), 0.0f);
    gtk_label_set_width_chars(GTK_LABEL(unit_label), 3);
    gtk_box_append(GTK_BOX(slider->root), unit_label);
  }
  return slider;
}

gtkWIDGET *control_slider_widget(sliderSTATE *slider) {
  return slider ? (gtkWIDGET *)slider->root : NULL;
}

GtkRange *control_slider_native_range(const sliderSTATE *slider) {
  return slider ? slider->range : NULL;
}

sliderSTATE *control_slider_from_native_range(GtkRange *range) {
  return range ? g_object_get_data(G_OBJECT(range), "ui-slider") : NULL;
}

gtkWIDGET *control_form_row_new(const char *title, const char *subtitle,
                          gtkWIDGET *control) {
  GtkWidget *native_ctrl = control ? UI_INTERNAL_WIDGET(control) : NULL;
  bool stacked = native_ctrl &&
                 g_object_get_data(G_OBJECT(native_ctrl), "ui-slider") != NULL;

  GtkWidget *row = gtk_box_new(
      stacked ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL,
      stacked ? 6 : 10);
  gtk_widget_add_css_class(row, "x3d-form-row");
  gtk_widget_set_hexpand(row, TRUE);

  GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
  gtk_widget_set_hexpand(text, TRUE);
  gtk_widget_set_valign(text, GTK_ALIGN_CENTER);
  if (!stacked)
    gtk_widget_set_size_request(text, 130, -1);

  GtkWidget *title_label = gtk_label_new(title);
  gtk_label_set_xalign(GTK_LABEL(title_label), 0.0f);
  label_prevent_word_break(GTK_LABEL(title_label));
  gtk_box_append(GTK_BOX(text), title_label);
  if (subtitle && subtitle[0]) {
    GtkWidget *subtitle_label = gtk_label_new(subtitle);
    gtk_label_set_xalign(GTK_LABEL(subtitle_label), 0.0f);
    label_prevent_word_break(GTK_LABEL(subtitle_label));
    gtk_widget_add_css_class(subtitle_label, "x3d-gpu-subtitle");
    gtk_box_append(GTK_BOX(text), subtitle_label);
  }
  gtk_box_append(GTK_BOX(row), text);
  if (native_ctrl) {
    gtk_widget_set_valign(native_ctrl, GTK_ALIGN_CENTER);
    if (stacked) {
      gtk_widget_set_hexpand(native_ctrl, TRUE);
    } else if (GTK_IS_DROP_DOWN(native_ctrl)) {
      gtk_widget_set_hexpand(native_ctrl, FALSE);
      gtk_widget_set_halign(native_ctrl, GTK_ALIGN_END);
      gtk_widget_set_size_request(native_ctrl, 140, -1);
    }
    gtk_box_append(GTK_BOX(row), native_ctrl);
  }
  return (gtkWIDGET *)row;
}

static void sync_live_toggle_label(GtkToggleButton *button, gpointer userdata) {
  (void)userdata;
  gtk_button_set_label(GTK_BUTTON(button),
                       gtk_toggle_button_get_active(button) ? "ON" : "OFF");
}

gtkWIDGET *control_live_toggle_row_new(const char *title, const char *subtitle,
                                 gtkWIDGET **toggle_out) {
  GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_widget_add_css_class(row, "x3d-live-row");
  gtk_widget_set_hexpand(row, TRUE);
  GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
  gtk_widget_set_hexpand(text, TRUE);
  gtk_widget_set_valign(text, GTK_ALIGN_CENTER);
  GtkWidget *title_label = gtk_label_new(title);
  gtk_label_set_xalign(GTK_LABEL(title_label), 0.0f);
  gtk_label_set_wrap(GTK_LABEL(title_label), TRUE);
  gtk_widget_add_css_class(title_label, "x3d-accent");
  gtk_box_append(GTK_BOX(text), title_label);
  if (subtitle && subtitle[0]) {
    GtkWidget *subtitle_label = gtk_label_new(subtitle);
    gtk_label_set_xalign(GTK_LABEL(subtitle_label), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(subtitle_label), TRUE);
    gtk_widget_add_css_class(subtitle_label, "x3d-gpu-subtitle");
    gtk_box_append(GTK_BOX(text), subtitle_label);
  }

  GtkWidget *toggle = GTK_WIDGET(control_toggle_new("OFF"));
  gtk_widget_set_size_request(toggle, 76, -1);
  g_signal_connect(toggle, "toggled", G_CALLBACK(sync_live_toggle_label),
                   NULL);
  sync_live_toggle_label(GTK_TOGGLE_BUTTON(toggle), NULL);
  gtk_widget_set_valign(toggle, GTK_ALIGN_CENTER);
  gtk_box_append(GTK_BOX(row), text);
  gtk_box_append(GTK_BOX(row), toggle);
  if (toggle_out)
    *toggle_out = (gtkWIDGET *)toggle;
  return (gtkWIDGET *)row;
}

gtkWIDGET *control_subsection_label_new(const char *title) {
  GtkWidget *label = gtk_label_new(title);
  gtk_widget_add_css_class(label, "x3d-subsection-title");
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  return (gtkWIDGET *)label;
}

gtkWIDGET *control_page_header_new(const char *title) {
  GtkWidget *label = gtk_label_new(title);
  gtk_widget_add_css_class(label, "x3d-page-title");
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  return (gtkWIDGET *)label;
}

gtkWIDGET *control_page_box_new(gtkWIDGET *stack, const char *page_name,
                          const char *title) {
  if (!stack || !GTK_IS_STACK(stack) || !page_name || !page_name[0])
    return NULL;
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
  gtk_widget_set_hexpand(box, TRUE);
  gtk_widget_set_vexpand(box, TRUE);
  if (title)
    gtk_box_append(GTK_BOX(box), UI_INTERNAL_WIDGET(control_page_header_new(title)));
  if (strcmp(page_name, "ycruncher") == 0) {
    gtk_stack_add_named(GTK_STACK(stack), box, page_name);
  } else {
    GtkWidget *clamp = adw_clamp_new();
    adw_clamp_set_maximum_size(ADW_CLAMP(clamp), 1360);
    adw_clamp_set_tightening_threshold(ADW_CLAMP(clamp), 1080);
    gtk_widget_set_hexpand(clamp, TRUE);
    gtk_widget_set_vexpand(clamp, TRUE);
    adw_clamp_set_child(ADW_CLAMP(clamp), box);
    gtk_stack_add_named(GTK_STACK(stack), clamp, page_name);
  }
  return (gtkWIDGET *)box;
}

void widget_append(gtkWIDGET *parent, gtkWIDGET *child) {
  if (!parent || !child)
    return;
  GtkWidget *native_parent = UI_INTERNAL_WIDGET(parent);
  if (g_object_get_data(G_OBJECT(native_parent), "x3d-card-grid")) {
    control_card_grid_append(parent, child);
    return;
  }
  if (GTK_IS_BOX(native_parent))
    gtk_box_append(GTK_BOX(native_parent), UI_INTERNAL_WIDGET(child));
  else if (GTK_IS_GRID(native_parent))
    gtk_grid_attach(GTK_GRID(native_parent), UI_INTERNAL_WIDGET(child), 0, 0, 1,
                    1);
  else if (GTK_IS_SCROLLED_WINDOW(native_parent))
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(native_parent),
                                  UI_INTERNAL_WIDGET(child));
}

void widget_set_visible(gtkWIDGET *widget, bool visible) {
  if (widget)
    gtk_widget_set_visible(UI_INTERNAL_WIDGET(widget), visible);
}

void widget_set_sensitive(gtkWIDGET *widget, bool sensitive) {
  if (widget)
    gtk_widget_set_sensitive(UI_INTERNAL_WIDGET(widget), sensitive);
}

void widget_set_tooltip(gtkWIDGET *widget, const char *text) {
  if (widget)
    gtk_widget_set_tooltip_text(UI_INTERNAL_WIDGET(widget),
                                (text && text[0]) ? text : NULL);
}

void widget_set_text(gtkWIDGET *widget, const char *text) {
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  const char *value = text ? text : "";
  if (!native)
    return;
  if (GTK_IS_LABEL(native))
    gtk_label_set_text(GTK_LABEL(native), value);
  else if (GTK_IS_EDITABLE(native))
    gtk_editable_set_text(GTK_EDITABLE(native), value);
  else if (GTK_IS_BUTTON(native)) {
    GtkWidget *lbl = g_object_get_data(G_OBJECT(native), "x3d-btn-label");
    if (lbl && GTK_IS_LABEL(lbl))
      gtk_label_set_text(GTK_LABEL(lbl), value);
    else
      gtk_button_set_label(GTK_BUTTON(native), value);
  }
  else if (GTK_IS_TEXT_VIEW(native)) {
    GtkTextBuffer *buffer =
        gtk_text_view_get_buffer(GTK_TEXT_VIEW(native));
    gtk_text_buffer_set_text(buffer, value, -1);
  }
}

bool widget_get_text(const gtkWIDGET *widget, char *out, size_t out_size) {
  if (!out || out_size == 0)
    return false;
  out[0] = '\0';
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  if (!native)
    return false;
  const char *text = NULL;
  char *owned = NULL;
  if (GTK_IS_LABEL(native))
    text = gtk_label_get_text(GTK_LABEL(native));
  else if (GTK_IS_EDITABLE(native))
    text = gtk_editable_get_text(GTK_EDITABLE(native));
  else if (GTK_IS_BUTTON(native)) {
    GtkWidget *lbl = g_object_get_data(G_OBJECT(native), "x3d-btn-label");
    text = (lbl && GTK_IS_LABEL(lbl)) ? gtk_label_get_text(GTK_LABEL(lbl))
                                      : gtk_button_get_label(GTK_BUTTON(native));
  }
  else if (GTK_IS_TEXT_VIEW(native)) {
    GtkTextBuffer *buffer =
        gtk_text_view_get_buffer(GTK_TEXT_VIEW(native));
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    owned = gtk_text_buffer_get_text(buffer, &start, &end, false);
    text = owned;
  }
  if (!text) {
    g_free(owned);
    return false;
  }
  g_strlcpy(out, text, out_size);
  g_free(owned);
  return true;
}

void widget_set_active(gtkWIDGET *widget, bool active) {
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  if (!native)
    return;
  if (GTK_IS_TOGGLE_BUTTON(native))
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(native), active);
  else if (GTK_IS_CHECK_BUTTON(native))
    gtk_check_button_set_active(GTK_CHECK_BUTTON(native), active);
  else if (GTK_IS_SWITCH(native))
    gtk_switch_set_active(GTK_SWITCH(native), active);
}

bool widget_get_active(const gtkWIDGET *widget) {
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  if (native && GTK_IS_TOGGLE_BUTTON(native))
    return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(native));
  if (native && GTK_IS_CHECK_BUTTON(native))
    return gtk_check_button_get_active(GTK_CHECK_BUTTON(native));
  if (native && GTK_IS_SWITCH(native))
    return gtk_switch_get_active(GTK_SWITCH(native));
  return false;
}

void widget_set_int(gtkWIDGET *widget, int value) {
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  if (!native)
    return;
  if (GTK_IS_SPIN_BUTTON(native))
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(native), (double)value);
  else if (GTK_IS_RANGE(native))
    gtk_range_set_value(GTK_RANGE(native), (double)value);
}

int widget_get_int(const gtkWIDGET *widget) {
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  if (native && GTK_IS_SPIN_BUTTON(native))
    return (int)llround(gtk_spin_button_get_value(GTK_SPIN_BUTTON(native)));
  if (native && GTK_IS_RANGE(native))
    return (int)llround(gtk_range_get_value(GTK_RANGE(native)));
  return 0;
}

void widget_set_selected(gtkWIDGET *widget, unsigned index) {
  if (widget && GTK_IS_DROP_DOWN(widget))
    gtk_drop_down_set_selected(GTK_DROP_DOWN(widget), index);
}

unsigned widget_get_selected(const gtkWIDGET *widget) {
  GtkWidget *native = UI_INTERNAL_WIDGET((gtkWIDGET *)widget);
  if (!native || !GTK_IS_DROP_DOWN(native))
    return 0;
  guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(native));
  return selected == GTK_INVALID_LIST_POSITION ? 0 : selected;
}

static GtkAlign to_gtk_align(controlALIGN align) {
  switch (align) {
  case CONTROL_ALIGN_START:
    return GTK_ALIGN_START;
  case CONTROL_ALIGN_END:
    return GTK_ALIGN_END;
  case CONTROL_ALIGN_CENTER:
    return GTK_ALIGN_CENTER;
  case CONTROL_ALIGN_FILL:
  default:
    return GTK_ALIGN_FILL;
  }
}

void widget_set_css_class(gtkWIDGET *widget, const char *css_class) {
  if (widget && css_class && css_class[0])
    gtk_widget_add_css_class(UI_INTERNAL_WIDGET(widget), css_class);
}

void widget_remove_css_class(gtkWIDGET *widget, const char *css_class) {
  if (widget && css_class && css_class[0])
    gtk_widget_remove_css_class(UI_INTERNAL_WIDGET(widget), css_class);
}

void widget_set_size_request(gtkWIDGET *widget, int width, int height) {
  if (widget)
    gtk_widget_set_size_request(UI_INTERNAL_WIDGET(widget), width, height);
}

void widget_set_align(gtkWIDGET *widget, controlALIGN halign,
                      controlALIGN valign) {
  if (!widget)
    return;
  gtk_widget_set_halign(UI_INTERNAL_WIDGET(widget), to_gtk_align(halign));
  gtk_widget_set_valign(UI_INTERNAL_WIDGET(widget), to_gtk_align(valign));
}

void widget_set_margins(gtkWIDGET *widget, int start, int end, int top,
                        int bottom) {
  if (!widget)
    return;
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  gtk_widget_set_margin_start(native, start);
  gtk_widget_set_margin_end(native, end);
  gtk_widget_set_margin_top(native, top);
  gtk_widget_set_margin_bottom(native, bottom);
}

void widget_set_expand(gtkWIDGET *widget, bool horizontal, bool vertical) {
  if (!widget)
    return;
  gtk_widget_set_hexpand(UI_INTERNAL_WIDGET(widget), horizontal);
  gtk_widget_set_vexpand(UI_INTERNAL_WIDGET(widget), vertical);
}

static void on_generic_clicked(GtkWidget *widget, gpointer userdata) {
  widgetCALLBACK_CONTEXT *context = userdata;
  if (context && context->callback)
    context->callback((gtkWIDGET *)widget, context->userdata);
}

static void on_generic_changed(GtkWidget *widget, gpointer userdata) {
  widgetCALLBACK_CONTEXT *context = userdata;
  if (context && context->callback)
    context->callback((gtkWIDGET *)widget, context->userdata);
}

static void on_generic_notified(GObject *object, GParamSpec *spec,
                                gpointer userdata) {
  (void)spec;
  widgetCALLBACK_CONTEXT *context = userdata;
  if (context && context->callback)
    context->callback((gtkWIDGET *)object, context->userdata);
}

static widgetCALLBACK_CONTEXT *new_widget_callback(widgetCALLBACK callback,
                                                     void *userdata) {
  widgetCALLBACK_CONTEXT *context = g_new0(widgetCALLBACK_CONTEXT, 1);
  context->callback = callback;
  context->userdata = userdata;
  return context;
}

void widget_connect_clicked(gtkWIDGET *widget, widgetCALLBACK callback,
                               void *userdata) {
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  if (!native || !GTK_IS_BUTTON(native) || !callback)
    return;
  widgetCALLBACK_CONTEXT *context =
      new_widget_callback(callback, userdata);
  g_signal_connect_data(native, "clicked", G_CALLBACK(on_generic_clicked),
                        context, free_callback_context, 0);
}

void widget_connect_changed(gtkWIDGET *widget, widgetCALLBACK callback,
                               void *userdata) {
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  if (!native || !callback)
    return;
  sliderSTATE *slider =
      g_object_get_data(G_OBJECT(native), "ui-slider");
  if (slider) {
    widgetCALLBACK_CONTEXT *range_context =
        new_widget_callback(callback, userdata);
    widgetCALLBACK_CONTEXT *entry_context =
        new_widget_callback(callback, userdata);
    g_signal_connect_data(slider->range, "value-changed",
                          G_CALLBACK(on_generic_changed), range_context,
                          free_callback_context, 0);
    g_signal_connect_data(G_OBJECT(slider->entry), "changed",
                          G_CALLBACK(on_generic_changed), entry_context,
                          free_callback_context, 0);
    return;
  }
  widgetCALLBACK_CONTEXT *context =
      new_widget_callback(callback, userdata);
  if (GTK_IS_TOGGLE_BUTTON(native) || GTK_IS_CHECK_BUTTON(native))
    g_signal_connect_data(native, "toggled",
                          G_CALLBACK(on_generic_changed), context,
                          free_callback_context, 0);
  else if (GTK_IS_DROP_DOWN(native))
    g_signal_connect_data(native, "notify::selected",
                          G_CALLBACK(on_generic_notified), context,
                          free_callback_context, 0);
  else if (GTK_IS_SPIN_BUTTON(native) || GTK_IS_RANGE(native))
    g_signal_connect_data(native, "value-changed",
                          G_CALLBACK(on_generic_changed), context,
                          free_callback_context, 0);
  else if (GTK_IS_EDITABLE(native))
    g_signal_connect_data(native, "changed",
                          G_CALLBACK(on_generic_changed), context,
                          free_callback_context, 0);
  else if (GTK_IS_SWITCH(native))
    g_signal_connect_data(native, "notify::active",
                          G_CALLBACK(on_generic_notified), context,
                          free_callback_context, 0);
  else {
    g_free(context);
  }
}

bool widget_tree_has_staged(const gtkWIDGET *root) {
  GtkWidget *native = UI_INTERNAL_WIDGET(root);
  if (!native || !gtk_widget_get_visible(native))
    return false;
  if (UI_IS_STAGED_WIDGET(native))
    return true;
  for (GtkWidget *child = gtk_widget_get_first_child(native); child;
       child = gtk_widget_get_next_sibling(child)) {
    if (widget_tree_has_staged((const gtkWIDGET *)child))
      return true;
  }
  return false;
}

bool widget_tree_has_dirty(const gtkWIDGET *root) {
  GtkWidget *native = UI_INTERNAL_WIDGET(root);
  if (!native || !gtk_widget_get_visible(native))
    return false;
  if (UI_IS_STAGED_WIDGET(native))
    return UI_STAGED_WIDGET(native)->dirty;
  for (GtkWidget *child = gtk_widget_get_first_child(native); child;
       child = gtk_widget_get_next_sibling(child)) {
    if (widget_tree_has_dirty((const gtkWIDGET *)child))
      return true;
  }
  return false;
}

bool widget_tree_apply_dirty(gtkWIDGET *root) {
  GtkWidget *native = UI_INTERNAL_WIDGET(root);
  if (!native || !gtk_widget_get_visible(native))
    return true;
  if (UI_IS_STAGED_WIDGET(native)) {
    if (UI_STAGED_WIDGET(native)->dirty)
      return staged_apply(root);
    return true;
  }
  bool all_ok = true;
  for (GtkWidget *child = gtk_widget_get_first_child(native); child;
       child = gtk_widget_get_next_sibling(child)) {
    if (!widget_tree_apply_dirty((gtkWIDGET *)child))
      all_ok = false;
  }
  return all_ok;
}

void widget_tree_cancel_dirty(gtkWIDGET *root) {
  GtkWidget *native = UI_INTERNAL_WIDGET(root);
  if (!native || !gtk_widget_get_visible(native))
    return;
  if (UI_IS_STAGED_WIDGET(native)) {
    if (UI_STAGED_WIDGET(native)->dirty)
      staged_cancel(root);
    return;
  }
  for (GtkWidget *child = gtk_widget_get_first_child(native); child;
       child = gtk_widget_get_next_sibling(child))
    widget_tree_cancel_dirty((gtkWIDGET *)child);
}

void widget_tree_default_all(gtkWIDGET *root) {
  GtkWidget *native = UI_INTERNAL_WIDGET(root);
  if (!native || !gtk_widget_get_visible(native))
    return;
  if (UI_IS_STAGED_WIDGET(native)) {
    staged_default(root);
    return;
  }
  for (GtkWidget *child = gtk_widget_get_first_child(native); child;
       child = gtk_widget_get_next_sibling(child))
    widget_tree_default_all((gtkWIDGET *)child);
}

void widget_tree_connect_dirty(gtkWIDGET *root, widgetCALLBACK callback,
                           void *userdata) {
  GtkWidget *native = UI_INTERNAL_WIDGET(root);
  if (!native || !callback)
    return;
  if (UI_IS_STAGED_WIDGET(native)) {
    staged_connect_dirty(root, callback, userdata);
    return;
  }
  for (GtkWidget *child = gtk_widget_get_first_child(native); child;
       child = gtk_widget_get_next_sibling(child))
    widget_tree_connect_dirty((gtkWIDGET *)child, callback, userdata);
}