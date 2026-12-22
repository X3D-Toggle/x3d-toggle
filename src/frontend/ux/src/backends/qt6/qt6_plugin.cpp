#include "qt6_hydrator.hpp"
#include "ui_plugin_abi.h"

#include <QApplication>
#include <QMetaObject>
#include <QThread>

#include <memory>
#include <string>

namespace {

struct Qt6PluginImpl {
  int argc = 1;
  std::string prog_name = "x3d-toggle-ux";
  char* argv[2] = {nullptr, nullptr};
  std::unique_ptr<QApplication> owned_app;
  std::unique_ptr<ui::backends::qt6::Qt6Hydrator> hydrator;
  ui_abi_instance_t instance{};

  Qt6PluginImpl() {
    argv[0] = prog_name.data();
    argv[1] = nullptr;
    if (!QCoreApplication::instance()) {
      owned_app = std::make_unique<QApplication>(argc, argv);
    }
    hydrator = std::make_unique<ui::backends::qt6::Qt6Hydrator>();
  }

  ~Qt6PluginImpl() {
    if (hydrator) {
      hydrator->set_event_callback(nullptr, nullptr);
      hydrator->clear();
      hydrator.reset();
    }
    owned_app.reset();
  }
};

ui_abi_status_t qt6_apply_theme(void* impl,
                                const ui_abi_theme_tokens_t* tokens) noexcept {
  try {
    if (!impl || !tokens) {
      return UI_ERR_INVALID_ARG;
    }
    auto* self = static_cast<Qt6PluginImpl*>(impl);
    return self->hydrator->apply_theme(*tokens);
  } catch (...) {
    return UI_ERR_BACKEND_FAILURE;
  }
}

ui_abi_status_t qt6_mount_layout(void* impl,
                                 const ui_abi_layout_t* layout) noexcept {
  try {
    if (!impl || !layout) {
      return UI_ERR_INVALID_ARG;
    }
    auto* self = static_cast<Qt6PluginImpl*>(impl);
    return self->hydrator->mount_layout(*layout);
  } catch (...) {
    return UI_ERR_BACKEND_FAILURE;
  }
}

ui_abi_status_t qt6_patch_node(void* impl, const char* node_id,
                               const ui_abi_patch_op_t* op) noexcept {
  try {
    if (!impl || !node_id || !op) {
      return UI_ERR_INVALID_ARG;
    }
    auto* self = static_cast<Qt6PluginImpl*>(impl);
    return self->hydrator->patch_node(node_id, *op);
  } catch (...) {
    return UI_ERR_BACKEND_FAILURE;
  }
}

ui_abi_status_t qt6_set_event_callback(void* impl, ui_abi_event_cb cb,
                                       void* userdata) noexcept {
  try {
    if (!impl) {
      return UI_ERR_INVALID_ARG;
    }
    auto* self = static_cast<Qt6PluginImpl*>(impl);
    self->hydrator->set_event_callback(cb, userdata);
    return UI_OK;
  } catch (...) {
    return UI_ERR_BACKEND_FAILURE;
  }
}

ui_abi_status_t qt6_run(void* impl) noexcept {
  try {
    if (!impl) {
      return UI_ERR_INVALID_ARG;
    }
    auto* self = static_cast<Qt6PluginImpl*>(impl);
    if (QWidget* win = self->hydrator->window()) {
      win->show();
    }
    if (QCoreApplication::instance()) {
      (void)QApplication::exec();
    }
    return UI_OK;
  } catch (...) {
    return UI_ERR_BACKEND_FAILURE;
  }
}

ui_abi_status_t qt6_quit(void* impl) noexcept {
  try {
    if (!impl) {
      return UI_ERR_INVALID_ARG;
    }
    if (QCoreApplication* app = QCoreApplication::instance()) {
      if (QThread::currentThread() == app->thread()) {
        app->quit();
      } else {
        QMetaObject::invokeMethod(app, &QCoreApplication::quit,
                                  Qt::QueuedConnection);
      }
    }
    return UI_OK;
  } catch (...) {
    return UI_ERR_BACKEND_FAILURE;
  }
}

void qt6_destroy(void* impl) noexcept {
  try {
    if (!impl) {
      return;
    }
    auto* self = static_cast<Qt6PluginImpl*>(impl);
    delete self;
  } catch (...) {
  }
}

const ui_abi_vtable_t kQt6Vtable = {
    &qt6_apply_theme, &qt6_mount_layout, &qt6_patch_node,
    &qt6_set_event_callback, &qt6_run, &qt6_quit, &qt6_destroy};

}  // namespace

extern "C" __attribute__((visibility("default"))) ui_abi_instance_t*
ui_backend_create(uint32_t expected_abi_version) noexcept {
  try {
    if (expected_abi_version != UI_PLUGIN_ABI_VERSION) {
      return nullptr;
    }
    auto impl = std::make_unique<Qt6PluginImpl>();
    impl->instance.abi_version = UI_PLUGIN_ABI_VERSION;
    impl->instance.vtable = &kQt6Vtable;
    impl->instance.impl = impl.get();
    ui_abi_instance_t* out = &impl->instance;
    (void)impl.release();
    return out;
  } catch (...) {
    return nullptr;
  }
}
