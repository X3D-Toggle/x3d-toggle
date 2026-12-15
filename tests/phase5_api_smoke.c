#include "api_headers.h"
#include "api_internal.h"
#ifdef GDK_WINDOWING_X11
#include <gdk/x11/gdkx.h>
#endif

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int apply_succeeds = 1;
static int apply_calls = 0;
static int default_calls = 0;
static int cancel_calls = 0;
static int activated_calls = 0;
static int confirmed_calls = 0;
static int dialog_calls = 0;
static int external_calls = 0;

static bool on_apply(uiWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  apply_calls++;
  return apply_succeeds != 0;
}

static void on_default(uiWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  default_calls++;
}

static void on_cancel(uiWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  cancel_calls++;
}

static void on_activated(uiWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  activated_calls++;
}

static void on_confirmed(uiWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  confirmed_calls++;
}

static void on_dialog(uiDIALOG_CHOICE choice, void *userdata) {
  (void)userdata;
  dialog_calls += choice == UI_DIALOG_SAVE ? 1 : 0;
}

static bool timer_once(void *userdata) {
  int *fired = userdata;
  (*fired)++;
  return false;
}

typedef struct {
  uiTIMER *timer;
  int fired;
  int destroyed;
} TimerSelfRemove;

static bool timer_remove_self(void *userdata) {
  TimerSelfRemove *state = userdata;
  state->fired++;
  ui_timer_remove(state->timer);
  return true;
}

static void timer_destroy(void *userdata) {
  TimerSelfRemove *state = userdata;
  state->destroyed++;
}

static bool on_external(uiEXTERNAL_DIALOG_KIND kind, uiWINDOW *parent,
                        const char *payload, void *userdata) {
  (void)parent;
  (void)userdata;
  external_calls +=
      kind == UI_EXTERNAL_DIALOG_TEXT && strcmp(payload, "docs") == 0;
  return true;
}

static void pump_until(int *state, int iterations) {
  GMainContext *context = g_main_context_default();
  for (int i = 0; i < iterations && *state == 0; i++) {
    while (g_main_context_pending(context))
      g_main_context_iteration(context, false);
    g_usleep(1000);
  }
}

int main(int argc, char **argv) {
  gtk_test_init(&argc, &argv, NULL);
  assert(ui_types_register());
  uiAPP_CALLBACKS app_callbacks = {0};
  uiAPP *app = ui_app_new("org.x3d_toggle.facade-test", &app_callbacks);
  assert(app != NULL);
  ui_app_unref(app);

  uiWIDGET *content = NULL;
  uiWINDOW *window =
      ui_window_new(NULL, "Facade Smoke", 420, 320, false, &content);
  assert(window != NULL);
  assert(content != NULL);
  ui_window_set_resizable(window, false);
  ui_window_present(window);
  gtk_test_widget_wait_for_draw(GTK_WIDGET(window));
  GtkBuilder *builder =
      gtk_builder_new_from_resource("/org/x3d-toggle/gui/x3d-toggle.ui");
  assert(builder != NULL);
  assert(gtk_builder_get_object(builder, "main_window") != NULL);
  g_object_unref(builder);

  uiWIDGET *current = ui_current_widget_new("Current", true);
  assert(current != NULL);
  ui_widget_append(content, current);
  ui_current_widget_connect_activated(current, on_activated, NULL);
  g_signal_emit_by_name(GTK_WIDGET(current), "activated");
  assert(activated_calls == 1);

  uiWIDGET *staged = ui_staged_widget_new("Staged", false);
  assert(staged != NULL);
  ui_widget_append(content, staged);
  ui_staged_widget_connect_default(staged, on_default, NULL);
  ui_staged_widget_connect_cancel(staged, on_cancel, NULL);
  ui_staged_widget_connect_apply(staged, on_apply, NULL);
  ui_staged_widget_set_dirty(staged, true);
  apply_succeeds = 0;
  assert(!ui_staged_widget_apply(staged));
  assert(ui_staged_widget_get_dirty(staged));
  apply_succeeds = 1;
  assert(ui_staged_widget_apply(staged));
  assert(!ui_staged_widget_get_dirty(staged));
  ui_staged_widget_default(staged);
  assert(default_calls == 1);
  assert(ui_staged_widget_get_dirty(staged));
  ui_staged_widget_cancel(staged);
  assert(cancel_calls == 1);
  assert(!ui_staged_widget_get_dirty(staged));

  ui_staged_widget_set_dirty(staged, true);
  assert(ui_tree_has_staged(content));
  assert(ui_tree_has_dirty(content));
  apply_succeeds = 0;
  assert(!ui_tree_apply_dirty(content));
  assert(ui_tree_has_dirty(content));
  apply_succeeds = 1;
  assert(ui_tree_apply_dirty(content));
  assert(!ui_tree_has_dirty(content));
  ui_tree_default_all(content);
  assert(ui_tree_has_dirty(content));
  ui_tree_cancel_dirty(content);
  assert(!ui_tree_has_dirty(content));

  uiWIDGET *immediate = ui_immediate_widget_new("Immediate");
  uiWIDGET *toggle = ui_toggle_new("Toggle");
  uiWIDGET *items[] = {toggle};
  ui_immediate_widget_set_grid_items(immediate, items, 1);
  ui_widget_append(content, immediate);

  uiSLIDER *slider = ui_slider_new(1, 10, 2, 3, "s");
  assert(slider != NULL);
  ui_staged_widget_set_dirty(staged, false);
  ui_staged_widget_watch_control(staged, ui_slider_widget(slider));
  gtk_editable_set_text(slider->entry, "5");
  assert(ui_staged_widget_get_dirty(staged));
  ui_slider_set_value(slider, 8);
  assert(ui_slider_get_int(slider) == 9);
  assert(apply_calls == 4);

  uiWIDGET *danger = ui_danger_widget_new(
      "Danger", "Description", "Execute", "Confirm", "Proceed");
  assert(danger != NULL);
  ui_danger_widget_connect_confirmed(danger, on_confirmed, NULL);
  g_signal_emit_by_name(GTK_WIDGET(danger), "confirmed");
  assert(confirmed_calls == 1);

  int timer_fired = 0;
  uiTIMER *timer = ui_timer_add(1, false, timer_once, &timer_fired, NULL);
  assert(timer != NULL);
  pump_until(&timer_fired, 100);
  assert(timer_fired == 1);
  int cancelled_timer = 0;
  uiTIMER *timer_cancel =
      ui_timer_add(50, false, timer_once, &cancelled_timer, NULL);
  assert(timer_cancel != NULL);
  ui_timer_remove(timer_cancel);
  for (int i = 0; i < 10; i++)
    g_main_context_iteration(g_main_context_default(), false);
  assert(cancelled_timer == 0);
  TimerSelfRemove self_remove = {0};
  self_remove.timer =
      ui_timer_add(1, true, timer_remove_self, &self_remove, timer_destroy);
  assert(self_remove.timer != NULL);
  pump_until(&self_remove.fired, 100);
  assert(self_remove.fired == 1);
  assert(self_remove.destroyed == 1);

  uiDIALOG_ACTION actions[] = {
      {"cancel", "Cancel", UI_DIALOG_CANCEL, false, false},
      {"save", "Save", UI_DIALOG_SAVE, true, false},
  };
  uiDIALOG *dialog =
      ui_dialog_choice(window, "Save?", "Continue?", actions, 2,
                       UI_DIALOG_SAVE, UI_DIALOG_CANCEL, on_dialog, NULL,
                       NULL);
  assert(dialog != NULL);
  g_signal_emit_by_name(G_OBJECT(dialog), "response", "save");
  assert(dialog_calls == 1);

  ui_external_dialog_set(on_external, NULL);
  assert(ui_external_dialog_run(UI_EXTERNAL_DIALOG_TEXT, window, "docs"));
  assert(external_calls == 1);

  AdwToastOverlay *native_toast = ADW_TOAST_OVERLAY(adw_toast_overlay_new());
  assert(ui_toast_show((uiTOAST *)native_toast, "Facade ready", 1000));
  g_object_ref_sink(native_toast);
  g_object_unref(native_toast);

  char resource[512] = {0};
  assert(ui_resource_exists("/org/x3d-toggle/gui/README.md"));
  assert(ui_resource_read_text("/org/x3d-toggle/gui/README.md", resource,
                               sizeof(resource)));
  assert(resource[0] != '\0');

  uiTHEME_PREFS theme = {
      .theme_index = 0,
      .color_index = 1,
      .font_index = 1,
      .font_size_pt = 11,
      .update_interval_ms = 500,
  };
  assert(ui_theme_init());
  assert(ui_theme_apply(&theme));
  GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(window));
  bool hinted = ui_window_apply_hints(window, true, true);
#ifdef GDK_WINDOWING_X11
  assert(hinted == GDK_IS_X11_SURFACE(surface));
#else
  assert(!hinted);
#endif

  gtk_window_destroy(UI_INTERNAL_WINDOW(window));
  ui_theme_shutdown();
  puts("phase5-api-ok");
  return 0;
}
