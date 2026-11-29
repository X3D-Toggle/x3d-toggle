/* Main Window Frame Orchestrator Implementation
 * `gtk_frame.c`
 * Strictly routes all page operations through `gtk_linker` (zero direct page includes).
 */

#include "gtk_frame.h"
#include "gtk_handler.h"
#include "gtk_linker.h"
#include "gtk_stubs.h"
#include <string.h>

struct _X3DgtkFrame {
  X3DgtkIpc *ipc;
  X3DgtkView *view;
  gchar *current_page;
  gchar *pending_page;
  guint dash_timer_id;
  gboolean suppress_nav;
  gboolean force_closing;
  gboolean in_dirty_guard;
};

X3DgtkView *frame_get_view(const X3DgtkFrame *frame) {
  return frame ? frame->view : NULL;
}

const char *frame_get_current_page(const X3DgtkFrame *frame) {
  return frame ? frame->current_page : NULL;
}

gboolean frame_is_suppressing_nav(const X3DgtkFrame *frame) {
  return frame ? frame->suppress_nav : FALSE;
}

gboolean frame_is_force_closing(const X3DgtkFrame *frame) {
  return frame ? frame->force_closing : FALSE;
}

void frame_set_force_closing(X3DgtkFrame *frame, gboolean closing) {
  if (frame)
    frame->force_closing = closing;
}

/* ── Sidebar Gating & Universal CTA Sync ──────────────────────── */

void frame_sync_sidebar_gating(X3DgtkFrame *f) {
  if (!f || !f->view || !f->ipc)
    return;
  gboolean adv = ipc_get_adv_enabled(f->ipc);
  gboolean dev = ipc_get_dev_enabled(f->ipc);

  view_set_sidebar_row_visible(f->view, "advanced", adv);
  view_set_sidebar_row_visible(f->view, "developer", adv && dev);

  if (!adv && f->current_page &&
      (strcmp(f->current_page, "advanced") == 0 ||
       strcmp(f->current_page, "developer") == 0)) {
    frame_perform_switch(f, "daemon_settings", TRUE);
  } else if (!dev && f->current_page &&
             strcmp(f->current_page, "developer") == 0) {
    frame_perform_switch(f, "advanced", TRUE);
  }
}

void frame_sync_global_cta(X3DgtkFrame *f) {
  if (!f || !f->view)
    return;
  const X3dPageModule *mod = linker_find_page(f->current_page);
  gboolean has_dirty = (mod && mod->has_dirty) ? mod->has_dirty() : FALSE;
  gboolean has_staged = (mod && mod->has_staged) ? mod->has_staged() : FALSE;

  gtk_widget_set_sensitive(f->view->btn_global_apply, has_dirty);
  gtk_widget_set_sensitive(f->view->btn_global_cancel, has_dirty);
  gtk_widget_set_sensitive(f->view->btn_global_default, has_staged);
}

/* ── Dashboard Polling & Interval Cadence ─────────────────────── */

static gboolean dash_poll_timer_cb(gpointer data) {
  (void)data;
  linker_refresh_active("dashboard");
  return G_SOURCE_CONTINUE;
}

void frame_poll_dashboard_now(const X3DgtkFrame *f) {
  if (!f)
    return;
  linker_refresh_active("dashboard");
}

static void on_update_interval_changed(const X3DgtkIpc *ipc, GParamSpec *pspec,
                                       gpointer data) {
  (void)pspec;
  X3DgtkFrame *f = (X3DgtkFrame *)data;
  guint ms = ipc_get_update_interval_ms(ipc);
  if (f->dash_timer_id != 0) {
    g_source_remove(f->dash_timer_id);
    f->dash_timer_id = g_timeout_add(ms, dash_poll_timer_cb, f);
  }
  linker_notify_interval_changed(ms);
}

/* ── Navigation & Uniform Dirty-State Safeguard ───────────────── */

void frame_perform_switch(X3DgtkFrame *f, const char *target_page,
                                  gboolean sync_sidebar) {
  if (!f || !target_page || f->in_dirty_guard)
    return;

  gchar *old_page = g_strdup(f->current_page);
  gtk_stack_set_visible_child_name(f->view->content_stack, target_page);
  g_free(f->current_page);
  f->current_page = g_strdup(target_page);

  linker_activate_page(old_page, target_page);
  g_free(old_page);

  if (sync_sidebar) {
    f->suppress_nav = TRUE;
    GtkListBoxRow *r = view_find_sidebar_row(f->view, target_page);
    gtk_list_box_select_row(f->view->sidebar_list, r);
    f->suppress_nav = FALSE;
  }

  frame_sync_global_cta(f);

  if (f->view->split_view &&
      adw_overlay_split_view_get_collapsed(f->view->split_view)) {
    adw_overlay_split_view_set_show_sidebar(f->view->split_view, FALSE);
  }
}

static void on_dirty_guard_resp(AdwAlertDialog *dlg, const char *resp,
                                gpointer data) {
  (void)dlg;
  X3DgtkFrame *f = (X3DgtkFrame *)data;
  if (!f->pending_page)
    return;

  const X3dPageModule *mod = linker_find_page(f->current_page);

  if (g_strcmp0(resp, "save") == 0) {
    f->in_dirty_guard = TRUE;
    gboolean all_ok = (mod && mod->apply_all) ? mod->apply_all() : TRUE;
    f->in_dirty_guard = FALSE;

    if (all_ok) {
      gchar *dest = g_steal_pointer(&f->pending_page);
      frame_perform_switch(f, dest, TRUE);
      g_free(dest);
    } else {
      g_clear_pointer(&f->pending_page, g_free);
      x3d_stubs_toast(
          "Save failed (daemon IPC error) — navigation aborted to preserve "
          "staged edits");
      frame_sync_global_cta(f);
    }
  } else if (g_strcmp0(resp, "discard") == 0) {
    if (mod && mod->cancel_all)
      mod->cancel_all();
    gchar *dest = g_steal_pointer(&f->pending_page);
    frame_perform_switch(f, dest, TRUE);
    g_free(dest);
  } else {
    g_clear_pointer(&f->pending_page, g_free);
  }
}

void frame_request_navigate(X3DgtkFrame *f, const char *target_page,
                                    gboolean sync_sidebar) {
  if (!f || !target_page)
    return;
  if (f->current_page && strcmp(f->current_page, target_page) == 0)
    return;

  const X3dPageModule *mod = linker_find_page(f->current_page);
  gboolean dirty = (mod && mod->has_dirty) ? mod->has_dirty() : FALSE;

  if (!dirty) {
    frame_perform_switch(f, target_page, sync_sidebar);
    return;
  }

  f->suppress_nav = TRUE;
  GtkListBoxRow *cur_r =
      view_find_sidebar_row(f->view, f->current_page);
  gtk_list_box_select_row(f->view->sidebar_list, cur_r);
  f->suppress_nav = FALSE;

  g_free(f->pending_page);
  f->pending_page = g_strdup(target_page);

  AdwDialog *dlg = adw_alert_dialog_new(
      "Unapplied Staged Changes",
      "You have unapplied edits on this page. Would you like to Save and "
      "apply them, Discard them, or Cancel navigation?");
  adw_alert_dialog_add_responses(ADW_ALERT_DIALOG(dlg), "cancel", "Cancel",
                                 "discard", "Discard", "save", "Save", NULL);
  adw_alert_dialog_set_response_appearance(ADW_ALERT_DIALOG(dlg), "save",
                                           ADW_RESPONSE_SUGGESTED);
  adw_alert_dialog_set_response_appearance(ADW_ALERT_DIALOG(dlg), "discard",
                                           ADW_RESPONSE_DESTRUCTIVE);
  adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(dlg), "save");
  adw_alert_dialog_set_close_response(ADW_ALERT_DIALOG(dlg), "cancel");
  g_signal_connect(dlg, "response", G_CALLBACK(on_dirty_guard_resp), f);
  adw_dialog_present(dlg, GTK_WIDGET(f->view->main_window));
}

/* ── Context Callbacks Passed to linker ───────────────────── */

static void ctx_req_nav_cb(gpointer frame, const char *target, gboolean sync) {
  frame_request_navigate((X3DgtkFrame *)frame, target, sync);
}

static void ctx_perf_sw_cb(gpointer frame, const char *target, gboolean sync) {
  frame_perform_switch((X3DgtkFrame *)frame, target, sync);
}

static void ctx_sync_gating_cb(gpointer frame) {
  frame_sync_sidebar_gating((X3DgtkFrame *)frame);
}

static void ctx_sync_cta_cb(gpointer frame) {
  frame_sync_global_cta((X3DgtkFrame *)frame);
}

static void ctx_poll_dash_cb(gpointer frame) {
  frame_poll_dashboard_now((X3DgtkFrame *)frame);
}

/* ── Frame Lifecycle ──────────────────────────────────────────── */

X3DgtkFrame *frame_new(X3DgtkIpc *ipc, X3DgtkView *view) {
  X3DgtkFrame *f = g_new0(X3DgtkFrame, 1);
  f->ipc = ipc;
  f->view = view;

  x3d_stubs_set_toast_overlay(view->toast_overlay);

  X3dPageCtx ctx = {
      .ipc = ipc,
      .view = view,
      .frame = f,
      .request_navigate = ctx_req_nav_cb,
      .perform_switch = ctx_perf_sw_cb,
      .sync_sidebar_gating = ctx_sync_gating_cb,
      .sync_global_cta = ctx_sync_cta_cb,
      .poll_dashboard_now = ctx_poll_dash_cb,
      .broadcast_hw_mode = linker_broadcast_hw_mode,
      .notify_dirty_cb = G_CALLBACK(handler_on_dirty_notify),
      .notify_dirty_data = f,
  };

  linker_init(&ctx);
  linker_mount_all();

  frame_sync_sidebar_gating(f);
  handler_bind(f);

  g_signal_connect(ipc, "notify::update-interval-ms",
                   G_CALLBACK(on_update_interval_changed), f);

  frame_perform_switch(f, "dashboard", TRUE);
  frame_poll_dashboard_now(f);
  f->dash_timer_id = g_timeout_add(ipc_get_update_interval_ms(f->ipc),
                                   dash_poll_timer_cb, f);

  return f;
}

void frame_free(X3DgtkFrame *f) {
  if (!f)
    return;
  if (f->dash_timer_id != 0)
    g_source_remove(f->dash_timer_id);
  linker_deactivate_all();
  g_free(f->current_page);
  g_free(f->pending_page);
  g_free(f);
}
