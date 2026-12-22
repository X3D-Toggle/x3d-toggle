#include "api_internal.h"
#include "libc.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct {
  dialogACTION *actions;
  dialogCHOICE *choices;
  size_t action_count;
  dialogCALLBACK callback;
  void *userdata;
  destroyCALLBACK destroy;
} dialogCONTEXT;

static dialogEXTERNAL_CALLBACK external_dialog_callback;
static void *external_dialog_userdata;

static void dialog_context_free(gpointer userdata, GClosure *closure) {
  (void)closure;
  dialogCONTEXT *context = userdata;
  if (!context)
    return;
  if (context->destroy)
    context->destroy(context->userdata);
  for (size_t i = 0; i < context->action_count; i++) {
    g_free((void *)context->actions[i].id);
    g_free((void *)context->actions[i].label);
  }
  g_free(context->actions);
  g_free(context->choices);
  g_free(context);
}

static void on_dialog_response(AdwAlertDialog *dialog, const char *response,
                               gpointer userdata) {
  (void)dialog;
  dialogCONTEXT *context = userdata;
  if (!context || !context->callback)
    return;
  dialogCHOICE choice = DIALOG_CANCEL;
  for (size_t i = 0; i < context->action_count; i++) {
    if (g_strcmp0(response, context->actions[i].id) == 0) {
      choice = context->choices[i];
      break;
    }
  }
  context->callback(choice, context->userdata);
}

gtkWINDOW *window_new(gtkWINDOW *parent, const char *title, int width,
                        int height, bool modal, gtkWIDGET **content_out) {
  if (width <= 0 || height <= 0)
    return NULL;
  GtkWidget *window = adw_window_new();
  if (!window)
    return NULL;
  gtk_widget_add_css_class(window, "x3d-main-window");
  gtk_window_set_title(GTK_WINDOW(window), title ? title : "");
  gtk_window_set_default_size(GTK_WINDOW(window), width, height);
  gtk_window_set_modal(GTK_WINDOW(window), modal);
  gtk_window_set_destroy_with_parent(GTK_WINDOW(window), true);
  if (parent)
    gtk_window_set_transient_for(GTK_WINDOW(window),
                                 UI_INTERNAL_WINDOW(parent));

  GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  GtkWidget *header = adw_header_bar_new();
  GtkWidget *header_label = gtk_label_new(title ? title : "");
  gtk_widget_add_css_class(header_label, "x3d-accent");
  adw_header_bar_set_title_widget(ADW_HEADER_BAR(header), header_label);
  gtk_box_append(GTK_BOX(outer), header);

  GtkWidget *scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                 GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_widget_set_vexpand(scroll, true);
  gtk_widget_set_hexpand(scroll, true);

  GtkWidget *body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
  gtk_widget_set_margin_start(body, 20);
  gtk_widget_set_margin_end(body, 20);
  gtk_widget_set_margin_top(body, 16);
  gtk_widget_set_margin_bottom(body, 18);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), body);
  gtk_box_append(GTK_BOX(outer), scroll);
  adw_window_set_content(ADW_WINDOW(window), outer);

  if (content_out)
    *content_out = (gtkWIDGET *)body;
  return (gtkWINDOW *)window;
}

gtkWINDOW *window_new_with_header_widget(gtkWINDOW *parent, const char *title,
                                         int width, int height, bool modal,
                                         gtkWIDGET *title_widget,
                                         gtkWIDGET **content_out) {
  if (width <= 0 || height <= 0)
    return NULL;
  GtkWidget *window = adw_window_new();
  if (!window)
    return NULL;
  gtk_widget_add_css_class(window, "x3d-main-window");
  gtk_window_set_title(GTK_WINDOW(window), title ? title : "");
  gtk_window_set_default_size(GTK_WINDOW(window), width, height);
  gtk_window_set_modal(GTK_WINDOW(window), modal);
  gtk_window_set_destroy_with_parent(GTK_WINDOW(window), true);
  if (parent)
    gtk_window_set_transient_for(GTK_WINDOW(window),
                                 UI_INTERNAL_WINDOW(parent));

  GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  GtkWidget *header = adw_header_bar_new();
  if (title_widget) {
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(header),
                                    UI_INTERNAL_WIDGET(title_widget));
  } else {
    GtkWidget *header_label = gtk_label_new(title ? title : "");
    gtk_widget_add_css_class(header_label, "x3d-accent");
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(header), header_label);
  }
  gtk_box_append(GTK_BOX(outer), header);

  GtkWidget *body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  gtk_widget_set_hexpand(body, true);
  gtk_widget_set_vexpand(body, true);
  gtk_widget_set_margin_start(body, 16);
  gtk_widget_set_margin_end(body, 16);
  gtk_widget_set_margin_top(body, 12);
  gtk_widget_set_margin_bottom(body, 16);
  gtk_box_append(GTK_BOX(outer), body);
  adw_window_set_content(ADW_WINDOW(window), outer);

  if (content_out)
    *content_out = (gtkWIDGET *)body;
  return (gtkWINDOW *)window;
}

void window_set_default_action(gtkWINDOW *window, gtkWIDGET *button) {
  if (window && button)
    gtk_window_set_default_widget(UI_INTERNAL_WINDOW(window),
                                  UI_INTERNAL_WIDGET(button));
}

#define TELEMETRY_HIST_LEN 60

typedef struct {
  telemetryVISUAL_METRIC spec;
  double pct;
} visualMETRIC_ENTRY;

typedef struct {
  telemetryVISUAL_SAMPLER sampler;
  telemetrySCOPE_CALLBACK on_scope_changed;
  void *userdata;
  destroyCALLBACK destroy;
  guint mode_idx;
  GtkWidget *stack;
  GtkWidget *lbl_text;
  GtkWidget *lbl_subtitle;
  GtkWidget *drawing_area;
  guint metric_count;
  visualMETRIC_ENTRY metrics[TELEMETRY_VISUAL_MAX_METRICS];
  double hist[TELEMETRY_VISUAL_MAX_METRICS][TELEMETRY_HIST_LEN];
  guint hist_count;
  guint hist_head;
  guint timer_id;
} visualCONTEXT;

static const double k_visual_colors[TELEMETRY_VISUAL_MAX_METRICS][3] = {
    {0.910, 0.380, 0.102}, /* #e8611a Ryzen Orange */
    {0.239, 0.682, 0.914}, /* #3daee9 Plasma Cyan  */
    {0.290, 0.871, 0.502}, /* #4ade80 Emerald      */
    {0.961, 0.620, 0.043}, /* #f59e0b Amber Gold   */
    {0.655, 0.545, 0.980}, /* #a78bfa Violet       */
    {0.973, 0.443, 0.443}  /* #f87171 Coral Red    */
};

static gboolean visual_poll_cb(gpointer data) {
  visualCONTEXT *ctx = data;
  if (!ctx || !ctx->sampler)
    return G_SOURCE_REMOVE;

  telemetryVISUAL_DATA sample;
  memset(&sample, 0, sizeof(sample));
  if (!ctx->sampler(&sample, ctx->userdata))
    return G_SOURCE_CONTINUE;

  if (sample.subtitle[0])
    gtk_label_set_text(GTK_LABEL(ctx->lbl_subtitle), sample.subtitle);

  size_t count = sample.metric_count;
  if (count > TELEMETRY_VISUAL_MAX_METRICS)
    count = TELEMETRY_VISUAL_MAX_METRICS;
  ctx->metric_count = (guint)count;
  for (size_t i = 0; i < count; i++) {
    ctx->metrics[i].spec = sample.metrics[i];
    double val = sample.metrics[i].value > 0.0 ? sample.metrics[i].value : 0.0;
    double max_val =
        sample.metrics[i].maximum > 0.0 ? sample.metrics[i].maximum : 100.0;
    ctx->metrics[i].spec.value = val;
    ctx->metrics[i].spec.maximum = max_val;
    ctx->metrics[i].pct = CLAMP(val / max_val, 0.0, 1.0);
    ctx->hist[i][ctx->hist_head] = ctx->metrics[i].pct;
  }
  ctx->hist_head = (ctx->hist_head + 1) % TELEMETRY_HIST_LEN;
  if (ctx->hist_count < TELEMETRY_HIST_LEN)
    ctx->hist_count++;

  if (sample.row_count > 0) {
    size_t rows = sample.row_count;
    if (rows > TELEMETRY_VISUAL_MAX_ROWS)
      rows = TELEMETRY_VISUAL_MAX_ROWS;
    controlKV_ROW kv[TELEMETRY_VISUAL_MAX_ROWS];
    for (size_t i = 0; i < rows; i++) {
      kv[i].key = sample.row_keys[i];
      kv[i].value = sample.row_values[i];
    }
    control_label_set_kv_rows((gtkWIDGET *)ctx->lbl_text, kv, rows, 0,
                              sample.key_column_width > 0
                                  ? sample.key_column_width
                                  : 14);
  }

  if (ctx->mode_idx != 0)
    gtk_widget_queue_draw(ctx->drawing_area);
  return G_SOURCE_CONTINUE;
}

static void draw_graph_mode(cairo_t *cr, const visualCONTEXT *ctx, double w,
                            double h) {
  const double pad_l = 44.0, pad_r = 16.0, pad_t = 44.0, pad_b = 26.0;
  double gw = w - pad_l - pad_r;
  double gh = h - pad_t - pad_b;
  if (gw < 40.0 || gh < 40.0)
    return;

  cairo_select_font_face(cr, "monospace", CAIRO_FONT_SLANT_NORMAL,
                         CAIRO_FONT_WEIGHT_BOLD);
  cairo_set_font_size(cr, 10.5);
  double lx = pad_l;
  double ly = 16.0;
  for (guint i = 0; i < ctx->metric_count; i++) {
    const telemetryVISUAL_METRIC *m = &ctx->metrics[i].spec;
    cairo_set_source_rgb(cr, k_visual_colors[i][0], k_visual_colors[i][1],
                         k_visual_colors[i][2]);
    cairo_rectangle(cr, lx, ly - 8.0, 9.0, 9.0);
    cairo_fill(cr);

    char item[64];
    snprintf(item, sizeof(item), "%s %.0f%s", m->name, m->value, m->unit);
    cairo_set_source_rgba(cr, 0.90, 0.92, 0.94, 0.95);
    cairo_move_to(cr, lx + 13.0, ly);
    cairo_show_text(cr, item);
    lx += (w - pad_l - pad_r) / 3.0;
    if ((i + 1) % 3 == 0) {
      lx = pad_l;
      ly += 16.0;
    }
  }

  cairo_set_line_width(cr, 1.0);
  cairo_set_font_size(cr, 10.0);
  for (int g = 0; g <= 4; g++) {
    double frac = (double)g / 4.0;
    double y = pad_t + gh * (1.0 - frac);
    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.10);
    cairo_move_to(cr, pad_l, y);
    cairo_line_to(cr, pad_l + gw, y);
    cairo_stroke(cr);

    char glbl[16];
    snprintf(glbl, sizeof(glbl), "%d%%", g * 25);
    cairo_set_source_rgba(cr, 0.72, 0.76, 0.80, 0.85);
    cairo_move_to(cr, 6.0, y + 3.5);
    cairo_show_text(cr, glbl);
  }

  if (ctx->hist_count < 2)
    return;

  guint n = ctx->hist_count;
  guint start = (ctx->hist_head + TELEMETRY_HIST_LEN - n) % TELEMETRY_HIST_LEN;

  cairo_new_path(cr);
  for (guint s = 0; s < n; s++) {
    guint slot = (start + s) % TELEMETRY_HIST_LEN;
    double x = pad_l + gw * ((double)s / (double)(TELEMETRY_HIST_LEN - 1));
    double y = pad_t + gh * (1.0 - ctx->hist[0][slot]);
    if (s == 0)
      cairo_move_to(cr, x, y);
    else
      cairo_line_to(cr, x, y);
  }
  double x_last =
      pad_l + gw * ((double)(n - 1) / (double)(TELEMETRY_HIST_LEN - 1));
  cairo_line_to(cr, x_last, pad_t + gh);
  cairo_line_to(cr, pad_l, pad_t + gh);
  cairo_close_path(cr);
  cairo_set_source_rgba(cr, k_visual_colors[0][0], k_visual_colors[0][1],
                        k_visual_colors[0][2], 0.16);
  cairo_fill(cr);

  for (guint i = 0; i < ctx->metric_count; i++) {
    cairo_set_source_rgba(cr, k_visual_colors[i][0], k_visual_colors[i][1],
                          k_visual_colors[i][2], (i == 0) ? 1.0 : 0.85);
    cairo_set_line_width(cr, (i == 0) ? 2.4 : 1.7);
    for (guint s = 0; s < n; s++) {
      guint slot = (start + s) % TELEMETRY_HIST_LEN;
      double x = pad_l + gw * ((double)s / (double)(TELEMETRY_HIST_LEN - 1));
      double y = pad_t + gh * (1.0 - ctx->hist[i][slot]);
      if (s == 0)
        cairo_move_to(cr, x, y);
      else
        cairo_line_to(cr, x, y);
    }
    cairo_stroke(cr);
  }
}

static void draw_pie_mode(cairo_t *cr, const visualCONTEXT *ctx, double w,
                          double h) {
  double cx = w * 0.34;
  double cy = h * 0.50;
  double r = MIN(w * 0.28, h * 0.40);
  if (r < 20.0 || ctx->metric_count == 0)
    return;

  double total = 0.0;
  for (guint i = 0; i < ctx->metric_count; i++)
    total += MAX(ctx->metrics[i].pct, 0.02);

  double ang = -M_PI / 2.0;
  for (guint i = 0; i < ctx->metric_count; i++) {
    double weight = MAX(ctx->metrics[i].pct, 0.02);
    double sweep = (weight / total) * (2.0 * M_PI);
    cairo_move_to(cr, cx, cy);
    cairo_arc(cr, cx, cy, r, ang, ang + sweep);
    cairo_close_path(cr);
    cairo_set_source_rgba(cr, k_visual_colors[i][0], k_visual_colors[i][1],
                          k_visual_colors[i][2], 0.90);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.08, 0.09, 0.11, 0.95);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);
    ang += sweep;
  }

  double lx = w * 0.64;
  double ly = cy - (double)ctx->metric_count * 16.0;
  cairo_select_font_face(cr, "monospace", CAIRO_FONT_SLANT_NORMAL,
                         CAIRO_FONT_WEIGHT_BOLD);
  cairo_set_font_size(cr, 11.5);
  for (guint i = 0; i < ctx->metric_count; i++) {
    const telemetryVISUAL_METRIC *m = &ctx->metrics[i].spec;
    double share = (MAX(ctx->metrics[i].pct, 0.02) / total) * 100.0;
    cairo_set_source_rgb(cr, k_visual_colors[i][0], k_visual_colors[i][1],
                         k_visual_colors[i][2]);
    cairo_rectangle(cr, lx, ly - 10.0, 12.0, 12.0);
    cairo_fill(cr);

    char txt[80];
    snprintf(txt, sizeof(txt), "%-11s %.1f%s (%.0f%%)", m->name, m->value,
             m->unit, share);
    cairo_set_source_rgba(cr, 0.92, 0.94, 0.96, 0.95);
    cairo_move_to(cr, lx + 18.0, ly);
    cairo_show_text(cr, txt);
    ly += 30.0;
  }
}

static void draw_chart_mode(cairo_t *cr, const visualCONTEXT *ctx, double w,
                            double h) {
  const double pad_l = 44.0, pad_r = 20.0, pad_t = 32.0, pad_b = 46.0;
  double gw = w - pad_l - pad_r;
  double gh = h - pad_t - pad_b;
  if (gw < 40.0 || gh < 40.0 || ctx->metric_count == 0)
    return;

  cairo_select_font_face(cr, "monospace", CAIRO_FONT_SLANT_NORMAL,
                         CAIRO_FONT_WEIGHT_BOLD);
  cairo_set_font_size(cr, 10.0);
  for (int g = 0; g <= 4; g++) {
    double frac = (double)g / 4.0;
    double y = pad_t + gh * (1.0 - frac);
    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.10);
    cairo_set_line_width(cr, 1.0);
    cairo_move_to(cr, pad_l, y);
    cairo_line_to(cr, pad_l + gw, y);
    cairo_stroke(cr);

    char glbl[16];
    snprintf(glbl, sizeof(glbl), "%d%%", g * 25);
    cairo_set_source_rgba(cr, 0.72, 0.76, 0.80, 0.85);
    cairo_move_to(cr, 6.0, y + 3.5);
    cairo_show_text(cr, glbl);
  }

  double slot_w = gw / (double)ctx->metric_count;
  double bar_w = MIN(slot_w * 0.56, 56.0);
  for (guint i = 0; i < ctx->metric_count; i++) {
    const telemetryVISUAL_METRIC *m = &ctx->metrics[i].spec;
    double cx = pad_l + slot_w * ((double)i + 0.5);
    double bh = MAX(gh * ctx->metrics[i].pct, 3.0);
    double bx = cx - bar_w * 0.5;
    double by = pad_t + gh - bh;

    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.05);
    cairo_rectangle(cr, bx, pad_t, bar_w, gh);
    cairo_fill(cr);

    cairo_set_source_rgba(cr, k_visual_colors[i][0], k_visual_colors[i][1],
                          k_visual_colors[i][2], 0.90);
    cairo_rectangle(cr, bx, by, bar_w, bh);
    cairo_fill(cr);

    char val_lbl[32];
    snprintf(val_lbl, sizeof(val_lbl), "%.0f%s", m->value, m->unit);
    cairo_text_extents_t ext;
    cairo_set_font_size(cr, 10.5);
    cairo_text_extents(cr, val_lbl, &ext);
    cairo_set_source_rgba(cr, 0.95, 0.96, 0.98, 0.95);
    cairo_move_to(cr, cx - ext.width * 0.5, by - 6.0);
    cairo_show_text(cr, val_lbl);

    cairo_set_font_size(cr, 10.0);
    cairo_text_extents(cr, m->name, &ext);
    cairo_set_source_rgba(cr, 0.78, 0.82, 0.86, 0.90);
    cairo_move_to(cr, cx - ext.width * 0.5, pad_t + gh + 18.0);
    cairo_show_text(cr, m->name);
  }
}

static void draw_breakdown_mode(cairo_t *cr, const visualCONTEXT *ctx, double w,
                                double h) {
  if (ctx->metric_count == 0)
    return;
  const double pad_x = 24.0;
  double row_h = (h - 24.0) / (double)ctx->metric_count;
  double bar_h = MIN(16.0, row_h * 0.34);

  cairo_select_font_face(cr, "monospace", CAIRO_FONT_SLANT_NORMAL,
                         CAIRO_FONT_WEIGHT_BOLD);
  for (guint i = 0; i < ctx->metric_count; i++) {
    const telemetryVISUAL_METRIC *m = &ctx->metrics[i].spec;
    double y0 = 16.0 + (double)i * row_h;

    cairo_set_font_size(cr, 11.5);
    cairo_set_source_rgba(cr, 0.92, 0.94, 0.96, 0.95);
    cairo_move_to(cr, pad_x, y0 + 13.0);
    cairo_show_text(cr, m->name);

    char rtxt[64];
    snprintf(rtxt, sizeof(rtxt), "%.1f / %.0f %s (%.0f%%)", m->value,
             m->maximum, m->unit, ctx->metrics[i].pct * 100.0);
    cairo_text_extents_t ext;
    cairo_text_extents(cr, rtxt, &ext);
    cairo_set_source_rgb(cr, k_visual_colors[i][0], k_visual_colors[i][1],
                         k_visual_colors[i][2]);
    cairo_move_to(cr, w - pad_x - ext.width, y0 + 13.0);
    cairo_show_text(cr, rtxt);

    double bw = w - 2.0 * pad_x;
    double by = y0 + 20.0;
    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.10);
    cairo_rectangle(cr, pad_x, by, bw, bar_h);
    cairo_fill(cr);

    cairo_set_source_rgba(cr, k_visual_colors[i][0], k_visual_colors[i][1],
                          k_visual_colors[i][2], 0.92);
    cairo_rectangle(cr, pad_x, by, MAX(bw * ctx->metrics[i].pct, 4.0), bar_h);
    cairo_fill(cr);
  }
}

static void draw_polygon_mode(cairo_t *cr, const visualCONTEXT *ctx, double w,
                              double h) {
  guint n = ctx->metric_count;
  if (n < 3)
    return;
  double cx = w * 0.50;
  double cy = h * 0.52;
  double r = MIN(w, h) * 0.34;
  if (r < 24.0)
    return;

  cairo_set_line_width(cr, 1.0);
  for (int ring = 1; ring <= 4; ring++) {
    double rr = r * ((double)ring / 4.0);
    cairo_new_path(cr);
    for (guint i = 0; i < n; i++) {
      double ang = -M_PI / 2.0 + (2.0 * M_PI * (double)i) / (double)n;
      double x = cx + cos(ang) * rr;
      double y = cy + sin(ang) * rr;
      if (i == 0)
        cairo_move_to(cr, x, y);
      else
        cairo_line_to(cr, x, y);
    }
    cairo_close_path(cr);
    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.12);
    cairo_stroke(cr);
  }

  cairo_select_font_face(cr, "monospace", CAIRO_FONT_SLANT_NORMAL,
                         CAIRO_FONT_WEIGHT_BOLD);
  cairo_set_font_size(cr, 10.5);
  for (guint i = 0; i < n; i++) {
    double ang = -M_PI / 2.0 + (2.0 * M_PI * (double)i) / (double)n;
    double x = cx + cos(ang) * r;
    double y = cy + sin(ang) * r;
    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.14);
    cairo_move_to(cr, cx, cy);
    cairo_line_to(cr, x, y);
    cairo_stroke(cr);

    char lbl[48];
    snprintf(lbl, sizeof(lbl), "%s (%.0f%s)", ctx->metrics[i].spec.name,
             ctx->metrics[i].spec.value, ctx->metrics[i].spec.unit);
    cairo_text_extents_t ext;
    cairo_text_extents(cr, lbl, &ext);
    double lx = cx + cos(ang) * (r + 16.0);
    double ly = cy + sin(ang) * (r + 16.0);
    if (cos(ang) < -0.25)
      lx -= ext.width;
    else if (fabs(cos(ang)) <= 0.25)
      lx -= ext.width * 0.5;
    if (sin(ang) > 0.25)
      ly += ext.height * 0.5;
    cairo_set_source_rgba(cr, 0.90, 0.93, 0.96, 0.95);
    cairo_move_to(cr, lx, ly);
    cairo_show_text(cr, lbl);
  }

  cairo_new_path(cr);
  for (guint i = 0; i < n; i++) {
    double ang = -M_PI / 2.0 + (2.0 * M_PI * (double)i) / (double)n;
    double rr = r * MAX(ctx->metrics[i].pct, 0.06);
    double x = cx + cos(ang) * rr;
    double y = cy + sin(ang) * rr;
    if (i == 0)
      cairo_move_to(cr, x, y);
    else
      cairo_line_to(cr, x, y);
  }
  cairo_close_path(cr);
  cairo_set_source_rgba(cr, k_visual_colors[0][0], k_visual_colors[0][1],
                        k_visual_colors[0][2], 0.28);
  cairo_fill_preserve(cr);
  cairo_set_source_rgba(cr, k_visual_colors[0][0], k_visual_colors[0][1],
                        k_visual_colors[0][2], 0.95);
  cairo_set_line_width(cr, 2.2);
  cairo_stroke(cr);

  for (guint i = 0; i < n; i++) {
    double ang = -M_PI / 2.0 + (2.0 * M_PI * (double)i) / (double)n;
    double rr = r * MAX(ctx->metrics[i].pct, 0.06);
    cairo_set_source_rgb(cr, k_visual_colors[i][0], k_visual_colors[i][1],
                         k_visual_colors[i][2]);
    cairo_arc(cr, cx + cos(ang) * rr, cy + sin(ang) * rr, 4.0, 0, 2.0 * M_PI);
    cairo_fill(cr);
  }
}

static void draw_concentric_ring_mode(cairo_t *cr, const visualCONTEXT *ctx,
                                      double w, double h) {
  guint n = ctx->metric_count;
  if (n == 0)
    return;
  double cx = w * 0.34;
  double cy = h * 0.50;
  double max_r = MIN(w * 0.28, h * 0.42);
  double ring_step = (max_r * 0.72) / (double)n;
  double lw = MAX(ring_step * 0.64, 5.0);
  double start_a = -M_PI * 0.75;
  double span_a = M_PI * 1.50;

  cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
  for (guint i = 0; i < n; i++) {
    double r = max_r - (double)i * ring_step;
    if (r < 12.0)
      break;
    cairo_set_line_width(cr, lw);
    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.10);
    cairo_arc(cr, cx, cy, r, start_a, start_a + span_a);
    cairo_stroke(cr);

    double sweep = span_a * MAX(ctx->metrics[i].pct, 0.015);
    cairo_set_source_rgba(cr, k_visual_colors[i][0], k_visual_colors[i][1],
                          k_visual_colors[i][2], 0.95);
    cairo_arc(cr, cx, cy, r, start_a, start_a + sweep);
    cairo_stroke(cr);
  }

  cairo_select_font_face(cr, "monospace", CAIRO_FONT_SLANT_NORMAL,
                         CAIRO_FONT_WEIGHT_BOLD);
  char center_txt[32];
  snprintf(center_txt, sizeof(center_txt), "%.0f%s", ctx->metrics[0].spec.value,
           ctx->metrics[0].spec.unit);
  cairo_text_extents_t ext;
  cairo_set_font_size(cr, 15.0);
  cairo_text_extents(cr, center_txt, &ext);
  cairo_set_source_rgba(cr, 0.95, 0.97, 0.99, 0.95);
  cairo_move_to(cr, cx - ext.width * 0.5, cy + ext.height * 0.4);
  cairo_show_text(cr, center_txt);

  double lx = w * 0.64;
  double ly = cy - (double)n * 15.0;
  cairo_set_font_size(cr, 11.5);
  for (guint i = 0; i < n; i++) {
    const telemetryVISUAL_METRIC *m = &ctx->metrics[i].spec;
    cairo_set_source_rgb(cr, k_visual_colors[i][0], k_visual_colors[i][1],
                         k_visual_colors[i][2]);
    cairo_arc(cr, lx + 5.0, ly - 4.0, 5.0, 0, 2.0 * M_PI);
    cairo_fill(cr);

    char txt[80];
    snprintf(txt, sizeof(txt), "%-11s %.1f%s (%.0f%%)", m->name, m->value,
             m->unit, ctx->metrics[i].pct * 100.0);
    cairo_set_source_rgba(cr, 0.92, 0.94, 0.96, 0.95);
    cairo_move_to(cr, lx + 16.0, ly);
    cairo_show_text(cr, txt);
    ly += 30.0;
  }
}

static void on_visual_draw(GtkDrawingArea *area, cairo_t *cr, int width,
                           int height, gpointer data) {
  (void)area;
  const visualCONTEXT *ctx = data;
  double w = (double)width;
  double h = (double)height;

  cairo_set_source_rgba(cr, 0.07, 0.08, 0.10, 0.96);
  cairo_rectangle(cr, 0, 0, w, h);
  cairo_fill(cr);

  switch (ctx->mode_idx) {
  case 1:
    draw_graph_mode(cr, ctx, w, h);
    break;
  case 2:
    draw_pie_mode(cr, ctx, w, h);
    break;
  case 3:
    draw_chart_mode(cr, ctx, w, h);
    break;
  case 4:
    draw_breakdown_mode(cr, ctx, w, h);
    break;
  case 5:
    draw_polygon_mode(cr, ctx, w, h);
    break;
  case 6:
    draw_concentric_ring_mode(cr, ctx, w, h);
    break;
  default:
    break;
  }
}

static void on_visual_mode_changed(GObject *dd, GParamSpec *pspec,
                                   gpointer data) {
  (void)pspec;
  visualCONTEXT *ctx = data;
  ctx->mode_idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(dd));
  gtk_stack_set_visible_child_name(GTK_STACK(ctx->stack),
                                   (ctx->mode_idx == 0) ? "text" : "canvas");
  if (ctx->mode_idx != 0)
    gtk_widget_queue_draw(ctx->drawing_area);
}

static void on_visual_scope_changed(GObject *dd, GParamSpec *pspec,
                                    gpointer data) {
  (void)pspec;
  visualCONTEXT *ctx = data;
  if (!ctx)
    return;
  guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(dd));
  if (ctx->on_scope_changed)
    ctx->on_scope_changed(selected, ctx->userdata);
  ctx->hist_count = 0;
  ctx->hist_head = 0;
  memset(ctx->hist, 0, sizeof(ctx->hist));
  visual_poll_cb(ctx);
}

static void on_visual_destroy(GtkWidget *w, gpointer data) {
  (void)w;
  visualCONTEXT *ctx = data;
  if (!ctx)
    return;
  if (ctx->timer_id != 0) {
    g_source_remove(ctx->timer_id);
    ctx->timer_id = 0;
  }
  if (ctx->destroy)
    ctx->destroy(ctx->userdata);
  g_free(ctx);
}

gtkWINDOW *window_telemetry_visualizer_new_scoped(
    gtkWINDOW *parent, const char *title, unsigned interval_ms,
    const char *const *scope_labels, size_t scope_count, unsigned initial_scope,
    telemetrySCOPE_CALLBACK on_scope_changed, telemetryVISUAL_SAMPLER sampler,
    void *userdata, destroyCALLBACK destroy) {
  if (!sampler)
    return NULL;
  gtkWIDGET *body = NULL;
  gtkWINDOW *win = window_new(parent, title ? title : "Live Telemetry Popout",
                              640, 480, false, &body);
  if (!win || !body)
    return NULL;

  visualCONTEXT *ctx = g_new0(visualCONTEXT, 1);
  ctx->sampler = sampler;
  ctx->on_scope_changed = on_scope_changed;
  ctx->userdata = userdata;
  ctx->destroy = destroy;

  GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  ctx->lbl_subtitle = gtk_label_new("Streaming live hardware sensors...");
  gtk_widget_add_css_class(ctx->lbl_subtitle, "x3d-gpu-subtitle");
  gtk_label_set_xalign(GTK_LABEL(ctx->lbl_subtitle), 0.0f);
  gtk_label_set_ellipsize(GTK_LABEL(ctx->lbl_subtitle), PANGO_ELLIPSIZE_END);
  gtk_widget_set_hexpand(ctx->lbl_subtitle, TRUE);
  gtk_box_append(GTK_BOX(bar), ctx->lbl_subtitle);

  if (scope_labels && scope_count > 0) {
    const char **null_term = g_new0(const char *, scope_count + 1);
    for (size_t i = 0; i < scope_count; i++)
      null_term[i] = scope_labels[i] ? scope_labels[i] : "";
    GtkWidget *dd_scope = gtk_drop_down_new_from_strings(null_term);
    g_free(null_term);
    guint init_idx =
        initial_scope < scope_count ? (guint)initial_scope : 0;
    gtk_drop_down_set_selected(GTK_DROP_DOWN(dd_scope), init_idx);
    g_signal_connect(dd_scope, "notify::selected",
                     G_CALLBACK(on_visual_scope_changed), ctx);
    gtk_box_append(GTK_BOX(bar), dd_scope);
  }

  const char *modes[] = {"Text",      "Graph",   "Pie",
                         "Chart",     "Breakdown", "Polygon",
                         "Concentric Ring", NULL};
  GtkWidget *dd_mode = gtk_drop_down_new_from_strings(modes);
  gtk_drop_down_set_selected(GTK_DROP_DOWN(dd_mode), 1);
  ctx->mode_idx = 1;
  g_signal_connect(dd_mode, "notify::selected",
                   G_CALLBACK(on_visual_mode_changed), ctx);
  gtk_box_append(GTK_BOX(bar), dd_mode);
  gtk_box_append(GTK_BOX(UI_INTERNAL_WIDGET(body)), bar);

  ctx->stack = gtk_stack_new();
  gtk_widget_set_vexpand(ctx->stack, TRUE);
  gtk_widget_set_hexpand(ctx->stack, TRUE);

  gtkWIDGET *text_card = card_current_new("LIVE TELEMETRY READOUT", false);
  ctx->lbl_text = gtk_label_new("Sampling...");
  gtk_label_set_xalign(GTK_LABEL(ctx->lbl_text), 0.0f);
  gtk_label_set_yalign(GTK_LABEL(ctx->lbl_text), 0.0f);
  gtk_label_set_selectable(GTK_LABEL(ctx->lbl_text), TRUE);
  gtk_widget_add_css_class(ctx->lbl_text, "x3d-value");
  gtk_box_append(GTK_BOX(UI_INTERNAL_WIDGET(card_current_body(text_card))),
                 ctx->lbl_text);
  gtk_stack_add_named(GTK_STACK(ctx->stack), UI_INTERNAL_WIDGET(text_card),
                      "text");

  GtkWidget *canvas_frame = gtk_frame_new(NULL);
  gtk_widget_add_css_class(canvas_frame, "x3d-extras-frame");
  gtk_widget_set_hexpand(canvas_frame, TRUE);
  gtk_widget_set_vexpand(canvas_frame, TRUE);
  ctx->drawing_area = gtk_drawing_area_new();
  gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(ctx->drawing_area), 580);
  gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(ctx->drawing_area), 340);
  gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(ctx->drawing_area),
                                 on_visual_draw, ctx, NULL);
  gtk_frame_set_child(GTK_FRAME(canvas_frame), ctx->drawing_area);
  gtk_stack_add_named(GTK_STACK(ctx->stack), canvas_frame, "canvas");

  gtk_stack_set_visible_child_name(GTK_STACK(ctx->stack), "canvas");
  gtk_box_append(GTK_BOX(UI_INTERNAL_WIDGET(body)), ctx->stack);

  unsigned period = interval_ms >= 250 ? interval_ms : 500;
  visual_poll_cb(ctx);
  ctx->timer_id = g_timeout_add(period, visual_poll_cb, ctx);
  g_signal_connect(UI_INTERNAL_WINDOW(win), "destroy",
                   G_CALLBACK(on_visual_destroy), ctx);
  return win;
}

gtkWINDOW *window_telemetry_visualizer_new(gtkWINDOW *parent, const char *title,
                                           unsigned interval_ms,
                                           telemetryVISUAL_SAMPLER sampler,
                                           void *userdata,
                                           destroyCALLBACK destroy) {
  return window_telemetry_visualizer_new_scoped(parent, title, interval_ms,
                                                NULL, 0, 0, NULL, sampler,
                                                userdata, destroy);
}

void window_present(gtkWINDOW *window) {
  if (window)
    gtk_window_present(UI_INTERNAL_WINDOW(window));
}

void window_close(gtkWINDOW *window) {
  if (window)
    gtk_window_close(UI_INTERNAL_WINDOW(window));
}

void window_set_resizable(gtkWINDOW *window, bool resizable) {
  if (window)
    gtk_window_set_resizable(UI_INTERNAL_WINDOW(window), resizable);
}

void window_set_size(gtkWINDOW *window, int width, int height) {
  if (window && width > 0 && height > 0)
    gtk_window_set_default_size(UI_INTERNAL_WINDOW(window), width, height);
}

bool window_get_size(gtkWINDOW *window, int *width, int *height) {
  if (!window || !width || !height)
    return false;
  gtk_window_get_default_size(UI_INTERNAL_WINDOW(window), width, height);
  return *width > 0 && *height > 0;
}

void window_set_destroy_with_parent(gtkWINDOW *window, bool enabled) {
  if (window)
    gtk_window_set_destroy_with_parent(UI_INTERNAL_WINDOW(window), enabled);
}

void window_connect_destroy(gtkWINDOW *window, destroyCALLBACK callback,
                            void *userdata) {
  if (!window || !callback)
    return;
  g_signal_connect_swapped(UI_INTERNAL_WINDOW(window), "destroy",
                           G_CALLBACK(callback), userdata);
}

dialogSTATE *dialog_choice(gtkWINDOW *parent, const char *heading,
                           const char *body,
                           const dialogACTION *actions,
                           size_t action_count,
                           dialogCHOICE default_choice,
                           dialogCHOICE close_choice,
                           dialogCALLBACK callback, void *userdata,
                           destroyCALLBACK destroy) {
  if (!parent || !actions || action_count == 0)
    return NULL;
  for (size_t i = 0; i < action_count; i++) {
    if (!actions[i].id || !actions[i].id[0] ||
        !actions[i].label || !actions[i].label[0])
      return NULL;
  }
  AdwDialog *dialog =
      adw_alert_dialog_new(heading ? heading : "Confirm",
                           body ? body : "Continue with this action?");
  if (!dialog)
    return NULL;

  dialogCONTEXT *context = g_new0(dialogCONTEXT, 1);
  context->actions = g_new(dialogACTION, action_count);
  context->choices = g_new(dialogCHOICE, action_count);
  context->action_count = action_count;
  context->callback = callback;
  context->userdata = userdata;
  context->destroy = destroy;

  for (size_t i = 0; i < action_count; i++) {
    context->actions[i] = actions[i];
    context->actions[i].id = g_strdup(actions[i].id);
    context->actions[i].label = g_strdup(actions[i].label);
    context->choices[i] = actions[i].choice;
    adw_alert_dialog_add_response(
        ADW_ALERT_DIALOG(dialog), context->actions[i].id,
        context->actions[i].label);
    if (actions[i].suggested)
      adw_alert_dialog_set_response_appearance(
          ADW_ALERT_DIALOG(dialog), context->actions[i].id,
          ADW_RESPONSE_SUGGESTED);
    if (actions[i].destructive)
      adw_alert_dialog_set_response_appearance(
          ADW_ALERT_DIALOG(dialog), context->actions[i].id,
          ADW_RESPONSE_DESTRUCTIVE);
    if (actions[i].choice == default_choice)
      adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(dialog),
                                            context->actions[i].id);
    if (actions[i].choice == close_choice)
      adw_alert_dialog_set_close_response(ADW_ALERT_DIALOG(dialog),
                                          context->actions[i].id);
  }

  g_signal_connect_data(dialog, "response", G_CALLBACK(on_dialog_response),
                        context, dialog_context_free, 0);
  adw_dialog_present(dialog, GTK_WIDGET(UI_INTERNAL_WINDOW(parent)));
  return (dialogSTATE *)dialog;
}

void dialog_external_set(dialogEXTERNAL_CALLBACK callback,
                            void *userdata) {
  external_dialog_callback = callback;
  external_dialog_userdata = userdata;
}

bool dialog_external_run(dialogEXTERNAL_KIND kind, gtkWINDOW *parent,
                            const char *payload) {
  return external_dialog_callback &&
         external_dialog_callback(kind, parent, payload,
                                  external_dialog_userdata);
}

bool toast_show(toastSTATE *host, const char *message,
                   unsigned timeout_ms) {
  if (!host || !message || !message[0])
    return false;
  AdwToast *toast = adw_toast_new(message);
  if (!toast)
    return false;
  guint timeout_seconds =
      timeout_ms == 0 ? 1 : (guint)(timeout_ms / 1000 +
                                    ((timeout_ms % 1000) != 0));
  if (timeout_seconds == 0)
    timeout_seconds = 1;
  adw_toast_set_timeout(toast, timeout_seconds);
  adw_toast_overlay_add_toast(ADW_TOAST_OVERLAY(host), toast);
  return true;
}

typedef struct {
  filePICK_MODE mode;
  filePICK_CALLBACK callback;
  void *userdata;
} filePICK_CONTEXT;

static void on_file_pick_done(GObject *source, GAsyncResult *result,
                              gpointer userdata) {
  filePICK_CONTEXT *ctx = userdata;
  GtkFileDialog *dialog = GTK_FILE_DIALOG(source);
  GFile *file = NULL;
  if (ctx->mode == FILE_PICK_SAVE)
    file = gtk_file_dialog_save_finish(dialog, result, NULL);
  else if (ctx->mode == FILE_PICK_FOLDER)
    file = gtk_file_dialog_select_folder_finish(dialog, result, NULL);
  else
    file = gtk_file_dialog_open_finish(dialog, result, NULL);

  if (file) {
    char *path = g_file_get_path(file);
    if (path && ctx->callback)
      ctx->callback(path, ctx->userdata);
    g_free(path);
    g_object_unref(file);
  }
  g_free(ctx);
}

void dialog_file_pick(gtkWINDOW *parent, const char *title, filePICK_MODE mode,
                      const char *initial_path, filePICK_CALLBACK callback,
                      void *userdata) {
  if (!callback)
    return;
  GtkFileDialog *dialog = gtk_file_dialog_new();
  if (title && title[0])
    gtk_file_dialog_set_title(dialog, title);
  if (initial_path && initial_path[0]) {
    GFile *init_file = g_file_new_for_path(initial_path);
    if (g_file_test(initial_path, G_FILE_TEST_IS_DIR)) {
      gtk_file_dialog_set_initial_folder(dialog, init_file);
    } else if (mode == FILE_PICK_SAVE) {
      GFile *dir = g_file_get_parent(init_file);
      if (dir) {
        gtk_file_dialog_set_initial_folder(dialog, dir);
        g_object_unref(dir);
      }
      char *base = g_file_get_basename(init_file);
      if (base) {
        gtk_file_dialog_set_initial_name(dialog, base);
        g_free(base);
      }
    } else {
      gtk_file_dialog_set_initial_file(dialog, init_file);
    }
    g_object_unref(init_file);
  }

  filePICK_CONTEXT *ctx = g_new0(filePICK_CONTEXT, 1);
  ctx->mode = mode;
  ctx->callback = callback;
  ctx->userdata = userdata;
  GtkWindow *native_parent = parent ? UI_INTERNAL_WINDOW(parent) : NULL;

  if (mode == FILE_PICK_SAVE)
    gtk_file_dialog_save(dialog, native_parent, NULL, on_file_pick_done, ctx);
  else if (mode == FILE_PICK_FOLDER)
    gtk_file_dialog_select_folder(dialog, native_parent, NULL,
                                  on_file_pick_done, ctx);
  else
    gtk_file_dialog_open(dialog, native_parent, NULL, on_file_pick_done, ctx);
  g_object_unref(dialog);
}