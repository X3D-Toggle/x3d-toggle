#pragma once

#include "ui_plugin_abi.h"

#include <string>

namespace ui::theme_compilers {

[[nodiscard]] std::string compile_gtk4_css(
    const ui_abi_theme_tokens_t& tokens);

}  // namespace ui::theme_compilers
