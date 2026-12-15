#include "gtk4_hydrator.hpp"

#include "theme_compilers/gtk4_css_compiler.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace ui::backends::gtk4 {

namespace {

class ScopedBoolGuard {
 public:
  explicit ScopedBoolGuard(bool& flag) noexcept : flag_(flag), prev_(flag) {
    flag_ = true;
  }
  ~ScopedBoolGuard() noexcept { flag_ = prev_; }

  ScopedBoolGuard(const ScopedBoolGuard&) = delete;
  ScopedBoolGuard& operator=(const ScopedBoolGuard&) = delete;

 private:
  bool& flag_;
  bool prev_;
};

}  // namespace

Gtk4Hydrator::Gtk4Hydrator()
    : alive_(std::make_shared<AliveToken>()),
      ui_thread_id_(std::this_thread::get_id()) {}

Gtk4Hydrator::~Gtk4Hydrator() {
  alive_.reset();
  clear();
  if (css_provider_) {
    if (GdkDisplay* display = gdk_display_get_default()) {
      gtk_style_context_remove_provider_for_display(
          display, GTK_STYLE_PROVIDER(css_provider_.get()));
    }
    css_provider_.reset();
  }
}

void Gtk4Hydrator::clear() {
  ScopedBoolGuard guard(suppress_signals_);
  window_.reset();
  bindings_.clear();
  signal_contexts_.clear();
  {
    std::lock_guard<std::mutex> lock(meta_mutex_);
    node_types_.clear();
    tab_views_meta_.clear();
  }
}

Gtk4Hydrator::SignalCtx* Gtk4Hydrator::make_signal_ctx(std::string node_id) {
  auto ctx = std::make_unique<SignalCtx>(SignalCtx{this, std::move(node_id)});
  SignalCtx* raw = ctx.get();
  signal_contexts_.push_back(std::move(ctx));
  return raw;
}

void Gtk4Hydrator::apply_role_classes(GtkWidget* widget, ui_abi_role_t role) {
  if (!widget) {
    return;
  }
  gtk_widget_remove_css_class(widget, "role-surface-base");
  gtk_widget_remove_css_class(widget, "role-surface-elevated");
  gtk_widget_remove_css_class(widget, "role-surface-accent");
  gtk_widget_remove_css_class(widget, "role-surface-input");
  switch (role) {
    case UI_ROLE_NONE:
      break;
    case UI_ROLE_SURFACE_BASE:
      gtk_widget_add_css_class(widget, "role-surface-base");
      break;
    case UI_ROLE_SURFACE_ELEVATED:
      gtk_widget_add_css_class(widget, "role-surface-elevated");
      break;
    case UI_ROLE_SURFACE_ACCENT:
      gtk_widget_add_css_class(widget, "role-surface-accent");
      break;
    case UI_ROLE_SURFACE_INPUT:
      gtk_widget_add_css_class(widget, "role-surface-input");
      break;
  }
}

void Gtk4Hydrator::apply_variant_classes(GtkWidget* widget,
                                         ui_abi_variant_t variant) {
  if (!widget) {
    return;
  }
  gtk_widget_remove_css_class(widget, "variant-heading");
  gtk_widget_remove_css_class(widget, "variant-mono");
  gtk_widget_remove_css_class(widget, "variant-ok");
  gtk_widget_remove_css_class(widget, "variant-trend");
  gtk_widget_remove_css_class(widget, "variant-critical");
  switch (variant) {
    case UI_VARIANT_NONE:
      break;
    case UI_VARIANT_HEADING:
      gtk_widget_add_css_class(widget, "variant-heading");
      break;
    case UI_VARIANT_MONO:
      gtk_widget_add_css_class(widget, "variant-mono");
      break;
    case UI_VARIANT_OK:
      gtk_widget_add_css_class(widget, "variant-ok");
      break;
    case UI_VARIANT_TREND:
      gtk_widget_add_css_class(widget, "variant-trend");
      break;
    case UI_VARIANT_CRITICAL:
      gtk_widget_add_css_class(widget, "variant-critical");
      break;
  }
}

void Gtk4Hydrator::set_widget_margins(GtkWidget* widget, int pad_px) {
  if (!widget) {
    return;
  }
  gtk_widget_set_margin_top(widget, pad_px);
  gtk_widget_set_margin_bottom(widget, pad_px);
  gtk_widget_set_margin_start(widget, pad_px);
  gtk_widget_set_margin_end(widget, pad_px);
}

std::string Gtk4Hydrator::format_value_with_unit(const std::string& value,
                                                 const std::string& unit) {
  if (unit.empty()) {
    return value;
  }
  return value + " " + unit;
}

std::string Gtk4Hydrator::format_slider_readout(double value,
                                                const std::string& unit) {
  std::ostringstream oss;
  if (std::fabs(value - std::round(value)) < 1e-6) {
    oss << std::fixed << std::setprecision(0) << value;
  } else {
    oss << std::fixed << std::setprecision(2) << value;
  }
  if (!unit.empty()) {
    oss << " " << unit;
  }
  return oss.str();
}

void Gtk4Hydrator::set_event_callback(ui_abi_event_cb cb, void* userdata) {
  std::lock_guard<std::mutex> lock(cb_mutex_);
  event_cb_ = cb;
  event_userdata_ = userdata;
}

void Gtk4Hydrator::emit_event(const char* node_id, const char* action_id,
                              ui_abi_event_payload_kind_t kind,
                              const char* str_val, uint8_t bool_val,
                              double double_val) {
  if (suppress_signals_) {
    return;
  }
  ui_abi_event_cb cb = nullptr;
  void* userdata = nullptr;
  {
    std::lock_guard<std::mutex> lock(cb_mutex_);
    cb = event_cb_;
    userdata = event_userdata_;
  }
  if (!cb) {
    return;
  }

  ui_abi_event_t ev{};
  ev.node_id = node_id;
  ev.action_id = action_id;
  ev.payload_kind = kind;
  switch (kind) {
    case UI_EVENT_NONE:
      break;
    case UI_EVENT_STRING:
      ev.payload.str_val = str_val;
      break;
    case UI_EVENT_BOOL:
      ev.payload.bool_val = bool_val;
      break;
    case UI_EVENT_DOUBLE:
      ev.payload.double_val = double_val;
      break;
  }
  cb(&ev, userdata);
}

void Gtk4Hydrator::on_button_clicked(GtkButton* /*button*/, gpointer userdata) {
  auto* ctx = static_cast<SignalCtx*>(userdata);
  if (!ctx || !ctx->self || ctx->self->suppress_signals_) {
    return;
  }
  const auto it = ctx->self->bindings_.find(ctx->node_id);
  if (it == ctx->self->bindings_.end()) {
    return;
  }
  ctx->self->emit_event(it->second.id.c_str(), it->second.action_id.c_str(),
                        UI_EVENT_NONE, nullptr, 0U, 0.0);
}

void Gtk4Hydrator::on_notebook_switch_page(GtkNotebook* /*notebook*/,
                                           GtkWidget* /*page*/, guint page_num,
                                           gpointer userdata) {
  auto* ctx = static_cast<SignalCtx*>(userdata);
  if (!ctx || !ctx->self || ctx->self->suppress_signals_) {
    return;
  }
  const auto it = ctx->self->bindings_.find(ctx->node_id);
  if (it == ctx->self->bindings_.end()) {
    return;
  }
  const auto& ids = it->second.tab_page_ids;
  if (page_num >= ids.size()) {
    return;
  }
  const std::string& active_id = ids[page_num];
  ctx->self->emit_event(it->second.id.c_str(), it->second.action_id.c_str(),
                        UI_EVENT_STRING, active_id.c_str(), 0U, 0.0);
}

void Gtk4Hydrator::on_switch_active_changed(GObject* obj,
                                            GParamSpec* /*pspec*/,
                                            gpointer userdata) {
  auto* ctx = static_cast<SignalCtx*>(userdata);
  if (!ctx || !ctx->self || ctx->self->suppress_signals_) {
    return;
  }
  const auto it = ctx->self->bindings_.find(ctx->node_id);
  if (it == ctx->self->bindings_.end()) {
    return;
  }
  const gboolean active = gtk_switch_get_active(GTK_SWITCH(obj));
  ctx->self->emit_event(it->second.id.c_str(), it->second.action_id.c_str(),
                        UI_EVENT_BOOL, nullptr, active ? 1U : 0U, 0.0);
}

void Gtk4Hydrator::on_scale_value_changed(GtkRange* range, gpointer userdata) {
  auto* ctx = static_cast<SignalCtx*>(userdata);
  if (!ctx || !ctx->self) {
    return;
  }
  const auto it = ctx->self->bindings_.find(ctx->node_id);
  if (it == ctx->self->bindings_.end()) {
    return;
  }
  NodeBinding& b = it->second;
  const double raw = gtk_range_get_value(range);
  const double snapped =
      b.slider_min +
      std::round((raw - b.slider_min) / b.slider_step) * b.slider_step;
  b.slider_value = std::clamp(snapped, b.slider_min, b.slider_max);

  if (b.secondary_widget) {
    const std::string text = format_slider_readout(b.slider_value, b.slider_unit);
    gtk_label_set_text(GTK_LABEL(b.secondary_widget), text.c_str());
  }
  if (ctx->self->suppress_signals_) {
    return;
  }
  ctx->self->emit_event(b.id.c_str(), b.action_id.c_str(), UI_EVENT_DOUBLE,
                        nullptr, 0U, b.slider_value);
}

void Gtk4Hydrator::apply_spacing_to_layouts() {
  for (auto& [id, b] : bindings_) {
    (void)id;
    const int gap_px = static_cast<int>(b.gap * spacing_unit_px_);
    const int pad_px = static_cast<int>(b.padding * spacing_unit_px_);
    if (b.type == UI_NODE_STACK || b.type == UI_NODE_TAB_PAGE ||
        b.type == UI_NODE_TOGGLE || b.type == UI_NODE_SLIDER) {
      if (b.root_widget && GTK_IS_BOX(b.root_widget)) {
        gtk_box_set_spacing(GTK_BOX(b.root_widget), gap_px);
        set_widget_margins(b.root_widget, pad_px);
      }
    } else if (b.type == UI_NODE_TELEMETRY_GRID) {
      if (b.root_widget && GTK_IS_GRID(b.root_widget)) {
        gtk_grid_set_column_spacing(GTK_GRID(b.root_widget),
                                    static_cast<guint>(gap_px));
        gtk_grid_set_row_spacing(GTK_GRID(b.root_widget),
                                 static_cast<guint>(gap_px));
        set_widget_margins(b.root_widget, pad_px);
      }
    }
  }
}

ui_abi_status_t Gtk4Hydrator::apply_theme(const ui_abi_theme_tokens_t& tokens) {
  const std::string css = ui::theme_compilers::compile_gtk4_css(tokens);
  spacing_unit_px_ = tokens.spacing_unit_px;

  CssProviderPtr next_provider(gtk_css_provider_new());
  if (!next_provider) {
    return UI_ERR_BACKEND_FAILURE;
  }
  gtk_css_provider_load_from_string(next_provider.get(), css.c_str());

  if (GdkDisplay* display = gdk_display_get_default()) {
    if (css_provider_) {
      gtk_style_context_remove_provider_for_display(
          display, GTK_STYLE_PROVIDER(css_provider_.get()));
    }
    gtk_style_context_add_provider_for_display(
        display, GTK_STYLE_PROVIDER(next_provider.get()),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  }
  css_provider_ = std::move(next_provider);
  apply_spacing_to_layouts();
  return UI_OK;
}

ui_abi_status_t Gtk4Hydrator::mount_layout(const ui_abi_layout_t& layout) {
  if (!layout.nodes || layout.node_count == 0U || !layout.window.id ||
      !layout.window.title) {
    return UI_ERR_INVALID_ARG;
  }

  clear();
  ScopedBoolGuard guard(suppress_signals_);

  window_.reset(adw_window_new());
  if (!window_) {
    return UI_ERR_BACKEND_FAILURE;
  }
  gtk_widget_set_name(window_.get(), layout.window.id);
  gtk_widget_add_css_class(window_.get(), "ui-root");
  gtk_window_set_title(GTK_WINDOW(window_.get()), layout.window.title);
  gtk_window_set_default_size(GTK_WINDOW(window_.get()),
                              static_cast<int>(layout.window.default_width),
                              static_cast<int>(layout.window.default_height));

  std::vector<std::string> index_to_id(layout.node_count);
  std::vector<std::pair<std::string, std::string>> pending_active_tabs;

  for (uint32_t i = 0; i < layout.node_count; ++i) {
    const ui_abi_node_t& node = layout.nodes[i];
    if (!node.id || node.id[0] == '\0') {
      clear();
      return UI_ERR_INVALID_ARG;
    }
    if (i == 0 && node.parent_index != -1) {
      clear();
      return UI_ERR_INVALID_ARG;
    }
    if (i > 0 &&
        (node.parent_index < 0 ||
         static_cast<uint32_t>(node.parent_index) >= i)) {
      clear();
      return UI_ERR_INVALID_ARG;
    }

    const std::string node_id(node.id);
    if (bindings_.contains(node_id)) {
      clear();
      return UI_ERR_INVALID_ARG;
    }
    index_to_id[i] = node_id;

    NodeBinding* parent_binding = nullptr;
    if (i > 0) {
      parent_binding =
          &bindings_.at(index_to_id[static_cast<uint32_t>(node.parent_index)]);
    }

    NodeBinding binding;
    binding.type = node.type;
    binding.id = node_id;

    GtkWidget* attach_widget = nullptr;
    GtkWidget* styled_widget = nullptr;

    switch (node.type) {
      case UI_NODE_STACK: {
        const GtkOrientation orient =
            (node.data.stack.orientation == UI_ORIENT_HORIZONTAL)
                ? GTK_ORIENTATION_HORIZONTAL
                : GTK_ORIENTATION_VERTICAL;
        binding.gap = node.data.stack.gap;
        binding.padding = node.data.stack.padding;
        GtkWidget* box = gtk_box_new(
            orient, static_cast<int>(binding.gap * spacing_unit_px_));
        gtk_widget_set_name(box, node_id.c_str());
        set_widget_margins(box,
                           static_cast<int>(binding.padding * spacing_unit_px_));
        binding.root_widget = box;
        attach_widget = box;
        styled_widget = box;
        break;
      }

      case UI_NODE_TAB_VIEW: {
        GtkWidget* nb = gtk_notebook_new();
        gtk_widget_set_name(nb, node_id.c_str());
        binding.action_id =
            node.data.tab_view.action_id ? node.data.tab_view.action_id : "";
        binding.root_widget = nb;
        binding.control_widget = nb;
        attach_widget = nb;
        styled_widget = nb;

        const std::string active_id = node.data.tab_view.active_tab_id
                                          ? node.data.tab_view.active_tab_id
                                          : "";
        pending_active_tabs.emplace_back(node_id, active_id);

        g_signal_connect(nb, "switch-page", G_CALLBACK(&on_notebook_switch_page),
                         make_signal_ctx(node_id));
        break;
      }

      case UI_NODE_TAB_PAGE: {
        if (!parent_binding || parent_binding->type != UI_NODE_TAB_VIEW ||
            !parent_binding->control_widget) {
          clear();
          return UI_ERR_TYPE_MISMATCH;
        }
        binding.gap = node.data.tab_page.gap;
        binding.padding = node.data.tab_page.padding;
        GtkWidget* page = gtk_box_new(
            GTK_ORIENTATION_VERTICAL,
            static_cast<int>(binding.gap * spacing_unit_px_));
        gtk_widget_set_name(page, node_id.c_str());
        set_widget_margins(page,
                           static_cast<int>(binding.padding * spacing_unit_px_));

        GtkWidget* tab_lbl = gtk_label_new(
            node.data.tab_page.title ? node.data.tab_page.title : "");
        const gint page_idx = gtk_notebook_append_page(
            GTK_NOTEBOOK(parent_binding->control_widget), page, tab_lbl);

        binding.root_widget = page;
        binding.primary_widget = tab_lbl;
        binding.parent_tab_view_id = parent_binding->id;
        styled_widget = page;

        parent_binding->tab_page_ids.push_back(node_id);
        parent_binding->tab_id_to_index[node_id] = static_cast<int>(page_idx);
        break;
      }

      case UI_NODE_TELEMETRY_GRID: {
        GtkWidget* grid = gtk_grid_new();
        gtk_widget_set_name(grid, node_id.c_str());
        binding.gap = node.data.telemetry_grid.gap;
        binding.padding = node.data.telemetry_grid.padding;
        binding.grid_columns = std::max(1U, node.data.telemetry_grid.columns);
        const guint gap_px = static_cast<guint>(binding.gap * spacing_unit_px_);
        gtk_grid_set_column_spacing(GTK_GRID(grid), gap_px);
        gtk_grid_set_row_spacing(GTK_GRID(grid), gap_px);
        set_widget_margins(grid,
                           static_cast<int>(binding.padding * spacing_unit_px_));
        binding.root_widget = grid;
        attach_widget = grid;
        styled_widget = grid;
        break;
      }

      case UI_NODE_TELEMETRY_ITEM: {
        if (!parent_binding || parent_binding->type != UI_NODE_TELEMETRY_GRID ||
            !parent_binding->root_widget) {
          clear();
          return UI_ERR_TYPE_MISMATCH;
        }
        binding.item_key =
            node.data.telemetry_item.key ? node.data.telemetry_item.key : "";
        binding.item_value = node.data.telemetry_item.value
                                 ? node.data.telemetry_item.value
                                 : "";
        binding.item_unit =
            node.data.telemetry_item.unit ? node.data.telemetry_item.unit : "";

        GtkWidget* key_lbl = gtk_label_new(binding.item_key.c_str());
        gtk_widget_set_name(key_lbl, (node_id + "_key").c_str());
        gtk_widget_add_css_class(key_lbl, "telemetry-key");
        gtk_label_set_xalign(GTK_LABEL(key_lbl), 0.0f);

        const std::string formatted =
            format_value_with_unit(binding.item_value, binding.item_unit);
        GtkWidget* val_lbl = gtk_label_new(formatted.c_str());
        gtk_widget_set_name(val_lbl, node_id.c_str());
        gtk_widget_add_css_class(val_lbl, "telemetry-value");
        gtk_label_set_xalign(GTK_LABEL(val_lbl), 1.0f);
        gtk_widget_set_hexpand(val_lbl, TRUE);

        const uint32_t idx = parent_binding->grid_cursor++;
        const int row = static_cast<int>(idx / parent_binding->grid_columns);
        const int col_idx =
            static_cast<int>(idx % parent_binding->grid_columns);
        gtk_grid_attach(GTK_GRID(parent_binding->root_widget), key_lbl,
                        col_idx * 2, row, 1, 1);
        gtk_grid_attach(GTK_GRID(parent_binding->root_widget), val_lbl,
                        col_idx * 2 + 1, row, 1, 1);

        gtk_widget_set_visible(key_lbl, node.visible != 0U);
        gtk_widget_set_sensitive(key_lbl, node.enabled != 0U);
        gtk_widget_set_visible(val_lbl, node.visible != 0U);
        gtk_widget_set_sensitive(val_lbl, node.enabled != 0U);

        binding.root_widget = val_lbl;
        binding.primary_widget = key_lbl;
        binding.secondary_widget = val_lbl;
        styled_widget = val_lbl;
        break;
      }

      case UI_NODE_LABEL: {
        GtkWidget* lbl =
            gtk_label_new(node.data.label.text ? node.data.label.text : "");
        gtk_widget_set_name(lbl, node_id.c_str());
        gtk_label_set_wrap(GTK_LABEL(lbl), TRUE);
        gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
        binding.root_widget = lbl;
        binding.primary_widget = lbl;
        attach_widget = lbl;
        styled_widget = lbl;
        break;
      }

      case UI_NODE_BUTTON: {
        GtkWidget* btn = gtk_button_new_with_label(
            node.data.button.text ? node.data.button.text : "");
        gtk_widget_set_name(btn, node_id.c_str());
        binding.action_id =
            node.data.button.action_id ? node.data.button.action_id : "";
        binding.root_widget = btn;
        binding.control_widget = btn;
        attach_widget = btn;
        styled_widget = btn;

        g_signal_connect(btn, "clicked", G_CALLBACK(&on_button_clicked),
                         make_signal_ctx(node_id));
        break;
      }

      case UI_NODE_TOGGLE: {
        binding.gap = 1U;
        binding.padding = 0U;
        GtkWidget* box = gtk_box_new(
            GTK_ORIENTATION_HORIZONTAL,
            static_cast<int>(binding.gap * spacing_unit_px_));
        gtk_widget_set_name(box, (node_id + "_container").c_str());

        GtkWidget* lbl =
            gtk_label_new(node.data.toggle.text ? node.data.toggle.text : "");
        gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
        gtk_widget_set_hexpand(lbl, TRUE);

        GtkWidget* sw = gtk_switch_new();
        gtk_widget_set_name(sw, node_id.c_str());
        gtk_widget_set_valign(sw, GTK_ALIGN_CENTER);
        gtk_switch_set_active(GTK_SWITCH(sw), node.data.toggle.checked != 0U);

        gtk_box_append(GTK_BOX(box), lbl);
        gtk_box_append(GTK_BOX(box), sw);

        binding.action_id =
            node.data.toggle.action_id ? node.data.toggle.action_id : "";
        binding.root_widget = box;
        binding.primary_widget = lbl;
        binding.control_widget = sw;
        attach_widget = box;
        styled_widget = box;

        g_signal_connect(sw, "notify::active",
                         G_CALLBACK(&on_switch_active_changed),
                         make_signal_ctx(node_id));
        break;
      }

      case UI_NODE_SLIDER: {
        binding.gap = 1U;
        binding.padding = 0U;
        GtkWidget* box = gtk_box_new(
            GTK_ORIENTATION_HORIZONTAL,
            static_cast<int>(binding.gap * spacing_unit_px_));
        gtk_widget_set_name(box, (node_id + "_container").c_str());

        GtkWidget* title_lbl =
            gtk_label_new(node.data.slider.text ? node.data.slider.text : "");
        gtk_widget_set_name(title_lbl, (node_id + "_label").c_str());

        binding.slider_min = node.data.slider.min;
        binding.slider_max = node.data.slider.max;
        binding.slider_step = node.data.slider.step;
        binding.slider_value = node.data.slider.value;
        binding.slider_unit =
            node.data.slider.unit ? node.data.slider.unit : "";
        binding.action_id =
            node.data.slider.action_id ? node.data.slider.action_id : "";

        GtkAdjustment* adj = gtk_adjustment_new(
            binding.slider_value, binding.slider_min, binding.slider_max,
            binding.slider_step, binding.slider_step, 0.0);
        GtkWidget* scale = gtk_scale_new(GTK_ORIENTATION_HORIZONTAL, adj);
        gtk_widget_set_name(scale, node_id.c_str());
        gtk_scale_set_draw_value(GTK_SCALE(scale), FALSE);
        gtk_widget_set_hexpand(scale, TRUE);

        const std::string readout_text =
            format_slider_readout(binding.slider_value, binding.slider_unit);
        GtkWidget* readout_lbl = gtk_label_new(readout_text.c_str());
        gtk_widget_set_name(readout_lbl, (node_id + "_readout").c_str());
        gtk_widget_add_css_class(readout_lbl, "telemetry-value");

        gtk_box_append(GTK_BOX(box), title_lbl);
        gtk_box_append(GTK_BOX(box), scale);
        gtk_box_append(GTK_BOX(box), readout_lbl);

        binding.root_widget = box;
        binding.primary_widget = title_lbl;
        binding.secondary_widget = readout_lbl;
        binding.control_widget = scale;
        attach_widget = box;
        styled_widget = box;

        g_signal_connect(scale, "value-changed",
                         G_CALLBACK(&on_scale_value_changed),
                         make_signal_ctx(node_id));
        break;
      }
    }

    if (styled_widget) {
      apply_role_classes(styled_widget, node.role);
      apply_variant_classes(styled_widget, node.variant);
    }

    if (binding.root_widget && node.type != UI_NODE_TELEMETRY_ITEM) {
      gtk_widget_set_visible(binding.root_widget, node.visible != 0U);
      gtk_widget_set_sensitive(binding.root_widget, node.enabled != 0U);
      if (node.expand != 0U) {
        gtk_widget_set_hexpand(binding.root_widget, TRUE);
        gtk_widget_set_vexpand(binding.root_widget, TRUE);
      }
    }

    if (attach_widget) {
      if (!parent_binding) {
        adw_window_set_content(ADW_WINDOW(window_.get()), attach_widget);
      } else if (parent_binding->root_widget &&
                 GTK_IS_BOX(parent_binding->root_widget)) {
        gtk_box_append(GTK_BOX(parent_binding->root_widget), attach_widget);
      } else {
        clear();
        return UI_ERR_TYPE_MISMATCH;
      }
    }

    bindings_.emplace(node_id, std::move(binding));
  }

  for (const auto& [tv_id, active_id] : pending_active_tabs) {
    const auto it = bindings_.find(tv_id);
    if (it == bindings_.end() || !it->second.control_widget) {
      continue;
    }
    const auto idx_it = it->second.tab_id_to_index.find(active_id);
    if (idx_it != it->second.tab_id_to_index.end()) {
      gtk_notebook_set_current_page(GTK_NOTEBOOK(it->second.control_widget),
                                    idx_it->second);
    }
  }

  {
    std::lock_guard<std::mutex> lock(meta_mutex_);
    node_types_.clear();
    tab_views_meta_.clear();
    for (const auto& [id, b] : bindings_) {
      node_types_.emplace(id, b.type);
      if (b.type == UI_NODE_TAB_VIEW) {
        tab_views_meta_.emplace(id, b.tab_id_to_index);
      }
    }
  }

  return UI_OK;
}

ui_abi_status_t Gtk4Hydrator::validate_patch_unlocked(
    const std::string& node_id, const ui_abi_patch_op_t& op) const {
  const auto it = node_types_.find(node_id);
  if (it == node_types_.end()) {
    return UI_ERR_NOT_FOUND;
  }
  const ui_abi_node_type_t type = it->second;

  switch (op.kind) {
    case UI_PATCH_TEXT:
      if (!op.value.str_val) {
        return UI_ERR_INVALID_ARG;
      }
      if (type == UI_NODE_LABEL || type == UI_NODE_BUTTON ||
          type == UI_NODE_TOGGLE || type == UI_NODE_SLIDER ||
          type == UI_NODE_TELEMETRY_ITEM) {
        return UI_OK;
      }
      return UI_ERR_TYPE_MISMATCH;

    case UI_PATCH_TITLE:
      if (!op.value.str_val) {
        return UI_ERR_INVALID_ARG;
      }
      return (type == UI_NODE_TAB_PAGE) ? UI_OK : UI_ERR_TYPE_MISMATCH;

    case UI_PATCH_VISIBLE:
    case UI_PATCH_ENABLED:
    case UI_PATCH_VARIANT:
    case UI_PATCH_ROLE:
      return UI_OK;

    case UI_PATCH_CHECKED:
      return (type == UI_NODE_TOGGLE) ? UI_OK : UI_ERR_TYPE_MISMATCH;

    case UI_PATCH_VALUE_STR:
      if (!op.value.str_val) {
        return UI_ERR_INVALID_ARG;
      }
      return (type == UI_NODE_TELEMETRY_ITEM) ? UI_OK : UI_ERR_TYPE_MISMATCH;

    case UI_PATCH_VALUE_DOUBLE:
      if (!std::isfinite(op.value.double_val)) {
        return UI_ERR_INVALID_ARG;
      }
      return (type == UI_NODE_SLIDER) ? UI_OK : UI_ERR_TYPE_MISMATCH;

    case UI_PATCH_UNIT:
      if (!op.value.str_val) {
        return UI_ERR_INVALID_ARG;
      }
      return (type == UI_NODE_TELEMETRY_ITEM || type == UI_NODE_SLIDER)
                 ? UI_OK
                 : UI_ERR_TYPE_MISMATCH;

    case UI_PATCH_ACTIVE_TAB: {
      if (!op.value.str_val) {
        return UI_ERR_INVALID_ARG;
      }
      if (type != UI_NODE_TAB_VIEW) {
        return UI_ERR_TYPE_MISMATCH;
      }
      const auto tv_it = tab_views_meta_.find(node_id);
      if (tv_it == tab_views_meta_.end() ||
          !tv_it->second.contains(op.value.str_val)) {
        return UI_ERR_NOT_FOUND;
      }
      return UI_OK;
    }
  }
  return UI_ERR_INVALID_ARG;
}

ui_abi_status_t Gtk4Hydrator::apply_patch_on_ui_thread(
    const std::string& node_id, const OwnedPatchOp& op) {
  const auto it = bindings_.find(node_id);
  if (it == bindings_.end()) {
    return UI_ERR_NOT_FOUND;
  }
  NodeBinding& b = it->second;
  ScopedBoolGuard guard(suppress_signals_);

  switch (op.kind) {
    case UI_PATCH_TEXT:
      switch (b.type) {
        case UI_NODE_LABEL:
          if (b.primary_widget) {
            gtk_label_set_text(GTK_LABEL(b.primary_widget), op.str_val.c_str());
          }
          return UI_OK;
        case UI_NODE_BUTTON:
          if (b.control_widget) {
            gtk_button_set_label(GTK_BUTTON(b.control_widget),
                                 op.str_val.c_str());
          }
          return UI_OK;
        case UI_NODE_TOGGLE:
        case UI_NODE_SLIDER:
          if (b.primary_widget) {
            gtk_label_set_text(GTK_LABEL(b.primary_widget), op.str_val.c_str());
          }
          return UI_OK;
        case UI_NODE_TELEMETRY_ITEM:
          b.item_key = op.str_val;
          if (b.primary_widget) {
            gtk_label_set_text(GTK_LABEL(b.primary_widget), b.item_key.c_str());
          }
          return UI_OK;
        default:
          return UI_ERR_TYPE_MISMATCH;
      }

    case UI_PATCH_TITLE:
      if (b.type != UI_NODE_TAB_PAGE) {
        return UI_ERR_TYPE_MISMATCH;
      }
      if (b.primary_widget) {
        gtk_label_set_text(GTK_LABEL(b.primary_widget), op.str_val.c_str());
      }
      return UI_OK;

    case UI_PATCH_VISIBLE: {
      const gboolean vis = (op.bool_val != 0U) ? TRUE : FALSE;
      if (b.type == UI_NODE_TELEMETRY_ITEM) {
        if (b.primary_widget) {
          gtk_widget_set_visible(b.primary_widget, vis);
        }
        if (b.secondary_widget) {
          gtk_widget_set_visible(b.secondary_widget, vis);
        }
      } else if (b.root_widget) {
        gtk_widget_set_visible(b.root_widget, vis);
      }
      return UI_OK;
    }

    case UI_PATCH_ENABLED: {
      const gboolean en = (op.bool_val != 0U) ? TRUE : FALSE;
      if (b.type == UI_NODE_TELEMETRY_ITEM) {
        if (b.primary_widget) {
          gtk_widget_set_sensitive(b.primary_widget, en);
        }
        if (b.secondary_widget) {
          gtk_widget_set_sensitive(b.secondary_widget, en);
        }
      } else if (b.root_widget) {
        gtk_widget_set_sensitive(b.root_widget, en);
      }
      return UI_OK;
    }

    case UI_PATCH_VARIANT:
      apply_variant_classes(b.root_widget, op.variant_val);
      return UI_OK;

    case UI_PATCH_ROLE:
      apply_role_classes(b.root_widget, op.role_val);
      return UI_OK;

    case UI_PATCH_CHECKED:
      if (b.type != UI_NODE_TOGGLE || !b.control_widget) {
        return UI_ERR_TYPE_MISMATCH;
      }
      gtk_switch_set_active(GTK_SWITCH(b.control_widget),
                            (op.bool_val != 0U) ? TRUE : FALSE);
      return UI_OK;

    case UI_PATCH_VALUE_STR:
      if (b.type != UI_NODE_TELEMETRY_ITEM) {
        return UI_ERR_TYPE_MISMATCH;
      }
      b.item_value = op.str_val;
      if (b.secondary_widget) {
        const std::string text = format_value_with_unit(b.item_value, b.item_unit);
        gtk_label_set_text(GTK_LABEL(b.secondary_widget), text.c_str());
      }
      return UI_OK;

    case UI_PATCH_VALUE_DOUBLE:
      if (b.type != UI_NODE_SLIDER || !b.control_widget) {
        return UI_ERR_TYPE_MISMATCH;
      }
      b.slider_value = std::clamp(op.double_val, b.slider_min, b.slider_max);
      gtk_range_set_value(GTK_RANGE(b.control_widget), b.slider_value);
      if (b.secondary_widget) {
        const std::string text =
            format_slider_readout(b.slider_value, b.slider_unit);
        gtk_label_set_text(GTK_LABEL(b.secondary_widget), text.c_str());
      }
      return UI_OK;

    case UI_PATCH_UNIT:
      if (b.type == UI_NODE_TELEMETRY_ITEM) {
        b.item_unit = op.str_val;
        if (b.secondary_widget) {
          const std::string text =
              format_value_with_unit(b.item_value, b.item_unit);
          gtk_label_set_text(GTK_LABEL(b.secondary_widget), text.c_str());
        }
        return UI_OK;
      }
      if (b.type == UI_NODE_SLIDER) {
        b.slider_unit = op.str_val;
        if (b.secondary_widget) {
          const std::string text =
              format_slider_readout(b.slider_value, b.slider_unit);
          gtk_label_set_text(GTK_LABEL(b.secondary_widget), text.c_str());
        }
        return UI_OK;
      }
      return UI_ERR_TYPE_MISMATCH;

    case UI_PATCH_ACTIVE_TAB: {
      if (b.type != UI_NODE_TAB_VIEW || !b.control_widget) {
        return UI_ERR_TYPE_MISMATCH;
      }
      const auto idx_it = b.tab_id_to_index.find(op.str_val);
      if (idx_it == b.tab_id_to_index.end()) {
        return UI_ERR_NOT_FOUND;
      }
      gtk_notebook_set_current_page(GTK_NOTEBOOK(b.control_widget),
                                    idx_it->second);
      return UI_OK;
    }
  }
  return UI_ERR_INVALID_ARG;
}

gboolean Gtk4Hydrator::idle_patch_cb(gpointer userdata) {
  auto* pending = static_cast<PendingIdlePatch*>(userdata);
  if (!pending) {
    return G_SOURCE_REMOVE;
  }
  if (auto lock = pending->alive.lock()) {
    (void)lock;
    (void)pending->self->apply_patch_on_ui_thread(pending->node_id,
                                                  pending->op);
  }
  return G_SOURCE_REMOVE;
}

void Gtk4Hydrator::idle_patch_destroy(gpointer userdata) {
  delete static_cast<PendingIdlePatch*>(userdata);
}

ui_abi_status_t Gtk4Hydrator::patch_node(const char* node_id,
                                         const ui_abi_patch_op_t& op) {
  if (!node_id || node_id[0] == '\0') {
    return UI_ERR_INVALID_ARG;
  }
  const std::string id(node_id);

  {
    std::lock_guard<std::mutex> lock(meta_mutex_);
    const ui_abi_status_t validation = validate_patch_unlocked(id, op);
    if (validation != UI_OK) {
      return validation;
    }
  }

  OwnedPatchOp owned;
  owned.kind = op.kind;
  switch (op.kind) {
    case UI_PATCH_TEXT:
    case UI_PATCH_TITLE:
    case UI_PATCH_VALUE_STR:
    case UI_PATCH_UNIT:
    case UI_PATCH_ACTIVE_TAB:
      owned.str_val = op.value.str_val ? op.value.str_val : "";
      break;
    case UI_PATCH_VISIBLE:
    case UI_PATCH_ENABLED:
    case UI_PATCH_CHECKED:
      owned.bool_val = op.value.bool_val;
      break;
    case UI_PATCH_VALUE_DOUBLE:
      owned.double_val = op.value.double_val;
      break;
    case UI_PATCH_VARIANT:
      owned.variant_val = op.value.variant_val;
      break;
    case UI_PATCH_ROLE:
      owned.role_val = op.value.role_val;
      break;
  }

  if (!window_) {
    return UI_ERR_BACKEND_FAILURE;
  }

  if (std::this_thread::get_id() == ui_thread_id_) {
    return apply_patch_on_ui_thread(id, owned);
  }

  auto* pending =
      new PendingIdlePatch{alive_, this, std::move(id), std::move(owned)};
  g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, &idle_patch_cb, pending,
                  &idle_patch_destroy);
  return UI_OK;
}

}  // namespace ui::backends::gtk4
