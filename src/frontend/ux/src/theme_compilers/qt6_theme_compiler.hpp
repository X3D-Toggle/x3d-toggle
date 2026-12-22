#pragma once

#include "ui_plugin_abi.h"

#include <string>
#include <unordered_map>

namespace ui::theme_compilers {

struct Qt6ThemeSpec {
  std::unordered_map<std::string, std::string> palette;
  std::string qss;
  std::string qml_singleton;
};

[[nodiscard]] Qt6ThemeSpec compile_qt6_theme(
    const ui_abi_theme_tokens_t& tokens);

}  // namespace ui::theme_compilers
