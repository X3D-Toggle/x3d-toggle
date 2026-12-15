#ifndef GTK_POPUPS_H
#define GTK_POPUPS_H

#include "view.h"

typedef enum {
  TELEMETRY_CPU = 0,
  TELEMETRY_GPU,
  TELEMETRY_AOD
} telemetryKIND;

typedef struct {
  char hwmon_path[512];
  char card_name[32];
  char pci_slot[64];
  char label[160];
  bool is_discrete;
} gpuINFO;

typedef struct {
  char load[64];
  char clocks[96];
  char temperatures[96];
  char power[64];
  char profile[96];
  double load_percent;
  double average_clock_mhz;
  double peak_clock_mhz;
  double temp_tctl_c;
  double power_w;
  int core_count;
} cpuTELEMETRY;

typedef struct {
  char load[64];
  char clocks[96];
  char memory[64];
  char power[64];
  char temperatures[96];
  char fan[64];
  double load_percent;
  double power_w;
  double temperature_c;
} gpuTELEMETRY;

typedef void (*sampleCPUfn)(guiIPC *ipc, cpuTELEMETRY *out);
typedef void (*sampleGPUfn)(const gpuINFO *gpu, gpuTELEMETRY *out);

typedef enum {
  POPUP_FLOOR_FREQ = 0,
  POPUP_TOPOLOGY_MAP,
  POPUP_PROFILE_MGMT,
  POPUP_HYST_BASELINES,
  POPUP_AOD_RESTART,
  POPUP_KDE_SNI_STYLE,
  POPUP_DESKTOP_WIDGETS,
  POPUP_TELEMETRY,
  POPUP_DRY_RUN,
  POPUP_JOURNAL_ARCHIVE,
  POPUP_JOURNAL_ROTATE,
  POPUP_DOC_VIEWER
} popupID;

typedef struct {
  popupID id;
  uiWINDOW *parent;
  guiIPC *ipc;
  StubState *stubs;
  telemetryKIND telemetry_kind;
  const gpuINFO *gpu;
} popupREQUEST;

void popups_register_samplers(sampleCPUfn cpu, sampleGPUfn gpu);
void popups_sample_cpu(guiIPC *ipc, cpuTELEMETRY *out);
void popups_sample_gpu(const gpuINFO *gpu, gpuTELEMETRY *out);
void popups_dispatch(const popupREQUEST *request);

uiWINDOW *popups_create_shell(uiWINDOW *parent, const char *title, int width,
                              int height, bool modal, uiWIDGET **content_out);

void popups_show_floor_freq(uiWINDOW *parent, StubState *stubs);
void popups_show_topology_map(uiWINDOW *parent, guiIPC *ipc,
                              StubState *stubs);
void popups_show_profile_mgmt(uiWINDOW *parent, StubState *stubs);
void popups_show_hyst_baselines(uiWINDOW *parent, StubState *stubs);
void popups_show_aod_restart(uiWINDOW *parent);
void popups_show_sni_style(uiWINDOW *parent, StubState *stubs);
void popups_show_desktop_widgets(uiWINDOW *parent, guiIPC *ipc,
                                 StubState *stubs);
void popups_show_telemetry(uiWINDOW *parent, guiIPC *ipc,
                           telemetryKIND kind, const gpuINFO *gpu);
void popups_show_dry_run(uiWINDOW *parent, guiIPC *ipc, StubState *stubs);
void popups_show_journal_maint(uiWINDOW *parent, bool rotate);
void popups_show_doc_viewer(uiWINDOW *parent);

#endif /* GTK_POPUPS_H */
