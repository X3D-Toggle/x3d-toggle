#ifndef GTK_VIEW_H
#define GTK_VIEW_H

#include "../api/api_headers.h"
#include "ipc.h"
#include "cards.h"
#include "stubs_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef uiSHELL gtkVIEW;

typedef struct pgCTX {
  guiIPC *ipc;
  cardREGISTRY *cards;
  StubState *stubs;
  gtkVIEW *view;
  void *frame;
  uiWINDOW *parent;
  uiTOAST *toast;
  void (*request_navigate)(void *frame, const char *target, bool sync_sidebar);
  void (*perform_switch)(void *frame, const char *target, bool sync_sidebar);
  void (*sync_sidebar_gating)(void *frame);
  void (*sync_global_cta)(void *frame);
  void (*poll_dashboard_now)(void *frame);
  void (*broadcast_hw_mode)(const char *mode_upper);
  uiWidgetCallback notify_dirty;
  void *notify_dirty_data;
} pgCTX;

typedef struct pgMODULE {
  const char *id;
  const char *title;
  bool is_subnav;
  bool initially_hidden;
  bool divider_after;
  uiWIDGET *(*build)(const pgCTX *ctx);
  void (*refresh)(const pgCTX *ctx);
  void (*activate)(const pgCTX *ctx);
  void (*deactivate)(const pgCTX *ctx);
  bool (*has_dirty)(void);
  bool (*has_staged)(void);
  bool (*apply_all)(void);
  void (*cancel_all)(void);
  void (*default_all)(void);
  void (*on_interval_changed)(const pgCTX *ctx, unsigned interval_ms);
  void (*highlight_hw_mode)(const char *mode_upper);
} pgMODULE;

gtkVIEW *view_build(uiAPP *app);
void view_free(gtkVIEW *view);
uiWINDOW *view_window(gtkVIEW *view);
uiTOAST *view_toast(gtkVIEW *view);
uiWIDGET *view_add_page(gtkVIEW *view, const char *id, const char *title);
void view_show_page(gtkVIEW *view, const char *id);
bool view_add_sidebar_row(gtkVIEW *view, const char *id, const char *title,
                          bool is_subnav, bool initially_hidden);
void view_add_sidebar_separator(gtkVIEW *view);
void view_set_sidebar_row_visible(gtkVIEW *view, const char *id, bool visible);
void view_select_sidebar_row(gtkVIEW *view, const char *id);
void view_hide_sidebar(gtkVIEW *view);
void view_set_global_actions(gtkVIEW *view, bool can_apply, bool can_cancel,
                             bool can_default);

#ifdef __cplusplus
}
#endif

#endif /* GTK_VIEW_H */
