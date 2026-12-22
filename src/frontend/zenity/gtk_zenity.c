#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "gtk_zenity.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#ifdef X3D_ZENITY_NATIVE_GTK4
#include <adwaita.h>
#include <gtk/gtk.h>
#endif

#ifndef X3D_ZENITY_NATIVE_GTK4
extern char **environ;
#define GTK_ZENITY_EXECUTABLE "/usr/bin/zenity"
#define GTK_ZENITY_POLL_NS 20000000L
#define GTK_ZENITY_TERM_GRACE_MS 250U
#define GTK_ZENITY_KILL_GRACE_MS 500U
#endif

#define GTK_ZENITY_IPC_PATH "/run/x3d-toggle/x3d-toggle.ipc"
#define GTK_ZENITY_HERO_ICON "/usr/share/x3d-toggle/hero.png"
#define GTK_ZENITY_FALLBACK_ICON "/usr/share/pixmaps/logo.png"
#define GTK_ZENITY_THEME_ICON_NAME "x3d-toggle-hero"
#define GTK_ZENITY_THEME_ICON_PATH                                             \
  "/usr/share/icons/hicolor/256x256/apps/x3d-toggle-hero.png"
#define GTK_ZENITY_DESKTOP_ID "x3d-toggle-zenity"
#define GTK_ZENITY_PANEL_TIMEOUT_MS 120000U
#define GTK_ZENITY_IPC_TIMEOUT_MS 1500U
#define GTK_ZENITY_OUTPUT_MAX 512U

static const char zenity_default_title[] = "X3D Toggle";

typedef struct {
  const char *tag;
  const char *label;
  int selected;
} zenityListItem;

static int ascii_eq_ci(const char *a, const char *b) {
  if (!a || !b)
    return 0;
  while (*a && *b) {
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
      return 0;
    a++;
    b++;
  }
  return *a == '\0' && *b == '\0';
}

static int ascii_contains_ci(const char *haystack, const char *needle) {
  if (!haystack || !needle || !needle[0])
    return 0;
  size_t nlen = strlen(needle);
  for (const char *p = haystack; *p != '\0'; p++) {
    size_t i = 0;
    while (i < nlen && p[i] != '\0' &&
           tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
      i++;
    }
    if (i == nlen)
      return 1;
  }
  return 0;
}

static int parse_bool_flag(const char *value) {
  if (!value || !value[0])
    return 0;
  return ascii_eq_ci(value, "1") || ascii_eq_ci(value, "true") ||
         ascii_eq_ci(value, "on") || ascii_eq_ci(value, "enabled");
}

static int bounded_length(const char *value, size_t maximum,
                          size_t *length_out) {
  for (size_t length = 0; length <= maximum; length++) {
    if (value[length] == '\0') {
      if (length_out)
        *length_out = length;
      return 1;
    }
  }
  return 0;
}

static int valid_title(const char *title) {
  size_t length = 0;
  if (!title || !bounded_length(title, GTK_ZENITY_TITLE_MAX, &length) ||
      length == 0)
    return 0;

  for (const unsigned char *current = (const unsigned char *)title;
       *current != '\0'; current++) {
    if (*current < 0x20 || *current == 0x7f)
      return 0;
  }
  return 1;
}

static int valid_payload(const char *payload, size_t *length_out) {
  size_t length = 0;
  if (!payload ||
      !bounded_length(payload, GTK_ZENITY_PAYLOAD_MAX, &length) ||
      length == 0)
    return 0;

  for (const unsigned char *current = (const unsigned char *)payload;
       *current != '\0'; current++) {
    if ((*current < 0x20 && *current != '\t' && *current != '\n' &&
         *current != '\r') ||
        *current == 0x7f)
      return 0;
  }
  if (length_out)
    *length_out = length;
  return 1;
}

static const char *request_title(const gtkZenityRequest *request) {
  return request && request->title ? request->title : zenity_default_title;
}

static int valid_request(const gtkZenityRequest *request,
                         size_t *payload_length) {
  if (!request || request->operation < GTK_ZENITY_TERMINAL ||
      request->operation > GTK_ZENITY_MESSAGE ||
      !valid_title(request_title(request)) ||
      !valid_payload(request->payload, payload_length))
    return 0;

  return request->timeout_ms <= GTK_ZENITY_TIMEOUT_MAX_MS;
}

static int monotonic_milliseconds(unsigned long long *milliseconds) {
  struct timespec now;
  if (!milliseconds || clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    return 0;
  *milliseconds =
      (unsigned long long)now.tv_sec * 1000ULL +
      (unsigned long long)now.tv_nsec / 1000000ULL;
  return 1;
}

static int remaining_milliseconds(unsigned long long started,
                                  unsigned timeout_ms,
                                  unsigned *remaining) {
  unsigned long long now = 0;
  if (!monotonic_milliseconds(&now))
    return -1;
  if (now - started >= timeout_ms)
    return 0;
  if (remaining)
    *remaining = timeout_ms - (unsigned)(now - started);
  return 1;
}

int gtk_zenity_parse_ipc_reply(const char *wire, char *payload,
                               size_t payload_size) {
  if (payload && payload_size > 0)
    payload[0] = '\0';
  if (!wire)
    return -1;

  size_t len = strlen(wire);
  while (len > 0 && (wire[len - 1] == '\n' || wire[len - 1] == '\r'))
    len--;
  if (len == 0)
    return -1;

  if (len == 2 && memcmp(wire, "OK", 2) == 0) {
    if (payload && payload_size > 0)
      (void)snprintf(payload, payload_size, "OK");
    return 0;
  }

  if (len >= 3 && memcmp(wire, "OK ", 3) == 0) {
    if (payload && payload_size > 0) {
      const char *src = wire + 3;
      const char *end = wire + len;
      size_t used = 0;
      while (src < end && used + 1 < payload_size) {
        if (*src == '\\' && src + 1 < end) {
          char next = src[1];
          if (next == 'n') {
            payload[used++] = '\n';
            src += 2;
            continue;
          }
          if (next == 'r') {
            payload[used++] = '\r';
            src += 2;
            continue;
          }
          if (next == '\\') {
            payload[used++] = '\\';
            src += 2;
            continue;
          }
        }
        payload[used++] = *src++;
      }
      payload[used] = '\0';
    }
    return 0;
  }

  return -1;
}

const char *gtk_zenity_friendly_mode(const char *raw) {
  if (!raw || !raw[0])
    return "Unknown";
  if (ascii_contains_ci(raw, "dual"))
    return "Bear (Dual)";
  if (ascii_contains_ci(raw, "cache"))
    return "Rabbit (Cache)";
  if (ascii_contains_ci(raw, "frequency"))
    return "Cheetah (Frequency)";
  if (ascii_eq_ci(raw, "auto") || ascii_eq_ci(raw, "active") ||
      ascii_eq_ci(raw, "cppc"))
    return "Elk (Auto)";
  if (ascii_eq_ci(raw, "default"))
    return "Moose (Default)";
  return raw;
}

const char *gtk_zenity_mode_tag(const char *raw) {
  if (!raw || !raw[0])
    return NULL;
  if (ascii_contains_ci(raw, "dual"))
    return "mode:dual";
  if (ascii_contains_ci(raw, "cache"))
    return "mode:cache";
  if (ascii_contains_ci(raw, "frequency"))
    return "mode:frequency";
  if (ascii_eq_ci(raw, "auto") || ascii_eq_ci(raw, "active") ||
      ascii_eq_ci(raw, "cppc"))
    return "mode:auto";
  if (ascii_eq_ci(raw, "default"))
    return "mode:default";
  return NULL;
}

#ifdef X3D_ZENITY_NATIVE_GTK4

static int g_zenity_gtk_ready = 0;
static GdkTexture *g_zenity_hero_texture = NULL;

static const char *zenity_hero_icon_path(void) {
  if (access(GTK_ZENITY_HERO_ICON, R_OK) == 0)
    return GTK_ZENITY_HERO_ICON;
  if (access(GTK_ZENITY_FALLBACK_ICON, R_OK) == 0)
    return GTK_ZENITY_FALLBACK_ICON;
  return NULL;
}

static GdkTexture *zenity_load_hero_texture(void) {
  if (g_zenity_hero_texture)
    return g_zenity_hero_texture;
  const char *path = zenity_hero_icon_path();
  if (!path)
    return NULL;
  GError *err = NULL;
  g_zenity_hero_texture = gdk_texture_new_from_filename(path, &err);
  if (err)
    g_error_free(err);
  return g_zenity_hero_texture;
}

static int zenity_gtk_ensure_init(void) {
  if (g_zenity_gtk_ready)
    return 1;
  g_set_prgname(GTK_ZENITY_DESKTOP_ID);
  g_set_application_name("X3D Toggle");
  if (!gtk_init_check())
    return 0;
  adw_init();
  if (access(GTK_ZENITY_THEME_ICON_PATH, R_OK) == 0)
    gtk_window_set_default_icon_name(GTK_ZENITY_THEME_ICON_NAME);

  static const char css[] =
      ".x3d-zenity-title { font-size: 1.12em; font-weight: 700; }\n"
      ".x3d-zenity-prompt { font-size: 0.96em; opacity: 0.92; }\n"
      ".x3d-zenity-row { padding: 7px 10px; }\n"
      ".x3d-zenity-mono { font-family: monospace; font-size: 0.95em; }\n";
  GtkCssProvider *provider = gtk_css_provider_new();
#if GTK_CHECK_VERSION(4, 12, 0)
  gtk_css_provider_load_from_string(provider, css);
#else
  gtk_css_provider_load_from_data(provider, css, -1);
#endif
  GdkDisplay *display = gdk_display_get_default();
  if (display) {
    gtk_style_context_add_provider_for_display(
        display, GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  }
  g_object_unref(provider);
  g_zenity_gtk_ready = 1;
  return 1;
}

static void on_zenity_window_realize(GtkWidget *widget, gpointer userdata) {
  (void)userdata;
  GtkNative *native = gtk_widget_get_native(widget);
  if (!native)
    return;
  GdkSurface *surface = gtk_native_get_surface(native);
  if (!surface || !GDK_IS_TOPLEVEL(surface))
    return;
  GdkTexture *tex = zenity_load_hero_texture();
  if (!tex)
    return;
  GList *icons = g_list_append(NULL, tex);
  gdk_toplevel_set_icon_list(GDK_TOPLEVEL(surface), icons);
  g_list_free(icons);
}

static GtkWindow *zenity_create_window(const char *title, int width,
                                       int height) {
  GtkWidget *win = gtk_window_new();
  gtk_window_set_title(GTK_WINDOW(win),
                       (title && title[0]) ? title : zenity_default_title);
  if (width > 0 && height > 0)
    gtk_window_set_default_size(GTK_WINDOW(win), width, height);
  else if (width > 0)
    gtk_window_set_default_size(GTK_WINDOW(win), width, -1);
  if (access(GTK_ZENITY_THEME_ICON_PATH, R_OK) == 0)
    gtk_window_set_icon_name(GTK_WINDOW(win), GTK_ZENITY_THEME_ICON_NAME);
  g_signal_connect(win, "realize", G_CALLBACK(on_zenity_window_realize), NULL);
  return GTK_WINDOW(win);
}

static GtkWidget *zenity_build_header(const char *title, int is_error) {
  GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_widget_set_halign(header, GTK_ALIGN_START);
  gtk_widget_set_valign(header, GTK_ALIGN_CENTER);

  GdkTexture *tex = zenity_load_hero_texture();
  if (tex) {
    GtkWidget *pic = gtk_picture_new_for_paintable(GDK_PAINTABLE(tex));
    gtk_picture_set_can_shrink(GTK_PICTURE(pic), TRUE);
    gtk_widget_set_size_request(pic, 42, 29);
    gtk_box_append(GTK_BOX(header), pic);
  } else if (is_error) {
    GtkWidget *img = gtk_image_new_from_icon_name("dialog-error");
    gtk_image_set_pixel_size(GTK_IMAGE(img), 28);
    gtk_box_append(GTK_BOX(header), img);
  }

  GtkWidget *lbl =
      gtk_label_new((title && title[0]) ? title : zenity_default_title);
  gtk_widget_add_css_class(lbl, "x3d-zenity-title");
  gtk_label_set_wrap(GTK_LABEL(lbl), TRUE);
  gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
  gtk_box_append(GTK_BOX(header), lbl);
  return header;
}

typedef struct {
  GMainLoop *loop;
  gtkZenityResult result;
  guint timer_id;
} zenityDialogLoop;

static gboolean on_zenity_close_request(GtkWindow *win, gpointer userdata) {
  (void)win;
  zenityDialogLoop *ctx = (zenityDialogLoop *)userdata;
  if (ctx->result == GTK_ZENITY_RESULT_ERROR)
    ctx->result = GTK_ZENITY_RESULT_CANCEL;
  if (g_main_loop_is_running(ctx->loop))
    g_main_loop_quit(ctx->loop);
  return FALSE;
}

static gboolean on_zenity_key_pressed(GtkEventControllerKey *ctrl, guint keyval,
                                      guint keycode, GdkModifierType state,
                                      gpointer userdata) {
  (void)ctrl;
  (void)keycode;
  (void)state;
  if (keyval == GDK_KEY_Escape) {
    zenityDialogLoop *ctx = (zenityDialogLoop *)userdata;
    ctx->result = GTK_ZENITY_RESULT_CANCEL;
    if (g_main_loop_is_running(ctx->loop))
      g_main_loop_quit(ctx->loop);
    return TRUE;
  }
  return FALSE;
}

static gboolean on_zenity_timeout(gpointer userdata) {
  zenityDialogLoop *ctx = (zenityDialogLoop *)userdata;
  ctx->timer_id = 0;
  ctx->result = GTK_ZENITY_RESULT_TIMEOUT;
  if (g_main_loop_is_running(ctx->loop))
    g_main_loop_quit(ctx->loop);
  return G_SOURCE_REMOVE;
}

static void on_zenity_ok_clicked(GtkButton *btn, gpointer userdata) {
  (void)btn;
  zenityDialogLoop *ctx = (zenityDialogLoop *)userdata;
  ctx->result = GTK_ZENITY_RESULT_OK;
  if (g_main_loop_is_running(ctx->loop))
    g_main_loop_quit(ctx->loop);
}

static void on_zenity_cancel_clicked(GtkButton *btn, gpointer userdata) {
  (void)btn;
  zenityDialogLoop *ctx = (zenityDialogLoop *)userdata;
  ctx->result = GTK_ZENITY_RESULT_CANCEL;
  if (g_main_loop_is_running(ctx->loop))
    g_main_loop_quit(ctx->loop);
}

static void on_zenity_entry_activate(GtkEntry *entry, gpointer userdata) {
  (void)entry;
  zenityDialogLoop *ctx = (zenityDialogLoop *)userdata;
  ctx->result = GTK_ZENITY_RESULT_OK;
  if (g_main_loop_is_running(ctx->loop))
    g_main_loop_quit(ctx->loop);
}

static gtkZenityResult zenity_run_modal_keep(GtkWindow *win,
                                             zenityDialogLoop *ctx,
                                             unsigned timeout_ms) {
  g_signal_connect(win, "close-request", G_CALLBACK(on_zenity_close_request),
                   ctx);
  GtkEventController *keys = gtk_event_controller_key_new();
  g_signal_connect(keys, "key-pressed", G_CALLBACK(on_zenity_key_pressed), ctx);
  gtk_widget_add_controller(GTK_WIDGET(win), keys);

  ctx->timer_id = 0;
  if (timeout_ms > 0)
    ctx->timer_id = g_timeout_add(timeout_ms, on_zenity_timeout, ctx);

  gtk_window_present(win);
  g_main_loop_run(ctx->loop);

  if (ctx->timer_id != 0) {
    g_source_remove(ctx->timer_id);
    ctx->timer_id = 0;
  }
  return ctx->result;
}

static void zenity_finish_modal(GtkWindow *win, zenityDialogLoop *ctx) {
  gtk_window_destroy(win);
  while (g_main_context_pending(NULL))
    g_main_context_iteration(NULL, FALSE);
  g_main_loop_unref(ctx->loop);
}

static gtkZenityResult zenity_run_modal(GtkWindow *win, zenityDialogLoop *ctx,
                                        unsigned timeout_ms) {
  gtkZenityResult res = zenity_run_modal_keep(win, ctx, timeout_ms);
  zenity_finish_modal(win, ctx);
  return res;
}

static void on_zenity_row_selected(GtkListBox *box, GtkListBoxRow *row,
                                   gpointer userdata) {
  (void)box;
  (void)userdata;
  if (!row)
    return;
  GtkWidget *radio =
      (GtkWidget *)g_object_get_data(G_OBJECT(row), "zenity-radio");
  if (radio && !gtk_check_button_get_active(GTK_CHECK_BUTTON(radio)))
    gtk_check_button_set_active(GTK_CHECK_BUTTON(radio), TRUE);
}

static void on_zenity_row_activated(GtkListBox *box, GtkListBoxRow *row,
                                    gpointer userdata) {
  (void)box;
  if (!row)
    return;
  GtkWidget *radio =
      (GtkWidget *)g_object_get_data(G_OBJECT(row), "zenity-radio");
  if (radio)
    gtk_check_button_set_active(GTK_CHECK_BUTTON(radio), TRUE);
  zenityDialogLoop *ctx = (zenityDialogLoop *)userdata;
  ctx->result = GTK_ZENITY_RESULT_OK;
  if (g_main_loop_is_running(ctx->loop))
    g_main_loop_quit(ctx->loop);
}

static void on_zenity_radio_toggled(GtkCheckButton *btn, gpointer userdata) {
  if (!gtk_check_button_get_active(btn))
    return;
  GtkListBoxRow *row = (GtkListBoxRow *)userdata;
  GtkWidget *parent = gtk_widget_get_parent(GTK_WIDGET(row));
  if (parent && GTK_IS_LIST_BOX(parent))
    gtk_list_box_select_row(GTK_LIST_BOX(parent), row);
}

static gtkZenityResult zenity_dialog_radiolist(const char *title,
                                               const char *prompt,
                                               const zenityListItem *items,
                                               size_t item_count, int width,
                                               int height, unsigned timeout_ms,
                                               char *out, size_t out_size) {
  if (out && out_size > 0)
    out[0] = '\0';
  if (!zenity_gtk_ensure_init())
    return GTK_ZENITY_RESULT_UNAVAILABLE;

  GtkWindow *win = zenity_create_window(title, width, height);
  GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  gtk_widget_set_margin_top(root, 18);
  gtk_widget_set_margin_bottom(root, 16);
  gtk_widget_set_margin_start(root, 18);
  gtk_widget_set_margin_end(root, 18);
  gtk_window_set_child(win, root);

  gtk_box_append(GTK_BOX(root), zenity_build_header(title, 0));

  if (prompt && prompt[0]) {
    GtkWidget *prompt_lbl = gtk_label_new(prompt);
    gtk_widget_add_css_class(prompt_lbl, "x3d-zenity-prompt");
    gtk_label_set_wrap(GTK_LABEL(prompt_lbl), TRUE);
    gtk_label_set_xalign(GTK_LABEL(prompt_lbl), 0.0f);
    gtk_box_append(GTK_BOX(root), prompt_lbl);
  }

  GtkWidget *scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                 GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_widget_set_vexpand(scroll, TRUE);
  gtk_widget_set_hexpand(scroll, TRUE);

  GtkWidget *list = gtk_list_box_new();
  gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_SINGLE);
  gtk_list_box_set_activate_on_single_click(GTK_LIST_BOX(list), FALSE);
  gtk_widget_add_css_class(list, "boxed-list");
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
  gtk_box_append(GTK_BOX(root), scroll);

  zenityDialogLoop ctx = {.loop = g_main_loop_new(NULL, FALSE),
                          .result = GTK_ZENITY_RESULT_CANCEL};

  GtkCheckButton *group_first = NULL;
  GtkWidget *radios[32];
  GtkListBoxRow *initial_row = NULL;
  size_t count = item_count < 32U ? item_count : 32U;
  for (size_t i = 0; i < count; i++) {
    GtkWidget *row_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_add_css_class(row_box, "x3d-zenity-row");

    GtkWidget *radio = gtk_check_button_new_with_label(items[i].label);
    gtk_widget_set_hexpand(radio, TRUE);
    if (!group_first)
      group_first = GTK_CHECK_BUTTON(radio);
    else
      gtk_check_button_set_group(GTK_CHECK_BUTTON(radio), group_first);
    radios[i] = radio;

    gtk_box_append(GTK_BOX(row_box), radio);
    GtkWidget *row = gtk_list_box_row_new();
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), row_box);
    g_object_set_data(G_OBJECT(row), "zenity-radio", radio);
    g_signal_connect(radio, "toggled", G_CALLBACK(on_zenity_radio_toggled),
                     row);
    gtk_list_box_append(GTK_LIST_BOX(list), row);

    if (items[i].selected) {
      gtk_check_button_set_active(GTK_CHECK_BUTTON(radio), TRUE);
      initial_row = GTK_LIST_BOX_ROW(row);
    }
  }
  if (initial_row)
    gtk_list_box_select_row(GTK_LIST_BOX(list), initial_row);

  g_signal_connect(list, "row-selected", G_CALLBACK(on_zenity_row_selected),
                   NULL);
  g_signal_connect(list, "row-activated", G_CALLBACK(on_zenity_row_activated),
                   &ctx);

  GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_widget_set_halign(actions, GTK_ALIGN_END);
  gtk_box_set_homogeneous(GTK_BOX(actions), TRUE);

  GtkWidget *cancel_btn = gtk_button_new_with_label("Cancel");
  gtk_widget_set_size_request(cancel_btn, 110, -1);
  g_signal_connect(cancel_btn, "clicked", G_CALLBACK(on_zenity_cancel_clicked),
                   &ctx);

  GtkWidget *ok_btn = gtk_button_new_with_label("OK");
  gtk_widget_set_size_request(ok_btn, 110, -1);
  gtk_widget_add_css_class(ok_btn, "suggested-action");
  g_signal_connect(ok_btn, "clicked", G_CALLBACK(on_zenity_ok_clicked), &ctx);

  gtk_box_append(GTK_BOX(actions), cancel_btn);
  gtk_box_append(GTK_BOX(actions), ok_btn);
  gtk_box_append(GTK_BOX(root), actions);
  gtk_window_set_default_widget(win, ok_btn);

  gtkZenityResult result = zenity_run_modal_keep(win, &ctx, timeout_ms);
  if (result == GTK_ZENITY_RESULT_OK && out && out_size > 0) {
    for (size_t i = 0; i < count; i++) {
      if (gtk_check_button_get_active(GTK_CHECK_BUTTON(radios[i]))) {
        (void)snprintf(out, out_size, "%s", items[i].tag);
        break;
      }
    }
  }
  zenity_finish_modal(win, &ctx);
  return result;
}

static gtkZenityResult zenity_dialog_message(const char *title,
                                             const char *text, int is_error,
                                             unsigned timeout_ms) {
  if (!zenity_gtk_ensure_init())
    return GTK_ZENITY_RESULT_UNAVAILABLE;

  GtkWindow *win = zenity_create_window(title, 480, 0);
  GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
  gtk_widget_set_margin_top(root, 18);
  gtk_widget_set_margin_bottom(root, 16);
  gtk_widget_set_margin_start(root, 18);
  gtk_widget_set_margin_end(root, 18);
  gtk_window_set_child(win, root);

  gtk_box_append(GTK_BOX(root), zenity_build_header(title, is_error));

  GtkWidget *body = gtk_label_new(text ? text : "");
  gtk_label_set_wrap(GTK_LABEL(body), TRUE);
  gtk_label_set_selectable(GTK_LABEL(body), TRUE);
  gtk_label_set_xalign(GTK_LABEL(body), 0.0f);
  gtk_box_append(GTK_BOX(root), body);

  zenityDialogLoop ctx = {.loop = g_main_loop_new(NULL, FALSE),
                          .result = GTK_ZENITY_RESULT_CANCEL};

  GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_widget_set_halign(actions, GTK_ALIGN_END);
  GtkWidget *ok_btn = gtk_button_new_with_label("OK");
  gtk_widget_set_size_request(ok_btn, 104, -1);
  gtk_widget_add_css_class(ok_btn,
                           is_error ? "destructive-action" : "suggested-action");
  g_signal_connect(ok_btn, "clicked", G_CALLBACK(on_zenity_ok_clicked), &ctx);
  gtk_box_append(GTK_BOX(actions), ok_btn);
  gtk_box_append(GTK_BOX(root), actions);
  gtk_window_set_default_widget(win, ok_btn);

  return zenity_run_modal(win, &ctx, timeout_ms);
}

static gtkZenityResult zenity_dialog_confirm(const char *title,
                                             const char *text,
                                             int default_cancel,
                                             unsigned timeout_ms) {
  if (!zenity_gtk_ensure_init())
    return GTK_ZENITY_RESULT_UNAVAILABLE;

  GtkWindow *win = zenity_create_window(title, 480, 0);
  GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
  gtk_widget_set_margin_top(root, 18);
  gtk_widget_set_margin_bottom(root, 16);
  gtk_widget_set_margin_start(root, 18);
  gtk_widget_set_margin_end(root, 18);
  gtk_window_set_child(win, root);

  gtk_box_append(GTK_BOX(root), zenity_build_header(title, 0));

  GtkWidget *body = gtk_label_new(text ? text : "");
  gtk_label_set_wrap(GTK_LABEL(body), TRUE);
  gtk_label_set_xalign(GTK_LABEL(body), 0.0f);
  gtk_box_append(GTK_BOX(root), body);

  zenityDialogLoop ctx = {.loop = g_main_loop_new(NULL, FALSE),
                          .result = GTK_ZENITY_RESULT_CANCEL};

  GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_widget_set_halign(actions, GTK_ALIGN_END);
  gtk_box_set_homogeneous(GTK_BOX(actions), TRUE);

  GtkWidget *cancel_btn = gtk_button_new_with_label("Cancel");
  gtk_widget_set_size_request(cancel_btn, 104, -1);
  g_signal_connect(cancel_btn, "clicked", G_CALLBACK(on_zenity_cancel_clicked),
                   &ctx);

  GtkWidget *ok_btn = gtk_button_new_with_label("OK");
  gtk_widget_set_size_request(ok_btn, 104, -1);
  gtk_widget_add_css_class(ok_btn, "suggested-action");
  g_signal_connect(ok_btn, "clicked", G_CALLBACK(on_zenity_ok_clicked), &ctx);

  gtk_box_append(GTK_BOX(actions), cancel_btn);
  gtk_box_append(GTK_BOX(actions), ok_btn);
  gtk_box_append(GTK_BOX(root), actions);
  gtk_window_set_default_widget(win, default_cancel ? cancel_btn : ok_btn);
  if (default_cancel)
    gtk_window_set_focus(win, cancel_btn);

  return zenity_run_modal(win, &ctx, timeout_ms);
}

static gtkZenityResult zenity_dialog_entry(const char *title, const char *text,
                                           const char *def, char *out,
                                           size_t out_size,
                                           unsigned timeout_ms) {
  if (out && out_size > 0)
    out[0] = '\0';
  if (!zenity_gtk_ensure_init())
    return GTK_ZENITY_RESULT_UNAVAILABLE;

  GtkWindow *win = zenity_create_window(title, 440, 0);
  GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  gtk_widget_set_margin_top(root, 18);
  gtk_widget_set_margin_bottom(root, 16);
  gtk_widget_set_margin_start(root, 18);
  gtk_widget_set_margin_end(root, 18);
  gtk_window_set_child(win, root);

  gtk_box_append(GTK_BOX(root), zenity_build_header(title, 0));

  GtkWidget *lbl = gtk_label_new(text ? text : "");
  gtk_label_set_wrap(GTK_LABEL(lbl), TRUE);
  gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
  gtk_box_append(GTK_BOX(root), lbl);

  zenityDialogLoop ctx = {.loop = g_main_loop_new(NULL, FALSE),
                          .result = GTK_ZENITY_RESULT_CANCEL};

  GtkWidget *entry = gtk_entry_new();
  if (def && def[0])
    gtk_editable_set_text(GTK_EDITABLE(entry), def);
  gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
  g_signal_connect(entry, "activate", G_CALLBACK(on_zenity_entry_activate),
                   &ctx);
  gtk_box_append(GTK_BOX(root), entry);

  GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_widget_set_halign(actions, GTK_ALIGN_END);
  gtk_box_set_homogeneous(GTK_BOX(actions), TRUE);

  GtkWidget *cancel_btn = gtk_button_new_with_label("Cancel");
  gtk_widget_set_size_request(cancel_btn, 104, -1);
  g_signal_connect(cancel_btn, "clicked", G_CALLBACK(on_zenity_cancel_clicked),
                   &ctx);

  GtkWidget *ok_btn = gtk_button_new_with_label("OK");
  gtk_widget_set_size_request(ok_btn, 104, -1);
  gtk_widget_add_css_class(ok_btn, "suggested-action");
  g_signal_connect(ok_btn, "clicked", G_CALLBACK(on_zenity_ok_clicked), &ctx);

  gtk_box_append(GTK_BOX(actions), cancel_btn);
  gtk_box_append(GTK_BOX(actions), ok_btn);
  gtk_box_append(GTK_BOX(root), actions);
  gtk_window_set_default_widget(win, ok_btn);
  gtk_window_set_focus(win, entry);

  gtkZenityResult result = zenity_run_modal_keep(win, &ctx, timeout_ms);
  if (result == GTK_ZENITY_RESULT_OK && out && out_size > 0) {
    const char *entered = gtk_editable_get_text(GTK_EDITABLE(entry));
    if (entered) {
      size_t elen = strlen(entered);
      while (elen > 0 && (entered[elen - 1] == '\n' ||
                          entered[elen - 1] == '\r' ||
                          entered[elen - 1] == ' ' ||
                          entered[elen - 1] == '\t')) {
        elen--;
      }
      if (elen >= out_size)
        elen = out_size - 1U;
      memcpy(out, entered, elen);
      out[elen] = '\0';
    }
  }
  zenity_finish_modal(win, &ctx);
  return result;
}

static gtkZenityResult zenity_dialog_text_info(const char *title,
                                               const char *payload,
                                               int monospace_autoscroll,
                                               unsigned timeout_ms) {
  if (!zenity_gtk_ensure_init())
    return GTK_ZENITY_RESULT_UNAVAILABLE;

  GtkWindow *win = zenity_create_window(title, monospace_autoscroll ? 820 : 720,
                                        monospace_autoscroll ? 520 : 480);
  GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
  gtk_widget_set_margin_top(root, 16);
  gtk_widget_set_margin_bottom(root, 14);
  gtk_widget_set_margin_start(root, 16);
  gtk_widget_set_margin_end(root, 16);
  gtk_window_set_child(win, root);

  gtk_box_append(GTK_BOX(root), zenity_build_header(title, 0));

  GtkWidget *scroll = gtk_scrolled_window_new();
  gtk_widget_set_vexpand(scroll, TRUE);
  gtk_widget_set_hexpand(scroll, TRUE);

  GtkWidget *view = gtk_text_view_new();
  gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
  gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(view), FALSE);
  gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
  if (monospace_autoscroll)
    gtk_widget_add_css_class(view, "x3d-zenity-mono");

  GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
  gtk_text_buffer_set_text(buf, payload ? payload : "", -1);
  if (monospace_autoscroll) {
    GtkTextIter end_iter;
    gtk_text_buffer_get_end_iter(buf, &end_iter);
    gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(view), &end_iter, 0.0, FALSE,
                                 0.0, 1.0);
  }
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), view);
  gtk_box_append(GTK_BOX(root), scroll);

  zenityDialogLoop ctx = {.loop = g_main_loop_new(NULL, FALSE),
                          .result = GTK_ZENITY_RESULT_CANCEL};

  GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_widget_set_halign(actions, GTK_ALIGN_END);
  GtkWidget *ok_btn = gtk_button_new_with_label("OK");
  gtk_widget_set_size_request(ok_btn, 104, -1);
  gtk_widget_add_css_class(ok_btn, "suggested-action");
  g_signal_connect(ok_btn, "clicked", G_CALLBACK(on_zenity_ok_clicked), &ctx);
  gtk_box_append(GTK_BOX(actions), ok_btn);
  gtk_box_append(GTK_BOX(root), actions);
  gtk_window_set_default_widget(win, ok_btn);

  return zenity_run_modal(win, &ctx, timeout_ms);
}

gtkZenityResult gtk_zenity_run(const gtkZenityRequest *request) {
  size_t payload_length = 0;
  if (!valid_request(request, &payload_length))
    return GTK_ZENITY_RESULT_INVALID_ARGUMENT;

  const char *title = request_title(request);
  unsigned timeout_ms = request->timeout_ms
                            ? request->timeout_ms
                            : GTK_ZENITY_TIMEOUT_DEFAULT_MS;
  switch (request->operation) {
  case GTK_ZENITY_TERMINAL:
    return zenity_dialog_text_info(title, request->payload, 1, timeout_ms);
  case GTK_ZENITY_TEXT:
    return zenity_dialog_text_info(title, request->payload, 0, timeout_ms);
  case GTK_ZENITY_MESSAGE:
    return zenity_dialog_message(title, request->payload, 0, timeout_ms);
  default:
    return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
  }
}

#else /* !X3D_ZENITY_NATIVE_GTK4 */

static void set_prefixed_argument(char *destination, size_t destination_size,
                                  const char *prefix, const char *value) {
  const size_t prefix_length = strlen(prefix);
  const size_t value_length = strlen(value);
  if (prefix_length + value_length + 1 > destination_size)
    return;
  memcpy(destination, prefix, prefix_length);
  memcpy(destination + prefix_length, value, value_length + 1);
}

static void sleep_poll_interval(void) {
  const struct timespec interval = {.tv_sec = 0, .tv_nsec = GTK_ZENITY_POLL_NS};
  (void)nanosleep(&interval, NULL);
}

static void signal_process_group(pid_t pid, int signal_number) {
  if (kill(-pid, signal_number) < 0)
    (void)kill(pid, signal_number);
}

static int wait_until_reaped(pid_t pid, unsigned timeout_ms) {
  unsigned long long started = 0;
  if (!monotonic_milliseconds(&started))
    return 0;

  for (;;) {
    int status = 0;
    pid_t completed = waitpid(pid, &status, WNOHANG);
    if (completed == pid)
      return 1;
    if (completed < 0 && errno != EINTR)
      return 1;

    unsigned long long now = 0;
    if (!monotonic_milliseconds(&now) || now - started >= timeout_ms)
      return 0;
    sleep_poll_interval();
  }
}

static void terminate_child(pid_t pid) {
  signal_process_group(pid, SIGTERM);
  int reaped = wait_until_reaped(pid, GTK_ZENITY_TERM_GRACE_MS);
  signal_process_group(pid, SIGKILL);
  if (!reaped)
    (void)wait_until_reaped(pid, GTK_ZENITY_KILL_GRACE_MS);
}

static gtkZenityResult result_from_status(int status) {
  if (!WIFEXITED(status))
    return GTK_ZENITY_RESULT_ERROR;

  switch (WEXITSTATUS(status)) {
  case 0:
    return GTK_ZENITY_RESULT_OK;
  case 1:
    return GTK_ZENITY_RESULT_CANCEL;
  case 5:
    return GTK_ZENITY_RESULT_TIMEOUT;
  default:
    return GTK_ZENITY_RESULT_ERROR;
  }
}

static gtkZenityResult wait_for_child(pid_t pid, unsigned long long started,
                                      unsigned timeout_ms) {
  for (;;) {
    int status = 0;
    pid_t completed = waitpid(pid, &status, WNOHANG);
    if (completed == pid)
      return result_from_status(status);
    if (completed < 0 && errno != EINTR)
      return GTK_ZENITY_RESULT_ERROR;

    unsigned remaining = 0;
    int deadline = remaining_milliseconds(started, timeout_ms, &remaining);
    if (deadline <= 0) {
      terminate_child(pid);
      return deadline < 0 ? GTK_ZENITY_RESULT_ERROR
                          : GTK_ZENITY_RESULT_TIMEOUT;
    }
    sleep_poll_interval();
  }
}

static int send_payload(int descriptor, const char *payload, size_t length,
                        unsigned long long started, unsigned timeout_ms) {
  int descriptor_flags = fcntl(descriptor, F_GETFL);
  if (descriptor_flags < 0 ||
      fcntl(descriptor, F_SETFL, descriptor_flags | O_NONBLOCK) < 0)
    return 0;

  size_t sent = 0;
  while (sent < length) {
    ssize_t count = send(descriptor, payload + sent, length - sent,
#ifdef MSG_NOSIGNAL
                         MSG_NOSIGNAL
#else
                         0
#endif
    );
    if (count > 0) {
      sent += (size_t)count;
      continue;
    }
    if (count < 0 && errno == EINTR)
      continue;
    if (count < 0 && (errno == EPIPE || errno == ECONNRESET))
      return 1;
    if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      unsigned remaining = 0;
      int deadline = remaining_milliseconds(started, timeout_ms, &remaining);
      if (deadline <= 0)
        return deadline < 0 ? 0 : -1;
      struct pollfd writable = {
          .fd = descriptor, .events = POLLOUT, .revents = 0};
      int poll_timeout = remaining > 20U ? 20 : (int)remaining;
      int ready = poll(&writable, 1, poll_timeout);
      if (ready < 0 && errno == EINTR)
        continue;
      if (ready < 0)
        return 0;
      continue;
    }
    return 0;
  }
  return 1;
}

static void redirect_child_output(void) {
  int null_descriptor = open("/dev/null", O_RDWR);
  if (null_descriptor < 0)
    return;
  (void)dup2(null_descriptor, STDOUT_FILENO);
  (void)dup2(null_descriptor, STDERR_FILENO);
  if (null_descriptor > STDERR_FILENO)
    (void)close(null_descriptor);
}

static gtkZenityResult run_zenity(char *const argv[], const char *payload,
                                  size_t payload_length, unsigned timeout_ms,
                                  int payload_on_stdin) {
  unsigned long long started = 0;
  if (!monotonic_milliseconds(&started))
    return GTK_ZENITY_RESULT_ERROR;

  int descriptors[2] = {-1, -1};
  if (payload_on_stdin && socketpair(AF_UNIX, SOCK_STREAM, 0, descriptors) < 0)
    return GTK_ZENITY_RESULT_ERROR;

  pid_t pid = fork();
  if (pid < 0) {
    if (payload_on_stdin) {
      (void)close(descriptors[0]);
      (void)close(descriptors[1]);
    }
    return GTK_ZENITY_RESULT_ERROR;
  }

  if (pid == 0) {
    (void)setpgid(0, 0);
    if (payload_on_stdin) {
      (void)close(descriptors[0]);
      if (dup2(descriptors[1], STDIN_FILENO) < 0)
        _exit(127);
      if (descriptors[1] > STDERR_FILENO)
        (void)close(descriptors[1]);
    } else {
      int null_descriptor = open("/dev/null", O_RDONLY);
      if (null_descriptor >= 0) {
        (void)dup2(null_descriptor, STDIN_FILENO);
        if (null_descriptor > STDERR_FILENO)
          (void)close(null_descriptor);
      }
    }
    redirect_child_output();
    execve(GTK_ZENITY_EXECUTABLE, argv, environ);
    _exit(127);
  }

  (void)setpgid(pid, pid);
  if (payload_on_stdin) {
    (void)close(descriptors[1]);
    int delivered = send_payload(descriptors[0], payload, payload_length,
                                 started, timeout_ms);
    (void)shutdown(descriptors[0], SHUT_WR);
    (void)close(descriptors[0]);
    if (delivered <= 0) {
      terminate_child(pid);
      return delivered < 0 ? GTK_ZENITY_RESULT_TIMEOUT
                           : GTK_ZENITY_RESULT_ERROR;
    }
  }

  return wait_for_child(pid, started, timeout_ms);
}

static gtkZenityResult run_zenity_capture(char *const argv[],
                                          unsigned timeout_ms, char *out,
                                          size_t out_size) {
  if (out && out_size > 0)
    out[0] = '\0';
  if (access(GTK_ZENITY_EXECUTABLE, X_OK) != 0)
    return GTK_ZENITY_RESULT_UNAVAILABLE;

  unsigned long long started = 0;
  if (!monotonic_milliseconds(&started))
    return GTK_ZENITY_RESULT_ERROR;

  int pipes[2] = {-1, -1};
  if (out && out_size > 1 && pipe(pipes) < 0)
    return GTK_ZENITY_RESULT_ERROR;

  pid_t pid = fork();
  if (pid < 0) {
    if (pipes[0] >= 0) {
      (void)close(pipes[0]);
      (void)close(pipes[1]);
    }
    return GTK_ZENITY_RESULT_ERROR;
  }

  if (pid == 0) {
    (void)setpgid(0, 0);
    int null_in = open("/dev/null", O_RDONLY);
    if (null_in >= 0) {
      (void)dup2(null_in, STDIN_FILENO);
      if (null_in > STDERR_FILENO)
        (void)close(null_in);
    }
    if (pipes[1] >= 0) {
      (void)close(pipes[0]);
      if (dup2(pipes[1], STDOUT_FILENO) < 0)
        _exit(127);
      if (pipes[1] > STDERR_FILENO)
        (void)close(pipes[1]);
      int null_err = open("/dev/null", O_WRONLY);
      if (null_err >= 0) {
        (void)dup2(null_err, STDERR_FILENO);
        if (null_err > STDERR_FILENO)
          (void)close(null_err);
      }
    } else {
      redirect_child_output();
    }
    execve(GTK_ZENITY_EXECUTABLE, argv, environ);
    _exit(127);
  }

  (void)setpgid(pid, pid);
  if (pipes[1] >= 0) {
    (void)close(pipes[1]);
    int flags = fcntl(pipes[0], F_GETFL);
    if (flags >= 0)
      (void)fcntl(pipes[0], F_SETFL, flags | O_NONBLOCK);
  }

  size_t used = 0;
  int status = 0;
  int exited = 0;
  for (;;) {
    if (pipes[0] >= 0) {
      for (;;) {
        char chunk[256];
        ssize_t n = read(pipes[0], chunk, sizeof(chunk));
        if (n > 0) {
          for (ssize_t i = 0; i < n; i++) {
            if (used + 1 < out_size)
              out[used++] = chunk[i];
          }
          continue;
        }
        if (n == 0) {
          (void)close(pipes[0]);
          pipes[0] = -1;
        }
        break;
      }
    }
    if (!exited) {
      pid_t done = waitpid(pid, &status, WNOHANG);
      if (done == pid)
        exited = 1;
      else if (done < 0 && errno != EINTR) {
        if (pipes[0] >= 0)
          (void)close(pipes[0]);
        return GTK_ZENITY_RESULT_ERROR;
      }
    }
    if (exited && pipes[0] < 0)
      break;

    unsigned remaining = 0;
    int deadline = remaining_milliseconds(started, timeout_ms, &remaining);
    if (deadline <= 0) {
      if (pipes[0] >= 0)
        (void)close(pipes[0]);
      terminate_child(pid);
      return deadline < 0 ? GTK_ZENITY_RESULT_ERROR
                          : GTK_ZENITY_RESULT_TIMEOUT;
    }
    sleep_poll_interval();
  }

  if (out && out_size > 0) {
    out[used] = '\0';
    while (used > 0 &&
           (out[used - 1] == '\n' || out[used - 1] == '\r' ||
            out[used - 1] == ' ' || out[used - 1] == '\t')) {
      out[--used] = '\0';
    }
  }
  return result_from_status(status);
}

static const char *zenity_fallback_icon_arg(void) {
  if (access(GTK_ZENITY_HERO_ICON, R_OK) == 0)
    return "--icon=" GTK_ZENITY_HERO_ICON;
  if (access(GTK_ZENITY_FALLBACK_ICON, R_OK) == 0)
    return "--icon=" GTK_ZENITY_FALLBACK_ICON;
  return NULL;
}

static gtkZenityResult zenity_dialog_radiolist(const char *title,
                                               const char *prompt,
                                               const zenityListItem *items,
                                               size_t item_count, int width,
                                               int height, unsigned timeout_ms,
                                               char *out, size_t out_size) {
  char title_arg[sizeof("--title=") + GTK_ZENITY_TITLE_MAX];
  char text_arg[sizeof("--text=") + 512U];
  char width_arg[32];
  char height_arg[32];
  set_prefixed_argument(title_arg, sizeof(title_arg), "--title=", title);
  set_prefixed_argument(text_arg, sizeof(text_arg), "--text=",
                        prompt ? prompt : "");
  (void)snprintf(width_arg, sizeof(width_arg), "--width=%d",
                 width > 0 ? width : 520);
  (void)snprintf(height_arg, sizeof(height_arg), "--height=%d",
                 height > 0 ? height : 340);

  char *argv[128];
  int idx = 0;
  argv[idx++] = (char *)GTK_ZENITY_EXECUTABLE;
  argv[idx++] = (char *)"--list";
  argv[idx++] = (char *)"--radiolist";
  argv[idx++] = title_arg;
  argv[idx++] = text_arg;
  argv[idx++] = (char *)"--hide-column=2";
  argv[idx++] = (char *)"--print-column=2";
  argv[idx++] = width_arg;
  argv[idx++] = height_arg;
  argv[idx++] = (char *)"--column=";
  argv[idx++] = (char *)"--column=Tag";
  argv[idx++] = (char *)"--column=Action";
  for (size_t i = 0; i < item_count && idx + 3 < 127; i++) {
    argv[idx++] = (char *)(items[i].selected ? "TRUE" : "FALSE");
    argv[idx++] = (char *)items[i].tag;
    argv[idx++] = (char *)items[i].label;
  }
  argv[idx] = NULL;
  return run_zenity_capture(argv, timeout_ms, out, out_size);
}

static gtkZenityResult zenity_dialog_message(const char *title,
                                             const char *text, int is_error,
                                             unsigned timeout_ms) {
  char title_arg[sizeof("--title=") + GTK_ZENITY_TITLE_MAX];
  char text_arg[sizeof("--text=") + 1024U];
  set_prefixed_argument(title_arg, sizeof(title_arg), "--title=", title);
  set_prefixed_argument(text_arg, sizeof(text_arg), "--text=", text);
  const char *icon_arg = zenity_fallback_icon_arg();
  char *argv[8];
  int idx = 0;
  argv[idx++] = (char *)GTK_ZENITY_EXECUTABLE;
  argv[idx++] = (char *)(is_error ? "--error" : "--info");
  argv[idx++] = title_arg;
  argv[idx++] = text_arg;
  argv[idx++] = (char *)"--no-markup";
  argv[idx++] = (char *)"--width=480";
  if (icon_arg)
    argv[idx++] = (char *)icon_arg;
  argv[idx] = NULL;
  return run_zenity_capture(argv, timeout_ms, NULL, 0);
}

static gtkZenityResult zenity_dialog_confirm(const char *title,
                                             const char *text,
                                             int default_cancel,
                                             unsigned timeout_ms) {
  char title_arg[sizeof("--title=") + GTK_ZENITY_TITLE_MAX];
  char text_arg[sizeof("--text=") + 1024U];
  set_prefixed_argument(title_arg, sizeof(title_arg), "--title=", title);
  set_prefixed_argument(text_arg, sizeof(text_arg), "--text=", text);
  const char *icon_arg = zenity_fallback_icon_arg();
  char *argv[9];
  int idx = 0;
  argv[idx++] = (char *)GTK_ZENITY_EXECUTABLE;
  argv[idx++] = (char *)"--question";
  argv[idx++] = title_arg;
  argv[idx++] = text_arg;
  argv[idx++] = (char *)"--no-markup";
  argv[idx++] = (char *)"--width=480";
  if (icon_arg)
    argv[idx++] = (char *)icon_arg;
  if (default_cancel)
    argv[idx++] = (char *)"--default-cancel";
  argv[idx] = NULL;
  return run_zenity_capture(argv, timeout_ms, NULL, 0);
}

static gtkZenityResult zenity_dialog_entry(const char *title, const char *text,
                                           const char *def, char *out,
                                           size_t out_size,
                                           unsigned timeout_ms) {
  char title_arg[sizeof("--title=") + GTK_ZENITY_TITLE_MAX];
  char text_arg[sizeof("--text=") + 256U];
  char def_arg[sizeof("--entry-text=") + 64U];
  set_prefixed_argument(title_arg, sizeof(title_arg), "--title=", title);
  set_prefixed_argument(text_arg, sizeof(text_arg), "--text=", text);
  set_prefixed_argument(def_arg, sizeof(def_arg), "--entry-text=", def);
  char *argv[] = {(char *)GTK_ZENITY_EXECUTABLE,
                  (char *)"--entry",
                  title_arg,
                  text_arg,
                  def_arg,
                  (char *)"--width=420",
                  NULL};
  return run_zenity_capture(argv, timeout_ms, out, out_size);
}

gtkZenityResult gtk_zenity_run(const gtkZenityRequest *request) {
  size_t payload_length = 0;
  if (!valid_request(request, &payload_length))
    return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
  if (access(GTK_ZENITY_EXECUTABLE, X_OK) != 0)
    return GTK_ZENITY_RESULT_UNAVAILABLE;

  char title_argument[sizeof("--title=") - 1U + GTK_ZENITY_TITLE_MAX + 1U];
  char text_argument[sizeof("--text=") - 1U + GTK_ZENITY_PAYLOAD_MAX + 1U];
  const char *title = request_title(request);
  set_prefixed_argument(title_argument, sizeof(title_argument), "--title=",
                        title);
  set_prefixed_argument(text_argument, sizeof(text_argument), "--text=",
                        request->payload);

  const char *icon_arg = zenity_fallback_icon_arg();
  char *argv[] = {(char *)GTK_ZENITY_EXECUTABLE,
                  (char *)"--info",
                  title_argument,
                  text_argument,
                  (char *)"--no-markup",
                  (char *)"--width=560",
                  (char *)icon_arg,
                  NULL};
  int payload_on_stdin = 0;
  switch (request->operation) {
  case GTK_ZENITY_TERMINAL:
    argv[1] = (char *)"--text-info";
    argv[3] = (char *)"--font=Monospace 10";
    argv[4] = (char *)"--auto-scroll";
    argv[5] = (char *)"--width=820";
    argv[6] = (char *)"--height=520";
    payload_on_stdin = 1;
    break;
  case GTK_ZENITY_TEXT:
    argv[1] = (char *)"--text-info";
    argv[3] = (char *)"--width=720";
    argv[4] = (char *)"--height=480";
    argv[5] = NULL;
    payload_on_stdin = 1;
    break;
  case GTK_ZENITY_MESSAGE:
    break;
  default:
    return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
  }

  unsigned timeout_ms = request->timeout_ms
                            ? request->timeout_ms
                            : GTK_ZENITY_TIMEOUT_DEFAULT_MS;
  return run_zenity(argv, request->payload, payload_length, timeout_ms,
                    payload_on_stdin);
}

#endif /* X3D_ZENITY_NATIVE_GTK4 */

const char *gtk_zenity_result_string(gtkZenityResult result) {
  switch (result) {
  case GTK_ZENITY_RESULT_OK:
    return "ok";
  case GTK_ZENITY_RESULT_CANCEL:
    return "cancelled";
  case GTK_ZENITY_RESULT_UNAVAILABLE:
    return "unavailable";
  case GTK_ZENITY_RESULT_TIMEOUT:
    return "timed out";
  case GTK_ZENITY_RESULT_ERROR:
    return "error";
  case GTK_ZENITY_RESULT_INVALID_ARGUMENT:
    return "invalid argument";
  }
  return "unknown result";
}

static void print_usage(FILE *stream) {
  (void)fprintf(
      stream,
      "Usage:\n"
      "  x3d-toggle-zenity                         (Launch interactive Zenity control panel)\n"
      "  x3d-toggle-zenity [--help|--version]\n"
      "  x3d-toggle-zenity [--title TITLE] [--timeout-ms N] "
      "<terminal|text|message> [--payload TEXT | -- TEXT | TEXT]\n");
}

static int zenity_ipc_request(const char *command, char *response,
                              size_t response_size) {
  if (!command || !command[0] || !response || response_size < 2)
    return -1;
  response[0] = '\0';

  int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0)
    return -1;
  int fd_flags = fcntl(fd, F_GETFD);
  if (fd_flags >= 0)
    (void)fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC);

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  if (strlen(GTK_ZENITY_IPC_PATH) >= sizeof(addr.sun_path)) {
    (void)close(fd);
    return -1;
  }
  memcpy(addr.sun_path, GTK_ZENITY_IPC_PATH, strlen(GTK_ZENITY_IPC_PATH) + 1U);

  int fl = fcntl(fd, F_GETFL);
  if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0) {
    (void)close(fd);
    return -1;
  }

  if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
    if (errno != EINPROGRESS && errno != EAGAIN) {
      (void)close(fd);
      return -1;
    }
    struct pollfd pfd = {.fd = fd, .events = POLLOUT, .revents = 0};
    if (poll(&pfd, 1, 750) != 1 || !(pfd.revents & POLLOUT)) {
      (void)close(fd);
      return -1;
    }
    int sock_err = 0;
    socklen_t sock_err_len = sizeof(sock_err);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &sock_err, &sock_err_len) != 0 ||
        sock_err != 0) {
      (void)close(fd);
      return -1;
    }
  }

  char frame[1024];
  int frame_len = snprintf(frame, sizeof(frame), "X3D/2 %s\n", command);
  if (frame_len <= 0 || (size_t)frame_len >= sizeof(frame)) {
    (void)close(fd);
    return -1;
  }

  unsigned long long started = 0;
  if (!monotonic_milliseconds(&started)) {
    (void)close(fd);
    return -1;
  }

  size_t sent = 0;
  while (sent < (size_t)frame_len) {
    unsigned remaining = 0;
    if (remaining_milliseconds(started, GTK_ZENITY_IPC_TIMEOUT_MS, &remaining) <=
        0) {
      (void)close(fd);
      return -1;
    }
    ssize_t n = send(fd, frame + sent, (size_t)frame_len - sent,
#ifdef MSG_NOSIGNAL
                     MSG_NOSIGNAL
#else
                     0
#endif
    );
    if (n > 0) {
      sent += (size_t)n;
      continue;
    }
    if (n < 0 && errno == EINTR)
      continue;
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      struct pollfd pfd = {.fd = fd, .events = POLLOUT, .revents = 0};
      (void)poll(&pfd, 1, remaining > 50U ? 50 : (int)remaining);
      continue;
    }
    (void)close(fd);
    return -1;
  }

  char wire[4096];
  size_t used = 0;
  wire[0] = '\0';
  while (used + 1 < sizeof(wire)) {
    unsigned remaining = 0;
    if (remaining_milliseconds(started, GTK_ZENITY_IPC_TIMEOUT_MS, &remaining) <=
        0) {
      (void)close(fd);
      return -1;
    }
    ssize_t n = read(fd, wire + used, sizeof(wire) - 1 - used);
    if (n > 0) {
      used += (size_t)n;
      wire[used] = '\0';
      if (strchr(wire, '\n') != NULL)
        break;
      continue;
    }
    if (n == 0)
      break;
    if (errno == EINTR)
      continue;
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      struct pollfd pfd = {.fd = fd, .events = POLLIN, .revents = 0};
      (void)poll(&pfd, 1, remaining > 50U ? 50 : (int)remaining);
      continue;
    }
    (void)close(fd);
    return -1;
  }
  (void)close(fd);

  return gtk_zenity_parse_ipc_reply(wire, response, response_size);
}

static int extract_pipe_field(const char *payload, const char *key, char *out,
                              size_t out_size, const char *fallback) {
  if (!out || out_size == 0)
    return 0;
  out[0] = '\0';
  if (payload && key && key[0]) {
    size_t klen = strlen(key);
    const char *p = payload;
    while (*p) {
      const char *sep = strchr(p, '|');
      size_t seg_len = sep ? (size_t)(sep - p) : strlen(p);
      if (seg_len > klen && strncmp(p, key, klen) == 0 && p[klen] == '=') {
        size_t vlen = seg_len - klen - 1U;
        if (vlen >= out_size)
          vlen = out_size - 1U;
        memcpy(out, p + klen + 1U, vlen);
        out[vlen] = '\0';
        return 1;
      }
      if (!sep)
        break;
      p = sep + 1;
    }
  }
  if (fallback) {
    size_t flen = strlen(fallback);
    if (flen >= out_size)
      flen = out_size - 1U;
    memcpy(out, fallback, flen);
    out[flen] = '\0';
  }
  return 0;
}

static void panel_show_msg(const char *title, const char *text, int is_error) {
  (void)zenity_dialog_message(title, text, is_error,
                              GTK_ZENITY_PANEL_TIMEOUT_MS);
}

static int panel_confirm(const char *title, const char *text,
                         int default_cancel) {
  return zenity_dialog_confirm(title, text, default_cancel,
                               GTK_ZENITY_PANEL_TIMEOUT_MS) ==
         GTK_ZENITY_RESULT_OK;
}

static int panel_entry(const char *title, const char *text, const char *def,
                       char *out, size_t out_size) {
  return zenity_dialog_entry(title, text, def, out, out_size,
                             GTK_ZENITY_PANEL_TIMEOUT_MS) ==
         GTK_ZENITY_RESULT_OK;
}

static int parse_bounded_int(const char *text, int min_v, int max_v, int *out) {
  if (!text || !text[0] || !out)
    return 0;
  char *end = NULL;
  errno = 0;
  long val = strtol(text, &end, 10);
  if (errno != 0 || end == text || *end != '\0' || val < min_v || val > max_v)
    return 0;
  *out = (int)val;
  return 1;
}

static void panel_configure_service(void) {
  const char *title = "Configure Service";
  char resp[256];
  int poll_s = 3;
  int load_pct = 50;
  int detect_lvl = 2;
  int debug_on = 0;
  char def_launch[16] = "ux";

  if (zenity_ipc_request("GET_CONFIG POLLING_INTERVAL", resp, sizeof(resp)) ==
      0)
    (void)parse_bounded_int(resp, 1, 10, &poll_s);
  if (zenity_ipc_request("GET_CONFIG LOAD_THRESHOLD", resp, sizeof(resp)) == 0)
    (void)parse_bounded_int(resp, 10, 90, &load_pct);
  if (zenity_ipc_request("GET_CONFIG DETECTION_LEVEL", resp, sizeof(resp)) == 0)
    (void)parse_bounded_int(resp, 1, 2, &detect_lvl);
  if (zenity_ipc_request("GET_CONFIG DEBUG_ENABLE", resp, sizeof(resp)) == 0)
    debug_on = parse_bool_flag(resp);
  if (zenity_ipc_request("GET_CONFIG DEFAULT_LAUNCH", resp, sizeof(resp)) == 0) {
    if (ascii_eq_ci(resp, "gui"))
      (void)snprintf(def_launch, sizeof(def_launch), "gui");
    else if (ascii_eq_ci(resp, "ux"))
      (void)snprintf(def_launch, sizeof(def_launch), "ux");
  }

  char def_buf[32], in_buf[GTK_ZENITY_OUTPUT_MAX];
  (void)snprintf(def_buf, sizeof(def_buf), "%d", poll_s);
  if (!panel_entry(title, "Poll interval (seconds) - 1..10:", def_buf, in_buf,
                   sizeof(in_buf)))
    return;
  if (!parse_bounded_int(in_buf, 1, 10, &poll_s)) {
    panel_show_msg(title, "Invalid polling interval (expected 1..10).", 1);
    return;
  }

  (void)snprintf(def_buf, sizeof(def_buf), "%d", load_pct);
  if (!panel_entry(title, "Compute load threshold (percent) - 10..90:", def_buf,
                   in_buf, sizeof(in_buf)))
    return;
  if (!parse_bounded_int(in_buf, 10, 90, &load_pct)) {
    panel_show_msg(title, "Invalid compute threshold (expected 10..90).", 1);
    return;
  }

  {
    const zenityListItem items[] = {
        {"1", "Strict (1) — Steam/GameMode only", detect_lvl == 1},
        {"2", "Loose (2) — Games + desktop heuristics", detect_lvl != 1},
    };
    if (zenity_dialog_radiolist(title, "Game detection mode:", items,
                                sizeof(items) / sizeof(items[0]), 460, 250,
                                GTK_ZENITY_PANEL_TIMEOUT_MS, in_buf,
                                sizeof(in_buf)) != GTK_ZENITY_RESULT_OK)
      return;
    detect_lvl = (strcmp(in_buf, "1") == 0) ? 1 : 2;
  }

  {
    const zenityListItem items[] = {
        {"0", "Off (default)", debug_on == 0},
        {"1", "Debug (verbose journal)", debug_on != 0},
    };
    if (zenity_dialog_radiolist(title, "Debug logging:", items,
                                sizeof(items) / sizeof(items[0]), 460, 250,
                                GTK_ZENITY_PANEL_TIMEOUT_MS, in_buf,
                                sizeof(in_buf)) != GTK_ZENITY_RESULT_OK)
      return;
    debug_on = (strcmp(in_buf, "1") == 0) ? 1 : 0;
  }

  {
    const zenityListItem items[] = {
        {"ux", "Advanced UX (GTK4 / Qt6)", strcmp(def_launch, "gui") != 0},
        {"gui", "Simple GUI (KDialog / Zenity)",
         strcmp(def_launch, "gui") == 0},
    };
    if (zenity_dialog_radiolist(
            title, "Default interface launched by x3d-toggle:", items,
            sizeof(items) / sizeof(items[0]), 500, 250,
            GTK_ZENITY_PANEL_TIMEOUT_MS, in_buf,
            sizeof(in_buf)) != GTK_ZENITY_RESULT_OK)
      return;
    if (strcmp(in_buf, "gui") == 0)
      (void)snprintf(def_launch, sizeof(def_launch), "gui");
    else
      (void)snprintf(def_launch, sizeof(def_launch), "ux");
  }

  char summary[512];
  (void)snprintf(summary, sizeof(summary),
                 "Poll interval: %ds\n"
                 "Compute threshold: %d%%\n"
                 "Game detection mode: %s\n"
                 "Debug logging: %s\n"
                 "Default CLI interface: %s\n\n"
                 "Apply changes?",
                 poll_s, load_pct,
                 detect_lvl == 1 ? "Strict (1)" : "Loose (2)",
                 debug_on ? "Debug" : "Off",
                 strcmp(def_launch, "gui") == 0
                     ? "Simple GUI (KDialog / Zenity)"
                     : "Advanced UX (GTK4 / Qt6)");
  if (!panel_confirm(title, summary, 0))
    return;

  char cmd[128];
  int failed = 0;
  (void)snprintf(cmd, sizeof(cmd), "SET_CONFIG POLLING_INTERVAL %d", poll_s);
  failed |= zenity_ipc_request(cmd, resp, sizeof(resp)) != 0;
  (void)snprintf(cmd, sizeof(cmd), "SET_CONFIG LOAD_THRESHOLD %d", load_pct);
  failed |= zenity_ipc_request(cmd, resp, sizeof(resp)) != 0;
  (void)snprintf(cmd, sizeof(cmd), "SET_CONFIG DETECTION_LEVEL %d", detect_lvl);
  failed |= zenity_ipc_request(cmd, resp, sizeof(resp)) != 0;
  (void)snprintf(cmd, sizeof(cmd), "SET_CONFIG DEBUG_ENABLE %d", debug_on);
  failed |= zenity_ipc_request(cmd, resp, sizeof(resp)) != 0;
  (void)snprintf(cmd, sizeof(cmd), "SET_CONFIG DEFAULT_LAUNCH %s", def_launch);
  failed |= zenity_ipc_request(cmd, resp, sizeof(resp)) != 0;
  if (!failed)
    failed |= zenity_ipc_request("CONFIG_SYNC", resp, sizeof(resp)) != 0;

  if (!failed) {
    panel_show_msg(title, "Configuration saved and runtime service synced.", 0);
  } else {
    panel_show_msg(title, "Failed to save configuration through runtime IPC.",
                   1);
  }
}

static void panel_dev_menu(void) {
  const char *title = "X3D Toggle - Dev Mode";
  if (!panel_confirm(
          title,
          "Developer Mode exposes diagnostic and observer tools. Proceed?", 1))
    return;

  for (;;) {
    const zenityListItem items[] = {
        {"dev:latency_report", "Show Last Switch Latency", 0},
        {"dev:dry_run", "Run Mode Switch Dry-Run", 0},
        {"dev:exit", "Exit Developer Mode", 1},
    };
    char choice[GTK_ZENITY_OUTPUT_MAX];
    if (zenity_dialog_radiolist(title, "Developer actions:", items,
                                sizeof(items) / sizeof(items[0]), 480, 300,
                                GTK_ZENITY_PANEL_TIMEOUT_MS, choice,
                                sizeof(choice)) != GTK_ZENITY_RESULT_OK ||
        choice[0] == '\0' || strcmp(choice, "dev:exit") == 0) {
      return;
    }

    char resp[512];
    if (strcmp(choice, "dev:latency_report") == 0) {
      if (zenity_ipc_request("GET_SWITCH_LATENCY", resp, sizeof(resp)) == 0) {
        char msg[600];
        (void)snprintf(msg, sizeof(msg), "Switch Latency:\n%s", resp);
        panel_show_msg(title, msg, 0);
      } else {
        panel_show_msg(title, "Failed to query switch latency.", 1);
      }
    } else if (strcmp(choice, "dev:dry_run") == 0) {
      if (zenity_ipc_request("DRY_RUN mode cache", resp, sizeof(resp)) == 0) {
        char msg[600];
        (void)snprintf(msg, sizeof(msg), "Dry-Run (mode cache):\n%s", resp);
        panel_show_msg(title, msg, 0);
      } else {
        panel_show_msg(title, "Failed to execute dry-run.", 1);
      }
    }
  }
}

gtkZenityResult gtk_zenity_panel_run(void) {
  const char *title = "AMD 3D V-Cache Performance Optimizer Control";
#ifndef X3D_ZENITY_NATIVE_GTK4
  if (access(GTK_ZENITY_EXECUTABLE, X_OK) != 0) {
    (void)fprintf(stderr, "x3d-toggle-zenity: %s is not installed\n",
                  GTK_ZENITY_EXECUTABLE);
    return GTK_ZENITY_RESULT_UNAVAILABLE;
  }
#endif

  for (;;) {
    char status_resp[2048];
    char svc[64], vcache[64], cfg_val[64], def_launch[16] = "ux";
    if (zenity_ipc_request("STATUS", status_resp, sizeof(status_resp)) != 0 ||
        !extract_pipe_field(status_resp, "SERVICE", svc, sizeof(svc), NULL)) {
      panel_show_msg("Runtime unavailable",
                     "X3D Toggle is offline; no hardware action was sent.", 1);
      return GTK_ZENITY_RESULT_ERROR;
    }

    (void)extract_pipe_field(status_resp, "VCACHE", vcache, sizeof(vcache),
                             "N/A");
    int debug_on = 0, dev_on = 0;
    if (zenity_ipc_request("GET_CONFIG DEBUG_ENABLE", cfg_val,
                           sizeof(cfg_val)) == 0)
      debug_on = parse_bool_flag(cfg_val);
    if (zenity_ipc_request("GET_CONFIG DEV_ENABLE", cfg_val, sizeof(cfg_val)) ==
        0)
      dev_on = parse_bool_flag(cfg_val);
    if (zenity_ipc_request("GET_CONFIG DEFAULT_LAUNCH", cfg_val,
                           sizeof(cfg_val)) == 0) {
      if (ascii_eq_ci(cfg_val, "gui"))
        (void)snprintf(def_launch, sizeof(def_launch), "gui");
      else if (ascii_eq_ci(cfg_val, "ux"))
        (void)snprintf(def_launch, sizeof(def_launch), "ux");
    }

    char prompt[512];
    (void)snprintf(
        prompt, sizeof(prompt),
        "Hardware: %s | Service: %s | Logging: %s | Default UI: %s\n\nSelect Mode:",
        gtk_zenity_friendly_mode(vcache), svc, debug_on ? "Debug" : "Off",
        strcmp(def_launch, "gui") == 0 ? "Simple GUI" : "Advanced UX");

    const char *active_tag = gtk_zenity_mode_tag(vcache);
    zenityListItem items[10];
    size_t item_count = 0;
    items[item_count++] = (zenityListItem){
        "mode:cache", "Rabbit Mode (Gaming/Low Latency - CCD0)",
        active_tag && strcmp(active_tag, "mode:cache") == 0};
    items[item_count++] = (zenityListItem){
        "mode:frequency", "Cheetah Mode (LLM/Raw Compute - CCD1)",
        active_tag && strcmp(active_tag, "mode:frequency") == 0};
    items[item_count++] = (zenityListItem){
        "mode:dual", "Bear Mode (Dual CCD / Full Throughput)",
        active_tag && strcmp(active_tag, "mode:dual") == 0};
    items[item_count++] = (zenityListItem){
        "mode:auto", "Elk Mode (Default Scheduler/Disable Automation)",
        active_tag && strcmp(active_tag, "mode:auto") == 0};
    items[item_count++] = (zenityListItem){
        "mode:default", "Moose Mode (Restore Default Runtime Profile)",
        active_tag && strcmp(active_tag, "mode:default") == 0};
    items[item_count++] = (zenityListItem){
        "action:restart_service", "Restart/Enable Automation Service", 0};
    items[item_count++] = (zenityListItem){
        "action:configure_service", "Configure Service & Default UI", 0};
    items[item_count++] =
        (zenityListItem){"button:reset", "Restore Hardware Defaults", 0};
    if (dev_on) {
      items[item_count++] = (zenityListItem){
          "action:developer_tools", "Dev Mode - Use at own risk", 0};
    }

    char selection[GTK_ZENITY_OUTPUT_MAX];
    gtkZenityResult res = zenity_dialog_radiolist(
        title, prompt, items, item_count, 620, 490,
        GTK_ZENITY_PANEL_TIMEOUT_MS, selection, sizeof(selection));
    if (res != GTK_ZENITY_RESULT_OK || selection[0] == '\0')
      return res == GTK_ZENITY_RESULT_UNAVAILABLE
                 ? GTK_ZENITY_RESULT_UNAVAILABLE
                 : GTK_ZENITY_RESULT_OK;

    char resp[256];
    if (strcmp(selection, "action:configure_service") == 0) {
      panel_configure_service();
      continue;
    }
    if (strcmp(selection, "action:developer_tools") == 0) {
      panel_dev_menu();
      continue;
    }
    if (strcmp(selection, "action:restart_service") == 0) {
      int ok = zenity_ipc_request("SERVICE_WAKE", resp, sizeof(resp)) == 0;
      panel_show_msg(title,
                     ok ? "Automation Service resumed and active."
                        : "Failed to wake automation service.",
                     !ok);
      return ok ? GTK_ZENITY_RESULT_OK : GTK_ZENITY_RESULT_ERROR;
    }
    if (strcmp(selection, "button:reset") == 0) {
      if (!panel_confirm(title,
                         "Restore hardware defaults through runtime IPC?", 1))
        continue;
      int ok = zenity_ipc_request("RESTORE_DEFAULTS", resp, sizeof(resp)) == 0;
      panel_show_msg(title,
                     ok ? "Hardware defaults restored."
                        : "Failed to restore hardware defaults.",
                     !ok);
      return ok ? GTK_ZENITY_RESULT_OK : GTK_ZENITY_RESULT_ERROR;
    }
    if (strncmp(selection, "mode:", 5) == 0) {
      const char *mode_name = selection + 5;
      if (strcmp(mode_name, "cache") != 0 &&
          strcmp(mode_name, "frequency") != 0 &&
          strcmp(mode_name, "dual") != 0 && strcmp(mode_name, "auto") != 0 &&
          strcmp(mode_name, "default") != 0) {
        panel_show_msg("Invalid selection",
                       "Zenity returned an unsupported selection.", 1);
        return GTK_ZENITY_RESULT_ERROR;
      }
      char cmd[64];
      (void)snprintf(cmd, sizeof(cmd), "SET_MODE %s", mode_name);
      int ok = zenity_ipc_request(cmd, resp, sizeof(resp)) == 0;
      char msg[160];
      if (ok)
        (void)snprintf(msg, sizeof(msg),
                       "Mode switched to: %s\nHardware Mode Engaged.",
                       mode_name);
      else
        (void)snprintf(msg, sizeof(msg), "Failed to switch mode to %s.",
                       mode_name);
      panel_show_msg(title, msg, !ok);
      return ok ? GTK_ZENITY_RESULT_OK : GTK_ZENITY_RESULT_ERROR;
    }

    panel_show_msg("Invalid selection",
                   "Zenity returned an unsupported selection.", 1);
    return GTK_ZENITY_RESULT_ERROR;
  }
}

static int parse_operation(const char *value, gtkZenityOperation *operation) {
  if (strcmp(value, "terminal") == 0 || strcmp(value, "--terminal") == 0) {
    *operation = GTK_ZENITY_TERMINAL;
    return 1;
  }
  if (strcmp(value, "text") == 0 || strcmp(value, "--text") == 0) {
    *operation = GTK_ZENITY_TEXT;
    return 1;
  }
  if (strcmp(value, "message") == 0 || strcmp(value, "--message") == 0) {
    *operation = GTK_ZENITY_MESSAGE;
    return 1;
  }
  return 0;
}

static int parse_timeout(const char *value, unsigned *timeout_out) {
  if (!value || !value[0] || !timeout_out)
    return 0;

  unsigned long long parsed = 0;
  size_t digits = 0;
  for (const unsigned char *current = (const unsigned char *)value;
       *current != '\0'; current++) {
    if (*current < '0' || *current > '9' || ++digits > 6U)
      return 0;
    unsigned digit = (unsigned)(*current - '0');
    if (parsed >
        ((unsigned long long)GTK_ZENITY_TIMEOUT_MAX_MS - digit) / 10ULL)
      return 0;
    parsed = parsed * 10ULL + digit;
  }
  *timeout_out = (unsigned)parsed;
  return 1;
}

int gtk_zenity_main(int argc, char **argv) {
  if (!argv || argc <= 0) {
    print_usage(stderr);
    return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
  }
  if (argc == 1 || (argc == 2 && strcmp(argv[1], "--panel") == 0)) {
    return (int)gtk_zenity_panel_run();
  }
  if (argc == 2 && strcmp(argv[1], "--version") == 0) {
    (void)fprintf(stdout, "2.2.0\n");
    return GTK_ZENITY_RESULT_OK;
  }
  if (argc == 2 &&
      (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
    print_usage(stdout);
    return GTK_ZENITY_RESULT_OK;
  }
  if (argc < 3) {
    print_usage(stderr);
    return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
  }

  gtkZenityRequest request = {.operation = GTK_ZENITY_MESSAGE,
                              .title = NULL,
                              .payload = NULL,
                              .timeout_ms = GTK_ZENITY_TIMEOUT_DEFAULT_MS};
  int operation_seen = 0;
  int title_seen = 0;
  int timeout_seen = 0;
  int payload_seen = 0;

  for (int index = 1; index < argc; index++) {
    const char *argument = argv[index];
    if (!argument) {
      print_usage(stderr);
      return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
    }
    if (strcmp(argument, "--") == 0) {
      if (payload_seen || index + 2 != argc) {
        print_usage(stderr);
        return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
      }
      request.payload = argv[++index];
      payload_seen = 1;
      break;
    }
    if (strcmp(argument, "--title") == 0) {
      if (title_seen || index + 1 >= argc) {
        print_usage(stderr);
        return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
      }
      request.title = argv[++index];
      title_seen = 1;
      continue;
    }
    if (strncmp(argument, "--title=", 8) == 0) {
      if (title_seen) {
        print_usage(stderr);
        return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
      }
      request.title = argument + 8;
      title_seen = 1;
      continue;
    }
    if (strcmp(argument, "--timeout-ms") == 0) {
      if (timeout_seen || index + 1 >= argc ||
          !parse_timeout(argv[++index], &request.timeout_ms)) {
        print_usage(stderr);
        return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
      }
      timeout_seen = 1;
      continue;
    }
    if (strncmp(argument, "--timeout-ms=", 13) == 0) {
      if (timeout_seen ||
          !parse_timeout(argument + 13, &request.timeout_ms)) {
        print_usage(stderr);
        return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
      }
      timeout_seen = 1;
      continue;
    }
    if (strcmp(argument, "--payload") == 0) {
      if (payload_seen || index + 1 >= argc) {
        print_usage(stderr);
        return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
      }
      request.payload = argv[++index];
      payload_seen = 1;
      continue;
    }
    if (strncmp(argument, "--payload=", 10) == 0) {
      if (payload_seen) {
        print_usage(stderr);
        return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
      }
      request.payload = argument + 10;
      payload_seen = 1;
      continue;
    }
    if (!operation_seen && parse_operation(argument, &request.operation)) {
      operation_seen = 1;
      continue;
    }
    if (!payload_seen && argument[0] != '-') {
      request.payload = argument;
      payload_seen = 1;
      continue;
    }

    print_usage(stderr);
    return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
  }

  if (!operation_seen || !payload_seen) {
    print_usage(stderr);
    return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
  }

  gtkZenityResult result = gtk_zenity_run(&request);
  if (result != GTK_ZENITY_RESULT_OK && result != GTK_ZENITY_RESULT_CANCEL)
    (void)fprintf(stderr, "x3d-toggle-zenity: %s\n",
                  gtk_zenity_result_string(result));
  return (int)result;
}
