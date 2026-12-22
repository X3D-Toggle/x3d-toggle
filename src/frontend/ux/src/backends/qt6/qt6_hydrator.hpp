#pragma once

#include "theme_compilers/qt6_theme_compiler.hpp"
#include "ui_plugin_abi.h"

#include <QPointer>
#include <QWidget>

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

class QBoxLayout;
class QCheckBox;
class QGridLayout;
class QLabel;
class QPushButton;
class QSlider;
class QTabWidget;

namespace ui::backends::qt6 {

class Qt6Hydrator {
 public:
  Qt6Hydrator();
  ~Qt6Hydrator();

  Qt6Hydrator(const Qt6Hydrator&) = delete;
  Qt6Hydrator& operator=(const Qt6Hydrator&) = delete;

  ui_abi_status_t apply_theme(const ui_abi_theme_tokens_t& tokens);
  ui_abi_status_t mount_layout(const ui_abi_layout_t& layout);
  ui_abi_status_t patch_node(const char* node_id, const ui_abi_patch_op_t& op);
  void set_event_callback(ui_abi_event_cb cb, void* userdata);
  void clear();

  [[nodiscard]] QWidget* window() const noexcept { return window_.get(); }

 private:
  struct NodeBinding {
    ui_abi_node_type_t type = UI_NODE_STACK;
    std::string id;
    std::string action_id;

    QPointer<QWidget> root_widget;
    QPointer<QBoxLayout> box_layout;
    QPointer<QGridLayout> grid_layout;
    QPointer<QTabWidget> tab_widget;
    QPointer<QLabel> primary_label;
    QPointer<QLabel> secondary_label;
    QPointer<QPushButton> button;
    QPointer<QCheckBox> toggle;
    QPointer<QSlider> slider;

    /* Layout metrics multipliers (resolved against theme spacing_unit_px) */
    uint32_t gap = 0;
    uint32_t padding = 0;

    /* Telemetry grid state */
    uint32_t grid_columns = 1;
    uint32_t grid_cursor = 0;

    /* Telemetry item state */
    std::string item_key;
    std::string item_value;
    std::string item_unit;

    /* Tab view / tab page linkage */
    std::string parent_tab_view_id;
    std::vector<std::string> tab_page_ids;
    std::unordered_map<std::string, int> tab_id_to_index;

    /* Slider scaling state */
    double slider_min = 0.0;
    double slider_max = 1.0;
    double slider_step = 1.0;
    double slider_value = 0.0;
    std::string slider_unit;
  };

  struct OwnedPatchOp {
    ui_abi_patch_kind_t kind = UI_PATCH_TEXT;
    std::string str_val;
    uint8_t bool_val = 0;
    double double_val = 0.0;
    ui_abi_variant_t variant_val = UI_VARIANT_NONE;
    ui_abi_role_t role_val = UI_ROLE_NONE;
  };

  ui_abi_status_t validate_patch_unlocked(const std::string& node_id,
                                          const ui_abi_patch_op_t& op) const;
  ui_abi_status_t apply_patch_on_ui_thread(const std::string& node_id,
                                           const OwnedPatchOp& op);
  void apply_theme_to_window();
  void apply_spacing_to_layouts();
  void emit_event(const char* node_id, const char* action_id,
                  ui_abi_event_payload_kind_t kind, const char* str_val,
                  uint8_t bool_val, double double_val);

  static const char* role_name(ui_abi_role_t role) noexcept;
  static const char* variant_name(ui_abi_variant_t variant) noexcept;
  static void set_dynamic_property(QWidget* widget, const char* name,
                                   const char* value);
  static void repolish(QWidget* widget);
  static QString format_value_with_unit(const std::string& value,
                                        const std::string& unit);
  static QString format_slider_readout(double value, const std::string& unit);
  static int slider_to_steps(double min_v, double max_v, double step_v,
                             double value);
  static double steps_to_slider(double min_v, double max_v, double step_v,
                                int pos);

  std::unique_ptr<QWidget> window_;
  std::unordered_map<std::string, NodeBinding> bindings_;

  /* Thread-safe immutable metadata mirror for cross-thread patch validation */
  mutable std::mutex meta_mutex_;
  std::unordered_map<std::string, ui_abi_node_type_t> node_types_;
  std::unordered_map<std::string, std::unordered_map<std::string, int>>
      tab_views_meta_;

  mutable std::mutex cb_mutex_;
  ui_abi_event_cb event_cb_ = nullptr;
  void* event_userdata_ = nullptr;

  bool has_theme_ = false;
  uint32_t spacing_unit_px_ = 0;
  ui::theme_compilers::Qt6ThemeSpec current_theme_;
  bool suppress_signals_ = false;
};

}  // namespace ui::backends::qt6
