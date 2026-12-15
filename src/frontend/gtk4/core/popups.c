#include "popups.h"

#include "../popups/popup_baselines.h"
#include "../popups/popup_docs.h"
#include "../popups/popup_profiles.h"
#include "../popups/popup_style.h"
#include "../popups/popup_topology.h"

#include <string.h>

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
  const modelSTATE *model = ipc_model_const(ipc);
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

uiWINDOW *popups_create_shell(uiWINDOW *parent, const char *title, int width,
                              int height, bool modal, uiWIDGET **content_out) {
  uiWINDOW *window =
      ui_window_new(parent, title, width, height, modal, content_out);
  return window;
}

void popups_dispatch(const popupREQUEST *request) {
  if (!request || !request->parent)
    return;
  switch (request->id) {
  case POPUP_FLOOR_FREQ:
    popup_topology_show_floor_freq(request->parent, request->stubs);
    break;
  case POPUP_TOPOLOGY_MAP:
    popup_topology_show_map(request->parent, request->ipc, request->stubs);
    break;
  case POPUP_PROFILE_MGMT:
    popup_profiles_show_mgmt(request->parent, request->stubs);
    break;
  case POPUP_HYST_BASELINES:
    popup_baselines_show_hysteresis(request->parent, request->stubs);
    break;
  case POPUP_AOD_RESTART:
    popup_baselines_show_aod_restart(request->parent);
    break;
  case POPUP_KDE_SNI_STYLE:
    popup_style_show_kde_sni(request->parent, request->stubs);
    break;
  case POPUP_DESKTOP_WIDGETS:
    popup_style_show_desktop_widgets(request->parent, request->ipc,
                                     request->stubs);
    break;
  case POPUP_TELEMETRY:
    popup_style_show_telemetry(request->parent, request->ipc,
                               request->telemetry_kind, request->gpu);
    break;
  case POPUP_DRY_RUN:
    popup_docs_show_dry_run(request->parent, request->ipc, request->stubs);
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
  }
}

void popups_show_floor_freq(uiWINDOW *parent, StubState *stubs) {
  popupREQUEST request = {
      .id = POPUP_FLOOR_FREQ, .parent = parent, .stubs = stubs};
  popups_dispatch(&request);
}

void popups_show_topology_map(uiWINDOW *parent, guiIPC *ipc,
                              StubState *stubs) {
  popupREQUEST request = {
      .id = POPUP_TOPOLOGY_MAP, .parent = parent, .ipc = ipc, .stubs = stubs};
  popups_dispatch(&request);
}

void popups_show_profile_mgmt(uiWINDOW *parent, StubState *stubs) {
  popupREQUEST request = {
      .id = POPUP_PROFILE_MGMT, .parent = parent, .stubs = stubs};
  popups_dispatch(&request);
}

void popups_show_hyst_baselines(uiWINDOW *parent, StubState *stubs) {
  popupREQUEST request = {
      .id = POPUP_HYST_BASELINES, .parent = parent, .stubs = stubs};
  popups_dispatch(&request);
}

void popups_show_aod_restart(uiWINDOW *parent) {
  popupREQUEST request = {.id = POPUP_AOD_RESTART, .parent = parent};
  popups_dispatch(&request);
}

void popups_show_sni_style(uiWINDOW *parent, StubState *stubs) {
  popupREQUEST request = {
      .id = POPUP_KDE_SNI_STYLE, .parent = parent, .stubs = stubs};
  popups_dispatch(&request);
}

void popups_show_desktop_widgets(uiWINDOW *parent, guiIPC *ipc,
                                 StubState *stubs) {
  popupREQUEST request = {
      .id = POPUP_DESKTOP_WIDGETS, .parent = parent, .ipc = ipc, .stubs = stubs};
  popups_dispatch(&request);
}

void popups_show_telemetry(uiWINDOW *parent, guiIPC *ipc,
                           telemetryKIND kind, const gpuINFO *gpu) {
  popupREQUEST request = {.id = POPUP_TELEMETRY,
                          .parent = parent,
                          .ipc = ipc,
                          .telemetry_kind = kind,
                          .gpu = gpu};
  popups_dispatch(&request);
}

void popups_show_dry_run(uiWINDOW *parent, guiIPC *ipc, StubState *stubs) {
  popupREQUEST request = {
      .id = POPUP_DRY_RUN, .parent = parent, .ipc = ipc, .stubs = stubs};
  popups_dispatch(&request);
}

void popups_show_journal_maint(uiWINDOW *parent, bool rotate) {
  popupREQUEST request = {.id = rotate ? POPUP_JOURNAL_ROTATE
                                       : POPUP_JOURNAL_ARCHIVE,
                          .parent = parent};
  popups_dispatch(&request);
}

void popups_show_doc_viewer(uiWINDOW *parent) {
  popupREQUEST request = {.id = POPUP_DOC_VIEWER, .parent = parent};
  popups_dispatch(&request);
}
