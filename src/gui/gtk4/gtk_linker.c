/* Modular Page & Popup Linker Implementation
 * `gtk_linker.c`
 */

#include "gtk_linker.h"
#include "pages/gtk_config.h"
#include "pages/gtk_cpu.h"
#include "pages/gtk_daemon.h"
#include "pages/gtk_dashboard.h"
#include "pages/gtk_dev.h"
#include "pages/gtk_extras.h"
#include "pages/gtk_gpu.h"
#include "pages/gtk_profile.h"
#include "pages/gtk_thread.h"
#include "pages/gtk_widgets.h"
#include <string.h>

#define NUM_PAGE_MODULES 10

static PageCtx g_ctx;
static const PageModule *g_modules[NUM_PAGE_MODULES];
static gboolean g_initialized = FALSE;

void linker_register_types(void) { widgets_register_types(); }

void linker_init(const PageCtx *ctx) {
  if (ctx)
    g_ctx = *ctx;

  /* Ordered to match canonical sidebar navigation & structural dividers */
  g_modules[0] = widgets_get_module();
  g_modules[1] = dashboard_get_module();
  g_modules[2] = cpu_get_module();
  g_modules[3] = gpu_get_module();
  g_modules[4] = thread_get_module();
  g_modules[5] = daemon_get_module();
  g_modules[6] = config_get_module();
  g_modules[7] = dev_get_module();
  g_modules[8] = profile_get_module();
  g_modules[9] = extras_get_module();
  g_initialized = TRUE;
}

void linker_mount_all(void) {
  if (!g_initialized || !g_ctx.view)
    return;

  for (guint i = 0; i < NUM_PAGE_MODULES; i++) {
    const PageModule *m = g_modules[i];
    if (!m)
      continue;
    if (m->id && m->title) {
      view_add_sidebar_row(g_ctx.view, m->id, m->title, m->is_subnav,
                                   m->initially_hidden);
      if (m->divider_after)
        view_add_sidebar_separator(g_ctx.view);
    }
    if (m->build)
      (void)m->build(&g_ctx);
  }
}

const PageModule *linker_find_page(const char *page_id) {
  if (!g_initialized || !page_id || !page_id[0])
    return NULL;

  /* Standalone Dashboard subviews belong to the CPU module */
  if (strcmp(page_id, "hardware_modes_view") == 0 ||
      strcmp(page_id, "system_profile_view") == 0) {
    return cpu_get_module();
  }

  for (guint i = 0; i < NUM_PAGE_MODULES; i++) {
    const PageModule *m = g_modules[i];
    if (m && m->id && strcmp(m->id, page_id) == 0)
      return m;
  }
  return NULL;
}

void linker_refresh_active(const char *page_id) {
  const PageModule *m = linker_find_page(page_id);
  if (m && m->refresh)
    m->refresh(&g_ctx);
}

void linker_activate_page(const char *old_page_id,
                              const char *new_page_id) {
  const PageModule *old_m = linker_find_page(old_page_id);
  const PageModule *new_m = linker_find_page(new_page_id);

  if (old_m && old_m->deactivate)
    old_m->deactivate(&g_ctx);

  if (new_m) {
    if (new_m->activate)
      new_m->activate(&g_ctx);
    else if (new_m->refresh)
      new_m->refresh(&g_ctx);
  }
}

void linker_deactivate_all(void) {
  if (!g_initialized)
    return;
  for (guint i = 0; i < NUM_PAGE_MODULES; i++) {
    const PageModule *m = g_modules[i];
    if (m && m->deactivate)
      m->deactivate(&g_ctx);
  }
}

void linker_notify_interval_changed(guint interval_ms) {
  if (!g_initialized)
    return;
  for (guint i = 0; i < NUM_PAGE_MODULES; i++) {
    const PageModule *m = g_modules[i];
    if (m && m->on_interval_changed)
      m->on_interval_changed(&g_ctx, interval_ms);
  }
}

void linker_broadcast_hw_mode(const char *mode_upper) {
  if (!g_initialized || !mode_upper)
    return;
  for (guint i = 0; i < NUM_PAGE_MODULES; i++) {
    const PageModule *m = g_modules[i];
    if (m && m->highlight_hw_mode)
      m->highlight_hw_mode(mode_upper);
  }
}
