#include "core/abi_bridge.hpp"
#include "core/event_bus.hpp"
#include "core/layout_ir.hpp"
#include "core/theme_tokens.hpp"
#include "ui_plugin_abi.h"

#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QTabWidget>
#include <QWidget>

#include <dlfcn.h>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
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

struct RecordedEvent {
  std::string node_id;
  std::string action_id;
  ui_abi_event_payload_kind_t kind = UI_EVENT_NONE;
  std::string str_val;
  bool bool_val = false;
  double double_val = 0.0;
};

void on_abi_event(const ui_abi_event_t* ev, void* userdata) {
  if (!ev || !userdata) {
    return;
  }
  auto* log = static_cast<std::vector<RecordedEvent>*>(userdata);
  RecordedEvent rec;
  rec.node_id = ev->node_id ? ev->node_id : "";
  rec.action_id = ev->action_id ? ev->action_id : "";
  rec.kind = ev->payload_kind;
  switch (ev->payload_kind) {
    case UI_EVENT_NONE:
      break;
    case UI_EVENT_STRING:
      rec.str_val = ev->payload.str_val ? ev->payload.str_val : "";
      break;
    case UI_EVENT_BOOL:
      rec.bool_val = (ev->payload.bool_val != 0U);
      break;
    case UI_EVENT_DOUBLE:
      rec.double_val = ev->payload.double_val;
      break;
  }
  log->push_back(std::move(rec));
}

QWidget* find_main_window() {
  for (QWidget* w : QApplication::topLevelWidgets()) {
    if (w && w->objectName() == QStringLiteral("x3d_main_window")) {
      return w;
    }
  }
  return nullptr;
}

}  // namespace

int main(int argc, char** argv) {
  bool canonical = false;
  for (int i = 1; i < argc; ++i) {
    if (std::string(argv[i]) == "--canonical") {
      canonical = true;
    }
  }

  void* dl_handle = dlopen(UI_QT6_PLUGIN_PATH, RTLD_NOW | RTLD_LOCAL);
  if (!dl_handle) {
    std::cerr << "[FAIL] dlopen failed: " << dlerror() << "\n";
    return EXIT_FAILURE;
  }

  auto create_fn = reinterpret_cast<ui_backend_create_fn>(
      dlsym(dl_handle, "ui_backend_create"));
  CHECK(create_fn != nullptr);
  if (!create_fn) {
    dlclose(dl_handle);
    return EXIT_FAILURE;
  }

  /* Verify ABI mismatch fails cleanly with nullptr */
  CHECK(create_fn(UI_PLUGIN_ABI_VERSION + 99U) == nullptr);

  ui_abi_instance_t* inst = create_fn(UI_PLUGIN_ABI_VERSION);
  CHECK(inst != nullptr);
  if (!inst) {
    dlclose(dl_handle);
    return EXIT_FAILURE;
  }
  CHECK(inst->abi_version == UI_PLUGIN_ABI_VERSION);
  CHECK(inst->vtable != nullptr);
  CHECK(inst->impl != nullptr);

  const std::filesystem::path schema_dir(UI_SCHEMA_DIR);
  const auto theme_res =
      ui::load_theme_tokens_file(schema_dir / "theme_tokens.json");
  const auto layout_res =
      ui::load_layout_ir_file(schema_dir / "layout_ir.json");
  CHECK(theme_res.ok());
  CHECK(layout_res.ok());
  if (!theme_res.ok() || !layout_res.ok()) {
    inst->vtable->destroy(inst->impl);
    dlclose(dl_handle);
    return EXIT_FAILURE;
  }

  ui::AbiThemeView theme_view(*theme_res.value);
  ui::AbiLayoutView layout_view(*layout_res.value);

  std::vector<RecordedEvent> events;
  CHECK(inst->vtable->set_event_callback(inst->impl, &on_abi_event, &events) ==
        UI_OK);

  /* Apply theme, mount layout, then re-apply theme to prove clean replacement */
  CHECK(inst->vtable->apply_theme(inst->impl, theme_view.data()) == UI_OK);
  CHECK(inst->vtable->mount_layout(inst->impl, layout_view.data()) == UI_OK);
  CHECK(inst->vtable->apply_theme(inst->impl, theme_view.data()) == UI_OK);
  CHECK(events.empty());

  /* Inspect hydrated live Qt6 widget tree across all 9 node types */
  QWidget* win = find_main_window();
  CHECK(win != nullptr);
  if (win) {
    auto* refresh_btn =
        win->findChild<QPushButton*>(QStringLiteral("refresh_btn"));
    auto* alert_banner =
        win->findChild<QLabel*>(QStringLiteral("alert_banner"));
    auto* main_tabs =
        win->findChild<QTabWidget*>(QStringLiteral("main_tabs"));
    auto* metric_power =
        win->findChild<QLabel*>(QStringLiteral("metric_power"));
    auto* toggle_affinity =
        win->findChild<QCheckBox*>(QStringLiteral("toggle_affinity"));
    auto* slider_power_cap =
        win->findChild<QSlider*>(QStringLiteral("slider_power_cap"));
    auto* slider_readout =
        win->findChild<QLabel*>(QStringLiteral("slider_power_cap_readout"));

    CHECK(refresh_btn != nullptr);
    CHECK(alert_banner != nullptr);
    CHECK(main_tabs != nullptr);
    CHECK(metric_power != nullptr);
    CHECK(toggle_affinity != nullptr);
    CHECK(slider_power_cap != nullptr);
    CHECK(slider_readout != nullptr);

    if (refresh_btn && alert_banner && main_tabs && metric_power &&
        toggle_affinity && slider_power_cap && slider_readout) {
      CHECK(alert_banner->isHidden());
      CHECK(metric_power->text() == QStringLiteral("118.2 W"));
      CHECK(toggle_affinity->isChecked());
      CHECK(main_tabs->currentIndex() == 0);
      CHECK(slider_readout->text() == QStringLiteral("162 W"));

      /* 1. Trigger user events through native Qt6 widgets */
      refresh_btn->click();
      CHECK(events.size() == 1U);
      CHECK(events.back().node_id == "refresh_btn");
      CHECK(events.back().action_id == "cmd.refresh");
      CHECK(events.back().kind == UI_EVENT_NONE);

      main_tabs->setCurrentIndex(1);
      CHECK(events.size() == 2U);
      CHECK(events.back().node_id == "main_tabs");
      CHECK(events.back().action_id == "nav.tab_changed");
      CHECK(events.back().kind == UI_EVENT_STRING);
      CHECK(events.back().str_val == "tab_controls");

      toggle_affinity->click();
      CHECK(events.size() == 3U);
      CHECK(events.back().node_id == "toggle_affinity");
      CHECK(events.back().action_id == "cfg.toggle_affinity");
      CHECK(events.back().kind == UI_EVENT_BOOL);
      CHECK(events.back().bool_val == false);

      /* Slider min=45, step=1 -> 200 W is step index 155 */
      slider_power_cap->setValue(155);
      CHECK(events.size() == 4U);
      CHECK(events.back().node_id == "slider_power_cap");
      CHECK(events.back().action_id == "cfg.set_power_cap");
      CHECK(events.back().kind == UI_EVENT_DOUBLE);
      CHECK(std::fabs(events.back().double_val - 200.0) < 1e-9);
      CHECK(slider_readout->text() == QStringLiteral("200 W"));

      /* 2. Programmatic patch_node updates + signal-echo suppression */
      const std::size_t count_before_patches = events.size();

      {
        ui::AbiPatchOpView p(ui::PatchOp::visible(true));
        CHECK(inst->vtable->patch_node(inst->impl, "alert_banner", p.data()) ==
              UI_OK);
        CHECK(!alert_banner->isHidden());
      }
      {
        ui::AbiPatchOpView p_val(ui::PatchOp::value_str("185.4"));
        ui::AbiPatchOpView p_var(
            ui::PatchOp::variant(ui::SemanticVariant::Critical));
        CHECK(inst->vtable->patch_node(inst->impl, "metric_power",
                                       p_val.data()) == UI_OK);
        CHECK(inst->vtable->patch_node(inst->impl, "metric_power",
                                       p_var.data()) == UI_OK);
        CHECK(metric_power->text() == QStringLiteral("185.4 W"));
        CHECK(metric_power->property("variant").toString() ==
              QStringLiteral("critical"));
      }
      {
        ui::AbiPatchOpView p_true(ui::PatchOp::checked(true));
        ui::AbiPatchOpView p_false(ui::PatchOp::checked(false));
        CHECK(inst->vtable->patch_node(inst->impl, "toggle_affinity",
                                       p_true.data()) == UI_OK);
        CHECK(toggle_affinity->isChecked());
        CHECK(inst->vtable->patch_node(inst->impl, "toggle_affinity",
                                       p_false.data()) == UI_OK);
        CHECK(!toggle_affinity->isChecked());
      }
      {
        ui::AbiPatchOpView p_150(ui::PatchOp::value_double(150.0));
        ui::AbiPatchOpView p_200(ui::PatchOp::value_double(200.0));
        CHECK(inst->vtable->patch_node(inst->impl, "slider_power_cap",
                                       p_150.data()) == UI_OK);
        CHECK(slider_readout->text() == QStringLiteral("150 W"));
        CHECK(inst->vtable->patch_node(inst->impl, "slider_power_cap",
                                       p_200.data()) == UI_OK);
        CHECK(slider_readout->text() == QStringLiteral("200 W"));
      }
      {
        ui::AbiPatchOpView p_dash(ui::PatchOp::active_tab("tab_dashboard"));
        ui::AbiPatchOpView p_ctrl(ui::PatchOp::active_tab("tab_controls"));
        CHECK(inst->vtable->patch_node(inst->impl, "main_tabs",
                                       p_dash.data()) == UI_OK);
        CHECK(main_tabs->currentIndex() == 0);
        CHECK(inst->vtable->patch_node(inst->impl, "main_tabs",
                                       p_ctrl.data()) == UI_OK);
        CHECK(main_tabs->currentIndex() == 1);
      }

      /* Confirm ZERO synthetic echo events were emitted during patch_node */
      CHECK(events.size() == count_before_patches);

      /* 3. Cross-thread patch_node marshaling onto Qt GUI thread */
      ui_abi_status_t worker_status = UI_ERR_BACKEND_FAILURE;
      std::thread worker([&]() {
        ui::AbiPatchOpView p(ui::PatchOp::value_str("199.9"));
        worker_status =
            inst->vtable->patch_node(inst->impl, "metric_power", p.data());
      });
      worker.join();
      CHECK(worker_status == UI_OK);
      QCoreApplication::processEvents();
      CHECK(metric_power->text() == QStringLiteral("199.9 W"));
      CHECK(events.size() == count_before_patches);

      /* 4. Error-code enforcement */
      {
        ui::AbiPatchOpView p(ui::PatchOp::visible(false));
        CHECK(inst->vtable->patch_node(inst->impl, "does_not_exist",
                                       p.data()) == UI_ERR_NOT_FOUND);
      }
      {
        ui::AbiPatchOpView p(ui::PatchOp::checked(true));
        CHECK(inst->vtable->patch_node(inst->impl, "refresh_btn", p.data()) ==
              UI_ERR_TYPE_MISMATCH);
      }
      {
        ui::AbiPatchOpView p(ui::PatchOp::value_double(100.0));
        CHECK(inst->vtable->patch_node(inst->impl, "alert_banner", p.data()) ==
              UI_ERR_TYPE_MISMATCH);
      }
      {
        ui::AbiPatchOpView p(ui::PatchOp::active_tab("nonexistent_tab"));
        CHECK(inst->vtable->patch_node(inst->impl, "main_tabs", p.data()) ==
              UI_ERR_NOT_FOUND);
      }
    }
  }

  /* Clean teardown strictly before dlclose() */
  CHECK(inst->vtable->set_event_callback(inst->impl, nullptr, nullptr) ==
        UI_OK);
  inst->vtable->destroy(inst->impl);
  inst = nullptr;

  CHECK(dlclose(dl_handle) == 0);

  if (g_failures > 0) {
    std::cerr << "test_qt6_plugin_smoke FAILED with " << g_failures
              << " failure(s)\n";
    return EXIT_FAILURE;
  }
  if (canonical) {
    for (const auto& ev : events) {
      std::cout << "EVENT|" << ev.node_id << "|" << ev.action_id << "|"
                << static_cast<int>(ev.kind) << "|";
      switch (ev.kind) {
        case UI_EVENT_NONE:
          std::cout << "NONE";
          break;
        case UI_EVENT_STRING:
          std::cout << ev.str_val;
          break;
        case UI_EVENT_BOOL:
          std::cout << (ev.bool_val ? "1" : "0");
          break;
        case UI_EVENT_DOUBLE:
          std::cout << static_cast<long long>(std::llround(ev.double_val));
          break;
      }
      std::cout << "\n";
    }
    std::cout << "PATCH_PARITY=OK\n" << std::flush;
    return EXIT_SUCCESS;
  }
  std::cout << "test_qt6_plugin_smoke PASSED (all Phase 3 Qt6 plugin checks "
               "green)\n";
  return EXIT_SUCCESS;
}
