#include "layout_ir.hpp"

#include "core/json_lite.hpp"

#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <unordered_set>

namespace ui {

namespace {

using json = ui::JsonValue;

bool read_required_string(const json& obj, const char* key,
                          const std::string& path, bool allow_empty,
                          std::string& out, ValidationError& err) {
  const std::string full = path + "." + key;
  const auto it = obj.find(key);
  if (it == obj.end()) {
    err = {full, "missing required string field"};
    return false;
  }
  if (!it->is_string()) {
    err = {full, "field must be a string"};
    return false;
  }
  const std::string val = it->get<std::string>();
  if (!allow_empty && val.empty()) {
    err = {full, "string field must not be empty"};
    return false;
  }
  out = val;
  return true;
}

bool read_optional_string(const json& obj, const char* key,
                          const std::string& path,
                          std::optional<std::string>& out,
                          ValidationError& err) {
  const auto it = obj.find(key);
  if (it == obj.end() || it->is_null()) {
    out.reset();
    return true;
  }
  if (!it->is_string()) {
    err = {path + "." + key, "optional field must be a string"};
    return false;
  }
  out = it->get<std::string>();
  return true;
}

bool read_bool_field(const json& obj, const char* key, const std::string& path,
                     bool required, bool default_value, bool& out,
                     ValidationError& err) {
  const auto it = obj.find(key);
  if (it == obj.end()) {
    if (required) {
      err = {path + "." + key, "missing required boolean field"};
      return false;
    }
    out = default_value;
    return true;
  }
  if (!it->is_boolean()) {
    err = {path + "." + key, "field must be a boolean"};
    return false;
  }
  out = it->get<bool>();
  return true;
}

bool read_u32_field(const json& obj, const char* key, const std::string& path,
                    bool required, uint32_t min_value, uint32_t default_value,
                    uint32_t& out, ValidationError& err) {
  const std::string full = path + "." + key;
  const auto it = obj.find(key);
  if (it == obj.end()) {
    if (required) {
      err = {full, "missing required integer field"};
      return false;
    }
    out = default_value;
    return true;
  }
  if (it->is_boolean() ||
      (!it->is_number_integer() && !it->is_number_unsigned())) {
    err = {full, "field must be an integer"};
    return false;
  }
  if (it->is_number_unsigned()) {
    const uint64_t v = it->get<uint64_t>();
    if (v < min_value || v > std::numeric_limits<uint32_t>::max()) {
      err = {full, "integer out of allowed range"};
      return false;
    }
    out = static_cast<uint32_t>(v);
    return true;
  }
  const int64_t v = it->get<int64_t>();
  if (v < static_cast<int64_t>(min_value) ||
      v > static_cast<int64_t>(std::numeric_limits<uint32_t>::max())) {
    err = {full, "integer out of allowed range"};
    return false;
  }
  out = static_cast<uint32_t>(v);
  return true;
}

bool read_required_double(const json& obj, const char* key,
                          const std::string& path, double& out,
                          ValidationError& err) {
  const std::string full = path + "." + key;
  const auto it = obj.find(key);
  if (it == obj.end()) {
    err = {full, "missing required numeric field"};
    return false;
  }
  if (it->is_boolean() || !it->is_number()) {
    err = {full, "field must be a finite number"};
    return false;
  }
  const double v = it->get<double>();
  if (!std::isfinite(v)) {
    err = {full, "numeric field must be finite"};
    return false;
  }
  out = v;
  return true;
}

bool parse_role(const json& obj, const std::string& path, SemanticRole& out,
                ValidationError& err) {
  const auto it = obj.find("role");
  if (it == obj.end() || it->is_null()) {
    out = SemanticRole::None;
    return true;
  }
  if (!it->is_string()) {
    err = {path + ".role", "role must be a string"};
    return false;
  }
  const std::string s = it->get<std::string>();
  if (s == "none") {
    out = SemanticRole::None;
  } else if (s == "surface_base") {
    out = SemanticRole::SurfaceBase;
  } else if (s == "surface_elevated") {
    out = SemanticRole::SurfaceElevated;
  } else if (s == "surface_accent") {
    out = SemanticRole::SurfaceAccent;
  } else if (s == "surface_input") {
    out = SemanticRole::SurfaceInput;
  } else {
    err = {path + ".role", "unknown semantic role '" + s + "'"};
    return false;
  }
  return true;
}

bool parse_variant(const json& obj, const std::string& path,
                   SemanticVariant& out, ValidationError& err) {
  const auto it = obj.find("variant");
  if (it == obj.end() || it->is_null()) {
    out = SemanticVariant::None;
    return true;
  }
  if (!it->is_string()) {
    err = {path + ".variant", "variant must be a string"};
    return false;
  }
  const std::string s = it->get<std::string>();
  if (s == "none") {
    out = SemanticVariant::None;
  } else if (s == "heading") {
    out = SemanticVariant::Heading;
  } else if (s == "mono") {
    out = SemanticVariant::Mono;
  } else if (s == "ok") {
    out = SemanticVariant::Ok;
  } else if (s == "trend") {
    out = SemanticVariant::Trend;
  } else if (s == "critical") {
    out = SemanticVariant::Critical;
  } else {
    err = {path + ".variant", "unknown semantic variant '" + s + "'"};
    return false;
  }
  return true;
}

bool parse_node_type(const json& obj, const std::string& path, NodeType& out,
                     ValidationError& err) {
  std::string s;
  if (!read_required_string(obj, "type", path, false, s, err)) {
    return false;
  }
  if (s == "stack") {
    out = NodeType::Stack;
  } else if (s == "tab_view") {
    out = NodeType::TabView;
  } else if (s == "tab_page") {
    out = NodeType::TabPage;
  } else if (s == "telemetry_grid") {
    out = NodeType::TelemetryGrid;
  } else if (s == "telemetry_item") {
    out = NodeType::TelemetryItem;
  } else if (s == "label") {
    out = NodeType::Label;
  } else if (s == "button") {
    out = NodeType::Button;
  } else if (s == "toggle") {
    out = NodeType::Toggle;
  } else if (s == "slider") {
    out = NodeType::Slider;
  } else {
    err = {path + ".type", "unknown node type '" + s + "'"};
    return false;
  }
  return true;
}

bool parse_orientation(const json& obj, const std::string& path,
                       Orientation& out, ValidationError& err) {
  std::string s;
  if (!read_required_string(obj, "orientation", path, false, s, err)) {
    return false;
  }
  if (s == "horizontal") {
    out = Orientation::Horizontal;
  } else if (s == "vertical") {
    out = Orientation::Vertical;
  } else {
    err = {path + ".orientation", "unknown orientation '" + s + "'"};
    return false;
  }
  return true;
}

bool is_leaf_type(NodeType type) noexcept {
  switch (type) {
    case NodeType::TelemetryItem:
    case NodeType::Label:
    case NodeType::Button:
    case NodeType::Toggle:
    case NodeType::Slider:
      return true;
    case NodeType::Stack:
    case NodeType::TabView:
    case NodeType::TabPage:
    case NodeType::TelemetryGrid:
      return false;
  }
  return true;
}

bool parse_node(const json& obj, const std::string& path,
                std::optional<NodeType> parent_type,
                std::unordered_set<std::string>& seen_ids, LayoutNode& out,
                ValidationError& err) {
  if (!obj.is_object()) {
    err = {path, "layout node must be a JSON object"};
    return false;
  }

  if (!read_required_string(obj, "id", path, false, out.id, err)) {
    return false;
  }
  if (!seen_ids.insert(out.id).second) {
    err = {path + ".id", "duplicate node id '" + out.id + "'"};
    return false;
  }

  if (!parse_node_type(obj, path, out.type, err) ||
      !parse_role(obj, path, out.role, err) ||
      !parse_variant(obj, path, out.variant, err) ||
      !read_bool_field(obj, "visible", path, false, true, out.visible, err) ||
      !read_bool_field(obj, "enabled", path, false, true, out.enabled, err) ||
      !read_bool_field(obj, "expand", path, false, false, out.expand, err)) {
    return false;
  }

  /* Enforce strict parent-child pairing constraints. */
  if (out.type == NodeType::TabPage) {
    if (!parent_type.has_value() || *parent_type != NodeType::TabView) {
      err = {path, "tab_page is only allowed as a direct child of tab_view"};
      return false;
    }
  } else if (parent_type.has_value() && *parent_type == NodeType::TabView) {
    err = {path, "tab_view accepts only tab_page children"};
    return false;
  }

  if (out.type == NodeType::TelemetryItem) {
    if (!parent_type.has_value() || *parent_type != NodeType::TelemetryGrid) {
      err = {path,
             "telemetry_item is only allowed as a direct child of telemetry_grid"};
      return false;
    }
  } else if (parent_type.has_value() &&
             *parent_type == NodeType::TelemetryGrid) {
    err = {path, "telemetry_grid accepts only telemetry_item children"};
    return false;
  }

  const auto children_it = obj.find("children");
  if (is_leaf_type(out.type)) {
    if (children_it != obj.end()) {
      err = {path + ".children", "leaf nodes must not contain children"};
      return false;
    }
  }

  switch (out.type) {
    case NodeType::Stack: {
      StackData data;
      if (!parse_orientation(obj, path, data.orientation, err) ||
          !read_u32_field(obj, "gap", path, false, 0, 0, data.gap, err) ||
          !read_u32_field(obj, "padding", path, false, 0, 0, data.padding, err)) {
        return false;
      }
      out.payload = data;
      break;
    }
    case NodeType::TabView: {
      TabViewData data;
      if (!read_required_string(obj, "active_tab_id", path, false,
                                data.active_tab_id, err) ||
          !read_required_string(obj, "action_id", path, false, data.action_id,
                                err)) {
        return false;
      }
      out.payload = std::move(data);
      break;
    }
    case NodeType::TabPage: {
      TabPageData data;
      if (!read_required_string(obj, "title", path, false, data.title, err) ||
          !read_u32_field(obj, "gap", path, false, 0, 0, data.gap, err) ||
          !read_u32_field(obj, "padding", path, false, 0, 0, data.padding, err)) {
        return false;
      }
      out.payload = std::move(data);
      break;
    }
    case NodeType::TelemetryGrid: {
      TelemetryGridData data;
      if (!read_u32_field(obj, "columns", path, true, 1, 1, data.columns, err) ||
          !read_u32_field(obj, "gap", path, false, 0, 0, data.gap, err) ||
          !read_u32_field(obj, "padding", path, false, 0, 0, data.padding, err)) {
        return false;
      }
      out.payload = data;
      break;
    }
    case NodeType::TelemetryItem: {
      TelemetryItemData data;
      if (!read_required_string(obj, "key", path, false, data.key, err) ||
          !read_required_string(obj, "value", path, true, data.value, err) ||
          !read_optional_string(obj, "unit", path, data.unit, err)) {
        return false;
      }
      out.payload = std::move(data);
      break;
    }
    case NodeType::Label: {
      LabelData data;
      if (!read_required_string(obj, "text", path, true, data.text, err)) {
        return false;
      }
      out.payload = std::move(data);
      break;
    }
    case NodeType::Button: {
      ButtonData data;
      if (!read_required_string(obj, "text", path, true, data.text, err) ||
          !read_required_string(obj, "action_id", path, false, data.action_id,
                                err)) {
        return false;
      }
      out.payload = std::move(data);
      break;
    }
    case NodeType::Toggle: {
      ToggleData data;
      if (!read_required_string(obj, "text", path, true, data.text, err) ||
          !read_bool_field(obj, "checked", path, true, false, data.checked,
                           err) ||
          !read_required_string(obj, "action_id", path, false, data.action_id,
                                err)) {
        return false;
      }
      out.payload = std::move(data);
      break;
    }
    case NodeType::Slider: {
      SliderData data;
      if (!read_required_string(obj, "text", path, true, data.text, err) ||
          !read_required_double(obj, "min", path, data.min, err) ||
          !read_required_double(obj, "max", path, data.max, err) ||
          !read_required_double(obj, "step", path, data.step, err) ||
          !read_required_double(obj, "value", path, data.value, err) ||
          !read_optional_string(obj, "unit", path, data.unit, err) ||
          !read_required_string(obj, "action_id", path, false, data.action_id,
                                err)) {
        return false;
      }
      if (!(data.step > 0.0)) {
        err = {path + ".step", "slider step must be > 0.0"};
        return false;
      }
      if (!(data.min < data.max)) {
        err = {path, "slider min must be strictly less than max"};
        return false;
      }
      if (data.value < data.min || data.value > data.max) {
        err = {path + ".value", "slider value must satisfy min <= value <= max"};
        return false;
      }
      out.payload = std::move(data);
      break;
    }
  }

  if (!is_leaf_type(out.type)) {
    if (children_it == obj.end()) {
      if (out.type == NodeType::TabView) {
        err = {path + ".children", "tab_view must contain at least one tab_page"};
        return false;
      }
    } else {
      if (!children_it->is_array()) {
        err = {path + ".children", "children must be a JSON array"};
        return false;
      }
      out.children.reserve(children_it->size());
      for (std::size_t i = 0; i < children_it->size(); ++i) {
        LayoutNode child;
        const std::string child_path =
            path + ".children[" + std::to_string(i) + "]";
        if (!parse_node((*children_it)[i], child_path, out.type, seen_ids,
                        child, err)) {
          return false;
        }
        out.children.push_back(std::move(child));
      }
    }

    if (out.type == NodeType::TabView) {
      if (out.children.empty()) {
        err = {path + ".children", "tab_view must contain at least one tab_page"};
        return false;
      }
      const auto& tv = std::get<TabViewData>(out.payload);
      bool matched = false;
      for (const auto& child : out.children) {
        if (child.id == tv.active_tab_id) {
          matched = true;
          break;
        }
      }
      if (!matched) {
        err = {path + ".active_tab_id",
               "active_tab_id '" + tv.active_tab_id +
                   "' does not match any immediate tab_page child"};
        return false;
      }
    }
  }

  return true;
}

}  // namespace

ParseResult<LayoutIR> parse_layout_ir_json(std::string_view json_text) {
  json doc;
  try {
    doc = json::parse(json_text.begin(), json_text.end());
  } catch (const json::parse_error& ex) {
    return ParseResult<LayoutIR>::failure(
        "$", std::string("JSON parse error: ") + ex.what());
  }

  if (!doc.is_object()) {
    return ParseResult<LayoutIR>::failure("$",
                                          "root document must be a JSON object");
  }

  LayoutIR ir;
  ValidationError err;

  if (!read_required_string(doc, "version", "$", false, ir.version, err)) {
    return ParseResult<LayoutIR>::failure(err.path, err.message);
  }
  if (ir.version != kSchemaVersion) {
    return ParseResult<LayoutIR>::failure(
        "$.version",
        "unsupported layout schema version '" + ir.version + "' (expected '" +
            std::string(kSchemaVersion) + "')");
  }

  const auto win_it = doc.find("window");
  if (win_it == doc.end() || !win_it->is_object()) {
    return ParseResult<LayoutIR>::failure("$.window",
                                          "missing or invalid 'window' object");
  }
  const json& win = *win_it;
  if (!read_required_string(win, "id", "$.window", false, ir.window.id, err) ||
      !read_required_string(win, "title", "$.window", false, ir.window.title,
                            err) ||
      !read_u32_field(win, "default_width", "$.window", true, 1, 0,
                      ir.window.default_width, err) ||
      !read_u32_field(win, "default_height", "$.window", true, 1, 0,
                      ir.window.default_height, err)) {
    return ParseResult<LayoutIR>::failure(err.path, err.message);
  }

  std::unordered_set<std::string> seen_ids;
  seen_ids.insert(ir.window.id);

  const auto root_it = doc.find("root");
  if (root_it == doc.end() || !root_it->is_object()) {
    return ParseResult<LayoutIR>::failure("$.root",
                                          "missing or invalid 'root' node");
  }

  if (!parse_node(*root_it, "$.root", std::nullopt, seen_ids, ir.root, err)) {
    return ParseResult<LayoutIR>::failure(err.path, err.message);
  }

  return ParseResult<LayoutIR>::success(std::move(ir));
}

ParseResult<LayoutIR> load_layout_ir_file(
    const std::filesystem::path& file_path) {
  std::ifstream input(file_path, std::ios::in | std::ios::binary);
  if (!input.is_open()) {
    return ParseResult<LayoutIR>::failure(file_path.string(),
                                          "unable to open layout IR file");
  }
  std::ostringstream buffer;
  buffer << input.rdbuf();
  return parse_layout_ir_json(buffer.str());
}

}  // namespace ui
