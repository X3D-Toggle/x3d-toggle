#include "api_internal.h"

#include <string.h>

#ifdef GDK_WINDOWING_X11
#include <gdk/x11/gdkx.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#endif

typedef struct {
  uiAPP_CALLBACKS callbacks;
} UiAppContext;

struct uiShell {
  GtkWindow *window;
  AdwToastOverlay *toast;
  AdwOverlaySplitView *split_view;
  GtkToggleButton *sidebar_toggle;
  GtkListBox *sidebar_list;
  GtkButton *apply_button;
  GtkButton *cancel_button;
  GtkButton *default_button;
  GtkStack *content_stack;
  uiNavigationCallback navigation;
  void *navigation_userdata;
  uiShellActionCallback action;
  void *action_userdata;
  uiShellCloseCallback close;
  void *close_userdata;
  bool suppress_navigation;
};

static GtkCssProvider *base_theme_provider;
static GtkCssProvider *override_css_provider;
static GdkDisplay *theme_display;

static void on_app_activate(GtkApplication *application, gpointer userdata) {
  (void)userdata;
  UiAppContext *context =
      g_object_get_data(G_OBJECT(application), "ui-app-context");
  if (context && context->callbacks.activate)
    context->callbacks.activate((uiAPP *)application,
                                context->callbacks.userdata);
}

static void on_app_shutdown(GtkApplication *application, gpointer userdata) {
  (void)userdata;
  UiAppContext *context =
      g_object_get_data(G_OBJECT(application), "ui-app-context");
  if (context && context->callbacks.shutdown)
    context->callbacks.shutdown((uiAPP *)application,
                                context->callbacks.userdata);
}

static int on_app_command_line(GApplication *application,
                               GApplicationCommandLine *command_line,
                               gpointer userdata) {
  (void)userdata;
  UiAppContext *context =
      g_object_get_data(G_OBJECT(application), "ui-app-context");
  if (!context || !context->callbacks.command_line)
    return 1;
  int argc = 0;
  char **argv =
      g_application_command_line_get_arguments(command_line, &argc);
  int status = context->callbacks.command_line(
      (uiAPP *)application, argc, argv, context->callbacks.userdata);
  g_strfreev(argv);
  if (status == 0)
    g_application_activate(application);
  return status;
}

bool ui_types_register(void) {
  g_type_ensure(UI_TYPE_CURRENT_WIDGET);
  g_type_ensure(UI_TYPE_STAGED_WIDGET);
  g_type_ensure(UI_TYPE_IMMEDIATE_WIDGET);
  g_type_ensure(UI_TYPE_DANGER_WIDGET);
  return true;
}

uiAPP *ui_app_new(const char *application_id,
                  const uiAPP_CALLBACKS *callbacks) {
  if (!application_id || !application_id[0])
    return NULL;
  GApplicationFlags flags = G_APPLICATION_DEFAULT_FLAGS;
  if (callbacks && callbacks->command_line)
    flags |= G_APPLICATION_HANDLES_COMMAND_LINE;
  AdwApplication *application =
      adw_application_new(application_id, flags);
  if (!application)
    return NULL;

  UiAppContext *context = g_new0(UiAppContext, 1);
  if (callbacks)
    context->callbacks = *callbacks;
  g_object_set_data_full(G_OBJECT(application), "ui-app-context", context,
                         g_free);
  g_signal_connect(application, "activate", G_CALLBACK(on_app_activate), NULL);
  g_signal_connect(application, "shutdown", G_CALLBACK(on_app_shutdown), NULL);
  if (callbacks && callbacks->command_line)
    g_signal_connect(application, "command-line",
                     G_CALLBACK(on_app_command_line), NULL);
  return (uiAPP *)application;
}

int ui_app_run(uiAPP *app, int argc, char **argv) {
  if (!app)
    return 1;
  return g_application_run(G_APPLICATION(app), argc, argv);
}

void ui_app_unref(uiAPP *app) {
  if (app)
    g_object_unref(G_OBJECT(app));
}

static GtkListBoxRow *ui_shell_find_navigation(uiSHELL *shell,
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

static void ui_shell_navigation_selected(GtkListBox *list, GtkListBoxRow *row,
                                         gpointer userdata) {
  (void)list;
  uiSHELL *shell = userdata;
  if (!shell || shell->suppress_navigation || !row || !shell->navigation)
    return;
  const char *page_id = gtk_widget_get_name(GTK_WIDGET(row));
  if (page_id && page_id[0])
    shell->navigation(page_id, shell->navigation_userdata);
}

static void ui_shell_button_clicked(GtkButton *button, gpointer userdata) {
  uiSHELL *shell = userdata;
  if (!shell || !shell->action)
    return;
  uiSHELL_ACTION action = UI_SHELL_ACTION_APPLY;
  if (button == shell->cancel_button)
    action = UI_SHELL_ACTION_CANCEL;
  else if (button == shell->default_button)
    action = UI_SHELL_ACTION_DEFAULT;
  (void)shell->action(action, shell->action_userdata);
}

static gboolean ui_shell_close_request(GtkWindow *window, gpointer userdata) {
  (void)window;
  uiSHELL *shell = userdata;
  return shell && shell->close && shell->close(shell->close_userdata);
}

static gboolean ui_shell_key_pressed(GtkEventControllerKey *controller,
                                     guint keyval, guint keycode,
                                     GdkModifierType state,
                                     gpointer userdata) {
  (void)controller;
  (void)keycode;
  uiSHELL *shell = userdata;
  if (!shell || !shell->action)
    return FALSE;
  uiSHELL_ACTION action;
  if ((state & GDK_CONTROL_MASK) &&
      (keyval == GDK_KEY_q || keyval == GDK_KEY_Q))
    action = UI_SHELL_ACTION_QUIT;
  else if (keyval == GDK_KEY_Escape)
    action = UI_SHELL_ACTION_BACK;
  else
    return FALSE;
  return shell->action(action, shell->action_userdata);
}

uiSHELL *ui_shell_new(uiAPP *app) {
  if (!app)
    return NULL;
  GtkBuilder *builder =
      gtk_builder_new_from_resource("/org/x3d-toggle/gui/x3d-toggle.ui");
  if (!builder)
    return NULL;
  uiSHELL *shell = g_new0(uiSHELL, 1);
  shell->window = GTK_WINDOW(gtk_builder_get_object(builder, "main_window"));
  shell->toast =
      ADW_TOAST_OVERLAY(gtk_builder_get_object(builder, "toast_overlay"));
  shell->split_view = ADW_OVERLAY_SPLIT_VIEW(
      gtk_builder_get_object(builder, "split_view"));
  shell->sidebar_toggle = GTK_TOGGLE_BUTTON(
      gtk_builder_get_object(builder, "btn_sidebar_toggle"));
  shell->sidebar_list =
      GTK_LIST_BOX(gtk_builder_get_object(builder, "sidebar_list"));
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
  g_object_bind_property(shell->split_view, "show-sidebar",
                         shell->sidebar_toggle, "active",
                         G_BINDING_BIDIRECTIONAL | G_BINDING_SYNC_CREATE);

  AdwBreakpoint *breakpoint =
      adw_breakpoint_new(adw_breakpoint_condition_new_length(
          ADW_BREAKPOINT_CONDITION_MAX_WIDTH, 720.0, ADW_LENGTH_UNIT_PX));
  adw_breakpoint_add_setters(breakpoint, G_OBJECT(shell->split_view),
                             "collapsed", TRUE, G_OBJECT(shell->content_stack),
                             "margin-start", 12, G_OBJECT(shell->content_stack),
                             "margin-end", 12, NULL);
  adw_application_window_add_breakpoint(
      ADW_APPLICATION_WINDOW(shell->window), breakpoint);

  g_signal_connect(shell->sidebar_list, "row-selected",
                   G_CALLBACK(ui_shell_navigation_selected), shell);
  g_signal_connect(shell->window, "close-request",
                   G_CALLBACK(ui_shell_close_request), shell);
  g_signal_connect(shell->apply_button, "clicked",
                   G_CALLBACK(ui_shell_button_clicked), shell);
  g_signal_connect(shell->cancel_button, "clicked",
                   G_CALLBACK(ui_shell_button_clicked), shell);
  g_signal_connect(shell->default_button, "clicked",
                   G_CALLBACK(ui_shell_button_clicked), shell);

  GtkEventController *keys = gtk_event_controller_key_new();
  g_signal_connect(keys, "key-pressed", G_CALLBACK(ui_shell_key_pressed),
                   shell);
  gtk_widget_add_controller(GTK_WIDGET(shell->window), keys);
  return shell;
}

void ui_shell_free(uiSHELL *shell) {
  if (!shell)
    return;
  shell->navigation = NULL;
  shell->action = NULL;
  shell->close = NULL;
  gtk_window_destroy(shell->window);
  g_object_unref(shell->window);
  g_free(shell);
}

void ui_shell_present(uiSHELL *shell) {
  if (shell)
    gtk_window_present(shell->window);
}

void ui_shell_close(uiSHELL *shell) {
  if (shell)
    gtk_window_close(shell->window);
}

uiWINDOW *ui_shell_window(uiSHELL *shell) {
  return shell ? (uiWINDOW *)shell->window : NULL;
}

uiTOAST *ui_shell_toast(uiSHELL *shell) {
  return shell ? (uiTOAST *)shell->toast : NULL;
}

uiWIDGET *ui_shell_add_page(uiSHELL *shell, const char *page_id,
                            const char *title) {
  if (!shell || !page_id || !page_id[0])
    return NULL;
  if (gtk_stack_get_child_by_name(shell->content_stack, page_id))
    return NULL;
  return ui_page_box_new((uiWIDGET *)shell->content_stack, page_id, title);
}

void ui_shell_show_page(uiSHELL *shell, const char *page_id) {
  if (shell && page_id && page_id[0])
    gtk_stack_set_visible_child_name(shell->content_stack, page_id);
}

bool ui_shell_add_navigation(uiSHELL *shell, const char *page_id,
                             const char *title, bool subnav, bool hidden) {
  if (!shell || !page_id || !page_id[0] || !title ||
      ui_shell_find_navigation(shell, page_id))
    return false;
  GtkWidget *row = gtk_list_box_row_new();
  gtk_widget_set_name(row, page_id);
  gtk_widget_set_visible(row, !hidden);
  if (subnav)
    gtk_widget_add_css_class(row, "x3d-subnav-row");
  GtkWidget *label = gtk_label_new(title);
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), label);
  gtk_list_box_append(shell->sidebar_list, row);
  return true;
}

void ui_shell_add_separator(uiSHELL *shell) {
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

void ui_shell_set_navigation_visible(uiSHELL *shell, const char *page_id,
                                     bool visible) {
  GtkListBoxRow *row = ui_shell_find_navigation(shell, page_id);
  if (row)
    gtk_widget_set_visible(GTK_WIDGET(row), visible);
}

void ui_shell_select_navigation(uiSHELL *shell, const char *page_id) {
  GtkListBoxRow *row = ui_shell_find_navigation(shell, page_id);
  if (!shell || !row)
    return;
  shell->suppress_navigation = true;
  gtk_list_box_select_row(shell->sidebar_list, row);
  shell->suppress_navigation = false;
}

void ui_shell_set_actions(uiSHELL *shell, bool can_apply, bool can_cancel,
                          bool can_default) {
  if (!shell)
    return;
  gtk_widget_set_sensitive(GTK_WIDGET(shell->apply_button), can_apply);
  gtk_widget_set_sensitive(GTK_WIDGET(shell->cancel_button), can_cancel);
  gtk_widget_set_sensitive(GTK_WIDGET(shell->default_button), can_default);
}

void ui_shell_hide_sidebar(uiSHELL *shell) {
  if (shell && adw_overlay_split_view_get_collapsed(shell->split_view))
    adw_overlay_split_view_set_show_sidebar(shell->split_view, false);
}

void ui_shell_connect_navigation(uiSHELL *shell,
                                 uiNavigationCallback callback,
                                 void *userdata) {
  if (!shell)
    return;
  shell->navigation = callback;
  shell->navigation_userdata = userdata;
}

void ui_shell_connect_action(uiSHELL *shell,
                             uiShellActionCallback callback, void *userdata) {
  if (!shell)
    return;
  shell->action = callback;
  shell->action_userdata = userdata;
}

void ui_shell_connect_close(uiSHELL *shell, uiShellCloseCallback callback,
                            void *userdata) {
  if (!shell)
    return;
  shell->close = callback;
  shell->close_userdata = userdata;
}

bool ui_theme_init(void) {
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
  return true;
}

bool ui_theme_apply(const uiTHEME_PREFS *prefs) {
  if (!prefs || !base_theme_provider || !override_css_provider)
    return false;

  AdwColorScheme scheme = ADW_COLOR_SCHEME_FORCE_DARK;
  const char *resource_path = "/org/x3d-toggle/gui/theme.css";
  switch (prefs->theme_index) {
  case 1:
    resource_path = "/org/x3d-toggle/gui/theme-imperial.css";
    break;
  case 2:
    resource_path = "/org/x3d-toggle/gui/theme-lact.css";
    break;
  case 3:
    scheme = ADW_COLOR_SCHEME_FORCE_LIGHT;
    resource_path = "/org/x3d-toggle/gui/theme-adaptive.css";
    break;
  case 4:
    resource_path = "/org/x3d-toggle/gui/theme-adaptive.css";
    break;
  case 5:
    scheme = ADW_COLOR_SCHEME_DEFAULT;
    resource_path = "/org/x3d-toggle/gui/theme-adaptive.css";
    break;
  default:
    break;
  }

  adw_style_manager_set_color_scheme(adw_style_manager_get_default(), scheme);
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

  if (font || font_size != 11) {
    g_string_append(css, "window.background { ");
    if (font)
      g_string_append_printf(css, "font-family: \"%s\"; ", font);
    g_string_append_printf(css, "font-size: %dpt; }", font_size);
    g_string_append_c(css, '\n');
  }
  if (accent) {
    g_string_append_printf(
        css,
        ".x3d-accent, .x3d-subsection-title, "
        ".navigation-sidebar row:selected, "
        ".navigation-sidebar row:selected label { color: %s; }\n"
        "button.x3d-toggle-pill:checked, button.x3d-toggle-pill.active, "
        "button.x3d-primary { background-color: %s; color: #0a0a0a; "
        "border-color: %s; }\n"
        "button.x3d-sidebar-cta-apply:not(:disabled) { "
        "background-color: %s; color: #0a0a0a; }\n"
        "button.x3d-sidebar-cta-apply:disabled { "
        "background-color: color-mix(in srgb, %s 24%%, transparent); }\n"
        "scale trough highlight { background-image: none; "
        "background-color: %s; }\n"
        "scale slider, entry:focus, spinbutton:focus { border-color: %s; }\n",
        accent, accent, accent, accent, accent, accent, accent);
  }
  gtk_css_provider_load_from_string(override_css_provider, css->str);
  g_string_free(css, TRUE);
  return true;
}

void ui_theme_shutdown(void) {
  if (theme_display) {
    if (base_theme_provider)
      gtk_style_context_remove_provider_for_display(
          theme_display, GTK_STYLE_PROVIDER(base_theme_provider));
    if (override_css_provider)
      gtk_style_context_remove_provider_for_display(
          theme_display, GTK_STYLE_PROVIDER(override_css_provider));
  }
  g_clear_object(&base_theme_provider);
  g_clear_object(&override_css_provider);
  g_clear_object(&theme_display);
}

bool ui_resource_read_text(const char *resource_path, char *out,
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

bool ui_resource_exists(const char *resource_path) {
  if (!resource_path || !resource_path[0])
    return false;
  GError *error = NULL;
  bool exists =
      g_resources_get_info(resource_path, G_RESOURCE_LOOKUP_FLAGS_NONE, NULL,
                           NULL, &error);
  g_clear_error(&error);
  return exists;
}

static gboolean ui_timer_source(gpointer userdata) {
  uiTIMER *timer = userdata;
  if (!timer)
    return G_SOURCE_REMOVE;
  timer->dispatching = true;
  bool keep_alive =
      timer->callback && timer->callback(timer->userdata);
  timer->dispatching = false;
  if (timer->removed || !timer->repeat || !keep_alive) {
    timer->source_id = 0;
    uiDestroyCallback destroy = timer->destroy;
    void *destroy_userdata = timer->userdata;
    timer->destroy = NULL;
    if (destroy)
      destroy(destroy_userdata);
    g_free(timer);
    return G_SOURCE_REMOVE;
  }
  return G_SOURCE_CONTINUE;
}

uiTIMER *ui_timer_add(unsigned interval_ms, bool repeat,
                      uiTimerCallback callback, void *userdata,
                      uiDestroyCallback destroy) {
  if (interval_ms == 0 || !callback)
    return NULL;
  uiTIMER *timer = g_new0(uiTIMER, 1);
  timer->repeat = repeat;
  timer->callback = callback;
  timer->userdata = userdata;
  timer->destroy = destroy;
  timer->source_id = g_timeout_add(interval_ms, ui_timer_source, timer);
  return timer->source_id != 0 ? timer : (g_free(timer), NULL);
}

void ui_timer_remove(uiTIMER *timer) {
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
  uiDestroyCallback destroy = timer->destroy;
  void *destroy_userdata = timer->userdata;
  timer->destroy = NULL;
  if (destroy)
    destroy(destroy_userdata);
  g_free(timer);
}

#ifdef GDK_WINDOWING_X11
static bool ui_window_x11_state(uiWINDOW *window, bool sticky, bool below) {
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

bool ui_window_apply_hints(uiWINDOW *window, bool sticky, bool below) {
#ifdef GDK_WINDOWING_X11
  return ui_window_x11_state(window, sticky, below);
#else
  (void)window;
  (void)sticky;
  (void)below;
  return false;
#endif
}