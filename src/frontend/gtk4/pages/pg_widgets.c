#include "pg_widgets.h"

static uiWIDGET *build(const pgCTX *ctx) {
  (void)ctx;
  return NULL;
}

static bool has_dirty(void) { return false; }
static bool has_staged(void) { return false; }
static bool apply_all(void) { return true; }
static void cancel_all(void) {}
static void default_all(void) {}

const pgMODULE *pg_widgets_get_module(void) {
  static const pgMODULE module = {
      .title = "Widgets",
      .build = build,
      .has_dirty = has_dirty,
      .has_staged = has_staged,
      .apply_all = apply_all,
      .cancel_all = cancel_all,
      .default_all = default_all,
  };
  return &module;
}
