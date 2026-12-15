#ifndef GTK_API_INTERNAL_H
#define GTK_API_INTERNAL_H

#include "api_headers.h"

#include <adwaita.h>
#include <gio/gio.h>
#include <gtk/gtk.h>

typedef GtkBox gtkBOX;

#define UI_INTERNAL_WIDGET(ptr) ((GtkWidget *)(ptr))
#define UI_INTERNAL_WINDOW(ptr) ((GtkWindow *)(ptr))
#define UI_INTERNAL_APP(ptr) ((AdwApplication *)(ptr))

G_DECLARE_FINAL_TYPE(currentWIDGET, card_current, UI, CURRENT_WIDGET,
                     GtkBox)
G_DECLARE_FINAL_TYPE(stagedWIDGET, staged, UI, STAGED_WIDGET,
                     GtkBox)
G_DECLARE_FINAL_TYPE(immediateWIDGET, immediate, UI,
                     IMMEDIATE_WIDGET, GtkBox)
G_DECLARE_FINAL_TYPE(dangerWIDGET, danger, UI, DANGER_WIDGET,
                     GtkBox)

#define UI_TYPE_CURRENT_WIDGET (card_current_get_type())
#define UI_TYPE_STAGED_WIDGET (staged_get_type())
#define UI_TYPE_IMMEDIATE_WIDGET (immediate_get_type())
#define UI_TYPE_DANGER_WIDGET (danger_get_type())

struct timerSTATE_IMPL {
  guint source_id;
  bool repeat;
  bool dispatching;
  bool removed;
  timerCALLBACK callback;
  void *userdata;
  destroyCALLBACK destroy;
};

struct sliderSTATE_IMPL {
  GtkWidget *root;
  GtkRange *range;
  GtkEditable *entry;
  bool syncing;
};

GtkRange *control_slider_native_range(const sliderSTATE *slider);
sliderSTATE *control_slider_from_native_range(GtkRange *range);
bool card_current_is_native(const gtkWIDGET *widget);
bool staged_is_native(const gtkWIDGET *widget);
bool immediate_is_native(const gtkWIDGET *widget);
bool danger_is_native(const gtkWIDGET *widget);
stagedWIDGET *staged_native(gtkWIDGET *widget);
GtkWidget *widget_native(gtkWIDGET *widget);

#endif /* GTK_API_INTERNAL_H */
