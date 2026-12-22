#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace ui {

inline constexpr std::string_view kSchemaVersion = "1.0.0";

struct ValidationError {
  std::string path;
  std::string message;

  [[nodiscard]] std::string format() const {
    if (path.empty()) {
      return message;
    }
    return path + ": " + message;
  }
};

template <typename T>
struct ParseResult {
  std::optional<T> value;
  std::optional<ValidationError> error;

  [[nodiscard]] bool ok() const noexcept { return value.has_value(); }
  [[nodiscard]] explicit operator bool() const noexcept { return ok(); }

  static ParseResult<T> success(T v) {
    ParseResult<T> r;
    r.value = std::move(v);
    return r;
  }

  static ParseResult<T> failure(std::string path, std::string message) {
    ParseResult<T> r;
    r.error = ValidationError{std::move(path), std::move(message)};
    return r;
  }
};

struct ThemeColors {
  std::string surface_base;
  std::string surface_elevated;
  std::string surface_accent;
  std::string surface_input;
  std::string text_primary;
  std::string text_muted;
  std::string text_disabled;
  std::string border_subtle;
  std::string border_focus;
  std::string control_track;
  std::string control_thumb;
  std::string control_active;
  std::string status_ok;
  std::string status_critical;
  std::string data_trend;
};

struct ThemeTypography {
  std::string font_family;
  std::string font_mono_family;
  uint32_t size_body_px = 0;
  uint32_t size_heading_px = 0;
  uint32_t size_mono_px = 0;
};

struct ThemeMetrics {
  uint32_t radius_sm_px = 0;
  uint32_t radius_md_px = 0;
  uint32_t spacing_unit_px = 0;
  uint32_t border_width_px = 0;
  uint32_t control_height_px = 0;
  uint32_t toggle_width_px = 0;
  uint32_t toggle_height_px = 0;
  uint32_t slider_track_px = 0;
  uint32_t slider_thumb_px = 0;
  uint32_t tab_indicator_px = 0;
  uint32_t grid_row_min_height_px = 0;
};

struct ThemeTokens {
  std::string version;
  ThemeColors colors;
  ThemeTypography typography;
  ThemeMetrics metrics;
};

[[nodiscard]] bool is_valid_hex_color(std::string_view hex) noexcept;

[[nodiscard]] ParseResult<ThemeTokens> parse_theme_tokens_json(
    std::string_view json_text);

[[nodiscard]] ParseResult<ThemeTokens> load_theme_tokens_file(
    const std::filesystem::path& file_path);

}  // namespace ui
