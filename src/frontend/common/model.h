#ifndef COMMON_MODEL_H
#define COMMON_MODEL_H

#include "aod.h"
#include "libc.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MODEL_TEXT 96
#define MODEL_PATH 256
#define MODEL_RESPONSE 8192
#define MODEL_CORE_MAX 512

typedef int (*modelREQUEST)(void *context, const char *command,
                                char *response, size_t response_size);

typedef struct {
  int valid;
  int stale;
  int last_error;
  int hyst_start_stop;
  double hyst_bearing;
  int hyst_up_threshold;
  int hyst_down_threshold;
  int hyst_cooldown_s;
  int hyst_sample_ms;
  double load_estimate;
  char net_preset[32];
  char net_qdisc[32];
  char net_congestion[32];
  char net_fastopen[32];
  char net_slow_start_idle[16];
  char net_ecn[16];
  char net_keepalive_time[16];
  char net_keepalive_intvl[16];
  char net_keepalive_probes[16];
  char pcie_aspm[32];
  int dynamic_epp;
  int dma_latency_guard;
  int boot_enabled;
  int boot_known;
  int latency_timer_enabled;
  long long latency_ns;
  unsigned long long latency_samples;
  int latency_last_result;
  int advanced_enabled;
  int dev_enabled;
  int force_unsupported;
  char runtime_state[32];
} policySTATE;

typedef struct {
  int valid;
  int stale;
  int last_error;
  int core[MODEL_CORE_MAX];
  int khz[MODEL_CORE_MAX];
  size_t count;
} floorSTATE;

typedef struct {
  int valid;
  int stale;
  int last_error;
  int pinned;
  int plasmoid;
  int sni;
  int sni_style;
  int sni_theme_mode;
  int sni_badge;
  int sni_tooltip;
} desktopSTATE;

typedef struct {
  int connected;
  int last_error;
  int force_unsupported;
  int advanced_enabled;
  int dev_enabled;

  uint64_t capabilities;
  char service[96];
  char runtime_state[64];
  char ipc_status[64];
  char ebpf[96];
  char det_tracked[32];
  char detection_engine[32];
  char detection_reason[32];
  int detection_error;
  char scheduler[96];
  char vcache[64];
  char boost[64];
  char ccd[96];
  char ccd0[64];
  char ccd1[64];
  char driver[64];
  char epp[64];
  char dynamic_epp[64];
  char governor[64];
  char smt[64];
  char platform[96];
  char cpu_load[64];
  char cpu_clocks[96];
  char cpu_temperature[64];
  char ppt[96];
  char tdc[96];
  char edc[96];
  char mem[96];
  char cpu_throttled[16];

  char cache_mask[MODEL_PATH];
  char frequency_mask[MODEL_PATH];
  int ccd1_start;
  int total_cores;

  int aod_supported;
  int irqbalance_active;
  int ananicy_cpp_active;
  int gamemode_renice_active;
  int sched_ext_supported;
  int sched_ext_active;
  int sched_ext_partial;
  char sched_ext_ops[64];
  AodState aod_info;
  AodLiveStats aod_live;
  policySTATE policy;
  floorSTATE floor;
  desktopSTATE desktop;

  modelREQUEST request;
  void *request_context;
  int static_loaded;
  int policy_dirty;
} modelSTATE;

#define MODEL_REFRESH_LIVE    (1u << 0)
#define MODEL_REFRESH_STATIC  (1u << 1)
#define MODEL_REFRESH_POLICY  (1u << 2)
#define MODEL_REFRESH_FLOOR   (1u << 3)
#define MODEL_REFRESH_DESKTOP (1u << 4)
#define MODEL_REFRESH_FULL    (MODEL_REFRESH_LIVE | MODEL_REFRESH_STATIC | \
                               MODEL_REFRESH_POLICY | MODEL_REFRESH_FLOOR | \
                               MODEL_REFRESH_DESKTOP)

void model_init(modelSTATE *model, modelREQUEST request,
                    void *request_context);
int model_send(modelSTATE *model, const char *command, char *response,
                   size_t response_size);
int model_refresh(modelSTATE *model);
int model_refresh_tiered(modelSTATE *model, unsigned flags);
void model_invalidate_cache(modelSTATE *model);
int model_parse_status(modelSTATE *model, const char *payload);
int model_parse_live_snapshot(modelSTATE *model, const char *payload);
int model_parse_topology(modelSTATE *model, const char *payload);
int model_parse_aod_info(modelSTATE *model, const char *payload);
int model_parse_aod_live(modelSTATE *model, const char *payload);
int model_parse_policy(modelSTATE *model, const char *payload);
int model_parse_floor(modelSTATE *model, const char *payload);
int model_parse_desktop(modelSTATE *model, const char *payload);
int model_parse_capability_mask(const char *value, uint64_t *out);
int model_policy_get(const modelSTATE *model, const char *key, char *out,
                     size_t out_size);
int model_lookup(const modelSTATE *model, const char *key, char *out,
                     size_t out_size);
int model_dynamic_epp_visible(const modelSTATE *model);
const char *model_dynamic_epp_label(const modelSTATE *model);
void model_format_scheduler_mode(const modelSTATE *model, char *out,
                                 size_t out_size);
int model_config_get(modelSTATE *model, const char *key, char *out,
                         size_t out_size);
int model_config_set(modelSTATE *model, const char *key,
                         const char *value);

#ifdef __cplusplus
}
#endif

#endif /* COMMON_MODEL_H */