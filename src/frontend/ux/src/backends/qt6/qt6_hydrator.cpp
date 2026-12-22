#include "qt6_hydrator.hpp"

#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QColor>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMetaObject>
#include <QPalette>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSlider>
#include <QStyle>
#include <QTabWidget>
#include <QThread>
#include <QVBoxLayout>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace ui::backends::qt6 {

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

QColor parse_palette_color(
    const std::unordered_map<std::string, std::string>& pal,
    const char* key) {
  const auto it = pal.find(key);
  if (it == pal.end()) {
    return QColor();
  }
  return QColor(QString::fromStdString(it->second));
}

}  // namespace

Qt6Hydrator::Qt6Hydrator() = default;

Qt6Hydrator::~Qt6Hydrator() { clear(); }

void Qt6Hydrator::clear() {
  bindings_.clear();
  {
    std::lock_guard<std::mutex> lock(meta_mutex_);
    node_types_.clear();
    tab_views_meta_.clear();
  }
  window_.reset();
}

const char* Qt6Hydrator::role_name(ui_abi_role_t role) noexcept {
  switch (role) {
    case UI_ROLE_NONE:
      return "";
    case UI_ROLE_SURFACE_BASE:
      return "surface_base";
    case UI_ROLE_SURFACE_ELEVATED:
      return "surface_elevated";
    case UI_ROLE_SURFACE_ACCENT:
      return "surface_accent";
    case UI_ROLE_SURFACE_INPUT:
      return "surface_input";
  }
  return "";
}

const char* Qt6Hydrator::variant_name(ui_abi_variant_t variant) noexcept {
  switch (variant) {
    case UI_VARIANT_NONE:
      return "";
    case UI_VARIANT_HEADING:
      return "heading";
    case UI_VARIANT_MONO:
      return "mono";
    case UI_VARIANT_OK:
      return "ok";
    case UI_VARIANT_TREND:
      return "trend";
    case UI_VARIANT_CRITICAL:
      return "critical";
  }
  return "";
}

void Qt6Hydrator::repolish(QWidget* widget) {
  if (!widget) {
    return;
  }
  if (QStyle* style = widget->style()) {
    style->unpolish(widget);
    style->polish(widget);
  }
  widget->update();
}

void Qt6Hydrator::set_dynamic_property(QWidget* widget, const char* name,
                                       const char* value) {
  if (!widget || !name) {
    return;
  }
  if (!value || value[0] == '\0') {
    widget->setProperty(name, QVariant());
  } else {
    widget->setProperty(name, QString::fromUtf8(value));
  }
  repolish(widget);
}

QString Qt6Hydrator::format_value_with_unit(const std::string& value,
                                            const std::string& unit) {
  if (unit.empty()) {
    return QString::fromStdString(value);
  }
  return QString::fromStdString(value + " " + unit);
}

QString Qt6Hydrator::format_slider_readout(double value,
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
  return QString::fromStdString(oss.str());
}

int Qt6Hydrator::slider_to_steps(double min_v, double max_v, double step_v,
                                 double value) {
  const double clamped = std::clamp(value, min_v, max_v);
  const int max_steps =
      std::max(1, static_cast<int>(std::llround((max_v - min_v) / step_v)));
  const int pos = static_cast<int>(std::llround((clamped - min_v) / step_v));
  return std::clamp(pos, 0, max_steps);
}

double Qt6Hydrator::steps_to_slider(double min_v, double max_v, double step_v,
                                    int pos) {
  return std::clamp(min_v + static_cast<double>(pos) * step_v, min_v, max_v);
}

void Qt6Hydrator::set_event_callback(ui_abi_event_cb cb, void* userdata) {
  std::lock_guard<std::mutex> lock(cb_mutex_);
  event_cb_ = cb;
  event_userdata_ = userdata;
}

void Qt6Hydrator::emit_event(const char* node_id, const char* action_id,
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

void Qt6Hydrator::apply_spacing_to_layouts() {
  for (auto& [id, binding] : bindings_) {
    (void)id;
    const int gap_px = static_cast<int>(binding.gap * spacing_unit_px_);
    const int pad_px = static_cast<int>(binding.padding * spacing_unit_px_);
    if (binding.box_layout) {
      binding.box_layout->setSpacing(gap_px);
      binding.box_layout->setContentsMargins(pad_px, pad_px, pad_px, pad_px);
    }
    if (binding.grid_layout) {
      binding.grid_layout->setHorizontalSpacing(gap_px);
      binding.grid_layout->setVerticalSpacing(gap_px);
      binding.grid_layout->setContentsMargins(pad_px, pad_px, pad_px, pad_px);
    }
  }
}

void Qt6Hydrator::apply_theme_to_window() {
  if (!has_theme_) {
    return;
  }

  QPalette pal = qApp ? qApp->palette() : QPalette();
  pal.setColor(QPalette::Window,
               parse_palette_color(current_theme_.palette, "Window"));
  pal.setColor(QPalette::WindowText,
               parse_palette_color(current_theme_.palette, "WindowText"));
  pal.setColor(QPalette::Base,
               parse_palette_color(current_theme_.palette, "Base"));
  pal.setColor(QPalette::AlternateBase,
               parse_palette_color(current_theme_.palette, "AlternateBase"));
  pal.setColor(QPalette::Button,
               parse_palette_color(current_theme_.palette, "Button"));
  pal.setColor(QPalette::ButtonText,
               parse_palette_color(current_theme_.palette, "ButtonText"));
  pal.setColor(QPalette::Highlight,
               parse_palette_color(current_theme_.palette, "Highlight"));
  pal.setColor(QPalette::HighlightedText,
               parse_palette_color(current_theme_.palette, "HighlightedText"));
  pal.setColor(
      QPalette::Disabled, QPalette::WindowText,
      parse_palette_color(current_theme_.palette, "Disabled::WindowText"));

  if (qApp) {
    qApp->setPalette(pal);
  }

  if (window_) {
    window_->setPalette(pal);
    window_->setStyleSheet(QString::fromStdString(current_theme_.qss));
    apply_spacing_to_layouts();
    repolish(window_.get());
    for (QWidget* child : window_->findChildren<QWidget*>()) {
      repolish(child);
    }
  }
}

ui_abi_status_t Qt6Hydrator::apply_theme(const ui_abi_theme_tokens_t& tokens) {
  current_theme_ = ui::theme_compilers::compile_qt6_theme(tokens);
  spacing_unit_px_ = tokens.spacing_unit_px;
  has_theme_ = true;
  apply_theme_to_window();
  return UI_OK;
}

ui_abi_status_t Qt6Hydrator::mount_layout(const ui_abi_layout_t& layout) {
  if (!layout.nodes || layout.node_count == 0U || !layout.window.id ||
      !layout.window.title) {
    return UI_ERR_INVALID_ARG;
  }

  clear();

  ScopedBoolGuard guard(suppress_signals_);

  window_ = std::make_unique<QWidget>();
  window_->setObjectName(QString::fromUtf8(layout.window.id));
  window_->setWindowTitle(QString::fromUtf8(layout.window.title));
  window_->resize(static_cast<int>(layout.window.default_width),
                  static_cast<int>(layout.window.default_height));
  auto* window_layout = new QVBoxLayout(window_.get());
  window_layout->setContentsMargins(0, 0, 0, 0);
  window_layout->setSpacing(0);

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

    QWidget* parent_qwidget =
        parent_binding ? parent_binding->root_widget.data() : window_.get();
    QWidget* attach_widget = nullptr;
    QWidget* styled_widget = nullptr;

    switch (node.type) {
      case UI_NODE_STACK: {
        auto* container = new QWidget(parent_qwidget);
        container->setObjectName(QString::fromStdString(node_id));
        container->setAttribute(Qt::WA_StyledBackground, true);
        QBoxLayout* box =
            (node.data.stack.orientation == UI_ORIENT_HORIZONTAL)
                ? static_cast<QBoxLayout*>(new QHBoxLayout(container))
                : static_cast<QBoxLayout*>(new QVBoxLayout(container));
        binding.gap = node.data.stack.gap;
        binding.padding = node.data.stack.padding;
        const int gap_px = static_cast<int>(binding.gap * spacing_unit_px_);
        const int pad_px = static_cast<int>(binding.padding * spacing_unit_px_);
        box->setSpacing(gap_px);
        box->setContentsMargins(pad_px, pad_px, pad_px, pad_px);
        binding.root_widget = container;
        binding.box_layout = box;
        attach_widget = container;
        styled_widget = container;
        break;
      }

      case UI_NODE_TAB_VIEW: {
        auto* tabs = new QTabWidget(parent_qwidget);
        tabs->setObjectName(QString::fromStdString(node_id));
        tabs->setProperty("control", QStringLiteral("tab_view"));
        binding.action_id =
            node.data.tab_view.action_id ? node.data.tab_view.action_id : "";
        binding.root_widget = tabs;
        binding.tab_widget = tabs;
        attach_widget = tabs;
        styled_widget = tabs;

        const std::string active_id = node.data.tab_view.active_tab_id
                                          ? node.data.tab_view.active_tab_id
                                          : "";
        pending_active_tabs.emplace_back(node_id, active_id);

        QObject::connect(
            tabs, &QTabWidget::currentChanged, tabs,
            [this, node_id](int idx) {
              if (suppress_signals_ || idx < 0) {
                return;
              }
              const auto it = bindings_.find(node_id);
              if (it == bindings_.end()) {
                return;
              }
              const auto& ids = it->second.tab_page_ids;
              if (static_cast<std::size_t>(idx) >= ids.size()) {
                return;
              }
              const std::string& active_page_id =
                  ids[static_cast<std::size_t>(idx)];
              emit_event(it->second.id.c_str(), it->second.action_id.c_str(),
                         UI_EVENT_STRING, active_page_id.c_str(), 0U, 0.0);
            });
        break;
      }

      case UI_NODE_TAB_PAGE: {
        if (!parent_binding || parent_binding->type != UI_NODE_TAB_VIEW ||
            !parent_binding->tab_widget) {
          clear();
          return UI_ERR_TYPE_MISMATCH;
        }
        auto* page = new QWidget(parent_binding->tab_widget);
        page->setObjectName(QString::fromStdString(node_id));
        page->setAttribute(Qt::WA_StyledBackground, true);
        auto* vbox = new QVBoxLayout(page);
        binding.gap = node.data.tab_page.gap;
        binding.padding = node.data.tab_page.padding;
        const int gap_px = static_cast<int>(binding.gap * spacing_unit_px_);
        const int pad_px = static_cast<int>(binding.padding * spacing_unit_px_);
        vbox->setSpacing(gap_px);
        vbox->setContentsMargins(pad_px, pad_px, pad_px, pad_px);
        binding.root_widget = page;
        binding.box_layout = vbox;
        binding.parent_tab_view_id = parent_binding->id;
        styled_widget = page;

        const QString title = QString::fromUtf8(
            node.data.tab_page.title ? node.data.tab_page.title : "");
        const int tab_idx = parent_binding->tab_widget->addTab(page, title);
        parent_binding->tab_page_ids.push_back(node_id);
        parent_binding->tab_id_to_index[node_id] = tab_idx;
        break;
      }

      case UI_NODE_TELEMETRY_GRID: {
        auto* container = new QWidget(parent_qwidget);
        container->setObjectName(QString::fromStdString(node_id));
        container->setAttribute(Qt::WA_StyledBackground, true);
        auto* grid = new QGridLayout(container);
        binding.gap = node.data.telemetry_grid.gap;
        binding.padding = node.data.telemetry_grid.padding;
        binding.grid_columns = std::max(1U, node.data.telemetry_grid.columns);
        const int gap_px = static_cast<int>(binding.gap * spacing_unit_px_);
        const int pad_px = static_cast<int>(binding.padding * spacing_unit_px_);
        grid->setHorizontalSpacing(gap_px);
        grid->setVerticalSpacing(gap_px);
        grid->setContentsMargins(pad_px, pad_px, pad_px, pad_px);
        binding.root_widget = container;
        binding.grid_layout = grid;
        attach_widget = container;
        styled_widget = container;
        break;
      }

      case UI_NODE_TELEMETRY_ITEM: {
        if (!parent_binding || parent_binding->type != UI_NODE_TELEMETRY_GRID ||
            !parent_binding->grid_layout) {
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

        auto* key_lbl = new QLabel(QString::fromStdString(binding.item_key),
                                   parent_binding->root_widget);
        key_lbl->setObjectName(QString::fromStdString(node_id + "_key"));
        key_lbl->setProperty("control", QStringLiteral("telemetry_key"));

        auto* val_lbl = new QLabel(
            format_value_with_unit(binding.item_value, binding.item_unit),
            parent_binding->root_widget);
        val_lbl->setObjectName(QString::fromStdString(node_id));
        val_lbl->setProperty("control", QStringLiteral("telemetry_value"));

        const uint32_t idx = parent_binding->grid_cursor++;
        const int row = static_cast<int>(idx / parent_binding->grid_columns);
        const int col_idx =
            static_cast<int>(idx % parent_binding->grid_columns);
        parent_binding->grid_layout->addWidget(key_lbl, row, col_idx * 2);
        parent_binding->grid_layout->addWidget(val_lbl, row, col_idx * 2 + 1);

        key_lbl->setVisible(node.visible != 0U);
        key_lbl->setEnabled(node.enabled != 0U);
        val_lbl->setVisible(node.visible != 0U);
        val_lbl->setEnabled(node.enabled != 0U);

        binding.root_widget = val_lbl;
        binding.primary_label = key_lbl;
        binding.secondary_label = val_lbl;
        styled_widget = val_lbl;
        break;
      }

      case UI_NODE_LABEL: {
        auto* lbl = new QLabel(
            QString::fromUtf8(node.data.label.text ? node.data.label.text : ""),
            parent_qwidget);
        lbl->setObjectName(QString::fromStdString(node_id));
        lbl->setWordWrap(true);
        binding.root_widget = lbl;
        binding.primary_label = lbl;
        attach_widget = lbl;
        styled_widget = lbl;
        break;
      }

      case UI_NODE_BUTTON: {
        auto* btn = new QPushButton(
            QString::fromUtf8(node.data.button.text ? node.data.button.text
                                                    : ""),
            parent_qwidget);
        btn->setObjectName(QString::fromStdString(node_id));
        btn->setProperty("control", QStringLiteral("button"));
        binding.action_id =
            node.data.button.action_id ? node.data.button.action_id : "";
        binding.root_widget = btn;
        binding.button = btn;
        attach_widget = btn;
        styled_widget = btn;

        QObject::connect(btn, &QPushButton::clicked, btn, [this, node_id]() {
          const auto it = bindings_.find(node_id);
          if (it == bindings_.end()) {
            return;
          }
          emit_event(it->second.id.c_str(), it->second.action_id.c_str(),
                     UI_EVENT_NONE, nullptr, 0U, 0.0);
        });
        break;
      }

      case UI_NODE_TOGGLE: {
        auto* chk = new QCheckBox(
            QString::fromUtf8(node.data.toggle.text ? node.data.toggle.text
                                                    : ""),
            parent_qwidget);
        chk->setObjectName(QString::fromStdString(node_id));
        chk->setProperty("control", QStringLiteral("toggle"));
        chk->setChecked(node.data.toggle.checked != 0U);
        binding.action_id =
            node.data.toggle.action_id ? node.data.toggle.action_id : "";
        binding.root_widget = chk;
        binding.toggle = chk;
        attach_widget = chk;
        styled_widget = chk;

        QObject::connect(chk, &QCheckBox::toggled, chk,
                         [this, node_id](bool checked) {
                           if (suppress_signals_) {
                             return;
                           }
                           const auto it = bindings_.find(node_id);
                           if (it == bindings_.end()) {
                             return;
                           }
                           emit_event(it->second.id.c_str(),
                                      it->second.action_id.c_str(),
                                      UI_EVENT_BOOL, nullptr,
                                      checked ? 1U : 0U, 0.0);
                         });
        break;
      }

      case UI_NODE_SLIDER: {
        auto* container = new QWidget(parent_qwidget);
        container->setObjectName(
            QString::fromStdString(node_id + "_container"));
        auto* hbox = new QHBoxLayout(container);
        hbox->setContentsMargins(0, 0, 0, 0);
        hbox->setSpacing(static_cast<int>(spacing_unit_px_));

        auto* title_lbl = new QLabel(
            QString::fromUtf8(node.data.slider.text ? node.data.slider.text
                                                    : ""),
            container);
        title_lbl->setObjectName(QString::fromStdString(node_id + "_label"));

        auto* slider = new QSlider(Qt::Horizontal, container);
        slider->setObjectName(QString::fromStdString(node_id));
        slider->setProperty("control", QStringLiteral("slider"));

        binding.slider_min = node.data.slider.min;
        binding.slider_max = node.data.slider.max;
        binding.slider_step = node.data.slider.step;
        binding.slider_value = node.data.slider.value;
        binding.slider_unit =
            node.data.slider.unit ? node.data.slider.unit : "";
        binding.action_id =
            node.data.slider.action_id ? node.data.slider.action_id : "";

        const int max_steps = std::max(
            1, static_cast<int>(std::llround(
                   (binding.slider_max - binding.slider_min) /
                   binding.slider_step)));
        slider->setRange(0, max_steps);
        slider->setSingleStep(1);
        slider->setValue(slider_to_steps(binding.slider_min, binding.slider_max,
                                         binding.slider_step,
                                         binding.slider_value));

        auto* readout_lbl = new QLabel(
            format_slider_readout(binding.slider_value, binding.slider_unit),
            container);
        readout_lbl->setObjectName(
            QString::fromStdString(node_id + "_readout"));
        readout_lbl->setProperty("control", QStringLiteral("telemetry_value"));

        hbox->addWidget(title_lbl);
        hbox->addWidget(slider, 1);
        hbox->addWidget(readout_lbl);

        binding.gap = 1U;
        binding.padding = 0U;
        binding.root_widget = container;
        binding.box_layout = hbox;
        binding.primary_label = title_lbl;
        binding.secondary_label = readout_lbl;
        binding.slider = slider;
        attach_widget = container;
        styled_widget = container;

        QObject::connect(
            slider, &QSlider::valueChanged, slider,
            [this, node_id](int pos) {
              const auto it = bindings_.find(node_id);
              if (it == bindings_.end()) {
                return;
              }
              auto& b = it->second;
              b.slider_value =
                  steps_to_slider(b.slider_min, b.slider_max, b.slider_step, pos);
              if (b.secondary_label) {
                b.secondary_label->setText(
                    format_slider_readout(b.slider_value, b.slider_unit));
              }
              if (suppress_signals_) {
                return;
              }
              emit_event(b.id.c_str(), b.action_id.c_str(), UI_EVENT_DOUBLE,
                         nullptr, 0U, b.slider_value);
            });
        break;
      }
    }

    if (styled_widget) {
      if (node.role != UI_ROLE_NONE) {
        styled_widget->setProperty("role",
                                   QString::fromUtf8(role_name(node.role)));
      }
      if (node.variant != UI_VARIANT_NONE) {
        styled_widget->setProperty(
            "variant", QString::fromUtf8(variant_name(node.variant)));
      }
    }

    if (binding.root_widget && node.type != UI_NODE_TELEMETRY_ITEM) {
      binding.root_widget->setVisible(node.visible != 0U);
      binding.root_widget->setEnabled(node.enabled != 0U);
      if (node.expand != 0U) {
        binding.root_widget->setSizePolicy(QSizePolicy::Expanding,
                                           QSizePolicy::Expanding);
      }
    }

    if (attach_widget) {
      if (!parent_binding) {
        window_layout->addWidget(attach_widget, 1);
      } else if (parent_binding->box_layout) {
        parent_binding->box_layout->addWidget(attach_widget,
                                              node.expand != 0U ? 1 : 0);
      } else {
        clear();
        return UI_ERR_TYPE_MISMATCH;
      }
    }

    bindings_.emplace(node_id, std::move(binding));
  }

  /* Activate initial tabs after all tab_page children have mounted */
  for (const auto& [tv_id, active_id] : pending_active_tabs) {
    auto it = bindings_.find(tv_id);
    if (it == bindings_.end() || !it->second.tab_widget) {
      continue;
    }
    const auto idx_it = it->second.tab_id_to_index.find(active_id);
    if (idx_it != it->second.tab_id_to_index.end()) {
      QSignalBlocker blocker(it->second.tab_widget);
      it->second.tab_widget->setCurrentIndex(idx_it->second);
    }
  }

  /* Publish immutable type/tab metadata snapshot for cross-thread validation */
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

  if (has_theme_) {
    apply_theme_to_window();
  }

  return UI_OK;
}

ui_abi_status_t Qt6Hydrator::validate_patch_unlocked(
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

ui_abi_status_t Qt6Hydrator::apply_patch_on_ui_thread(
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
          if (b.primary_label) {
            b.primary_label->setText(QString::fromStdString(op.str_val));
          }
          return UI_OK;
        case UI_NODE_BUTTON:
          if (b.button) {
            b.button->setText(QString::fromStdString(op.str_val));
          }
          return UI_OK;
        case UI_NODE_TOGGLE:
          if (b.toggle) {
            b.toggle->setText(QString::fromStdString(op.str_val));
          }
          return UI_OK;
        case UI_NODE_SLIDER:
          if (b.primary_label) {
            b.primary_label->setText(QString::fromStdString(op.str_val));
          }
          return UI_OK;
        case UI_NODE_TELEMETRY_ITEM:
          b.item_key = op.str_val;
          if (b.primary_label) {
            b.primary_label->setText(QString::fromStdString(b.item_key));
          }
          return UI_OK;
        default:
          return UI_ERR_TYPE_MISMATCH;
      }

    case UI_PATCH_TITLE: {
      if (b.type != UI_NODE_TAB_PAGE) {
        return UI_ERR_TYPE_MISMATCH;
      }
      const auto parent_it = bindings_.find(b.parent_tab_view_id);
      if (parent_it != bindings_.end() && parent_it->second.tab_widget) {
        const auto idx_it = parent_it->second.tab_id_to_index.find(b.id);
        if (idx_it != parent_it->second.tab_id_to_index.end()) {
          parent_it->second.tab_widget->setTabText(
              idx_it->second, QString::fromStdString(op.str_val));
        }
      }
      return UI_OK;
    }

    case UI_PATCH_VISIBLE: {
      const bool vis = (op.bool_val != 0U);
      if (b.type == UI_NODE_TELEMETRY_ITEM) {
        if (b.primary_label) {
          b.primary_label->setVisible(vis);
        }
        if (b.secondary_label) {
          b.secondary_label->setVisible(vis);
        }
      } else if (b.root_widget) {
        b.root_widget->setVisible(vis);
      }
      return UI_OK;
    }

    case UI_PATCH_ENABLED: {
      const bool en = (op.bool_val != 0U);
      if (b.type == UI_NODE_TELEMETRY_ITEM) {
        if (b.primary_label) {
          b.primary_label->setEnabled(en);
        }
        if (b.secondary_label) {
          b.secondary_label->setEnabled(en);
        }
      } else if (b.root_widget) {
        b.root_widget->setEnabled(en);
      }
      return UI_OK;
    }

    case UI_PATCH_VARIANT:
      set_dynamic_property(b.root_widget, "variant",
                           variant_name(op.variant_val));
      return UI_OK;

    case UI_PATCH_ROLE:
      set_dynamic_property(b.root_widget, "role", role_name(op.role_val));
      return UI_OK;

    case UI_PATCH_CHECKED:
      if (b.type != UI_NODE_TOGGLE || !b.toggle) {
        return UI_ERR_TYPE_MISMATCH;
      }
      {
        QSignalBlocker blocker(b.toggle);
        b.toggle->setChecked(op.bool_val != 0U);
      }
      return UI_OK;

    case UI_PATCH_VALUE_STR:
      if (b.type != UI_NODE_TELEMETRY_ITEM) {
        return UI_ERR_TYPE_MISMATCH;
      }
      b.item_value = op.str_val;
      if (b.secondary_label) {
        b.secondary_label->setText(
            format_value_with_unit(b.item_value, b.item_unit));
      }
      return UI_OK;

    case UI_PATCH_VALUE_DOUBLE:
      if (b.type != UI_NODE_SLIDER || !b.slider) {
        return UI_ERR_TYPE_MISMATCH;
      }
      {
        const double clamped =
            std::clamp(op.double_val, b.slider_min, b.slider_max);
        b.slider_value = clamped;
        const int steps = slider_to_steps(b.slider_min, b.slider_max,
                                          b.slider_step, clamped);
        {
          QSignalBlocker blocker(b.slider);
          b.slider->setValue(steps);
        }
        if (b.secondary_label) {
          b.secondary_label->setText(
              format_slider_readout(b.slider_value, b.slider_unit));
        }
      }
      return UI_OK;

    case UI_PATCH_UNIT:
      if (b.type == UI_NODE_TELEMETRY_ITEM) {
        b.item_unit = op.str_val;
        if (b.secondary_label) {
          b.secondary_label->setText(
              format_value_with_unit(b.item_value, b.item_unit));
        }
        return UI_OK;
      }
      if (b.type == UI_NODE_SLIDER) {
        b.slider_unit = op.str_val;
        if (b.secondary_label) {
          b.secondary_label->setText(
              format_slider_readout(b.slider_value, b.slider_unit));
        }
        return UI_OK;
      }
      return UI_ERR_TYPE_MISMATCH;

    case UI_PATCH_ACTIVE_TAB: {
      if (b.type != UI_NODE_TAB_VIEW || !b.tab_widget) {
        return UI_ERR_TYPE_MISMATCH;
      }
      const auto idx_it = b.tab_id_to_index.find(op.str_val);
      if (idx_it == b.tab_id_to_index.end()) {
        return UI_ERR_NOT_FOUND;
      }
      QSignalBlocker blocker(b.tab_widget);
      b.tab_widget->setCurrentIndex(idx_it->second);
      return UI_OK;
    }
  }
  return UI_ERR_INVALID_ARG;
}

ui_abi_status_t Qt6Hydrator::patch_node(const char* node_id,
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

  if (QThread::currentThread() == window_->thread()) {
    return apply_patch_on_ui_thread(id, owned);
  }

  QPointer<QWidget> target_window(window_.get());
  const bool queued = QMetaObject::invokeMethod(
      window_.get(),
      [this, target_window, id, owned]() {
        if (!target_window) {
          return;
        }
        (void)apply_patch_on_ui_thread(id, owned);
      },
      Qt::QueuedConnection);
  return queued ? UI_OK : UI_ERR_BACKEND_FAILURE;
}

}  // namespace ui::backends::qt6
