#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../src/frontend/gtk4/api/api_internal.h"
#include "../src/frontend/gtk4/core/detached.h"
#include "../src/frontend/gtk4/core/frame.h"
#include "../src/frontend/gtk4/core/client.h"
#include "../src/frontend/gtk4/core/view.h"
#include "../src/frontend/gtk4/core/widgets.h"
#include "../src/frontend/gtk4/sni/sni_gdbus.h"
#include "../src/frontend/gtk4/sni/sni_popover_gtk.h"
#include "../src/frontend/gtk4/sni/sni_windows_gtk.h"

#include "cards.h"
#include "error.h"
#include "gtk_zenity.h"
#include "sni_core.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int g_fail_calls;
static int g_sni_activate_calls;
static sniMENU_ID g_sni_last_menu_id;
static int g_sni_confirm_allow;
static int g_sni_layout_children;
static int g_sni_about_replied;
static int g_sni_icon_name_ok;
static int g_sni_icon_pixmap_ok;

static void on_icon_name_reply(GObject *src, GAsyncResult *res, gpointer ud) {
  (void)ud;
  GError *err = NULL;
  GVariant *ret =
      g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, &err);
  if (ret) {
    GVariant *val = NULL;
    g_variant_get(ret, "(v)", &val);
    if (val) {
      if (strcmp(g_variant_get_string(val, NULL), "x3d-toggle-cache-symbolic") ==
          0)
        g_sni_icon_name_ok = 1;
      g_variant_unref(val);
    }
    g_variant_unref(ret);
  }
  g_clear_error(&err);
}

static void on_icon_pixmap_reply(GObject *src, GAsyncResult *res, gpointer ud) {
  (void)ud;
  GError *err = NULL;
  GVariant *ret =
      g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, &err);
  if (ret) {
    GVariant *val = NULL;
    g_variant_get(ret, "(v)", &val);
    if (val) {
      if (g_variant_n_children(val) == 0)
        g_sni_icon_pixmap_ok = 1;
      g_variant_unref(val);
    }
    g_variant_unref(ret);
  }
  g_clear_error(&err);
}

static void on_layout_reply(GObject *src, GAsyncResult *res, gpointer ud) {
  (void)ud;
  GError *err = NULL;
  GVariant *ret =
      g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, &err);
  if (ret) {
    guint32 rev = 0;
    GVariant *layout = NULL;
    g_variant_get(ret, "(u@(ia{sv}av))", &rev, &layout);
    if (layout) {
      gint32 root_id = -1;
      GVariant *props = NULL;
      GVariant *children = NULL;
      g_variant_get(layout, "(i@a{sv}@av)", &root_id, &props, &children);
      if (root_id == 0 && children)
        g_sni_layout_children = (int)g_variant_n_children(children);
      if (props)
        g_variant_unref(props);
      if (children)
        g_variant_unref(children);
      g_variant_unref(layout);
    }
    g_variant_unref(ret);
  }
  g_clear_error(&err);
}

static void on_about_reply(GObject *src, GAsyncResult *res, gpointer ud) {
  (void)ud;
  GError *err = NULL;
  GVariant *ret =
      g_dbus_connection_call_finish(G_DBUS_CONNECTION(src), res, &err);
  if (ret) {
    g_sni_about_replied = 1;
    g_variant_unref(ret);
  }
  g_clear_error(&err);
}

static void on_test_sni_activate(int x, int y, void *userdata) {
  (void)x;
  (void)y;
  (void)userdata;
  g_sni_activate_calls++;
}

static void on_test_sni_menu(sniMENU_ID id, void *userdata) {
  (void)userdata;
  g_sni_last_menu_id = id;
}

static bool test_emergency_confirm(void *userdata) {
  (void)userdata;
  return g_sni_confirm_allow != 0;
}

static void pump_glib_ms(unsigned ms) {
  gint64 deadline = g_get_monotonic_time() + (gint64)ms * 1000;
  while (g_get_monotonic_time() < deadline) {
    while (g_main_context_pending(NULL))
      g_main_context_iteration(NULL, FALSE);
    usleep(2000);
  }
}

static int fail_request(void *context, const char *command, char *response,
                        size_t response_size) {
  (void)context;
  (void)command;
  g_fail_calls++;
  if (response && response_size)
    response[0] = '\0';
  return ERR_TIMEOUT;
}

static bool path_exists(const char *path) {
  struct stat info;
  return lstat(path, &info) == 0;
}

static GtkWidget *find_named_widget(GtkWidget *root, const char *name) {
  if (!root || !name)
    return NULL;
  const char *wname = gtk_widget_get_name(root);
  if (wname && strcmp(wname, name) == 0)
    return root;
  for (GtkWidget *child = gtk_widget_get_first_child(root); child != NULL;
       child = gtk_widget_get_next_sibling(child)) {
    GtkWidget *found = find_named_widget(child, name);
    if (found)
      return found;
  }
  return NULL;
}

static void drain_ipc(guiIPC *ipc) {
  for (int attempt = 0; attempt < 2000 && client_busy(ipc); ++attempt) {
    (void)client_pump(ipc);
    usleep(1000);
  }
  assert(!client_busy(ipc));
}

static void page_snapshot_result(const clientJOB_RESULT *result,
                                 void *userdata) {
  int *completed = userdata;
  assert(result != NULL);
  assert(result->kind == CLIENT_JOB_PAGE);
  assert(result->error == ERR_SUCCESS);
  assert(result->page_snapshot != NULL);
  assert(result->page_snapshot->page == CARD_PAGE_CPU);
  ++*completed;
}

int main(int argc, char **argv) {
  gtk_test_init(&argc, &argv, NULL);
  if (g_strcmp0(g_getenv("GDK_BACKEND"), "broadway") == 0)
    (void)g_log_set_always_fatal(G_LOG_LEVEL_CRITICAL);

  char temporary[] = "/tmp/x3d-phase6-XXXXXX";
  assert(mkdtemp(temporary) != NULL);
  assert(setenv("XDG_CONFIG_HOME", temporary, 1) == 0);
  assert(setenv("HOME", temporary, 1) == 0);

  assert(app_types_register());
  appCALLBACKS callbacks = {0};
  gtkAPP *app = app_new("org.x3dtoggle.phase6-test", &callbacks);
  assert(app != NULL);
  GError *error = NULL;
  assert(g_application_register(G_APPLICATION(app), NULL, &error));
  assert(error == NULL);
  assert(theme_init());

  guiIPC *ipc = client_new();
  assert(ipc != NULL);
  client_set_request(ipc, fail_request, NULL);

  cardREGISTRY cards;
  cards_init(&cards);
  assert(cards_count(&cards) == CARD_MAX_BUILTINS);
  char fixture_directory[PATH_MAX];
  char fixture_path[PATH_MAX];
  snprintf(fixture_directory, sizeof(fixture_directory), "%s/x3d-toggle",
           temporary);
  assert(mkdir(fixture_directory, 0700) == 0);
  snprintf(fixture_path, sizeof(fixture_path), "%s/gui.conf",
           fixture_directory);
  FILE *fixture = fopen(fixture_path, "w");
  assert(fixture != NULL);
  assert(fputs("PINNED_ENABLED=1\n"
               "PINNED_MODULES=advanced,cpu\n"
               "PINNED_GEOMETRY=480x360\n",
               fixture) >= 0);
  assert(fclose(fixture) == 0);
  detached_attach_registry(&cards);
  assert(detached_enabled());
  assert(strcmp(detached_primary_page(), "cpu") == 0);

  gtkVIEW *view = view_build(app);
  assert(view != NULL);
  frameSTATE *frame = frame_new(ipc, &cards, view);
  assert(frame != NULL);
  shell_present(view);
  gtk_test_widget_wait_for_draw(GTK_WIDGET(shell_window(view)));

  assert(strcmp(frame_get_current_page(frame), "dashboard") == 0);
  assert(widgets_page_root(CARD_PAGE_DASHBOARD) != NULL);
  assert(widgets_page_root(CARD_PAGE_CPU) != NULL);
  assert(widgets_page_root(CARD_PAGE_GPU) != NULL);
  assert(widgets_page_root(CARD_PAGE_EXTRAS) != NULL);

  /* Verify Thread Settings nests under Service Settings between Advanced
     Configuration and Developer Options, gated behind Advanced Options. */
  GtkWidget *win_widget = GTK_WIDGET(shell_window(view));
  GtkWidget *row_svc = find_named_widget(win_widget, "service_settings");
  GtkWidget *row_adv = find_named_widget(win_widget, "advanced");
  GtkWidget *row_thr = find_named_widget(win_widget, "threads");
  GtkWidget *row_dev = find_named_widget(win_widget, "developer");
  assert(row_svc && row_adv && row_thr && row_dev);
  assert(gtk_widget_get_next_sibling(row_svc) == row_adv);
  assert(gtk_widget_get_next_sibling(row_adv) == row_thr);
  assert(gtk_widget_get_next_sibling(row_thr) == row_dev);
  assert(gtk_widget_has_css_class(row_thr, "x3d-subnav-row"));
  assert(!gtk_widget_get_visible(row_adv));
  assert(!gtk_widget_get_visible(row_thr));

  client_set_adv_enabled(ipc, true);
  frame_sync_sidebar_gating(frame);
  assert(gtk_widget_get_visible(row_adv));
  assert(gtk_widget_get_visible(row_thr));
  frame_request_navigate(frame, "threads", true);
  assert(strcmp(frame_get_current_page(frame), "threads") == 0);

  client_set_adv_enabled(ipc, false);
  frame_sync_sidebar_gating(frame);
  assert(!gtk_widget_get_visible(row_adv));
  assert(!gtk_widget_get_visible(row_thr));
  assert(strcmp(frame_get_current_page(frame), "service_settings") == 0);
  frame_request_navigate(frame, "dashboard", true);
  assert(strcmp(frame_get_current_page(frame), "dashboard") == 0);

  frame_poll_now(frame);
  drain_ipc(ipc);
  assert(!client_model_const(ipc)->connected);
  const int before_snapshot = g_fail_calls;
  int page_snapshots = 0;
  assert(client_queue_page(ipc, &cards, CARD_PAGE_CPU,
                           page_snapshot_result, &page_snapshots));
  drain_ipc(ipc);
  assert(page_snapshots == 1);
  assert(g_fail_calls == before_snapshot);

  frame_request_navigate(frame, "cpu", true);
  assert(strcmp(frame_get_current_page(frame), "cpu") == 0);
  assert(frame_handle_shell_action(frame, SHELL_ACTION_DEFAULT));
  assert(widgets_page_has_dirty(CARD_PAGE_CPU));
  assert(frame_handle_shell_action(frame, SHELL_ACTION_APPLY));
  drain_ipc(ipc);
  const int failed_mutations = g_fail_calls;
  assert(widgets_page_has_dirty(CARD_PAGE_CPU));
  drain_ipc(ipc);
  assert(g_fail_calls == failed_mutations);
  assert(frame_handle_shell_action(frame, SHELL_ACTION_CANCEL));
  assert(!widgets_page_has_dirty(CARD_PAGE_CPU));
  assert(!frame_handle_close(frame));

  char blocked_autostart[PATH_MAX];
  snprintf(blocked_autostart, sizeof(blocked_autostart), "%s/autostart",
           temporary);
  int blocked = open(blocked_autostart,
                     O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  assert(blocked >= 0);
  assert(close(blocked) == 0);
  assert(!detached_set_enabled(view, ipc, false));
  assert(detached_enabled());
  assert(unlink(blocked_autostart) == 0);

  assert(detached_set_enabled(view, ipc, true));
  assert(detached_enabled());
  char config_path[PATH_MAX];
  char autostart_path[PATH_MAX];
  snprintf(config_path, sizeof(config_path), "%s/x3d-toggle/gui.conf",
           temporary);
  snprintf(autostart_path, sizeof(autostart_path),
           "%s/autostart/x3d-toggle-pinned.desktop", temporary);
  assert(path_exists(config_path));
  assert(path_exists(autostart_path));
  assert(detached_set_enabled(view, ipc, false));
  assert(!detached_enabled());
  assert(!path_exists(autostart_path));

  assert(client_get_card_reposition(ipc));
  client_set_card_reposition(ipc, false);
  assert(!client_get_card_reposition(ipc));
  widgets_set_card_reposition(false);
  client_set_card_reposition(ipc, true);
  assert(client_get_card_reposition(ipc));
  widgets_set_card_reposition(true);

  char layout_order[256] = {0};
  assert(client_save_card_order("cpu", "c|a,b"));
  assert(client_save_card_order("extras", "|y,x"));
  assert(client_load_card_order("cpu", layout_order, sizeof(layout_order)));
  assert(strcmp(layout_order, "c|a,b") == 0);
  assert(client_load_card_order("extras", layout_order, sizeof(layout_order)));
  assert(strcmp(layout_order, "|y,x") == 0);

  char layout_path[PATH_MAX];
  snprintf(layout_path, sizeof(layout_path), "%s/x3d-toggle/card-layout.conf",
           temporary);
  assert(path_exists(layout_path));

  /* Verify GTK4 SNI lifecycle persistence, popover, standalone windows & GDBus */
  frame_set_sni_tray_mode(frame, app, true);
  assert(frame_sni_is_active(frame));
  assert(frame_sni_is_app_held(frame));
  assert(shell_is_visible(view));
  /* Closing main window while SNI is active hides it rather than quitting */
  assert(frame_handle_close(frame) == true);
  assert(!shell_is_visible(view));
  assert(frame_sni_is_active(frame));
  assert(frame_sni_is_app_held(frame));
  pump_glib_ms(30);
  frame_raise_main_window(frame);
  assert(shell_is_visible(view));
  pump_glib_ms(30);

  /* Popover visibility-bound polling, native theme isolation, tab gating, focus guard */
  sniPOPOVER_GTK *pop = frame_sni_popover(frame);
  assert(pop != NULL);
  assert(!sni_popover_gtk_is_polling(pop));
  assert(!sni_popover_gtk_is_advanced_visible(pop));
  assert(!sni_popover_gtk_is_irq_expanded(pop));
  assert(sni_popover_gtk_get_theme_mode(pop) == SNI_THEME_SYSTEM);
  assert(!sni_popover_gtk_has_user_theme_class(pop));

  sni_popover_gtk_set_theme_mode(pop, SNI_THEME_USER);
  assert(sni_popover_gtk_get_theme_mode(pop) == SNI_THEME_USER);
  assert(sni_popover_gtk_has_user_theme_class(pop));
  sni_popover_gtk_set_theme_mode(pop, SNI_THEME_SYSTEM);
  assert(sni_popover_gtk_get_theme_mode(pop) == SNI_THEME_SYSTEM);
  assert(!sni_popover_gtk_has_user_theme_class(pop));

  modelSTATE sni_model;
  memset(&sni_model, 0, sizeof(sni_model));
  sni_model.connected = 1;
  sni_model.advanced_enabled = 1;
  snprintf(sni_model.service, sizeof(sni_model.service), "ACTIVE");
  snprintf(sni_model.vcache, sizeof(sni_model.vcache), "CACHE");
  snprintf(sni_model.boost, sizeof(sni_model.boost), "ENABLED");
  sni_popover_gtk_sync(pop, &sni_model, "EN=1|STEER=CCD0");
  assert(sni_popover_gtk_is_advanced_visible(pop));
  assert(!sni_popover_gtk_is_irq_expanded(pop));

  sni_popover_gtk_show(pop);
  assert(sni_popover_gtk_is_visible(pop));
  assert(sni_popover_gtk_is_polling(pop));

  /* Focus-loss guard: child popup & pin block dismissal */
  sni_popover_gtk_notify_child_popup(pop, true);
  sni_popover_gtk_try_dismiss(pop);
  assert(sni_popover_gtk_is_visible(pop));
  sni_popover_gtk_notify_child_popup(pop, false);

  sni_popover_gtk_set_pinned(pop, true);
  sni_popover_gtk_try_dismiss(pop);
  assert(sni_popover_gtk_is_visible(pop));
  sni_popover_gtk_set_pinned(pop, false);
  sni_popover_gtk_try_dismiss(pop);
  assert(!sni_popover_gtk_is_visible(pop));
  assert(!sni_popover_gtk_is_polling(pop));

  /* Slider drag emits 0 IPC until release */
  drain_ipc(ipc);
  const int calls_before_drag = g_fail_calls;
  sni_popover_gtk_simulate_slider_drag(pop, SNI_SLIDER_POLLING_INTERVAL, 6,
                                       false);
  pump_glib_ms(20);
  drain_ipc(ipc);
  assert(g_fail_calls == calls_before_drag);
  sni_popover_gtk_simulate_slider_drag(pop, SNI_SLIDER_POLLING_INTERVAL, 6,
                                       true);
  drain_ipc(ipc);
  assert(g_fail_calls == calls_before_drag + 1);

  /* Standalone window single-instance + Emergency Override confirmation gate */
  sniWINDOWS_GTK *swin = frame_sni_windows(frame);
  assert(swin != NULL);
  sni_windows_gtk_open(swin, SNI_MENU_KERNEL_SETTINGS);
  assert(sni_windows_gtk_has_open_target(swin, SNI_MENU_KERNEL_SETTINGS));
  sni_windows_gtk_close_all(swin);
  assert(!sni_windows_gtk_has_open_target(swin, SNI_MENU_KERNEL_SETTINGS));

  drain_ipc(ipc);
  const int calls_before_em = g_fail_calls;
  g_sni_confirm_allow = 0;
  sni_windows_gtk_set_emergency_confirm_hook(swin, test_emergency_confirm, NULL);
  sni_windows_gtk_open(swin, SNI_MENU_EMERGENCY_OVERRIDE);
  drain_ipc(ipc);
  assert(g_fail_calls == calls_before_em);

  g_sni_confirm_allow = 1;
  sni_windows_gtk_open(swin, SNI_MENU_EMERGENCY_OVERRIDE);
  drain_ipc(ipc);
  assert(g_fail_calls == calls_before_em + 1);

  /* Deactivate frame SNI to verify clean teardown + app_release before
     registering the standalone live GDBus test instance on the session bus. */
  frame_set_sni_tray_mode(frame, app, false);
  assert(!frame_sni_is_active(frame));
  assert(!frame_sni_is_app_held(frame));

  /* Live session GDBus SNI + com.canonical.dbusmenu round-trip (under dbus-run-session) */
  {
    GError *bus_err = NULL;
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &bus_err);
    if (bus) {
      g_sni_activate_calls = 0;
      g_sni_last_menu_id = (sniMENU_ID)0;
      sniGDBUS_CALLBACKS gcbs = {
          .on_activate = on_test_sni_activate,
          .on_menu_item = on_test_sni_menu,
          .userdata = NULL,
      };
      sniGDBUS *gdb = sni_gdbus_new(&gcbs);
      assert(gdb != NULL);
      assert(sni_gdbus_start_on_connection(gdb, bus));
      assert(sni_gdbus_is_registered(gdb));
      sniSTATE gstate;
      sni_state_init(&gstate);
      sni_state_update(&gstate, &sni_model, "EN=1|STEER=CCD0");
      sni_gdbus_update(gdb, &gstate);
      const char *uniq = sni_gdbus_unique_name(gdb);
      assert(uniq && uniq[0]);

      /* Call com.canonical.dbusmenu GetLayout & AboutToShow & Event on a peer connection */
      GDBusConnection *client_bus = g_dbus_connection_new_for_address_sync(
          g_getenv("DBUS_SESSION_BUS_ADDRESS"),
          G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
              G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
          NULL, NULL, &bus_err);
      if (client_bus) {
        g_sni_layout_children = 0;
        g_sni_about_replied = 0;
        g_sni_icon_name_ok = 0;
        g_sni_icon_pixmap_ok = 0;
        /* Verify symbolic IconName and empty IconPixmap over live GDBus */
        g_dbus_connection_call(
            client_bus, uniq, "/StatusNotifierItem",
            "org.freedesktop.DBus.Properties", "Get",
            g_variant_new("(ss)", "org.kde.StatusNotifierItem", "IconName"),
            NULL, G_DBUS_CALL_FLAGS_NONE, 2000, NULL, on_icon_name_reply, NULL);
        g_dbus_connection_call(
            client_bus, uniq, "/StatusNotifierItem",
            "org.freedesktop.DBus.Properties", "Get",
            g_variant_new("(ss)", "org.kde.StatusNotifierItem", "IconPixmap"),
            NULL, G_DBUS_CALL_FLAGS_NONE, 2000, NULL, on_icon_pixmap_reply,
            NULL);
        GVariantBuilder empty_props;
        g_variant_builder_init(&empty_props, G_VARIANT_TYPE("as"));
        g_dbus_connection_call(
            client_bus, uniq, "/MenuBar", "com.canonical.dbusmenu", "GetLayout",
            g_variant_new("(ii@as)", 0, -1, g_variant_builder_end(&empty_props)),
            NULL, G_DBUS_CALL_FLAGS_NONE, 2000, NULL, on_layout_reply, NULL);
        g_dbus_connection_call(
            client_bus, uniq, "/MenuBar", "com.canonical.dbusmenu",
            "AboutToShow", g_variant_new("(i)", 0), NULL,
            G_DBUS_CALL_FLAGS_NONE, 2000, NULL, on_about_reply, NULL);
        g_dbus_connection_call(
            client_bus, uniq, "/StatusNotifierItem",
            "org.kde.StatusNotifierItem", "Activate",
            g_variant_new("(ii)", 10, 20), NULL, G_DBUS_CALL_FLAGS_NONE, 2000,
            NULL, NULL, NULL);
        g_dbus_connection_call(
            client_bus, uniq, "/MenuBar", "com.canonical.dbusmenu", "Event",
            g_variant_new("(isvu)", (gint32)SNI_MENU_CPU_DASHBOARD, "clicked",
                          g_variant_new_string(""), (guint32)0),
            NULL, G_DBUS_CALL_FLAGS_NONE, 2000, NULL, NULL, NULL);
        pump_glib_ms(150);
        assert(g_sni_layout_children == 13);
        assert(g_sni_about_replied == 1);
        assert(g_sni_icon_name_ok == 1);
        assert(g_sni_icon_pixmap_ok == 1);
        assert(g_sni_activate_calls >= 1);
        assert(g_sni_last_menu_id == SNI_MENU_CPU_DASHBOARD);
        g_object_unref(client_bus);
      } else {
        g_clear_error(&bus_err);
      }
      sni_gdbus_free(gdb);
      g_object_unref(bus);
    } else {
      g_clear_error(&bus_err);
    }
  }

  /* Verify Zenity X3D/2 IPC reply unwrapping, case-insensitive mode mapping,
     and native GTK4 dialog execution with timeout. */
  {
    char parsed[512];
    assert(gtk_zenity_parse_ipc_reply(
               "OK SERVICE=ACTIVE|EBPF=HEALTHY|VCACHE=FREQUENCY|BOOST=ENABLED\n",
               parsed, sizeof(parsed)) == 0);
    assert(strncmp(parsed, "SERVICE=ACTIVE|", 15) == 0);
    assert(gtk_zenity_parse_ipc_reply("OK 1\n", parsed, sizeof(parsed)) == 0);
    assert(strcmp(parsed, "1") == 0);
    assert(gtk_zenity_parse_ipc_reply("OK line1\\nline2\\\\end\r\n", parsed,
                                      sizeof(parsed)) == 0);
    assert(strcmp(parsed, "line1\nline2\\end") == 0);
    assert(gtk_zenity_parse_ipc_reply("OK\n", parsed, sizeof(parsed)) == 0);
    assert(strcmp(parsed, "OK") == 0);
    assert(gtk_zenity_parse_ipc_reply("ERR -13\n", parsed, sizeof(parsed)) !=
           0);
    assert(gtk_zenity_parse_ipc_reply("ERR\n", parsed, sizeof(parsed)) != 0);
    assert(gtk_zenity_parse_ipc_reply("ERR_VERSION 2\n", parsed,
                                      sizeof(parsed)) != 0);
    assert(gtk_zenity_parse_ipc_reply("POLKIT_DENIED\n", parsed,
                                      sizeof(parsed)) != 0);
    assert(gtk_zenity_parse_ipc_reply("", parsed, sizeof(parsed)) != 0);

    assert(strcmp(gtk_zenity_friendly_mode("FREQUENCY"),
                  "Cheetah (Frequency)") == 0);
    assert(strcmp(gtk_zenity_friendly_mode("CACHE"), "Rabbit (Cache)") == 0);
    assert(strcmp(gtk_zenity_friendly_mode("DUAL"), "Bear (Dual)") == 0);
    assert(strcmp(gtk_zenity_friendly_mode("AUTO"), "Elk (Auto)") == 0);
    assert(strcmp(gtk_zenity_friendly_mode("DEFAULT"), "Moose (Default)") == 0);

    assert(strcmp(gtk_zenity_mode_tag("FREQUENCY"), "mode:frequency") == 0);
    assert(strcmp(gtk_zenity_mode_tag("CACHE"), "mode:cache") == 0);
    assert(strcmp(gtk_zenity_mode_tag("DUAL"), "mode:dual") == 0);
    assert(strcmp(gtk_zenity_mode_tag("ACTIVE"), "mode:auto") == 0);
    assert(strcmp(gtk_zenity_mode_tag("default"), "mode:default") == 0);
    assert(gtk_zenity_mode_tag("N/A") == NULL);

    gtkZenityRequest req = {.operation = GTK_ZENITY_MESSAGE,
                            .title = "X3D Toggle",
                            .payload = "Native Zenity smoke check",
                            .timeout_ms = 120};
    assert(gtk_zenity_run(&req) == GTK_ZENITY_RESULT_TIMEOUT);
  }

  detached_shutdown();
  frame_free(frame);
  view_free(view);
  cards_shutdown(&cards);
  client_free(ipc);
  theme_shutdown();
  app_unref(app);

  (void)unlink(config_path);
  (void)unlink(layout_path);
  char config_directory[PATH_MAX];
  char autostart_directory[PATH_MAX];
  snprintf(config_directory, sizeof(config_directory), "%s/x3d-toggle",
           temporary);
  snprintf(autostart_directory, sizeof(autostart_directory), "%s/autostart",
           temporary);
  (void)rmdir(config_directory);
  (void)rmdir(autostart_directory);
  (void)rmdir(temporary);
  puts("phase6-frontend-ok");
  return 0;
}
