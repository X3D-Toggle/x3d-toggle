#ifndef COMMON_GPU_TELEMETRY_H
#define COMMON_GPU_TELEMETRY_H

#include "libc.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  char hwmon_path[512];
  char card_name[32];
  char pci_slot[64];
  char label[160];
  bool is_discrete;
} gpuDEVICE;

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
} gpuSAMPLE;

/* Discovers AMD GPUs under /sys/class/drm/cardN/device/hwmon.
 * Returns count (up to max_devices); sets *preferred_out to preferred index
 * (first discrete GPU, or 0). */
size_t gpu_telemetry_discover(gpuDEVICE *out, size_t max_devices,
                              unsigned *preferred_out);

/* Samples smoothed live telemetry for one AMD GPU (per-card EMA). */
void gpu_telemetry_sample(const gpuDEVICE *gpu, gpuSAMPLE *out);

#ifdef __cplusplus
}
#endif

#endif /* COMMON_GPU_TELEMETRY_H */
