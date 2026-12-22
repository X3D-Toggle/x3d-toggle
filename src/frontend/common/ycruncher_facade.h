#ifndef COMMON_YCRUNCHER_FACADE_H
#define COMMON_YCRUNCHER_FACADE_H

#include "libc.h"
#include "ycruncher.h"

#ifdef __cplusplus
extern "C" {
#endif

#define YC_RESULT_ROW_COUNT 6
#define YC_HW_ROW_COUNT 4
#define YC_CARD_MAX_ROWS 12
#define YC_CARD_MAX_ACTIONS 6

typedef enum {
  YC_OPT_MODES = 0,
  YC_OPT_PRIORITIES,
  YC_OPT_MEM_UNITS,
  YC_OPT_AFFINITY_MODES,
  YC_OPT_BENCH_SIZES,
  YC_OPT_BENCH_COMP_MODES,
  YC_OPT_CONSTANTS,
  YC_OPT_DIGIT_MULTS,
  YC_OPT_ALGORITHMS,
  YC_OPT_STORAGE_MODES,
  YC_OPT_TIME_UNITS,
  YC_OPT_BBP_CONSTANTS,
  YC_OPT_IO_ACCESS,
  YC_OPT_IO_SIZES,
  YC_OPT_COUNT
} ycOPT_GROUP;

typedef enum {
  YC_PRESET_ALL = 0,
  YC_PRESET_NONE,
  YC_PRESET_IMC,
  YC_PRESET_VDROOP
} ycSTRESS_PRESET;

/* ---------- Unified Declarative Layout Blueprint (Shared GTK4 + Qt6) ---------- */

typedef enum {
  YC_FIELD_NONE = 0,
  YC_FIELD_MODE,
  YC_FIELD_SKIP_WARNINGS,
  YC_FIELD_PRIORITY,
  YC_FIELD_MEM_LIMIT,
  YC_FIELD_MEM_UNIT,
  YC_FIELD_THREADS_AUTO,
  YC_FIELD_THREADS_COUNT,
  YC_FIELD_AFFINITY_MODE,
  YC_FIELD_AFFINITY_MASK,

  YC_FIELD_BENCH_SIZE,
  YC_FIELD_BENCH_COMP,
  YC_FIELD_BENCH_OUTPUT_DIGITS,
  YC_FIELD_BENCH_VALIDATION,

  YC_FIELD_CUSTOM_CONST,
  YC_FIELD_CUSTOM_SQRT_RADICAND,
  YC_FIELD_CUSTOM_DIGITS,
  YC_FIELD_CUSTOM_MULT,
  YC_FIELD_CUSTOM_ALG,
  YC_FIELD_CUSTOM_RADIX_DEC,
  YC_FIELD_CUSTOM_RADIX_HEX,
  YC_FIELD_CUSTOM_STORAGE,

  YC_FIELD_STRESS_TOTAL,
  YC_FIELD_STRESS_UNIT,
  YC_FIELD_STRESS_PER_TEST,
  YC_FIELD_STRESS_STOP_ERR,
  YC_FIELD_STRESS_MASK,

  YC_FIELD_BBP_CONST,
  YC_FIELD_BBP_OFFSET,
  YC_FIELD_BBP_LENGTH,
  YC_FIELD_BBP_VERIFY,

  YC_FIELD_VERIFY_PATH,

  YC_FIELD_IO_DIR,
  YC_FIELD_IO_ACCESS,
  YC_FIELD_IO_SIZE,

  YC_FIELD_COUNT
} ycFIELD_ID;

typedef enum {
  YC_ACT_NONE = 0,
  YC_ACT_START,
  YC_ACT_ABORT,
  YC_ACT_EXPORT_CFG,
  YC_ACT_LOAD_CFG,
  YC_ACT_OPEN_LOGS,
  YC_ACT_SWAP_ADD,
  YC_ACT_SWAP_REMOVE,
  YC_ACT_PRESET_ALL,
  YC_ACT_PRESET_NONE,
  YC_ACT_PRESET_IMC,
  YC_ACT_PRESET_VDROOP,
  YC_ACT_VERIFY_BROWSE,
  YC_ACT_QUERY_HW,
  YC_ACT_IO_BROWSE,
  YC_ACT_RUN_IOBENCH,
  YC_ACT_COUNT
} ycACTION_ID;

typedef enum {
  YC_ROW_DROPDOWN = 0,      /* Single dropdown (field_a, opt_group) */
  YC_ROW_CHECKBOX,          /* Single checkbox (field_a, control_label) */
  YC_ROW_NUMBER,            /* Single spinbox (field_a, min..max, step) */
  YC_ROW_ENTRY,             /* Single text entry (field_a, placeholder) */
  YC_ROW_NUM_DROPDOWN,      /* Spinbox (field_a) + dropdown (field_b) */
  YC_ROW_CHECK_NUMBER,      /* Checkbox (field_a) + spinbox (field_b) */
  YC_ROW_DROPDOWN_ENTRY,    /* Dropdown (field_a) + entry (field_b) */
  YC_ROW_DUAL_CHECKBOX,     /* Checkbox (field_a) + checkbox (field_b) */
  YC_ROW_FILE_PICKER,       /* Entry (field_a) + Browse button (action_id) */
  YC_ROW_INLINE_ACTION,     /* Single action button in a form row (action_id) */
  YC_ROW_SWAP_LIST,         /* Multi-Drive RAID-0 Swap directory list */
  YC_ROW_STRESS_SUITE       /* Preset bar + active v0.8.x stress test grid */
} ycROW_KIND;

typedef enum {
  YC_BTN_NORMAL = 0,
  YC_BTN_ACTION,
  YC_BTN_DANGER
} ycBTN_STYLE;

typedef enum {
  YC_CARD_GLOBAL = 0,
  YC_CARD_BENCH,
  YC_CARD_CUSTOM,
  YC_CARD_STRESS,
  YC_CARD_BBP,
  YC_CARD_VERIFY,
  YC_CARD_SYSINFO_IO,
  YC_CARD_TELEMETRY,
  YC_CARD_ENGINE,
  YC_CARD_COUNT
} ycCARD_ID;

typedef enum {
  YC_CARD_STYLE_IMMEDIATE = 0,
  YC_CARD_STYLE_CURRENT
} ycCARD_STYLE;

typedef struct {
  ycACTION_ID id;
  const char *label;
  ycBTN_STYLE style;
} ycACTION_DESC;

typedef struct {
  ycROW_KIND kind;
  const char *title;
  const char *subtitle;
  ycFIELD_ID field_a;
  ycFIELD_ID field_b;
  ycOPT_GROUP opt_group;
  const char *label_a;      /* Checkbox label or Entry placeholder */
  const char *label_b;      /* Second checkbox label or Entry placeholder */
  int min_val;
  int max_val;
  int step_val;
  ycACTION_ID action_id;
  bool dynamic_max_cpus;    /* Clamp max_val to yc_logical_cpu_count() */
  bool conditional_row;     /* Row visibility controlled by ycVISIBILITY_VIEW */
} ycROW_DESC;

typedef struct {
  ycCARD_ID id;
  const char *card_id;
  const char *title;
  ycCARD_STYLE style;
  int mode_filter; /* -1 = always visible, >= 0 = visible only for (ycMODE)mode_filter */
  const ycROW_DESC *rows;
  size_t row_count;
  const ycACTION_DESC *actions;
  size_t action_count;
} ycCARD_DESC;

/* ---------- Formatted View Snapshots ---------- */

typedef struct {
  bool available;
  char binary_path[YC_PATH_MAX];
  char badge_text[YC_PATH_MAX + YC_TEXT_MAX];
  char extras_status[YC_TEXT_MAX];
} ycBINARY_VIEW;

typedef struct {
  ycMODE active_mode;
  bool mem_limit_enabled;
  unsigned auto_mem_gib;
  bool thread_spin_enabled;
  bool affinity_mask_enabled;
  bool sqrt_radicand_visible;
  bool swap_paths_visible;
} ycVISIBILITY_VIEW;

typedef struct {
  bool running;
  ycMODE active_mode;
  ycSTATUS status;
  char status_badge[YC_TEXT_MAX];
  double progress_fraction;
  char progress_text[128];
  char meta_text[256];
  char tile_labels[4][32];
  char tile_values[4][128];
  const char *result_keys[YC_RESULT_ROW_COUNT];
  char result_values[YC_RESULT_ROW_COUNT][128];
  const char *hw_keys[YC_HW_ROW_COUNT];
  char hw_values[YC_HW_ROW_COUNT][128];
  char results_kv_text[1024];
  char hw_kv_text[1024];
  char hw_inline_summary[512];
} ycTELEMETRY_VIEW;

typedef struct {
  void (*on_binary_changed)(const ycBINARY_VIEW *view, void *ctx);
  void (*on_telemetry_changed)(const ycTELEMETRY_VIEW *view, void *ctx);
  void (*on_log_output)(const char *text, size_t len, bool clear_first,
                        void *ctx);
  void (*on_config_changed)(const ycCONFIG *cfg, const ycVISIBILITY_VIEW *vis,
                            void *ctx);
  void (*on_watches_changed)(int pipe_fd, int aux_fd, void *ctx);
  void (*on_notify)(const char *message, void *ctx);
} ycFACADE_OPS;

typedef struct {
  ycFACADE_OPS ops;
  void *ctx;
  ycSTATE state;
  bool state_loaded;
  ycCONFIG cfg;
  ycSESSION *session;
  int watched_pipe_fd;
  int watched_aux_fd;
} ycFACADE;

/* Canonical layout blueprint (shared identically by GTK4 and Qt6) */
const ycCARD_DESC *yc_facade_layout_cards(size_t *count_out);
const ycACTION_DESC *yc_facade_stress_presets(size_t *count_out);

/* Single source of truth for all option dropdowns, I/O sizes & presets */
const char *const *yc_facade_options(ycOPT_GROUP group, size_t *count_out);
unsigned yc_facade_io_gb_from_index(unsigned idx);
unsigned yc_facade_io_index_from_gb(unsigned gb);
uint32_t yc_facade_preset_mask(ycSTRESS_PRESET preset);

/* Generic field read/write on ycCONFIG (eliminates per-toolkit boilerplate) */
int yc_facade_get_field_int(const ycCONFIG *cfg, ycFIELD_ID field);
bool yc_facade_get_field_bool(const ycCONFIG *cfg, ycFIELD_ID field);
void yc_facade_get_field_text(const ycCONFIG *cfg, ycFIELD_ID field, char *out,
                              size_t out_size);
void yc_facade_set_field_int(ycCONFIG *cfg, ycFIELD_ID field, int value);
void yc_facade_set_field_bool(ycCONFIG *cfg, ycFIELD_ID field, bool value);
void yc_facade_set_field_text(ycCONFIG *cfg, ycFIELD_ID field,
                              const char *text);

/* Pure view-model formatting helpers */
void yc_facade_format_binary(const ycSTATE *state, ycBINARY_VIEW *out);
void yc_facade_format_telemetry(const ycSTATE *state,
                                const ycTELEMETRY *telemetry, bool running,
                                ycTELEMETRY_VIEW *out);
void yc_facade_compute_visibility(const ycCONFIG *cfg, ycVISIBILITY_VIEW *out);

/* Facade lifecycle & state access */
void yc_facade_init(ycFACADE *facade, const ycFACADE_OPS *ops, void *ctx);
void yc_facade_shutdown(ycFACADE *facade);
bool yc_facade_is_available(ycFACADE *facade);
const ycSTATE *yc_facade_state(ycFACADE *facade);
const ycCONFIG *yc_facade_config(const ycFACADE *facade);
void yc_facade_reload_state(ycFACADE *facade);
void yc_facade_apply_state(ycFACADE *facade, const ycSTATE *state);
void yc_facade_sync_topology(ycFACADE *facade, const char *cache_mask,
                             const char *freq_mask);
void yc_facade_set_config(ycFACADE *facade, const ycCONFIG *cfg);
bool yc_facade_log_dir(const ycFACADE *facade, char *out, size_t out_size);

/* Unified UI Actions */
bool yc_facade_start_run(ycFACADE *facade);
void yc_facade_abort(ycFACADE *facade);
bool yc_facade_handle_io(ycFACADE *facade);
bool yc_facade_query_hw(ycFACADE *facade);
bool yc_facade_run_iobench(ycFACADE *facade);
bool yc_facade_export_cfg(ycFACADE *facade, const char *path);
bool yc_facade_load_cfg(ycFACADE *facade, const char *path);
bool yc_facade_swap_add(ycFACADE *facade, const char *dir);
bool yc_facade_swap_remove(ycFACADE *facade, int index);
void yc_facade_apply_preset(ycFACADE *facade, ycSTRESS_PRESET preset);

/* Unified Extras Binary Path actions */
bool yc_facade_extras_validate_apply(ycFACADE *opt_facade, const char *path,
                                     ycBINARY_VIEW *view_out,
                                     ycSTATE *state_out);
bool yc_facade_extras_reprobe(ycFACADE *opt_facade, ycBINARY_VIEW *view_out,
                              ycSTATE *state_out);

#ifdef __cplusplus
}
#endif

#endif /* COMMON_YCRUNCHER_FACADE_H */
