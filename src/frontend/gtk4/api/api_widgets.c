#include "api_internal.h"

#include <math.h>
#include <string.h>

typedef struct {
  uiWidgetCallback callback;
  void *userdata;
} UiWidgetCallbackContext;

typedef struct {
  uiWidgetApplyCallback callback;
  void *userdata;
} UiApplyCallbackContext;

static uiWIDGET *ui_box_root(GtkWidget *widget) {
  return (uiWIDGET *)widget;
}

GtkWidget *ui_widget_native(uiWIDGET *widget) { return UI_INTERNAL_WIDGET(widget); }

bool ui_current_is_native(const uiWIDGET *widget) {
  return widget && UI_IS_CURRENT_WIDGET((gpointer)widget);
}

bool ui_staged_is_native(const uiWIDGET *widget) {
  return widget && UI_IS_STAGED_WIDGET((gpointer)widget);
}

bool ui_immediate_is_native(const uiWIDGET *widget) {
  return widget && UI_IS_IMMEDIATE_WIDGET((gpointer)widget);
}

bool ui_danger_is_native(const uiWIDGET *widget) {
  return widget && UI_IS_DANGER_WIDGET((gpointer)widget);
}

UiStagedWidget *ui_staged_native(uiWIDGET *widget) {
  return ui_staged_is_native(widget) ? UI_STAGED_WIDGET(widget) : NULL;
}

uiWIDGET *ui_grid_new(void) {
  GtkWidget *grid = gtk_grid_new();
  gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);
  gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
  gtk_grid_set_row_spacing(GTK_GRID(grid), 10);
  gtk_widget_set_hexpand(grid, TRUE);
  return ui_box_root(grid);
}

void ui_grid_attach(uiWIDGET *grid, uiWIDGET *item, unsigned column,
                    unsigned row, unsigned width, unsigned height) {
  if (!grid || !item || !GTK_IS_GRID(grid))
    return;
  gtk_grid_attach(GTK_GRID(grid), UI_INTERNAL_WIDGET(item), (int)column,
                  (int)row, (int)width, (int)height);
}

uiWIDGET *ui_box_new(bool vertical, unsigned spacing) {
  GtkWidget *box =
      gtk_box_new(vertical ? GTK_ORIENTATION_VERTICAL
                           : GTK_ORIENTATION_HORIZONTAL,
                  (int)spacing);
  gtk_widget_set_hexpand(box, true);
  return (uiWIDGET *)box;
}

uiWIDGET *ui_label_new(const char *text) {
  GtkWidget *label = gtk_label_new(text ? text : "");
  gtk_label_set_wrap(GTK_LABEL(label), true);
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  return (uiWIDGET *)label;
}

void ui_label_set_text(uiWIDGET *label, const char *text) {
  if (label && GTK_IS_LABEL(label))
    gtk_label_set_text(GTK_LABEL(label), text ? text : "");
}

void ui_grid_pack_centered(uiWIDGET *grid, uiWIDGET *const *items,
                           size_t item_count) {
  if (!grid || !GTK_IS_GRID(grid))
    return;
  GtkWidget *native = UI_INTERNAL_WIDGET(grid);
  GtkWidget *child = gtk_widget_get_first_child(native);
  while (child) {
    GtkWidget *next = gtk_widget_get_next_sibling(child);
    gtk_grid_remove(GTK_GRID(native), child);
    child = next;
  }
  if (!items || item_count == 0)
    return;

  size_t index = 0;
  int row = 0;
  while (index < item_count) {
    size_t remaining = item_count - index;
    if (remaining >= 3) {
      for (int column = 0; column < 3; column++) {
        GtkWidget *item = UI_INTERNAL_WIDGET(items[index++]);
        gtk_widget_set_hexpand(item, TRUE);
        gtk_grid_attach(GTK_GRID(native), item, column * 2, row, 2, 1);
      }
    } else if (remaining == 2) {
      GtkWidget *left = UI_INTERNAL_WIDGET(items[index++]);
      GtkWidget *right = UI_INTERNAL_WIDGET(items[index++]);
      gtk_widget_set_hexpand(left, TRUE);
      gtk_widget_set_hexpand(right, TRUE);
      gtk_grid_attach(GTK_GRID(native), left, 1, row, 2, 1);
      gtk_grid_attach(GTK_GRID(native), right, 3, row, 2, 1);
    } else {
      GtkWidget *item = UI_INTERNAL_WIDGET(items[index++]);
      gtk_widget_set_hexpand(item, TRUE);
      gtk_grid_attach(GTK_GRID(native), item, 2, row, 2, 1);
    }
    row++;
  }
}

struct _UiCurrentWidget {
  GtkBox parent_instance;
  GtkWidget *header_box;
  GtkWidget *title_label;
  GtkWidget *body_box;
  bool clickable;
};

enum { CURRENT_SIGNAL_ACTIVATED, CURRENT_SIGNAL_COUNT };
static guint current_signals[CURRENT_SIGNAL_COUNT];

G_DEFINE_TYPE(UiCurrentWidget, ui_current_widget, GTK_TYPE_BOX)

static void on_current_clicked(GtkGestureClick *gesture, int press_count,
                               double x, double y, gpointer userdata) {
  (void)gesture;
  (void)press_count;
  UiCurrentWidget *self = UI_CURRENT_WIDGET(userdata);
  if (!self->clickable)
    return;
  GtkWidget *picked =
      gtk_widget_pick(GTK_WIDGET(self), x, y, GTK_PICK_DEFAULT);
  while (picked && picked != GTK_WIDGET(self)) {
    if (GTK_IS_BUTTON(picked) || GTK_IS_DROP_DOWN(picked))
      return;
    picked = gtk_widget_get_parent(picked);
  }
  g_signal_emit(self, current_signals[CURRENT_SIGNAL_ACTIVATED], 0);
}

static gboolean on_current_key_pressed(GtkEventControllerKey *controller,
                                       guint keyval, guint keycode,
                                       GdkModifierType state,
                                       gpointer userdata) {
  (void)controller;
  (void)keycode;
  (void)state;
  UiCurrentWidget *self = UI_CURRENT_WIDGET(userdata);
  if (!self->clickable)
    return false;
  if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter ||
      keyval == GDK_KEY_space) {
    g_signal_emit(self, current_signals[CURRENT_SIGNAL_ACTIVATED], 0);
    return true;
  }
  return false;
}

static void ui_current_widget_class_init(UiCurrentWidgetClass *klass) {
  current_signals[CURRENT_SIGNAL_ACTIVATED] =
      g_signal_new("activated", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void ui_current_widget_init(UiCurrentWidget *self) {
  gtk_orientable_set_orientation(GTK_ORIENTABLE(self),
                                 GTK_ORIENTATION_VERTICAL);
  gtk_box_set_spacing(GTK_BOX(self), 8);
  gtk_widget_set_hexpand(GTK_WIDGET(self), TRUE);
  gtk_widget_add_css_class(GTK_WIDGET(self), "current-widget");

  self->header_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  self->title_label = gtk_label_new("");
  gtk_widget_add_css_class(self->title_label, "x3d-widget-title");
  gtk_label_set_xalign(GTK_LABEL(self->title_label), 0.0f);
  gtk_widget_set_hexpand(self->title_label, TRUE);
  gtk_box_append(GTK_BOX(self->header_box), self->title_label);
  gtk_box_append(GTK_BOX(self), self->header_box);

  self->body_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_hexpand(self->body_box, TRUE);
  gtk_box_append(GTK_BOX(self), self->body_box);
}

uiWIDGET *ui_current_widget_new(const char *title, bool clickable) {
  UiCurrentWidget *self = g_object_new(UI_TYPE_CURRENT_WIDGET, NULL);
  if (title && title[0])
    gtk_label_set_text(GTK_LABEL(self->title_label), title);
  else
    gtk_widget_set_visible(self->header_box, false);
  self->clickable = clickable;
  if (clickable) {
    gtk_widget_add_css_class(GTK_WIDGET(self), "clickable");
    gtk_widget_set_focusable(GTK_WIDGET(self), true);
    gtk_widget_set_cursor_from_name(GTK_WIDGET(self), "pointer");
    GtkGesture *click = gtk_gesture_click_new();
    g_signal_connect(click, "released", G_CALLBACK(on_current_clicked), self);
    gtk_widget_add_controller(GTK_WIDGET(self), GTK_EVENT_CONTROLLER(click));

    GtkEventController *keyboard = gtk_event_controller_key_new();
    g_signal_connect(keyboard, "key-pressed",
                     G_CALLBACK(on_current_key_pressed), self);
    gtk_widget_add_controller(GTK_WIDGET(self), keyboard);
  }
  return (uiWIDGET *)self;
}

uiWIDGET *ui_current_widget_body(uiWIDGET *widget) {
  UiCurrentWidget *self =
      ui_current_is_native(widget) ? UI_CURRENT_WIDGET(widget) : NULL;
  return self ? (uiWIDGET *)self->body_box : NULL;
}

void ui_current_widget_add_header_suffix(uiWIDGET *widget, uiWIDGET *suffix) {
  UiCurrentWidget *self =
      ui_current_is_native(widget) ? UI_CURRENT_WIDGET(widget) : NULL;
  if (!self || !suffix)
    return;
  gtk_widget_set_visible(self->header_box, true);
  gtk_box_append(GTK_BOX(self->header_box), UI_INTERNAL_WIDGET(suffix));
}

static void free_callback_context(gpointer userdata, GClosure *closure) {
  (void)closure;
  g_free(userdata);
}

static void on_widget_callback(uiWIDGET *widget, gpointer userdata) {
  UiWidgetCallbackContext *context = userdata;
  if (context && context->callback)
    context->callback(widget, context->userdata);
}

void ui_current_widget_connect_activated(uiWIDGET *widget,
                                         uiWidgetCallback callback,
                                         void *userdata) {
  if (!ui_current_is_native(widget) || !callback)
    return;
  UiWidgetCallbackContext *context = g_new(UiWidgetCallbackContext, 1);
  context->callback = callback;
  context->userdata = userdata;
  g_signal_connect_data(widget, "activated", G_CALLBACK(on_widget_callback),
                        context, free_callback_context, 0);
}

struct _UiStagedWidget {
  GtkBox parent_instance;
  GtkWidget *header_box;
  GtkWidget *title_label;
  GtkWidget *body_box;
  GtkWidget *grid;
  GtkWidget *footer_box;
  GtkWidget *left_actions;
  GtkWidget *cta_box;
  GtkWidget *button_default;
  GtkWidget *button_cancel;
  GtkWidget *button_apply;
  GtkWidget *button_close;
  bool dirty;
  bool syncing;
  bool standalone;
};

enum {
  STAGED_PROPERTY_0,
  STAGED_PROPERTY_DIRTY,
  STAGED_PROPERTY_STANDALONE,
  STAGED_PROPERTY_COUNT
};
static GParamSpec *staged_properties[STAGED_PROPERTY_COUNT];

enum {
  STAGED_SIGNAL_DEFAULT,
  STAGED_SIGNAL_CANCEL,
  STAGED_SIGNAL_APPLY,
  STAGED_SIGNAL_CLOSE,
  STAGED_SIGNAL_COUNT
};
static guint staged_signals[STAGED_SIGNAL_COUNT];

G_DEFINE_TYPE(UiStagedWidget, ui_staged_widget, GTK_TYPE_BOX)

static void ui_staged_sync_footer(UiStagedWidget *self) {
  if (!self || !self->footer_box)
    return;
  bool show_left = gtk_widget_get_visible(self->left_actions);
  bool show_footer = self->standalone || show_left;
  gtk_widget_set_visible(self->footer_box, show_footer);
  gtk_widget_set_visible(self->button_default, show_footer);
  gtk_widget_set_visible(self->button_cancel, show_footer);
  gtk_widget_set_visible(self->button_apply, show_footer);
  gtk_widget_set_visible(self->button_close, self->standalone);
}

static gboolean reset_apply_label(gpointer userdata) {
  GtkButton *button = GTK_BUTTON(userdata);
  gtk_button_set_label(button, "Apply");
  g_object_unref(button);
  return G_SOURCE_REMOVE;
}

static void on_staged_default_clicked(GtkButton *button, gpointer userdata) {
  (void)button;
  ui_staged_widget_default((uiWIDGET *)userdata);
}

static void on_staged_cancel_clicked(GtkButton *button, gpointer userdata) {
  (void)button;
  ui_staged_widget_cancel((uiWIDGET *)userdata);
}

static void on_staged_apply_clicked(GtkButton *button, gpointer userdata) {
  (void)button;
  (void)ui_staged_widget_apply((uiWIDGET *)userdata);
}

static gboolean accumulate_apply(GSignalInvocationHint *hint,
                                 GValue *return_value,
                                 const GValue *handler_value,
                                 gpointer userdata) {
  (void)hint;
  (void)userdata;
  bool ok = g_value_get_boolean(handler_value);
  g_value_set_boolean(return_value, ok);
  return ok;
}

static void on_staged_close_clicked(GtkButton *button, gpointer userdata) {
  (void)button;
  UiStagedWidget *self = UI_STAGED_WIDGET(userdata);
  ui_staged_widget_cancel((uiWIDGET *)self);
  g_signal_emit(self, staged_signals[STAGED_SIGNAL_CLOSE], 0);
}

static void ui_staged_get_property(GObject *object, guint property_id,
                                   GValue *value, GParamSpec *spec) {
  UiStagedWidget *self = UI_STAGED_WIDGET(object);
  if (property_id == STAGED_PROPERTY_DIRTY)
    g_value_set_boolean(value, self->dirty);
  else if (property_id == STAGED_PROPERTY_STANDALONE)
    g_value_set_boolean(value, self->standalone);
  else
    G_OBJECT_WARN_INVALID_PROPERTY_ID(object, property_id, spec);
}

static void ui_staged_set_property(GObject *object, guint property_id,
                                   const GValue *value, GParamSpec *spec) {
  UiStagedWidget *self = UI_STAGED_WIDGET(object);
  if (property_id == STAGED_PROPERTY_DIRTY) {
    ui_staged_widget_set_dirty((uiWIDGET *)self, g_value_get_boolean(value));
  } else if (property_id == STAGED_PROPERTY_STANDALONE) {
    self->standalone = g_value_get_boolean(value);
    ui_staged_sync_footer(self);
  } else {
    G_OBJECT_WARN_INVALID_PROPERTY_ID(object, property_id, spec);
  }
}

static void ui_staged_widget_class_init(UiStagedWidgetClass *klass) {
  GObjectClass *object_class = G_OBJECT_CLASS(klass);
  object_class->get_property = ui_staged_get_property;
  object_class->set_property = ui_staged_set_property;
  staged_properties[STAGED_PROPERTY_DIRTY] =
      g_param_spec_boolean("dirty", "Dirty", "Widget has unapplied edits",
                           FALSE, G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY);
  staged_properties[STAGED_PROPERTY_STANDALONE] =
      g_param_spec_boolean("standalone", "Standalone",
                           "Widget is presented as a standalone view", FALSE,
                           G_PARAM_READWRITE | G_PARAM_EXPLICIT_NOTIFY);
  g_object_class_install_properties(object_class, STAGED_PROPERTY_COUNT,
                                    staged_properties);

  staged_signals[STAGED_SIGNAL_DEFAULT] =
      g_signal_new("default", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 0);
  staged_signals[STAGED_SIGNAL_CANCEL] =
      g_signal_new("cancel", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 0);
  staged_signals[STAGED_SIGNAL_APPLY] =
      g_signal_new("apply", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   accumulate_apply, NULL, NULL, G_TYPE_BOOLEAN, 0);
  staged_signals[STAGED_SIGNAL_CLOSE] =
      g_signal_new("close", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void ui_staged_widget_init(UiStagedWidget *self) {
  gtk_orientable_set_orientation(GTK_ORIENTABLE(self),
                                 GTK_ORIENTATION_VERTICAL);
  gtk_box_set_spacing(GTK_BOX(self), 12);
  gtk_widget_set_hexpand(GTK_WIDGET(self), TRUE);
  gtk_widget_add_css_class(GTK_WIDGET(self), "staged-widget");

  self->header_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  self->title_label = gtk_label_new("");
  gtk_widget_add_css_class(self->title_label, "x3d-widget-title");
  gtk_label_set_xalign(GTK_LABEL(self->title_label), 0.0f);
  gtk_widget_set_hexpand(self->title_label, TRUE);
  gtk_box_append(GTK_BOX(self->header_box), self->title_label);
  gtk_box_append(GTK_BOX(self), self->header_box);

  self->body_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  gtk_widget_set_hexpand(self->body_box, TRUE);
  gtk_box_append(GTK_BOX(self), self->body_box);

  self->grid = GTK_WIDGET(ui_grid_new());
  gtk_widget_set_visible(self->grid, false);
  gtk_box_append(GTK_BOX(self), self->grid);

  self->footer_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_widget_set_margin_top(self->footer_box, 6);
  gtk_widget_set_hexpand(self->footer_box, TRUE);
  self->left_actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_halign(self->left_actions, GTK_ALIGN_START);
  gtk_widget_set_visible(self->left_actions, false);
  gtk_box_append(GTK_BOX(self->footer_box), self->left_actions);

  GtkWidget *spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_widget_set_hexpand(spacer, TRUE);
  gtk_box_append(GTK_BOX(self->footer_box), spacer);

  self->cta_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_halign(self->cta_box, GTK_ALIGN_END);
  gtk_widget_add_css_class(self->cta_box, "x3d-cta-bar");
  self->button_default = gtk_button_new_with_label("Default");
  self->button_cancel = gtk_button_new_with_label("Cancel");
  self->button_apply = gtk_button_new_with_label("Apply");
  self->button_close = gtk_button_new_with_label("Close");
  gtk_widget_add_css_class(self->button_default, "x3d-cta-btn");
  gtk_widget_add_css_class(self->button_cancel, "x3d-cta-btn");
  gtk_widget_add_css_class(self->button_apply, "x3d-primary");
  gtk_widget_add_css_class(self->button_close, "x3d-cta-btn");
  gtk_widget_set_sensitive(self->button_cancel, false);
  gtk_widget_set_sensitive(self->button_apply, false);
  gtk_widget_set_visible(self->button_default, false);
  gtk_widget_set_visible(self->button_cancel, false);
  gtk_widget_set_visible(self->button_apply, false);
  gtk_widget_set_visible(self->button_close, false);
  gtk_widget_set_visible(self->footer_box, false);

  g_signal_connect(self->button_default, "clicked",
                   G_CALLBACK(on_staged_default_clicked), self);
  g_signal_connect(self->button_cancel, "clicked",
                   G_CALLBACK(on_staged_cancel_clicked), self);
  g_signal_connect(self->button_apply, "clicked",
                   G_CALLBACK(on_staged_apply_clicked), self);
  g_signal_connect(self->button_close, "clicked",
                   G_CALLBACK(on_staged_close_clicked), self);
  gtk_box_append(GTK_BOX(self->cta_box), self->button_default);
  gtk_box_append(GTK_BOX(self->cta_box), self->button_cancel);
  gtk_box_append(GTK_BOX(self->cta_box), self->button_apply);
  gtk_box_append(GTK_BOX(self->cta_box), self->button_close);
  gtk_box_append(GTK_BOX(self->footer_box), self->cta_box);
  gtk_box_append(GTK_BOX(self), self->footer_box);
}

uiWIDGET *ui_staged_widget_new(const char *title, bool standalone) {
  UiStagedWidget *self =
      g_object_new(UI_TYPE_STAGED_WIDGET, "standalone", standalone, NULL);
  if (title && title[0])
    gtk_label_set_text(GTK_LABEL(self->title_label), title);
  else
    gtk_widget_set_visible(self->header_box, false);
  return (uiWIDGET *)self;
}

uiWIDGET *ui_staged_widget_body(uiWIDGET *widget) {
  UiStagedWidget *self = ui_staged_native(widget);
  return self ? (uiWIDGET *)self->body_box : NULL;
}

void ui_staged_widget_add_header_suffix(uiWIDGET *widget, uiWIDGET *suffix) {
  UiStagedWidget *self = ui_staged_native(widget);
  if (!self || !suffix)
    return;
  gtk_widget_set_visible(self->header_box, true);
  gtk_box_append(GTK_BOX(self->header_box), UI_INTERNAL_WIDGET(suffix));
}

void ui_staged_widget_add_left_action(uiWIDGET *widget, uiWIDGET *action) {
  UiStagedWidget *self = ui_staged_native(widget);
  if (!self || !action)
    return;
  gtk_widget_set_visible(self->left_actions, true);
  gtk_box_append(GTK_BOX(self->left_actions), UI_INTERNAL_WIDGET(action));
  ui_staged_sync_footer(self);
}

void ui_staged_widget_set_grid_items(uiWIDGET *widget,
                                     uiWIDGET *const *items,
                                     size_t item_count) {
  UiStagedWidget *self = ui_staged_native(widget);
  if (!self)
    return;
  ui_grid_pack_centered((uiWIDGET *)self->grid, items, item_count);
  gtk_widget_set_visible(self->grid, item_count > 0);
}

static void mark_staged_dirty(UiStagedWidget *self) {
  if (self && !self->syncing)
    ui_staged_widget_set_dirty((uiWIDGET *)self, true);
}

static void on_watched_notify(GObject *object, GParamSpec *spec,
                              gpointer userdata) {
  (void)object;
  (void)spec;
  mark_staged_dirty(UI_STAGED_WIDGET(userdata));
}

static void on_watched_simple(GtkWidget *widget, gpointer userdata) {
  (void)widget;
  mark_staged_dirty(UI_STAGED_WIDGET(userdata));
}

void ui_staged_widget_watch_control(uiWIDGET *widget, uiWIDGET *control) {
  UiStagedWidget *self = ui_staged_native(widget);
  GtkWidget *native = UI_INTERNAL_WIDGET(control);
  if (!self || !native)
    return;
  uiSLIDER *slider_root =
      g_object_get_data(G_OBJECT(native), "ui-slider");
  if (slider_root) {
    g_signal_connect_object(slider_root->range, "value-changed",
                            G_CALLBACK(on_watched_simple), self, 0);
    g_signal_connect_object(G_OBJECT(slider_root->entry), "changed",
                            G_CALLBACK(on_watched_simple), self, 0);
    return;
  }
  if (GTK_IS_TOGGLE_BUTTON(native)) {
    g_signal_connect_object(native, "toggled",
                            G_CALLBACK(on_watched_simple), self, 0);
  } else if (GTK_IS_DROP_DOWN(native)) {
    g_signal_connect_object(native, "notify::selected",
                            G_CALLBACK(on_watched_notify), self, 0);
  } else if (GTK_IS_SPIN_BUTTON(native) || GTK_IS_RANGE(native)) {
    g_signal_connect_object(native, "value-changed",
                            G_CALLBACK(on_watched_simple), self, 0);
    if (GTK_IS_RANGE(native)) {
      uiSLIDER *slider = ui_slider_from_native_range(GTK_RANGE(native));
      if (slider && slider->entry)
        g_signal_connect_object(G_OBJECT(slider->entry), "changed",
                                G_CALLBACK(on_watched_simple), self, 0);
    }
  } else if (GTK_IS_EDITABLE(native)) {
    g_signal_connect_object(native, "changed", G_CALLBACK(on_watched_simple),
                            self, 0);
  } else if (GTK_IS_SWITCH(native)) {
    g_signal_connect_object(native, "notify::active",
                            G_CALLBACK(on_watched_notify), self, 0);
  }
}

bool ui_staged_widget_get_syncing(const uiWIDGET *widget) {
  UiStagedWidget *self = ui_staged_is_native(widget)
                             ? UI_STAGED_WIDGET((gpointer)widget)
                             : NULL;
  return self ? self->syncing : false;
}

void ui_staged_widget_set_syncing(uiWIDGET *widget, bool syncing) {
  UiStagedWidget *self = ui_staged_native(widget);
  if (self)
    self->syncing = syncing;
}

bool ui_staged_widget_get_dirty(const uiWIDGET *widget) {
  UiStagedWidget *self = ui_staged_is_native(widget)
                             ? UI_STAGED_WIDGET((gpointer)widget)
                             : NULL;
  return self ? self->dirty : false;
}

void ui_staged_widget_set_dirty(uiWIDGET *widget, bool dirty) {
  UiStagedWidget *self = ui_staged_native(widget);
  if (!self || self->dirty == dirty)
    return;
  self->dirty = dirty;
  if (dirty)
    gtk_widget_add_css_class(GTK_WIDGET(self), "is-dirty");
  else
    gtk_widget_remove_css_class(GTK_WIDGET(self), "is-dirty");
  gtk_widget_set_sensitive(self->button_cancel, dirty);
  gtk_widget_set_sensitive(self->button_apply, dirty);
  g_object_notify_by_pspec(G_OBJECT(self),
                           staged_properties[STAGED_PROPERTY_DIRTY]);
}

bool ui_staged_widget_apply(uiWIDGET *widget) {
  UiStagedWidget *self = ui_staged_native(widget);
  if (!self)
    return false;
  gboolean ok = TRUE;
  if (g_signal_has_handler_pending(
          self, staged_signals[STAGED_SIGNAL_APPLY], 0, false)) {
    ok = FALSE;
    g_signal_emit(self, staged_signals[STAGED_SIGNAL_APPLY], 0, &ok);
  }
  if (!ok) {
    gtk_button_set_label(GTK_BUTTON(self->button_apply), "Failed");
    g_timeout_add(1500, reset_apply_label,
                  g_object_ref(self->button_apply));
    return false;
  }
  ui_staged_widget_set_dirty(widget, false);
  gtk_button_set_label(GTK_BUTTON(self->button_apply), "Applied!");
  g_timeout_add(1200, reset_apply_label, g_object_ref(self->button_apply));
  return true;
}

void ui_staged_widget_cancel(uiWIDGET *widget) {
  UiStagedWidget *self = ui_staged_native(widget);
  if (!self)
    return;
  self->syncing = true;
  g_signal_emit(self, staged_signals[STAGED_SIGNAL_CANCEL], 0);
  self->syncing = false;
  ui_staged_widget_set_dirty(widget, false);
}

void ui_staged_widget_default(uiWIDGET *widget) {
  UiStagedWidget *self = ui_staged_native(widget);
  if (!self)
    return;
  self->syncing = true;
  g_signal_emit(self, staged_signals[STAGED_SIGNAL_DEFAULT], 0);
  self->syncing = false;
  ui_staged_widget_set_dirty(widget, true);
}

static void on_staged_callback(UiStagedWidget *self, gpointer userdata) {
  UiWidgetCallbackContext *context = userdata;
  if (context && context->callback)
    context->callback((uiWIDGET *)self, context->userdata);
}

static gboolean on_apply_callback(UiStagedWidget *self, gpointer userdata) {
  UiApplyCallbackContext *context = userdata;
  return context && context->callback
             ? context->callback((uiWIDGET *)self, context->userdata)
             : true;
}

void ui_staged_widget_connect_default(uiWIDGET *widget,
                                      uiWidgetCallback callback,
                                      void *userdata) {
  if (!ui_staged_is_native(widget) || !callback)
    return;
  UiWidgetCallbackContext *context = g_new(UiWidgetCallbackContext, 1);
  context->callback = callback;
  context->userdata = userdata;
  g_signal_connect_data(widget, "default", G_CALLBACK(on_staged_callback),
                        context, free_callback_context, 0);
}

void ui_staged_widget_connect_cancel(uiWIDGET *widget,
                                     uiWidgetCallback callback,
                                     void *userdata) {
  if (!ui_staged_is_native(widget) || !callback)
    return;
  UiWidgetCallbackContext *context = g_new(UiWidgetCallbackContext, 1);
  context->callback = callback;
  context->userdata = userdata;
  g_signal_connect_data(widget, "cancel", G_CALLBACK(on_staged_callback),
                        context, free_callback_context, 0);
}

void ui_staged_widget_connect_apply(uiWIDGET *widget,
                                    uiWidgetApplyCallback callback,
                                    void *userdata) {
  if (!ui_staged_is_native(widget) || !callback)
    return;
  UiApplyCallbackContext *context = g_new(UiApplyCallbackContext, 1);
  context->callback = callback;
  context->userdata = userdata;
  g_signal_connect_data(widget, "apply", G_CALLBACK(on_apply_callback),
                        context, free_callback_context, 0);
}

void ui_staged_widget_connect_close(uiWIDGET *widget,
                                    uiWidgetCallback callback,
                                    void *userdata) {
  if (!ui_staged_is_native(widget) || !callback)
    return;
  UiWidgetCallbackContext *context = g_new(UiWidgetCallbackContext, 1);
  context->callback = callback;
  context->userdata = userdata;
  g_signal_connect_data(widget, "close", G_CALLBACK(on_staged_callback),
                        context, free_callback_context, 0);
}

static void on_dirty_callback(GObject *object, GParamSpec *spec,
                              gpointer userdata) {
  (void)spec;
  UiWidgetCallbackContext *context = userdata;
  if (context && context->callback)
    context->callback((uiWIDGET *)object, context->userdata);
}

void ui_staged_widget_connect_dirty(uiWIDGET *widget,
                                    uiWidgetCallback callback,
                                    void *userdata) {
  if (!ui_staged_is_native(widget) || !callback)
    return;
  UiWidgetCallbackContext *context = g_new(UiWidgetCallbackContext, 1);
  context->callback = callback;
  context->userdata = userdata;
  g_signal_connect_data(widget, "notify::dirty",
                        G_CALLBACK(on_dirty_callback), context,
                        free_callback_context, 0);
}

struct _UiImmediateWidget {
  GtkBox parent_instance;
  GtkWidget *title_label;
  GtkWidget *body_box;
  GtkWidget *grid;
};

G_DEFINE_TYPE(UiImmediateWidget, ui_immediate_widget, GTK_TYPE_BOX)

static void ui_immediate_widget_class_init(UiImmediateWidgetClass *klass) {
  (void)klass;
}

static void ui_immediate_widget_init(UiImmediateWidget *self) {
  gtk_orientable_set_orientation(GTK_ORIENTABLE(self),
                                 GTK_ORIENTATION_VERTICAL);
  gtk_box_set_spacing(GTK_BOX(self), 10);
  gtk_widget_set_hexpand(GTK_WIDGET(self), TRUE);
  gtk_widget_add_css_class(GTK_WIDGET(self), "immediate-widget");

  self->title_label = gtk_label_new("");
  gtk_widget_add_css_class(self->title_label, "x3d-widget-title");
  gtk_label_set_xalign(GTK_LABEL(self->title_label), 0.0f);
  gtk_box_append(GTK_BOX(self), self->title_label);
  self->body_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  gtk_widget_set_hexpand(self->body_box, TRUE);
  gtk_box_append(GTK_BOX(self), self->body_box);
  self->grid = GTK_WIDGET(ui_grid_new());
  gtk_widget_set_visible(self->grid, false);
  gtk_box_append(GTK_BOX(self), self->grid);
}

uiWIDGET *ui_immediate_widget_new(const char *title) {
  UiImmediateWidget *self = g_object_new(UI_TYPE_IMMEDIATE_WIDGET, NULL);
  if (title && title[0])
    gtk_label_set_text(GTK_LABEL(self->title_label), title);
  else
    gtk_widget_set_visible(self->title_label, false);
  return (uiWIDGET *)self;
}

uiWIDGET *ui_immediate_widget_body(uiWIDGET *widget) {
  if (!ui_immediate_is_native(widget))
    return NULL;
  return (uiWIDGET *)UI_IMMEDIATE_WIDGET(widget)->body_box;
}

void ui_immediate_widget_set_grid_items(uiWIDGET *widget,
                                        uiWIDGET *const *items,
                                        size_t item_count) {
  if (!ui_immediate_is_native(widget))
    return;
  UiImmediateWidget *self = UI_IMMEDIATE_WIDGET(widget);
  ui_grid_pack_centered((uiWIDGET *)self->grid, items, item_count);
  gtk_widget_set_visible(self->grid, item_count > 0);
}

struct _UiDangerWidget {
  GtkBox parent_instance;
  GtkWidget *title_label;
  GtkWidget *description_label;
  GtkWidget *action_button;
  char *confirm_heading;
  char *confirm_body;
};

enum { DANGER_SIGNAL_CONFIRMED, DANGER_SIGNAL_COUNT };
static guint danger_signals[DANGER_SIGNAL_COUNT];

G_DEFINE_TYPE(UiDangerWidget, ui_danger_widget, GTK_TYPE_BOX)

static void on_danger_choice(uiDIALOG_CHOICE choice, void *userdata) {
  UiDangerWidget *self = userdata;
  if (choice == UI_DIALOG_CONFIRM)
    g_signal_emit(self, danger_signals[DANGER_SIGNAL_CONFIRMED], 0);
}

static void on_danger_button_clicked(GtkButton *button, gpointer userdata) {
  (void)button;
  UiDangerWidget *self = UI_DANGER_WIDGET(userdata);
  GtkRoot *root = gtk_widget_get_root(GTK_WIDGET(self));
  uiDIALOG_ACTION actions[] = {
      {"cancel", "Cancel", UI_DIALOG_CANCEL, false, false},
      {"confirm", "Execute Override", UI_DIALOG_CONFIRM, true, true},
  };
  g_object_ref(self);
  uiDIALOG *dialog = ui_dialog_choice(
      root ? (uiWINDOW *)root : (uiWINDOW *)self,
      self->confirm_heading ? self->confirm_heading : "Confirm Override?",
      self->confirm_body
          ? self->confirm_body
          : "This action resets all states and cannot be undone.",
      actions, G_N_ELEMENTS(actions), UI_DIALOG_CANCEL, UI_DIALOG_CANCEL,
      on_danger_choice, self, g_object_unref);
  if (!dialog)
    g_object_unref(self);
}

static void ui_danger_widget_finalize(GObject *object) {
  UiDangerWidget *self = UI_DANGER_WIDGET(object);
  g_clear_pointer(&self->confirm_heading, g_free);
  g_clear_pointer(&self->confirm_body, g_free);
  G_OBJECT_CLASS(ui_danger_widget_parent_class)->finalize(object);
}

static void ui_danger_widget_class_init(UiDangerWidgetClass *klass) {
  G_OBJECT_CLASS(klass)->finalize = ui_danger_widget_finalize;
  danger_signals[DANGER_SIGNAL_CONFIRMED] =
      g_signal_new("confirmed", G_TYPE_FROM_CLASS(klass), G_SIGNAL_RUN_LAST, 0,
                   NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void ui_danger_widget_init(UiDangerWidget *self) {
  gtk_orientable_set_orientation(GTK_ORIENTABLE(self),
                                 GTK_ORIENTATION_VERTICAL);
  gtk_box_set_spacing(GTK_BOX(self), 10);
  gtk_widget_set_hexpand(GTK_WIDGET(self), TRUE);
  gtk_widget_add_css_class(GTK_WIDGET(self), "danger-widget");

  self->title_label = gtk_label_new("EMERGENCY OVERRIDE");
  gtk_widget_add_css_class(self->title_label, "x3d-widget-title");
  gtk_label_set_xalign(GTK_LABEL(self->title_label), 0.0f);
  gtk_box_append(GTK_BOX(self), self->title_label);
  self->description_label = gtk_label_new("");
  gtk_label_set_wrap(GTK_LABEL(self->description_label), TRUE);
  gtk_label_set_xalign(GTK_LABEL(self->description_label), 0.0f);
  gtk_widget_add_css_class(self->description_label, "x3d-gpu-subtitle");
  gtk_box_append(GTK_BOX(self), self->description_label);

  GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  gtk_widget_set_halign(row, GTK_ALIGN_CENTER);
  gtk_widget_set_margin_top(row, 4);
  self->action_button = gtk_button_new_with_label("EMERGENCY OVERRIDE");
  gtk_widget_add_css_class(self->action_button, "x3d-destructive");
  g_signal_connect(self->action_button, "clicked",
                   G_CALLBACK(on_danger_button_clicked), self);
  gtk_box_append(GTK_BOX(row), self->action_button);
  gtk_box_append(GTK_BOX(self), row);
}

uiWIDGET *ui_danger_widget_new(const char *title, const char *description,
                               const char *button_label,
                               const char *confirm_heading,
                               const char *confirm_body) {
  UiDangerWidget *self = g_object_new(UI_TYPE_DANGER_WIDGET, NULL);
  if (title)
    gtk_label_set_text(GTK_LABEL(self->title_label), title);
  if (description)
    gtk_label_set_text(GTK_LABEL(self->description_label), description);
  if (button_label)
    gtk_button_set_label(GTK_BUTTON(self->action_button), button_label);
  g_clear_pointer(&self->confirm_heading, g_free);
  g_clear_pointer(&self->confirm_body, g_free);
  self->confirm_heading = g_strdup(confirm_heading);
  self->confirm_body = g_strdup(confirm_body);
  return (uiWIDGET *)self;
}

static void on_danger_callback(UiDangerWidget *self, gpointer userdata) {
  UiWidgetCallbackContext *context = userdata;
  if (context && context->callback)
    context->callback((uiWIDGET *)self, context->userdata);
}

void ui_danger_widget_connect_confirmed(uiWIDGET *widget,
                                        uiWidgetCallback callback,
                                        void *userdata) {
  if (!ui_danger_is_native(widget) || !callback)
    return;
  UiWidgetCallbackContext *context = g_new(UiWidgetCallbackContext, 1);
  context->callback = callback;
  context->userdata = userdata;
  g_signal_connect_data(widget, "confirmed", G_CALLBACK(on_danger_callback),
                        context, free_callback_context, 0);
}

uiWIDGET *ui_toggle_new(const char *label) {
  GtkWidget *button = gtk_toggle_button_new_with_label(label ? label : "");
  gtk_widget_add_css_class(button, "x3d-toggle-pill");
  GtkWidget *child = gtk_button_get_child(GTK_BUTTON(button));
  if (GTK_IS_LABEL(child)) {
    gtk_label_set_wrap(GTK_LABEL(child), TRUE);
    gtk_label_set_justify(GTK_LABEL(child), GTK_JUSTIFY_CENTER);
  }
  return (uiWIDGET *)button;
}

uiWIDGET *ui_popup_button_new(const char *label) {
  GtkWidget *button = gtk_button_new_with_label(label ? label : "");
  gtk_widget_add_css_class(button, "x3d-popup-btn");
  GtkWidget *child = gtk_button_get_child(GTK_BUTTON(button));
  if (GTK_IS_LABEL(child)) {
    gtk_label_set_wrap(GTK_LABEL(child), TRUE);
    gtk_label_set_justify(GTK_LABEL(child), GTK_JUSTIFY_CENTER);
  }
  return (uiWIDGET *)button;
}

uiWIDGET *ui_button_new(const char *label) {
  GtkWidget *button = gtk_button_new_with_label(label ? label : "");
  GtkWidget *child = gtk_button_get_child(GTK_BUTTON(button));
  if (GTK_IS_LABEL(child))
    gtk_label_set_wrap(GTK_LABEL(child), true);
  return (uiWIDGET *)button;
}

uiWIDGET *ui_entry_new(const char *placeholder) {
  GtkWidget *entry = gtk_entry_new();
  if (placeholder)
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry), placeholder);
  gtk_widget_set_hexpand(entry, true);
  return (uiWIDGET *)entry;
}

uiWIDGET *ui_number_new(int minimum, int maximum, int step, int initial) {
  if (maximum <= minimum)
    maximum = minimum + 1;
  GtkWidget *spin =
      gtk_spin_button_new_with_range((double)minimum, (double)maximum,
                                     (double)(step > 0 ? step : 1));
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(spin), (double)initial);
  return (uiWIDGET *)spin;
}

uiWIDGET *ui_dropdown_new(const char *const *labels, size_t label_count) {
  if (!labels || label_count == 0 || label_count > 32)
    return NULL;
  const char *strings[33];
  for (size_t index = 0; index < label_count; index++)
    strings[index] = labels[index] ? labels[index] : "";
  strings[label_count] = NULL;
  GtkWidget *dropdown = gtk_drop_down_new_from_strings(strings);
  gtk_drop_down_set_selected(GTK_DROP_DOWN(dropdown), 0);
  return (uiWIDGET *)dropdown;
}

uiWIDGET *ui_text_view_new(const char *text, bool editable) {
  GtkWidget *view = gtk_text_view_new();
  gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
  gtk_text_view_set_editable(GTK_TEXT_VIEW(view), editable);
  gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(view), editable);
  GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
  gtk_text_buffer_set_text(buffer, text ? text : "", -1);
  gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), true);
  return (uiWIDGET *)view;
}

uiWIDGET *ui_scrolled_new(uiWIDGET *child) {
  GtkWidget *scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                 GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
  gtk_widget_set_hexpand(scroll, true);
  gtk_widget_set_vexpand(scroll, true);
  if (child)
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll),
                                  UI_INTERNAL_WIDGET(child));
  return (uiWIDGET *)scroll;
}

static int slider_clamp_snap(GtkRange *range, int raw) {
  GtkAdjustment *adjustment = gtk_range_get_adjustment(range);
  int minimum = (int)llround(gtk_adjustment_get_lower(adjustment));
  int maximum = (int)llround(gtk_adjustment_get_upper(adjustment));
  int step =
      MAX(1, (int)llround(gtk_adjustment_get_step_increment(adjustment)));
  int value = CLAMP(raw, minimum, maximum);
  if (step > 1)
    value = CLAMP(minimum +
                      ((value - minimum + step / 2) / step) * step,
                  minimum, maximum);
  return value;
}

void ui_slider_set_bounds(uiSLIDER *slider, double minimum, double maximum,
                          double step) {
  if (!slider || maximum <= minimum)
    return;
  GtkAdjustment *adjustment = gtk_range_get_adjustment(slider->range);
  gtk_adjustment_set_lower(adjustment, minimum);
  gtk_adjustment_set_upper(adjustment, maximum);
  gtk_adjustment_set_step_increment(adjustment, step > 0.0 ? step : 1.0);
}

void ui_slider_set_value(uiSLIDER *slider, double value) {
  if (!slider)
    return;
  int clean = slider_clamp_snap(slider->range, (int)llround(value));
  slider->syncing = true;
  gtk_range_set_value(slider->range, (double)clean);
  char text[32];
  g_snprintf(text, sizeof(text), "%d", clean);
  gtk_editable_set_text(slider->entry, text);
  slider->syncing = false;
}

int ui_slider_get_int(uiSLIDER *slider) {
  if (!slider)
    return 0;
  int fallback = (int)llround(gtk_range_get_value(slider->range));
  const char *text = gtk_editable_get_text(slider->entry);
  char *end = NULL;
  long parsed = text && text[0] ? strtol(text, &end, 10) : fallback;
  if (end == text)
    parsed = fallback;
  int clean = slider_clamp_snap(slider->range, (int)parsed);
  ui_slider_set_value(slider, clean);
  return clean;
}

static void on_slider_range_changed(GtkRange *range, gpointer userdata) {
  uiSLIDER *slider = userdata;
  if (!slider || slider->syncing)
    return;
  int clean =
      slider_clamp_snap(range, (int)llround(gtk_range_get_value(range)));
  slider->syncing = true;
  if ((int)llround(gtk_range_get_value(range)) != clean)
    gtk_range_set_value(range, (double)clean);
  char text[32];
  g_snprintf(text, sizeof(text), "%d", clean);
  gtk_editable_set_text(slider->entry, text);
  slider->syncing = false;
}

static void on_slider_entry_activate(GtkEntry *entry, gpointer userdata) {
  (void)entry;
  uiSLIDER *slider = userdata;
  if (slider && !slider->syncing)
    (void)ui_slider_get_int(slider);
}

static void on_slider_focus_leave(GtkEventControllerFocus *focus,
                                  gpointer userdata) {
  (void)focus;
  uiSLIDER *slider = userdata;
  if (slider && !slider->syncing)
    (void)ui_slider_get_int(slider);
}

uiSLIDER *ui_slider_new(double minimum, double maximum, double step,
                        double initial, const char *unit) {
  if (maximum <= minimum)
    return NULL;
  uiSLIDER *slider = g_new0(uiSLIDER, 1);
  slider->root = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_set_valign(slider->root, GTK_ALIGN_CENTER);
  GtkWidget *scale =
      gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, minimum, maximum,
                               step > 0.0 ? step : 1.0);
  gtk_scale_set_draw_value(GTK_SCALE(scale), false);
  gtk_widget_set_size_request(scale, 150, -1);
  GtkWidget *entry = gtk_entry_new();
  gtk_editable_set_width_chars(GTK_EDITABLE(entry), 6);
  gtk_editable_set_max_width_chars(GTK_EDITABLE(entry), 6);
  gtk_entry_set_alignment(GTK_ENTRY(entry), 1.0f);
  gtk_entry_set_input_purpose(GTK_ENTRY(entry), GTK_INPUT_PURPOSE_DIGITS);
  slider->range = GTK_RANGE(scale);
  slider->entry = GTK_EDITABLE(entry);
  g_object_set_data(G_OBJECT(slider->range), "ui-slider", slider);
  g_object_set_data_full(G_OBJECT(slider->root), "ui-slider", slider,
                         g_free);
  g_signal_connect(scale, "value-changed",
                   G_CALLBACK(on_slider_range_changed), slider);
  g_signal_connect(entry, "activate", G_CALLBACK(on_slider_entry_activate),
                   slider);
  GtkEventController *focus = gtk_event_controller_focus_new();
  g_signal_connect(focus, "leave", G_CALLBACK(on_slider_focus_leave), slider);
  gtk_widget_add_controller(entry, focus);
  ui_slider_set_value(slider, initial);
  gtk_box_append(GTK_BOX(slider->root), scale);
  gtk_box_append(GTK_BOX(slider->root), entry);
  if (unit && unit[0]) {
    GtkWidget *unit_label = gtk_label_new(unit);
    gtk_widget_add_css_class(unit_label, "x3d-gpu-subtitle");
    gtk_label_set_xalign(GTK_LABEL(unit_label), 0.0f);
    gtk_label_set_width_chars(GTK_LABEL(unit_label), 3);
    gtk_box_append(GTK_BOX(slider->root), unit_label);
  }
  return slider;
}

uiWIDGET *ui_slider_widget(uiSLIDER *slider) {
  return slider ? (uiWIDGET *)slider->root : NULL;
}

GtkRange *ui_slider_native_range(const uiSLIDER *slider) {
  return slider ? slider->range : NULL;
}

uiSLIDER *ui_slider_from_native_range(GtkRange *range) {
  return range ? g_object_get_data(G_OBJECT(range), "ui-slider") : NULL;
}

uiWIDGET *ui_form_row_new(const char *title, const char *subtitle,
                          uiWIDGET *control) {
  GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_widget_add_css_class(row, "x3d-form-row");
  gtk_widget_set_hexpand(row, TRUE);
  GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
  gtk_widget_set_hexpand(text, TRUE);
  gtk_widget_set_valign(text, GTK_ALIGN_CENTER);
  GtkWidget *title_label = gtk_label_new(title);
  gtk_label_set_xalign(GTK_LABEL(title_label), 0.0f);
  gtk_label_set_wrap(GTK_LABEL(title_label), TRUE);
  gtk_box_append(GTK_BOX(text), title_label);
  if (subtitle && subtitle[0]) {
    GtkWidget *subtitle_label = gtk_label_new(subtitle);
    gtk_label_set_xalign(GTK_LABEL(subtitle_label), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(subtitle_label), TRUE);
    gtk_widget_add_css_class(subtitle_label, "x3d-gpu-subtitle");
    gtk_box_append(GTK_BOX(text), subtitle_label);
  }
  gtk_box_append(GTK_BOX(row), text);
  if (control) {
    gtk_widget_set_valign(UI_INTERNAL_WIDGET(control), GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(row), UI_INTERNAL_WIDGET(control));
  }
  return (uiWIDGET *)row;
}

static void sync_live_toggle_label(GtkToggleButton *button, gpointer userdata) {
  (void)userdata;
  gtk_button_set_label(GTK_BUTTON(button),
                       gtk_toggle_button_get_active(button) ? "ON" : "OFF");
}

uiWIDGET *ui_live_toggle_row_new(const char *title, const char *subtitle,
                                 uiWIDGET **toggle_out) {
  GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_widget_add_css_class(row, "x3d-live-row");
  gtk_widget_set_hexpand(row, TRUE);
  GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
  gtk_widget_set_hexpand(text, TRUE);
  gtk_widget_set_valign(text, GTK_ALIGN_CENTER);
  GtkWidget *title_label = gtk_label_new(title);
  gtk_label_set_xalign(GTK_LABEL(title_label), 0.0f);
  gtk_widget_add_css_class(title_label, "x3d-accent");
  gtk_box_append(GTK_BOX(text), title_label);
  if (subtitle && subtitle[0]) {
    GtkWidget *subtitle_label = gtk_label_new(subtitle);
    gtk_label_set_xalign(GTK_LABEL(subtitle_label), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(subtitle_label), TRUE);
    gtk_widget_add_css_class(subtitle_label, "x3d-gpu-subtitle");
    gtk_box_append(GTK_BOX(text), subtitle_label);
  }

  GtkWidget *toggle = GTK_WIDGET(ui_toggle_new("OFF"));
  gtk_widget_set_size_request(toggle, 76, -1);
  g_signal_connect(toggle, "toggled", G_CALLBACK(sync_live_toggle_label),
                   NULL);
  sync_live_toggle_label(GTK_TOGGLE_BUTTON(toggle), NULL);
  gtk_widget_set_valign(toggle, GTK_ALIGN_CENTER);
  gtk_box_append(GTK_BOX(row), text);
  gtk_box_append(GTK_BOX(row), toggle);
  if (toggle_out)
    *toggle_out = (uiWIDGET *)toggle;
  return (uiWIDGET *)row;
}

uiWIDGET *ui_subsection_label_new(const char *title) {
  GtkWidget *label = gtk_label_new(title);
  gtk_widget_add_css_class(label, "x3d-subsection-title");
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  return (uiWIDGET *)label;
}

uiWIDGET *ui_page_header_new(const char *title) {
  GtkWidget *label = gtk_label_new(title);
  gtk_widget_add_css_class(label, "x3d-page-title");
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  return (uiWIDGET *)label;
}

uiWIDGET *ui_page_box_new(uiWIDGET *stack, const char *page_name,
                          const char *title) {
  if (!stack || !GTK_IS_STACK(stack) || !page_name || !page_name[0])
    return NULL;
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
  gtk_widget_set_hexpand(box, TRUE);
  if (title)
    gtk_box_append(GTK_BOX(box), UI_INTERNAL_WIDGET(ui_page_header_new(title)));
  gtk_stack_add_named(GTK_STACK(stack), box, page_name);
  return (uiWIDGET *)box;
}

void ui_widget_append(uiWIDGET *parent, uiWIDGET *child) {
  if (!parent || !child)
    return;
  if (GTK_IS_BOX(parent))
    gtk_box_append(GTK_BOX(parent), UI_INTERNAL_WIDGET(child));
  else if (GTK_IS_GRID(parent))
    gtk_grid_attach(GTK_GRID(parent), UI_INTERNAL_WIDGET(child), 0, 0, 1, 1);
  else if (GTK_IS_SCROLLED_WINDOW(parent))
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(parent),
                                  UI_INTERNAL_WIDGET(child));
}

void ui_widget_set_visible(uiWIDGET *widget, bool visible) {
  if (widget)
    gtk_widget_set_visible(UI_INTERNAL_WIDGET(widget), visible);
}

void ui_widget_set_sensitive(uiWIDGET *widget, bool sensitive) {
  if (widget)
    gtk_widget_set_sensitive(UI_INTERNAL_WIDGET(widget), sensitive);
}

void ui_widget_set_text(uiWIDGET *widget, const char *text) {
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  const char *value = text ? text : "";
  if (!native)
    return;
  if (GTK_IS_LABEL(native))
    gtk_label_set_text(GTK_LABEL(native), value);
  else if (GTK_IS_EDITABLE(native))
    gtk_editable_set_text(GTK_EDITABLE(native), value);
  else if (GTK_IS_BUTTON(native))
    gtk_button_set_label(GTK_BUTTON(native), value);
  else if (GTK_IS_TEXT_VIEW(native)) {
    GtkTextBuffer *buffer =
        gtk_text_view_get_buffer(GTK_TEXT_VIEW(native));
    gtk_text_buffer_set_text(buffer, value, -1);
  }
}

bool ui_widget_get_text(const uiWIDGET *widget, char *out, size_t out_size) {
  if (!out || out_size == 0)
    return false;
  out[0] = '\0';
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  if (!native)
    return false;
  const char *text = NULL;
  char *owned = NULL;
  if (GTK_IS_LABEL(native))
    text = gtk_label_get_text(GTK_LABEL(native));
  else if (GTK_IS_EDITABLE(native))
    text = gtk_editable_get_text(GTK_EDITABLE(native));
  else if (GTK_IS_BUTTON(native))
    text = gtk_button_get_label(GTK_BUTTON(native));
  else if (GTK_IS_TEXT_VIEW(native)) {
    GtkTextBuffer *buffer =
        gtk_text_view_get_buffer(GTK_TEXT_VIEW(native));
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    owned = gtk_text_buffer_get_text(buffer, &start, &end, false);
    text = owned;
  }
  if (!text) {
    g_free(owned);
    return false;
  }
  g_strlcpy(out, text, out_size);
  g_free(owned);
  return true;
}

void ui_widget_set_active(uiWIDGET *widget, bool active) {
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  if (!native)
    return;
  if (GTK_IS_TOGGLE_BUTTON(native))
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(native), active);
  else if (GTK_IS_SWITCH(native))
    gtk_switch_set_active(GTK_SWITCH(native), active);
}

bool ui_widget_get_active(const uiWIDGET *widget) {
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  if (native && GTK_IS_TOGGLE_BUTTON(native))
    return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(native));
  if (native && GTK_IS_SWITCH(native))
    return gtk_switch_get_active(GTK_SWITCH(native));
  return false;
}

void ui_widget_set_int(uiWIDGET *widget, int value) {
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  if (!native)
    return;
  if (GTK_IS_SPIN_BUTTON(native))
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(native), (double)value);
  else if (GTK_IS_RANGE(native))
    gtk_range_set_value(GTK_RANGE(native), (double)value);
}

int ui_widget_get_int(const uiWIDGET *widget) {
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  if (native && GTK_IS_SPIN_BUTTON(native))
    return (int)llround(gtk_spin_button_get_value(GTK_SPIN_BUTTON(native)));
  if (native && GTK_IS_RANGE(native))
    return (int)llround(gtk_range_get_value(GTK_RANGE(native)));
  return 0;
}

void ui_widget_set_selected(uiWIDGET *widget, unsigned index) {
  if (widget && GTK_IS_DROP_DOWN(widget))
    gtk_drop_down_set_selected(GTK_DROP_DOWN(widget), index);
}

unsigned ui_widget_get_selected(const uiWIDGET *widget) {
  GtkWidget *native = UI_INTERNAL_WIDGET((uiWIDGET *)widget);
  if (!native || !GTK_IS_DROP_DOWN(native))
    return 0;
  guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(native));
  return selected == GTK_INVALID_LIST_POSITION ? 0 : selected;
}

void ui_widget_set_css_class(uiWIDGET *widget, const char *css_class) {
  if (widget && css_class && css_class[0])
    gtk_widget_add_css_class(UI_INTERNAL_WIDGET(widget), css_class);
}

void ui_widget_set_expand(uiWIDGET *widget, bool horizontal, bool vertical) {
  if (!widget)
    return;
  gtk_widget_set_hexpand(UI_INTERNAL_WIDGET(widget), horizontal);
  gtk_widget_set_vexpand(UI_INTERNAL_WIDGET(widget), vertical);
}

static void on_generic_clicked(GtkWidget *widget, gpointer userdata) {
  UiWidgetCallbackContext *context = userdata;
  if (context && context->callback)
    context->callback((uiWIDGET *)widget, context->userdata);
}

static void on_generic_changed(GtkWidget *widget, gpointer userdata) {
  UiWidgetCallbackContext *context = userdata;
  if (context && context->callback)
    context->callback((uiWIDGET *)widget, context->userdata);
}

static void on_generic_notified(GObject *object, GParamSpec *spec,
                                gpointer userdata) {
  (void)spec;
  UiWidgetCallbackContext *context = userdata;
  if (context && context->callback)
    context->callback((uiWIDGET *)object, context->userdata);
}

static UiWidgetCallbackContext *new_widget_callback(uiWidgetCallback callback,
                                                     void *userdata) {
  UiWidgetCallbackContext *context = g_new0(UiWidgetCallbackContext, 1);
  context->callback = callback;
  context->userdata = userdata;
  return context;
}

void ui_widget_connect_clicked(uiWIDGET *widget, uiWidgetCallback callback,
                               void *userdata) {
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  if (!native || !GTK_IS_BUTTON(native) || !callback)
    return;
  UiWidgetCallbackContext *context =
      new_widget_callback(callback, userdata);
  g_signal_connect_data(native, "clicked", G_CALLBACK(on_generic_clicked),
                        context, free_callback_context, 0);
}

void ui_widget_connect_changed(uiWIDGET *widget, uiWidgetCallback callback,
                               void *userdata) {
  GtkWidget *native = UI_INTERNAL_WIDGET(widget);
  if (!native || !callback)
    return;
  uiSLIDER *slider =
      g_object_get_data(G_OBJECT(native), "ui-slider");
  if (slider) {
    UiWidgetCallbackContext *range_context =
        new_widget_callback(callback, userdata);
    UiWidgetCallbackContext *entry_context =
        new_widget_callback(callback, userdata);
    g_signal_connect_data(slider->range, "value-changed",
                          G_CALLBACK(on_generic_changed), range_context,
                          free_callback_context, 0);
    g_signal_connect_data(G_OBJECT(slider->entry), "changed",
                          G_CALLBACK(on_generic_changed), entry_context,
                          free_callback_context, 0);
    return;
  }
  UiWidgetCallbackContext *context =
      new_widget_callback(callback, userdata);
  if (GTK_IS_TOGGLE_BUTTON(native))
    g_signal_connect_data(native, "toggled",
                          G_CALLBACK(on_generic_changed), context,
                          free_callback_context, 0);
  else if (GTK_IS_DROP_DOWN(native))
    g_signal_connect_data(native, "notify::selected",
                          G_CALLBACK(on_generic_notified), context,
                          free_callback_context, 0);
  else if (GTK_IS_SPIN_BUTTON(native) || GTK_IS_RANGE(native))
    g_signal_connect_data(native, "value-changed",
                          G_CALLBACK(on_generic_changed), context,
                          free_callback_context, 0);
  else if (GTK_IS_EDITABLE(native))
    g_signal_connect_data(native, "changed",
                          G_CALLBACK(on_generic_changed), context,
                          free_callback_context, 0);
  else if (GTK_IS_SWITCH(native))
    g_signal_connect_data(native, "notify::active",
                          G_CALLBACK(on_generic_notified), context,
                          free_callback_context, 0);
  else {
    g_free(context);
  }
}

bool ui_tree_has_staged(const uiWIDGET *root) {
  GtkWidget *native = UI_INTERNAL_WIDGET(root);
  if (!native || !gtk_widget_get_visible(native))
    return false;
  if (UI_IS_STAGED_WIDGET(native))
    return true;
  for (GtkWidget *child = gtk_widget_get_first_child(native); child;
       child = gtk_widget_get_next_sibling(child)) {
    if (ui_tree_has_staged((const uiWIDGET *)child))
      return true;
  }
  return false;
}

bool ui_tree_has_dirty(const uiWIDGET *root) {
  GtkWidget *native = UI_INTERNAL_WIDGET(root);
  if (!native || !gtk_widget_get_visible(native))
    return false;
  if (UI_IS_STAGED_WIDGET(native))
    return UI_STAGED_WIDGET(native)->dirty;
  for (GtkWidget *child = gtk_widget_get_first_child(native); child;
       child = gtk_widget_get_next_sibling(child)) {
    if (ui_tree_has_dirty((const uiWIDGET *)child))
      return true;
  }
  return false;
}

bool ui_tree_apply_dirty(uiWIDGET *root) {
  GtkWidget *native = UI_INTERNAL_WIDGET(root);
  if (!native || !gtk_widget_get_visible(native))
    return true;
  if (UI_IS_STAGED_WIDGET(native)) {
    if (UI_STAGED_WIDGET(native)->dirty)
      return ui_staged_widget_apply(root);
    return true;
  }
  bool all_ok = true;
  for (GtkWidget *child = gtk_widget_get_first_child(native); child;
       child = gtk_widget_get_next_sibling(child)) {
    if (!ui_tree_apply_dirty((uiWIDGET *)child))
      all_ok = false;
  }
  return all_ok;
}

void ui_tree_cancel_dirty(uiWIDGET *root) {
  GtkWidget *native = UI_INTERNAL_WIDGET(root);
  if (!native || !gtk_widget_get_visible(native))
    return;
  if (UI_IS_STAGED_WIDGET(native)) {
    if (UI_STAGED_WIDGET(native)->dirty)
      ui_staged_widget_cancel(root);
    return;
  }
  for (GtkWidget *child = gtk_widget_get_first_child(native); child;
       child = gtk_widget_get_next_sibling(child))
    ui_tree_cancel_dirty((uiWIDGET *)child);
}

void ui_tree_default_all(uiWIDGET *root) {
  GtkWidget *native = UI_INTERNAL_WIDGET(root);
  if (!native || !gtk_widget_get_visible(native))
    return;
  if (UI_IS_STAGED_WIDGET(native)) {
    ui_staged_widget_default(root);
    return;
  }
  for (GtkWidget *child = gtk_widget_get_first_child(native); child;
       child = gtk_widget_get_next_sibling(child))
    ui_tree_default_all((uiWIDGET *)child);
}

void ui_tree_connect_dirty(uiWIDGET *root, uiWidgetCallback callback,
                           void *userdata) {
  GtkWidget *native = UI_INTERNAL_WIDGET(root);
  if (!native || !callback)
    return;
  if (UI_IS_STAGED_WIDGET(native)) {
    ui_staged_widget_connect_dirty(root, callback, userdata);
    return;
  }
  for (GtkWidget *child = gtk_widget_get_first_child(native); child;
       child = gtk_widget_get_next_sibling(child))
    ui_tree_connect_dirty((uiWIDGET *)child, callback, userdata);
}