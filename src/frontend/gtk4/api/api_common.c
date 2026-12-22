#include "api_internal.h"
#include "libc.h"
#include <glib-unix.h>

#ifdef GDK_WINDOWING_X11
#include <gdk/x11/gdkx.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#endif

typedef struct {
  appCALLBACKS callbacks;
} appCONTEXT;

struct shellSTATE_IMPL {
  GtkWindow *window;
  AdwToastOverlay *toast;
  AdwOverlaySplitView *split_view;
  GtkToggleButton *sidebar_toggle;
  GtkListBox *sidebar_list;
  GtkWidget *actions_box;
  GtkButton *apply_button;
  GtkButton *cancel_button;
  GtkButton *default_button;
  GtkStack *content_stack;
  navigationCALLBACK navigation;
  void *navigation_userdata;
  shellACTION_CALLBACK action;
  void *action_userdata;
  shellCLOSE_CALLBACK close;
  void *close_userdata;
  bool suppress_navigation;
};

static GtkCssProvider *base_theme_provider;
static GtkCssProvider *override_css_provider;
static GtkCssProvider *responsive_css_provider;
static GdkDisplay *theme_display;

static const char k_responsive_css[] =
    "window.x3d-scale-1 .current-widget,"
    "window.x3d-scale-1 .staged-widget,"
    "window.x3d-scale-1 .immediate-widget,"
    "window.x3d-scale-1 .x3d-card { padding: 14px; }\n"
    "window.x3d-scale-1 .x3d-value { font-size: 0.92em; }\n"
    "window.x3d-scale-1 .x3d-hero { min-height: 146px; }\n"
    "window.x3d-scale-1 .navigation-sidebar row { padding: 6px 10px; font-size: 0.94em; }\n"
    "window.x3d-scale-1 .navigation-sidebar row.x3d-subnav-row { padding-left: 22px; font-size: 0.88em; }\n"
    "window.x3d-scale-2 .current-widget,"
    "window.x3d-scale-2 .staged-widget,"
    "window.x3d-scale-2 .immediate-widget,"
    "window.x3d-scale-2 .x3d-card { padding: 12px; }\n"
    "window.x3d-scale-2 .x3d-value { font-size: 0.84em; }\n"
    "window.x3d-scale-2 .x3d-widget-title,"
    "window.x3d-scale-2 .x3d-card-title { font-size: 10.5px; letter-spacing: 0.7px; }\n"
    "window.x3d-scale-2 .x3d-hero { min-height: 132px; }\n"
    "window.x3d-scale-2 .navigation-sidebar row { padding: 5px 8px; font-size: 0.86em; }\n"
    "window.x3d-scale-2 .navigation-sidebar row.x3d-subnav-row { padding-left: 18px; font-size: 0.82em; }\n"
    "window.x3d-scale-3 .current-widget,"
    "window.x3d-scale-3 .staged-widget,"
    "window.x3d-scale-3 .immediate-widget,"
    "window.x3d-scale-3 .x3d-card { padding: 10px; }\n"
    "window.x3d-scale-3 .x3d-value { font-size: 0.78em; }\n"
    "window.x3d-scale-3 .x3d-widget-title,"
    "window.x3d-scale-3 .x3d-card-title { font-size: 10px; letter-spacing: 0.5px; }\n"
    "window.x3d-scale-3 .x3d-hero { min-height: 118px; }\n"
    "window.x3d-scale-3 .navigation-sidebar row { padding: 4px 8px; font-size: 0.80em; }\n"
    "window.x3d-scale-3 .navigation-sidebar row.x3d-subnav-row { padding-left: 14px; font-size: 0.76em; }\n"
    "window.x3d-scale-4 .current-widget,"
    "window.x3d-scale-4 .staged-widget,"
    "window.x3d-scale-4 .immediate-widget,"
    "window.x3d-scale-4 .x3d-card { padding: 8px; }\n"
    "window.x3d-scale-4 .x3d-value { font-size: 0.72em; }\n"
    "window.x3d-scale-4 .x3d-widget-title,"
    "window.x3d-scale-4 .x3d-card-title { font-size: 9.5px; letter-spacing: 0.3px; }\n"
    "window.x3d-scale-4 .x3d-hero { min-height: 106px; }\n"
    "window.x3d-scale-4 .navigation-sidebar row { padding: 4px 6px; font-size: 0.76em; }\n"
    "window.x3d-scale-4 .navigation-sidebar row.x3d-subnav-row { padding-left: 12px; font-size: 0.72em; }\n"
    "window.x3d-collapsed .current-widget,"
    "window.x3d-collapsed .staged-widget,"
    "window.x3d-collapsed .immediate-widget,"
    "window.x3d-collapsed .x3d-card { padding: 12px; }\n"
    "window.x3d-collapsed .x3d-value { font-size: 0.88em; }\n"
    "window.x3d-collapsed .x3d-hero { min-height: 136px; }\n"
    "window.x3d-scale-narrow .current-widget,"
    "window.x3d-scale-narrow .staged-widget,"
    "window.x3d-scale-narrow .immediate-widget,"
    "window.x3d-scale-narrow .x3d-card { padding: 8px; }\n"
    "window.x3d-scale-narrow .x3d-value { font-size: 0.74em; }\n"
    "window.x3d-scale-narrow .x3d-widget-title,"
    "window.x3d-scale-narrow .x3d-card-title { font-size: 9.5px; letter-spacing: 0.3px; }\n"
    "window.x3d-scale-narrow .x3d-hero { min-height: 104px; }\n"
    "window.x3d-main-window .x3d-card-grid.x3d-cols-2 .current-widget,"
    "window.x3d-main-window .x3d-card-grid.x3d-cols-2 .staged-widget,"
    "window.x3d-main-window .x3d-card-grid.x3d-cols-2 .immediate-widget,"
    "window.x3d-main-window .x3d-card-grid.x3d-cols-2 .danger-widget { padding: 13px; }\n"
    "window.x3d-main-window .x3d-card-grid.x3d-cols-3 .current-widget,"
    "window.x3d-main-window .x3d-card-grid.x3d-cols-3 .staged-widget,"
    "window.x3d-main-window .x3d-card-grid.x3d-cols-3 .immediate-widget,"
    "window.x3d-main-window .x3d-card-grid.x3d-cols-3 .danger-widget,"
    "window.x3d-main-window .x3d-card-grid.x3d-cols-4 .current-widget,"
    "window.x3d-main-window .x3d-card-grid.x3d-cols-4 .staged-widget,"
    "window.x3d-main-window .x3d-card-grid.x3d-cols-4 .immediate-widget,"
    "window.x3d-main-window .x3d-card-grid.x3d-cols-4 .danger-widget { padding: 11px; }\n"
    "window.x3d-main-window .x3d-drag-grip { opacity: 0; font-size: 13px; font-weight: 700; "
    "padding: 0 2px; transition: opacity 150ms ease; }\n"
    "window.x3d-main-window .x3d-card-grid.x3d-reposition-enabled .x3d-drag-grip { opacity: 0.40; }\n"
    "window.x3d-main-window .x3d-card-grid.x3d-reposition-enabled .staged-widget:hover .x3d-drag-grip,"
    "window.x3d-main-window .x3d-card-grid.x3d-reposition-enabled .immediate-widget:hover .x3d-drag-grip,"
    "window.x3d-main-window .x3d-card-grid.x3d-reposition-enabled .current-widget:hover .x3d-drag-grip,"
    "window.x3d-main-window .x3d-card-grid.x3d-reposition-enabled .danger-widget:hover .x3d-drag-grip { opacity: 0.90; }\n"
    "window.x3d-main-window .x3d-card-dragging { opacity: 0.42; border-style: dashed; }\n"
    "window.x3d-main-window .x3d-card-drop-target { border: 2px dashed #4dd0e1; "
    "box-shadow: 0 0 14px rgba(77, 208, 225, 0.35); }\n"
    "window.x3d-main-window .x3d-card-drop-zone { min-height: 24px; border-radius: 10px; "
    "border: 2px dashed transparent; background-color: transparent; "
    "transition: min-height 140ms ease, border-color 140ms ease, "
    "background-color 140ms ease, box-shadow 140ms ease; }\n"
    "window.x3d-main-window .x3d-card-grid.x3d-grid-dragging .x3d-card-drop-zone { min-height: 76px; "
    "border-color: rgba(148, 163, 184, 0.28); "
    "background-color: rgba(148, 163, 184, 0.04); }\n"
    "window.x3d-main-window .x3d-card-grid.x3d-grid-dragging .x3d-card-drop-zone.x3d-card-drop-zone-active, "
    "window.x3d-main-window .x3d-card-drop-zone.x3d-card-drop-zone-active { min-height: 76px; "
    "border-color: #4dd0e1; background-color: rgba(77, 208, 225, 0.12); "
    "box-shadow: 0 0 14px rgba(77, 208, 225, 0.28); }\n"
    "window.x3d-main-window .current-widget.warning-widget, window.x3d-main-window .warning-widget { "
    "background-image: none; background-color: rgba(245, 158, 11, 0.11); "
    "border: 1px solid rgba(245, 158, 11, 0.55); "
    "border-left: 4px solid #f59e0b; border-radius: 10px; "
    "padding: 14px 16px; box-shadow: 0 0 12px rgba(245, 158, 11, 0.16); }\n"
    "window.x3d-main-window .warning-widget .x3d-widget-title { color: #f59e0b; font-size: 12px; "
    "font-weight: 700; letter-spacing: 1.3px; }\n"
    "window.x3d-main-window .x3d-warning-badge { background-color: rgba(245, 158, 11, 0.14); "
    "border: 1px solid rgba(245, 158, 11, 0.48); "
    "border-left: 3px solid #f59e0b; border-radius: 6px; "
    "padding: 6px 10px; font-size: 0.90em; font-weight: 600; "
    "color: color-mix(in srgb, currentColor 32%, #f59e0b 68%); }\n"
    "window.x3d-main-window .x3d-info-badge { background-color: rgba(77, 208, 225, 0.12); "
    "border: 1px solid rgba(77, 208, 225, 0.45); "
    "border-left: 3px solid #4dd0e1; border-radius: 6px; "
    "padding: 6px 10px; font-size: 0.90em; font-weight: 600; "
    "color: color-mix(in srgb, currentColor 36%, #4dd0e1 64%); }\n";

static void on_breakpoint_apply(AdwBreakpoint *breakpoint, gpointer userdata) {
  GtkWidget *window = GTK_WIDGET(userdata);
  const char *css_class =
      g_object_get_data(G_OBJECT(breakpoint), "x3d-bp-class");
  if (window && css_class && css_class[0])
    gtk_widget_add_css_class(window, css_class);
}

static void on_breakpoint_unapply(AdwBreakpoint *breakpoint,
                                  gpointer userdata) {
  GtkWidget *window = GTK_WIDGET(userdata);
  const char *css_class =
      g_object_get_data(G_OBJECT(breakpoint), "x3d-bp-class");
  if (window && css_class && css_class[0])
    gtk_widget_remove_css_class(window, css_class);
}

static void shell_add_scale_breakpoint(shellSTATE *shell, double max_width_px,
                                       const char *css_class, int content_margin,
                                       bool collapse_sidebar) {
  AdwBreakpoint *bp = adw_breakpoint_new(adw_breakpoint_condition_new_length(
      ADW_BREAKPOINT_CONDITION_MAX_WIDTH, max_width_px, ADW_LENGTH_UNIT_PX));
  g_object_set_data(G_OBJECT(bp), "x3d-bp-class", (gpointer)css_class);
  g_signal_connect(bp, "apply", G_CALLBACK(on_breakpoint_apply), shell->window);
  g_signal_connect(bp, "unapply", G_CALLBACK(on_breakpoint_unapply),
                   shell->window);
  if (collapse_sidebar) {
    adw_breakpoint_add_setters(bp, G_OBJECT(shell->split_view), "collapsed",
                               TRUE, G_OBJECT(shell->content_stack),
                               "margin-start", content_margin,
                               G_OBJECT(shell->content_stack), "margin-end",
                               content_margin, NULL);
  } else {
    adw_breakpoint_add_setters(bp, G_OBJECT(shell->content_stack),
                               "margin-start", content_margin,
                               G_OBJECT(shell->content_stack), "margin-end",
                               content_margin, NULL);
  }
  adw_application_window_add_breakpoint(
      ADW_APPLICATION_WINDOW(shell->window), bp);
}

static void on_app_activate(GtkApplication *application, gpointer userdata) {
  (void)userdata;
  appCONTEXT *context =
      g_object_get_data(G_OBJECT(application), "ui-app-context");
  if (context && context->callbacks.activate)
    context->callbacks.activate((gtkAPP *)application,
                                context->callbacks.userdata);
}

static void on_app_shutdown(GtkApplication *application, gpointer userdata) {
  (void)userdata;
  appCONTEXT *context =
      g_object_get_data(G_OBJECT(application), "ui-app-context");
  if (context && context->callbacks.shutdown)
    context->callbacks.shutdown((gtkAPP *)application,
                                context->callbacks.userdata);
}

static int on_app_command_line(GApplication *application,
                               GApplicationCommandLine *command_line,
                               gpointer userdata) {
  (void)userdata;
  appCONTEXT *context =
      g_object_get_data(G_OBJECT(application), "ui-app-context");
  if (!context || !context->callbacks.command_line)
    return 1;
  int argc = 0;
  char **argv =
      g_application_command_line_get_arguments(command_line, &argc);
  int status = context->callbacks.command_line(
      (gtkAPP *)application, argc, argv, context->callbacks.userdata);
  g_strfreev(argv);
  if (status == 0)
    g_application_activate(application);
  return status;
}

bool app_types_register(void) {
  g_type_ensure(UI_TYPE_CURRENT_WIDGET);
  g_type_ensure(UI_TYPE_STAGED_WIDGET);
  g_type_ensure(UI_TYPE_IMMEDIATE_WIDGET);
  g_type_ensure(UI_TYPE_DANGER_WIDGET);
  return true;
}

gtkAPP *app_new(const char *application_id,
                  const appCALLBACKS *callbacks) {
  if (!application_id || !application_id[0])
    return NULL;
  GApplicationFlags flags = G_APPLICATION_DEFAULT_FLAGS;
  if (callbacks && callbacks->command_line)
    flags |= G_APPLICATION_HANDLES_COMMAND_LINE;
  AdwApplication *application =
      adw_application_new(application_id, flags);
  if (!application)
    return NULL;

  appCONTEXT *context = g_new0(appCONTEXT, 1);
  if (callbacks)
    context->callbacks = *callbacks;
  g_object_set_data_full(G_OBJECT(application), "ui-app-context", context,
                         g_free);
  g_signal_connect(application, "activate", G_CALLBACK(on_app_activate), NULL);
  g_signal_connect(application, "shutdown", G_CALLBACK(on_app_shutdown), NULL);
  if (callbacks && callbacks->command_line)
    g_signal_connect(application, "command-line",
                     G_CALLBACK(on_app_command_line), NULL);
  return (gtkAPP *)application;
}

int app_run(gtkAPP *app, int argc, char **argv) {
  if (!app)
    return 1;
  return g_application_run(G_APPLICATION(app), argc, argv);
}

void app_hold(gtkAPP *app) {
  if (app)
    g_application_hold(G_APPLICATION(app));
}

void app_release(gtkAPP *app) {
  if (app)
    g_application_release(G_APPLICATION(app));
}

void app_quit(gtkAPP *app) {
  if (app)
    g_application_quit(G_APPLICATION(app));
}

void app_unref(gtkAPP *app) {
  if (app)
    g_object_unref(G_OBJECT(app));
}

void app_open_uri(gtkWINDOW *parent, const char *uri) {
  if (!uri || !uri[0])
    return;
  GtkUriLauncher *launcher = gtk_uri_launcher_new(uri);
  if (!launcher)
    return;
  gtk_uri_launcher_launch(launcher,
                          parent ? UI_INTERNAL_WINDOW(parent) : NULL, NULL,
                          NULL, NULL);
  g_object_unref(launcher);
}

static GtkListBoxRow *shell_find_navigation(shellSTATE *shell,
                                               const char *page_id) {
  if (!shell || !shell->sidebar_list || !page_id || !page_id[0])
    return NULL;
  for (int index = 0;; index++) {
    GtkListBoxRow *row =
        gtk_list_box_get_row_at_index(shell->sidebar_list, index);
    if (!row)
      return NULL;
    const char *name = gtk_widget_get_name(GTK_WIDGET(row));
    if (name && strcmp(name, page_id) == 0)
      return row;
  }
}

static void shell_navigation_selected(GtkListBox *list, GtkListBoxRow *row,
                                         gpointer userdata) {
  (void)list;
  shellSTATE *shell = userdata;
  if (!shell || shell->suppress_navigation || !row || !shell->navigation)
    return;
  const char *page_id = gtk_widget_get_name(GTK_WIDGET(row));
  if (page_id && page_id[0])
    shell->navigation(page_id, shell->navigation_userdata);
}

static void shell_button_clicked(GtkButton *button, gpointer userdata) {
  shellSTATE *shell = userdata;
  if (!shell || !shell->action)
    return;
  shellACTION action = SHELL_ACTION_APPLY;
  if (button == shell->cancel_button)
    action = SHELL_ACTION_CANCEL;
  else if (button == shell->default_button)
    action = SHELL_ACTION_DEFAULT;
  (void)shell->action(action, shell->action_userdata);
}

static gboolean shell_close_request(GtkWindow *window, gpointer userdata) {
  (void)window;
  shellSTATE *shell = userdata;
  return shell && shell->close && shell->close(shell->close_userdata);
}

static gboolean shell_key_pressed(GtkEventControllerKey *controller,
                                     guint keyval, guint keycode,
                                     GdkModifierType state,
                                     gpointer userdata) {
  (void)controller;
  (void)keycode;
  shellSTATE *shell = userdata;
  if (!shell || !shell->action)
    return FALSE;
  shellACTION action;
  if ((state & GDK_CONTROL_MASK) &&
      (keyval == GDK_KEY_q || keyval == GDK_KEY_Q))
    action = SHELL_ACTION_QUIT;
  else if (keyval == GDK_KEY_Escape)
    action = SHELL_ACTION_BACK;
  else
    return FALSE;
  return shell->action(action, shell->action_userdata);
}

shellSTATE *shell_new(gtkAPP *app) {
  if (!app)
    return NULL;
  GtkBuilder *builder =
      gtk_builder_new_from_resource("/org/x3d-toggle/gui/x3d-toggle.ui");
  if (!builder)
    return NULL;
  shellSTATE *shell = g_new0(shellSTATE, 1);
  shell->window = GTK_WINDOW(gtk_builder_get_object(builder, "main_window"));
  shell->toast =
      ADW_TOAST_OVERLAY(gtk_builder_get_object(builder, "toast_overlay"));
  shell->split_view = ADW_OVERLAY_SPLIT_VIEW(
      gtk_builder_get_object(builder, "split_view"));
  shell->sidebar_toggle = GTK_TOGGLE_BUTTON(
      gtk_builder_get_object(builder, "btn_sidebar_toggle"));
  shell->sidebar_list =
      GTK_LIST_BOX(gtk_builder_get_object(builder, "sidebar_list"));
  shell->actions_box =
      GTK_WIDGET(gtk_builder_get_object(builder, "sidebar_cta_box"));
  shell->apply_button =
      GTK_BUTTON(gtk_builder_get_object(builder, "btn_global_apply"));
  shell->cancel_button =
      GTK_BUTTON(gtk_builder_get_object(builder, "btn_global_cancel"));
  shell->default_button =
      GTK_BUTTON(gtk_builder_get_object(builder, "btn_global_default"));
  shell->content_stack =
      GTK_STACK(gtk_builder_get_object(builder, "content_stack"));

  if (!shell->window || !shell->toast || !shell->split_view ||
      !shell->sidebar_toggle || !shell->sidebar_list ||
      !shell->apply_button || !shell->cancel_button ||
      !shell->default_button || !shell->content_stack) {
    g_object_unref(builder);
    g_free(shell);
    return NULL;
  }
  g_object_ref(shell->window);
  g_object_unref(builder);

  gtk_window_set_application(shell->window, GTK_APPLICATION(app));
  gtk_widget_add_css_class(GTK_WIDGET(shell->window), "x3d-main-window");
  g_object_bind_property(shell->split_view, "show-sidebar",
                         shell->sidebar_toggle, "active",
                         G_BINDING_BIDIRECTIONAL | G_BINDING_SYNC_CREATE);

  shell_add_scale_breakpoint(shell, 980.0, "x3d-scale-1", 18, false);
  shell_add_scale_breakpoint(shell, 900.0, "x3d-scale-2", 14, false);
  shell_add_scale_breakpoint(shell, 820.0, "x3d-scale-3", 10, false);
  shell_add_scale_breakpoint(shell, 760.0, "x3d-scale-4", 8, false);
  shell_add_scale_breakpoint(shell, 720.0, "x3d-collapsed", 12, true);
  shell_add_scale_breakpoint(shell, 600.0, "x3d-scale-narrow", 8, true);

  g_signal_connect(shell->sidebar_list, "row-selected",
                   G_CALLBACK(shell_navigation_selected), shell);
  g_signal_connect(shell->window, "close-request",
                   G_CALLBACK(shell_close_request), shell);
  g_signal_connect(shell->apply_button, "clicked",
                   G_CALLBACK(shell_button_clicked), shell);
  g_signal_connect(shell->cancel_button, "clicked",
                   G_CALLBACK(shell_button_clicked), shell);
  g_signal_connect(shell->default_button, "clicked",
                   G_CALLBACK(shell_button_clicked), shell);

  GtkEventController *keys = gtk_event_controller_key_new();
  g_signal_connect(keys, "key-pressed", G_CALLBACK(shell_key_pressed),
                   shell);
  gtk_widget_add_controller(GTK_WIDGET(shell->window), keys);
  return shell;
}

void shell_free(shellSTATE *shell) {
  if (!shell)
    return;
  shell->navigation = NULL;
  shell->action = NULL;
  shell->close = NULL;
  gtk_window_destroy(shell->window);
  // The destroy operation releases the native window state, not this final
  // owning GObject reference.
  // cppcheck-suppress doubleFree
  g_object_unref(shell->window);
  g_free(shell);
}

void shell_present(shellSTATE *shell) {
  if (shell)
    gtk_window_present(shell->window);
}

void shell_hide(shellSTATE *shell) {
  if (shell && shell->window)
    gtk_widget_set_visible(GTK_WIDGET(shell->window), FALSE);
}

bool shell_is_visible(const shellSTATE *shell) {
  return shell && shell->window &&
         gtk_widget_get_visible(GTK_WIDGET(shell->window));
}

void shell_close(shellSTATE *shell) {
  if (shell)
    gtk_window_close(shell->window);
}

gtkWINDOW *shell_window(shellSTATE *shell) {
  return shell ? (gtkWINDOW *)shell->window : NULL;
}

toastSTATE *shell_toast(shellSTATE *shell) {
  return shell ? (toastSTATE *)shell->toast : NULL;
}

gtkWIDGET *shell_add_page(shellSTATE *shell, const char *page_id,
                            const char *title) {
  if (!shell || !page_id || !page_id[0])
    return NULL;
  if (gtk_stack_get_child_by_name(shell->content_stack, page_id))
    return NULL;
  return control_page_box_new((gtkWIDGET *)shell->content_stack, page_id, title);
}

void shell_show_page(shellSTATE *shell, const char *page_id) {
  if (shell && page_id && page_id[0])
    gtk_stack_set_visible_child_name(shell->content_stack, page_id);
}

const char *shell_visible_page(const shellSTATE *shell) {
  if (!shell || !shell->content_stack)
    return NULL;
  return gtk_stack_get_visible_child_name(shell->content_stack);
}

bool shell_add_navigation(shellSTATE *shell, const char *page_id,
                             const char *title, bool subnav, bool hidden) {
  if (!shell || !page_id || !page_id[0] || !title ||
      shell_find_navigation(shell, page_id))
    return false;
  GtkWidget *row = gtk_list_box_row_new();
  gtk_widget_set_name(row, page_id);
  gtk_widget_set_visible(row, !hidden);
  if (subnav)
    gtk_widget_add_css_class(row, "x3d-subnav-row");
  GtkWidget *label = gtk_label_new(title);
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
  if (subnav && strcmp(page_id, "ycruncher") == 0)
    gtk_widget_set_margin_start(label, 14);
  gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), label);
  gtk_list_box_append(shell->sidebar_list, row);
  return true;
}

void shell_add_separator(shellSTATE *shell) {
  if (!shell)
    return;
  GtkWidget *row = gtk_list_box_row_new();
  gtk_list_box_row_set_selectable(GTK_LIST_BOX_ROW(row), false);
  gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), false);
  gtk_widget_set_can_focus(row, false);
  gtk_widget_add_css_class(row, "x3d-sidebar-sep-row");
  GtkWidget *separator = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
  gtk_widget_add_css_class(separator, "x3d-sidebar-divider");
  gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), separator);
  gtk_list_box_append(shell->sidebar_list, row);
}

void shell_set_navigation_visible(shellSTATE *shell, const char *page_id,
                                     bool visible) {
  GtkListBoxRow *row = shell_find_navigation(shell, page_id);
  if (row)
    gtk_widget_set_visible(GTK_WIDGET(row), visible);
}

void shell_select_navigation(shellSTATE *shell, const char *page_id) {
  GtkListBoxRow *row = shell_find_navigation(shell, page_id);
  if (!shell || !row)
    return;
  shell->suppress_navigation = true;
  gtk_list_box_select_row(shell->sidebar_list, row);
  shell->suppress_navigation = false;
}

void shell_set_actions(shellSTATE *shell, bool can_apply, bool can_cancel,
                          bool can_default) {
  if (!shell)
    return;
  gtk_widget_set_sensitive(GTK_WIDGET(shell->apply_button), can_apply);
  gtk_widget_set_sensitive(GTK_WIDGET(shell->cancel_button), can_cancel);
  gtk_widget_set_sensitive(GTK_WIDGET(shell->default_button), can_default);
}

void shell_set_actions_visible(shellSTATE *shell, bool visible) {
  if (!shell)
    return;
  if (shell->actions_box)
    gtk_widget_set_visible(shell->actions_box, visible);
  else {
    gtk_widget_set_visible(GTK_WIDGET(shell->apply_button), visible);
    gtk_widget_set_visible(GTK_WIDGET(shell->cancel_button), visible);
    gtk_widget_set_visible(GTK_WIDGET(shell->default_button), visible);
  }
}

void shell_hide_sidebar(shellSTATE *shell) {
  if (shell && adw_overlay_split_view_get_collapsed(shell->split_view))
    adw_overlay_split_view_set_show_sidebar(shell->split_view, false);
}

void shell_connect_navigation(shellSTATE *shell,
                                 navigationCALLBACK callback,
                                 void *userdata) {
  if (!shell)
    return;
  shell->navigation = callback;
  shell->navigation_userdata = userdata;
}

void shell_connect_action(shellSTATE *shell,
                             shellACTION_CALLBACK callback, void *userdata) {
  if (!shell)
    return;
  shell->action = callback;
  shell->action_userdata = userdata;
}

void shell_connect_close(shellSTATE *shell, shellCLOSE_CALLBACK callback,
                            void *userdata) {
  if (!shell)
    return;
  shell->close = callback;
  shell->close_userdata = userdata;
}

bool theme_init(void) {
  GdkDisplay *display = gdk_display_get_default();
  if (!display)
    return false;
  if (!theme_display)
    theme_display = g_object_ref(display);
  if (!base_theme_provider) {
    base_theme_provider = gtk_css_provider_new();
    gtk_style_context_add_provider_for_display(
        display, GTK_STYLE_PROVIDER(base_theme_provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  }
  if (!override_css_provider) {
    override_css_provider = gtk_css_provider_new();
    gtk_style_context_add_provider_for_display(
        display, GTK_STYLE_PROVIDER(override_css_provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
  }
  if (!responsive_css_provider) {
    responsive_css_provider = gtk_css_provider_new();
    gtk_css_provider_load_from_string(responsive_css_provider,
                                      k_responsive_css);
    gtk_style_context_add_provider_for_display(
        display, GTK_STYLE_PROVIDER(responsive_css_provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 2);
  }
  return true;
}

bool theme_apply(const themeVIEW_PREFS *prefs) {
  if (!prefs || !base_theme_provider || !override_css_provider)
    return false;

  const char *resource_path = "/org/x3d-toggle/gui/theme.css";
  switch (prefs->theme_index) {
  case 1:
    resource_path = "/org/x3d-toggle/gui/theme-imperial.css";
    break;
  case 2:
    resource_path = "/org/x3d-toggle/gui/theme-lact.css";
    break;
  case 3:
  case 4:
  case 5:
    resource_path = "/org/x3d-toggle/gui/theme-adaptive.css";
    break;
  default:
    break;
  }

  /* Keep AdwStyleManager at ADW_COLOR_SCHEME_DEFAULT so unscoped SNI popovers
   * always honor the live desktop light/dark portal without app leakage. */
  adw_style_manager_set_color_scheme(adw_style_manager_get_default(),
                                     ADW_COLOR_SCHEME_DEFAULT);
  gtk_css_provider_load_from_resource(base_theme_provider, resource_path);

  static const char *const accents[] = {
      NULL, "#e8611a", "#C0A36A", "#3daee9", "#4dd0e1", "#4ade80"};
  static const char *const fonts[] = {
      NULL, "Inter", "Sans", "Monospace", "Cinzel"};
  GString *css = g_string_new("");
  int font_size = CLAMP(prefs->font_size_pt, 9, 18);
  const char *font =
      prefs->font_index < G_N_ELEMENTS(fonts) ? fonts[prefs->font_index] : NULL;
  const char *accent =
      prefs->color_index < G_N_ELEMENTS(accents)
          ? accents[prefs->color_index]
          : NULL;

  if (prefs->theme_index == 3) {
    g_string_append(
        css,
        "window.x3d-main-window, window.x3d-user-theme { "
        "--window-bg-color: #fafafa; --window-fg-color: #1e1e1e; "
        "--view-bg-color: #ffffff; --view-fg-color: #1e1e1e; "
        "--card-bg-color: #ffffff; --card-fg-color: #1e1e1e; "
        "--sidebar-bg-color: #ebebeb; --sidebar-fg-color: #1e1e1e; "
        "--headerbar-bg-color: #f3f3f3; --headerbar-fg-color: #1e1e1e; "
        "--border-color: rgba(0, 0, 0, 0.14); "
        "background-color: #fafafa; color: #1e1e1e; }\n");
  } else if (prefs->theme_index == 4) {
    g_string_append(
        css,
        "window.x3d-main-window, window.x3d-user-theme { "
        "--window-bg-color: #242424; --window-fg-color: #f2f2f4; "
        "--view-bg-color: #1e1e1e; --view-fg-color: #f2f2f4; "
        "--card-bg-color: #2e2e30; --card-fg-color: #f2f2f4; "
        "--sidebar-bg-color: #303030; --sidebar-fg-color: #f2f2f4; "
        "--headerbar-bg-color: #303030; --headerbar-fg-color: #ffffff; "
        "--border-color: rgba(255, 255, 255, 0.14); "
        "background-color: #242424; color: #f2f2f4; }\n");
  }

  if (font || font_size != 11) {
    g_string_append(
        css, "window.x3d-main-window.background, window.x3d-user-theme.background { ");
    if (font)
      g_string_append_printf(css, "font-family: \"%s\"; ", font);
    g_string_append_printf(css, "font-size: %dpt; }", font_size);
    g_string_append_c(css, '\n');
  }
  if (accent) {
    g_string_append_printf(
        css,
        ".x3d-main-window .x3d-accent, .x3d-user-theme .x3d-accent, "
        ".x3d-main-window .x3d-subsection-title, .x3d-user-theme .x3d-subsection-title, "
        ".x3d-main-window .navigation-sidebar row:selected, "
        ".x3d-main-window .navigation-sidebar row:selected label { color: %s; }\n"
        ".x3d-main-window .navigation-sidebar row:selected, "
        ".x3d-user-theme .navigation-sidebar row:selected { "
        "background-color: color-mix(in srgb, %s 22%%, transparent); "
        "border-left: 3px solid %s; }\n"
        ".x3d-main-window button.x3d-popup-btn, "
        ".x3d-user-theme button.x3d-popup-btn, "
        ".x3d-main-window button.x3d-action-btn, "
        ".x3d-user-theme button.x3d-action-btn { "
        "background-color: color-mix(in srgb, %s 16%%, transparent); "
        "background-image: linear-gradient(115deg, "
        "rgba(255, 255, 255, 0) 32%%, "
        "color-mix(in srgb, %s 34%%, transparent) 50%%, "
        "rgba(255, 255, 255, 0) 68%%); "
        "color: %s; border-color: color-mix(in srgb, %s 54%%, transparent); "
        "border-left: 3px solid %s; }\n"
        ".x3d-main-window button.x3d-popup-btn:hover:not(:disabled), "
        ".x3d-user-theme button.x3d-popup-btn:hover:not(:disabled), "
        ".x3d-main-window button.x3d-action-btn:hover:not(:disabled), "
        ".x3d-user-theme button.x3d-action-btn:hover:not(:disabled) { "
        "background-color: color-mix(in srgb, %s 26%%, transparent); "
        "border-color: %s; }\n"
        ".x3d-main-window button.x3d-toggle-pill:checked, "
        ".x3d-user-theme button.x3d-toggle-pill:checked, "
        ".x3d-main-window button.x3d-toggle-pill.active, "
        ".x3d-user-theme button.x3d-toggle-pill.active, "
        ".x3d-main-window button.x3d-primary, "
        ".x3d-user-theme button.x3d-primary { background-color: %s; "
        "background-image: linear-gradient(115deg, "
        "rgba(255, 255, 255, 0) 34%%, rgba(255, 255, 255, 0.40) 50%%, "
        "rgba(255, 255, 255, 0) 66%%); "
        "background-size: 260%% 100%%; background-repeat: no-repeat; "
        "background-position: 145%% 0; color: #0a0a0a; border-color: %s; }\n"
        ".x3d-main-window button.x3d-toggle-pill:checked:hover:not(:disabled), "
        ".x3d-user-theme button.x3d-toggle-pill:checked:hover:not(:disabled), "
        ".x3d-main-window button.x3d-toggle-pill.active:hover:not(:disabled), "
        ".x3d-user-theme button.x3d-toggle-pill.active:hover:not(:disabled), "
        ".x3d-main-window button.x3d-primary:hover:not(:disabled), "
        ".x3d-user-theme button.x3d-primary:hover:not(:disabled) { "
        "background-position: -45%% 0; color: #0a0a0a; }\n"
        ".x3d-main-window button.x3d-sidebar-cta-apply:not(:disabled) { "
        "background-color: %s; color: #0a0a0a; }\n"
        ".x3d-main-window button.x3d-sidebar-cta-apply:disabled { "
        "background-color: color-mix(in srgb, %s 30%%, transparent); }\n"
        ".x3d-main-window scale trough highlight, "
        ".x3d-user-theme scale trough highlight { background-image: none; "
        "background-color: %s; }\n"
        ".x3d-main-window scale slider, .x3d-user-theme scale slider, "
        ".x3d-main-window entry:focus, .x3d-user-theme entry:focus, "
        ".x3d-main-window spinbutton:focus, .x3d-user-theme spinbutton:focus { border-color: %s; }\n",
        accent, accent, accent, accent, accent, accent, accent, accent, accent,
        accent, accent, accent, accent, accent, accent, accent);
  }
  gtk_css_provider_load_from_string(override_css_provider, css->str);
  g_string_free(css, TRUE);
  return true;
}

void theme_shutdown(void) {
  if (theme_display) {
    if (base_theme_provider)
      gtk_style_context_remove_provider_for_display(
          theme_display, GTK_STYLE_PROVIDER(base_theme_provider));
    if (override_css_provider)
      gtk_style_context_remove_provider_for_display(
          theme_display, GTK_STYLE_PROVIDER(override_css_provider));
    if (responsive_css_provider)
      gtk_style_context_remove_provider_for_display(
          theme_display, GTK_STYLE_PROVIDER(responsive_css_provider));
  }
  g_clear_object(&base_theme_provider);
  g_clear_object(&override_css_provider);
  g_clear_object(&responsive_css_provider);
  g_clear_object(&theme_display);
}

bool resource_read_text(const char *resource_path, char *out,
                           size_t out_size) {
  if (!resource_path || !resource_path[0] || !out || out_size == 0)
    return false;
  out[0] = '\0';
  GError *error = NULL;
  GBytes *bytes = g_resources_lookup_data(resource_path, 0, &error);
  if (!bytes) {
    g_clear_error(&error);
    return false;
  }
  gsize size = 0;
  const char *data = g_bytes_get_data(bytes, &size);
  size_t copy = size < out_size - 1 ? (size_t)size : out_size - 1;
  memcpy(out, data, copy);
  out[copy] = '\0';
  g_bytes_unref(bytes);
  return true;
}

bool resource_exists(const char *resource_path) {
  if (!resource_path || !resource_path[0])
    return false;
  GError *error = NULL;
  bool exists =
      g_resources_get_info(resource_path, G_RESOURCE_LOOKUP_FLAGS_NONE, NULL,
                           NULL, &error);
  g_clear_error(&error);
  return exists;
}

static gboolean timer_source(gpointer userdata) {
  timerSTATE *timer = userdata;
  if (!timer)
    return G_SOURCE_REMOVE;
  timer->dispatching = true;
  bool keep_alive =
      timer->callback && timer->callback(timer->userdata);
  timer->dispatching = false;
  if (timer->removed || !timer->repeat || !keep_alive) {
    timer->source_id = 0;
    destroyCALLBACK destroy = timer->destroy;
    void *destroy_userdata = timer->userdata;
    timer->destroy = NULL;
    if (destroy)
      destroy(destroy_userdata);
    g_free(timer);
    return G_SOURCE_REMOVE;
  }
  return G_SOURCE_CONTINUE;
}

timerSTATE *timer_add(unsigned interval_ms, bool repeat,
                      timerCALLBACK callback, void *userdata,
                      destroyCALLBACK destroy) {
  if (interval_ms == 0 || !callback)
    return NULL;
  timerSTATE *timer = g_new0(timerSTATE, 1);
  timer->repeat = repeat;
  timer->callback = callback;
  timer->userdata = userdata;
  timer->destroy = destroy;
  timer->source_id = g_timeout_add(interval_ms, timer_source, timer);
  if (timer->source_id != 0)
    return timer;
  if (timer->destroy)
    timer->destroy(timer->userdata);
  g_free(timer);
  return NULL;
}

void timer_remove(timerSTATE *timer) {
  if (!timer)
    return;
  timer->removed = true;
  if (timer->source_id != 0) {
    if (!timer->dispatching)
      g_source_remove(timer->source_id);
    timer->source_id = 0;
  }
  if (timer->dispatching)
    return;
  destroyCALLBACK destroy = timer->destroy;
  void *destroy_userdata = timer->userdata;
  timer->destroy = NULL;
  if (destroy)
    destroy(destroy_userdata);
  g_free(timer);
}

struct fdWATCH_IMPL {
  guint source_id;
  int fd;
  bool removed;
  bool dispatching;
  fdWATCH_CALLBACK callback;
  void *userdata;
  destroyCALLBACK destroy;
};

static gboolean fd_watch_dispatch(gint fd, GIOCondition condition,
                                  gpointer userdata) {
  (void)condition;
  fdWATCH *watch = userdata;
  if (!watch || watch->removed)
    return G_SOURCE_REMOVE;
  watch->dispatching = true;
  bool keep = watch->callback && watch->callback((int)fd, watch->userdata);
  watch->dispatching = false;
  if (!keep || watch->removed) {
    watch->source_id = 0;
    destroyCALLBACK destroy = watch->destroy;
    void *destroy_userdata = watch->userdata;
    watch->destroy = NULL;
    if (destroy)
      destroy(destroy_userdata);
    g_free(watch);
    return G_SOURCE_REMOVE;
  }
  return G_SOURCE_CONTINUE;
}

fdWATCH *fd_watch_add(int fd, fdWATCH_CALLBACK callback, void *userdata,
                      destroyCALLBACK destroy) {
  if (fd < 0 || !callback)
    return NULL;
  fdWATCH *watch = g_new0(fdWATCH, 1);
  watch->fd = fd;
  watch->callback = callback;
  watch->userdata = userdata;
  watch->destroy = destroy;
  watch->source_id = g_unix_fd_add(fd, (GIOCondition)(G_IO_IN | G_IO_HUP | G_IO_ERR),
                                   fd_watch_dispatch, watch);
  return watch;
}

void fd_watch_remove(fdWATCH *watch) {
  if (!watch || watch->removed)
    return;
  watch->removed = true;
  if (watch->source_id != 0) {
    if (!watch->dispatching)
      g_source_remove(watch->source_id);
    watch->source_id = 0;
  }
  if (watch->dispatching)
    return;
  destroyCALLBACK destroy = watch->destroy;
  void *destroy_userdata = watch->userdata;
  watch->destroy = NULL;
  if (destroy)
    destroy(destroy_userdata);
  g_free(watch);
}

#ifdef GDK_WINDOWING_X11
static bool window_x11_state(gtkWINDOW *window, bool sticky, bool below) {
  GtkWindow *native = UI_INTERNAL_WINDOW(window);
  if (!native || !gtk_widget_get_realized(GTK_WIDGET(native)))
    return false;
  GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(native));
  if (!surface || !GDK_IS_X11_SURFACE(surface))
    return false;

  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  Display *display = gdk_x11_display_get_xdisplay(
      gtk_widget_get_display(GTK_WIDGET(native)));
  Window xid = gdk_x11_surface_get_xid(surface);
  G_GNUC_END_IGNORE_DEPRECATIONS
  Atom state = XInternAtom(display, "_NET_WM_STATE", False);
  Atom sticky_atom = XInternAtom(display, "_NET_WM_STATE_STICKY", False);
  Atom below_atom = XInternAtom(display, "_NET_WM_STATE_BELOW", False);
  struct {
    Atom atom;
    bool enabled;
  } states[] = {{sticky_atom, sticky}, {below_atom, below}};
  Window root = DefaultRootWindow(display);
  int sent = 0;
  for (size_t i = 0; i < sizeof(states) / sizeof(states[0]); i++) {
    XClientMessageEvent event;
    memset(&event, 0, sizeof(event));
    event.type = ClientMessage;
    event.window = xid;
    event.message_type = state;
    event.format = 32;
    event.data.l[0] = states[i].enabled ? 1L : 0L;
    event.data.l[1] = (long)states[i].atom;
    event.data.l[2] = 0;
    event.data.l[3] = 1;
    sent += XSendEvent(display, root, False,
                       SubstructureRedirectMask | SubstructureNotifyMask,
                       (XEvent *)&event) != 0;
  }
  XFlush(display);
  return sent == (int)(sizeof(states) / sizeof(states[0]));
}
#endif

bool window_apply_hints(gtkWINDOW *window, bool sticky, bool below) {
#ifdef GDK_WINDOWING_X11
  return window_x11_state(window, sticky, below);
#else
  (void)window;
  (void)sticky;
  (void)below;
  return false;
#endif
}

typedef struct {
  windowBOOL_CALLBACK callback;
  void *userdata;
} windowMAXIMIZED_CTX;

static void free_window_maximized_ctx(gpointer data, GClosure *closure) {
  (void)closure;
  g_free(data);
}

static void on_window_maximized_notify(GObject *obj, GParamSpec *pspec,
                                       gpointer userdata) {
  (void)pspec;
  windowMAXIMIZED_CTX *ctx = userdata;
  if (!ctx || !ctx->callback || !GTK_IS_WINDOW(obj))
    return;
  gtkWINDOW *win = (gtkWINDOW *)obj;
  ctx->callback(win, window_is_maximized(win), ctx->userdata);
}

bool window_is_maximized(const gtkWINDOW *window) {
  if (!window || !GTK_IS_WINDOW(window))
    return false;
  GtkWindow *win = GTK_WINDOW(window);
  return gtk_window_is_maximized(win) || gtk_window_is_fullscreen(win);
}

void window_connect_maximized(gtkWINDOW *window,
                              windowBOOL_CALLBACK callback, void *userdata) {
  if (!window || !GTK_IS_WINDOW(window) || !callback)
    return;
  windowMAXIMIZED_CTX *ctx = g_new0(windowMAXIMIZED_CTX, 1);
  ctx->callback = callback;
  ctx->userdata = userdata;
  g_signal_connect_data(window, "notify::maximized",
                        G_CALLBACK(on_window_maximized_notify), ctx,
                        free_window_maximized_ctx, 0);
  windowMAXIMIZED_CTX *fctx = g_new0(windowMAXIMIZED_CTX, 1);
  fctx->callback = callback;
  fctx->userdata = userdata;
  g_signal_connect_data(window, "notify::fullscreened",
                        G_CALLBACK(on_window_maximized_notify), fctx,
                        free_window_maximized_ctx, 0);
}