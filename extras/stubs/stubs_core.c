#include "stubs_core.h"

#include "error.h"
#include "xui.h"

static void stub_copy(char *out, size_t out_size, const char *value) {
  if (!out || out_size == 0)
    return;
  if (!value)
    value = "";
  size_t len = strlen(value);
  if (len >= out_size)
    len = out_size - 1;
  memcpy(out, value, len);
  out[len] = '\0';
}

void stubs_core_notify(StubState *state, const char *message) {
  if (state && state->notify && message)
    state->notify(state->notify_context, message);
}

void stubs_core_hysteresis_reset(StubState *state) {
  if (!state)
    return;
  state->hyst_start_stop = 3;
  state->hyst_bearing = 50.0;
  state->hyst_up_threshold = 65;
  state->hyst_down_threshold = 35;
  state->hyst_cooldown_sec = 5;
  state->hyst_sample_ms = 250;
}

void stubs_core_network_reset(StubState *state, modelSTATE *model) {
  if (!state)
    return;
  stub_copy(state->tcp_congestion, sizeof(state->tcp_congestion), "cubic");
  if (model) {
    char response[64] = {0};
    if (model_send(model, "ADVANCED_GET net.ipv4.tcp_congestion_control",
                   response, sizeof(response)) == ERR_SUCCESS &&
        response[0])
      stub_copy(state->tcp_congestion, sizeof(state->tcp_congestion),
                response);
  }
  state->net_buffer_preset = 0;
  state->tcp_slow_start_idle_off = 0;
  state->tcp_ecn_on = 0;
  state->tcp_5g_keepalive = 0;
}

void stubs_core_kernel_reset(StubState *state) {
  if (!state)
    return;
  state->pcie_aspm_idx = 0;
  state->cpu_dma_latency_guard = 0;
}

void stubs_core_kde_reset(StubState *state) {
  if (!state)
    return;
  state->kde_sni_enabled = 0;
  state->kde_sni_style_idx = 0;
  state->kde_sni_show_badge = 1;
  state->kde_sni_rich_tooltip = 1;
}

void stubs_core_widget_reset(StubState *state) {
  if (!state)
    return;
  state->widget_gtk_pinned = 0;
  state->widget_kde_plasmoid = 0;
  state->widget_mod_switcher = 1;
  state->widget_mod_telemetry = 1;
  state->widget_mod_aod = 0;
}

void stubs_core_reset_defaults(StubState *state) {
  if (!state)
    return;
  for (size_t i = 0; i < STUB_MAX_CORES; i++)
    state->floor_freq_khz[i] = 3000000;
  state->dynamic_epp_staged = 0;
  state->systemd_boot_persist = 0;
  state->audit_latency_timer = 0;
  state->process_rule_count = 0;
  state->saved_profile_count = 0;
  (void)stubs_core_rule_add(state, "discord", "Frequency CCD (Stub)");
  (void)stubs_core_rule_add(state, "obs", "Frequency CCD (Stub)");
  (void)stubs_core_profile_action(state, "save", "hardcore-gaming");
  (void)stubs_core_profile_action(state, "save", "llm-compute");
  (void)stubs_core_profile_action(state, "save", "silent-desktop");
  stubs_core_hysteresis_reset(state);
  stubs_core_network_reset(state, NULL);
  stubs_core_kernel_reset(state);
  stubs_core_kde_reset(state);
  stubs_core_widget_reset(state);
}

void stubs_core_init(StubState *state, StubNotifyFn notify, void *context) {
  if (!state)
    return;
  memset(state, 0, sizeof(*state));
  state->notify = notify;
  state->notify_context = context;
  stubs_core_reset_defaults(state);
}

void stubs_core_set_dynamic_epp(StubState *state, int enabled) {
  if (state)
    state->dynamic_epp_staged = enabled != 0;
}

void stubs_core_set_floor_freq(StubState *state, size_t core, int khz) {
  if (state && core < STUB_MAX_CORES && khz > 0)
    state->floor_freq_khz[core] = khz;
}

int stubs_core_set_service_boot(StubState *state, int enabled) {
  if (!state)
    return ERR_INVALID_ARGS;
  state->systemd_boot_persist = enabled != 0;
  stubs_core_notify(state,
                    "Systemd boot persistence is staged; Phase 8 backend pending");
  return ERR_UNSUPPORTED;
}

int stubs_core_rule_add(StubState *state, const char *process,
                        const char *policy) {
  if (!state || !process || !process[0] ||
      state->process_rule_count >= STUB_MAX_RULES)
    return ERR_INVALID_ARGS;
  const char *resolved = policy && policy[0] ? policy : "Cache CCD";
  int len = printf_sn(
      state->process_rules[state->process_rule_count],
      sizeof(state->process_rules[state->process_rule_count]), "%s -> %s",
      process, resolved);
  if (len <= 0 ||
      (size_t)len >= sizeof(state->process_rules[state->process_rule_count]))
    return ERR_LONG;
  state->process_rule_count++;
  return ERR_SUCCESS;
}

int stubs_core_rule_remove(StubState *state, size_t index) {
  if (!state || index >= state->process_rule_count)
    return ERR_INVALID_ARGS;
  for (size_t i = index + 1; i < state->process_rule_count; i++) {
    memcpy(state->process_rules[i - 1], state->process_rules[i],
           sizeof(state->process_rules[i]));
  }
  state->process_rule_count--;
  return ERR_SUCCESS;
}

int stubs_core_profile_action(StubState *state, const char *action,
                              const char *profile_name) {
  if (!state || !action || !action[0])
    return ERR_INVALID_ARGS;
  const char *name =
      profile_name && profile_name[0] ? profile_name : "default";

  if (strcmp(action, "save") == 0 || strcmp(action, "overwrite") == 0 ||
      strcmp(action, "backup") == 0) {
    for (size_t i = 0; i < state->saved_profile_count; i++) {
      if (strcmp(state->saved_profiles[i], name) == 0)
        return ERR_SUCCESS;
    }
    if (state->saved_profile_count >= STUB_MAX_PROFILES)
      return ERR_LONG;
    stub_copy(state->saved_profiles[state->saved_profile_count],
              sizeof(state->saved_profiles[state->saved_profile_count]), name);
    state->saved_profile_count++;
    return ERR_SUCCESS;
  }
  if (strcmp(action, "delete") == 0) {
    for (size_t i = 0; i < state->saved_profile_count; i++) {
      if (strcmp(state->saved_profiles[i], name) == 0) {
        for (size_t j = i + 1; j < state->saved_profile_count; j++) {
          memcpy(state->saved_profiles[j - 1], state->saved_profiles[j],
                 sizeof(state->saved_profiles[j]));
        }
        state->saved_profile_count--;
        return ERR_SUCCESS;
      }
    }
    return ERR_MISSING;
  }
  if (strcmp(action, "load") == 0) {
    for (size_t i = 0; i < state->saved_profile_count; i++) {
      if (strcmp(state->saved_profiles[i], name) == 0)
        return ERR_UNSUPPORTED;
    }
    return ERR_MISSING;
  }
  return ERR_SYNTAX;
}

int stubs_core_hysteresis_apply(StubState *state) {
  (void)state;
  if (state)
    stubs_core_notify(state,
                      "Load / polling hysteresis is staged for Phase 8 backend");
  return ERR_UNSUPPORTED;
}

int stubs_core_network_apply(StubState *state) {
  if (state)
    stubs_core_notify(state,
                      "Network addon preset is staged for Phase 8 backend");
  return ERR_UNSUPPORTED;
}

int stubs_core_kernel_apply(StubState *state) {
  if (state)
    stubs_core_notify(state,
                      "Kernel addon policy is staged for Phase 8 backend");
  return ERR_UNSUPPORTED;
}

int stubs_core_kde_apply(StubState *state) {
  if (state)
    stubs_core_notify(state,
                      "KDE SNI / Plasmoid options are staged for Phase 7 wiring");
  return ERR_UNSUPPORTED;
}

int stubs_core_widget_apply(StubState *state) {
  if (state)
    stubs_core_notify(state,
                      "Desktop widget options are staged for GUI expansion");
  return ERR_UNSUPPORTED;
}

void stubs_core_set_latency_timer(StubState *state, int enabled) {
  if (state)
    state->audit_latency_timer = enabled != 0;
}

int stubs_core_dry_run(const StubState *state, const modelSTATE *model,
                       const char *target_action, char *out, size_t out_size) {
  if (!state || !model || !out || out_size == 0)
    return ERR_INVALID_ARGS;
  char mode[96] = "N/A";
  char service[96] = "STOPPED";
  char driver[96] = "N/A";
  char epp[96] = "N/A";
  (void)model_lookup(model, "VCACHE", mode, sizeof(mode));
  (void)model_lookup(model, "SERVICE", service, sizeof(service));
  (void)model_lookup(model, "DRIVER", driver, sizeof(driver));
  (void)model_lookup(model, "EPP", epp, sizeof(epp));
  int len = printf_sn(
      out, out_size,
      "[DRY RUN - NO HOST STATE WRITES]\n"
      "Target Action : %s\n"
      "Active Mode   : %s\n"
      "Service State : %s\n"
      "Driver / EPP  : %s / %s\n"
      "Capabilities  : %zu\n"
      "Validation    : unavailable until Phase 8 backend wiring\n",
      target_action ? target_action : "mode cache", mode, service, driver, epp,
      (size_t)model->capabilities);
  return len > 0 && (size_t)len < out_size ? ERR_SUCCESS : ERR_LONG;
}

int stubs_core_emergency_override(StubState *state, modelSTATE *model,
                                  int confirmed) {
  if (!state || !model)
    return ERR_INVALID_ARGS;
  if (!confirmed)
    return ERR_PERMISSION;
  char response[256] = {0};
  int rc = model_send(model, "EMERGENCY OVERRIDE", response,
                      sizeof(response));
  if (rc != ERR_SUCCESS)
    return rc;
  state->process_rule_count = 0;
  state->saved_profile_count = 0;
  stubs_core_notify(
      state, "Emergency override completed and staged profile collections cleared");
  return ERR_SUCCESS;
}