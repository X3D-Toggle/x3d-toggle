#ifndef GTK_POPUPS_H
#define GTK_POPUPS_H

#include "cpu_telemetry.h"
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
  char clocks[128];
  char memory[64];
  char power[64];
  char temperatures[96];
  char fan[64];
  double load_percent;
  double sclk_mhz;
  double vram_used_gib;
  double vram_total_gib;
  double power_w;
  double power_cap_w;
  double temperature_c;
  double temp_hotspot_c;
  double fan_pct;
} gpuTELEMETRY;

typedef void (*topologyMASK_CALLBACK)(const char *mask, void *userdata);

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
  POPUP_DOC_VIEWER,
  POPUP_OBSERVER,
  POPUP_COREDUMPS,
  POPUP_GAMES_LIST,
  POPUP_HARDWARE_MODES
} popupID;

typedef struct {
  popupID id;
  gtkWINDOW *parent;
  guiIPC *ipc;
  telemetryKIND telemetry_kind;
  const gpuINFO *gpu;
} popupREQUEST;

void popups_register_samplers(sampleCPUfn cpu, sampleGPUfn gpu);
void popups_sample_cpu(guiIPC *ipc, cpuTELEMETRY *out);
void popups_sample_gpu(const gpuINFO *gpu, gpuTELEMETRY *out);
void popups_dispatch(const popupREQUEST *request);

gtkWINDOW *popups_create_shell(gtkWINDOW *parent, const char *title, int width,
                              int height, bool modal, gtkWIDGET **content_out);

void popups_show_floor_freq(gtkWINDOW *parent, guiIPC *ipc);
void popups_show_topology_map(gtkWINDOW *parent, guiIPC *ipc);
void popups_show_topology_map_with_callback(gtkWINDOW *parent, guiIPC *ipc,
                                            const char *initial_mask,
                                            topologyMASK_CALLBACK on_changed,
                                            void *userdata);
void popups_show_profile_mgmt(gtkWINDOW *parent, guiIPC *ipc);
void popups_show_hyst_baselines(gtkWINDOW *parent, guiIPC *ipc);
void popups_show_aod_restart(gtkWINDOW *parent);
void popups_show_sni_style(gtkWINDOW *parent, guiIPC *ipc);
void popups_show_desktop_widgets(gtkWINDOW *parent, guiIPC *ipc);
void popups_show_telemetry(gtkWINDOW *parent, guiIPC *ipc,
                           telemetryKIND kind, const gpuINFO *gpu);
void popups_show_dry_run(gtkWINDOW *parent, guiIPC *ipc);
void popups_show_journal_maint(gtkWINDOW *parent, bool rotate);
void popups_show_doc_viewer(gtkWINDOW *parent);
void popups_show_observer(gtkWINDOW *parent, guiIPC *ipc);
void popups_show_coredumps(gtkWINDOW *parent);
void popups_show_games_list(gtkWINDOW *parent, guiIPC *ipc);
void popups_show_hardware_modes(gtkWINDOW *parent, guiIPC *ipc,
                                void (*on_applied)(void *userdata),
                                void *userdata);

#endif /* GTK_POPUPS_H */
