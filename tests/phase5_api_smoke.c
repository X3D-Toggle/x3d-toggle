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
static int reordered_calls = 0;
static char last_reordered[128] = {0};

static void on_reordered(const char *page_key, const char *order,
                         void *userdata) {
  (void)userdata;
  assert(page_key != NULL && strcmp(page_key, "smoke") == 0);
  reordered_calls++;
  if (order) {
    snprintf(last_reordered, sizeof(last_reordered), "%s", order);
  }
}

static bool on_apply(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  apply_calls++;
  return apply_succeeds != 0;
}

static void on_default(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  default_calls++;
}

static void on_cancel(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  cancel_calls++;
}

static void on_activated(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  activated_calls++;
}

static void on_confirmed(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  (void)userdata;
  confirmed_calls++;
}

static void on_dialog(dialogCHOICE choice, void *userdata) {
  (void)userdata;
  dialog_calls += choice == DIALOG_SAVE ? 1 : 0;
}

static bool timer_once(void *userdata) {
  int *fired = userdata;
  (*fired)++;
  return false;
}

typedef struct {
  timerSTATE *timer;
  int fired;
  int destroyed;
} TimerSelfRemove;

static bool timer_remove_self(void *userdata) {
  TimerSelfRemove *state = userdata;
  state->fired++;
  timer_remove(state->timer);
  return true;
}

static void timer_destroy(void *userdata) {
  TimerSelfRemove *state = userdata;
  state->destroyed++;
}

static bool on_external(dialogEXTERNAL_KIND kind, gtkWINDOW *parent,
                        const char *payload, void *userdata) {
  (void)parent;
  (void)userdata;
  external_calls +=
      kind == DIALOG_EXTERNAL_TEXT && strcmp(payload, "docs") == 0;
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
  assert(app_types_register());
  appCALLBACKS app_callbacks = {0};
  gtkAPP *app = app_new("org.x3d_toggle.facade-test", &app_callbacks);
  assert(app != NULL);
  app_unref(app);

  gtkWIDGET *content = NULL;
  gtkWINDOW *window =
      window_new(NULL, "Facade Smoke", 420, 320, false, &content);
  assert(window != NULL);
  assert(content != NULL);
  window_set_resizable(window, false);
  window_present(window);
  gtk_test_widget_wait_for_draw(GTK_WIDGET(window));
  GtkBuilder *builder =
      gtk_builder_new_from_resource("/org/x3d-toggle/gui/x3d-toggle.ui");
  assert(builder != NULL);
  assert(gtk_builder_get_object(builder, "main_window") != NULL);
  g_object_unref(builder);

  gtkWIDGET *current = card_current_new("Current", true);
  assert(current != NULL);
  widget_append(content, current);
  card_current_connect_activated(current, on_activated, NULL);
  g_signal_emit_by_name(GTK_WIDGET(current), "activated");
  assert(activated_calls == 1);

  gtkWIDGET *staged = staged_new("Staged", false);
  assert(staged != NULL);
  widget_append(content, staged);
  staged_connect_default(staged, on_default, NULL);
  staged_connect_cancel(staged, on_cancel, NULL);
  staged_connect_apply(staged, on_apply, NULL);
  staged_set_dirty(staged, true);
  apply_succeeds = 0;
  assert(!staged_apply(staged));
  assert(staged_get_dirty(staged));
  apply_succeeds = 1;
  assert(staged_apply(staged));
  assert(!staged_get_dirty(staged));
  staged_default(staged);
  assert(default_calls == 1);
  assert(staged_get_dirty(staged));
  staged_cancel(staged);
  assert(cancel_calls == 1);
  assert(!staged_get_dirty(staged));

  staged_set_dirty(staged, true);
  assert(widget_tree_has_staged(content));
  assert(widget_tree_has_dirty(content));
  apply_succeeds = 0;
  assert(!widget_tree_apply_dirty(content));
  assert(widget_tree_has_dirty(content));
  apply_succeeds = 1;
  assert(widget_tree_apply_dirty(content));
  assert(!widget_tree_has_dirty(content));
  widget_tree_default_all(content);
  assert(widget_tree_has_dirty(content));
  widget_tree_cancel_dirty(content);
  assert(!widget_tree_has_dirty(content));

  gtkWIDGET *immediate = immediate_new("Immediate");
  gtkWIDGET *toggle = control_toggle_new("Toggle");
  gtkWIDGET *items[] = {toggle};
  immediate_set_grid_items(immediate, items, 1);
  widget_append(content, immediate);

  sliderSTATE *slider = control_slider_new(1, 10, 2, 3, "s");
  assert(slider != NULL);
  staged_set_dirty(staged, false);
  staged_watch_control(staged, control_slider_widget(slider));
  gtk_editable_set_text(slider->entry, "5");
  assert(staged_get_dirty(staged));
  control_slider_set_value(slider, 8);
  assert(control_slider_get_int(slider) == 9);
  assert(apply_calls == 4);

  gtkWIDGET *danger = danger_new(
      "Danger", "Description", "Execute", "Confirm", "Proceed");
  assert(danger != NULL);
  danger_connect_confirmed(danger, on_confirmed, NULL);
  g_signal_emit_by_name(GTK_WIDGET(danger), "confirmed");
  assert(confirmed_calls == 1);

  int timer_fired = 0;
  timerSTATE *timer = timer_add(1, false, timer_once, &timer_fired, NULL);
  assert(timer != NULL);
  pump_until(&timer_fired, 100);
  assert(timer_fired == 1);
  int cancelled_timer = 0;
  timerSTATE *timer_cancel =
      timer_add(50, false, timer_once, &cancelled_timer, NULL);
  assert(timer_cancel != NULL);
  timer_remove(timer_cancel);
  for (int i = 0; i < 10; i++)
    g_main_context_iteration(g_main_context_default(), false);
  assert(cancelled_timer == 0);
  TimerSelfRemove self_remove = {0};
  self_remove.timer =
      timer_add(1, true, timer_remove_self, &self_remove, timer_destroy);
  assert(self_remove.timer != NULL);
  pump_until(&self_remove.fired, 100);
  assert(self_remove.fired == 1);
  assert(self_remove.destroyed == 1);

  dialogACTION actions[] = {
      {"cancel", "Cancel", DIALOG_CANCEL, false, false},
      {"save", "Save", DIALOG_SAVE, true, false},
  };
  dialogSTATE *dialog =
      dialog_choice(window, "Save?", "Continue?", actions, 2,
                       DIALOG_SAVE, DIALOG_CANCEL, on_dialog, NULL,
                       NULL);
  assert(dialog != NULL);
  g_signal_emit_by_name(G_OBJECT(dialog), "response", "save");
  assert(dialog_calls == 1);

  dialog_external_set(on_external, NULL);
  assert(dialog_external_run(DIALOG_EXTERNAL_TEXT, window, "docs"));
  assert(external_calls == 1);

  AdwToastOverlay *native_toast = ADW_TOAST_OVERLAY(adw_toast_overlay_new());
  assert(toast_show((toastSTATE *)native_toast, "Facade ready", 1000));
  g_object_ref_sink(native_toast);
  g_object_unref(native_toast);

  char resource[512] = {0};
  assert(resource_exists("/org/x3d-toggle/gui/README.md"));
  assert(!resource_exists("/org/x3d-toggle/gui/LAYOUT.md"));
  assert(resource_read_text("/org/x3d-toggle/gui/README.md", resource,
                               sizeof(resource)));
  assert(resource[0] != '\0');

  gtkWIDGET *card_grid = control_card_grid_new(2);
  gtkWIDGET *c1 = card_current_new("Card 1", false);
  gtkWIDGET *c2 = card_current_new("Card 2", false);
  gtkWIDGET *c3 = card_current_new("Card 3", false);
  control_card_grid_append(card_grid, c1);
  control_card_grid_append(card_grid, c2);
  control_card_grid_append(card_grid, c3);
  control_card_grid_set_columns(card_grid, 3);
  control_card_grid_set_columns(card_grid, 1);
  control_card_grid_set_columns(card_grid, 2);
  control_card_grid_connect_reordered(card_grid, "smoke", on_reordered, NULL);
  char order_buf[128] = {0};
  assert(control_card_grid_get_order(card_grid, order_buf, sizeof(order_buf)));
  assert(strcmp(order_buf, "card-1,card-3|card-2") == 0);
  /* Move card-3 into the empty space of column 1 (uneven columns: 1 vs 2) */
  assert(control_card_grid_move_to_column(card_grid, "card-3", 1));
  assert(reordered_calls == 1);
  assert(strcmp(last_reordered, "card-1|card-2,card-3") == 0);
  assert(control_card_grid_get_order(card_grid, order_buf, sizeof(order_buf)));
  assert(strcmp(order_buf, "card-1|card-2,card-3") == 0);
  /* Move card-1 into column 1 as well, leaving column 0 completely empty */
  assert(control_card_grid_move_to_column(card_grid, "card-1", 1));
  assert(reordered_calls == 2);
  assert(strcmp(last_reordered, "|card-2,card-3,card-1") == 0);
  /* Move card-1 back before card-2 inside column 1 */
  assert(control_card_grid_move(card_grid, "card-1", "card-2"));
  assert(reordered_calls == 3);
  assert(strcmp(last_reordered, "|card-1,card-2,card-3") == 0);
  /* Locking repositioning blocks both relative and empty-column moves */
  control_card_grid_set_reposition(card_grid, false);
  assert(!control_card_grid_move(card_grid, "card-2", "card-3"));
  assert(!control_card_grid_move_to_column(card_grid, "card-2", 0));
  assert(reordered_calls == 3);
  /* Restore pipe-delimited column layout and legacy flat CSV */
  control_card_grid_set_order(card_grid, "card-2|card-3,card-1");
  assert(control_card_grid_get_order(card_grid, order_buf, sizeof(order_buf)));
  assert(strcmp(order_buf, "card-2|card-3,card-1") == 0);
  control_card_grid_set_order(card_grid, "card-2,card-3,card-1");
  assert(control_card_grid_get_order(card_grid, order_buf, sizeof(order_buf)));
  assert(strcmp(order_buf, "card-2,card-1|card-3") == 0);
  gtkWIDGET *col_banner = card_current_new("SERVICE CONFLICTS", false);
  widget_set_css_class(col_banner, "warning-widget");
  widget_set_visible(col_banner, false);
  control_card_grid_set_column_banner(card_grid, 0, col_banner);
  assert(control_card_grid_get_order(card_grid, order_buf, sizeof(order_buf)));
  assert(strcmp(order_buf, "card-2,card-1|card-3") == 0);
  widget_set_visible(col_banner, true);
  assert(control_card_grid_get_order(card_grid, order_buf, sizeof(order_buf)));
  assert(strcmp(order_buf, "card-2,card-1|card-3") == 0);
  control_card_grid_set_reposition(card_grid, true);
  widget_append(content, card_grid);

  gtkWIDGET *act_btn = control_action_button_new("Analyze and Present Report");
  char act_label[64] = {0};
  assert(widget_get_text(act_btn, act_label, sizeof(act_label)));
  assert(strcmp(act_label, "Analyze and Present Report") == 0);
  gtkWIDGET *act_items[] = {act_btn};
  immediate_set_action_bar(immediate, act_items, 1);

  gtkWIDGET *md_view = control_text_view_new("", false);
  control_text_view_set_markdown(
      md_view,
      "# Title\n\n"
      "> [!NOTE]\n"
      "> Use **bold** and `x3d-run` with [Docs](https://example.com).\n\n"
      "- Item *one*\n"
      "```sh\n"
      "echo ok\n"
      "```\n");
  char rendered[512] = {0};
  assert(widget_get_text(md_view, rendered, sizeof(rendered)));
  assert(strstr(rendered, "Title") != NULL);
  assert(strstr(rendered, "# Title") == NULL);
  assert(strstr(rendered, "**bold**") == NULL);
  assert(strstr(rendered, "https://example.com") == NULL);
  assert(strstr(rendered, "Docs") != NULL);
  assert(strstr(rendered, "echo ok") != NULL);
  g_object_ref_sink(UI_INTERNAL_WIDGET(md_view));
  g_object_unref(UI_INTERNAL_WIDGET(md_view));

  themeVIEW_PREFS theme = {
      .theme_index = 0,
      .color_index = 1,
      .font_index = 1,
      .font_size_pt = 11,
      .update_interval_ms = 500,
  };
  assert(theme_init());
  assert(theme_apply(&theme));
  GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(window));
  bool hinted = window_apply_hints(window, true, true);
#ifdef GDK_WINDOWING_X11
  assert(hinted == GDK_IS_X11_SURFACE(surface));
#else
  assert(!hinted);
#endif

  gtk_window_destroy(UI_INTERNAL_WINDOW(window));
  theme_shutdown();
  puts("phase5-api-ok");
  return 0;
}
