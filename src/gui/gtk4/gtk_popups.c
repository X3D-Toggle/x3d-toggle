/* Shared Modal Host & Popup Dispatcher Implementation
 * `gtk_popups.c`
 */

#include "gtk_popups.h"
#include "popups/popup_baselines.h"
#include "popups/popup_docs.h"
#include "popups/popup_profiles.h"
#include "popups/popup_style.h"
#include "popups/popup_topology.h"
#include <string.h>

static sampleCPUfn g_cpu_sampler = NULL;
static sampleGPUfn g_gpu_sampler = NULL;

void popups_register_samplers(sampleCPUfn cpu_fn,
                                  sampleGPUfn gpu_fn) {
  if (cpu_fn)
    g_cpu_sampler = cpu_fn;
  if (gpu_fn)
    g_gpu_sampler = gpu_fn;
}

void popups_sample_cpu(gtkIPC *ipc, CPUtelemetry *out) {
  if (!out)
    return;
  memset(out, 0, sizeof(*out));
  if (g_cpu_sampler)
    g_cpu_sampler(ipc, out);
}

void popups_sample_gpu(const GPUinfo *gpu, GPUtelemetry *out) {
  if (!out)
    return;
  memset(out, 0, sizeof(*out));
  if (g_gpu_sampler)
    g_gpu_sampler(gpu, out);
}

gtkWINDOW *popups_create_shell(gtkWINDOW *parent, const char *title,
                                   int width, int height, gboolean modal,
                                   gtkBOX **content_out) {
  gtkWIDGET *win = adw_window_new();
  gtk_window_set_title(GTK_WINDOW(win), title);
  gtk_window_set_default_size(GTK_WINDOW(win), width, height);
  if (parent)
    gtk_window_set_transient_for(GTK_WINDOW(win), parent);
  gtk_window_set_modal(GTK_WINDOW(win), modal);
  gtk_window_set_destroy_with_parent(GTK_WINDOW(win), TRUE);

  gtkWIDGET *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtkWIDGET *hb = adw_header_bar_new();
  gtkWIDGET *hb_lbl = gtk_label_new(title);
  gtk_widget_add_css_class(hb_lbl, "x3d-accent");
  adw_header_bar_set_title_widget(ADW_HEADER_BAR(hb), hb_lbl);
  gtk_box_append(GTK_BOX(outer), hb);

  gtkWIDGET *scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  gtk_widget_set_vexpand(scroll, TRUE);
  gtk_widget_set_hexpand(scroll, TRUE);

  gtkWIDGET *body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
  gtk_widget_set_margin_start(body, 20);
  gtk_widget_set_margin_end(body, 20);
  gtk_widget_set_margin_top(body, 16);
  gtk_widget_set_margin_bottom(body, 18);

  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), body);
  gtk_box_append(GTK_BOX(outer), scroll);
  adw_window_set_content(ADW_WINDOW(win), outer);

  if (content_out)
    *content_out = GTK_BOX(body);
  return GTK_WINDOW(win);
}

void popups_dispatch(const popupREQUEST *req) {
  if (!req)
    return;
  switch (req->id) {
  case POPUP_FLOOR_FREQ:
    popup_topology_show_floor_freq(req->parent, req->owner_staged);
    break;
  case POPUP_TOPOLOGY_MAP:
    popup_topology_show_map(req->parent, req->ipc, req->owner_staged,
                            req->staged_mask_buf, req->mask_sz,
                            req->summary_lbl);
    break;
  case POPUP_PROFILE_MGMT:
    popup_profiles_show_mgmt(req->parent);
    break;
  case POPUP_HYST_BASELINES:
    popup_baselines_show_hysteresis(req->parent, req->owner_staged);
    break;
  case POPUP_AOD_RESTART:
    popup_baselines_show_aod_restart(req->parent);
    break;
  case POPUP_KDE_SNI_STYLE:
    popup_style_show_kde_sni(req->parent, req->owner_staged);
    break;
  case POPUP_DESKTOP_WIDGETS:
    popup_style_show_desktop_widgets(req->parent, req->ipc, req->owner_staged);
    break;
  case POPUP_TELEMETRY:
    popup_style_show_telemetry(req->parent, req->ipc, req->telem_kind,
                               req->gpu_opt);
    break;
  case POPUP_DRY_RUN:
    popup_docs_show_dry_run(req->parent, req->ipc);
    break;
  case POPUP_JOURNAL_ARCHIVE:
    popup_docs_show_journal_maint(req->parent, FALSE);
    break;
  case POPUP_JOURNAL_ROTATE:
    popup_docs_show_journal_maint(req->parent, TRUE);
    break;
  case POPUP_DOC_VIEWER:
    popup_docs_show_viewer(req->parent);
    break;
  }
}

void popups_show_floor_freq(gtkWINDOW *parent,
                                StagedWidget *owner_staged) {
  popupREQUEST r = {
      .id = POPUP_FLOOR_FREQ, .parent = parent, .owner_staged = owner_staged};
  popups_dispatch(&r);
}

void popups_show_topology_map(gtkWINDOW *parent, gtkIPC *ipc,
                                  StagedWidget *owner_staged,
                                  char *staged_mask_buf, size_t mask_sz,
                                  GtkWidget *summary_lbl) {
  popupREQUEST r = {.id = POPUP_TOPOLOGY_MAP,
                       .parent = parent,
                       .ipc = ipc,
                       .owner_staged = owner_staged,
                       .staged_mask_buf = staged_mask_buf,
                       .mask_sz = mask_sz,
                       .summary_lbl = summary_lbl};
  popups_dispatch(&r);
}

void popups_show_profile_mgmt(gtkWINDOW *parent) {
  popupREQUEST r = {.id = POPUP_PROFILE_MGMT, .parent = parent};
  popups_dispatch(&r);
}

void popups_show_hyst_baselines(gtkWINDOW *parent,
                                    StagedWidget *owner_staged) {
  popupREQUEST r = {.id = POPUP_HYST_BASELINES,
                       .parent = parent,
                       .owner_staged = owner_staged};
  popups_dispatch(&r);
}

void popups_show_aod_restart(gtkWINDOW *parent) {
  popupREQUEST r = {.id = POPUP_AOD_RESTART, .parent = parent};
  popups_dispatch(&r);
}

void popups_show_sni_style(gtkWINDOW *parent,
                               StagedWidget *owner_staged) {
  popupREQUEST r = {.id = POPUP_KDE_SNI_STYLE,
                       .parent = parent,
                       .owner_staged = owner_staged};
  popups_dispatch(&r);
}

void popups_show_desktop_widgets(gtkWINDOW *parent, gtkIPC *ipc,
                                     StagedWidget *owner_staged) {
  popupREQUEST r = {.id = POPUP_DESKTOP_WIDGETS,
                       .parent = parent,
                       .ipc = ipc,
                       .owner_staged = owner_staged};
  popups_dispatch(&r);
}

void popups_show_telemetry(gtkWINDOW *parent, gtkIPC *ipc,
                               TelemetryKind kind,
                               const GPUinfo *gpu_opt) {
  popupREQUEST r = {.id = POPUP_TELEMETRY,
                       .parent = parent,
                       .ipc = ipc,
                       .telem_kind = kind,
                       .gpu_opt = gpu_opt};
  popups_dispatch(&r);
}

void popups_show_dry_run(gtkWINDOW *parent, gtkIPC *ipc) {
  popupREQUEST r = {.id = POPUP_DRY_RUN, .parent = parent, .ipc = ipc};
  popups_dispatch(&r);
}

void popups_show_journal_maint(gtkWINDOW *parent, gboolean is_rotate) {
  popupREQUEST r = {
      .id = is_rotate ? POPUP_JOURNAL_ROTATE : POPUP_JOURNAL_ARCHIVE,
      .parent = parent};
  popups_dispatch(&r);
}

void popups_show_doc_viewer(gtkWINDOW *parent) {
  popupREQUEST r = {.id = POPUP_DOC_VIEWER, .parent = parent};
  popups_dispatch(&r);
}
