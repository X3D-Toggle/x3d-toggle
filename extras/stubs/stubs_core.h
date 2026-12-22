#ifndef STUBS_CORE_H
#define STUBS_CORE_H

#include "libc.h"
#include "model.h"

#ifdef __cplusplus
extern "C" {
#endif

#define STUB_MAX_CORES 64
#define STUB_MAX_RULES 32
#define STUB_MAX_PROFILES 32
#define STUB_TEXT_MAX 128

typedef void (*StubNotifyFn)(void *context, const char *message);

typedef struct {
  int dynamic_epp_staged;
  int floor_freq_khz[STUB_MAX_CORES];
  int systemd_boot_persist;

  char process_rules[STUB_MAX_RULES][STUB_TEXT_MAX];
  size_t process_rule_count;
  char saved_profiles[STUB_MAX_PROFILES][STUB_TEXT_MAX];
  size_t saved_profile_count;

  int hyst_start_stop;
  double hyst_bearing;
  int hyst_up_threshold;
  int hyst_down_threshold;
  int hyst_cooldown_sec;
  int hyst_sample_ms;

  char tcp_congestion[32];
  int net_buffer_preset;
  int tcp_slow_start_idle_off;
  int tcp_ecn_on;
  int tcp_5g_keepalive;
  int pcie_aspm_idx;
  int cpu_dma_latency_guard;

  int kde_sni_enabled;
  int kde_sni_style_idx;
  int kde_sni_show_badge;
  int kde_sni_rich_tooltip;
  int widget_gtk_pinned;
  int widget_kde_plasmoid;
  int widget_mod_switcher;
  int widget_mod_telemetry;
  int widget_mod_aod;

  int audit_latency_timer;
  StubNotifyFn notify;
  void *notify_context;
} StubState;

void stubs_core_init(StubState *state, StubNotifyFn notify, void *context);
void stubs_core_notify(StubState *state, const char *message);
void stubs_core_reset_defaults(StubState *state);

void stubs_core_set_dynamic_epp(StubState *state, int enabled);
void stubs_core_set_floor_freq(StubState *state, size_t core, int khz);
int stubs_core_set_service_boot(StubState *state, int enabled);

int stubs_core_rule_add(StubState *state, const char *process,
                        const char *policy);
int stubs_core_rule_remove(StubState *state, size_t index);
int stubs_core_profile_action(StubState *state, const char *action,
                              const char *profile_name);

void stubs_core_hysteresis_reset(StubState *state);
int stubs_core_hysteresis_apply(StubState *state);
void stubs_core_network_reset(StubState *state, modelSTATE *model);
int stubs_core_network_apply(StubState *state);
void stubs_core_kernel_reset(StubState *state);
int stubs_core_kernel_apply(StubState *state);
void stubs_core_kde_reset(StubState *state);
int stubs_core_kde_apply(StubState *state);
void stubs_core_widget_reset(StubState *state);
int stubs_core_widget_apply(StubState *state);

void stubs_core_set_latency_timer(StubState *state, int enabled);
int stubs_core_dry_run(const StubState *state, const modelSTATE *model,
                       const char *target_action, char *out, size_t out_size);
int stubs_core_emergency_override(StubState *state, modelSTATE *model,
                                  int confirmed);

#ifdef __cplusplus
}
#endif

#endif /* STUBS_CORE_H */