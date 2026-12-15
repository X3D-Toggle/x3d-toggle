#ifndef X3D_COMMON_CPU_TELEMETRY_H
#define X3D_COMMON_CPU_TELEMETRY_H

#include "model.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CPU_TELEMETRY_MAX_CORES 128

typedef struct {
  char model_name[128];
  char topology[128];
  char load[96];
  char clocks[128];
  char temperatures[96];
  char power[64];
  char profile[96];
  double load_percent;
  double ccd0_load_pct;
  double ccd1_load_pct;
  double average_clock_mhz;
  double peak_clock_mhz;
  double max_clock_mhz;
  double ccd0_avg_mhz;
  double ccd0_peak_mhz;
  double ccd1_avg_mhz;
  double ccd1_peak_mhz;
  double temp_tctl_c;
  double temp_ccd0_c;
  double temp_ccd1_c;
  bool has_temp_tctl;
  bool has_temp_ccd0;
  bool has_temp_ccd1;
  double power_w;
  double power_limit_w;
  int core_count;
  int ccd1_start;
  bool dual_ccd;
  double core_load_pct[CPU_TELEMETRY_MAX_CORES];
  double core_clock_mhz[CPU_TELEMETRY_MAX_CORES];
  double core_max_mhz[CPU_TELEMETRY_MAX_CORES];
} cpuTELEMETRY;

/* Returns logical core count clamped to [1, CPU_TELEMETRY_MAX_CORES]. */
int cpu_telemetry_core_count(const modelSTATE *model);

/* Returns 0 for CCD0 (or single-CCD) and 1 for CCD1. */
int cpu_telemetry_core_die(const modelSTATE *model, int core_id);

/* Samples live package, per-die, and per-core CPU telemetry with EMA smoothing.
 */
void cpu_telemetry_sample(const modelSTATE *model, cpuTELEMETRY *out);

#ifdef __cplusplus
}
#endif

#endif /* X3D_COMMON_CPU_TELEMETRY_H */
