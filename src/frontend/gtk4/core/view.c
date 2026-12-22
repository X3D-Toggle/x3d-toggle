#include "view.h"

gtkVIEW *view_build(gtkAPP *app) { return shell_new(app); }

void view_free(gtkVIEW *view) { shell_free(view); }

gtkWINDOW *view_window(gtkVIEW *view) { return shell_window(view); }

toastSTATE *view_toast(gtkVIEW *view) { return shell_toast(view); }

gtkWIDGET *view_add_page(gtkVIEW *view, const char *id, const char *title) {
  return shell_add_page(view, id, title);
}

void view_show_page(gtkVIEW *view, const char *id) {
  shell_show_page(view, id);
}

const char *view_visible_page(const gtkVIEW *view) {
  return shell_visible_page(view);
}

bool view_add_sidebar_row(gtkVIEW *view, const char *id, const char *title,
                          bool is_subnav, bool initially_hidden) {
  return shell_add_navigation(view, id, title, is_subnav,
                                 initially_hidden);
}

void view_add_sidebar_separator(gtkVIEW *view) {
  shell_add_separator(view);
}

void view_set_sidebar_row_visible(gtkVIEW *view, const char *id, bool visible) {
  shell_set_navigation_visible(view, id, visible);
}

void view_select_sidebar_row(gtkVIEW *view, const char *id) {
  shell_select_navigation(view, id);
}

void view_hide_sidebar(gtkVIEW *view) { shell_hide_sidebar(view); }

void view_set_global_actions(gtkVIEW *view, bool can_apply, bool can_cancel,
                             bool can_default) {
  shell_set_actions(view, can_apply, can_cancel, can_default);
}

void view_set_global_actions_visible(gtkVIEW *view, bool visible) {
  shell_set_actions_visible(view, visible);
}
