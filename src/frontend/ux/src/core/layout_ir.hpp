#pragma once

#include "theme_tokens.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace ui {

enum class SemanticRole : uint8_t {
  None = 0,
  SurfaceBase,
  SurfaceElevated,
  SurfaceAccent,
  SurfaceInput
};

enum class SemanticVariant : uint8_t {
  None = 0,
  Heading,
  Mono,
  Ok,
  Trend,
  Critical
};

enum class Orientation : uint8_t {
  Horizontal = 0,
  Vertical
};

enum class NodeType : uint8_t {
  Stack = 0,
  TabView,
  TabPage,
  TelemetryGrid,
  TelemetryItem,
  Label,
  Button,
  Toggle,
  Slider
};

struct StackData {
  Orientation orientation = Orientation::Vertical;
  uint32_t gap = 0;
  uint32_t padding = 0;
};

struct TabViewData {
  std::string active_tab_id;
  std::string action_id;
};

struct TabPageData {
  std::string title;
  uint32_t gap = 0;
  uint32_t padding = 0;
};

struct TelemetryGridData {
  uint32_t columns = 1;
  uint32_t gap = 0;
  uint32_t padding = 0;
};

struct TelemetryItemData {
  std::string key;
  std::string value;
  std::optional<std::string> unit;
};

struct LabelData {
  std::string text;
};

struct ButtonData {
  std::string text;
  std::string action_id;
};

struct ToggleData {
  std::string text;
  bool checked = false;
  std::string action_id;
};

struct SliderData {
  std::string text;
  double min = 0.0;
  double max = 1.0;
  double step = 1.0;
  double value = 0.0;
  std::optional<std::string> unit;
  std::string action_id;
};

using NodePayload = std::variant<StackData, TabViewData, TabPageData,
                                 TelemetryGridData, TelemetryItemData,
                                 LabelData, ButtonData, ToggleData, SliderData>;

struct LayoutNode {
  std::string id;
  NodeType type = NodeType::Stack;
  SemanticRole role = SemanticRole::None;
  SemanticVariant variant = SemanticVariant::None;
  bool visible = true;
  bool enabled = true;
  bool expand = false;
  NodePayload payload;
  std::vector<LayoutNode> children;
};

struct WindowSpec {
  std::string id;
  std::string title;
  uint32_t default_width = 0;
  uint32_t default_height = 0;
};

struct LayoutIR {
  std::string version;
  WindowSpec window;
  LayoutNode root;
};

[[nodiscard]] ParseResult<LayoutIR> parse_layout_ir_json(
    std::string_view json_text);

[[nodiscard]] ParseResult<LayoutIR> load_layout_ir_file(
    const std::filesystem::path& file_path);

}  // namespace ui
