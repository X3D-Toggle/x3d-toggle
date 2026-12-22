#include "ycruncher_facade.h"

#include "libc.h"
#include "xui.h"

static const char *const k_mem_units[] = {"MB", "GB", "Auto (Max Available)"};
static const char *const k_aff_modes[] = {
    "Auto (All Logical Cores)",
    "Cache CCD (V-Cache Pinning)",
    "Frequency CCD (Throughput Pinning)",
    "Custom Core / Bitmask",
};
static const char *const k_comp_modes[] = {
    "Single-Threaded",
    "Multi-Threaded (RAM Only)",
    "Multi-Threaded (Hybrid / Swap)",
};
static const char *const k_digit_mults[] = {"M", "B", "T"};
static const char *const k_alg_options[] = {
    "Auto (Optimal)", "Algorithm 0", "Algorithm 1",
    "Algorithm 2",    "Algorithm 3", "Algorithm 4",
};
static const char *const k_storage_modes[] = {
    "In-Memory (RAM)",
    "Swap Mode (Multi-Drive RAID-0)",
};
static const char *const k_time_units[] = {"Seconds", "Minutes", "Hours"};
static const char *const k_bbp_constants[] = {"Pi (Hex)"};
static const char *const k_io_access[] = {
    "Sequential Read/Write",
    "Random Access",
    "Sequential + Random",
};
static const char *const k_io_sizes[] = {
    "1 GB", "2 GB", "4 GB", "8 GB", "16 GB", "32 GB", "64 GB",
};
static const unsigned k_io_size_gb[] = {1, 2, 4, 8, 16, 32, 64};

static const char *const k_result_keys[YC_RESULT_ROW_COUNT] = {
    "Total Computation Time",
    "Wall Time",
    "CPU Utilization %",
    "Multi-core Efficiency %",
    "Peak Memory",
    "Validation Checksum",
};

static const char *const k_hw_keys[YC_HW_ROW_COUNT] = {
    "CPU Model",
    "Topology",
    "NUMA / Cores",
    "Dispatched ISA",
};

/* ---------- Canonical Single Layout Schema (Shared by GTK4 & Qt6) ---------- */

static const ycROW_DESC k_global_rows[] = {
    {.kind = YC_ROW_DROPDOWN,
     .title = "Operation Mode",
     .field_a = YC_FIELD_MODE,
     .opt_group = YC_OPT_MODES},
    {.kind = YC_ROW_CHECKBOX,
     .title = "Skip Warnings",
     .field_a = YC_FIELD_SKIP_WARNINGS,
     .label_a = "Skip startup warnings (skip-warnings)"},
    {.kind = YC_ROW_DROPDOWN,
     .title = "Process Priority",
     .field_a = YC_FIELD_PRIORITY,
     .opt_group = YC_OPT_PRIORITIES},
    {.kind = YC_ROW_NUM_DROPDOWN,
     .title = "Memory Limit",
     .field_a = YC_FIELD_MEM_LIMIT,
     .field_b = YC_FIELD_MEM_UNIT,
     .opt_group = YC_OPT_MEM_UNITS,
     .min_val = 1,
     .max_val = 2097152,
     .step_val = 1},
    {.kind = YC_ROW_CHECK_NUMBER,
     .title = "Thread Count",
     .field_a = YC_FIELD_THREADS_AUTO,
     .field_b = YC_FIELD_THREADS_COUNT,
     .label_a = "Auto (All Logical Cores)",
     .min_val = 1,
     .max_val = 1024,
     .step_val = 1,
     .dynamic_max_cpus = true},
    {.kind = YC_ROW_DROPDOWN_ENTRY,
     .title = "CPU Affinity / CCD Pinning",
     .subtitle = "Integrates with x3d-toggle V-Cache / Frequency CCD topology.",
     .field_a = YC_FIELD_AFFINITY_MODE,
     .field_b = YC_FIELD_AFFINITY_MASK,
     .opt_group = YC_OPT_AFFINITY_MODES,
     .label_b = "e.g. 0-7,16-23 or 0xFF"},
};

static const ycACTION_DESC k_global_actions[] = {
    {YC_ACT_START, "Start Run", YC_BTN_ACTION},
    {YC_ACT_ABORT, "Cancel / Abort", YC_BTN_DANGER},
    {YC_ACT_EXPORT_CFG, "Export .cfg Profile", YC_BTN_NORMAL},
    {YC_ACT_LOAD_CFG, "Load .cfg Profile", YC_BTN_NORMAL},
    {YC_ACT_OPEN_LOGS, "Open Log Directory", YC_BTN_NORMAL},
};

static const ycROW_DESC k_bench_rows[] = {
    {.kind = YC_ROW_DROPDOWN,
     .title = "Digit Size",
     .field_a = YC_FIELD_BENCH_SIZE,
     .opt_group = YC_OPT_BENCH_SIZES},
    {.kind = YC_ROW_DROPDOWN,
     .title = "Computation Mode",
     .field_a = YC_FIELD_BENCH_COMP,
     .opt_group = YC_OPT_BENCH_COMP_MODES},
    {.kind = YC_ROW_CHECKBOX,
     .title = "Output Digits",
     .subtitle = "Unchecked = Benchmark Only",
     .field_a = YC_FIELD_BENCH_OUTPUT_DIGITS,
     .label_a = "Write Decimal & Hex Output"},
    {.kind = YC_ROW_CHECKBOX,
     .title = "Validation File",
     .field_a = YC_FIELD_BENCH_VALIDATION,
     .label_a = "Generate .txt Validation Certificate"},
};

static const ycROW_DESC k_custom_rows[] = {
    {.kind = YC_ROW_DROPDOWN,
     .title = "Target Constant",
     .field_a = YC_FIELD_CUSTOM_CONST,
     .opt_group = YC_OPT_CONSTANTS},
    {.kind = YC_ROW_NUMBER,
     .title = "Sqrt(N) Radicand",
     .field_a = YC_FIELD_CUSTOM_SQRT_RADICAND,
     .min_val = 2,
     .max_val = 1000000000,
     .step_val = 1,
     .conditional_row = true},
    {.kind = YC_ROW_NUM_DROPDOWN,
     .title = "Precision / Digits",
     .field_a = YC_FIELD_CUSTOM_DIGITS,
     .field_b = YC_FIELD_CUSTOM_MULT,
     .opt_group = YC_OPT_DIGIT_MULTS,
     .min_val = 1,
     .max_val = 100000,
     .step_val = 1},
    {.kind = YC_ROW_DROPDOWN,
     .title = "Algorithm Selector",
     .field_a = YC_FIELD_CUSTOM_ALG,
     .opt_group = YC_OPT_ALGORITHMS},
    {.kind = YC_ROW_DUAL_CHECKBOX,
     .title = "Radix Output",
     .field_a = YC_FIELD_CUSTOM_RADIX_DEC,
     .field_b = YC_FIELD_CUSTOM_RADIX_HEX,
     .label_a = "Decimal (Base 10)",
     .label_b = "Hexadecimal (Base 16)"},
    {.kind = YC_ROW_DROPDOWN,
     .title = "Storage Mode",
     .field_a = YC_FIELD_CUSTOM_STORAGE,
     .opt_group = YC_OPT_STORAGE_MODES},
    {.kind = YC_ROW_SWAP_LIST,
     .title = "Multi-Drive RAID-0 Swap Paths",
     .conditional_row = true},
};

static const ycROW_DESC k_stress_rows[] = {
    {.kind = YC_ROW_NUM_DROPDOWN,
     .title = "Total Duration (-TL)",
     .field_a = YC_FIELD_STRESS_TOTAL,
     .field_b = YC_FIELD_STRESS_UNIT,
     .opt_group = YC_OPT_TIME_UNITS,
     .min_val = 1,
     .max_val = 86400,
     .step_val = 10},
    {.kind = YC_ROW_NUMBER,
     .title = "Time Per Test (seconds, -D)",
     .field_a = YC_FIELD_STRESS_PER_TEST,
     .min_val = 5,
     .max_val = 7200,
     .step_val = 5},
    {.kind = YC_ROW_CHECKBOX,
     .title = "Stop on Error",
     .field_a = YC_FIELD_STRESS_STOP_ERR,
     .label_a = "Halt Immediately on Verification Mismatch"},
    {.kind = YC_ROW_ENTRY,
     .title = "Logical Core / Thread Mask",
     .field_a = YC_FIELD_STRESS_MASK,
     .label_a = "Optional core/CCD mask (e.g. 0-7 or 0xFF)"},
    {.kind = YC_ROW_STRESS_SUITE,
     .title = "Test Suite Checklist"},
};

static const ycACTION_DESC k_stress_presets[] = {
    {YC_ACT_PRESET_ALL, "Select All", YC_BTN_NORMAL},
    {YC_ACT_PRESET_NONE, "Select None", YC_BTN_NORMAL},
    {YC_ACT_PRESET_IMC, "Preset: IMC & RAM", YC_BTN_NORMAL},
    {YC_ACT_PRESET_VDROOP, "Preset: Core Vdroop", YC_BTN_NORMAL},
};

static const ycROW_DESC k_bbp_rows[] = {
    {.kind = YC_ROW_DROPDOWN,
     .title = "Constant",
     .field_a = YC_FIELD_BBP_CONST,
     .opt_group = YC_OPT_BBP_CONSTANTS},
    {.kind = YC_ROW_ENTRY,
     .title = "Start Digit Offset",
     .field_a = YC_FIELD_BBP_OFFSET,
     .label_a = "64-bit hex offset (e.g. 1000000000)"},
    {.kind = YC_ROW_NUMBER,
     .title = "Digit Count / Length",
     .field_a = YC_FIELD_BBP_LENGTH,
     .min_val = 1,
     .max_val = 1000000,
     .step_val = 10},
    {.kind = YC_ROW_CHECKBOX,
     .title = "Verification Mode",
     .field_a = YC_FIELD_BBP_VERIFY,
     .label_a = "Compute & Verify Against Reference"},
};

static const ycROW_DESC k_verify_rows[] = {
    {.kind = YC_ROW_FILE_PICKER,
     .title = "Validation File",
     .field_a = YC_FIELD_VERIFY_PATH,
     .label_a = "Path to validation .txt or digit file",
     .action_id = YC_ACT_VERIFY_BROWSE},
};

static const ycROW_DESC k_sysinfo_rows[] = {
    {.kind = YC_ROW_INLINE_ACTION,
     .title = "Hardware & ISA Inspection",
     .subtitle = "Queries detected CPU model, topology, NUMA layout, and dispatched ISA binary.",
     .label_a = "Query Detected Hardware & ISA",
     .action_id = YC_ACT_QUERY_HW},
    {.kind = YC_ROW_FILE_PICKER,
     .title = "Target Directory",
     .field_a = YC_FIELD_IO_DIR,
     .label_a = "Target swap benchmark directory",
     .action_id = YC_ACT_IO_BROWSE},
    {.kind = YC_ROW_DROPDOWN,
     .title = "Access Pattern",
     .field_a = YC_FIELD_IO_ACCESS,
     .opt_group = YC_OPT_IO_ACCESS},
    {.kind = YC_ROW_DROPDOWN,
     .title = "Test Size",
     .field_a = YC_FIELD_IO_SIZE,
     .opt_group = YC_OPT_IO_SIZES},
};

static const ycACTION_DESC k_sysinfo_actions[] = {
    {YC_ACT_RUN_IOBENCH, "Run Swap Disk I/O Benchmark", YC_BTN_ACTION},
};

static const ycCARD_DESC k_layout_cards[YC_CARD_COUNT] = {
    {.id = YC_CARD_GLOBAL,
     .card_id = "yc-global",
     .title = "MODE & GLOBAL EXECUTION CONTROLS",
     .style = YC_CARD_STYLE_IMMEDIATE,
     .mode_filter = -1,
     .rows = k_global_rows,
     .row_count = sizeof(k_global_rows) / sizeof(k_global_rows[0]),
     .actions = k_global_actions,
     .action_count = sizeof(k_global_actions) / sizeof(k_global_actions[0])},
    {.id = YC_CARD_BENCH,
     .card_id = "yc-bench",
     .title = "BENCHMARK PI PARAMETERS (bench)",
     .style = YC_CARD_STYLE_IMMEDIATE,
     .mode_filter = (int)YC_MODE_BENCH,
     .rows = k_bench_rows,
     .row_count = sizeof(k_bench_rows) / sizeof(k_bench_rows[0])},
    {.id = YC_CARD_CUSTOM,
     .card_id = "yc-custom",
     .title = "CUSTOM COMPUTE PARAMETERS (custom)",
     .style = YC_CARD_STYLE_IMMEDIATE,
     .mode_filter = (int)YC_MODE_CUSTOM,
     .rows = k_custom_rows,
     .row_count = sizeof(k_custom_rows) / sizeof(k_custom_rows[0])},
    {.id = YC_CARD_STRESS,
     .card_id = "yc-stress",
     .title = "COMPONENT STRESS TESTER (stress)",
     .style = YC_CARD_STYLE_IMMEDIATE,
     .mode_filter = (int)YC_MODE_STRESS,
     .rows = k_stress_rows,
     .row_count = sizeof(k_stress_rows) / sizeof(k_stress_rows[0])},
    {.id = YC_CARD_BBP,
     .card_id = "yc-bbp",
     .title = "BBP DIGIT EXTRACTOR (bench-bbp / bbp)",
     .style = YC_CARD_STYLE_IMMEDIATE,
     .mode_filter = (int)YC_MODE_BBP,
     .rows = k_bbp_rows,
     .row_count = sizeof(k_bbp_rows) / sizeof(k_bbp_rows[0])},
    {.id = YC_CARD_VERIFY,
     .card_id = "yc-verify",
     .title = "DIGIT VIEWER / VALIDATION VERIFY",
     .style = YC_CARD_STYLE_IMMEDIATE,
     .mode_filter = (int)YC_MODE_VERIFY,
     .rows = k_verify_rows,
     .row_count = sizeof(k_verify_rows) / sizeof(k_verify_rows[0])},
    {.id = YC_CARD_SYSINFO_IO,
     .card_id = "yc-sysinfo",
     .title = "SYSTEM INFO & DISK I/O BENCHMARK",
     .style = YC_CARD_STYLE_IMMEDIATE,
     .mode_filter = (int)YC_MODE_SYSINFO_IO,
     .rows = k_sysinfo_rows,
     .row_count = sizeof(k_sysinfo_rows) / sizeof(k_sysinfo_rows[0]),
     .actions = k_sysinfo_actions,
     .action_count = sizeof(k_sysinfo_actions) / sizeof(k_sysinfo_actions[0])},
    {.id = YC_CARD_TELEMETRY,
     .card_id = "yc-telemetry",
     .title = "TELEMETRY & LIVE OUTPUT",
     .style = YC_CARD_STYLE_CURRENT,
     .mode_filter = -1},
    {.id = YC_CARD_ENGINE,
     .card_id = "yc-engine",
     .title = "Y-CRUNCHER ENGINE",
     .style = YC_CARD_STYLE_CURRENT,
     .mode_filter = -1},
};

static void copy_text(char *dst, size_t dst_size, const char *src) {
  if (!dst || dst_size == 0)
    return;
  if (!src) {
    dst[0] = '\0';
    return;
  }
  size_t len = strlen(src);
  if (len >= dst_size)
    len = dst_size - 1;
  memcpy(dst, src, len);
  dst[len] = '\0';
}

const ycCARD_DESC *yc_facade_layout_cards(size_t *count_out) {
  if (count_out)
    *count_out = YC_CARD_COUNT;
  return k_layout_cards;
}

const ycACTION_DESC *yc_facade_stress_presets(size_t *count_out) {
  if (count_out)
    *count_out = sizeof(k_stress_presets) / sizeof(k_stress_presets[0]);
  return k_stress_presets;
}

const char *const *yc_facade_options(ycOPT_GROUP group, size_t *count_out) {
  const char *const *ptr = NULL;
  size_t count = 0;

  switch (group) {
  case YC_OPT_MODES:
    ptr = yc_mode_labels();
    count = yc_mode_count();
    break;
  case YC_OPT_PRIORITIES:
    ptr = yc_priority_labels();
    count = yc_priority_count();
    break;
  case YC_OPT_MEM_UNITS:
    ptr = k_mem_units;
    count = sizeof(k_mem_units) / sizeof(k_mem_units[0]);
    break;
  case YC_OPT_AFFINITY_MODES:
    ptr = k_aff_modes;
    count = sizeof(k_aff_modes) / sizeof(k_aff_modes[0]);
    break;
  case YC_OPT_BENCH_SIZES:
    ptr = yc_bench_size_labels();
    count = yc_bench_size_count();
    break;
  case YC_OPT_BENCH_COMP_MODES:
    ptr = k_comp_modes;
    count = sizeof(k_comp_modes) / sizeof(k_comp_modes[0]);
    break;
  case YC_OPT_CONSTANTS:
    ptr = yc_constant_labels();
    count = yc_constant_count();
    break;
  case YC_OPT_DIGIT_MULTS:
    ptr = k_digit_mults;
    count = sizeof(k_digit_mults) / sizeof(k_digit_mults[0]);
    break;
  case YC_OPT_ALGORITHMS:
    ptr = k_alg_options;
    count = sizeof(k_alg_options) / sizeof(k_alg_options[0]);
    break;
  case YC_OPT_STORAGE_MODES:
    ptr = k_storage_modes;
    count = sizeof(k_storage_modes) / sizeof(k_storage_modes[0]);
    break;
  case YC_OPT_TIME_UNITS:
    ptr = k_time_units;
    count = sizeof(k_time_units) / sizeof(k_time_units[0]);
    break;
  case YC_OPT_BBP_CONSTANTS:
    ptr = k_bbp_constants;
    count = sizeof(k_bbp_constants) / sizeof(k_bbp_constants[0]);
    break;
  case YC_OPT_IO_ACCESS:
    ptr = k_io_access;
    count = sizeof(k_io_access) / sizeof(k_io_access[0]);
    break;
  case YC_OPT_IO_SIZES:
    ptr = k_io_sizes;
    count = sizeof(k_io_sizes) / sizeof(k_io_sizes[0]);
    break;
  default:
    break;
  }

  if (count_out)
    *count_out = count;
  return ptr;
}

unsigned yc_facade_io_gb_from_index(unsigned idx) {
  size_t count = sizeof(k_io_size_gb) / sizeof(k_io_size_gb[0]);
  return idx < count ? k_io_size_gb[idx] : 1U;
}

unsigned yc_facade_io_index_from_gb(unsigned gb) {
  size_t count = sizeof(k_io_size_gb) / sizeof(k_io_size_gb[0]);
  for (size_t i = 0; i < count; i++) {
    if (k_io_size_gb[i] == gb)
      return (unsigned)i;
  }
  return 0;
}

uint32_t yc_facade_preset_mask(ycSTRESS_PRESET preset) {
  switch (preset) {
  case YC_PRESET_ALL:
    return YC_TEST_ALL;
  case YC_PRESET_NONE:
    return 0;
  case YC_PRESET_IMC:
    return YC_PRESET_IMC_RAM;
  case YC_PRESET_VDROOP:
    return YC_PRESET_CORE_VDROOP;
  default:
    return YC_TEST_ALL;
  }
}

/* ---------- Generic Field Accessors on ycCONFIG ---------- */

int yc_facade_get_field_int(const ycCONFIG *c, ycFIELD_ID f) {
  if (!c)
    return 0;
  switch (f) {
  case YC_FIELD_MODE:
    return (int)c->mode;
  case YC_FIELD_PRIORITY:
    return (int)c->priority;
  case YC_FIELD_MEM_LIMIT:
    return (int)c->mem_limit_value;
  case YC_FIELD_MEM_UNIT:
    return (int)c->mem_unit;
  case YC_FIELD_THREADS_COUNT:
    return (int)c->thread_count;
  case YC_FIELD_AFFINITY_MODE:
    return (int)c->affinity_mode;
  case YC_FIELD_BENCH_SIZE:
    return (int)c->bench_size_index;
  case YC_FIELD_BENCH_COMP:
    return (int)c->bench_comp_mode;
  case YC_FIELD_CUSTOM_CONST:
    return (int)c->custom_constant;
  case YC_FIELD_CUSTOM_SQRT_RADICAND:
    return (int)c->custom_sqrt_radicand;
  case YC_FIELD_CUSTOM_DIGITS:
    return (int)c->custom_digits_value;
  case YC_FIELD_CUSTOM_MULT:
    return (int)c->custom_digits_mult;
  case YC_FIELD_CUSTOM_ALG:
    return c->custom_algorithm < 0 ? 0 : c->custom_algorithm + 1;
  case YC_FIELD_CUSTOM_STORAGE:
    return (int)c->custom_storage_mode;
  case YC_FIELD_STRESS_TOTAL:
    return (int)c->stress_total_value;
  case YC_FIELD_STRESS_UNIT:
    return (int)c->stress_total_unit;
  case YC_FIELD_STRESS_PER_TEST:
    return (int)c->stress_per_test_sec;
  case YC_FIELD_BBP_CONST:
    return (int)c->bbp_constant_index;
  case YC_FIELD_BBP_LENGTH:
    return (int)c->bbp_length;
  case YC_FIELD_IO_ACCESS:
    return (int)c->io_access_mode;
  case YC_FIELD_IO_SIZE:
    return (int)yc_facade_io_index_from_gb(c->io_test_size_gb);
  default:
    return 0;
  }
}

bool yc_facade_get_field_bool(const ycCONFIG *c, ycFIELD_ID f) {
  if (!c)
    return false;
  switch (f) {
  case YC_FIELD_SKIP_WARNINGS:
    return c->skip_warnings;
  case YC_FIELD_THREADS_AUTO:
    return c->threads_auto;
  case YC_FIELD_BENCH_OUTPUT_DIGITS:
    return c->bench_output_digits;
  case YC_FIELD_BENCH_VALIDATION:
    return c->bench_validation_file;
  case YC_FIELD_CUSTOM_RADIX_DEC:
    return c->custom_radix_dec;
  case YC_FIELD_CUSTOM_RADIX_HEX:
    return c->custom_radix_hex;
  case YC_FIELD_STRESS_STOP_ERR:
    return c->stress_stop_on_error;
  case YC_FIELD_BBP_VERIFY:
    return c->bbp_verify;
  default:
    return false;
  }
}

void yc_facade_get_field_text(const ycCONFIG *c, ycFIELD_ID f, char *out,
                              size_t out_size) {
  if (!out || out_size == 0)
    return;
  out[0] = '\0';
  if (!c)
    return;
  switch (f) {
  case YC_FIELD_AFFINITY_MASK:
    copy_text(out, out_size, c->affinity_mask);
    break;
  case YC_FIELD_STRESS_MASK:
    copy_text(out, out_size, c->stress_core_mask);
    break;
  case YC_FIELD_BBP_OFFSET:
    printf_sn(out, out_size, "%llu", (unsigned long long)c->bbp_offset);
    break;
  case YC_FIELD_VERIFY_PATH:
    copy_text(out, out_size, c->verify_file_path);
    break;
  case YC_FIELD_IO_DIR:
    copy_text(out, out_size, c->io_target_dir);
    break;
  default:
    break;
  }
}

void yc_facade_set_field_int(ycCONFIG *c, ycFIELD_ID f, int v) {
  if (!c)
    return;
  if (v < 0)
    v = 0;
  switch (f) {
  case YC_FIELD_MODE:
    if (v < YC_MODE_COUNT)
      c->mode = (ycMODE)v;
    break;
  case YC_FIELD_PRIORITY:
    if (v < YC_PRIO_COUNT)
      c->priority = (ycPRIORITY)v;
    break;
  case YC_FIELD_MEM_LIMIT:
    c->mem_limit_value = (uint64_t)v;
    break;
  case YC_FIELD_MEM_UNIT:
    if (v <= YC_MEM_AUTO)
      c->mem_unit = (ycMEM_UNIT)v;
    break;
  case YC_FIELD_THREADS_COUNT:
    c->thread_count = (unsigned)v;
    break;
  case YC_FIELD_AFFINITY_MODE:
    if (v <= YC_AFF_CUSTOM_MASK)
      c->affinity_mode = (ycAFFINITY_MODE)v;
    break;
  case YC_FIELD_BENCH_SIZE:
    c->bench_size_index = (unsigned)v;
    break;
  case YC_FIELD_BENCH_COMP:
    if (v <= YC_COMP_MULTI_SWAP)
      c->bench_comp_mode = (ycCOMP_MODE)v;
    break;
  case YC_FIELD_CUSTOM_CONST:
    if (v < YC_CONST_COUNT)
      c->custom_constant = (ycCONSTANT)v;
    break;
  case YC_FIELD_CUSTOM_SQRT_RADICAND:
    c->custom_sqrt_radicand = (uint64_t)v;
    break;
  case YC_FIELD_CUSTOM_DIGITS:
    c->custom_digits_value = (uint64_t)v;
    break;
  case YC_FIELD_CUSTOM_MULT:
    if (v <= YC_MULT_T)
      c->custom_digits_mult = (ycDIGIT_MULT)v;
    break;
  case YC_FIELD_CUSTOM_ALG:
    c->custom_algorithm = v == 0 ? -1 : v - 1;
    break;
  case YC_FIELD_CUSTOM_STORAGE:
    if (v <= YC_STORAGE_SWAP)
      c->custom_storage_mode = (ycSTORAGE_MODE)v;
    break;
  case YC_FIELD_STRESS_TOTAL:
    c->stress_total_value = (unsigned)v;
    break;
  case YC_FIELD_STRESS_UNIT:
    if (v <= YC_TIME_HOUR)
      c->stress_total_unit = (ycTIME_UNIT)v;
    break;
  case YC_FIELD_STRESS_PER_TEST:
    c->stress_per_test_sec = (unsigned)v;
    break;
  case YC_FIELD_BBP_CONST:
    c->bbp_constant_index = (unsigned)v;
    break;
  case YC_FIELD_BBP_LENGTH:
    c->bbp_length = (unsigned)v;
    break;
  case YC_FIELD_IO_ACCESS:
    if (v <= YC_IO_BOTH)
      c->io_access_mode = (ycIO_ACCESS)v;
    break;
  case YC_FIELD_IO_SIZE:
    c->io_test_size_gb = yc_facade_io_gb_from_index((unsigned)v);
    break;
  default:
    break;
  }
}

void yc_facade_set_field_bool(ycCONFIG *c, ycFIELD_ID f, bool v) {
  if (!c)
    return;
  switch (f) {
  case YC_FIELD_SKIP_WARNINGS:
    c->skip_warnings = v;
    break;
  case YC_FIELD_THREADS_AUTO:
    c->threads_auto = v;
    break;
  case YC_FIELD_BENCH_OUTPUT_DIGITS:
    c->bench_output_digits = v;
    break;
  case YC_FIELD_BENCH_VALIDATION:
    c->bench_validation_file = v;
    break;
  case YC_FIELD_CUSTOM_RADIX_DEC:
    c->custom_radix_dec = v;
    break;
  case YC_FIELD_CUSTOM_RADIX_HEX:
    c->custom_radix_hex = v;
    break;
  case YC_FIELD_STRESS_STOP_ERR:
    c->stress_stop_on_error = v;
    break;
  case YC_FIELD_BBP_VERIFY:
    c->bbp_verify = v;
    break;
  default:
    break;
  }
}

void yc_facade_set_field_text(ycCONFIG *c, ycFIELD_ID f, const char *text) {
  if (!c)
    return;
  const char *s = text ? text : "";
  switch (f) {
  case YC_FIELD_AFFINITY_MASK:
    copy_text(c->affinity_mask, sizeof(c->affinity_mask), s);
    break;
  case YC_FIELD_STRESS_MASK:
    copy_text(c->stress_core_mask, sizeof(c->stress_core_mask), s);
    break;
  case YC_FIELD_BBP_OFFSET:
    if (s[0])
      c->bbp_offset = (uint64_t)strtoull(s, NULL, 10);
    break;
  case YC_FIELD_VERIFY_PATH:
    copy_text(c->verify_file_path, sizeof(c->verify_file_path), s);
    break;
  case YC_FIELD_IO_DIR:
    copy_text(c->io_target_dir, sizeof(c->io_target_dir), s);
    break;
  default:
    break;
  }
}

/* ---------- View Formatting ---------- */

void yc_facade_format_binary(const ycSTATE *state, ycBINARY_VIEW *out) {
  if (!out)
    return;
  memset(out, 0, sizeof(*out));
  if (!state) {
    copy_text(out->badge_text, sizeof(out->badge_text),
              "y-cruncher not detected — configure in Extras");
    copy_text(out->extras_status, sizeof(out->extras_status),
              "y-cruncher not detected — configure in Extras");
    return;
  }

  out->available = state->available;
  copy_text(out->binary_path, sizeof(out->binary_path), state->binary_path);
  copy_text(out->extras_status, sizeof(out->extras_status),
            state->status_message[0]
                ? state->status_message
                : (state->available
                       ? "Valid"
                       : "y-cruncher not detected — configure in Extras"));

  if (state->available) {
    printf_sn(out->badge_text, sizeof(out->badge_text),
              "Binary: %s  |  %s%s%s", state->binary_path,
              state->version[0] ? state->version : "Valid",
              state->isa_target[0] ? "  |  ISA: " : "", state->isa_target);
  } else {
    copy_text(out->badge_text, sizeof(out->badge_text), out->extras_status);
  }
}

void yc_facade_compute_visibility(const ycCONFIG *cfg, ycVISIBILITY_VIEW *out) {
  if (!cfg || !out)
    return;
  out->active_mode = cfg->mode;
  out->mem_limit_enabled = (cfg->mem_unit != YC_MEM_AUTO);
  out->auto_mem_gib = yc_auto_usable_memory_gib();
  out->thread_spin_enabled = !cfg->threads_auto;
  out->affinity_mask_enabled = (cfg->affinity_mode == YC_AFF_CUSTOM_MASK);
  out->sqrt_radicand_visible = (cfg->custom_constant == YC_CONST_SQRTN);
  out->swap_paths_visible = (cfg->custom_storage_mode == YC_STORAGE_SWAP);
}

static void format_fixed_tenths(double val, char *out, size_t out_size) {
  if (val < 0.0) {
    copy_text(out, out_size, "--");
    return;
  }
  unsigned long long scaled = (unsigned long long)(val * 100.0 + 0.5);
  printf_sn(out, out_size, "%llu.%02llus", scaled / 100ULL, scaled % 100ULL);
}

static void format_kv_block(const char *const *keys, char values[][128],
                            size_t count, size_t key_width, char *out,
                            size_t out_size) {
  size_t pos = 0;
  out[0] = '\0';
  for (size_t i = 0; i < count; i++) {
    size_t klen = strlen(keys[i]);
    if (pos + 4 >= out_size)
      break;
    out[pos++] = ' ';
    out[pos++] = ' ';
    for (size_t j = 0; j < klen && pos + 2 < out_size; j++)
      out[pos++] = keys[i][j];
    if (pos + 2 < out_size)
      out[pos++] = ':';
    size_t pad = key_width > klen ? key_width - klen : 1;
    for (size_t p = 0; p < pad && pos + 2 < out_size; p++)
      out[pos++] = ' ';
    int w = printf_sn(out + pos, out_size - pos, "%s%s", values[i],
                      i + 1 < count ? "\n" : "");
    if (w > 0 && pos + (size_t)w < out_size)
      pos += (size_t)w;
  }
  out[pos] = '\0';
}

void yc_facade_format_telemetry(const ycSTATE *state,
                                const ycTELEMETRY *telemetry, bool running,
                                ycTELEMETRY_VIEW *out) {
  if (!out)
    return;
  memset(out, 0, sizeof(*out));
  for (size_t i = 0; i < YC_RESULT_ROW_COUNT; i++) {
    out->result_keys[i] = k_result_keys[i];
    copy_text(out->result_values[i], sizeof(out->result_values[i]), "--");
  }
  for (size_t i = 0; i < YC_HW_ROW_COUNT; i++) {
    out->hw_keys[i] = k_hw_keys[i];
    copy_text(out->hw_values[i], sizeof(out->hw_values[i]), "--");
  }

  out->running = running;
  out->active_mode = telemetry ? telemetry->active_mode : YC_MODE_BENCH;
  copy_text(out->tile_labels[0], sizeof(out->tile_labels[0]), "COMPUTE");
  copy_text(out->tile_labels[1], sizeof(out->tile_labels[1]), "WALL");
  copy_text(out->tile_labels[2], sizeof(out->tile_labels[2]), "EFFICIENCY");
  copy_text(out->tile_labels[3], sizeof(out->tile_labels[3]), "PEAK RAM");
  for (size_t i = 0; i < 4; i++)
    copy_text(out->tile_values[i], sizeof(out->tile_values[i]), "--");

  if (!telemetry) {
    out->status = YC_STATUS_IDLE;
    copy_text(out->status_badge, sizeof(out->status_badge), "IDLE");
    copy_text(out->progress_text, sizeof(out->progress_text), "Idle");
    copy_text(out->meta_text, sizeof(out->meta_text),
              "Elapsed: 0.00s  |  ETA: --  |  Memory: --  |  Swap: --  |  Plane: --");
  } else {
    out->status = telemetry->status;
    copy_text(out->status_badge, sizeof(out->status_badge),
              yc_status_badge_text(telemetry));
    out->progress_fraction =
        telemetry->status == YC_STATUS_IDLE ? 0.0 : telemetry->progress;
    if (telemetry->active_kernel[0]) {
      printf_sn(out->progress_text, sizeof(out->progress_text), "%s [%s]",
                telemetry->stage_label, telemetry->active_kernel);
    } else {
      copy_text(out->progress_text, sizeof(out->progress_text),
                telemetry->stage_label[0] ? telemetry->stage_label : "Idle");
    }

    char elapsed_str[32], eta_str[32];
    format_fixed_tenths(telemetry->elapsed_sec, elapsed_str, sizeof(elapsed_str));
    format_fixed_tenths(telemetry->eta_sec, eta_str, sizeof(eta_str));
    const char *mem_disp = telemetry->memory_footprint[0]
                               ? telemetry->memory_footprint
                               : (telemetry->stress_ram_alloc[0]
                                      ? telemetry->stress_ram_alloc
                                      : "--");
    printf_sn(out->meta_text, sizeof(out->meta_text),
              "Elapsed: %s  |  ETA: %s  |  Memory: %s  |  Swap: %s  |  Plane: %s",
              elapsed_str, eta_str, mem_disp,
              telemetry->swap_footprint[0] ? telemetry->swap_footprint : "--",
              telemetry->used_slave_mode ? "TCP Slave JSON" : "One-Shot CLI");

    if (telemetry->total_compute_time[0])
      copy_text(out->result_values[0], sizeof(out->result_values[0]),
                telemetry->total_compute_time);
    if (telemetry->wall_time[0])
      copy_text(out->result_values[1], sizeof(out->result_values[1]),
                telemetry->wall_time);
    if (telemetry->cpu_utilization[0])
      copy_text(out->result_values[2], sizeof(out->result_values[2]),
                telemetry->cpu_utilization);
    if (telemetry->multicore_efficiency[0])
      copy_text(out->result_values[3], sizeof(out->result_values[3]),
                telemetry->multicore_efficiency);
    if (telemetry->peak_memory[0])
      copy_text(out->result_values[4], sizeof(out->result_values[4]),
                telemetry->peak_memory);
    if (telemetry->validation_checksum[0])
      copy_text(out->result_values[5], sizeof(out->result_values[5]),
                telemetry->validation_checksum);

    bool is_stress =
        (telemetry->active_mode == YC_MODE_STRESS) ||
        telemetry->stress_has_iteration ||
        telemetry->stress_speed[0] ||
        telemetry->stress_passed_count > 0 ||
        telemetry->stress_failed_count > 0;
    bool is_iobench =
        (telemetry->active_mode == YC_MODE_SYSINFO_IO) &&
        (telemetry->io_read_speed[0] || telemetry->io_write_speed[0]);

    if (is_stress) {
      copy_text(out->tile_labels[0], sizeof(out->tile_labels[0]), "ELAPSED");
      copy_text(out->tile_labels[1], sizeof(out->tile_labels[1]), "ITERATIONS");
      copy_text(out->tile_labels[2], sizeof(out->tile_labels[2]), "SPEED");
      copy_text(out->tile_labels[3], sizeof(out->tile_labels[3]), "RAM ALLOC");

      if (telemetry->stress_elapsed[0])
        copy_text(out->tile_values[0], sizeof(out->tile_values[0]),
                  telemetry->stress_elapsed);
      else if (telemetry->elapsed_sec > 0.0)
        copy_text(out->tile_values[0], sizeof(out->tile_values[0]),
                  elapsed_str);

      if (telemetry->stress_iterations > 0 || telemetry->stress_has_iteration) {
        if (telemetry->stress_failed_count > 0) {
          printf_sn(out->tile_values[1], sizeof(out->tile_values[1]),
                    "%u (%u failed)", telemetry->stress_iterations,
                    telemetry->stress_failed_count);
        } else if (telemetry->stress_passed_count > 0) {
          printf_sn(out->tile_values[1], sizeof(out->tile_values[1]),
                    "%u (%u passed)", telemetry->stress_iterations,
                    telemetry->stress_passed_count);
        } else {
          printf_sn(out->tile_values[1], sizeof(out->tile_values[1]), "%u",
                    telemetry->stress_iterations);
        }
      }

      if (telemetry->stress_speed[0])
        copy_text(out->tile_values[2], sizeof(out->tile_values[2]),
                  telemetry->stress_speed);

      if (telemetry->stress_ram_alloc[0])
        copy_text(out->tile_values[3], sizeof(out->tile_values[3]),
                  telemetry->stress_ram_alloc);
      else if (telemetry->stress_reported_mem[0])
        copy_text(out->tile_values[3], sizeof(out->tile_values[3]),
                  telemetry->stress_reported_mem);
      else if (telemetry->peak_memory[0])
        copy_text(out->tile_values[3], sizeof(out->tile_values[3]),
                  telemetry->peak_memory);
    } else if (is_iobench) {
      copy_text(out->tile_labels[0], sizeof(out->tile_labels[0]), "READ SPEED");
      copy_text(out->tile_labels[1], sizeof(out->tile_labels[1]), "WRITE SPEED");
      copy_text(out->tile_labels[2], sizeof(out->tile_labels[2]), "WALL");
      copy_text(out->tile_labels[3], sizeof(out->tile_labels[3]), "PEAK RAM");
      if (telemetry->io_read_speed[0])
        copy_text(out->tile_values[0], sizeof(out->tile_values[0]),
                  telemetry->io_read_speed);
      if (telemetry->io_write_speed[0])
        copy_text(out->tile_values[1], sizeof(out->tile_values[1]),
                  telemetry->io_write_speed);
      copy_text(out->tile_values[2], sizeof(out->tile_values[2]),
                telemetry->wall_time[0] ? telemetry->wall_time : elapsed_str);
      if (telemetry->peak_memory[0])
        copy_text(out->tile_values[3], sizeof(out->tile_values[3]),
                  telemetry->peak_memory);
    } else {
      copy_text(out->tile_values[0], sizeof(out->tile_values[0]),
                out->result_values[0]);
      if (telemetry->wall_time[0])
        copy_text(out->tile_values[1], sizeof(out->tile_values[1]),
                  telemetry->wall_time);
      else if (!running && telemetry->status != YC_STATUS_IDLE &&
               telemetry->elapsed_sec > 0.0)
        copy_text(out->tile_values[1], sizeof(out->tile_values[1]),
                  elapsed_str);
      copy_text(out->tile_values[2], sizeof(out->tile_values[2]),
                out->result_values[3]);
      copy_text(out->tile_values[3], sizeof(out->tile_values[3]),
                out->result_values[4]);
    }

    if (telemetry->cpu_model[0])
      copy_text(out->hw_values[0], sizeof(out->hw_values[0]),
                telemetry->cpu_model);
    if (telemetry->topology_summary[0])
      copy_text(out->hw_values[1], sizeof(out->hw_values[1]),
                telemetry->topology_summary);
    if (telemetry->numa_summary[0])
      copy_text(out->hw_values[2], sizeof(out->hw_values[2]),
                telemetry->numa_summary);
  }

  const char *isa = (telemetry && telemetry->isa_dispatched[0])
                        ? telemetry->isa_dispatched
                        : (state && state->isa_target[0] ? state->isa_target
                                                         : "--");
  copy_text(out->hw_values[3], sizeof(out->hw_values[3]), isa);

  format_kv_block(out->result_keys, out->result_values, YC_RESULT_ROW_COUNT, 26,
                  out->results_kv_text, sizeof(out->results_kv_text));
  format_kv_block(out->hw_keys, out->hw_values, YC_HW_ROW_COUNT, 18,
                  out->hw_kv_text, sizeof(out->hw_kv_text));
  printf_sn(out->hw_inline_summary, sizeof(out->hw_inline_summary),
            "CPU: %s  |  Topology: %s  |  NUMA: %s  |  ISA: %s",
            out->hw_values[0], out->hw_values[1], out->hw_values[2],
            out->hw_values[3]);
}

/* ---------- Facade Orchestration ---------- */

static void emit_binary(ycFACADE *f) {
  if (!f || !f->ops.on_binary_changed)
    return;
  ycBINARY_VIEW bv;
  yc_facade_format_binary(&f->state, &bv);
  f->ops.on_binary_changed(&bv, f->ctx);
}

static void emit_config(ycFACADE *f) {
  if (!f || !f->ops.on_config_changed)
    return;
  ycVISIBILITY_VIEW vis;
  yc_facade_compute_visibility(&f->cfg, &vis);
  f->ops.on_config_changed(&f->cfg, &vis, f->ctx);
}

static void emit_telemetry(ycFACADE *f, const ycTELEMETRY *t) {
  if (!f || !f->ops.on_telemetry_changed)
    return;
  ycTELEMETRY_VIEW tv;
  yc_facade_format_telemetry(&f->state, t,
                             f->session && yc_session_is_running(f->session),
                             &tv);
  f->ops.on_telemetry_changed(&tv, f->ctx);
}

static void emit_watches(ycFACADE *f, int pipe_fd, int aux_fd) {
  if (!f)
    return;
  if (f->watched_pipe_fd == pipe_fd && f->watched_aux_fd == aux_fd)
    return;
  f->watched_pipe_fd = pipe_fd;
  f->watched_aux_fd = aux_fd;
  if (f->ops.on_watches_changed)
    f->ops.on_watches_changed(pipe_fd, aux_fd, f->ctx);
}

static void emit_notify(ycFACADE *f, const char *msg) {
  if (f && f->ops.on_notify && msg && msg[0])
    f->ops.on_notify(msg, f->ctx);
}

static void on_session_log_cb(const char *text, size_t len, void *userdata) {
  ycFACADE *f = userdata;
  if (f && f->ops.on_log_output && text && len > 0)
    f->ops.on_log_output(text, len, false, f->ctx);
}

static void on_session_telemetry_cb(const ycTELEMETRY *t, void *userdata) {
  ycFACADE *f = userdata;
  if (f)
    emit_telemetry(f, t);
}

static void ensure_loaded(ycFACADE *f) {
  if (f && !f->state_loaded) {
    (void)yc_state_load(&f->state);
    f->state_loaded = true;
  }
}

void yc_facade_init(ycFACADE *facade, const ycFACADE_OPS *ops, void *ctx) {
  if (!facade)
    return;
  memset(facade, 0, sizeof(*facade));
  if (ops)
    facade->ops = *ops;
  facade->ctx = ctx;
  facade->watched_pipe_fd = -1;
  facade->watched_aux_fd = -1;

  ensure_loaded(facade);
  yc_config_init_defaults(&facade->cfg);

  emit_binary(facade);
  emit_config(facade);
  ycTELEMETRY init_t;
  yc_telemetry_reset(&init_t);
  emit_telemetry(facade, &init_t);
  if (facade->ops.on_log_output) {
    static const char k_ready[] = "Ready. Select a mode and click Start Run.\n";
    facade->ops.on_log_output(k_ready, sizeof(k_ready) - 1, true, facade->ctx);
  }
}

void yc_facade_shutdown(ycFACADE *facade) {
  if (!facade)
    return;
  emit_watches(facade, -1, -1);
  if (facade->session) {
    yc_session_free(facade->session);
    facade->session = NULL;
  }
}

bool yc_facade_is_available(ycFACADE *facade) {
  if (!facade) {
    ycSTATE st;
    return yc_state_load(&st) && st.available;
  }
  ensure_loaded(facade);
  return facade->state.available;
}

const ycSTATE *yc_facade_state(ycFACADE *facade) {
  if (!facade)
    return NULL;
  ensure_loaded(facade);
  return &facade->state;
}

const ycCONFIG *yc_facade_config(const ycFACADE *facade) {
  return facade ? &facade->cfg : NULL;
}

void yc_facade_reload_state(ycFACADE *facade) {
  if (!facade)
    return;
  (void)yc_state_load(&facade->state);
  facade->state_loaded = true;
  emit_binary(facade);
}

void yc_facade_apply_state(ycFACADE *facade, const ycSTATE *state) {
  if (!facade)
    return;
  if (state) {
    facade->state = *state;
    facade->state_loaded = true;
  } else {
    (void)yc_state_load(&facade->state);
    facade->state_loaded = true;
  }
  emit_binary(facade);
}

void yc_facade_sync_topology(ycFACADE *facade, const char *cache_mask,
                             const char *freq_mask) {
  if (!facade)
    return;
  copy_text(facade->cfg.cache_ccd_mask, sizeof(facade->cfg.cache_ccd_mask),
            cache_mask);
  copy_text(facade->cfg.freq_ccd_mask, sizeof(facade->cfg.freq_ccd_mask),
            freq_mask);
}

void yc_facade_set_config(ycFACADE *facade, const ycCONFIG *cfg) {
  if (!facade || !cfg)
    return;
  char prev_cache[YC_MASK_MAX], prev_freq[YC_MASK_MAX];
  copy_text(prev_cache, sizeof(prev_cache), facade->cfg.cache_ccd_mask);
  copy_text(prev_freq, sizeof(prev_freq), facade->cfg.freq_ccd_mask);
  facade->cfg = *cfg;
  if (!facade->cfg.cache_ccd_mask[0] && prev_cache[0])
    copy_text(facade->cfg.cache_ccd_mask, sizeof(facade->cfg.cache_ccd_mask),
              prev_cache);
  if (!facade->cfg.freq_ccd_mask[0] && prev_freq[0])
    copy_text(facade->cfg.freq_ccd_mask, sizeof(facade->cfg.freq_ccd_mask),
              prev_freq);
}

bool yc_facade_log_dir(const ycFACADE *facade, char *out, size_t out_size) {
  if (!out || out_size == 0)
    return false;
  if (facade && facade->cfg.log_dir[0]) {
    copy_text(out, out_size, facade->cfg.log_dir);
    return true;
  }
  return yc_default_log_dir(out, out_size);
}

bool yc_facade_start_run(ycFACADE *facade) {
  if (!facade)
    return false;
  ensure_loaded(facade);
  if (!facade->session)
    facade->session =
        yc_session_new(on_session_log_cb, on_session_telemetry_cb, facade);
  if (!facade->session)
    return false;
  if (yc_session_is_running(facade->session)) {
    emit_notify(facade, "y-cruncher run is already active");
    return false;
  }

  char preview[1024], header[1088];
  if (yc_format_command_preview(&facade->state, &facade->cfg, preview,
                                sizeof(preview))) {
    int n = printf_sn(header, sizeof(header), "$ %s\n\n", preview);
    if (facade->ops.on_log_output && n > 0)
      facade->ops.on_log_output(header, (size_t)n, true, facade->ctx);
  } else if (facade->ops.on_log_output) {
    facade->ops.on_log_output("", 0, true, facade->ctx);
  }

  if (!yc_session_start(facade->session, &facade->state, &facade->cfg)) {
    emit_watches(facade, -1, -1);
    emit_notify(facade, "Failed to launch y-cruncher — check Extras");
    return false;
  }

  if (yc_session_is_running(facade->session)) {
    emit_watches(facade, yc_session_get_fd(facade->session),
                 yc_session_get_aux_fd(facade->session));
  } else {
    emit_watches(facade, -1, -1);
  }
  return true;
}

void yc_facade_abort(ycFACADE *facade) {
  if (!facade || !facade->session)
    return;
  emit_watches(facade, -1, -1);
  yc_session_abort(facade->session);
  emit_notify(facade, "y-cruncher session aborted");
}

bool yc_facade_handle_io(ycFACADE *facade) {
  if (!facade || !facade->session)
    return false;
  bool running = yc_session_handle_io(facade->session);
  if (!running) {
    emit_watches(facade, -1, -1);
    return false;
  }
  emit_watches(facade, yc_session_get_fd(facade->session),
               yc_session_get_aux_fd(facade->session));
  return true;
}

bool yc_facade_query_hw(ycFACADE *facade) {
  if (!facade)
    return false;
  facade->cfg.mode = YC_MODE_SYSINFO_IO;
  facade->cfg.sysinfo_action = YC_SYSINFO_HW;
  return yc_facade_start_run(facade);
}

bool yc_facade_run_iobench(ycFACADE *facade) {
  if (!facade)
    return false;
  facade->cfg.mode = YC_MODE_SYSINFO_IO;
  facade->cfg.sysinfo_action = YC_SYSINFO_IOBENCH;
  return yc_facade_start_run(facade);
}

bool yc_facade_export_cfg(ycFACADE *facade, const char *path) {
  if (!facade || !path || !path[0])
    return false;
  bool ok = yc_export_cfg(&facade->cfg, path);
  emit_notify(facade, ok ? "Exported y-cruncher .cfg profile"
                         : "Failed to export .cfg profile");
  return ok;
}

bool yc_facade_load_cfg(ycFACADE *facade, const char *path) {
  if (!facade || !path || !path[0])
    return false;
  if (!yc_import_cfg(path, &facade->cfg)) {
    emit_notify(facade, "Failed to parse .cfg profile");
    return false;
  }
  emit_config(facade);
  emit_notify(facade, "Loaded y-cruncher .cfg profile");
  return true;
}

bool yc_facade_swap_add(ycFACADE *facade, const char *dir) {
  if (!facade || !dir || !dir[0] || facade->cfg.swap_dir_count >= YC_SWAP_MAX)
    return false;
  copy_text(facade->cfg.swap_dirs[facade->cfg.swap_dir_count],
            sizeof(facade->cfg.swap_dirs[0]), dir);
  facade->cfg.swap_dir_count++;
  emit_config(facade);
  return true;
}

bool yc_facade_swap_remove(ycFACADE *facade, int index) {
  if (!facade || index < 0 || (size_t)index >= facade->cfg.swap_dir_count)
    return false;
  for (size_t i = (size_t)index; i + 1 < facade->cfg.swap_dir_count; i++) {
    copy_text(facade->cfg.swap_dirs[i], sizeof(facade->cfg.swap_dirs[0]),
              facade->cfg.swap_dirs[i + 1]);
  }
  facade->cfg.swap_dir_count--;
  emit_config(facade);
  return true;
}

void yc_facade_apply_preset(ycFACADE *facade, ycSTRESS_PRESET preset) {
  if (!facade)
    return;
  facade->cfg.stress_tests_mask = yc_facade_preset_mask(preset);
  emit_config(facade);
}

bool yc_facade_extras_validate_apply(ycFACADE *opt_facade, const char *path,
                                     ycBINARY_VIEW *view_out,
                                     ycSTATE *state_out) {
  ycSTATE prev;
  (void)yc_state_load(&prev);
  ycSTATE validated;
  bool ok = yc_validate_binary(path, &validated);
  validated.enabled = prev.enabled;
  validated.manual_override = true;
  (void)yc_state_save(&validated);
  if (state_out)
    *state_out = validated;
  if (view_out)
    yc_facade_format_binary(&validated, view_out);
  if (opt_facade) {
    yc_facade_apply_state(opt_facade, &validated);
    emit_notify(opt_facade, ok ? "y-cruncher binary validated and applied"
                               : validated.status_message);
  }
  return ok;
}

bool yc_facade_extras_reprobe(ycFACADE *opt_facade, ycBINARY_VIEW *view_out,
                              ycSTATE *state_out) {
  ycSTATE prev;
  (void)yc_state_load(&prev);
  ycSTATE probed;
  bool ok = yc_probe_system(&probed);
  probed.enabled = prev.enabled;
  (void)yc_state_save(&probed);
  if (state_out)
    *state_out = probed;
  if (view_out)
    yc_facade_format_binary(&probed, view_out);
  if (opt_facade) {
    yc_facade_apply_state(opt_facade, &probed);
    emit_notify(opt_facade, ok ? "y-cruncher discovered via install probe"
                               : "y-cruncher not found during probe");
  }
  return ok;
}
