#pragma once

#include "ui_plugin_abi.h"

#include <adwaita.h>
#include <gtk/gtk.h>

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace ui::backends::gtk4 {

struct GObjectDeleter {
  void operator()(void* obj) const noexcept {
    if (obj) {
      g_object_unref(obj);
    }
  }
};

struct GtkWindowDeleter {
  void operator()(GtkWidget* win) const noexcept {
    if (win) {
      gtk_window_destroy(GTK_WINDOW(win));
    }
  }
};

using CssProviderPtr = std::unique_ptr<GtkCssProvider, GObjectDeleter>;
using GtkWindowPtr = std::unique_ptr<GtkWidget, GtkWindowDeleter>;

class Gtk4Hydrator {
 public:
  Gtk4Hydrator();
  ~Gtk4Hydrator();

  Gtk4Hydrator(const Gtk4Hydrator&) = delete;
  Gtk4Hydrator& operator=(const Gtk4Hydrator&) = delete;

  ui_abi_status_t apply_theme(const ui_abi_theme_tokens_t& tokens);
  ui_abi_status_t mount_layout(const ui_abi_layout_t& layout);
  ui_abi_status_t patch_node(const char* node_id, const ui_abi_patch_op_t& op);
  void set_event_callback(ui_abi_event_cb cb, void* userdata);
  void clear();

  [[nodiscard]] GtkWidget* window() const noexcept { return window_.get(); }

 private:
  struct AliveToken {};

  struct SignalCtx {
    Gtk4Hydrator* self = nullptr;
    std::string node_id;
  };

  struct NodeBinding {
    ui_abi_node_type_t type = UI_NODE_STACK;
    std::string id;
    std::string action_id;

    GtkWidget* root_widget = nullptr;
    GtkWidget* primary_widget = nullptr;
    GtkWidget* secondary_widget = nullptr;
    GtkWidget* control_widget = nullptr;

    uint32_t gap = 0;
    uint32_t padding = 0;
    uint32_t grid_columns = 1;
    uint32_t grid_cursor = 0;

    std::string item_key;
    std::string item_value;
    std::string item_unit;

    std::string parent_tab_view_id;
    std::vector<std::string> tab_page_ids;
    std::unordered_map<std::string, int> tab_id_to_index;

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

  struct PendingIdlePatch {
    std::weak_ptr<AliveToken> alive;
    Gtk4Hydrator* self = nullptr;
    std::string node_id;
    OwnedPatchOp op;
  };

  ui_abi_status_t validate_patch_unlocked(const std::string& node_id,
                                          const ui_abi_patch_op_t& op) const;
  ui_abi_status_t apply_patch_on_ui_thread(const std::string& node_id,
                                           const OwnedPatchOp& op);
  void apply_spacing_to_layouts();
  void emit_event(const char* node_id, const char* action_id,
                  ui_abi_event_payload_kind_t kind, const char* str_val,
                  uint8_t bool_val, double double_val);

  static void apply_role_classes(GtkWidget* widget, ui_abi_role_t role);
  static void apply_variant_classes(GtkWidget* widget,
                                    ui_abi_variant_t variant);
  static void set_widget_margins(GtkWidget* widget, int pad_px);
  static std::string format_value_with_unit(const std::string& value,
                                            const std::string& unit);
  static std::string format_slider_readout(double value,
                                           const std::string& unit);

  static void on_button_clicked(GtkButton* button, gpointer userdata);
  static void on_notebook_switch_page(GtkNotebook* notebook, GtkWidget* page,
                                      guint page_num, gpointer userdata);
  static void on_switch_active_changed(GObject* obj, GParamSpec* pspec,
                                       gpointer userdata);
  static void on_scale_value_changed(GtkRange* range, gpointer userdata);
  static gboolean idle_patch_cb(gpointer userdata);
  static void idle_patch_destroy(gpointer userdata);

  SignalCtx* make_signal_ctx(std::string node_id);

  std::shared_ptr<AliveToken> alive_;
  std::thread::id ui_thread_id_;

  GtkWindowPtr window_;
  CssProviderPtr css_provider_;
  std::unordered_map<std::string, NodeBinding> bindings_;
  std::vector<std::unique_ptr<SignalCtx>> signal_contexts_;

  mutable std::mutex meta_mutex_;
  std::unordered_map<std::string, ui_abi_node_type_t> node_types_;
  std::unordered_map<std::string, std::unordered_map<std::string, int>>
      tab_views_meta_;

  mutable std::mutex cb_mutex_;
  ui_abi_event_cb event_cb_ = nullptr;
  void* event_userdata_ = nullptr;

  uint32_t spacing_unit_px_ = 0;
  bool suppress_signals_ = false;
};

}  // namespace ui::backends::gtk4
