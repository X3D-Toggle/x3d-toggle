#include "linker.h"

#include "../pages/pg_config.h"
#include "../pages/pg_cpu.h"
#include "../pages/pg_dashboard.h"
#include "../pages/pg_dev.h"
#include "../pages/pg_extras.h"
#include "../pages/pg_gpu.h"
#include "../pages/pg_profile.h"
#include "../pages/pg_service.h"
#include "../pages/pg_thread.h"
#include "../pages/pg_widgets.h"
#include "../pages/pg_ycruncher.h"
#include "libc.h"

#define PAGE_MODULE_COUNT 11

static pgCTX g_ctx;
static const pgMODULE *g_modules[PAGE_MODULE_COUNT];
static bool g_initialized;

void linker_init(const pgCTX *ctx) {
  if (ctx)
    g_ctx = *ctx;
  g_modules[0] = pg_widgets_get_module();
  g_modules[1] = pg_dashboard_get_module();
  g_modules[2] = pg_cpu_get_module();
  g_modules[3] = pg_gpu_get_module();
  g_modules[4] = pg_service_get_module();
  g_modules[5] = pg_config_get_module();
  g_modules[6] = pg_thread_get_module();
  g_modules[7] = pg_dev_get_module();
  g_modules[8] = pg_profile_get_module();
  g_modules[9] = pg_ycruncher_get_module();
  g_modules[10] = pg_extras_get_module();
  g_initialized = ctx != NULL;
}

void linker_mount_all(void) {
  if (!g_initialized || !g_ctx.view)
    return;
  for (size_t index = 0; index < PAGE_MODULE_COUNT; index++) {
    const pgMODULE *module = g_modules[index];
    if (!module)
      continue;
    if (module->id && module->title) {
      (void)view_add_sidebar_row(g_ctx.view, module->id, module->title,
                                 module->is_subnav, module->initially_hidden);
      if (module->divider_after)
        view_add_sidebar_separator(g_ctx.view);
    }
    if (module->build)
      (void)module->build(&g_ctx);
  }
}

const pgMODULE *linker_find_page(const char *page_id) {
  if (!g_initialized || !page_id || !page_id[0])
    return NULL;
  if (strcmp(page_id, "hardware_modes_view") == 0 ||
      strcmp(page_id, "system_profile_view") == 0)
    return pg_cpu_get_module();
  if (strcmp(page_id, "service_behavior_view") == 0)
    return pg_service_get_module();
  for (size_t index = 0; index < PAGE_MODULE_COUNT; index++) {
    const pgMODULE *module = g_modules[index];
    if (module && module->id && strcmp(module->id, page_id) == 0)
      return module;
  }
  return NULL;
}

void linker_refresh_active(const char *page_id) {
  const pgMODULE *module = linker_find_page(page_id);
  if (module && module->refresh)
    module->refresh(&g_ctx);
}

void linker_activate_page(const char *old_page_id, const char *new_page_id) {
  const pgMODULE *old_module = linker_find_page(old_page_id);
  const pgMODULE *new_module = linker_find_page(new_page_id);
  if (old_module && old_module->deactivate)
    old_module->deactivate(&g_ctx);
  if (new_module) {
    if (new_module->activate)
      new_module->activate(&g_ctx);
    else if (new_module->refresh)
      new_module->refresh(&g_ctx);
  }
}

void linker_deactivate_all(void) {
  if (!g_initialized)
    return;
  for (size_t index = 0; index < PAGE_MODULE_COUNT; index++) {
    const pgMODULE *module = g_modules[index];
    if (module && module->deactivate)
      module->deactivate(&g_ctx);
  }
}

void linker_notify_interval_changed(unsigned interval_ms) {
  if (!g_initialized)
    return;
  for (size_t index = 0; index < PAGE_MODULE_COUNT; index++) {
    const pgMODULE *module = g_modules[index];
    if (module && module->on_interval_changed)
      module->on_interval_changed(&g_ctx, interval_ms);
  }
}

void linker_broadcast_hw_mode(const char *mode_upper) {
  if (!g_initialized || !mode_upper)
    return;
  for (size_t index = 0; index < PAGE_MODULE_COUNT; index++) {
    const pgMODULE *module = g_modules[index];
    if (module && module->highlight_hw_mode)
      module->highlight_hw_mode(mode_upper);
  }
}
