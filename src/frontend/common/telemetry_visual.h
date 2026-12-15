#ifndef X3D_COMMON_TELEMETRY_VISUAL_H
#define X3D_COMMON_TELEMETRY_VISUAL_H

#include "cpu_telemetry.h"
#include "gpu_telemetry.h"
#include "libc.h"
#include "model.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TELEMETRY_VISUAL_MAX_METRICS 6
#define TELEMETRY_VISUAL_MAX_ROWS 8
#define TELEMETRY_VISUAL_MODE_COUNT 7

typedef enum {
  TELEMETRY_VISUAL_TEXT = 0,
  TELEMETRY_VISUAL_GRAPH = 1,
  TELEMETRY_VISUAL_PIE = 2,
  TELEMETRY_VISUAL_CHART = 3,
  TELEMETRY_VISUAL_BREAKDOWN = 4,
  TELEMETRY_VISUAL_POLYGON = 5,
  TELEMETRY_VISUAL_RING = 6
} telemetryVISUAL_MODE;

typedef struct {
  char name[32];
  char unit[16];
  double value;
  double maximum;
} visualMETRIC;

typedef struct {
  char subtitle[192];
  char row_keys[TELEMETRY_VISUAL_MAX_ROWS][32];
  char row_values[TELEMETRY_VISUAL_MAX_ROWS][192];
  size_t row_count;
  unsigned key_column_width;
  visualMETRIC metrics[TELEMETRY_VISUAL_MAX_METRICS];
  size_t metric_count;
} visualDATA;

const char *telemetry_visual_mode_name(unsigned mode_idx);

/* Builds visualizer metrics and text rows for CPU telemetry.
 * scope_idx: 0 = All Cores, 1 = Per Die, 2+ = Core #(scope_idx - 2). */
bool telemetry_visual_build_cpu(const modelSTATE *model, unsigned scope_idx,
                                visualDATA *out);

/* Builds visualizer metrics and text rows for AMD GPU telemetry. */
bool telemetry_visual_build_gpu(const gpuDEVICE *gpu, visualDATA *out);

/* Builds visualizer metrics and text rows for AOD power/current telemetry. */
bool telemetry_visual_build_aod(const modelSTATE *model, visualDATA *out);

#ifdef __cplusplus
}
#endif

#endif /* X3D_COMMON_TELEMETRY_VISUAL_H */
