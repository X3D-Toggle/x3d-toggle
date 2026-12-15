#pragma once

#include "event_bus.hpp"
#include "layout_ir.hpp"
#include "theme_tokens.hpp"
#include "ui_plugin_abi.h"

#include <deque>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace ui {

enum class PatchKind : uint8_t {
  Text = 0,
  Title,
  Visible,
  Enabled,
  Variant,
  Role,
  Checked,
  ValueStr,
  ValueDouble,
  Unit,
  ActiveTab
};

using PatchValue =
    std::variant<std::string, bool, double, SemanticVariant, SemanticRole>;

struct PatchOp {
  PatchKind kind = PatchKind::Text;
  PatchValue value;

  static PatchOp text(std::string v) {
    return PatchOp{PatchKind::Text, std::move(v)};
  }
  static PatchOp title(std::string v) {
    return PatchOp{PatchKind::Title, std::move(v)};
  }
  static PatchOp visible(bool v) { return PatchOp{PatchKind::Visible, v}; }
  static PatchOp enabled(bool v) { return PatchOp{PatchKind::Enabled, v}; }
  static PatchOp variant(SemanticVariant v) {
    return PatchOp{PatchKind::Variant, v};
  }
  static PatchOp role(SemanticRole v) { return PatchOp{PatchKind::Role, v}; }
  static PatchOp checked(bool v) { return PatchOp{PatchKind::Checked, v}; }
  static PatchOp value_str(std::string v) {
    return PatchOp{PatchKind::ValueStr, std::move(v)};
  }
  static PatchOp value_double(double v) {
    return PatchOp{PatchKind::ValueDouble, v};
  }
  static PatchOp unit(std::string v) {
    return PatchOp{PatchKind::Unit, std::move(v)};
  }
  static PatchOp active_tab(std::string v) {
    return PatchOp{PatchKind::ActiveTab, std::move(v)};
  }
};

[[nodiscard]] ui_abi_role_t to_abi_role(SemanticRole role) noexcept;
[[nodiscard]] SemanticRole from_abi_role(ui_abi_role_t role) noexcept;
[[nodiscard]] ui_abi_variant_t to_abi_variant(SemanticVariant variant) noexcept;
[[nodiscard]] SemanticVariant from_abi_variant(
    ui_abi_variant_t variant) noexcept;
[[nodiscard]] ui_abi_orientation_t to_abi_orientation(
    Orientation orientation) noexcept;
[[nodiscard]] Orientation from_abi_orientation(
    ui_abi_orientation_t orientation) noexcept;
[[nodiscard]] ui_abi_node_type_t to_abi_node_type(NodeType type) noexcept;
[[nodiscard]] NodeType from_abi_node_type(ui_abi_node_type_t type) noexcept;

class AbiThemeView {
 public:
  explicit AbiThemeView(ThemeTokens tokens);
  AbiThemeView(AbiThemeView&&) noexcept = default;
  AbiThemeView& operator=(AbiThemeView&&) noexcept = default;
  AbiThemeView(const AbiThemeView&) = delete;
  AbiThemeView& operator=(const AbiThemeView&) = delete;

  [[nodiscard]] const ui_abi_theme_tokens_t& abi() const noexcept {
    return abi_;
  }
  [[nodiscard]] const ui_abi_theme_tokens_t* data() const noexcept {
    return &abi_;
  }

 private:
  std::unique_ptr<ThemeTokens> owned_;
  ui_abi_theme_tokens_t abi_{};
};

class AbiLayoutView {
 public:
  explicit AbiLayoutView(const LayoutIR& layout);
  AbiLayoutView(AbiLayoutView&&) noexcept = default;
  AbiLayoutView& operator=(AbiLayoutView&&) noexcept = default;
  AbiLayoutView(const AbiLayoutView&) = delete;
  AbiLayoutView& operator=(const AbiLayoutView&) = delete;

  [[nodiscard]] const ui_abi_layout_t& abi() const noexcept { return abi_; }
  [[nodiscard]] const ui_abi_layout_t* data() const noexcept { return &abi_; }

 private:
  struct Storage {
    std::deque<std::string> strings;
    std::vector<ui_abi_node_t> nodes;

    const char* intern(const std::string& s) {
      strings.push_back(s);
      return strings.back().c_str();
    }
  };

  void flatten_node(const LayoutNode& node, int32_t parent_index);

  std::unique_ptr<Storage> storage_;
  ui_abi_layout_t abi_{};
};

class AbiPatchOpView {
 public:
  explicit AbiPatchOpView(const PatchOp& op);
  AbiPatchOpView(AbiPatchOpView&&) noexcept = default;
  AbiPatchOpView& operator=(AbiPatchOpView&&) noexcept = default;
  AbiPatchOpView(const AbiPatchOpView&) = delete;
  AbiPatchOpView& operator=(const AbiPatchOpView&) = delete;

  [[nodiscard]] const ui_abi_patch_op_t& abi() const noexcept { return abi_; }
  [[nodiscard]] const ui_abi_patch_op_t* data() const noexcept { return &abi_; }

 private:
  std::unique_ptr<std::string> owned_str_;
  ui_abi_patch_op_t abi_{};
};

class AbiEventView {
 public:
  explicit AbiEventView(const UiEvent& event);
  AbiEventView(AbiEventView&&) noexcept = default;
  AbiEventView& operator=(AbiEventView&&) noexcept = default;
  AbiEventView(const AbiEventView&) = delete;
  AbiEventView& operator=(const AbiEventView&) = delete;

  [[nodiscard]] const ui_abi_event_t& abi() const noexcept { return abi_; }
  [[nodiscard]] const ui_abi_event_t* data() const noexcept { return &abi_; }

 private:
  struct Storage {
    std::string node_id;
    std::string action_id;
    std::string str_payload;
  };
  std::unique_ptr<Storage> storage_;
  ui_abi_event_t abi_{};
};

[[nodiscard]] UiEvent from_abi_event(const ui_abi_event_t& event);

[[nodiscard]] ParseResult<LayoutIR> reconstruct_layout_from_abi(
    const ui_abi_layout_t& layout);

}  // namespace ui
