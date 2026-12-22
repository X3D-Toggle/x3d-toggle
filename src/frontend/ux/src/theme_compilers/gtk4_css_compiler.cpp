#include "gtk4_css_compiler.hpp"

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

}  // namespace

std::string compile_gtk4_css(const ui_abi_theme_tokens_t& tokens) {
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

  std::ostringstream css;

  /* 15 semantic color token definitions */
  css << "@define-color surface_base " << surface_base << ";\n";
  css << "@define-color surface_elevated " << surface_elevated << ";\n";
  css << "@define-color surface_accent " << surface_accent << ";\n";
  css << "@define-color surface_input " << surface_input << ";\n";
  css << "@define-color text_primary " << text_primary << ";\n";
  css << "@define-color text_muted " << text_muted << ";\n";
  css << "@define-color text_disabled " << text_disabled << ";\n";
  css << "@define-color border_subtle " << border_subtle << ";\n";
  css << "@define-color border_focus " << border_focus << ";\n";
  css << "@define-color control_track " << control_track << ";\n";
  css << "@define-color control_thumb " << control_thumb << ";\n";
  css << "@define-color control_active " << control_active << ";\n";
  css << "@define-color status_ok " << status_ok << ";\n";
  css << "@define-color status_critical " << status_critical << ";\n";
  css << "@define-color data_trend " << data_trend << ";\n\n";

  /* Base window and disabled typography */
  css << "window.ui-root {\n"
      << "  background-color: @surface_base;\n"
      << "  color: @text_primary;\n"
      << "  font-family: " << font_family << ";\n"
      << "  font-size: " << size_body << "px;\n"
      << "}\n\n";

  css << ".ui-root :disabled {\n"
      << "  color: @text_disabled;\n"
      << "}\n\n";

  /* Scoped semantic role classes */
  css << ".role-surface-base {\n"
      << "  background-color: @surface_base;\n"
      << "  color: @text_primary;\n"
      << "}\n\n";

  css << ".role-surface-elevated {\n"
      << "  background-color: @surface_elevated;\n"
      << "  color: @text_primary;\n"
      << "  border: " << border_w << "px solid @border_subtle;\n"
      << "  border-radius: " << radius_md << "px;\n"
      << "}\n\n";

  css << ".role-surface-accent {\n"
      << "  background-color: @surface_accent;\n"
      << "  color: @surface_base;\n"
      << "  border: " << border_w << "px solid @border_focus;\n"
      << "  border-radius: " << radius_sm << "px;\n"
      << "}\n\n";

  css << ".role-surface-input {\n"
      << "  background-color: @surface_input;\n"
      << "  color: @text_primary;\n"
      << "  border: " << border_w << "px solid @border_subtle;\n"
      << "  border-radius: " << radius_sm << "px;\n"
      << "}\n\n";

  /* Scoped semantic variant classes */
  css << ".variant-heading {\n"
      << "  font-family: " << font_family << ";\n"
      << "  font-size: " << size_heading << "px;\n"
      << "  font-weight: 700;\n"
      << "  color: @surface_accent;\n"
      << "}\n\n";

  css << ".variant-mono {\n"
      << "  font-family: " << font_mono_family << ";\n"
      << "  font-size: " << size_mono << "px;\n"
      << "}\n\n";

  css << ".variant-ok {\n"
      << "  color: @status_ok;\n"
      << "  font-weight: 700;\n"
      << "}\n\n";

  css << ".variant-trend {\n"
      << "  color: @data_trend;\n"
      << "  font-weight: 600;\n"
      << "}\n\n";

  css << ".variant-critical {\n"
      << "  color: @status_critical;\n"
      << "  border-color: @status_critical;\n"
      << "  font-weight: 700;\n"
      << "}\n\n";

  /* Native GTK4 controls */
  css << ".ui-root button {\n"
      << "  min-height: " << control_h << "px;\n"
      << "  padding: " << spacing_unit << "px " << (spacing_unit * 3U)
      << "px;\n"
      << "  background-color: @surface_input;\n"
      << "  color: @text_primary;\n"
      << "  border: " << border_w << "px solid @border_subtle;\n"
      << "  border-radius: " << radius_sm << "px;\n"
      << "  font-family: " << font_family << ";\n"
      << "  font-size: " << size_body << "px;\n"
      << "}\n\n";

  css << ".ui-root button:hover,\n"
      << ".ui-root button:focus {\n"
      << "  border-color: @border_focus;\n"
      << "}\n\n";

  css << ".ui-root button.role-surface-accent {\n"
      << "  background-color: @surface_accent;\n"
      << "  color: @surface_base;\n"
      << "  border-color: @border_focus;\n"
      << "}\n\n";

  css << ".ui-root button.variant-critical {\n"
      << "  border-color: @status_critical;\n"
      << "  color: @status_critical;\n"
      << "}\n\n";

  css << ".ui-root switch {\n"
      << "  min-width: " << toggle_w << "px;\n"
      << "  min-height: " << toggle_h << "px;\n"
      << "  background-color: @control_track;\n"
      << "  border: " << border_w << "px solid @border_subtle;\n"
      << "  border-radius: " << radius_md << "px;\n"
      << "}\n\n";

  css << ".ui-root switch:checked {\n"
      << "  background-color: @control_active;\n"
      << "  border-color: @border_focus;\n"
      << "}\n\n";

  css << ".ui-root switch slider {\n"
      << "  background-color: @control_thumb;\n"
      << "  border-radius: " << radius_sm << "px;\n"
      << "}\n\n";

  css << ".ui-root scale trough {\n"
      << "  min-height: " << slider_track << "px;\n"
      << "  background-color: @control_track;\n"
      << "  border-radius: " << radius_sm << "px;\n"
      << "}\n\n";

  css << ".ui-root scale highlight {\n"
      << "  background-color: @control_active;\n"
      << "  border-radius: " << radius_sm << "px;\n"
      << "}\n\n";

  css << ".ui-root scale slider {\n"
      << "  min-width: " << slider_thumb << "px;\n"
      << "  min-height: " << slider_thumb << "px;\n"
      << "  background-color: @control_thumb;\n"
      << "  border: " << border_w << "px solid @border_focus;\n"
      << "  border-radius: " << radius_md << "px;\n"
      << "}\n\n";

  css << ".ui-root notebook > header {\n"
      << "  background-color: @surface_elevated;\n"
      << "  border-bottom: " << border_w << "px solid @border_subtle;\n"
      << "}\n\n";

  css << ".ui-root notebook > header tab {\n"
      << "  min-height: " << control_h << "px;\n"
      << "  padding: " << spacing_unit << "px " << (spacing_unit * 3U)
      << "px;\n"
      << "  color: @text_muted;\n"
      << "  border-bottom: " << tab_ind << "px solid transparent;\n"
      << "}\n\n";

  css << ".ui-root notebook > header tab:checked {\n"
      << "  color: @text_primary;\n"
      << "  border-bottom: " << tab_ind << "px solid @border_focus;\n"
      << "}\n\n";

  css << ".ui-root .telemetry-key {\n"
      << "  min-height: " << row_min_h << "px;\n"
      << "  color: @text_muted;\n"
      << "  font-family: " << font_family << ";\n"
      << "  font-size: " << size_body << "px;\n"
      << "}\n\n";

  css << ".ui-root .telemetry-value {\n"
      << "  min-height: " << row_min_h << "px;\n"
      << "  color: @text_primary;\n"
      << "  font-family: " << font_mono_family << ";\n"
      << "  font-size: " << size_mono << "px;\n"
      << "}\n";

  return css.str();
}

}  // namespace ui::theme_compilers
