#include "qt6_theme_compiler.hpp"

#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace ui::theme_compilers {

namespace {

std::string_view require_str(const char* ptr, const char* name) {
  if (!ptr || ptr[0] == '\0') {
    throw std::invalid_argument(std::string("missing theme token: ") + name);
  }
  return std::string_view(ptr);
}

uint32_t require_pos(uint32_t val, const char* name) {
  if (val == 0U) {
    throw std::invalid_argument(std::string("non-positive theme metric: ") +
                                name);
  }
  return val;
}

uint32_t parse_hex_byte(std::string_view s, std::size_t offset) {
  auto nibble = [](char ch) -> uint32_t {
    if (ch >= '0' && ch <= '9') {
      return static_cast<uint32_t>(ch - '0');
    }
    if (ch >= 'a' && ch <= 'f') {
      return static_cast<uint32_t>(10 + (ch - 'a'));
    }
    if (ch >= 'A' && ch <= 'F') {
      return static_cast<uint32_t>(10 + (ch - 'A'));
    }
    throw std::invalid_argument("invalid hex digit in color token");
  };
  return (nibble(s[offset]) << 4U) | nibble(s[offset + 1U]);
}

/* Converts #RRGGBB -> #RRGGBB and #RRGGBBAA -> rgba(r, g, b, a) for Qt6 QSS. */
std::string to_qss_color(std::string_view hex) {
  if (hex.size() == 7U && hex[0] == '#') {
    return std::string(hex);
  }
  if (hex.size() == 9U && hex[0] == '#') {
    const uint32_t r = parse_hex_byte(hex, 1U);
    const uint32_t g = parse_hex_byte(hex, 3U);
    const uint32_t b = parse_hex_byte(hex, 5U);
    const uint32_t a = parse_hex_byte(hex, 7U);
    std::ostringstream oss;
    oss << "rgba(" << r << ", " << g << ", " << b << ", " << a << ")";
    return oss.str();
  }
  throw std::invalid_argument(std::string("invalid hex color token: ") +
                              std::string(hex));
}

/* Converts #RRGGBB -> #RRGGBB and #RRGGBBAA -> #AARRGGBB for Qt QColor/QML. */
std::string to_qt_hex(std::string_view hex) {
  if (hex.size() == 7U && hex[0] == '#') {
    return std::string(hex);
  }
  if (hex.size() == 9U && hex[0] == '#') {
    std::string out;
    out.reserve(9U);
    out.push_back('#');
    out.append(hex.substr(7U, 2U));
    out.append(hex.substr(1U, 6U));
    return out;
  }
  throw std::invalid_argument(std::string("invalid hex color token: ") +
                              std::string(hex));
}

std::string escape_qml_string(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (char ch : s) {
    if (ch == '\\' || ch == '"') {
      out.push_back('\\');
    }
    out.push_back(ch);
  }
  return out;
}

}  // namespace

Qt6ThemeSpec compile_qt6_theme(const ui_abi_theme_tokens_t& tokens) {
  const auto surface_base = require_str(tokens.surface_base, "surface_base");
  const auto surface_elevated =
      require_str(tokens.surface_elevated, "surface_elevated");
  const auto surface_accent =
      require_str(tokens.surface_accent, "surface_accent");
  const auto surface_input = require_str(tokens.surface_input, "surface_input");
  const auto text_primary = require_str(tokens.text_primary, "text_primary");
  const auto text_muted = require_str(tokens.text_muted, "text_muted");
  const auto text_disabled = require_str(tokens.text_disabled, "text_disabled");
  const auto border_subtle = require_str(tokens.border_subtle, "border_subtle");
  const auto border_focus = require_str(tokens.border_focus, "border_focus");
  const auto control_track = require_str(tokens.control_track, "control_track");
  const auto control_thumb = require_str(tokens.control_thumb, "control_thumb");
  const auto control_active =
      require_str(tokens.control_active, "control_active");
  const auto status_ok = require_str(tokens.status_ok, "status_ok");
  const auto status_critical =
      require_str(tokens.status_critical, "status_critical");
  const auto data_trend = require_str(tokens.data_trend, "data_trend");

  const auto font_family = require_str(tokens.font_family, "font_family");
  const auto font_mono_family =
      require_str(tokens.font_mono_family, "font_mono_family");
  const uint32_t size_body = require_pos(tokens.size_body_px, "size_body_px");
  const uint32_t size_heading =
      require_pos(tokens.size_heading_px, "size_heading_px");
  const uint32_t size_mono = require_pos(tokens.size_mono_px, "size_mono_px");

  const uint32_t radius_sm = require_pos(tokens.radius_sm_px, "radius_sm_px");
  const uint32_t radius_md = require_pos(tokens.radius_md_px, "radius_md_px");
  const uint32_t spacing_unit =
      require_pos(tokens.spacing_unit_px, "spacing_unit_px");
  const uint32_t border_w =
      require_pos(tokens.border_width_px, "border_width_px");
  const uint32_t control_h =
      require_pos(tokens.control_height_px, "control_height_px");
  const uint32_t toggle_w =
      require_pos(tokens.toggle_width_px, "toggle_width_px");
  const uint32_t toggle_h =
      require_pos(tokens.toggle_height_px, "toggle_height_px");
  const uint32_t slider_track =
      require_pos(tokens.slider_track_px, "slider_track_px");
  const uint32_t slider_thumb =
      require_pos(tokens.slider_thumb_px, "slider_thumb_px");
  const uint32_t tab_ind =
      require_pos(tokens.tab_indicator_px, "tab_indicator_px");
  const uint32_t row_min_h =
      require_pos(tokens.grid_row_min_height_px, "grid_row_min_height_px");

  const std::string c_surface_base = to_qss_color(surface_base);
  const std::string c_surface_elevated = to_qss_color(surface_elevated);
  const std::string c_surface_accent = to_qss_color(surface_accent);
  const std::string c_surface_input = to_qss_color(surface_input);
  const std::string c_text_primary = to_qss_color(text_primary);
  const std::string c_text_muted = to_qss_color(text_muted);
  const std::string c_text_disabled = to_qss_color(text_disabled);
  const std::string c_border_subtle = to_qss_color(border_subtle);
  const std::string c_border_focus = to_qss_color(border_focus);
  const std::string c_control_track = to_qss_color(control_track);
  const std::string c_control_thumb = to_qss_color(control_thumb);
  const std::string c_control_active = to_qss_color(control_active);
  const std::string c_status_ok = to_qss_color(status_ok);
  const std::string c_status_critical = to_qss_color(status_critical);
  const std::string c_data_trend = to_qss_color(data_trend);

  Qt6ThemeSpec spec;

  /* Explicit Qt6 Widgets QPalette hex map */
  spec.palette["Window"] = to_qt_hex(surface_base);
  spec.palette["WindowText"] = to_qt_hex(text_primary);
  spec.palette["Base"] = to_qt_hex(surface_input);
  spec.palette["AlternateBase"] = to_qt_hex(surface_elevated);
  spec.palette["Button"] = to_qt_hex(surface_elevated);
  spec.palette["ButtonText"] = to_qt_hex(text_primary);
  spec.palette["Highlight"] = to_qt_hex(control_active);
  spec.palette["HighlightedText"] = to_qt_hex(surface_base);
  spec.palette["Disabled::WindowText"] = to_qt_hex(text_disabled);

  /* Scoped QSS keyed exclusively on dynamic properties */
  const int32_t slider_handle_margin =
      -static_cast<int32_t>((slider_thumb > slider_track)
                                ? ((slider_thumb - slider_track) / 2U)
                                : 0U);

  std::ostringstream qss;
  qss << "[role=\"surface_base\"] {\n"
      << "  background-color: " << c_surface_base << ";\n"
      << "  color: " << c_text_primary << ";\n"
      << "  font-family: " << font_family << ";\n"
      << "  font-size: " << size_body << "px;\n"
      << "}\n\n";

  qss << "[role=\"surface_elevated\"] {\n"
      << "  background-color: " << c_surface_elevated << ";\n"
      << "  color: " << c_text_primary << ";\n"
      << "  border: " << border_w << "px solid " << c_border_subtle << ";\n"
      << "  border-radius: " << radius_md << "px;\n"
      << "}\n\n";

  qss << "[role=\"surface_accent\"] {\n"
      << "  background-color: " << c_surface_accent << ";\n"
      << "  color: " << c_surface_base << ";\n"
      << "  border: " << border_w << "px solid " << c_border_focus << ";\n"
      << "  border-radius: " << radius_sm << "px;\n"
      << "}\n\n";

  qss << "[role=\"surface_input\"] {\n"
      << "  background-color: " << c_surface_input << ";\n"
      << "  color: " << c_text_primary << ";\n"
      << "  border: " << border_w << "px solid " << c_border_subtle << ";\n"
      << "  border-radius: " << radius_sm << "px;\n"
      << "}\n\n";

  qss << "[variant=\"heading\"] {\n"
      << "  font-family: " << font_family << ";\n"
      << "  font-size: " << size_heading << "px;\n"
      << "  font-weight: 700;\n"
      << "  color: " << c_surface_accent << ";\n"
      << "}\n\n";

  qss << "[variant=\"mono\"] {\n"
      << "  font-family: " << font_mono_family << ";\n"
      << "  font-size: " << size_mono << "px;\n"
      << "}\n\n";

  qss << "[variant=\"ok\"] {\n"
      << "  color: " << c_status_ok << ";\n"
      << "  font-weight: 700;\n"
      << "}\n\n";

  qss << "[variant=\"trend\"] {\n"
      << "  color: " << c_data_trend << ";\n"
      << "  font-weight: 600;\n"
      << "}\n\n";

  qss << "[variant=\"critical\"] {\n"
      << "  color: " << c_status_critical << ";\n"
      << "  border-color: " << c_status_critical << ";\n"
      << "  font-weight: 700;\n"
      << "}\n\n";

  qss << "QTabWidget[control=\"tab_view\"]::pane {\n"
      << "  border: " << border_w << "px solid " << c_border_subtle << ";\n"
      << "  border-radius: " << radius_md << "px;\n"
      << "  background-color: " << c_surface_base << ";\n"
      << "}\n\n";

  qss << "QTabWidget[control=\"tab_view\"] > QTabBar::tab {\n"
      << "  min-height: " << control_h << "px;\n"
      << "  padding: " << spacing_unit << "px " << (spacing_unit * 3U)
      << "px;\n"
      << "  background-color: " << c_surface_elevated << ";\n"
      << "  color: " << c_text_muted << ";\n"
      << "  border-bottom: " << tab_ind << "px solid transparent;\n"
      << "  font-family: " << font_family << ";\n"
      << "  font-size: " << size_body << "px;\n"
      << "}\n\n";

  qss << "QTabWidget[control=\"tab_view\"] > QTabBar::tab:selected {\n"
      << "  color: " << c_text_primary << ";\n"
      << "  border-bottom: " << tab_ind << "px solid " << c_border_focus
      << ";\n"
      << "}\n\n";

  qss << "QPushButton[control=\"button\"] {\n"
      << "  min-height: " << control_h << "px;\n"
      << "  padding: " << spacing_unit << "px " << (spacing_unit * 3U)
      << "px;\n"
      << "  background-color: " << c_surface_input << ";\n"
      << "  color: " << c_text_primary << ";\n"
      << "  border: " << border_w << "px solid " << c_border_subtle << ";\n"
      << "  border-radius: " << radius_sm << "px;\n"
      << "  font-family: " << font_family << ";\n"
      << "  font-size: " << size_body << "px;\n"
      << "}\n\n";

  qss << "QPushButton[control=\"button\"]:hover,\n"
      << "QPushButton[control=\"button\"]:focus {\n"
      << "  border-color: " << c_border_focus << ";\n"
      << "}\n\n";

  qss << "QPushButton[control=\"button\"]:disabled {\n"
      << "  color: " << c_text_disabled << ";\n"
      << "}\n\n";

  qss << "QPushButton[control=\"button\"][role=\"surface_accent\"] {\n"
      << "  background-color: " << c_surface_accent << ";\n"
      << "  color: " << c_surface_base << ";\n"
      << "  border-color: " << c_border_focus << ";\n"
      << "}\n\n";

  qss << "QPushButton[control=\"button\"][variant=\"critical\"] {\n"
      << "  color: " << c_status_critical << ";\n"
      << "  border-color: " << c_status_critical << ";\n"
      << "}\n\n";

  qss << "QCheckBox[control=\"toggle\"] {\n"
      << "  spacing: " << (spacing_unit * 2U) << "px;\n"
      << "  color: " << c_text_primary << ";\n"
      << "  font-family: " << font_family << ";\n"
      << "  font-size: " << size_body << "px;\n"
      << "}\n\n";

  qss << "QCheckBox[control=\"toggle\"]:disabled {\n"
      << "  color: " << c_text_disabled << ";\n"
      << "}\n\n";

  qss << "QCheckBox[control=\"toggle\"]::indicator {\n"
      << "  width: " << toggle_w << "px;\n"
      << "  height: " << toggle_h << "px;\n"
      << "  background-color: " << c_control_track << ";\n"
      << "  border: " << border_w << "px solid " << c_border_subtle << ";\n"
      << "  border-radius: " << radius_md << "px;\n"
      << "}\n\n";

  qss << "QCheckBox[control=\"toggle\"]::indicator:checked {\n"
      << "  background-color: " << c_control_active << ";\n"
      << "  border-color: " << c_border_focus << ";\n"
      << "}\n\n";

  qss << "QSlider[control=\"slider\"]::groove:horizontal {\n"
      << "  height: " << slider_track << "px;\n"
      << "  background-color: " << c_control_track << ";\n"
      << "  border-radius: " << radius_sm << "px;\n"
      << "}\n\n";

  qss << "QSlider[control=\"slider\"]::sub-page:horizontal {\n"
      << "  background-color: " << c_control_active << ";\n"
      << "  border-radius: " << radius_sm << "px;\n"
      << "}\n\n";

  qss << "QSlider[control=\"slider\"]::handle:horizontal {\n"
      << "  width: " << slider_thumb << "px;\n"
      << "  height: " << slider_thumb << "px;\n"
      << "  margin: " << slider_handle_margin << "px 0;\n"
      << "  background-color: " << c_control_thumb << ";\n"
      << "  border: " << border_w << "px solid " << c_border_focus << ";\n"
      << "  border-radius: " << radius_md << "px;\n"
      << "}\n\n";

  qss << "QLabel[control=\"telemetry_key\"] {\n"
      << "  min-height: " << row_min_h << "px;\n"
      << "  color: " << c_text_muted << ";\n"
      << "  font-family: " << font_family << ";\n"
      << "  font-size: " << size_body << "px;\n"
      << "}\n\n";

  qss << "QLabel[control=\"telemetry_value\"] {\n"
      << "  min-height: " << row_min_h << "px;\n"
      << "  color: " << c_text_primary << ";\n"
      << "  font-family: " << font_mono_family << ";\n"
      << "  font-size: " << size_mono << "px;\n"
      << "}\n";

  spec.qss = qss.str();

  /* Self-contained Qt6 Quick/QML Theme singleton */
  std::ostringstream qml;
  qml << "pragma Singleton\n"
      << "import QtQuick\n\n"
      << "QtObject {\n"
      << "  readonly property color surfaceBase: \"" << to_qt_hex(surface_base)
      << "\"\n"
      << "  readonly property color surfaceElevated: \""
      << to_qt_hex(surface_elevated) << "\"\n"
      << "  readonly property color surfaceAccent: \""
      << to_qt_hex(surface_accent) << "\"\n"
      << "  readonly property color surfaceInput: \""
      << to_qt_hex(surface_input) << "\"\n"
      << "  readonly property color textPrimary: \"" << to_qt_hex(text_primary)
      << "\"\n"
      << "  readonly property color textMuted: \"" << to_qt_hex(text_muted)
      << "\"\n"
      << "  readonly property color textDisabled: \""
      << to_qt_hex(text_disabled) << "\"\n"
      << "  readonly property color borderSubtle: \""
      << to_qt_hex(border_subtle) << "\"\n"
      << "  readonly property color borderFocus: \"" << to_qt_hex(border_focus)
      << "\"\n"
      << "  readonly property color controlTrack: \""
      << to_qt_hex(control_track) << "\"\n"
      << "  readonly property color controlThumb: \""
      << to_qt_hex(control_thumb) << "\"\n"
      << "  readonly property color controlActive: \""
      << to_qt_hex(control_active) << "\"\n"
      << "  readonly property color statusOk: \"" << to_qt_hex(status_ok)
      << "\"\n"
      << "  readonly property color statusCritical: \""
      << to_qt_hex(status_critical) << "\"\n"
      << "  readonly property color dataTrend: \"" << to_qt_hex(data_trend)
      << "\"\n\n"
      << "  readonly property string fontFamily: \""
      << escape_qml_string(font_family) << "\"\n"
      << "  readonly property string fontMonoFamily: \""
      << escape_qml_string(font_mono_family) << "\"\n"
      << "  readonly property int sizeBodyPx: " << size_body << "\n"
      << "  readonly property int sizeHeadingPx: " << size_heading << "\n"
      << "  readonly property int sizeMonoPx: " << size_mono << "\n\n"
      << "  readonly property int radiusSmPx: " << radius_sm << "\n"
      << "  readonly property int radiusMdPx: " << radius_md << "\n"
      << "  readonly property int spacingUnitPx: " << spacing_unit << "\n"
      << "  readonly property int borderWidthPx: " << border_w << "\n"
      << "  readonly property int controlHeightPx: " << control_h << "\n"
      << "  readonly property int toggleWidthPx: " << toggle_w << "\n"
      << "  readonly property int toggleHeightPx: " << toggle_h << "\n"
      << "  readonly property int sliderTrackPx: " << slider_track << "\n"
      << "  readonly property int sliderThumbPx: " << slider_thumb << "\n"
      << "  readonly property int tabIndicatorPx: " << tab_ind << "\n"
      << "  readonly property int gridRowMinHeightPx: " << row_min_h << "\n"
      << "}\n";

  spec.qml_singleton = qml.str();
  return spec;
}

}  // namespace ui::theme_compilers
