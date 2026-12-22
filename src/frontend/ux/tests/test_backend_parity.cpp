#include "factory/plugin_loader.hpp"

#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <utility>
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
                   ("x3d_ux_parity_bw_" + std::to_string(self_pid));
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

struct ChildResult {
  int exit_code = -1;
  std::string stdout_text;
  std::string stderr_text;
};

ChildResult run_child_process(
    const std::string& exe_path, const std::vector<std::string>& args,
    const std::vector<std::pair<std::string, std::string>>& env_overrides) {
  ChildResult res;
  int out_pipe[2] = {-1, -1};
  int err_pipe[2] = {-1, -1};
  if (pipe(out_pipe) != 0 || pipe(err_pipe) != 0) {
    return res;
  }

  const pid_t pid = fork();
  if (pid < 0) {
    close(out_pipe[0]);
    close(out_pipe[1]);
    close(err_pipe[0]);
    close(err_pipe[1]);
    return res;
  }

  if (pid == 0) {
    close(out_pipe[0]);
    close(err_pipe[0]);
    (void)dup2(out_pipe[1], STDOUT_FILENO);
    (void)dup2(err_pipe[1], STDERR_FILENO);
    close(out_pipe[1]);
    close(err_pipe[1]);

    for (const auto& [k, v] : env_overrides) {
      if (v.empty()) {
        unsetenv(k.c_str());
      } else {
        setenv(k.c_str(), v.c_str(), 1);
      }
    }

    std::vector<char*> argv;
    argv.reserve(args.size() + 2);
    argv.push_back(const_cast<char*>(exe_path.c_str()));
    for (const auto& a : args) {
      argv.push_back(const_cast<char*>(a.c_str()));
    }
    argv.push_back(nullptr);

    execv(exe_path.c_str(), argv.data());
    _exit(127);
  }

  close(out_pipe[1]);
  close(err_pipe[1]);

  char buf[4096];
  ssize_t n = 0;
  while ((n = read(out_pipe[0], buf, sizeof(buf))) > 0) {
    res.stdout_text.append(buf, static_cast<std::size_t>(n));
  }
  while ((n = read(err_pipe[0], buf, sizeof(buf))) > 0) {
    res.stderr_text.append(buf, static_cast<std::size_t>(n));
  }
  close(out_pipe[0]);
  close(err_pipe[0]);

  int status = 0;
  if (waitpid(pid, &status, 0) >= 0 && WIFEXITED(status)) {
    res.exit_code = WEXITSTATUS(status);
  }
  return res;
}

void test_factory_resolution_logic() {
  ui::factory::BackendConfig cfg;
  cfg.primary_backend = "qt6";
  cfg.build_plugin_dir = "/tmp/build";
  cfg.install_plugin_dir = "/usr/lib/x3d-toggle-ux/plugins";

  unsetenv("UI_BACKEND");
  CHECK(ui::factory::resolve_backend_name(cfg) == "qt6");

  setenv("UI_BACKEND", "gtk4", 1);
  CHECK(ui::factory::resolve_backend_name(cfg) == "gtk4");

  cfg.cli_backend = "qt6";
  CHECK(ui::factory::resolve_backend_name(cfg) == "qt6");
  unsetenv("UI_BACKEND");

  /* Invalid backend produces structured LoadError */
  cfg.cli_backend = "unknown_toolkit";
  auto [facade, err] = ui::factory::PluginFacade::create(cfg);
  CHECK(facade == nullptr);
  CHECK(err.has_value());
  CHECK(!err->format().empty());
}

}  // namespace

int main() {
  ScopedBroadwayDisplay broadway_guard;
  test_factory_resolution_logic();

  const std::string host_exe = UI_HOST_BIN_PATH;
  const std::string plugin_dir = UI_BUILD_PLUGIN_DIR;
  const std::string theme_path =
      (std::filesystem::path(UI_SCHEMA_DIR) / "theme_tokens.json").string();
  const std::string layout_path =
      (std::filesystem::path(UI_SCHEMA_DIR) / "layout_ir.json").string();

  std::vector<std::string> enabled_backends;
  std::vector<std::string> host_reports;
  std::vector<std::string> event_reports;

#if defined(UI_HAVE_QT6) && UI_HAVE_QT6
  {
    enabled_backends.push_back("qt6");
    const auto host_res = run_child_process(
        host_exe,
        {"--backend=qt6", "--plugin-dir=" + plugin_dir,
         "--theme=" + theme_path, "--layout=" + layout_path, "--parity-check"},
        {{"QT_QPA_PLATFORM", "offscreen"}});
    if (host_res.exit_code != 0) {
      std::cerr << "[FAIL] host qt6 stderr:\n" << host_res.stderr_text << "\n";
    }
    CHECK(host_res.exit_code == 0);
    host_reports.push_back(host_res.stdout_text);

    const auto smoke_res = run_child_process(
        UI_QT6_SMOKE_BIN, {"--canonical"}, {{"QT_QPA_PLATFORM", "offscreen"}});
    if (smoke_res.exit_code != 0) {
      std::cerr << "[FAIL] smoke qt6 stderr:\n" << smoke_res.stderr_text << "\n";
    }
    CHECK(smoke_res.exit_code == 0);
    event_reports.push_back(smoke_res.stdout_text);
  }
#endif

#if defined(UI_HAVE_GTK4) && UI_HAVE_GTK4
  {
    enabled_backends.push_back("gtk4");
    const auto host_res = run_child_process(
        host_exe,
        {"--backend=gtk4", "--plugin-dir=" + plugin_dir,
         "--theme=" + theme_path, "--layout=" + layout_path, "--parity-check"},
        {});
    if (host_res.exit_code != 0) {
      std::cerr << "[FAIL] host gtk4 stderr:\n" << host_res.stderr_text << "\n";
    }
    CHECK(host_res.exit_code == 0);
    host_reports.push_back(host_res.stdout_text);

    const auto smoke_res =
        run_child_process(UI_GTK4_SMOKE_BIN, {"--canonical"}, {});
    if (smoke_res.exit_code != 0) {
      std::cerr << "[FAIL] smoke gtk4 stderr:\n"
                << smoke_res.stderr_text << "\n";
    }
    CHECK(smoke_res.exit_code == 0);
    event_reports.push_back(smoke_res.stdout_text);
  }
#endif

  CHECK(!enabled_backends.empty());

  /* Assert exact cross-backend parity across all enabled child processes */
  for (std::size_t i = 1; i < host_reports.size(); ++i) {
    if (host_reports[i] != host_reports[0]) {
      std::cerr << "[FAIL] Host parity mismatch between " << enabled_backends[0]
                << " and " << enabled_backends[i] << "\n--- "
                << enabled_backends[0] << " ---\n"
                << host_reports[0] << "--- " << enabled_backends[i] << " ---\n"
                << host_reports[i];
      ++g_failures;
    }
  }

  for (std::size_t i = 1; i < event_reports.size(); ++i) {
    if (event_reports[i] != event_reports[0]) {
      std::cerr << "[FAIL] Event parity mismatch between "
                << enabled_backends[0] << " and " << enabled_backends[i]
                << "\n--- " << enabled_backends[0] << " ---\n"
                << event_reports[0] << "--- " << enabled_backends[i] << " ---\n"
                << event_reports[i];
      ++g_failures;
    }
  }

  if (g_failures > 0) {
    std::cerr << "test_backend_parity FAILED with " << g_failures
              << " failure(s)\n";
    return EXIT_FAILURE;
  }

  std::cout << "test_backend_parity PASSED (" << enabled_backends.size()
            << " backend(s) verified with byte-identical parity)\n";
  return EXIT_SUCCESS;
}
