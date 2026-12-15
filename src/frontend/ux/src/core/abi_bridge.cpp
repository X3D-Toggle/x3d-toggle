#include "abi_bridge.hpp"

#include <cstring>
#include <limits>
#include <stdexcept>

namespace ui {

ui_abi_role_t to_abi_role(SemanticRole role) noexcept {
  switch (role) {
    case SemanticRole::None:
      return UI_ROLE_NONE;
    case SemanticRole::SurfaceBase:
      return UI_ROLE_SURFACE_BASE;
    case SemanticRole::SurfaceElevated:
      return UI_ROLE_SURFACE_ELEVATED;
    case SemanticRole::SurfaceAccent:
      return UI_ROLE_SURFACE_ACCENT;
    case SemanticRole::SurfaceInput:
      return UI_ROLE_SURFACE_INPUT;
  }
  return UI_ROLE_NONE;
}

SemanticRole from_abi_role(ui_abi_role_t role) noexcept {
  switch (role) {
    case UI_ROLE_NONE:
      return SemanticRole::None;
    case UI_ROLE_SURFACE_BASE:
      return SemanticRole::SurfaceBase;
    case UI_ROLE_SURFACE_ELEVATED:
      return SemanticRole::SurfaceElevated;
    case UI_ROLE_SURFACE_ACCENT:
      return SemanticRole::SurfaceAccent;
    case UI_ROLE_SURFACE_INPUT:
      return SemanticRole::SurfaceInput;
  }
  return SemanticRole::None;
}

ui_abi_variant_t to_abi_variant(SemanticVariant variant) noexcept {
  switch (variant) {
    case SemanticVariant::None:
      return UI_VARIANT_NONE;
    case SemanticVariant::Heading:
      return UI_VARIANT_HEADING;
    case SemanticVariant::Mono:
      return UI_VARIANT_MONO;
    case SemanticVariant::Ok:
      return UI_VARIANT_OK;
    case SemanticVariant::Trend:
      return UI_VARIANT_TREND;
    case SemanticVariant::Critical:
      return UI_VARIANT_CRITICAL;
  }
  return UI_VARIANT_NONE;
}

SemanticVariant from_abi_variant(ui_abi_variant_t variant) noexcept {
  switch (variant) {
    case UI_VARIANT_NONE:
      return SemanticVariant::None;
    case UI_VARIANT_HEADING:
      return SemanticVariant::Heading;
    case UI_VARIANT_MONO:
      return SemanticVariant::Mono;
    case UI_VARIANT_OK:
      return SemanticVariant::Ok;
    case UI_VARIANT_TREND:
      return SemanticVariant::Trend;
    case UI_VARIANT_CRITICAL:
      return SemanticVariant::Critical;
  }
  return SemanticVariant::None;
}

ui_abi_orientation_t to_abi_orientation(Orientation orientation) noexcept {
  switch (orientation) {
    case Orientation::Horizontal:
      return UI_ORIENT_HORIZONTAL;
    case Orientation::Vertical:
      return UI_ORIENT_VERTICAL;
  }
  return UI_ORIENT_VERTICAL;
}

Orientation from_abi_orientation(ui_abi_orientation_t orientation) noexcept {
  switch (orientation) {
    case UI_ORIENT_HORIZONTAL:
      return Orientation::Horizontal;
    case UI_ORIENT_VERTICAL:
      return Orientation::Vertical;
  }
  return Orientation::Vertical;
}

ui_abi_node_type_t to_abi_node_type(NodeType type) noexcept {
  switch (type) {
    case NodeType::Stack:
      return UI_NODE_STACK;
    case NodeType::TabView:
      return UI_NODE_TAB_VIEW;
    case NodeType::TabPage:
      return UI_NODE_TAB_PAGE;
    case NodeType::TelemetryGrid:
      return UI_NODE_TELEMETRY_GRID;
    case NodeType::TelemetryItem:
      return UI_NODE_TELEMETRY_ITEM;
    case NodeType::Label:
      return UI_NODE_LABEL;
    case NodeType::Button:
      return UI_NODE_BUTTON;
    case NodeType::Toggle:
      return UI_NODE_TOGGLE;
    case NodeType::Slider:
      return UI_NODE_SLIDER;
  }
  return UI_NODE_STACK;
}

NodeType from_abi_node_type(ui_abi_node_type_t type) noexcept {
  switch (type) {
    case UI_NODE_STACK:
      return NodeType::Stack;
    case UI_NODE_TAB_VIEW:
      return NodeType::TabView;
    case UI_NODE_TAB_PAGE:
      return NodeType::TabPage;
    case UI_NODE_TELEMETRY_GRID:
      return NodeType::TelemetryGrid;
    case UI_NODE_TELEMETRY_ITEM:
      return NodeType::TelemetryItem;
    case UI_NODE_LABEL:
      return NodeType::Label;
    case UI_NODE_BUTTON:
      return NodeType::Button;
    case UI_NODE_TOGGLE:
      return NodeType::Toggle;
    case UI_NODE_SLIDER:
      return NodeType::Slider;
  }
  return NodeType::Stack;
}

AbiThemeView::AbiThemeView(ThemeTokens tokens)
    : owned_(std::make_unique<ThemeTokens>(std::move(tokens))) {
  const auto& t = *owned_;
  abi_.surface_base = t.colors.surface_base.c_str();
  abi_.surface_elevated = t.colors.surface_elevated.c_str();
  abi_.surface_accent = t.colors.surface_accent.c_str();
  abi_.surface_input = t.colors.surface_input.c_str();
  abi_.text_primary = t.colors.text_primary.c_str();
  abi_.text_muted = t.colors.text_muted.c_str();
  abi_.text_disabled = t.colors.text_disabled.c_str();
  abi_.border_subtle = t.colors.border_subtle.c_str();
  abi_.border_focus = t.colors.border_focus.c_str();
  abi_.control_track = t.colors.control_track.c_str();
  abi_.control_thumb = t.colors.control_thumb.c_str();
  abi_.control_active = t.colors.control_active.c_str();
  abi_.status_ok = t.colors.status_ok.c_str();
  abi_.status_critical = t.colors.status_critical.c_str();
  abi_.data_trend = t.colors.data_trend.c_str();

  abi_.font_family = t.typography.font_family.c_str();
  abi_.font_mono_family = t.typography.font_mono_family.c_str();
  abi_.size_body_px = t.typography.size_body_px;
  abi_.size_heading_px = t.typography.size_heading_px;
  abi_.size_mono_px = t.typography.size_mono_px;

  abi_.radius_sm_px = t.metrics.radius_sm_px;
  abi_.radius_md_px = t.metrics.radius_md_px;
  abi_.spacing_unit_px = t.metrics.spacing_unit_px;
  abi_.border_width_px = t.metrics.border_width_px;
  abi_.control_height_px = t.metrics.control_height_px;
  abi_.toggle_width_px = t.metrics.toggle_width_px;
  abi_.toggle_height_px = t.metrics.toggle_height_px;
  abi_.slider_track_px = t.metrics.slider_track_px;
  abi_.slider_thumb_px = t.metrics.slider_thumb_px;
  abi_.tab_indicator_px = t.metrics.tab_indicator_px;
  abi_.grid_row_min_height_px = t.metrics.grid_row_min_height_px;
}

AbiLayoutView::AbiLayoutView(const LayoutIR& layout)
    : storage_(std::make_unique<Storage>()) {
  abi_.window.id = storage_->intern(layout.window.id);
  abi_.window.title = storage_->intern(layout.window.title);
  abi_.window.default_width = layout.window.default_width;
  abi_.window.default_height = layout.window.default_height;

  flatten_node(layout.root, -1);

  abi_.nodes = storage_->nodes.data();
  abi_.node_count = static_cast<uint32_t>(storage_->nodes.size());
}

void AbiLayoutView::flatten_node(const LayoutNode& node, int32_t parent_index) {
  if (storage_->nodes.size() >=
      static_cast<std::size_t>(std::numeric_limits<int32_t>::max())) {
    throw std::overflow_error("layout node count exceeds int32_t limit");
  }

  const int32_t my_index = static_cast<int32_t>(storage_->nodes.size());

  ui_abi_node_t flat{};
  flat.parent_index = parent_index;
  flat.type = to_abi_node_type(node.type);
  flat.id = storage_->intern(node.id);
  flat.role = to_abi_role(node.role);
  flat.variant = to_abi_variant(node.variant);
  flat.visible = node.visible ? 1U : 0U;
  flat.enabled = node.enabled ? 1U : 0U;
  flat.expand = node.expand ? 1U : 0U;

  switch (node.type) {
    case NodeType::Stack: {
      const auto& p = std::get<StackData>(node.payload);
      flat.data.stack.orientation = to_abi_orientation(p.orientation);
      flat.data.stack.gap = p.gap;
      flat.data.stack.padding = p.padding;
      break;
    }
    case NodeType::TabView: {
      const auto& p = std::get<TabViewData>(node.payload);
      flat.data.tab_view.active_tab_id = storage_->intern(p.active_tab_id);
      flat.data.tab_view.action_id = storage_->intern(p.action_id);
      break;
    }
    case NodeType::TabPage: {
      const auto& p = std::get<TabPageData>(node.payload);
      flat.data.tab_page.title = storage_->intern(p.title);
      flat.data.tab_page.gap = p.gap;
      flat.data.tab_page.padding = p.padding;
      break;
    }
    case NodeType::TelemetryGrid: {
      const auto& p = std::get<TelemetryGridData>(node.payload);
      flat.data.telemetry_grid.columns = p.columns;
      flat.data.telemetry_grid.gap = p.gap;
      flat.data.telemetry_grid.padding = p.padding;
      break;
    }
    case NodeType::TelemetryItem: {
      const auto& p = std::get<TelemetryItemData>(node.payload);
      flat.data.telemetry_item.key = storage_->intern(p.key);
      flat.data.telemetry_item.value = storage_->intern(p.value);
      flat.data.telemetry_item.unit =
          p.unit.has_value() ? storage_->intern(*p.unit) : nullptr;
      break;
    }
    case NodeType::Label: {
      const auto& p = std::get<LabelData>(node.payload);
      flat.data.label.text = storage_->intern(p.text);
      break;
    }
    case NodeType::Button: {
      const auto& p = std::get<ButtonData>(node.payload);
      flat.data.button.text = storage_->intern(p.text);
      flat.data.button.action_id = storage_->intern(p.action_id);
      break;
    }
    case NodeType::Toggle: {
      const auto& p = std::get<ToggleData>(node.payload);
      flat.data.toggle.text = storage_->intern(p.text);
      flat.data.toggle.checked = p.checked ? 1U : 0U;
      flat.data.toggle.action_id = storage_->intern(p.action_id);
      break;
    }
    case NodeType::Slider: {
      const auto& p = std::get<SliderData>(node.payload);
      flat.data.slider.text = storage_->intern(p.text);
      flat.data.slider.min = p.min;
      flat.data.slider.max = p.max;
      flat.data.slider.step = p.step;
      flat.data.slider.value = p.value;
      flat.data.slider.unit =
          p.unit.has_value() ? storage_->intern(*p.unit) : nullptr;
      flat.data.slider.action_id = storage_->intern(p.action_id);
      break;
    }
  }

  storage_->nodes.push_back(flat);

  for (const auto& child : node.children) {
    flatten_node(child, my_index);
  }
}

AbiPatchOpView::AbiPatchOpView(const PatchOp& op) {
  switch (op.kind) {
    case PatchKind::Text:
      abi_.kind = UI_PATCH_TEXT;
      owned_str_ = std::make_unique<std::string>(std::get<std::string>(op.value));
      abi_.value.str_val = owned_str_->c_str();
      break;
    case PatchKind::Title:
      abi_.kind = UI_PATCH_TITLE;
      owned_str_ = std::make_unique<std::string>(std::get<std::string>(op.value));
      abi_.value.str_val = owned_str_->c_str();
      break;
    case PatchKind::Visible:
      abi_.kind = UI_PATCH_VISIBLE;
      abi_.value.bool_val = std::get<bool>(op.value) ? 1U : 0U;
      break;
    case PatchKind::Enabled:
      abi_.kind = UI_PATCH_ENABLED;
      abi_.value.bool_val = std::get<bool>(op.value) ? 1U : 0U;
      break;
    case PatchKind::Variant:
      abi_.kind = UI_PATCH_VARIANT;
      abi_.value.variant_val = to_abi_variant(std::get<SemanticVariant>(op.value));
      break;
    case PatchKind::Role:
      abi_.kind = UI_PATCH_ROLE;
      abi_.value.role_val = to_abi_role(std::get<SemanticRole>(op.value));
      break;
    case PatchKind::Checked:
      abi_.kind = UI_PATCH_CHECKED;
      abi_.value.bool_val = std::get<bool>(op.value) ? 1U : 0U;
      break;
    case PatchKind::ValueStr:
      abi_.kind = UI_PATCH_VALUE_STR;
      owned_str_ = std::make_unique<std::string>(std::get<std::string>(op.value));
      abi_.value.str_val = owned_str_->c_str();
      break;
    case PatchKind::ValueDouble:
      abi_.kind = UI_PATCH_VALUE_DOUBLE;
      abi_.value.double_val = std::get<double>(op.value);
      break;
    case PatchKind::Unit:
      abi_.kind = UI_PATCH_UNIT;
      owned_str_ = std::make_unique<std::string>(std::get<std::string>(op.value));
      abi_.value.str_val = owned_str_->c_str();
      break;
    case PatchKind::ActiveTab:
      abi_.kind = UI_PATCH_ACTIVE_TAB;
      owned_str_ = std::make_unique<std::string>(std::get<std::string>(op.value));
      abi_.value.str_val = owned_str_->c_str();
      break;
  }
}

AbiEventView::AbiEventView(const UiEvent& event)
    : storage_(std::make_unique<Storage>()) {
  storage_->node_id = event.node_id;
  storage_->action_id = event.action_id;
  abi_.node_id = storage_->node_id.c_str();
  abi_.action_id = storage_->action_id.c_str();

  if (std::holds_alternative<std::monostate>(event.payload)) {
    abi_.payload_kind = UI_EVENT_NONE;
  } else if (std::holds_alternative<std::string>(event.payload)) {
    abi_.payload_kind = UI_EVENT_STRING;
    storage_->str_payload = std::get<std::string>(event.payload);
    abi_.payload.str_val = storage_->str_payload.c_str();
  } else if (std::holds_alternative<bool>(event.payload)) {
    abi_.payload_kind = UI_EVENT_BOOL;
    abi_.payload.bool_val = std::get<bool>(event.payload) ? 1U : 0U;
  } else if (std::holds_alternative<double>(event.payload)) {
    abi_.payload_kind = UI_EVENT_DOUBLE;
    abi_.payload.double_val = std::get<double>(event.payload);
  }
}

UiEvent from_abi_event(const ui_abi_event_t& event) {
  UiEvent out;
  out.node_id = event.node_id ? std::string(event.node_id) : std::string{};
  out.action_id = event.action_id ? std::string(event.action_id) : std::string{};
  switch (event.payload_kind) {
    case UI_EVENT_NONE:
      out.payload = std::monostate{};
      break;
    case UI_EVENT_STRING:
      out.payload = event.payload.str_val ? std::string(event.payload.str_val)
                                          : std::string{};
      break;
    case UI_EVENT_BOOL:
      out.payload = (event.payload.bool_val != 0U);
      break;
    case UI_EVENT_DOUBLE:
      out.payload = event.payload.double_val;
      break;
  }
  return out;
}

ParseResult<LayoutIR> reconstruct_layout_from_abi(
    const ui_abi_layout_t& layout) {
  if (!layout.nodes || layout.node_count == 0) {
    return ParseResult<LayoutIR>::failure("abi.nodes",
                                          "flat layout contains no nodes");
  }
  if (!layout.window.id || !layout.window.title) {
    return ParseResult<LayoutIR>::failure("abi.window",
                                          "null window id or title");
  }
  if (layout.nodes[0].parent_index != -1) {
    return ParseResult<LayoutIR>::failure(
        "abi.nodes[0]", "root node must have parent_index == -1");
  }

  std::vector<std::unique_ptr<LayoutNode>> nodes;
  nodes.reserve(layout.node_count);

  for (uint32_t i = 0; i < layout.node_count; ++i) {
    const ui_abi_node_t& src = layout.nodes[i];
    if (!src.id) {
      return ParseResult<LayoutIR>::failure(
          "abi.nodes[" + std::to_string(i) + "]", "null node id");
    }
    if (i > 0 &&
        (src.parent_index < 0 ||
         static_cast<uint32_t>(src.parent_index) >= i)) {
      return ParseResult<LayoutIR>::failure(
          "abi.nodes[" + std::to_string(i) + "]",
          "invalid pre-order parent_index");
    }

    auto dst = std::make_unique<LayoutNode>();
    dst->id = src.id;
    dst->type = from_abi_node_type(src.type);
    dst->role = from_abi_role(src.role);
    dst->variant = from_abi_variant(src.variant);
    dst->visible = (src.visible != 0U);
    dst->enabled = (src.enabled != 0U);
    dst->expand = (src.expand != 0U);

    switch (src.type) {
      case UI_NODE_STACK:
        dst->payload = StackData{
            from_abi_orientation(src.data.stack.orientation),
            src.data.stack.gap, src.data.stack.padding};
        break;
      case UI_NODE_TAB_VIEW:
        dst->payload = TabViewData{
            src.data.tab_view.active_tab_id ? src.data.tab_view.active_tab_id : "",
            src.data.tab_view.action_id ? src.data.tab_view.action_id : ""};
        break;
      case UI_NODE_TAB_PAGE:
        dst->payload = TabPageData{
            src.data.tab_page.title ? src.data.tab_page.title : "",
            src.data.tab_page.gap, src.data.tab_page.padding};
        break;
      case UI_NODE_TELEMETRY_GRID:
        dst->payload = TelemetryGridData{src.data.telemetry_grid.columns,
                                         src.data.telemetry_grid.gap,
                                         src.data.telemetry_grid.padding};
        break;
      case UI_NODE_TELEMETRY_ITEM:
        dst->payload = TelemetryItemData{
            src.data.telemetry_item.key ? src.data.telemetry_item.key : "",
            src.data.telemetry_item.value ? src.data.telemetry_item.value : "",
            src.data.telemetry_item.unit
                ? std::optional<std::string>(src.data.telemetry_item.unit)
                : std::nullopt};
        break;
      case UI_NODE_LABEL:
        dst->payload =
            LabelData{src.data.label.text ? src.data.label.text : ""};
        break;
      case UI_NODE_BUTTON:
        dst->payload = ButtonData{
            src.data.button.text ? src.data.button.text : "",
            src.data.button.action_id ? src.data.button.action_id : ""};
        break;
      case UI_NODE_TOGGLE:
        dst->payload = ToggleData{
            src.data.toggle.text ? src.data.toggle.text : "",
            src.data.toggle.checked != 0U,
            src.data.toggle.action_id ? src.data.toggle.action_id : ""};
        break;
      case UI_NODE_SLIDER:
        dst->payload = SliderData{
            src.data.slider.text ? src.data.slider.text : "",
            src.data.slider.min,
            src.data.slider.max,
            src.data.slider.step,
            src.data.slider.value,
            src.data.slider.unit
                ? std::optional<std::string>(src.data.slider.unit)
                : std::nullopt,
            src.data.slider.action_id ? src.data.slider.action_id : ""};
        break;
    }

    nodes.push_back(std::move(dst));
  }

  /* Rebuild tree bottom-up in reverse pre-order so children preserve original order. */
  std::vector<std::vector<uint32_t>> child_indices(layout.node_count);
  for (uint32_t i = 1; i < layout.node_count; ++i) {
    const uint32_t parent_idx =
        static_cast<uint32_t>(layout.nodes[i].parent_index);
    child_indices[parent_idx].push_back(i);
  }
  for (uint32_t idx = layout.node_count; idx-- > 0;) {
    nodes[idx]->children.reserve(child_indices[idx].size());
    for (uint32_t child_idx : child_indices[idx]) {
      nodes[idx]->children.push_back(std::move(*nodes[child_idx]));
    }
  }

  LayoutIR ir;
  ir.version = std::string(kSchemaVersion);
  ir.window.id = layout.window.id;
  ir.window.title = layout.window.title;
  ir.window.default_width = layout.window.default_width;
  ir.window.default_height = layout.window.default_height;
  ir.root = std::move(*nodes[0]);
  return ParseResult<LayoutIR>::success(std::move(ir));
}

}  // namespace ui
