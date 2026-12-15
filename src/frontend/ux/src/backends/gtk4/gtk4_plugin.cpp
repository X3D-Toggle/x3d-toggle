#include "gtk4_hydrator.hpp"
#include "ui_plugin_abi.h"

#include <adwaita.h>
#include <gtk/gtk.h>

#include <atomic>
#include <memory>

namespace {

struct GMainLoopDeleter {
  void operator()(GMainLoop* loop) const noexcept {
    if (loop) {
      g_main_loop_unref(loop);
    }
  }
};

using MainLoopPtr = std::unique_ptr<GMainLoop, GMainLoopDeleter>;

struct Gtk4PluginImpl {
  std::unique_ptr<ui::backends::gtk4::Gtk4Hydrator> hydrator;
  MainLoopPtr loop;
  std::atomic<bool> running{false};
  ui_abi_instance_t instance{};

  Gtk4PluginImpl() {
    if (!adw_is_initialized()) {
      adw_init();
    }
    loop.reset(g_main_loop_new(nullptr, FALSE));
    hydrator = std::make_unique<ui::backends::gtk4::Gtk4Hydrator>();
  }

  ~Gtk4PluginImpl() {
    if (loop && running.load()) {
      g_main_loop_quit(loop.get());
    }
    if (hydrator) {
      hydrator->set_event_callback(nullptr, nullptr);
      hydrator->clear();
      hydrator.reset();
    }
    loop.reset();
  }
};

gboolean on_window_close_request(GtkWindow* /*window*/, gpointer userdata) {
  auto* self = static_cast<Gtk4PluginImpl*>(userdata);
  if (self && self->loop && self->running.load()) {
    g_main_loop_quit(self->loop.get());
  }
  return FALSE;
}

gboolean quit_idle_cb(gpointer userdata) {
  auto* loop = static_cast<GMainLoop*>(userdata);
  if (loop && g_main_loop_is_running(loop)) {
    g_main_loop_quit(loop);
  }
  return G_SOURCE_REMOVE;
}

ui_abi_status_t gtk4_apply_theme(void* impl,
                                 const ui_abi_theme_tokens_t* tokens) noexcept {
  try {
    if (!impl || !tokens) {
      return UI_ERR_INVALID_ARG;
    }
    auto* self = static_cast<Gtk4PluginImpl*>(impl);
    return self->hydrator->apply_theme(*tokens);
  } catch (...) {
    return UI_ERR_BACKEND_FAILURE;
  }
}

ui_abi_status_t gtk4_mount_layout(void* impl,
                                  const ui_abi_layout_t* layout) noexcept {
  try {
    if (!impl || !layout) {
      return UI_ERR_INVALID_ARG;
    }
    auto* self = static_cast<Gtk4PluginImpl*>(impl);
    const ui_abi_status_t st = self->hydrator->mount_layout(*layout);
    if (st == UI_OK && self->hydrator->window()) {
      g_signal_connect(self->hydrator->window(), "close-request",
                       G_CALLBACK(&on_window_close_request), self);
    }
    return st;
  } catch (...) {
    return UI_ERR_BACKEND_FAILURE;
  }
}

ui_abi_status_t gtk4_patch_node(void* impl, const char* node_id,
                                const ui_abi_patch_op_t* op) noexcept {
  try {
    if (!impl || !node_id || !op) {
      return UI_ERR_INVALID_ARG;
    }
    auto* self = static_cast<Gtk4PluginImpl*>(impl);
    return self->hydrator->patch_node(node_id, *op);
  } catch (...) {
    return UI_ERR_BACKEND_FAILURE;
  }
}

ui_abi_status_t gtk4_set_event_callback(void* impl, ui_abi_event_cb cb,
                                        void* userdata) noexcept {
  try {
    if (!impl) {
      return UI_ERR_INVALID_ARG;
    }
    auto* self = static_cast<Gtk4PluginImpl*>(impl);
    self->hydrator->set_event_callback(cb, userdata);
    return UI_OK;
  } catch (...) {
    return UI_ERR_BACKEND_FAILURE;
  }
}

ui_abi_status_t gtk4_run(void* impl) noexcept {
  try {
    if (!impl) {
      return UI_ERR_INVALID_ARG;
    }
    auto* self = static_cast<Gtk4PluginImpl*>(impl);
    if (GtkWidget* win = self->hydrator->window()) {
      gtk_window_present(GTK_WINDOW(win));
    }
    if (self->loop) {
      self->running.store(true);
      g_main_loop_run(self->loop.get());
      self->running.store(false);
    }
    return UI_OK;
  } catch (...) {
    return UI_ERR_BACKEND_FAILURE;
  }
}

ui_abi_status_t gtk4_quit(void* impl) noexcept {
  try {
    if (!impl) {
      return UI_ERR_INVALID_ARG;
    }
    auto* self = static_cast<Gtk4PluginImpl*>(impl);
    if (self->loop) {
      g_idle_add(&quit_idle_cb, self->loop.get());
    }
    return UI_OK;
  } catch (...) {
    return UI_ERR_BACKEND_FAILURE;
  }
}

void gtk4_destroy(void* impl) noexcept {
  try {
    if (!impl) {
      return;
    }
    delete static_cast<Gtk4PluginImpl*>(impl);
  } catch (...) {
  }
}

const ui_abi_vtable_t kGtk4Vtable = {
    &gtk4_apply_theme, &gtk4_mount_layout, &gtk4_patch_node,
    &gtk4_set_event_callback, &gtk4_run, &gtk4_quit, &gtk4_destroy};

}  // namespace

extern "C" __attribute__((visibility("default"))) ui_abi_instance_t*
ui_backend_create(uint32_t expected_abi_version) noexcept {
  try {
    if (expected_abi_version != UI_PLUGIN_ABI_VERSION) {
      return nullptr;
    }
    auto impl = std::make_unique<Gtk4PluginImpl>();
    impl->instance.abi_version = UI_PLUGIN_ABI_VERSION;
    impl->instance.vtable = &kGtk4Vtable;
    impl->instance.impl = impl.get();
    ui_abi_instance_t* out = &impl->instance;
    (void)impl.release();
    return out;
  } catch (...) {
    return nullptr;
  }
}
