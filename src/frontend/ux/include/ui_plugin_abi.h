#ifndef UI_PLUGIN_ABI_H
#define UI_PLUGIN_ABI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UI_PLUGIN_ABI_VERSION 1U

typedef enum ui_abi_status {
  UI_OK = 0,
  UI_ERR_INVALID_ARG = 1,
  UI_ERR_ABI_MISMATCH = 2,
  UI_ERR_NOT_FOUND = 3,
  UI_ERR_TYPE_MISMATCH = 4,
  UI_ERR_BACKEND_FAILURE = 5,
  UI_ERR_UNSUPPORTED = 6
} ui_abi_status_t;

typedef enum ui_abi_role {
  UI_ROLE_NONE = 0,
  UI_ROLE_SURFACE_BASE = 1,
  UI_ROLE_SURFACE_ELEVATED = 2,
  UI_ROLE_SURFACE_ACCENT = 3,
  UI_ROLE_SURFACE_INPUT = 4
} ui_abi_role_t;

typedef enum ui_abi_variant {
  UI_VARIANT_NONE = 0,
  UI_VARIANT_HEADING = 1,
  UI_VARIANT_MONO = 2,
  UI_VARIANT_OK = 3,
  UI_VARIANT_TREND = 4,
  UI_VARIANT_CRITICAL = 5
} ui_abi_variant_t;

typedef enum ui_abi_orientation {
  UI_ORIENT_HORIZONTAL = 0,
  UI_ORIENT_VERTICAL = 1
} ui_abi_orientation_t;

typedef enum ui_abi_node_type {
  UI_NODE_STACK = 0,
  UI_NODE_TAB_VIEW = 1,
  UI_NODE_TAB_PAGE = 2,
  UI_NODE_TELEMETRY_GRID = 3,
  UI_NODE_TELEMETRY_ITEM = 4,
  UI_NODE_LABEL = 5,
  UI_NODE_BUTTON = 6,
  UI_NODE_TOGGLE = 7,
  UI_NODE_SLIDER = 8
} ui_abi_node_type_t;

typedef struct ui_abi_theme_tokens {
  /* 15 required semantic color strings (#RRGGBB or #RRGGBBAA) */
  const char* surface_base;
  const char* surface_elevated;
  const char* surface_accent;
  const char* surface_input;
  const char* text_primary;
  const char* text_muted;
  const char* text_disabled;
  const char* border_subtle;
  const char* border_focus;
  const char* control_track;
  const char* control_thumb;
  const char* control_active;
  const char* status_ok;
  const char* status_critical;
  const char* data_trend;

  /* 5 required typography tokens */
  const char* font_family;
  const char* font_mono_family;
  uint32_t size_body_px;
  uint32_t size_heading_px;
  uint32_t size_mono_px;

  /* 11 required positive integer metrics tokens */
  uint32_t radius_sm_px;
  uint32_t radius_md_px;
  uint32_t spacing_unit_px;
  uint32_t border_width_px;
  uint32_t control_height_px;
  uint32_t toggle_width_px;
  uint32_t toggle_height_px;
  uint32_t slider_track_px;
  uint32_t slider_thumb_px;
  uint32_t tab_indicator_px;
  uint32_t grid_row_min_height_px;
} ui_abi_theme_tokens_t;

typedef struct ui_abi_window {
  const char* id;
  const char* title;
  uint32_t default_width;
  uint32_t default_height;
} ui_abi_window_t;

typedef struct ui_abi_stack_props {
  ui_abi_orientation_t orientation;
  uint32_t gap;
  uint32_t padding;
} ui_abi_stack_props_t;

typedef struct ui_abi_tab_view_props {
  const char* active_tab_id;
  const char* action_id;
} ui_abi_tab_view_props_t;

typedef struct ui_abi_tab_page_props {
  const char* title;
  uint32_t gap;
  uint32_t padding;
} ui_abi_tab_page_props_t;

typedef struct ui_abi_telemetry_grid_props {
  uint32_t columns;
  uint32_t gap;
  uint32_t padding;
} ui_abi_telemetry_grid_props_t;

typedef struct ui_abi_telemetry_item_props {
  const char* key;
  const char* value;
  const char* unit;
} ui_abi_telemetry_item_props_t;

typedef struct ui_abi_label_props {
  const char* text;
} ui_abi_label_props_t;

typedef struct ui_abi_button_props {
  const char* text;
  const char* action_id;
} ui_abi_button_props_t;

typedef struct ui_abi_toggle_props {
  const char* text;
  uint8_t checked;
  const char* action_id;
} ui_abi_toggle_props_t;

typedef struct ui_abi_slider_props {
  const char* text;
  double min;
  double max;
  double step;
  double value;
  const char* unit;
  const char* action_id;
} ui_abi_slider_props_t;

typedef union ui_abi_node_payload {
  ui_abi_stack_props_t stack;
  ui_abi_tab_view_props_t tab_view;
  ui_abi_tab_page_props_t tab_page;
  ui_abi_telemetry_grid_props_t telemetry_grid;
  ui_abi_telemetry_item_props_t telemetry_item;
  ui_abi_label_props_t label;
  ui_abi_button_props_t button;
  ui_abi_toggle_props_t toggle;
  ui_abi_slider_props_t slider;
} ui_abi_node_payload_t;

typedef struct ui_abi_node {
  int32_t parent_index;
  ui_abi_node_type_t type;
  const char* id;
  ui_abi_role_t role;
  ui_abi_variant_t variant;
  uint8_t visible;
  uint8_t enabled;
  uint8_t expand;
  ui_abi_node_payload_t data;
} ui_abi_node_t;

typedef struct ui_abi_layout {
  ui_abi_window_t window;
  const ui_abi_node_t* nodes;
  uint32_t node_count;
} ui_abi_layout_t;

typedef enum ui_abi_patch_kind {
  UI_PATCH_TEXT = 0,
  UI_PATCH_TITLE = 1,
  UI_PATCH_VISIBLE = 2,
  UI_PATCH_ENABLED = 3,
  UI_PATCH_VARIANT = 4,
  UI_PATCH_ROLE = 5,
  UI_PATCH_CHECKED = 6,
  UI_PATCH_VALUE_STR = 7,
  UI_PATCH_VALUE_DOUBLE = 8,
  UI_PATCH_UNIT = 9,
  UI_PATCH_ACTIVE_TAB = 10
} ui_abi_patch_kind_t;

typedef union ui_abi_patch_value {
  const char* str_val;
  uint8_t bool_val;
  double double_val;
  ui_abi_variant_t variant_val;
  ui_abi_role_t role_val;
} ui_abi_patch_value_t;

typedef struct ui_abi_patch_op {
  ui_abi_patch_kind_t kind;
  ui_abi_patch_value_t value;
} ui_abi_patch_op_t;

typedef enum ui_abi_event_payload_kind {
  UI_EVENT_NONE = 0,
  UI_EVENT_STRING = 1,
  UI_EVENT_BOOL = 2,
  UI_EVENT_DOUBLE = 3
} ui_abi_event_payload_kind_t;

typedef union ui_abi_event_payload {
  const char* str_val;
  uint8_t bool_val;
  double double_val;
} ui_abi_event_payload_t;

typedef struct ui_abi_event {
  const char* node_id;
  const char* action_id;
  ui_abi_event_payload_kind_t payload_kind;
  ui_abi_event_payload_t payload;
} ui_abi_event_t;

typedef void (*ui_abi_event_cb)(const ui_abi_event_t* event, void* userdata);

typedef struct ui_abi_vtable {
  ui_abi_status_t (*apply_theme)(void* impl,
                                 const ui_abi_theme_tokens_t* tokens);
  ui_abi_status_t (*mount_layout)(void* impl, const ui_abi_layout_t* layout);
  ui_abi_status_t (*patch_node)(void* impl, const char* node_id,
                                const ui_abi_patch_op_t* op);
  ui_abi_status_t (*set_event_callback)(void* impl, ui_abi_event_cb cb,
                                        void* userdata);
  ui_abi_status_t (*run)(void* impl);
  ui_abi_status_t (*quit)(void* impl);
  void (*destroy)(void* impl);
} ui_abi_vtable_t;

typedef struct ui_abi_instance {
  uint32_t abi_version;
  const ui_abi_vtable_t* vtable;
  void* impl;
} ui_abi_instance_t;

typedef ui_abi_instance_t* (*ui_backend_create_fn)(
    uint32_t expected_abi_version);

#ifdef __cplusplus
}
#endif

#endif /* UI_PLUGIN_ABI_H */
