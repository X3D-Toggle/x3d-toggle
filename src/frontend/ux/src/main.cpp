#include "core/abi_bridge.hpp"
#include "core/event_bus.hpp"
#include "core/layout_ir.hpp"
#include "core/theme_tokens.hpp"
#include "factory/plugin_loader.hpp"

#include "libc.h"

#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace {

struct CliOptions {
  ui::factory::BackendConfig backend_cfg;
  std::filesystem::path theme_path;
  std::filesystem::path layout_path;
  std::string env_mode;
  std::filesystem::path runtime_dir;
  std::filesystem::path ipc_socket_path;
  std::filesystem::path config_dir;
  std::filesystem::path sysroot;
  bool parity_check = false;
  bool ipc_probe = false;
  bool show_help = false;
};

std::string getenv_nonempty(const char* name) {
  if (const char* val = std::getenv(name); val != nullptr && val[0] != '\0') {
    return std::string(val);
  }
  return {};
}

bool is_valid_env_mode(std::string_view mode) {
  return mode == "isolated" || mode == "immutable" || mode == "workbench";
}

std::filesystem::path strip_trailing_slashes(const std::filesystem::path& p) {
  std::string s = p.string();
  while (s.size() > 1U && s.back() == '/') {
    s.pop_back();
  }
  return std::filesystem::path(s);
}

std::filesystem::path resolve_default_schema_file(const char* filename) {
  const std::filesystem::path build_schema =
      std::filesystem::path(UI_DEFAULT_SCHEMA_DIR) / filename;
  if (std::filesystem::exists(build_schema)) {
    return build_schema;
  }
  return std::filesystem::path(UI_INSTALL_SCHEMA_DIR) / filename;
}

bool match_value_arg(int argc, char** argv, int& idx, std::string_view flag,
                     std::string& out_val) {
  const std::string_view arg(argv[idx]);
  if (arg == flag) {
    if (idx + 1 >= argc) {
      std::cerr << "Missing value for option: " << flag << "\n";
      return false;
    }
    ++idx;
    out_val = argv[idx];
    return true;
  }
  if (arg.starts_with(flag) && arg.size() > flag.size() &&
      arg[flag.size()] == '=') {
    out_val = std::string(arg.substr(flag.size() + 1U));
    return true;
  }
  return false;
}

bool parse_args(int argc, char** argv, CliOptions& opts) {
  opts.backend_cfg.build_plugin_dir = UI_BUILD_PLUGIN_DIR;
  opts.backend_cfg.install_plugin_dir = UI_INSTALL_PLUGIN_DIR;
  opts.backend_cfg.primary_backend = UI_PRIMARY_BACKEND;
  opts.theme_path = resolve_default_schema_file("theme_tokens.json");
  opts.layout_path = resolve_default_schema_file("layout_ir.json");

  if (!getenv_nonempty("INVOCATION_ID").empty()) {
    opts.env_mode = "isolated";
  } else {
    opts.env_mode = "immutable";
  }

  if (const std::string env_mode = getenv_nonempty("X3D_TOGGLE_ENV");
      !env_mode.empty()) {
    if (!is_valid_env_mode(env_mode)) {
      std::cerr << "Invalid X3D_TOGGLE_ENV value: " << env_mode << "\n";
      return false;
    }
    opts.env_mode = env_mode;
  }

  std::optional<std::filesystem::path> runtime_override;
  std::optional<std::filesystem::path> config_override;
  std::optional<std::filesystem::path> sysroot_override;

  if (const std::string v = getenv_nonempty("X3D_TOGGLE_RUNTIME_DIR");
      !v.empty()) {
    runtime_override = std::filesystem::path(v);
  }
  if (const std::string v = getenv_nonempty("X3D_TOGGLE_CONFIG_DIR");
      !v.empty()) {
    config_override = std::filesystem::path(v);
  }
  if (const std::string v = getenv_nonempty("X3D_TOGGLE_SYSROOT"); !v.empty()) {
    sysroot_override = std::filesystem::path(v);
  }

  for (int i = 1; i < argc; ++i) {
    const std::string_view arg(argv[i]);
    std::string val;
    if (arg == "-h" || arg == "--help") {
      opts.show_help = true;
      return true;
    }
    if (arg == "--parity-check") {
      opts.parity_check = true;
    } else if (arg == "--ipc-probe") {
      opts.ipc_probe = true;
    } else if (arg == "--backend" || arg.starts_with("--backend=")) {
      if (!match_value_arg(argc, argv, i, "--backend", val)) {
        return false;
      }
      opts.backend_cfg.cli_backend = std::move(val);
    } else if (arg == "--plugin-dir" || arg.starts_with("--plugin-dir=")) {
      if (!match_value_arg(argc, argv, i, "--plugin-dir", val) || val.empty()) {
        std::cerr << "--plugin-dir cannot be empty\n";
        return false;
      }
      opts.backend_cfg.cli_plugin_dir = std::filesystem::path(val);
    } else if (arg == "--theme" || arg.starts_with("--theme=")) {
      if (!match_value_arg(argc, argv, i, "--theme", val)) {
        return false;
      }
      opts.theme_path = std::filesystem::path(val);
    } else if (arg == "--layout" || arg.starts_with("--layout=")) {
      if (!match_value_arg(argc, argv, i, "--layout", val)) {
        return false;
      }
      opts.layout_path = std::filesystem::path(val);
    } else if (arg == "--env" || arg.starts_with("--env=")) {
      if (!match_value_arg(argc, argv, i, "--env", val) ||
          !is_valid_env_mode(val)) {
        std::cerr << "Invalid --env mode: " << val << "\n";
        return false;
      }
      opts.env_mode = std::move(val);
    } else if (arg == "--runtime-dir" || arg.starts_with("--runtime-dir=")) {
      if (!match_value_arg(argc, argv, i, "--runtime-dir", val) ||
          val.empty()) {
        std::cerr << "--runtime-dir cannot be empty\n";
        return false;
      }
      runtime_override = std::filesystem::path(val);
    } else if (arg == "--config-dir" || arg.starts_with("--config-dir=")) {
      if (!match_value_arg(argc, argv, i, "--config-dir", val) || val.empty()) {
        std::cerr << "--config-dir cannot be empty\n";
        return false;
      }
      config_override = std::filesystem::path(val);
    } else if (arg == "--sysroot" || arg.starts_with("--sysroot=")) {
      if (!match_value_arg(argc, argv, i, "--sysroot", val)) {
        return false;
      }
      sysroot_override = std::filesystem::path(val);
    } else {
      std::cerr << "Unknown option: " << arg << "\n";
      return false;
    }
  }

  const std::string uid_str =
      std::to_string(static_cast<unsigned long>(geteuid()));
  const std::string xdg_runtime = getenv_nonempty("XDG_RUNTIME_DIR");
  const std::string xdg_cache = getenv_nonempty("XDG_CACHE_HOME");
  const std::string home = getenv_nonempty("HOME");

  if (runtime_override.has_value()) {
    opts.runtime_dir = strip_trailing_slashes(*runtime_override);
  } else if (opts.env_mode == "isolated") {
    opts.runtime_dir = "/run/x3d-toggle";
  } else if (opts.env_mode == "immutable") {
    if (!xdg_runtime.empty()) {
      opts.runtime_dir =
          strip_trailing_slashes(xdg_runtime) / "x3d-toggle-dev";
    } else {
      opts.runtime_dir = std::filesystem::path("/tmp") /
                         ("x3d-toggle-dev-" + uid_str);
    }
  } else {
    if (!xdg_runtime.empty()) {
      opts.runtime_dir =
          strip_trailing_slashes(xdg_runtime) / "x3d-toggle-workbench";
    } else {
      opts.runtime_dir = std::filesystem::path("/tmp") /
                         ("x3d-toggle-workbench-" + uid_str);
    }
  }
  opts.ipc_socket_path = opts.runtime_dir / "daemon.sock";

  if (config_override.has_value()) {
    opts.config_dir = strip_trailing_slashes(*config_override);
  } else if (opts.env_mode == "isolated") {
    opts.config_dir = "/etc/x3d-toggle.d";
  } else if (opts.env_mode == "immutable") {
    if (!xdg_cache.empty()) {
      opts.config_dir = strip_trailing_slashes(xdg_cache) / "x3d-toggle-dev" /
                        "config";
    } else if (!home.empty()) {
      opts.config_dir = strip_trailing_slashes(home) / ".cache" /
                        "x3d-toggle-dev" / "config";
    } else {
      opts.config_dir = opts.runtime_dir / "config";
    }
  } else {
    opts.config_dir = opts.runtime_dir / "config";
  }

  if (sysroot_override.has_value()) {
    opts.sysroot = strip_trailing_slashes(*sysroot_override);
  }

  opts.backend_cfg.prefer_install_plugins =
      (opts.env_mode == "isolated" &&
       !opts.backend_cfg.cli_plugin_dir.has_value() &&
       getenv_nonempty("X3D_TOGGLE_PLUGIN_DIR").empty() &&
       getenv_nonempty("UI_PLUGIN_DIR").empty());

  return true;
}

void print_help() {
  std::cout
      << "Usage: x3d-toggle-ux [OPTIONS]\n"
      << "  --env=isolated|immutable|workbench  Select runtime strategy "
         "(env: X3D_TOGGLE_ENV)\n"
      << "  --backend=qt6|gtk4                  Select backend plugin (env: "
         "UI_BACKEND, default: "
      << UI_PRIMARY_BACKEND << ")\n"
      << "  --runtime-dir=<dir>                 Override IPC runtime "
         "directory (env: X3D_TOGGLE_RUNTIME_DIR)\n"
      << "  --plugin-dir=<dir>                  Override plugin search "
         "directory (env: X3D_TOGGLE_PLUGIN_DIR / UI_PLUGIN_DIR)\n"
      << "  --config-dir=<dir>                  Override config directory "
         "(env: X3D_TOGGLE_CONFIG_DIR)\n"
      << "  --sysroot=<dir>                     Override root prefix "
         "(env: X3D_TOGGLE_SYSROOT)\n"
      << "  --theme=<path>                      Path to v1.0.0 "
         "theme_tokens.json\n"
      << "  --layout=<path>                     Path to v1.0.0 "
         "layout_ir.json\n"
      << "  --parity-check                      Run deterministic host-side "
         "parity verification and exit\n"
      << "  --ipc-probe                         Verify AF_UNIX daemon IPC "
         "and local plugin resolution, then exit\n";
}

bool query_daemon_ipc(const std::filesystem::path& sock_path,
                      std::string_view cmd, std::string& out_response,
                      int timeout_ms = 1000) {
  out_response.clear();
  const std::string sock_str = sock_path.string();
  struct sockaddr_un addr {};
  if (sock_str.empty() || sock_str.size() >= sizeof(addr.sun_path)) {
    return false;
  }

  const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) {
    return false;
  }

  addr.sun_family = AF_UNIX;
  std::memcpy(addr.sun_path, sock_str.c_str(), sock_str.size() + 1U);

  if (connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) !=
      0) {
    close(fd);
    return false;
  }

  const std::string wire = std::string(cmd) + "\n";
  std::size_t sent = 0U;
  while (sent < wire.size()) {
    const ssize_t n = write(fd, wire.data() + sent, wire.size() - sent);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      close(fd);
      return false;
    }
    if (n == 0) {
      close(fd);
      return false;
    }
    sent += static_cast<std::size_t>(n);
  }

  struct pollfd pfd {};
  pfd.fd = fd;
  pfd.events = POLLIN;
  if (poll(&pfd, 1, timeout_ms) <= 0) {
    close(fd);
    return false;
  }

  char buf[1024];
  while (out_response.size() < 4096U) {
    const ssize_t n = read(fd, buf, sizeof(buf));
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      break;
    }
    if (n == 0) {
      break;
    }
    out_response.append(buf, static_cast<std::size_t>(n));
    if (out_response.find('\n') != std::string::npos) {
      break;
    }
  }
  close(fd);

  while (!out_response.empty() &&
         (out_response.back() == '\n' || out_response.back() == '\r')) {
    out_response.pop_back();
  }
  return !out_response.empty();
}

int run_ipc_probe(const CliOptions& opts, ui::factory::PluginFacade& facade) {
  std::string pong;
  if (!query_daemon_ipc(opts.ipc_socket_path, "PING", pong) ||
      !pong.starts_with("OK PONG")) {
    std::cerr << "IPC probe PING failed on " << opts.ipc_socket_path.string()
              << "\n";
    return EXIT_FAILURE;
  }

  std::string status;
  if (!query_daemon_ipc(opts.ipc_socket_path, "STATUS", status) ||
      !status.starts_with("OK ")) {
    std::cerr << "IPC probe STATUS failed on " << opts.ipc_socket_path.string()
              << "\n";
    return EXIT_FAILURE;
  }

  if (facade.patch_node("alert_banner", ui::PatchOp::visible(false)) != UI_OK) {
    std::cerr << "IPC probe failed to patch UI facade\n";
    return EXIT_FAILURE;
  }

  std::cout << "UX_ENV=" << opts.env_mode << "\n"
            << "UX_BACKEND=" << facade.backend_name() << "\n"
            << "UX_LOADED_PLUGIN=" << facade.loaded_path().string() << "\n"
            << "UX_IPC_SOCKET=" << opts.ipc_socket_path.string() << "\n"
            << "UX_IPC_STATUS=" << status << "\n"
            << std::flush;
  return EXIT_SUCCESS;
}

int run_parity_sequence(ui::factory::PluginFacade& facade) {
  std::atomic<int> echoed_events{0};
  const auto sub = facade.events().subscribe_all(
      [&](const ui::UiEvent&) { echoed_events.fetch_add(1); });

  const ui_abi_status_t s_alert =
      facade.patch_node("alert_banner", ui::PatchOp::visible(true));
  const ui_abi_status_t s_power_val =
      facade.patch_node("metric_power", ui::PatchOp::value_str("185.4"));
  const ui_abi_status_t s_power_var = facade.patch_node(
      "metric_power", ui::PatchOp::variant(ui::SemanticVariant::Critical));
  const ui_abi_status_t s_toggle =
      facade.patch_node("toggle_affinity", ui::PatchOp::checked(false));
  const ui_abi_status_t s_slider =
      facade.patch_node("slider_power_cap", ui::PatchOp::value_double(200.0));
  const ui_abi_status_t s_tabs =
      facade.patch_node("main_tabs", ui::PatchOp::active_tab("tab_controls"));

  const ui_abi_status_t s_not_found =
      facade.patch_node("missing_node_id", ui::PatchOp::visible(false));
  const ui_abi_status_t s_type_mismatch =
      facade.patch_node("refresh_btn", ui::PatchOp::checked(true));
  const ui_abi_status_t s_bad_tab =
      facade.patch_node("main_tabs", ui::PatchOp::active_tab("missing_tab"));

  ui_abi_status_t s_worker_patch = UI_ERR_BACKEND_FAILURE;
  std::thread worker([&]() {
    s_worker_patch =
        facade.patch_node("metric_power", ui::PatchOp::value_str("191.2"));
  });
  worker.join();

  (void)facade.events().unsubscribe(sub);

  std::cout << "PARITY_ALERT=" << static_cast<int>(s_alert) << "\n"
            << "PARITY_POWER_VAL=" << static_cast<int>(s_power_val) << "\n"
            << "PARITY_POWER_VAR=" << static_cast<int>(s_power_var) << "\n"
            << "PARITY_TOGGLE=" << static_cast<int>(s_toggle) << "\n"
            << "PARITY_SLIDER=" << static_cast<int>(s_slider) << "\n"
            << "PARITY_TABS=" << static_cast<int>(s_tabs) << "\n"
            << "PARITY_NOT_FOUND=" << static_cast<int>(s_not_found) << "\n"
            << "PARITY_TYPE_MISMATCH=" << static_cast<int>(s_type_mismatch)
            << "\n"
            << "PARITY_BAD_TAB=" << static_cast<int>(s_bad_tab) << "\n"
            << "PARITY_WORKER_PATCH=" << static_cast<int>(s_worker_patch)
            << "\n"
            << "PARITY_ECHOED_EVENTS=" << echoed_events.load() << "\n"
            << std::flush;

  const bool all_ok = (s_alert == UI_OK) && (s_power_val == UI_OK) &&
                      (s_power_var == UI_OK) && (s_toggle == UI_OK) &&
                      (s_slider == UI_OK) && (s_tabs == UI_OK) &&
                      (s_not_found == UI_ERR_NOT_FOUND) &&
                      (s_type_mismatch == UI_ERR_TYPE_MISMATCH) &&
                      (s_bad_tab == UI_ERR_NOT_FOUND) &&
                      (s_worker_patch == UI_OK) &&
                      (echoed_events.load() == 0);
  return all_ok ? EXIT_SUCCESS : EXIT_FAILURE;
}

}  // namespace

int main(int argc, char** argv) {
  CliOptions opts;
  if (!parse_args(argc, argv, opts)) {
    print_help();
    return EXIT_FAILURE;
  }
  if (opts.show_help) {
    print_help();
    return EXIT_SUCCESS;
  }

  const auto theme_res = ui::load_theme_tokens_file(opts.theme_path);
  if (!theme_res.ok()) {
    std::cerr << "Theme validation error: " << theme_res.error->format()
              << "\n";
    return EXIT_FAILURE;
  }

  const auto layout_res = ui::load_layout_ir_file(opts.layout_path);
  if (!layout_res.ok()) {
    std::cerr << "Layout validation error: " << layout_res.error->format()
              << "\n";
    return EXIT_FAILURE;
  }

  auto [facade, load_err] = ui::factory::PluginFacade::create(opts.backend_cfg);
  if (!facade) {
    std::cerr << load_err->format() << "\n";
    return EXIT_FAILURE;
  }

  if (facade->apply_theme(*theme_res.value) != UI_OK) {
    std::cerr << "Backend failed to apply theme\n";
    return EXIT_FAILURE;
  }
  if (facade->mount_layout(*layout_res.value) != UI_OK) {
    std::cerr << "Backend failed to mount layout\n";
    return EXIT_FAILURE;
  }

  if (opts.parity_check) {
    return run_parity_sequence(*facade);
  }
  if (opts.ipc_probe) {
    return run_ipc_probe(opts, *facade);
  }

  (void)facade->events().subscribe("cmd.refresh", [&](const ui::UiEvent&) {
    std::string daemon_status;
    if (query_daemon_ipc(opts.ipc_socket_path, "STATUS", daemon_status, 250) &&
        daemon_status.starts_with("OK ")) {
      (void)facade->patch_node("alert_banner", ui::PatchOp::visible(false));
    }
    (void)facade->patch_node("metric_power", ui::PatchOp::value_str("124.8"));
  });
  (void)facade->events().subscribe("cmd.cancel", [&](const ui::UiEvent&) {
    (void)facade->patch_node("alert_banner", ui::PatchOp::visible(false));
  });
  (void)facade->events().subscribe(
      "cmd.emergency_override", [&](const ui::UiEvent&) {
        (void)facade->patch_node("alert_banner", ui::PatchOp::visible(true));
      });

  const ui_abi_status_t run_status = facade->run();
  return (run_status == UI_OK) ? EXIT_SUCCESS : EXIT_FAILURE;
}
