#pragma once

#include "core/ui_facade.hpp"
#include "ui_plugin_abi.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ui::factory {

struct BackendConfig {
  std::optional<std::string> cli_backend;
  std::optional<std::filesystem::path> cli_plugin_dir;
  std::filesystem::path build_plugin_dir;
  std::filesystem::path install_plugin_dir;
  std::string primary_backend = "qt6";
  bool prefer_install_plugins = false;
};

struct LoadError {
  std::string backend;
  std::string attempted_paths;
  std::string message;

  [[nodiscard]] std::string format() const;
};

[[nodiscard]] std::string resolve_backend_name(const BackendConfig& cfg);

[[nodiscard]] std::vector<std::filesystem::path> resolve_plugin_candidates(
    const BackendConfig& cfg, std::string_view backend_name);

class PluginFacade final : public ui::UiFacade {
 public:
  static std::pair<std::unique_ptr<PluginFacade>, std::optional<LoadError>>
  create(const BackendConfig& cfg);

  ~PluginFacade() override;

  PluginFacade(PluginFacade&& other) noexcept;
  PluginFacade& operator=(PluginFacade&& other) noexcept;
  PluginFacade(const PluginFacade&) = delete;
  PluginFacade& operator=(const PluginFacade&) = delete;

  [[nodiscard]] ui_abi_status_t apply_theme(
      const ui::ThemeTokens& tokens) override;
  [[nodiscard]] ui_abi_status_t mount_layout(
      const ui::LayoutIR& layout) override;
  [[nodiscard]] ui_abi_status_t patch_node(std::string_view node_id,
                                           const ui::PatchOp& op) override;
  [[nodiscard]] ui::EventBus& events() noexcept override { return *events_; }
  [[nodiscard]] ui_abi_status_t run() override;
  [[nodiscard]] ui_abi_status_t quit() override;

  [[nodiscard]] const std::string& backend_name() const noexcept {
    return backend_name_;
  }
  [[nodiscard]] const std::filesystem::path& loaded_path() const noexcept {
    return loaded_path_;
  }

 private:
  PluginFacade(std::string backend_name, std::filesystem::path loaded_path,
               void* dl_handle, ui_abi_instance_t* instance,
               std::unique_ptr<ui::EventBus> events);

  void teardown() noexcept;
  static void abi_event_trampoline(const ui_abi_event_t* event,
                                   void* userdata) noexcept;

  std::string backend_name_;
  std::filesystem::path loaded_path_;
  void* dl_handle_ = nullptr;
  ui_abi_instance_t* instance_ = nullptr;
  std::unique_ptr<ui::EventBus> events_;
};

}  // namespace ui::factory
