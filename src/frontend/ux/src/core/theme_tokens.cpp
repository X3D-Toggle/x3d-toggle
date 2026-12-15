#include "theme_tokens.hpp"

#include "core/json_lite.hpp"

#include <cctype>
#include <fstream>
#include <limits>
#include <sstream>

namespace ui {

namespace {

using json = ui::JsonValue;

bool is_hex_digit(char ch) noexcept {
  return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') ||
         (ch >= 'A' && ch <= 'F');
}

bool read_required_hex(const json& obj, const char* key,
                       const std::string& prefix, std::string& out,
                       ValidationError& err) {
  const std::string full_path = prefix + "." + key;
  const auto it = obj.find(key);
  if (it == obj.end()) {
    err = {full_path, "missing required color token"};
    return false;
  }
  if (!it->is_string()) {
    err = {full_path, "color token must be a string"};
    return false;
  }
  const std::string val = it->get<std::string>();
  if (!is_valid_hex_color(val)) {
    err = {full_path,
           "malformed hex color '" + val + "' (expected #RRGGBB or #RRGGBBAA)"};
    return false;
  }
  out = val;
  return true;
}

bool read_required_nonempty_string(const json& obj, const char* key,
                                   const std::string& prefix, std::string& out,
                                   ValidationError& err) {
  const std::string full_path = prefix.empty() ? std::string(key)
                                               : (prefix + "." + key);
  const auto it = obj.find(key);
  if (it == obj.end()) {
    err = {full_path, "missing required string field"};
    return false;
  }
  if (!it->is_string()) {
    err = {full_path, "field must be a string"};
    return false;
  }
  const std::string val = it->get<std::string>();
  if (val.empty()) {
    err = {full_path, "string field must not be empty"};
    return false;
  }
  out = val;
  return true;
}

bool read_required_positive_u32(const json& obj, const char* key,
                                const std::string& prefix, uint32_t& out,
                                ValidationError& err) {
  const std::string full_path = prefix + "." + key;
  const auto it = obj.find(key);
  if (it == obj.end()) {
    err = {full_path, "missing required positive integer token"};
    return false;
  }
  if (it->is_boolean() || (!it->is_number_integer() && !it->is_number_unsigned())) {
    err = {full_path, "token must be a positive integer"};
    return false;
  }
  if (it->is_number_unsigned()) {
    const uint64_t v = it->get<uint64_t>();
    if (v == 0 || v > std::numeric_limits<uint32_t>::max()) {
      err = {full_path, "token must be a positive 32-bit integer (> 0)"};
      return false;
    }
    out = static_cast<uint32_t>(v);
    return true;
  }
  const int64_t v = it->get<int64_t>();
  if (v <= 0 || v > static_cast<int64_t>(std::numeric_limits<uint32_t>::max())) {
    err = {full_path, "token must be a positive 32-bit integer (> 0)"};
    return false;
  }
  out = static_cast<uint32_t>(v);
  return true;
}

}  // namespace

bool is_valid_hex_color(std::string_view hex) noexcept {
  if (hex.size() != 7 && hex.size() != 9) {
    return false;
  }
  if (hex[0] != '#') {
    return false;
  }
  for (std::size_t i = 1; i < hex.size(); ++i) {
    if (!is_hex_digit(hex[i])) {
      return false;
    }
  }
  return true;
}

ParseResult<ThemeTokens> parse_theme_tokens_json(std::string_view json_text) {
  json doc;
  try {
    doc = json::parse(json_text.begin(), json_text.end());
  } catch (const json::parse_error& ex) {
    return ParseResult<ThemeTokens>::failure("$",
                                             std::string("JSON parse error: ") + ex.what());
  }

  if (!doc.is_object()) {
    return ParseResult<ThemeTokens>::failure("$", "root document must be a JSON object");
  }

  ThemeTokens tokens;
  ValidationError err;

  if (!read_required_nonempty_string(doc, "version", "", tokens.version, err)) {
    return ParseResult<ThemeTokens>::failure(err.path, err.message);
  }
  if (tokens.version != kSchemaVersion) {
    return ParseResult<ThemeTokens>::failure(
        "version",
        "unsupported theme schema version '" + tokens.version +
            "' (expected '" + std::string(kSchemaVersion) + "')");
  }

  const auto colors_it = doc.find("colors");
  if (colors_it == doc.end() || !colors_it->is_object()) {
    return ParseResult<ThemeTokens>::failure("colors", "missing or invalid 'colors' object");
  }
  const json& colors = *colors_it;
  if (!read_required_hex(colors, "surface_base", "colors", tokens.colors.surface_base, err) ||
      !read_required_hex(colors, "surface_elevated", "colors", tokens.colors.surface_elevated, err) ||
      !read_required_hex(colors, "surface_accent", "colors", tokens.colors.surface_accent, err) ||
      !read_required_hex(colors, "surface_input", "colors", tokens.colors.surface_input, err) ||
      !read_required_hex(colors, "text_primary", "colors", tokens.colors.text_primary, err) ||
      !read_required_hex(colors, "text_muted", "colors", tokens.colors.text_muted, err) ||
      !read_required_hex(colors, "text_disabled", "colors", tokens.colors.text_disabled, err) ||
      !read_required_hex(colors, "border_subtle", "colors", tokens.colors.border_subtle, err) ||
      !read_required_hex(colors, "border_focus", "colors", tokens.colors.border_focus, err) ||
      !read_required_hex(colors, "control_track", "colors", tokens.colors.control_track, err) ||
      !read_required_hex(colors, "control_thumb", "colors", tokens.colors.control_thumb, err) ||
      !read_required_hex(colors, "control_active", "colors", tokens.colors.control_active, err) ||
      !read_required_hex(colors, "status_ok", "colors", tokens.colors.status_ok, err) ||
      !read_required_hex(colors, "status_critical", "colors", tokens.colors.status_critical, err) ||
      !read_required_hex(colors, "data_trend", "colors", tokens.colors.data_trend, err)) {
    return ParseResult<ThemeTokens>::failure(err.path, err.message);
  }

  const auto typo_it = doc.find("typography");
  if (typo_it == doc.end() || !typo_it->is_object()) {
    return ParseResult<ThemeTokens>::failure("typography",
                                             "missing or invalid 'typography' object");
  }
  const json& typo = *typo_it;
  if (!read_required_nonempty_string(typo, "font_family", "typography",
                                     tokens.typography.font_family, err) ||
      !read_required_nonempty_string(typo, "font_mono_family", "typography",
                                     tokens.typography.font_mono_family, err) ||
      !read_required_positive_u32(typo, "size_body_px", "typography",
                                  tokens.typography.size_body_px, err) ||
      !read_required_positive_u32(typo, "size_heading_px", "typography",
                                  tokens.typography.size_heading_px, err) ||
      !read_required_positive_u32(typo, "size_mono_px", "typography",
                                  tokens.typography.size_mono_px, err)) {
    return ParseResult<ThemeTokens>::failure(err.path, err.message);
  }

  const auto metrics_it = doc.find("metrics");
  if (metrics_it == doc.end() || !metrics_it->is_object()) {
    return ParseResult<ThemeTokens>::failure("metrics", "missing or invalid 'metrics' object");
  }
  const json& metrics = *metrics_it;
  if (!read_required_positive_u32(metrics, "radius_sm_px", "metrics",
                                  tokens.metrics.radius_sm_px, err) ||
      !read_required_positive_u32(metrics, "radius_md_px", "metrics",
                                  tokens.metrics.radius_md_px, err) ||
      !read_required_positive_u32(metrics, "spacing_unit_px", "metrics",
                                  tokens.metrics.spacing_unit_px, err) ||
      !read_required_positive_u32(metrics, "border_width_px", "metrics",
                                  tokens.metrics.border_width_px, err) ||
      !read_required_positive_u32(metrics, "control_height_px", "metrics",
                                  tokens.metrics.control_height_px, err) ||
      !read_required_positive_u32(metrics, "toggle_width_px", "metrics",
                                  tokens.metrics.toggle_width_px, err) ||
      !read_required_positive_u32(metrics, "toggle_height_px", "metrics",
                                  tokens.metrics.toggle_height_px, err) ||
      !read_required_positive_u32(metrics, "slider_track_px", "metrics",
                                  tokens.metrics.slider_track_px, err) ||
      !read_required_positive_u32(metrics, "slider_thumb_px", "metrics",
                                  tokens.metrics.slider_thumb_px, err) ||
      !read_required_positive_u32(metrics, "tab_indicator_px", "metrics",
                                  tokens.metrics.tab_indicator_px, err) ||
      !read_required_positive_u32(metrics, "grid_row_min_height_px", "metrics",
                                  tokens.metrics.grid_row_min_height_px, err)) {
    return ParseResult<ThemeTokens>::failure(err.path, err.message);
  }

  return ParseResult<ThemeTokens>::success(std::move(tokens));
}

ParseResult<ThemeTokens> load_theme_tokens_file(
    const std::filesystem::path& file_path) {
  std::ifstream input(file_path, std::ios::in | std::ios::binary);
  if (!input.is_open()) {
    return ParseResult<ThemeTokens>::failure(
        file_path.string(), "unable to open theme tokens file");
  }
  std::ostringstream buffer;
  buffer << input.rdbuf();
  return parse_theme_tokens_json(buffer.str());
}

}  // namespace ui
