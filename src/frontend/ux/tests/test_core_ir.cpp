#include "core/abi_bridge.hpp"
#include "core/event_bus.hpp"
#include "core/json_lite.hpp"
#include "core/layout_ir.hpp"
#include "core/theme_tokens.hpp"
#include "core/ui_facade.hpp"
#include "ui_plugin_abi.h"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

using json = ui::JsonValue;

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
  if (!condition) {
    std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    ++g_failures;
  }
}

#define CHECK(expr) check_impl((expr), #expr, __LINE__)

json make_valid_theme_json() {
  return json::parse(R"json({
    "version": "1.0.0",
    "colors": {
      "surface_base": "#0B0D0A",
      "surface_elevated": "#121E10",
      "surface_accent": "#C0A36A",
      "surface_input": "#142410",
      "text_primary": "#D8D5CA",
      "text_muted": "#9E9580",
      "text_disabled": "#5F5541",
      "border_subtle": "#9068248C",
      "border_focus": "#C0A36A",
      "control_track": "#1A2118",
      "control_thumb": "#C0A36A",
      "control_active": "#906824",
      "status_ok": "#4ADE80",
      "status_critical": "#EF4444",
      "data_trend": "#00D084"
    },
    "typography": {
      "font_family": "Cinzel, Inter, sans-serif",
      "font_mono_family": "Share Tech Mono, monospace",
      "size_body_px": 14,
      "size_heading_px": 21,
      "size_mono_px": 13
    },
    "metrics": {
      "radius_sm_px": 4,
      "radius_md_px": 6,
      "spacing_unit_px": 4,
      "border_width_px": 1,
      "control_height_px": 36,
      "toggle_width_px": 44,
      "toggle_height_px": 24,
      "slider_track_px": 8,
      "slider_thumb_px": 16,
      "tab_indicator_px": 3,
      "grid_row_min_height_px": 26
    }
  })json");
}

json make_valid_layout_json() {
  return json::parse(R"json({
    "version": "1.0.0",
    "window": {
      "id": "win_main",
      "title": "Test Window",
      "default_width": 800,
      "default_height": 600
    },
    "root": {
      "id": "root_stack",
      "type": "stack",
      "role": "surface_base",
      "orientation": "vertical",
      "gap": 2,
      "padding": 4,
      "children": [
        {
          "id": "main_tabs",
          "type": "tab_view",
          "active_tab_id": "tab_a",
          "action_id": "nav.tab",
          "children": [
            {
              "id": "tab_a",
              "type": "tab_page",
              "title": "Tab A",
              "gap": 2,
              "padding": 2,
              "children": [
                {
                  "id": "grid_1",
                  "type": "telemetry_grid",
                  "columns": 2,
                  "gap": 1,
                  "padding": 1,
                  "children": [
                    {
                      "id": "item_1",
                      "type": "telemetry_item",
                      "key": "PPT",
                      "value": "120",
                      "unit": "W"
                    }
                  ]
                },
                {
                  "id": "lbl_1",
                  "type": "label",
                  "variant": "heading",
                  "text": "Hello"
                },
                {
                  "id": "btn_1",
                  "type": "button",
                  "text": "Go",
                  "action_id": "cmd.go"
                },
                {
                  "id": "tog_1",
                  "type": "toggle",
                  "text": "Enable",
                  "checked": true,
                  "action_id": "cfg.enable"
                },
                {
                  "id": "sld_1",
                  "type": "slider",
                  "text": "Limit",
                  "min": 10.0,
                  "max": 100.0,
                  "step": 5.0,
                  "value": 50.0,
                  "unit": "W",
                  "action_id": "cfg.limit"
                }
              ]
            }
          ]
        }
      ]
    }
  })json");
}

bool nodes_equal(const ui::LayoutNode& a, const ui::LayoutNode& b) {
  if (a.id != b.id || a.type != b.type || a.role != b.role ||
      a.variant != b.variant || a.visible != b.visible ||
      a.enabled != b.enabled || a.expand != b.expand ||
      a.children.size() != b.children.size()) {
    return false;
  }

  switch (a.type) {
    case ui::NodeType::Stack: {
      const auto& pa = std::get<ui::StackData>(a.payload);
      const auto& pb = std::get<ui::StackData>(b.payload);
      if (pa.orientation != pb.orientation || pa.gap != pb.gap ||
          pa.padding != pb.padding) {
        return false;
      }
      break;
    }
    case ui::NodeType::TabView: {
      const auto& pa = std::get<ui::TabViewData>(a.payload);
      const auto& pb = std::get<ui::TabViewData>(b.payload);
      if (pa.active_tab_id != pb.active_tab_id || pa.action_id != pb.action_id) {
        return false;
      }
      break;
    }
    case ui::NodeType::TabPage: {
      const auto& pa = std::get<ui::TabPageData>(a.payload);
      const auto& pb = std::get<ui::TabPageData>(b.payload);
      if (pa.title != pb.title || pa.gap != pb.gap || pa.padding != pb.padding) {
        return false;
      }
      break;
    }
    case ui::NodeType::TelemetryGrid: {
      const auto& pa = std::get<ui::TelemetryGridData>(a.payload);
      const auto& pb = std::get<ui::TelemetryGridData>(b.payload);
      if (pa.columns != pb.columns || pa.gap != pb.gap ||
          pa.padding != pb.padding) {
        return false;
      }
      break;
    }
    case ui::NodeType::TelemetryItem: {
      const auto& pa = std::get<ui::TelemetryItemData>(a.payload);
      const auto& pb = std::get<ui::TelemetryItemData>(b.payload);
      if (pa.key != pb.key || pa.value != pb.value || pa.unit != pb.unit) {
        return false;
      }
      break;
    }
    case ui::NodeType::Label: {
      const auto& pa = std::get<ui::LabelData>(a.payload);
      const auto& pb = std::get<ui::LabelData>(b.payload);
      if (pa.text != pb.text) {
        return false;
      }
      break;
    }
    case ui::NodeType::Button: {
      const auto& pa = std::get<ui::ButtonData>(a.payload);
      const auto& pb = std::get<ui::ButtonData>(b.payload);
      if (pa.text != pb.text || pa.action_id != pb.action_id) {
        return false;
      }
      break;
    }
    case ui::NodeType::Toggle: {
      const auto& pa = std::get<ui::ToggleData>(a.payload);
      const auto& pb = std::get<ui::ToggleData>(b.payload);
      if (pa.text != pb.text || pa.checked != pb.checked ||
          pa.action_id != pb.action_id) {
        return false;
      }
      break;
    }
    case ui::NodeType::Slider: {
      const auto& pa = std::get<ui::SliderData>(a.payload);
      const auto& pb = std::get<ui::SliderData>(b.payload);
      if (pa.text != pb.text || pa.min != pb.min || pa.max != pb.max ||
          pa.step != pb.step || pa.value != pb.value || pa.unit != pb.unit ||
          pa.action_id != pb.action_id) {
        return false;
      }
      break;
    }
  }

  for (std::size_t i = 0; i < a.children.size(); ++i) {
    if (!nodes_equal(a.children[i], b.children[i])) {
      return false;
    }
  }
  return true;
}

void test_shipped_schemas() {
  const std::filesystem::path schema_dir(UI_SCHEMA_DIR);

  const auto theme_res =
      ui::load_theme_tokens_file(schema_dir / "theme_tokens.json");
  CHECK(theme_res.ok());
  if (theme_res.ok()) {
    CHECK(theme_res.value->version == "1.0.0");
    CHECK(theme_res.value->colors.surface_base == "#0B0D0A");
    CHECK(theme_res.value->colors.surface_accent == "#C0A36A");
    CHECK(theme_res.value->colors.border_subtle == "#9068248C");
    CHECK(theme_res.value->typography.font_family == "Cinzel, Inter, sans-serif");
    CHECK(theme_res.value->metrics.radius_sm_px == 4U);
    CHECK(theme_res.value->metrics.radius_md_px == 6U);
  }

  const auto layout_res =
      ui::load_layout_ir_file(schema_dir / "layout_ir.json");
  CHECK(layout_res.ok());
  if (layout_res.ok()) {
    CHECK(layout_res.value->version == "1.0.0");
    CHECK(layout_res.value->window.id == "x3d_main_window");
    CHECK(layout_res.value->window.default_width == 1040U);
    CHECK(layout_res.value->window.default_height == 820U);

    /* Verify pre-order flattening and round-trip reconstruction on real X3D layout. */
    ui::AbiLayoutView flat(*layout_res.value);
    const ui_abi_layout_t& abi = flat.abi();
    CHECK(abi.node_count > 30U);
    CHECK(abi.nodes[0].parent_index == -1);

    std::unordered_map<std::string, int32_t> id_to_idx;
    for (uint32_t i = 0; i < abi.node_count; ++i) {
      if (i > 0) {
        CHECK(abi.nodes[i].parent_index >= 0);
        CHECK(static_cast<uint32_t>(abi.nodes[i].parent_index) < i);
      }
      id_to_idx[abi.nodes[i].id] = static_cast<int32_t>(i);
    }

    /* Check required smoke-test node IDs and nested parent_index chains. */
    CHECK(id_to_idx.contains("refresh_btn"));
    CHECK(id_to_idx.contains("alert_banner"));
    CHECK(id_to_idx.contains("main_tabs"));
    CHECK(id_to_idx.contains("tab_dashboard"));
    CHECK(id_to_idx.contains("tab_controls"));
    CHECK(id_to_idx.contains("metric_power"));
    CHECK(id_to_idx.contains("toggle_affinity"));
    CHECK(id_to_idx.contains("slider_power_cap"));

    CHECK(abi.nodes[id_to_idx["tab_dashboard"]].parent_index ==
          id_to_idx["main_tabs"]);
    CHECK(abi.nodes[id_to_idx["tab_controls"]].parent_index ==
          id_to_idx["main_tabs"]);
    CHECK(abi.nodes[id_to_idx["metric_power"]].parent_index ==
          id_to_idx["grid_power_limits"]);
    CHECK(abi.nodes[id_to_idx["toggle_affinity"]].parent_index ==
          id_to_idx["card_affinity_toggles"]);
    CHECK(abi.nodes[id_to_idx["slider_power_cap"]].parent_index ==
          id_to_idx["card_aod_controls"]);

    /* Verify move safety of AbiLayoutView. */
    ui::AbiLayoutView moved_flat(std::move(flat));
    const auto rebuilt = ui::reconstruct_layout_from_abi(moved_flat.abi());
    CHECK(rebuilt.ok());
    if (rebuilt.ok()) {
      CHECK(rebuilt.value->window.id == layout_res.value->window.id);
      CHECK(rebuilt.value->window.title == layout_res.value->window.title);
      CHECK(nodes_equal(rebuilt.value->root, layout_res.value->root));
    }
  }
}

void test_theme_validation_rejections() {
  /* Version mismatch */
  {
    auto doc = make_valid_theme_json();
    doc["version"] = "2.0.0";
    CHECK(!ui::parse_theme_tokens_json(doc.dump()).ok());
  }

  /* Missing color token */
  {
    auto doc = make_valid_theme_json();
    doc["colors"].erase("data_trend");
    CHECK(!ui::parse_theme_tokens_json(doc.dump()).ok());
  }

  /* Malformed hex colors */
  for (const char* bad_hex :
       {"#FFF", "#GGGGGG", "0B0D0A", "#1234567", "#123456789", ""}) {
    auto doc = make_valid_theme_json();
    doc["colors"]["surface_base"] = bad_hex;
    CHECK(!ui::parse_theme_tokens_json(doc.dump()).ok());
  }

  /* Non-positive typography and metrics integers */
  {
    auto doc = make_valid_theme_json();
    doc["typography"]["size_body_px"] = 0;
    CHECK(!ui::parse_theme_tokens_json(doc.dump()).ok());
  }
  {
    auto doc = make_valid_theme_json();
    doc["typography"]["size_heading_px"] = -12;
    CHECK(!ui::parse_theme_tokens_json(doc.dump()).ok());
  }
  {
    auto doc = make_valid_theme_json();
    doc["metrics"]["radius_sm_px"] = 0;
    CHECK(!ui::parse_theme_tokens_json(doc.dump()).ok());
  }
  {
    auto doc = make_valid_theme_json();
    doc["metrics"]["slider_track_px"] = 4.5;
    CHECK(!ui::parse_theme_tokens_json(doc.dump()).ok());
  }
  {
    auto doc = make_valid_theme_json();
    doc["metrics"]["toggle_width_px"] = true;
    CHECK(!ui::parse_theme_tokens_json(doc.dump()).ok());
  }
  {
    auto doc = make_valid_theme_json();
    doc["typography"]["font_family"] = "";
    CHECK(!ui::parse_theme_tokens_json(doc.dump()).ok());
  }
}

void test_layout_validation_rejections() {
  /* Sanity: base fixture parses cleanly */
  CHECK(ui::parse_layout_ir_json(make_valid_layout_json().dump()).ok());

  /* Version mismatch */
  {
    auto doc = make_valid_layout_json();
    doc["version"] = "1.1.0";
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* Duplicate node ID */
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"][0]["children"][2]["id"] = "lbl_1";
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* Duplicate window ID colliding with node ID */
  {
    auto doc = make_valid_layout_json();
    doc["root"]["id"] = "win_main";
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* Unknown node type */
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"][0]["children"][1]["type"] = "spinner";
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* Unknown orientation */
  {
    auto doc = make_valid_layout_json();
    doc["root"]["orientation"] = "diagonal";
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* Unknown role */
  {
    auto doc = make_valid_layout_json();
    doc["root"]["role"] = "surface_neon";
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* Unknown variant */
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"][0]["children"][1]["variant"] =
        "blinking";
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* tab_view accepts ONLY tab_page children */
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"].push_back(
        json::object({{"id", "bad_child"}, {"type", "label"}, {"text", "nope"}}));
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* tab_view with zero children rejected */
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"] = json::array();
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* tab_page outside tab_view rejected */
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"].push_back(
        json::object({{"id", "orphan_tab"},
                      {"type", "tab_page"},
                      {"title", "Orphan"},
                      {"children", json::array()}}));
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* telemetry_grid accepts ONLY telemetry_item children */
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"][0]["children"][0]["children"]
        .push_back(json::object(
            {{"id", "bad_grid_child"}, {"type", "label"}, {"text", "no"}}));
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* telemetry_item outside telemetry_grid rejected */
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"].push_back(json::object({{"id", "orphan_metric"},
                                                    {"type", "telemetry_item"},
                                                    {"key", "K"},
                                                    {"value", "V"}}));
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* Leaf nodes MUST NOT contain children */
  for (int idx : {1, 2, 3, 4}) {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"][0]["children"][idx]["children"] =
        json::array();
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"][0]["children"][0]["children"][0]
       ["children"] = json::array();
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* tab_view.active_tab_id must match immediate child tab_page.id */
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["active_tab_id"] = "nonexistent_tab";
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["active_tab_id"] = "lbl_1";
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* Slider bounds: step <= 0, min >= max, value out of [min, max] */
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"][0]["children"][4]["step"] = 0.0;
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"][0]["children"][4]["step"] = -1.0;
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"][0]["children"][4]["min"] = 100.0;
    doc["root"]["children"][0]["children"][0]["children"][4]["max"] = 100.0;
    doc["root"]["children"][0]["children"][0]["children"][4]["value"] = 100.0;
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"][0]["children"][4]["value"] = 9.9;
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"][0]["children"][4]["value"] = 100.1;
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* telemetry_grid.columns >= 1 */
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"][0]["children"][0]["columns"] = 0;
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }

  /* Non-empty action_id on ALL interactive nodes (tab_view, button, toggle, slider) */
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["action_id"] = "";
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"][0]["children"][2]["action_id"] = "";
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"][0]["children"][3]["action_id"] = "";
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }
  {
    auto doc = make_valid_layout_json();
    doc["root"]["children"][0]["children"][0]["children"][4]["action_id"] = "";
    CHECK(!ui::parse_layout_ir_json(doc.dump()).ok());
  }
}

void test_abi_bridge_patch_and_event() {
  const auto theme = ui::parse_theme_tokens_json(make_valid_theme_json().dump());
  CHECK(theme.ok());
  ui::AbiThemeView tv(*theme.value);
  ui::AbiThemeView moved_tv(std::move(tv));
  CHECK(std::string(moved_tv.abi().surface_accent) == "#C0A36A");
  CHECK(std::string(moved_tv.abi().font_family) == "Cinzel, Inter, sans-serif");
  CHECK(moved_tv.abi().grid_row_min_height_px == 26U);

  /* All 11 PatchOp conversions */
  {
    ui::AbiPatchOpView p(ui::PatchOp::text("Updated"));
    CHECK(p.abi().kind == UI_PATCH_TEXT);
    CHECK(std::string(p.abi().value.str_val) == "Updated");
  }
  {
    ui::AbiPatchOpView p(ui::PatchOp::title("New Tab"));
    CHECK(p.abi().kind == UI_PATCH_TITLE);
    CHECK(std::string(p.abi().value.str_val) == "New Tab");
  }
  {
    ui::AbiPatchOpView p(ui::PatchOp::visible(false));
    CHECK(p.abi().kind == UI_PATCH_VISIBLE);
    CHECK(p.abi().value.bool_val == 0U);
  }
  {
    ui::AbiPatchOpView p(ui::PatchOp::enabled(true));
    CHECK(p.abi().kind == UI_PATCH_ENABLED);
    CHECK(p.abi().value.bool_val == 1U);
  }
  {
    ui::AbiPatchOpView p(ui::PatchOp::variant(ui::SemanticVariant::Critical));
    CHECK(p.abi().kind == UI_PATCH_VARIANT);
    CHECK(p.abi().value.variant_val == UI_VARIANT_CRITICAL);
  }
  {
    ui::AbiPatchOpView p(ui::PatchOp::role(ui::SemanticRole::SurfaceAccent));
    CHECK(p.abi().kind == UI_PATCH_ROLE);
    CHECK(p.abi().value.role_val == UI_ROLE_SURFACE_ACCENT);
  }
  {
    ui::AbiPatchOpView p(ui::PatchOp::checked(true));
    CHECK(p.abi().kind == UI_PATCH_CHECKED);
    CHECK(p.abi().value.bool_val == 1U);
  }
  {
    ui::AbiPatchOpView p(ui::PatchOp::value_str("185.4"));
    CHECK(p.abi().kind == UI_PATCH_VALUE_STR);
    CHECK(std::string(p.abi().value.str_val) == "185.4");
  }
  {
    ui::AbiPatchOpView p(ui::PatchOp::value_double(200.0));
    CHECK(p.abi().kind == UI_PATCH_VALUE_DOUBLE);
    CHECK(p.abi().value.double_val == 200.0);
  }
  {
    ui::AbiPatchOpView p(ui::PatchOp::unit("MHz"));
    CHECK(p.abi().kind == UI_PATCH_UNIT);
    CHECK(std::string(p.abi().value.str_val) == "MHz");
  }
  {
    ui::AbiPatchOpView p(ui::PatchOp::active_tab("tab_controls"));
    CHECK(p.abi().kind == UI_PATCH_ACTIVE_TAB);
    CHECK(std::string(p.abi().value.str_val) == "tab_controls");
  }

  /* Event ABI round-trips for all 4 payload kinds */
  {
    ui::UiEvent src{"refresh_btn", "cmd.refresh", std::monostate{}};
    ui::AbiEventView view(src);
    ui::UiEvent dst = ui::from_abi_event(view.abi());
    CHECK(dst.node_id == "refresh_btn");
    CHECK(dst.action_id == "cmd.refresh");
    CHECK(std::holds_alternative<std::monostate>(dst.payload));
  }
  {
    ui::UiEvent src{"main_tabs", "nav.tab_changed", std::string("tab_controls")};
    ui::AbiEventView view(src);
    ui::UiEvent dst = ui::from_abi_event(view.abi());
    CHECK(std::holds_alternative<std::string>(dst.payload));
    CHECK(std::get<std::string>(dst.payload) == "tab_controls");
  }
  {
    ui::UiEvent src{"toggle_affinity", "cfg.toggle_affinity", true};
    ui::AbiEventView view(src);
    ui::UiEvent dst = ui::from_abi_event(view.abi());
    CHECK(std::holds_alternative<bool>(dst.payload));
    CHECK(std::get<bool>(dst.payload) == true);
  }
  {
    ui::UiEvent src{"slider_power_cap", "cfg.set_power_cap", 205.5};
    ui::AbiEventView view(src);
    ui::UiEvent dst = ui::from_abi_event(view.abi());
    CHECK(std::holds_alternative<double>(dst.payload));
    CHECK(std::fabs(std::get<double>(dst.payload) - 205.5) < 1e-9);
  }
}

void test_event_bus_thread_safety() {
  ui::EventBus bus;
  std::atomic<int> total_hits{0};
  std::atomic<int> slider_hits{0};
  double last_slider_value = 0.0;

  const auto all_id = bus.subscribe_all(
      [&](const ui::UiEvent&) { total_hits.fetch_add(1); });

  /* Verify re-entrancy: unsubscribe from inside callback must not deadlock. */
  ui::EventBus::SubscriptionId self_unsub_id = 0;
  self_unsub_id = bus.subscribe("cmd.once", [&](const ui::UiEvent& ev) {
    CHECK(ev.node_id == "n_once");
    CHECK(bus.unsubscribe(self_unsub_id));
  });

  const auto slider_id =
      bus.subscribe("cfg.set_power_cap", [&](const ui::UiEvent& ev) {
        if (std::holds_alternative<double>(ev.payload)) {
          last_slider_value = std::get<double>(ev.payload);
          slider_hits.fetch_add(1);
        }
      });

  bus.emit(ui::UiEvent{"n_once", "cmd.once", std::monostate{}});
  bus.emit(ui::UiEvent{"n_once", "cmd.once", std::monostate{}});
  bus.emit(ui::UiEvent{"slider_power_cap", "cfg.set_power_cap", 180.0});

  CHECK(total_hits.load() == 3);
  CHECK(slider_hits.load() == 1);
  CHECK(std::fabs(last_slider_value - 180.0) < 1e-9);
  CHECK(bus.unsubscribe(slider_id));
  CHECK(!bus.unsubscribe(slider_id));

  /* Multi-threaded emit/subscribe/unsubscribe stress */
  constexpr int kThreads = 4;
  constexpr int kIterations = 250;
  std::atomic<int> mt_counter{0};
  const auto mt_id = bus.subscribe(
      "mt.ping", [&](const ui::UiEvent&) { mt_counter.fetch_add(1); });

  std::vector<std::thread> workers;
  workers.reserve(kThreads);
  for (int t = 0; t < kThreads; ++t) {
    workers.emplace_back([&, t]() {
      for (int i = 0; i < kIterations; ++i) {
        if (i % 25 == 0) {
          const auto temp_id =
              bus.subscribe("mt.ping", [](const ui::UiEvent&) {});
          bus.emit(ui::UiEvent{"w" + std::to_string(t), "mt.ping", true});
          (void)bus.unsubscribe(temp_id);
        } else {
          bus.emit(ui::UiEvent{"w" + std::to_string(t), "mt.ping",
                               static_cast<double>(i)});
        }
      }
    });
  }
  for (auto& w : workers) {
    w.join();
  }

  CHECK(mt_counter.load() == kThreads * kIterations);
  CHECK(bus.unsubscribe(mt_id));
  CHECK(bus.unsubscribe(all_id));
  CHECK(bus.subscription_count() == 0U);
}

}  // namespace

int main() {
  test_shipped_schemas();
  test_theme_validation_rejections();
  test_layout_validation_rejections();
  test_abi_bridge_patch_and_event();
  test_event_bus_thread_safety();

  if (g_failures > 0) {
    std::cerr << "test_core_ir FAILED with " << g_failures << " failure(s)\n";
    return EXIT_FAILURE;
  }
  std::cout << "test_core_ir PASSED (all Phase 1 checks green)\n";
  return EXIT_SUCCESS;
}
