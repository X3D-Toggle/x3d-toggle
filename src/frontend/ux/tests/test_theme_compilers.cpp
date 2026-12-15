#include "core/abi_bridge.hpp"
#include "core/theme_tokens.hpp"
#include "theme_compilers/gtk4_css_compiler.hpp"
#include "theme_compilers/qt6_theme_compiler.hpp"

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
  if (!condition) {
    std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    ++g_failures;
  }
}

#define CHECK(expr) check_impl((expr), #expr, __LINE__)

bool has_balanced_braces(std::string_view text) {
  int depth = 0;
  for (char ch : text) {
    if (ch == '{') {
      ++depth;
    } else if (ch == '}') {
      --depth;
      if (depth < 0) {
        return false;
      }
    }
  }
  return depth == 0;
}

std::vector<std::string> extract_hex_literals(std::string_view text) {
  std::vector<std::string> found;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] != '#') {
      continue;
    }
    std::size_t j = i + 1;
    while (j < text.size() &&
           std::isxdigit(static_cast<unsigned char>(text[j]))) {
      ++j;
    }
    const std::size_t len = j - i;
    if (len >= 4U) {
      found.emplace_back(text.substr(i, len));
      i = j - 1;
    }
  }
  return found;
}

ui::ThemeTokens make_sentinel_theme() {
  ui::ThemeTokens t;
  t.version = "1.0.0";
  t.colors.surface_base = "#100101";
  t.colors.surface_elevated = "#100202";
  t.colors.surface_accent = "#100303";
  t.colors.surface_input = "#100404";
  t.colors.text_primary = "#100505";
  t.colors.text_muted = "#100606";
  t.colors.text_disabled = "#100707";
  t.colors.border_subtle = "#100808";
  t.colors.border_focus = "#100909";
  t.colors.control_track = "#100A0A";
  t.colors.control_thumb = "#100B0B";
  t.colors.control_active = "#100C0C";
  t.colors.status_ok = "#100D0D";
  t.colors.status_critical = "#100E0E";
  t.colors.data_trend = "#100F0F";

  t.typography.font_family = "SentinelPrimary, sans-serif";
  t.typography.font_mono_family = "SentinelMono, monospace";
  t.typography.size_body_px = 15U;
  t.typography.size_heading_px = 23U;
  t.typography.size_mono_px = 12U;

  t.metrics.radius_sm_px = 5U;
  t.metrics.radius_md_px = 9U;
  t.metrics.spacing_unit_px = 6U;
  t.metrics.border_width_px = 2U;
  t.metrics.control_height_px = 38U;
  t.metrics.toggle_width_px = 46U;
  t.metrics.toggle_height_px = 25U;
  t.metrics.slider_track_px = 9U;
  t.metrics.slider_thumb_px = 18U;
  t.metrics.tab_indicator_px = 4U;
  t.metrics.grid_row_min_height_px = 28U;
  return t;
}

void test_shipped_imperial_theme_compilation() {
  const std::filesystem::path schema_dir(UI_SCHEMA_DIR);
  const auto parsed =
      ui::load_theme_tokens_file(schema_dir / "theme_tokens.json");
  CHECK(parsed.ok());
  if (!parsed.ok()) {
    return;
  }

  ui::AbiThemeView view(*parsed.value);
  const std::string gtk_css = ui::theme_compilers::compile_gtk4_css(view.abi());
  const std::string gtk_css_repeat =
      ui::theme_compilers::compile_gtk4_css(view.abi());
  const auto qt_spec = ui::theme_compilers::compile_qt6_theme(view.abi());
  const auto qt_spec_repeat = ui::theme_compilers::compile_qt6_theme(view.abi());

  /* Deterministic repeatability */
  CHECK(gtk_css == gtk_css_repeat);
  CHECK(qt_spec.qss == qt_spec_repeat.qss);
  CHECK(qt_spec.palette == qt_spec_repeat.palette);
  CHECK(qt_spec.qml_singleton == qt_spec_repeat.qml_singleton);

  /* Balanced braces */
  CHECK(has_balanced_braces(gtk_css));
  CHECK(has_balanced_braces(qt_spec.qss));
  CHECK(has_balanced_braces(qt_spec.qml_singleton));

  /* Verify all 15 @define-color rules in GTK4 CSS */
  for (const char* token_name :
       {"surface_base", "surface_elevated", "surface_accent", "surface_input",
        "text_primary", "text_muted", "text_disabled", "border_subtle",
        "border_focus", "control_track", "control_thumb", "control_active",
        "status_ok", "status_critical", "data_trend"}) {
    CHECK(gtk_css.find(std::string("@define-color ") + token_name + " ") !=
          std::string::npos);
  }

  /* Verify scoped GTK4 role and variant classes */
  for (const char* cls :
       {".role-surface-base", ".role-surface-elevated", ".role-surface-accent",
        ".role-surface-input", ".variant-heading", ".variant-mono",
        ".variant-ok", ".variant-trend", ".variant-critical"}) {
    CHECK(gtk_css.find(cls) != std::string::npos);
  }

  /* Verify Imperial Gold typography & #RRGGBBAA conversion in Qt6 QSS/QML */
  CHECK(gtk_css.find("Cinzel, Inter, sans-serif") != std::string::npos);
  CHECK(qt_spec.qss.find("Cinzel, Inter, sans-serif") != std::string::npos);
  CHECK(qt_spec.qss.find("rgba(144, 104, 36, 140)") != std::string::npos);
  CHECK(qt_spec.qml_singleton.find("#8C906824") != std::string::npos);

  /* Verify all 9 required Qt6 palette keys */
  for (const char* key :
       {"Window", "WindowText", "Base", "AlternateBase", "Button", "ButtonText",
        "Highlight", "HighlightedText", "Disabled::WindowText"}) {
    CHECK(qt_spec.palette.contains(key));
  }
  CHECK(qt_spec.palette.at("Window") == "#0B0D0A");
  CHECK(qt_spec.palette.at("WindowText") == "#D8D5CA");
  CHECK(qt_spec.palette.at("Highlight") == "#906824");
  CHECK(qt_spec.palette.at("Disabled::WindowText") == "#5F5541");

  /* Verify scoped Qt6 dynamic-property selectors */
  for (const char* sel :
       {"[role=\"surface_base\"]", "[role=\"surface_elevated\"]",
        "[role=\"surface_accent\"]", "[role=\"surface_input\"]",
        "[variant=\"heading\"]", "[variant=\"mono\"]", "[variant=\"ok\"]",
        "[variant=\"trend\"]", "[variant=\"critical\"]", "[control=\"toggle\"]",
        "[control=\"telemetry_key\"]", "[control=\"telemetry_value\"]"}) {
    CHECK(qt_spec.qss.find(sel) != std::string::npos);
  }
}

void test_all_31_tokens_mutate_output_deterministically() {
  const ui::ThemeTokens base = make_sentinel_theme();
  const ui::AbiThemeView base_view(base);
  const std::string base_gtk =
      ui::theme_compilers::compile_gtk4_css(base_view.abi());
  const auto base_qt =
      ui::theme_compilers::compile_qt6_theme(base_view.abi());

  struct Mutation {
    const char* name;
    std::function<void(ui::ThemeTokens&)> apply;
  };

  const std::vector<Mutation> mutations = {
      /* 15 color tokens */
      {"surface_base", [](auto& t) { t.colors.surface_base = "#200101"; }},
      {"surface_elevated",
       [](auto& t) { t.colors.surface_elevated = "#200202"; }},
      {"surface_accent", [](auto& t) { t.colors.surface_accent = "#200303"; }},
      {"surface_input", [](auto& t) { t.colors.surface_input = "#200404"; }},
      {"text_primary", [](auto& t) { t.colors.text_primary = "#200505"; }},
      {"text_muted", [](auto& t) { t.colors.text_muted = "#200606"; }},
      {"text_disabled", [](auto& t) { t.colors.text_disabled = "#200707"; }},
      {"border_subtle", [](auto& t) { t.colors.border_subtle = "#200808"; }},
      {"border_focus", [](auto& t) { t.colors.border_focus = "#200909"; }},
      {"control_track", [](auto& t) { t.colors.control_track = "#200A0A"; }},
      {"control_thumb", [](auto& t) { t.colors.control_thumb = "#200B0B"; }},
      {"control_active", [](auto& t) { t.colors.control_active = "#200C0C"; }},
      {"status_ok", [](auto& t) { t.colors.status_ok = "#200D0D"; }},
      {"status_critical",
       [](auto& t) { t.colors.status_critical = "#200E0E"; }},
      {"data_trend", [](auto& t) { t.colors.data_trend = "#200F0F"; }},
      /* 5 typography tokens */
      {"font_family", [](auto& t) { t.typography.font_family = "AltSans"; }},
      {"font_mono_family",
       [](auto& t) { t.typography.font_mono_family = "AltMono"; }},
      {"size_body_px", [](auto& t) { t.typography.size_body_px += 1U; }},
      {"size_heading_px", [](auto& t) { t.typography.size_heading_px += 1U; }},
      {"size_mono_px", [](auto& t) { t.typography.size_mono_px += 1U; }},
      /* 11 metrics tokens */
      {"radius_sm_px", [](auto& t) { t.metrics.radius_sm_px += 1U; }},
      {"radius_md_px", [](auto& t) { t.metrics.radius_md_px += 1U; }},
      {"spacing_unit_px", [](auto& t) { t.metrics.spacing_unit_px += 1U; }},
      {"border_width_px", [](auto& t) { t.metrics.border_width_px += 1U; }},
      {"control_height_px", [](auto& t) { t.metrics.control_height_px += 1U; }},
      {"toggle_width_px", [](auto& t) { t.metrics.toggle_width_px += 1U; }},
      {"toggle_height_px", [](auto& t) { t.metrics.toggle_height_px += 1U; }},
      {"slider_track_px", [](auto& t) { t.metrics.slider_track_px += 1U; }},
      {"slider_thumb_px", [](auto& t) { t.metrics.slider_thumb_px += 1U; }},
      {"tab_indicator_px", [](auto& t) { t.metrics.tab_indicator_px += 1U; }},
      {"grid_row_min_height_px",
       [](auto& t) { t.metrics.grid_row_min_height_px += 1U; }},
  };

  CHECK(mutations.size() == 31U);

  for (const auto& m : mutations) {
    ui::ThemeTokens mutated = base;
    m.apply(mutated);
    const ui::AbiThemeView mv(mutated);
    const std::string m_gtk = ui::theme_compilers::compile_gtk4_css(mv.abi());
    const auto m_qt = ui::theme_compilers::compile_qt6_theme(mv.abi());

    if (m_gtk == base_gtk) {
      std::cerr << "[FAIL] GTK4 CSS unchanged after mutating token: " << m.name
                << "\n";
      ++g_failures;
    }
    if (m_qt.qss == base_qt.qss) {
      std::cerr << "[FAIL] Qt6 QSS unchanged after mutating token: " << m.name
                << "\n";
      ++g_failures;
    }
    if (m_qt.qml_singleton == base_qt.qml_singleton) {
      std::cerr << "[FAIL] Qt6 QML unchanged after mutating token: " << m.name
                << "\n";
      ++g_failures;
    }
  }
}

void test_zero_hardcoded_hex_fallbacks() {
  const ui::ThemeTokens sentinel = make_sentinel_theme();
  const std::unordered_set<std::string> allowed = {
      sentinel.colors.surface_base,    sentinel.colors.surface_elevated,
      sentinel.colors.surface_accent,  sentinel.colors.surface_input,
      sentinel.colors.text_primary,    sentinel.colors.text_muted,
      sentinel.colors.text_disabled,   sentinel.colors.border_subtle,
      sentinel.colors.border_focus,    sentinel.colors.control_track,
      sentinel.colors.control_thumb,   sentinel.colors.control_active,
      sentinel.colors.status_ok,       sentinel.colors.status_critical,
      sentinel.colors.data_trend};

  const ui::AbiThemeView view(sentinel);
  const std::string gtk_css = ui::theme_compilers::compile_gtk4_css(view.abi());
  const auto qt_spec = ui::theme_compilers::compile_qt6_theme(view.abi());

  const auto gtk_hexes = extract_hex_literals(gtk_css);
  CHECK(gtk_hexes.size() == 15U);
  for (const auto& hex : gtk_hexes) {
    CHECK(allowed.contains(hex));
  }

  const auto qss_hexes = extract_hex_literals(qt_spec.qss);
  CHECK(!qss_hexes.empty());
  for (const auto& hex : qss_hexes) {
    CHECK(allowed.contains(hex));
  }

  const auto qml_hexes = extract_hex_literals(qt_spec.qml_singleton);
  CHECK(qml_hexes.size() == 15U);
  for (const auto& hex : qml_hexes) {
    CHECK(allowed.contains(hex));
  }

  for (const auto& [role, hex] : qt_spec.palette) {
    (void)role;
    CHECK(allowed.contains(hex));
  }
}

}  // namespace

int main() {
  test_shipped_imperial_theme_compilation();
  test_all_31_tokens_mutate_output_deterministically();
  test_zero_hardcoded_hex_fallbacks();

  if (g_failures > 0) {
    std::cerr << "test_theme_compilers FAILED with " << g_failures
              << " failure(s)\n";
    return EXIT_FAILURE;
  }
  std::cout << "test_theme_compilers PASSED (all Phase 2 headless checks "
               "green)\n";
  return EXIT_SUCCESS;
}
