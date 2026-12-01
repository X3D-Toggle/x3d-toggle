/* Shared Modal Host & Popup Dispatcher Header
 * `gtk_popups.h`
 */

#ifndef GTK_POPUPS_H
#define GTK_POPUPS_H

#include "gtk_ipc.h"
#include "gtk_stubs.h"
#include "pages/gtk_widgets.h"

typedef enum {
  TELEM_CPU = 0,
  TELEM_GPU = 1,
  TELEM_AOD = 2
} TelemetryKind;

typedef struct {
  char hwmon_path[512];
  char card_name[32];
  char pci_slot[64];
  char label[160];
  gboolean is_discrete;
} GPUinfo;

typedef struct {
  char load_str[32];
  char clocks_str[64];
  char vram_str[64];
  char power_str[64];
  char temps_str[96];
  char fan_speed[64];

  double load_pct;
  double sclk_mhz;
  double mclk_mhz;
  double vram_used_gib;
  double vram_total_gib;
  double power_w;
  double power_cap_w;
  double temp_edge_c;
  double temp_hotspot_c;
  double temp_mem_c;
  double fan_pct;
  double fan_rpm;
} GPUtelemetry;

typedef struct {
  char model_name[128];
  char topology_str[96];
  char load_str[64];
  char clocks_str[96];
  char temps_str[96];
  char power_str[64];
  char profile_str[96];

  double total_load_pct;
  double ccd0_load_pct;
  double ccd1_load_pct;
  double core_load_pct[128];
  int core_count;
  int ccd1_start;
  double avg_clock_mhz;
  double peak_clock_mhz;
  double max_clock_mhz;
  double temp_tctl_c;
  double temp_ccd1_c;
  double temp_ccd2_c;
  double ppt_w;
  double ppt_lim_w;
} CPUtelemetry;

typedef void (*sampleCPUfn)(gtkIPC *ipc, CPUtelemetry *out);
typedef void (*sampleGPUfn)(const GPUinfo *gpu, GPUtelemetry *out);

void popups_register_samplers(sampleCPUfn cpu_fn, sampleGPUfn gpu_fn);
void popups_sample_cpu(gtkIPC *ipc, CPUtelemetry *out);
void popups_sample_gpu(const GPUinfo *gpu, GPUtelemetry *out);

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
  gtkWINDOW *parent;
  gtkIPC *ipc;
  staged_widget *owner_staged;
  char *staged_mask_buf;
  size_t mask_sz;
  gtkWIDGET *summary_lbl;
  TelemetryKind telem_kind;
  const GPUinfo *gpu_opt;
} popupREQUEST;

/* Shared AdwWindow modal shell constructor */
gtkWINDOW *popups_create_shell(gtkWINDOW *parent, const char *title,
                                   int width, int height, gboolean modal,
                                   gtkBOX **content_out);

/* Central popup dispatcher by popup ID */
void popups_dispatch(const popupREQUEST *req);

/* Typed dispatcher helpers */
void popups_show_floor_freq(gtkWINDOW *parent,
                                StagedWidget *owner_staged);
void popups_show_topology_map(gtkWINDOW *parent, gtkIPC *ipc,
                                  StagedWidget *owner_staged,
                                  char *staged_mask_buf, size_t mask_sz,
                                  GtkWidget *summary_lbl);
void popups_show_profile_mgmt(gtkWINDOW *parent);
void popups_show_hyst_baselines(gtkWINDOW *parent,
                                    StagedWidget *owner_staged);
void popups_show_aod_restart(gtkWINDOW *parent);
void popups_show_sni_style(gtkWINDOW *parent,
                               StagedWidget *owner_staged);
void popups_show_desktop_widgets(gtkWINDOW *parent, gtkIPC *ipc,
                                     X3dStagedWidget *owner_staged);
void popups_show_telemetry(gtkWINDOW *parent, gtkIPC *ipc,
                               TelemetryKind kind,
                               const GPUinfo *gpu_opt);
void popups_show_dry_run(gtkWINDOW *parent, gtkIPC *ipc);
void popups_show_journal_maint(gtkWINDOW *parent, gboolean is_rotate);
void popups_show_doc_viewer(gtkWINDOW *parent);

#endif /* GTK_POPUPS_H */
