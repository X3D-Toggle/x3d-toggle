#ifndef COMMON_YCRUNCHER_H
#define COMMON_YCRUNCHER_H

#include "libc.h"

#ifdef __cplusplus
extern "C" {
#endif

#define YC_PATH_MAX 1024
#define YC_TEXT_MAX 256
#define YC_MASK_MAX 128
#define YC_SWAP_MAX 16
#define YC_STRESS_MAX 16
#define YC_LOG_CHUNK_MAX 4096
#define YC_SUPPORTED_VERSION "v0.8.7"

#ifndef YCRUNCHER_BUILD_VERIFIED
#define YCRUNCHER_BUILD_VERIFIED 0
#endif

/* Operation Modes */
typedef enum {
  YC_MODE_BENCH = 0,
  YC_MODE_CUSTOM,
  YC_MODE_STRESS,
  YC_MODE_BBP,
  YC_MODE_VERIFY,
  YC_MODE_SYSINFO_IO,
  YC_MODE_COUNT
} ycMODE;

/* Process Priority (maps 0..5 to OS / y-cruncher priority) */
typedef enum {
  YC_PRIO_IDLE = 0,
  YC_PRIO_BELOW_NORMAL,
  YC_PRIO_NORMAL,
  YC_PRIO_ABOVE_NORMAL,
  YC_PRIO_HIGH,
  YC_PRIO_REALTIME,
  YC_PRIO_COUNT
} ycPRIORITY;

/* Memory Units */
typedef enum {
  YC_MEM_MB = 0,
  YC_MEM_GB,
  YC_MEM_AUTO
} ycMEM_UNIT;

/* CPU Affinity / CCD Pinning (integrates with x3d-toggle topology) */
typedef enum {
  YC_AFF_AUTO = 0,
  YC_AFF_CCD_CACHE,
  YC_AFF_CCD_FREQ,
  YC_AFF_CUSTOM_MASK
} ycAFFINITY_MODE;

/* Benchmark Pi Computation Mode */
typedef enum {
  YC_COMP_SINGLE = 0,
  YC_COMP_MULTI_RAM,
  YC_COMP_MULTI_SWAP
} ycCOMP_MODE;

/* Custom Compute Target Constants */
typedef enum {
  YC_CONST_PI_CHUDNOVSKY = 0,
  YC_CONST_PI_RAMANUJAN,
  YC_CONST_E,
  YC_CONST_SQRT2,
  YC_CONST_SQRT3,
  YC_CONST_SQRT5,
  YC_CONST_SQRTN,
  YC_CONST_PHI,
  YC_CONST_LN2,
  YC_CONST_LN10,
  YC_CONST_ZETA3,
  YC_CONST_CATALAN,
  YC_CONST_GAMMA,
  YC_CONST_LEMNISCATE,
  YC_CONST_COUNT
} ycCONSTANT;

/* Precision Multiplier */
typedef enum {
  YC_MULT_M = 0,
  YC_MULT_B,
  YC_MULT_T
} ycDIGIT_MULT;

/* Custom Compute Storage Mode */
typedef enum {
  YC_STORAGE_RAM = 0,
  YC_STORAGE_SWAP
} ycSTORAGE_MODE;

/* Stress Duration Units */
typedef enum {
  YC_TIME_SEC = 0,
  YC_TIME_MIN,
  YC_TIME_HOUR
} ycTIME_UNIT;

/* Component Stress Test Bitmask (active v0.8.x kernels) */
enum {
  YC_TEST_BKT   = (1u << 0),
  YC_TEST_BBP   = (1u << 1),
  YC_TEST_SFTV4 = (1u << 2),
  YC_TEST_SNT   = (1u << 3),
  YC_TEST_SVT   = (1u << 4),
  YC_TEST_FFTV4 = (1u << 5),
  YC_TEST_N63   = (1u << 6),
  YC_TEST_VT3   = (1u << 7),
  YC_TEST_ALL   = ((1u << 8) - 1u)
};

#define YC_PRESET_IMC_RAM (YC_TEST_FFTV4 | YC_TEST_N63 | YC_TEST_VT3)
#define YC_PRESET_CORE_VDROOP \
  (YC_TEST_BKT | YC_TEST_BBP | YC_TEST_SFTV4 | YC_TEST_SNT | YC_TEST_SVT | YC_TEST_VT3)

/* System Info / I/O Subaction */
typedef enum {
  YC_SYSINFO_HW = 0,
  YC_SYSINFO_IOBENCH
} ycSYSINFO_ACTION;

/* Disk I/O Access Pattern */
typedef enum {
  YC_IO_SEQ = 0,
  YC_IO_RAND,
  YC_IO_BOTH
} ycIO_ACCESS;

/* Control Plane Transport Preference */
typedef enum {
  YC_TRANSPORT_AUTO = 0,     /* Try TCP Slave JSON on 127.0.0.1 -> acfg -> CLI */
  YC_TRANSPORT_SLAVE,        /* TCP Slave Mode (-ctype:json, 127.0.0.1 ephemeral) */
  YC_TRANSPORT_SLAVE_ACFG,   /* TCP Slave Mode (-ctype:acfg, 127.0.0.1 ephemeral) */
  YC_TRANSPORT_CLI           /* One-Shot CLI / .cfg Execution Plane */
} ycTRANSPORT;

/* Verification / Execution Status Badge */
typedef enum {
  YC_STATUS_IDLE = 0,
  YC_STATUS_RUNNING,
  YC_STATUS_PASS,
  YC_STATUS_FAIL,
  YC_STATUS_ABORTED
} ycSTATUS;

/* Active Execution Stage */
typedef enum {
  YC_STAGE_IDLE = 0,
  YC_STAGE_DISPATCH,
  YC_STAGE_BASECASE,
  YC_STAGE_FFT_FORWARD,
  YC_STAGE_POINTWISE,
  YC_STAGE_FFT_INVERSE,
  YC_STAGE_BASE_CONV,
  YC_STAGE_VERIFY,
  YC_STAGE_STRESS,
  YC_STAGE_IOBENCH,
  YC_STAGE_COMPLETE,
  YC_STAGE_ERROR
} ycSTAGE;

/* Persisted Discovery & Validation State (read O(1) at startup) */
typedef struct {
  bool available;
  bool enabled;
  bool manual_override;
  char binary_path[YC_PATH_MAX];
  char version[YC_TEXT_MAX];
  char isa_target[YC_TEXT_MAX];
  char status_message[YC_TEXT_MAX];
} ycSTATE;

/* Complete UI Parameter Configuration */
typedef struct {
  /* Global Controls */
  ycMODE mode;
  bool skip_warnings;
  ycPRIORITY priority;
  ycMEM_UNIT mem_unit;
  uint64_t mem_limit_value;
  bool threads_auto;
  unsigned thread_count;
  ycAFFINITY_MODE affinity_mode;
  char affinity_mask[YC_MASK_MAX];
  char cache_ccd_mask[YC_MASK_MAX];
  char freq_ccd_mask[YC_MASK_MAX];
  char tuning_profile[64];
  char log_dir[YC_PATH_MAX];
  ycTRANSPORT transport;

  /* 1. Benchmark Pi */
  unsigned bench_size_index;
  ycCOMP_MODE bench_comp_mode;
  bool bench_output_digits;
  bool bench_validation_file;

  /* 2. Custom Compute */
  ycCONSTANT custom_constant;
  uint64_t custom_sqrt_radicand;
  uint64_t custom_digits_value;
  ycDIGIT_MULT custom_digits_mult;
  int custom_algorithm; /* -1 = Auto (Optimal), >= 0 explicit override */
  bool custom_radix_dec;
  bool custom_radix_hex;
  ycSTORAGE_MODE custom_storage_mode;
  char swap_dirs[YC_SWAP_MAX][YC_PATH_MAX];
  size_t swap_dir_count;

  /* 3. Component Stress Tester */
  unsigned stress_total_value;
  ycTIME_UNIT stress_total_unit;
  unsigned stress_per_test_sec;
  bool stress_stop_on_error;
  char stress_core_mask[YC_MASK_MAX];
  uint32_t stress_tests_mask;

  /* 4. BBP Digit Extractor */
  unsigned bbp_constant_index;
  uint64_t bbp_offset;
  unsigned bbp_length;
  bool bbp_verify;

  /* 5. Digit Viewer / Verify */
  char verify_file_path[YC_PATH_MAX];

  /* 6. System Info & Disk I/O Benchmark */
  ycSYSINFO_ACTION sysinfo_action;
  char io_target_dir[YC_PATH_MAX];
  unsigned io_test_size_gb;
  ycIO_ACCESS io_access_mode;
} ycCONFIG;

/* Live Telemetry & Post-Run Metrics */
typedef struct {
  ycMODE active_mode;
  ycSTATUS status;
  ycSTAGE stage;
  char stage_label[64];
  double progress; /* 0.0 .. 1.0, negative if indeterminate */
  double elapsed_sec;
  double eta_sec; /* negative if unknown */
  char memory_footprint[64];
  char swap_footprint[64];

  /* Post-run Result Table (Bench / Custom / BBP / Verify) */
  char total_compute_time[64];
  char wall_time[64];
  char cpu_utilization[64];
  char multicore_efficiency[64];
  char peak_memory[64];
  char validation_checksum[128];

  /* Post-run Stress Telemetry */
  char stress_elapsed[64];
  unsigned stress_iterations;
  unsigned stress_last_iter_num;
  bool stress_has_iteration;
  unsigned stress_passed_count;
  unsigned stress_failed_count;
  char stress_speed[64];
  char stress_ram_alloc[64];
  double stress_core_gib_sum;
  unsigned stress_core_count;
  char stress_reported_mem[64];
  char stress_last_test[32];
  char stress_last_result[16];
  char stress_test_summary[160];

  /* Disk I/O Benchmark Telemetry */
  char io_read_speed[64];
  char io_write_speed[64];

  /* Detected Hardware / ISA Info */
  char cpu_model[128];
  char topology_summary[128];
  char isa_dispatched[128];
  char numa_summary[128];
  int pending_topo_section; /* 1=Logical, 2=Physical, 3=NUMA */
  char topo_logical[32];
  char topo_physical[32];

  /* Error / Completion Surface */
  int exit_code;
  char active_kernel[32];
  char failing_kernel[32];
  char status_banner[YC_TEXT_MAX];
  char error_banner[YC_TEXT_MAX];
  char logfile_path[YC_PATH_MAX];
  bool used_slave_mode;
} ycTELEMETRY;

/* Opaque asynchronous execution session handle */
typedef struct ycSESSION ycSESSION;

/* Callback invoked when event-driven I/O produces log text or state updates */
typedef void (*ycLOG_CALLBACK)(const char *text, size_t length, void *userdata);
typedef void (*ycTELEMETRY_CALLBACK)(const ycTELEMETRY *telemetry,
                                     void *userdata);

/* Option table metadata for UI views */
size_t yc_bench_size_count(void);
const char *const *yc_bench_size_labels(void);
size_t yc_constant_count(void);
const char *const *yc_constant_labels(void);
size_t yc_stress_test_count(void);
const char *yc_stress_test_code(size_t index);
const char *yc_stress_test_label(size_t index);
size_t yc_priority_count(void);
const char *const *yc_priority_labels(void);
int yc_priority_cli_value(ycPRIORITY prio);
int yc_priority_linux_nice(ycPRIORITY prio);
size_t yc_mode_count(void);
const char *const *yc_mode_labels(void);
const char *yc_stage_name(ycSTAGE stage);
const char *yc_status_badge_text(const ycTELEMETRY *telemetry);
unsigned yc_logical_cpu_count(void);
unsigned yc_auto_usable_memory_gib(void);
bool yc_build_verified(void);
void yc_set_build_verified_override(int state); /* -1=default, 0=off, 1=on */
const char *yc_license_disclaimer(void);
bool yc_state_is_enabled(void);
bool yc_state_set_enabled(bool enabled);

/* Defaults & paths (never locally hardcoded; XDG / env / build DIR_BIN) */
void yc_config_init_defaults(ycCONFIG *cfg);
bool yc_default_log_dir(char *out, size_t out_size);
bool yc_user_state_path(char *out, size_t out_size);
bool yc_system_state_path(char *out, size_t out_size);

/* Zero-scan O(1) startup state load & persistence */
bool yc_state_load(ycSTATE *out);
bool yc_state_save(const ycSTATE *state);

/* Explicit validation & on-demand discovery (NEVER called at startup) */
bool yc_validate_binary(const char *path, ycSTATE *out);
bool yc_probe_system(ycSTATE *out);

/* .cfg / JSON Profile serialization & Slave Mode JSON payload */
bool yc_export_cfg(const ycCONFIG *cfg, const char *path);
bool yc_import_cfg(const char *path, ycCONFIG *cfg);
bool yc_serialize_slave_json(const ycCONFIG *cfg, char *out, size_t out_size);
bool yc_format_command_preview(const ycSTATE *state, const ycCONFIG *cfg,
                               char *out, size_t out_size);

/* Local Digit Viewer / Validation File inspection (non-spawning) */
bool yc_inspect_validation_file(const char *path, ycTELEMETRY *telemetry,
                                char *summary_out, size_t summary_size);

/* Telemetry parser helpers (also directly unit-testable) */
void yc_telemetry_reset(ycTELEMETRY *telemetry);
void yc_strip_ansi(char *text);
void yc_telemetry_parse_line(ycTELEMETRY *telemetry, const char *line);
bool yc_telemetry_parse_json_event(ycTELEMETRY *telemetry,
                                   const char *json_line);
bool yc_telemetry_parse_acfg_event(ycTELEMETRY *telemetry,
                                   const char *acfg_line);

/* Asynchronous event-driven session controller */
ycSESSION *yc_session_new(ycLOG_CALLBACK on_log,
                          ycTELEMETRY_CALLBACK on_telemetry, void *userdata);
void yc_session_free(ycSESSION *session);
bool yc_session_start(ycSESSION *session, const ycSTATE *state,
                      const ycCONFIG *cfg);
void yc_session_abort(ycSESSION *session);
bool yc_session_is_running(const ycSESSION *session);

/* Returns primary pollable fd (>= 0) for GIOChannel / QSocketNotifier, or -1 */
int yc_session_get_fd(const ycSESSION *session);
/* Secondary fd (e.g. TCP slave socket while stdout pipe is also open), or -1 */
int yc_session_get_aux_fd(const ycSESSION *session);
/* Event-driven non-blocking I/O pump; returns true while session remains active */
bool yc_session_handle_io(ycSESSION *session);
const ycTELEMETRY *yc_session_telemetry(const ycSESSION *session);

/* Ephemeral 127.0.0.1 loopback TCP port allocation helper */
int yc_bind_loopback_ephemeral(uint16_t *port_out);

#ifdef __cplusplus
}
#endif

#endif /* COMMON_YCRUNCHER_H */
