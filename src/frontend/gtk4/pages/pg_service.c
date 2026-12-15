#include "pg_service.h"

#include "../core/widgets.h"

static uiWIDGET *build(const pgCTX *ctx) {
  return widgets_build_page(ctx, CARD_PAGE_DAEMON, "daemon_settings",
                            "Daemon Settings");
}

static void refresh(const pgCTX *ctx) {
  (void)ctx;
  widgets_refresh_page(CARD_PAGE_DAEMON);
}

static bool has_dirty(void) {
  return widgets_page_has_dirty(CARD_PAGE_DAEMON);
}

static bool has_staged(void) {
  return widgets_page_has_staged(CARD_PAGE_DAEMON);
}

static bool apply_all(void) {
  return widgets_page_apply_all(CARD_PAGE_DAEMON);
}

static void cancel_all(void) {
  widgets_page_cancel_all(CARD_PAGE_DAEMON);
}

static void default_all(void) {
  widgets_page_default_all(CARD_PAGE_DAEMON);
}

const pgMODULE *pg_service_get_module(void) {
  static const pgMODULE module = {
      .id = "daemon_settings",
      .title = "Daemon Settings",
      .build = build,
      .refresh = refresh,
      .activate = refresh,
      .has_dirty = has_dirty,
      .has_staged = has_staged,
      .apply_all = apply_all,
      .cancel_all = cancel_all,
      .default_all = default_all,
  };
  return &module;
}
