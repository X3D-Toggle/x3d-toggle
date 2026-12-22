#include "core/abi_bridge.hpp"
#include "core/event_bus.hpp"
#include "core/layout_ir.hpp"
#include "core/theme_tokens.hpp"
#include "ui_plugin_abi.h"

#include <adwaita.h>
#include <gtk/gtk.h>

#include <dlfcn.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace {

class ScopedBroadwayDisplay {
 public:
  ScopedBroadwayDisplay() {
    if (const char* bw = std::getenv("BROADWAY_DISPLAY"); bw && bw[0] != '\0') {
      return;
    }
    const char* headless = std::getenv("UI_HEADLESS_GTK4");
    if (!headless || std::strcmp(headless, "1") != 0) {
      return;
    }
    const pid_t self_pid = getpid();
    runtime_dir_ = std::filesystem::temp_directory_path() /
                   ("x3d_ux_bw_" + std::to_string(self_pid));
    std::filesystem::create_directories(runtime_dir_);
    const std::string display = ":" + std::to_string(10 + (self_pid % 80));
    const std::string sock = (runtime_dir_ / "httpd.sock").string();
    const std::string rt = runtime_dir_.string();

    pid_ = fork();
    if (pid_ == 0) {
      setenv("XDG_RUNTIME_DIR", rt.c_str(), 1);
      execlp("gtk4-broadwayd", "gtk4-broadwayd", "-u", sock.c_str(),
             display.c_str(), static_cast<char*>(nullptr));
      _exit(127);
    }
    if (pid_ > 0) {
      setenv("XDG_RUNTIME_DIR", rt.c_str(), 1);
      setenv("GDK_BACKEND", "broadway", 1);
      setenv("BROADWAY_DISPLAY", display.c_str(), 1);
      const std::filesystem::path bw_sock =
          runtime_dir_ / ("broadway" + display.substr(1) + ".socket");
      for (int i = 0; i < 40; ++i) {
        if (std::filesystem::exists(bw_sock)) {
          break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
      }
    }
  }

  ~ScopedBroadwayDisplay() {
    if (pid_ > 0) {
      kill(pid_, SIGTERM);
      int status = 0;
      (void)waitpid(pid_, &status, 0);
    }
    if (!runtime_dir_.empty()) {
      std::error_code ec;
      std::filesystem::remove_all(runtime_dir_, ec);
    }
  }

 private:
  pid_t pid_ = -1;
  std::filesystem::path runtime_dir_;
};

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

GtkWidget* find_widget_by_name(GtkWidget* root, const char* target_name) {
  if (!root || !target_name) {
    return nullptr;
  }
  const char* name = gtk_widget_get_name(root);
  if (name && std::strcmp(name, target_name) == 0) {
    return root;
  }
  if (ADW_IS_WINDOW(root)) {
    GtkWidget* content = adw_window_get_content(ADW_WINDOW(root));
    if (GtkWidget* found = find_widget_by_name(content, target_name)) {
      return found;
    }
  }
  if (GTK_IS_NOTEBOOK(root)) {
    const gint n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(root));
    for (gint i = 0; i < n; ++i) {
      GtkWidget* page = gtk_notebook_get_nth_page(GTK_NOTEBOOK(root), i);
      if (GtkWidget* found = find_widget_by_name(page, target_name)) {
        return found;
      }
    }
  }
  for (GtkWidget* child = gtk_widget_get_first_child(root); child != nullptr;
       child = gtk_widget_get_next_sibling(child)) {
    if (GtkWidget* found = find_widget_by_name(child, target_name)) {
      return found;
    }
  }
  return nullptr;
}

GtkWidget* find_main_window() {
  GListModel* toplevels = gtk_window_get_toplevels();
  const guint count = g_list_model_get_n_items(toplevels);
  for (guint i = 0; i < count; ++i) {
    gpointer item = g_list_model_get_item(toplevels, i);
    if (!item) {
      continue;
    }
    GtkWidget* w = GTK_WIDGET(item);
    const char* name = gtk_widget_get_name(w);
    const bool match = (name && std::strcmp(name, "x3d_main_window") == 0);
    g_object_unref(item);
    if (match) {
      return w;
    }
  }
  return nullptr;
}

void pump_glib_events() {
  GMainContext* ctx = g_main_context_default();
  while (g_main_context_iteration(ctx, FALSE)) {
  }
}

}  // namespace

int main(int argc, char** argv) {
  ScopedBroadwayDisplay broadway_guard;

  bool canonical = false;
  for (int i = 1; i < argc; ++i) {
    if (std::string(argv[i]) == "--canonical") {
      canonical = true;
    }
  }

  void* dl_handle = dlopen(UI_GTK4_PLUGIN_PATH, RTLD_NOW | RTLD_LOCAL);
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

  CHECK(inst->vtable->apply_theme(inst->impl, theme_view.data()) == UI_OK);
  CHECK(inst->vtable->mount_layout(inst->impl, layout_view.data()) == UI_OK);
  CHECK(inst->vtable->apply_theme(inst->impl, theme_view.data()) == UI_OK);
  CHECK(events.empty());

  GtkWidget* win = find_main_window();
  CHECK(win != nullptr);
  if (win) {
    GtkWidget* refresh_btn = find_widget_by_name(win, "refresh_btn");
    GtkWidget* alert_banner = find_widget_by_name(win, "alert_banner");
    GtkWidget* main_tabs = find_widget_by_name(win, "main_tabs");
    GtkWidget* metric_power = find_widget_by_name(win, "metric_power");
    GtkWidget* toggle_affinity = find_widget_by_name(win, "toggle_affinity");
    GtkWidget* slider_power_cap = find_widget_by_name(win, "slider_power_cap");
    GtkWidget* slider_readout =
        find_widget_by_name(win, "slider_power_cap_readout");

    CHECK(refresh_btn != nullptr);
    CHECK(alert_banner != nullptr);
    CHECK(main_tabs != nullptr);
    CHECK(metric_power != nullptr);
    CHECK(toggle_affinity != nullptr);
    CHECK(slider_power_cap != nullptr);
    CHECK(slider_readout != nullptr);

    if (refresh_btn && alert_banner && main_tabs && metric_power &&
        toggle_affinity && slider_power_cap && slider_readout) {
      CHECK(!gtk_widget_get_visible(alert_banner));
      CHECK(std::string(gtk_label_get_text(GTK_LABEL(metric_power))) ==
            "118.2 W");
      CHECK(gtk_switch_get_active(GTK_SWITCH(toggle_affinity)) == TRUE);
      CHECK(gtk_notebook_get_current_page(GTK_NOTEBOOK(main_tabs)) == 0);
      CHECK(std::string(gtk_label_get_text(GTK_LABEL(slider_readout))) ==
            "162 W");

      /* 1. Trigger user events through native GTK4 signals */
      g_signal_emit_by_name(refresh_btn, "clicked");
      CHECK(events.size() == 1U);
      CHECK(events.back().node_id == "refresh_btn");
      CHECK(events.back().action_id == "cmd.refresh");
      CHECK(events.back().kind == UI_EVENT_NONE);

      gtk_notebook_set_current_page(GTK_NOTEBOOK(main_tabs), 1);
      CHECK(events.size() == 2U);
      CHECK(events.back().node_id == "main_tabs");
      CHECK(events.back().action_id == "nav.tab_changed");
      CHECK(events.back().kind == UI_EVENT_STRING);
      CHECK(events.back().str_val == "tab_controls");

      gtk_switch_set_active(GTK_SWITCH(toggle_affinity), FALSE);
      CHECK(events.size() == 3U);
      CHECK(events.back().node_id == "toggle_affinity");
      CHECK(events.back().action_id == "cfg.toggle_affinity");
      CHECK(events.back().kind == UI_EVENT_BOOL);
      CHECK(events.back().bool_val == false);

      gtk_range_set_value(GTK_RANGE(slider_power_cap), 200.0);
      CHECK(events.size() == 4U);
      CHECK(events.back().node_id == "slider_power_cap");
      CHECK(events.back().action_id == "cfg.set_power_cap");
      CHECK(events.back().kind == UI_EVENT_DOUBLE);
      CHECK(std::fabs(events.back().double_val - 200.0) < 1e-9);
      CHECK(std::string(gtk_label_get_text(GTK_LABEL(slider_readout))) ==
            "200 W");

      /* 2. Programmatic patch_node updates + signal-echo suppression */
      const std::size_t count_before_patches = events.size();

      {
        ui::AbiPatchOpView p(ui::PatchOp::visible(true));
        CHECK(inst->vtable->patch_node(inst->impl, "alert_banner", p.data()) ==
              UI_OK);
        CHECK(gtk_widget_get_visible(alert_banner) == TRUE);
      }
      {
        ui::AbiPatchOpView p_val(ui::PatchOp::value_str("185.4"));
        ui::AbiPatchOpView p_var(
            ui::PatchOp::variant(ui::SemanticVariant::Critical));
        CHECK(inst->vtable->patch_node(inst->impl, "metric_power",
                                       p_val.data()) == UI_OK);
        CHECK(inst->vtable->patch_node(inst->impl, "metric_power",
                                       p_var.data()) == UI_OK);
        CHECK(std::string(gtk_label_get_text(GTK_LABEL(metric_power))) ==
              "185.4 W");
        CHECK(gtk_widget_has_css_class(metric_power, "variant-critical") ==
              TRUE);
      }
      {
        ui::AbiPatchOpView p_true(ui::PatchOp::checked(true));
        ui::AbiPatchOpView p_false(ui::PatchOp::checked(false));
        CHECK(inst->vtable->patch_node(inst->impl, "toggle_affinity",
                                       p_true.data()) == UI_OK);
        CHECK(gtk_switch_get_active(GTK_SWITCH(toggle_affinity)) == TRUE);
        CHECK(inst->vtable->patch_node(inst->impl, "toggle_affinity",
                                       p_false.data()) == UI_OK);
        CHECK(gtk_switch_get_active(GTK_SWITCH(toggle_affinity)) == FALSE);
      }
      {
        ui::AbiPatchOpView p_150(ui::PatchOp::value_double(150.0));
        ui::AbiPatchOpView p_200(ui::PatchOp::value_double(200.0));
        CHECK(inst->vtable->patch_node(inst->impl, "slider_power_cap",
                                       p_150.data()) == UI_OK);
        CHECK(std::string(gtk_label_get_text(GTK_LABEL(slider_readout))) ==
              "150 W");
        CHECK(inst->vtable->patch_node(inst->impl, "slider_power_cap",
                                       p_200.data()) == UI_OK);
        CHECK(std::string(gtk_label_get_text(GTK_LABEL(slider_readout))) ==
              "200 W");
      }
      {
        ui::AbiPatchOpView p_dash(ui::PatchOp::active_tab("tab_dashboard"));
        ui::AbiPatchOpView p_ctrl(ui::PatchOp::active_tab("tab_controls"));
        CHECK(inst->vtable->patch_node(inst->impl, "main_tabs",
                                       p_dash.data()) == UI_OK);
        CHECK(gtk_notebook_get_current_page(GTK_NOTEBOOK(main_tabs)) == 0);
        CHECK(inst->vtable->patch_node(inst->impl, "main_tabs",
                                       p_ctrl.data()) == UI_OK);
        CHECK(gtk_notebook_get_current_page(GTK_NOTEBOOK(main_tabs)) == 1);
      }

      CHECK(events.size() == count_before_patches);

      /* 3. Cross-thread patch_node marshaling via g_idle_add_full */
      ui_abi_status_t worker_status = UI_ERR_BACKEND_FAILURE;
      std::thread worker([&]() {
        ui::AbiPatchOpView p(ui::PatchOp::value_str("199.9"));
        worker_status =
            inst->vtable->patch_node(inst->impl, "metric_power", p.data());
      });
      worker.join();
      CHECK(worker_status == UI_OK);
      pump_glib_events();
      CHECK(std::string(gtk_label_get_text(GTK_LABEL(metric_power))) ==
            "199.9 W");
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

  CHECK(inst->vtable->set_event_callback(inst->impl, nullptr, nullptr) ==
        UI_OK);
  inst->vtable->destroy(inst->impl);
  inst = nullptr;
  pump_glib_events();

  CHECK(dlclose(dl_handle) == 0);

  if (g_failures > 0) {
    std::cerr << "test_gtk4_plugin_smoke FAILED with " << g_failures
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
  std::cout << "test_gtk4_plugin_smoke PASSED (all Phase 4 GTK4 plugin checks "
               "green)\n";
  return EXIT_SUCCESS;
}
