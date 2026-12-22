#include "popups.h"

#include "../popups/popup_baselines.h"
#include "../popups/popup_docs.h"
#include "../popups/popup_profiles.h"
#include "../popups/popup_style.h"
#include "../popups/popup_topology.h"
#include "libc.h"

static sampleCPUfn g_cpu_sampler;
static sampleGPUfn g_gpu_sampler;

static void copy_text(char *out, size_t out_size, const char *text) {
  if (!out || out_size == 0)
    return;
  const char *source = text ? text : "N/A";
  size_t length = strlen(source);
  if (length >= out_size)
    length = out_size - 1;
  memcpy(out, source, length);
  out[length] = '\0';
}

void popups_register_samplers(sampleCPUfn cpu, sampleGPUfn gpu) {
  if (cpu)
    g_cpu_sampler = cpu;
  if (gpu)
    g_gpu_sampler = gpu;
}

void popups_sample_cpu(guiIPC *ipc, cpuTELEMETRY *out) {
  if (!out)
    return;
  memset(out, 0, sizeof(*out));
  if (g_cpu_sampler) {
    g_cpu_sampler(ipc, out);
    return;
  }
  const modelSTATE *model = client_model_const(ipc);
  if (!model)
    return;
  copy_text(out->power, sizeof(out->power), model->ppt);
  copy_text(out->profile, sizeof(out->profile), model->driver);
  copy_text(out->load, sizeof(out->load), "N/A");
  copy_text(out->clocks, sizeof(out->clocks), "N/A");
  copy_text(out->temperatures, sizeof(out->temperatures), "N/A");
}

void popups_sample_gpu(const gpuINFO *gpu, gpuTELEMETRY *out) {
  if (!out)
    return;
  memset(out, 0, sizeof(*out));
  if (g_gpu_sampler)
    g_gpu_sampler(gpu, out);
  else {
    copy_text(out->load, sizeof(out->load), "N/A");
    copy_text(out->clocks, sizeof(out->clocks), "N/A");
    copy_text(out->memory, sizeof(out->memory), "N/A");
    copy_text(out->power, sizeof(out->power), "N/A");
    copy_text(out->temperatures, sizeof(out->temperatures), "N/A");
    copy_text(out->fan, sizeof(out->fan), "N/A");
  }
}

gtkWINDOW *popups_create_shell(gtkWINDOW *parent, const char *title, int width,
                              int height, bool modal, gtkWIDGET **content_out) {
  gtkWINDOW *window =
      window_new(parent, title, width, height, modal, content_out);
  return window;
}

void popups_dispatch(const popupREQUEST *request) {
  if (!request || !request->parent)
    return;
  switch (request->id) {
  case POPUP_FLOOR_FREQ:
    popup_topology_show_floor_freq(request->parent, request->ipc);
    break;
  case POPUP_TOPOLOGY_MAP:
    popup_topology_show_map(request->parent, request->ipc);
    break;
  case POPUP_PROFILE_MGMT:
    popup_profiles_show_mgmt(request->parent, request->ipc);
    break;
  case POPUP_HYST_BASELINES:
    popup_baselines_show_hysteresis(request->parent, request->ipc);
    break;
  case POPUP_AOD_RESTART:
    popup_baselines_show_aod_restart(request->parent);
    break;
  case POPUP_KDE_SNI_STYLE:
    popup_style_show_kde_sni(request->parent, request->ipc);
    break;
  case POPUP_DESKTOP_WIDGETS:
    popup_style_show_desktop_widgets(request->parent, request->ipc);
    break;
  case POPUP_TELEMETRY:
    popup_style_show_telemetry(request->parent, request->ipc,
                               request->telemetry_kind, request->gpu);
    break;
  case POPUP_DRY_RUN:
    popup_docs_show_dry_run(request->parent, request->ipc);
    break;
  case POPUP_JOURNAL_ARCHIVE:
    popup_docs_show_journal_maint(request->parent, false);
    break;
  case POPUP_JOURNAL_ROTATE:
    popup_docs_show_journal_maint(request->parent, true);
    break;
  case POPUP_DOC_VIEWER:
    popup_docs_show_viewer(request->parent);
    break;
  case POPUP_OBSERVER:
    popup_docs_show_observer(request->parent, request->ipc);
    break;
  case POPUP_COREDUMPS:
    popup_docs_show_coredumps(request->parent);
    break;
  case POPUP_GAMES_LIST:
    popup_profiles_show_games_list(request->parent, request->ipc);
    break;
  case POPUP_HARDWARE_MODES:
    popup_style_show_hardware_modes(request->parent, request->ipc, NULL, NULL);
    break;
  }
}

void popups_show_floor_freq(gtkWINDOW *parent, guiIPC *ipc) {
  popupREQUEST request = {
      .id = POPUP_FLOOR_FREQ, .parent = parent, .ipc = ipc};
  popups_dispatch(&request);
}

void popups_show_topology_map(gtkWINDOW *parent, guiIPC *ipc) {
  popupREQUEST request = {
      .id = POPUP_TOPOLOGY_MAP, .parent = parent, .ipc = ipc};
  popups_dispatch(&request);
}

void popups_show_topology_map_with_callback(gtkWINDOW *parent, guiIPC *ipc,
                                            const char *initial_mask,
                                            topologyMASK_CALLBACK on_changed,
                                            void *userdata) {
  if (!parent)
    return;
  popup_topology_show_map_with_callback(parent, ipc, initial_mask, on_changed,
                                        userdata);
}

void popups_show_profile_mgmt(gtkWINDOW *parent, guiIPC *ipc) {
  popupREQUEST request = {
      .id = POPUP_PROFILE_MGMT, .parent = parent, .ipc = ipc};
  popups_dispatch(&request);
}

void popups_show_hyst_baselines(gtkWINDOW *parent, guiIPC *ipc) {
  popupREQUEST request = {
      .id = POPUP_HYST_BASELINES, .parent = parent, .ipc = ipc};
  popups_dispatch(&request);
}

void popups_show_aod_restart(gtkWINDOW *parent) {
  popupREQUEST request = {.id = POPUP_AOD_RESTART, .parent = parent};
  popups_dispatch(&request);
}

void popups_show_sni_style(gtkWINDOW *parent, guiIPC *ipc) {
  popupREQUEST request = {
      .id = POPUP_KDE_SNI_STYLE, .parent = parent, .ipc = ipc};
  popups_dispatch(&request);
}

void popups_show_desktop_widgets(gtkWINDOW *parent, guiIPC *ipc) {
  popupREQUEST request = {
      .id = POPUP_DESKTOP_WIDGETS, .parent = parent, .ipc = ipc};
  popups_dispatch(&request);
}

void popups_show_telemetry(gtkWINDOW *parent, guiIPC *ipc,
                           telemetryKIND kind, const gpuINFO *gpu) {
  popupREQUEST request = {.id = POPUP_TELEMETRY,
                          .parent = parent,
                          .ipc = ipc,
                          .telemetry_kind = kind,
                          .gpu = gpu};
  popups_dispatch(&request);
}

void popups_show_dry_run(gtkWINDOW *parent, guiIPC *ipc) {
  popupREQUEST request = {
      .id = POPUP_DRY_RUN, .parent = parent, .ipc = ipc};
  popups_dispatch(&request);
}

void popups_show_journal_maint(gtkWINDOW *parent, bool rotate) {
  popupREQUEST request = {.id = rotate ? POPUP_JOURNAL_ROTATE
                                       : POPUP_JOURNAL_ARCHIVE,
                          .parent = parent};
  popups_dispatch(&request);
}

void popups_show_doc_viewer(gtkWINDOW *parent) {
  popupREQUEST request = {.id = POPUP_DOC_VIEWER, .parent = parent};
  popups_dispatch(&request);
}

void popups_show_observer(gtkWINDOW *parent, guiIPC *ipc) {
  popupREQUEST request = {.id = POPUP_OBSERVER, .parent = parent, .ipc = ipc};
  popups_dispatch(&request);
}

void popups_show_coredumps(gtkWINDOW *parent) {
  popupREQUEST request = {.id = POPUP_COREDUMPS, .parent = parent};
  popups_dispatch(&request);
}

void popups_show_games_list(gtkWINDOW *parent, guiIPC *ipc) {
  popupREQUEST request = {
      .id = POPUP_GAMES_LIST, .parent = parent, .ipc = ipc};
  popups_dispatch(&request);
}

void popups_show_hardware_modes(gtkWINDOW *parent, guiIPC *ipc,
                                void (*on_applied)(void *userdata),
                                void *userdata) {
  if (!parent)
    return;
  popup_style_show_hardware_modes(parent, ipc, on_applied, userdata);
}
