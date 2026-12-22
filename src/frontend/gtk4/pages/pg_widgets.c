#include "pg_widgets.h"

#include "../core/detached.h"
#include "../core/popups.h"
#include "../core/widgets.h"
#include "config.h"
#include "pg_common.h"

static struct {
  pgCTX ctx;
  gtkWIDGET *stg_desktop_widgets;
  gtkWIDGET *tb_widget_gtk_pin;
  gtkWIDGET *tb_widget_kde_plasmoid;
  gtkWIDGET *tb_kde_sni_enable;
} g_dw;

static void sync_sni_label(gtkWIDGET *tb, void *d) {
  (void)d;
  widget_set_text(tb, widget_get_active(tb) ? "Status Notifier (SNI): Enabled"
                                            : "Status Notifier (SNI): Disabled");
}

static void on_dw_default(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  widget_set_active(g_dw.tb_widget_gtk_pin, false);
  widget_set_active(g_dw.tb_widget_kde_plasmoid, false);
  widget_set_active(g_dw.tb_kde_sni_enable, false);
}

static void on_dw_cancel(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  const modelSTATE *model = client_model_const(g_dw.ctx.ipc);
  staged_set_syncing(g_dw.stg_desktop_widgets, true);
  widget_set_active(g_dw.tb_widget_gtk_pin,
                    model && model->desktop.valid ? model->desktop.pinned != 0
                                                  : detached_enabled());
  widget_set_active(g_dw.tb_widget_kde_plasmoid,
                    model && model->desktop.valid && model->desktop.plasmoid);
  widget_set_active(g_dw.tb_kde_sni_enable,
                    model && model->desktop.valid && model->desktop.sni);
  sync_sni_label(g_dw.tb_kde_sni_enable, NULL);
  staged_set_syncing(g_dw.stg_desktop_widgets, false);
}

static bool on_dw_apply(gtkWIDGET *w, void *d) {
  (void)d;
  bool pinned = widget_get_active(g_dw.tb_widget_gtk_pin);
  bool plasmoid = widget_get_active(g_dw.tb_widget_kde_plasmoid);
  bool sni = widget_get_active(g_dw.tb_kde_sni_enable);

  widgetOP ops[3];
  widgets_op_item(&ops[0], "desktop-options", "pin-desktop",
                  pinned ? "1" : "0");
  widgets_op_item(&ops[1], "desktop-options", "plasma-widget",
                  plasmoid ? "1" : "0");
  widgets_op_item(&ops[2], "desktop-options", "sni-enabled", sni ? "1" : "0");
  return widgets_queue_staged_ops(&g_dw.ctx, w, ops, PG_COUNT(ops), NULL, NULL);
}

static void on_sni_style_clicked(gtkWIDGET *w, void *d) {
  (void)w;
  (void)d;
  popups_show_sni_style(g_dw.ctx.parent, g_dw.ctx.ipc);
}

void pg_widgets_refresh_desktop_section(const pgCTX *ctx) {
  if (ctx)
    g_dw.ctx = *ctx;
  if (!g_dw.stg_desktop_widgets || staged_get_dirty(g_dw.stg_desktop_widgets))
    return;
  on_dw_cancel(g_dw.stg_desktop_widgets, NULL);
}

gtkWIDGET *pg_widgets_build_desktop_section(const pgCTX *ctx) {
  if (ctx)
    g_dw.ctx = *ctx;
  gtkWIDGET *stg =
      staged_new("DESKTOP WIDGETS & STATUS NOTIFIER ITEM", false);
  g_dw.stg_desktop_widgets = stg;

  g_dw.tb_widget_gtk_pin = control_toggle_new("Pin to Desktop (GTK4 Window)");
  g_dw.tb_widget_kde_plasmoid =
      control_toggle_new("KDE6 Plasma Widget (Plasmoid)");
  widgets_bind_cap(g_dw.tb_widget_kde_plasmoid, CAP_QT);
  g_dw.tb_kde_sni_enable = control_toggle_new("Status Notifier (SNI): Disabled");
  widget_connect_changed(g_dw.tb_kde_sni_enable, sync_sni_label, NULL);

  gtkWIDGET *btn_sni = control_popup_button_new("SNI Style");

  gtkWIDGET *items[] = {g_dw.tb_widget_gtk_pin, g_dw.tb_widget_kde_plasmoid,
                        g_dw.tb_kde_sni_enable};
  staged_set_grid_items(stg, items, PG_COUNT(items));
  gtkWIDGET *actions[] = {btn_sni};
  staged_set_action_bar(stg, actions, PG_COUNT(actions));
  staged_watch_control(stg, g_dw.tb_widget_gtk_pin);
  staged_watch_control(stg, g_dw.tb_widget_kde_plasmoid);
  staged_watch_control(stg, g_dw.tb_kde_sni_enable);

  staged_connect_default(stg, on_dw_default, NULL);
  staged_connect_cancel(stg, on_dw_cancel, NULL);
  staged_connect_apply(stg, on_dw_apply, NULL);
  widget_connect_clicked(btn_sni, on_sni_style_clicked, NULL);
  return stg;
}

static gtkWIDGET *build(const pgCTX *ctx) {
  (void)ctx;
  (void)app_types_register();
  return NULL;
}

static void refresh(const pgCTX *ctx) {
  pg_widgets_refresh_desktop_section(ctx);
}

static bool has_dirty(void) {
  return g_dw.stg_desktop_widgets && staged_get_dirty(g_dw.stg_desktop_widgets);
}

static bool has_staged(void) { return g_dw.stg_desktop_widgets != NULL; }

static bool apply_all(void) {
  if (g_dw.stg_desktop_widgets && staged_get_dirty(g_dw.stg_desktop_widgets))
    return staged_apply(g_dw.stg_desktop_widgets);
  return true;
}

static void cancel_all(void) {
  if (g_dw.stg_desktop_widgets && staged_get_dirty(g_dw.stg_desktop_widgets))
    staged_cancel(g_dw.stg_desktop_widgets);
}

static void default_all(void) {
  if (g_dw.stg_desktop_widgets)
    staged_default(g_dw.stg_desktop_widgets);
}

const pgMODULE *pg_widgets_get_module(void) {
  static const pgMODULE module = {
      .id = NULL,
      .title = "Widgets",
      .build = build,
      .refresh = refresh,
      .has_dirty = has_dirty,
      .has_staged = has_staged,
      .apply_all = apply_all,
      .cancel_all = cancel_all,
      .default_all = default_all,
  };
  return &module;
}
