#include "api_internal.h"

typedef struct {
  uiDIALOG_ACTION *actions;
  uiDIALOG_CHOICE *choices;
  size_t action_count;
  uiDialogCallback callback;
  void *userdata;
  uiDestroyCallback destroy;
} UiDialogContext;

static uiExternalDialogCallback external_dialog_callback;
static void *external_dialog_userdata;

static void ui_dialog_context_free(gpointer userdata, GClosure *closure) {
  (void)closure;
  UiDialogContext *context = userdata;
  if (!context)
    return;
  if (context->destroy)
    context->destroy(context->userdata);
  for (size_t i = 0; i < context->action_count; i++) {
    g_free((void *)context->actions[i].id);
    g_free((void *)context->actions[i].label);
  }
  g_free(context->actions);
  g_free(context->choices);
  g_free(context);
}

static void on_dialog_response(AdwAlertDialog *dialog, const char *response,
                               gpointer userdata) {
  (void)dialog;
  UiDialogContext *context = userdata;
  if (!context || !context->callback)
    return;
  uiDIALOG_CHOICE choice = UI_DIALOG_CANCEL;
  for (size_t i = 0; i < context->action_count; i++) {
    if (g_strcmp0(response, context->actions[i].id) == 0) {
      choice = context->choices[i];
      break;
    }
  }
  context->callback(choice, context->userdata);
}

uiWINDOW *ui_window_new(uiWINDOW *parent, const char *title, int width,
                        int height, bool modal, uiWIDGET **content_out) {
  if (width <= 0 || height <= 0)
    return NULL;
  GtkWidget *window = adw_window_new();
  if (!window)
    return NULL;
  gtk_window_set_title(GTK_WINDOW(window), title ? title : "");
  gtk_window_set_default_size(GTK_WINDOW(window), width, height);
  gtk_window_set_modal(GTK_WINDOW(window), modal);
  gtk_window_set_destroy_with_parent(GTK_WINDOW(window), true);
  if (parent)
    gtk_window_set_transient_for(GTK_WINDOW(window),
                                 UI_INTERNAL_WINDOW(parent));

  GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  GtkWidget *header = adw_header_bar_new();
  GtkWidget *header_label = gtk_label_new(title ? title : "");
  gtk_widget_add_css_class(header_label, "x3d-accent");
  adw_header_bar_set_title_widget(ADW_HEADER_BAR(header), header_label);
  gtk_box_append(GTK_BOX(outer), header);

  GtkWidget *scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                 GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_widget_set_vexpand(scroll, true);
  gtk_widget_set_hexpand(scroll, true);

  GtkWidget *body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
  gtk_widget_set_margin_start(body, 20);
  gtk_widget_set_margin_end(body, 20);
  gtk_widget_set_margin_top(body, 16);
  gtk_widget_set_margin_bottom(body, 18);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), body);
  gtk_box_append(GTK_BOX(outer), scroll);
  adw_window_set_content(ADW_WINDOW(window), outer);

  if (content_out)
    *content_out = (uiWIDGET *)body;
  return (uiWINDOW *)window;
}

void ui_window_present(uiWINDOW *window) {
  if (window)
    gtk_window_present(UI_INTERNAL_WINDOW(window));
}

void ui_window_close(uiWINDOW *window) {
  if (window)
    gtk_window_close(UI_INTERNAL_WINDOW(window));
}

void ui_window_set_resizable(uiWINDOW *window, bool resizable) {
  if (window)
    gtk_window_set_resizable(UI_INTERNAL_WINDOW(window), resizable);
}

void ui_window_set_size(uiWINDOW *window, int width, int height) {
  if (window && width > 0 && height > 0)
    gtk_window_set_default_size(UI_INTERNAL_WINDOW(window), width, height);
}

bool ui_window_get_size(uiWINDOW *window, int *width, int *height) {
  if (!window || !width || !height)
    return false;
  gtk_window_get_default_size(UI_INTERNAL_WINDOW(window), width, height);
  return *width > 0 && *height > 0;
}

void ui_window_set_destroy_with_parent(uiWINDOW *window, bool enabled) {
  if (window)
    gtk_window_set_destroy_with_parent(UI_INTERNAL_WINDOW(window), enabled);
}

uiDIALOG *ui_dialog_choice(uiWINDOW *parent, const char *heading,
                           const char *body,
                           const uiDIALOG_ACTION *actions,
                           size_t action_count,
                           uiDIALOG_CHOICE default_choice,
                           uiDIALOG_CHOICE close_choice,
                           uiDialogCallback callback, void *userdata,
                           uiDestroyCallback destroy) {
  if (!parent || !actions || action_count == 0)
    return NULL;
  for (size_t i = 0; i < action_count; i++) {
    if (!actions[i].id || !actions[i].id[0] ||
        !actions[i].label || !actions[i].label[0])
      return NULL;
  }
  AdwDialog *dialog =
      adw_alert_dialog_new(heading ? heading : "Confirm",
                           body ? body : "Continue with this action?");
  if (!dialog)
    return NULL;

  UiDialogContext *context = g_new0(UiDialogContext, 1);
  context->actions = g_new(uiDIALOG_ACTION, action_count);
  context->choices = g_new(uiDIALOG_CHOICE, action_count);
  context->action_count = action_count;
  context->callback = callback;
  context->userdata = userdata;
  context->destroy = destroy;

  for (size_t i = 0; i < action_count; i++) {
    context->actions[i] = actions[i];
    context->actions[i].id = g_strdup(actions[i].id);
    context->actions[i].label = g_strdup(actions[i].label);
    context->choices[i] = actions[i].choice;
    adw_alert_dialog_add_response(
        ADW_ALERT_DIALOG(dialog), context->actions[i].id,
        context->actions[i].label);
    if (actions[i].suggested)
      adw_alert_dialog_set_response_appearance(
          ADW_ALERT_DIALOG(dialog), context->actions[i].id,
          ADW_RESPONSE_SUGGESTED);
    if (actions[i].destructive)
      adw_alert_dialog_set_response_appearance(
          ADW_ALERT_DIALOG(dialog), context->actions[i].id,
          ADW_RESPONSE_DESTRUCTIVE);
    if (actions[i].choice == default_choice)
      adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(dialog),
                                            context->actions[i].id);
    if (actions[i].choice == close_choice)
      adw_alert_dialog_set_close_response(ADW_ALERT_DIALOG(dialog),
                                          context->actions[i].id);
  }

  g_signal_connect_data(dialog, "response", G_CALLBACK(on_dialog_response),
                        context, ui_dialog_context_free, 0);
  adw_dialog_present(dialog, GTK_WIDGET(UI_INTERNAL_WINDOW(parent)));
  return (uiDIALOG *)dialog;
}

void ui_external_dialog_set(uiExternalDialogCallback callback,
                            void *userdata) {
  external_dialog_callback = callback;
  external_dialog_userdata = userdata;
}

bool ui_external_dialog_run(uiEXTERNAL_DIALOG_KIND kind, uiWINDOW *parent,
                            const char *payload) {
  return external_dialog_callback &&
         external_dialog_callback(kind, parent, payload,
                                  external_dialog_userdata);
}

bool ui_toast_show(uiTOAST *host, const char *message,
                   unsigned timeout_ms) {
  if (!host || !message || !message[0])
    return false;
  AdwToast *toast = adw_toast_new(message);
  if (!toast)
    return false;
  guint timeout_seconds =
      timeout_ms == 0 ? 1 : (guint)(timeout_ms / 1000 +
                                    ((timeout_ms % 1000) != 0));
  if (timeout_seconds == 0)
    timeout_seconds = 1;
  adw_toast_set_timeout(toast, timeout_seconds);
  adw_toast_overlay_add_toast(ADW_TOAST_OVERLAY(host), toast);
  return true;
}