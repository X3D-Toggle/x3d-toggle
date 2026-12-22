#pragma once

#include "abi_bridge.hpp"
#include "event_bus.hpp"
#include "layout_ir.hpp"
#include "theme_tokens.hpp"
#include "ui_plugin_abi.h"

#include <string_view>

namespace ui {

class UiFacade {
 public:
  virtual ~UiFacade() = default;

  [[nodiscard]] virtual ui_abi_status_t apply_theme(
      const ThemeTokens& tokens) = 0;
  [[nodiscard]] virtual ui_abi_status_t mount_layout(
      const LayoutIR& layout) = 0;
  [[nodiscard]] virtual ui_abi_status_t patch_node(std::string_view node_id,
                                                   const PatchOp& op) = 0;
  [[nodiscard]] virtual EventBus& events() noexcept = 0;
  [[nodiscard]] virtual ui_abi_status_t run() = 0;
  [[nodiscard]] virtual ui_abi_status_t quit() = 0;
};

}  // namespace ui
