#include "sni_layer_gtk.h"

#include <gtk/gtk.h>

enum {
  SNI_LAYER_TOP = 2,
  SNI_LAYER_OVERLAY = 3,
  SNI_EDGE_LEFT = 0,
  SNI_EDGE_RIGHT = 1,
  SNI_EDGE_TOP = 2,
  SNI_EDGE_BOTTOM = 3,
  SNI_KB_ON_DEMAND = 2
};

typedef gboolean (*fn_layer_is_supported)(void);
typedef void (*fn_layer_init_for_window)(GtkWindow *window);
typedef void (*fn_layer_set_layer)(GtkWindow *window, int layer);
typedef void (*fn_layer_set_anchor)(GtkWindow *window, int edge,
                                    gboolean anchor);
typedef void (*fn_layer_set_margin)(GtkWindow *window, int edge, int margin);
typedef void (*fn_layer_set_exclusive_zone)(GtkWindow *window, int zone);
typedef void (*fn_layer_set_keyboard_mode)(GtkWindow *window, int mode);
typedef void (*fn_layer_set_namespace)(GtkWindow *window, const char *ns);

static struct {
  bool probed;
  bool available;
  fn_layer_is_supported is_supported;
  fn_layer_init_for_window init_for_window;
  fn_layer_set_layer set_layer;
  fn_layer_set_anchor set_anchor;
  fn_layer_set_margin set_margin;
  fn_layer_set_exclusive_zone set_exclusive_zone;
  fn_layer_set_keyboard_mode set_keyboard_mode;
  fn_layer_set_namespace set_namespace;
} g_layer_api;

static void probe_layer_shell(void) {
  if (g_layer_api.probed)
    return;
  g_layer_api.probed = true;

  void *handle = dlopen("libgtk4-layer-shell.so.0", RTLD_LAZY | RTLD_LOCAL);
  if (!handle)
    return;

  *(void **)(&g_layer_api.is_supported) =
      dlsym(handle, "gtk_layer_is_supported");
  *(void **)(&g_layer_api.init_for_window) =
      dlsym(handle, "gtk_layer_init_for_window");
  *(void **)(&g_layer_api.set_layer) = dlsym(handle, "gtk_layer_set_layer");
  *(void **)(&g_layer_api.set_anchor) = dlsym(handle, "gtk_layer_set_anchor");
  *(void **)(&g_layer_api.set_margin) = dlsym(handle, "gtk_layer_set_margin");
  *(void **)(&g_layer_api.set_exclusive_zone) =
      dlsym(handle, "gtk_layer_set_exclusive_zone");
  *(void **)(&g_layer_api.set_keyboard_mode) =
      dlsym(handle, "gtk_layer_set_keyboard_mode");
  *(void **)(&g_layer_api.set_namespace) =
      dlsym(handle, "gtk_layer_set_namespace");

  g_layer_api.available = g_layer_api.is_supported &&
                          g_layer_api.init_for_window &&
                          g_layer_api.set_layer && g_layer_api.set_anchor &&
                          g_layer_api.set_margin &&
                          g_layer_api.set_exclusive_zone &&
                          g_layer_api.set_keyboard_mode;
}

bool sni_layer_configure_window(void *gtk_window, const char *ns,
                                const sniPANEL_GEOMETRY *geom) {
  if (!gtk_window)
    return false;
  GtkWindow *win = GTK_WINDOW(gtk_window);
  gtk_window_set_decorated(win, FALSE);
  gtk_window_set_resizable(win, TRUE);

  probe_layer_shell();
  if (!g_layer_api.available || !g_layer_api.is_supported())
    return false;

  sniPANEL_EDGE edge = geom ? geom->edge : SNI_PANEL_BOTTOM;
  int edge_margin = 4;
  int excl_zone = 0;
  if (geom && geom->from_plasma && geom->any_non_exclusive &&
      geom->thickness > 0) {
    excl_zone = -1;
    edge_margin = geom->thickness + (geom->floating ? 8 : 0) + 4;
  }

  g_layer_api.init_for_window(win);
  g_layer_api.set_layer(win, SNI_LAYER_TOP);
  g_layer_api.set_anchor(win, SNI_EDGE_TOP, FALSE);
  g_layer_api.set_anchor(win, SNI_EDGE_BOTTOM, FALSE);
  g_layer_api.set_anchor(win, SNI_EDGE_LEFT, FALSE);
  g_layer_api.set_anchor(win, SNI_EDGE_RIGHT, FALSE);
  g_layer_api.set_margin(win, SNI_EDGE_TOP, 0);
  g_layer_api.set_margin(win, SNI_EDGE_BOTTOM, 0);
  g_layer_api.set_margin(win, SNI_EDGE_LEFT, 0);
  g_layer_api.set_margin(win, SNI_EDGE_RIGHT, 0);

  switch (edge) {
  case SNI_PANEL_TOP:
    g_layer_api.set_anchor(win, SNI_EDGE_TOP, TRUE);
    g_layer_api.set_anchor(win, SNI_EDGE_RIGHT, TRUE);
    g_layer_api.set_margin(win, SNI_EDGE_TOP, edge_margin);
    g_layer_api.set_margin(win, SNI_EDGE_RIGHT, 8);
    break;
  case SNI_PANEL_LEFT:
    g_layer_api.set_anchor(win, SNI_EDGE_BOTTOM, TRUE);
    g_layer_api.set_anchor(win, SNI_EDGE_LEFT, TRUE);
    g_layer_api.set_margin(win, SNI_EDGE_LEFT, edge_margin);
    g_layer_api.set_margin(win, SNI_EDGE_BOTTOM, 8);
    break;
  case SNI_PANEL_RIGHT:
    g_layer_api.set_anchor(win, SNI_EDGE_BOTTOM, TRUE);
    g_layer_api.set_anchor(win, SNI_EDGE_RIGHT, TRUE);
    g_layer_api.set_margin(win, SNI_EDGE_RIGHT, edge_margin);
    g_layer_api.set_margin(win, SNI_EDGE_BOTTOM, 8);
    break;
  case SNI_PANEL_BOTTOM:
  default:
    g_layer_api.set_anchor(win, SNI_EDGE_BOTTOM, TRUE);
    g_layer_api.set_anchor(win, SNI_EDGE_RIGHT, TRUE);
    g_layer_api.set_margin(win, SNI_EDGE_BOTTOM, edge_margin);
    g_layer_api.set_margin(win, SNI_EDGE_RIGHT, 8);
    break;
  }

  g_layer_api.set_exclusive_zone(win, excl_zone);
  g_layer_api.set_keyboard_mode(win, SNI_KB_ON_DEMAND);
  if (g_layer_api.set_namespace && ns && ns[0])
    g_layer_api.set_namespace(win, ns);
  return true;
}
