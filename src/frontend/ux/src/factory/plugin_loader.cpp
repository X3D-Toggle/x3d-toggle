#include "plugin_loader.hpp"

#include "core/abi_bridge.hpp"

#include <dlfcn.h>

#include <cstdlib>
#include <sstream>
#include <utility>

namespace ui::factory {

namespace {

std::string plugin_filename_for(std::string_view backend) {
  return "libui_backend_" + std::string(backend) + ".so";
}

bool is_supported_backend(std::string_view name) {
  return name == "qt6" || name == "gtk4";
}

}  // namespace

std::string LoadError::format() const {
  std::ostringstream oss;
  oss << "Failed to load UI backend '" << backend << "': " << message;
  if (!attempted_paths.empty()) {
    oss << " (searched: " << attempted_paths << ")";
  }
  return oss.str();
}

std::string resolve_backend_name(const BackendConfig& cfg) {
  if (cfg.cli_backend.has_value() && !cfg.cli_backend->empty()) {
    return *cfg.cli_backend;
  }
  if (const char* env_backend = std::getenv("UI_BACKEND");
      env_backend && env_backend[0] != '\0') {
    return std::string(env_backend);
  }
  return cfg.primary_backend;
}

std::vector<std::filesystem::path> resolve_plugin_candidates(
    const BackendConfig& cfg, std::string_view backend_name) {
  const std::string filename = plugin_filename_for(backend_name);
  std::vector<std::filesystem::path> candidates;

  auto push_unique = [&](const std::filesystem::path& dir) {
    if (dir.empty()) {
      return;
    }
    const std::filesystem::path full = dir / filename;
    for (const auto& existing : candidates) {
      if (existing == full) {
        return;
      }
    }
    candidates.push_back(full);
  };

  if (cfg.cli_plugin_dir.has_value()) {
    push_unique(*cfg.cli_plugin_dir);
  }
  if (const char* x3d_env_dir = std::getenv("X3D_TOGGLE_PLUGIN_DIR");
      x3d_env_dir && x3d_env_dir[0] != '\0') {
    push_unique(std::filesystem::path(x3d_env_dir));
  }
  if (const char* env_dir = std::getenv("UI_PLUGIN_DIR");
      env_dir && env_dir[0] != '\0') {
    push_unique(std::filesystem::path(env_dir));
  }
  if (cfg.prefer_install_plugins) {
    push_unique(cfg.install_plugin_dir);
    push_unique(cfg.build_plugin_dir);
    if (!cfg.build_plugin_dir.empty()) {
      push_unique(cfg.build_plugin_dir / "plugins");
    }
  } else {
    push_unique(cfg.build_plugin_dir);
    if (!cfg.build_plugin_dir.empty()) {
      push_unique(cfg.build_plugin_dir / "plugins");
    }
    push_unique(cfg.install_plugin_dir);
  }
  return candidates;
}

void PluginFacade::abi_event_trampoline(const ui_abi_event_t* event,
                                        void* userdata) noexcept {
  try {
    if (!event || !userdata) {
      return;
    }
    auto* bus = static_cast<ui::EventBus*>(userdata);
    bus->emit(ui::from_abi_event(*event));
  } catch (...) {
  }
}

PluginFacade::PluginFacade(std::string backend_name,
                           std::filesystem::path loaded_path, void* dl_handle,
                           ui_abi_instance_t* instance,
                           std::unique_ptr<ui::EventBus> events)
    : backend_name_(std::move(backend_name)),
      loaded_path_(std::move(loaded_path)),
      dl_handle_(dl_handle),
      instance_(instance),
      events_(std::move(events)) {}

PluginFacade::PluginFacade(PluginFacade&& other) noexcept
    : backend_name_(std::move(other.backend_name_)),
      loaded_path_(std::move(other.loaded_path_)),
      dl_handle_(std::exchange(other.dl_handle_, nullptr)),
      instance_(std::exchange(other.instance_, nullptr)),
      events_(std::move(other.events_)) {}

PluginFacade& PluginFacade::operator=(PluginFacade&& other) noexcept {
  if (this != &other) {
    teardown();
    backend_name_ = std::move(other.backend_name_);
    loaded_path_ = std::move(other.loaded_path_);
    dl_handle_ = std::exchange(other.dl_handle_, nullptr);
    instance_ = std::exchange(other.instance_, nullptr);
    events_ = std::move(other.events_);
  }
  return *this;
}

PluginFacade::~PluginFacade() { teardown(); }

void PluginFacade::teardown() noexcept {
  if (instance_ && instance_->vtable) {
    if (instance_->vtable->set_event_callback) {
      (void)instance_->vtable->set_event_callback(instance_->impl, nullptr,
                                                  nullptr);
    }
    if (instance_->vtable->destroy) {
      instance_->vtable->destroy(instance_->impl);
    }
  }
  instance_ = nullptr;
  if (events_) {
    events_->clear();
  }
  if (dl_handle_) {
    (void)dlclose(dl_handle_);
    dl_handle_ = nullptr;
  }
}

std::pair<std::unique_ptr<PluginFacade>, std::optional<LoadError>>
PluginFacade::create(const BackendConfig& cfg) {
  const std::string backend = resolve_backend_name(cfg);
  if (!is_supported_backend(backend)) {
    return {nullptr,
            LoadError{backend, "",
                      "unsupported backend name (expected 'qt6' or 'gtk4')"}};
  }

  const auto candidates = resolve_plugin_candidates(cfg, backend);
  std::ostringstream searched;
  std::string last_dl_error;

  std::filesystem::path chosen_path;
  void* handle = nullptr;

  for (std::size_t i = 0; i < candidates.size(); ++i) {
    if (i > 0) {
      searched << ", ";
    }
    searched << candidates[i].string();
    if (!std::filesystem::exists(candidates[i])) {
      continue;
    }
    (void)dlerror();
    handle = dlopen(candidates[i].c_str(), RTLD_NOW | RTLD_LOCAL);
    if (handle) {
      chosen_path = candidates[i];
      break;
    }
    const char* err = dlerror();
    last_dl_error = err ? std::string(err) : "unknown dlopen failure";
  }

  if (!handle) {
    const std::string msg =
        last_dl_error.empty()
            ? "plugin shared module not found in any search directory"
            : ("dlopen failed: " + last_dl_error);
    return {nullptr, LoadError{backend, searched.str(), msg}};
  }

  (void)dlerror();
  void* raw_sym = dlsym(handle, "ui_backend_create");
  const char* sym_err = dlerror();
  if (!raw_sym || sym_err != nullptr) {
    const std::string err_msg =
        std::string("dlsym(ui_backend_create) failed: ") +
        (sym_err ? sym_err : "null symbol");
    (void)dlclose(handle);
    return {nullptr, LoadError{backend, chosen_path.string(), err_msg}};
  }

  auto create_fn = reinterpret_cast<ui_backend_create_fn>(raw_sym);
  ui_abi_instance_t* instance = create_fn(UI_PLUGIN_ABI_VERSION);
  if (!instance) {
    (void)dlclose(handle);
    return {nullptr,
            LoadError{backend, chosen_path.string(),
                      "ui_backend_create returned null (ABI mismatch or "
                      "backend init failure)"}};
  }

  if (instance->abi_version != UI_PLUGIN_ABI_VERSION || !instance->vtable ||
      !instance->vtable->apply_theme || !instance->vtable->mount_layout ||
      !instance->vtable->patch_node || !instance->vtable->set_event_callback ||
      !instance->vtable->run || !instance->vtable->quit ||
      !instance->vtable->destroy) {
    if (instance->vtable && instance->vtable->destroy) {
      instance->vtable->destroy(instance->impl);
    }
    (void)dlclose(handle);
    return {nullptr,
            LoadError{backend, chosen_path.string(),
                      "plugin returned invalid ABI version or incomplete vtable"}};
  }

  auto bus = std::make_unique<ui::EventBus>();
  const ui_abi_status_t cb_status = instance->vtable->set_event_callback(
      instance->impl, &PluginFacade::abi_event_trampoline, bus.get());
  if (cb_status != UI_OK) {
    instance->vtable->destroy(instance->impl);
    (void)dlclose(handle);
    return {nullptr,
            LoadError{backend, chosen_path.string(),
                      "failed to register plugin event callback"}};
  }

  return {std::unique_ptr<PluginFacade>(new PluginFacade(
              backend, std::move(chosen_path), handle, instance,
              std::move(bus))),
          std::nullopt};
}

ui_abi_status_t PluginFacade::apply_theme(const ui::ThemeTokens& tokens) {
  if (!instance_ || !instance_->vtable) {
    return UI_ERR_BACKEND_FAILURE;
  }
  ui::AbiThemeView view(tokens);
  return instance_->vtable->apply_theme(instance_->impl, view.data());
}

ui_abi_status_t PluginFacade::mount_layout(const ui::LayoutIR& layout) {
  if (!instance_ || !instance_->vtable) {
    return UI_ERR_BACKEND_FAILURE;
  }
  ui::AbiLayoutView view(layout);
  return instance_->vtable->mount_layout(instance_->impl, view.data());
}

ui_abi_status_t PluginFacade::patch_node(std::string_view node_id,
                                         const ui::PatchOp& op) {
  if (!instance_ || !instance_->vtable) {
    return UI_ERR_BACKEND_FAILURE;
  }
  const std::string id_str(node_id);
  ui::AbiPatchOpView op_view(op);
  return instance_->vtable->patch_node(instance_->impl, id_str.c_str(),
                                       op_view.data());
}

ui_abi_status_t PluginFacade::run() {
  if (!instance_ || !instance_->vtable) {
    return UI_ERR_BACKEND_FAILURE;
  }
  return instance_->vtable->run(instance_->impl);
}

ui_abi_status_t PluginFacade::quit() {
  if (!instance_ || !instance_->vtable) {
    return UI_ERR_BACKEND_FAILURE;
  }
  return instance_->vtable->quit(instance_->impl);
}

}  // namespace ui::factory
