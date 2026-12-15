#ifndef GTK_API_INTERNAL_H
#define GTK_API_INTERNAL_H

#include "api_headers.h"

#include <adwaita.h>
#include <gio/gio.h>
#include <gtk/gtk.h>

#define UI_INTERNAL_WIDGET(ptr) ((GtkWidget *)(ptr))
#define UI_INTERNAL_WINDOW(ptr) ((GtkWindow *)(ptr))
#define UI_INTERNAL_APP(ptr) ((AdwApplication *)(ptr))

G_DECLARE_FINAL_TYPE(UiCurrentWidget, ui_current_widget, UI, CURRENT_WIDGET,
                     GtkBox)
G_DECLARE_FINAL_TYPE(UiStagedWidget, ui_staged_widget, UI, STAGED_WIDGET,
                     GtkBox)
G_DECLARE_FINAL_TYPE(UiImmediateWidget, ui_immediate_widget, UI,
                     IMMEDIATE_WIDGET, GtkBox)
G_DECLARE_FINAL_TYPE(UiDangerWidget, ui_danger_widget, UI, DANGER_WIDGET,
                     GtkBox)

#define UI_TYPE_CURRENT_WIDGET (ui_current_widget_get_type())
#define UI_TYPE_STAGED_WIDGET (ui_staged_widget_get_type())
#define UI_TYPE_IMMEDIATE_WIDGET (ui_immediate_widget_get_type())
#define UI_TYPE_DANGER_WIDGET (ui_danger_widget_get_type())

struct uiTimer {
  guint source_id;
  bool repeat;
  bool dispatching;
  bool removed;
  uiTimerCallback callback;
  void *userdata;
  uiDestroyCallback destroy;
};

struct uiSlider {
  GtkWidget *root;
  GtkRange *range;
  GtkEditable *entry;
  bool syncing;
};

GtkRange *ui_slider_native_range(const uiSLIDER *slider);
uiSLIDER *ui_slider_from_native_range(GtkRange *range);
bool ui_current_is_native(const uiWIDGET *widget);
bool ui_staged_is_native(const uiWIDGET *widget);
bool ui_immediate_is_native(const uiWIDGET *widget);
bool ui_danger_is_native(const uiWIDGET *widget);
UiStagedWidget *ui_staged_native(uiWIDGET *widget);
GtkWidget *ui_widget_native(uiWIDGET *widget);

#endif /* GTK_API_INTERNAL_H */
