#include "view.h"

gtkVIEW *view_build(uiAPP *app) { return ui_shell_new(app); }

void view_free(gtkVIEW *view) { ui_shell_free(view); }

uiWINDOW *view_window(gtkVIEW *view) { return ui_shell_window(view); }

uiTOAST *view_toast(gtkVIEW *view) { return ui_shell_toast(view); }

uiWIDGET *view_add_page(gtkVIEW *view, const char *id, const char *title) {
  return ui_shell_add_page(view, id, title);
}

void view_show_page(gtkVIEW *view, const char *id) {
  ui_shell_show_page(view, id);
}

bool view_add_sidebar_row(gtkVIEW *view, const char *id, const char *title,
                          bool is_subnav, bool initially_hidden) {
  return ui_shell_add_navigation(view, id, title, is_subnav,
                                 initially_hidden);
}

void view_add_sidebar_separator(gtkVIEW *view) {
  ui_shell_add_separator(view);
}

void view_set_sidebar_row_visible(gtkVIEW *view, const char *id, bool visible) {
  ui_shell_set_navigation_visible(view, id, visible);
}

void view_select_sidebar_row(gtkVIEW *view, const char *id) {
  ui_shell_select_navigation(view, id);
}

void view_hide_sidebar(gtkVIEW *view) { ui_shell_hide_sidebar(view); }

void view_set_global_actions(gtkVIEW *view, bool can_apply, bool can_cancel,
                             bool can_default) {
  ui_shell_set_actions(view, can_apply, can_cancel, can_default);
}
