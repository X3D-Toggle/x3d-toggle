#include "sni_windows_gtk.h"

#include "../core/popups.h"
#include "../core/widgets.h"

#include <gtk/gtk.h>

#define SNI_WIN_SLOTS 16
#define SNI_OP_EMERGENCY 140

typedef struct {
  sniWINDOWS_GTK *mgr;
  sniMENU_ID id;
  GtkWindow *win;
  char card_id[CARD_ID_MAX];
} sniWIN_SLOT;

struct sniWINDOWS_GTK {
  pgCTX ctx;
  sniWIN_SLOT slots[SNI_WIN_SLOTS];
  sniCONFIRM_HOOK emergency_hook;
  void *emergency_hook_data;
};

static void on_slot_destroy(GtkWidget *widget, gpointer userdata) {
  (void)widget;
  sniWIN_SLOT *slot = userdata;
  if (!slot)
    return;
  if (slot->card_id[0]) {
    widgets_destroy_standalone_card(slot->card_id);
    slot->card_id[0] = '\0';
  }
  slot->win = NULL;
}

static void on_standalone_apply(GtkButton *btn, gpointer userdata) {
  (void)btn;
  gtkWIDGET *card = userdata;
  if (card)
    (void)staged_apply(card);
}

static void on_standalone_cancel(GtkButton *btn, gpointer userdata) {
  (void)btn;
  gtkWIDGET *card = userdata;
  if (card)
    staged_cancel(card);
}

static void on_standalone_default(GtkButton *btn, gpointer userdata) {
  (void)btn;
  gtkWIDGET *card = userdata;
  if (card)
    staged_default(card);
}

static void on_pin_window_toggled(GtkToggleButton *btn, gpointer userdata) {
  GtkWindow *win = userdata;
  if (!win)
    return;
  bool pinned = gtk_toggle_button_get_active(btn) != FALSE;
  (void)window_apply_hints((gtkWINDOW *)win, pinned, false);
}

static void open_card_window(sniWINDOWS_GTK *mgr, sniMENU_ID id,
                             const char *title, const char *card_id) {
  if (!mgr || !mgr->ctx.cards || id <= 0 || id >= SNI_WIN_SLOTS)
    return;
  sniWIN_SLOT *slot = &mgr->slots[id];
  if (slot->win) {
    gtk_window_present(slot->win);
    return;
  }
  const cardSPEC *spec = cards_find(mgr->ctx.cards, card_id);
  if (!spec)
    return;

  GtkWidget *win = gtk_window_new();
  gtk_widget_add_css_class(win, "x3d-main-window");
  gtk_window_set_title(GTK_WINDOW(win), title);
  gtk_window_set_default_size(GTK_WINDOW(win), 760, 600);

  GtkWidget *header = gtk_header_bar_new();
  GtkWidget *pin = gtk_toggle_button_new();
  gtk_button_set_icon_name(GTK_BUTTON(pin), "view-pin-symbolic");
  gtk_widget_set_tooltip_text(pin, "Pin Window");
  g_signal_connect(pin, "toggled", G_CALLBACK(on_pin_window_toggled), win);
  gtk_header_bar_pack_end(GTK_HEADER_BAR(header), pin);
  gtk_window_set_titlebar(GTK_WINDOW(win), header);

  GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  gtk_widget_set_margin_start(vbox, 12);
  gtk_widget_set_margin_end(vbox, 12);
  gtk_widget_set_margin_top(vbox, 10);
  gtk_widget_set_margin_bottom(vbox, 12);

  pgCTX standalone_ctx = mgr->ctx;
  standalone_ctx.parent = (gtkWINDOW *)win;
  gtkWIDGET *card = widgets_build_standalone_card(&standalone_ctx, spec);

  GtkWidget *scroll = gtk_scrolled_window_new();
  gtk_widget_set_vexpand(scroll, TRUE);
  if (card)
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll),
                                  GTK_WIDGET(card));
  gtk_box_append(GTK_BOX(vbox), scroll);

  if (card && spec->mode == CARD_MODE_STAGED) {
    GtkWidget *cta = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(cta, GTK_ALIGN_END);
    GtkWidget *b_def = gtk_button_new_with_label("Default");
    GtkWidget *b_can = gtk_button_new_with_label("Cancel");
    GtkWidget *b_app = gtk_button_new_with_label("Apply");
    gtk_widget_add_css_class(b_app, "suggested-action");
    g_signal_connect(b_def, "clicked", G_CALLBACK(on_standalone_default), card);
    g_signal_connect(b_can, "clicked", G_CALLBACK(on_standalone_cancel), card);
    g_signal_connect(b_app, "clicked", G_CALLBACK(on_standalone_apply), card);
    gtk_box_append(GTK_BOX(cta), b_def);
    gtk_box_append(GTK_BOX(cta), b_can);
    gtk_box_append(GTK_BOX(cta), b_app);
    gtk_box_append(GTK_BOX(vbox), cta);
  }

  gtk_window_set_child(GTK_WINDOW(win), vbox);

  slot->mgr = mgr;
  slot->id = id;
  slot->win = GTK_WINDOW(win);
  snprintf(slot->card_id, sizeof(slot->card_id), "%s", card_id);
  g_signal_connect(win, "destroy", G_CALLBACK(on_slot_destroy), slot);
  gtk_window_present(slot->win);
}

static void on_emergency_choice(dialogCHOICE choice, void *userdata) {
  sniWINDOWS_GTK *mgr = userdata;
  if (!mgr || choice != DIALOG_CONFIRM || !mgr->ctx.ipc)
    return;
  (void)client_queue_command(mgr->ctx.ipc, SNI_OP_EMERGENCY,
                             "EMERGENCY OVERRIDE", NULL, NULL);
}

static void handle_emergency_override(sniWINDOWS_GTK *mgr) {
  if (!mgr || !mgr->ctx.ipc)
    return;
  if (mgr->emergency_hook) {
    if (mgr->emergency_hook(mgr->emergency_hook_data)) {
      (void)client_queue_command(mgr->ctx.ipc, SNI_OP_EMERGENCY,
                                 "EMERGENCY OVERRIDE", NULL, NULL);
    }
    return;
  }
  dialogACTION actions[] = {
      {"cancel", "Cancel", DIALOG_CANCEL, false, false},
      {"confirm", "Emergency Override", DIALOG_CONFIRM, false, true},
  };
  (void)dialog_choice(
      NULL, "Confirm Emergency Override",
      "Emergency Override resets all hardware and runtime states to stock "
      "defaults, returns CCD and CPPC control to native kernel drivers, and "
      "erases saved profiles.\n\nProceed with Emergency Override?",
      actions, 2, DIALOG_CANCEL, DIALOG_CANCEL, on_emergency_choice, mgr, NULL);
}

static void handle_dev_env(sniWINDOWS_GTK *mgr) {
  if (!mgr || !mgr->ctx.ipc)
    return;
  bool installed = sni_dev_env_installed() != 0;
  bool enabled = client_get_dev_enabled(mgr->ctx.ipc);
  if (!installed || !enabled) {
    dialogACTION actions[] = {
        {"close", "Close", DIALOG_CANCEL, false, false},
    };
    const char *body =
        !installed
            ? "The optional X3D Toggle Developer Environment package "
              "(x3d-toggle-dev) is not installed.\n\nInstall it with "
              "`sudo pacman -U x3d-toggle-dev-*.pkg.tar.zst` or "
              "`sudo make install-dev`, then enable Developer Options in Extras."
            : "Developer Options are currently disabled.\n\nEnable Developer "
              "Options under Extras to open the Developer Environment window.";
    (void)dialog_choice(NULL, "Developer Environment", body, actions, 1,
                        DIALOG_CANCEL, DIALOG_CANCEL, NULL, NULL, NULL);
    return;
  }
  open_card_window(mgr, SNI_MENU_DEV_ENV, "Developer Environment",
                   "clang-tidy");
}

sniWINDOWS_GTK *sni_windows_gtk_new(const pgCTX *ctx) {
  sniWINDOWS_GTK *mgr = calloc(1, sizeof(*mgr));
  if (!mgr)
    return NULL;
  if (ctx)
    mgr->ctx = *ctx;
  return mgr;
}

void sni_windows_gtk_free(sniWINDOWS_GTK *mgr) {
  if (!mgr)
    return;
  sni_windows_gtk_close_all(mgr);
  free(mgr);
}

void sni_windows_gtk_open(sniWINDOWS_GTK *mgr, sniMENU_ID id) {
  if (!mgr || !mgr->ctx.ipc)
    return;
  switch (id) {
  case SNI_MENU_CPU_DASHBOARD:
    popups_show_telemetry(NULL, mgr->ctx.ipc, TELEMETRY_CPU, NULL);
    break;
  case SNI_MENU_GPU_DASHBOARD:
    popups_show_telemetry(NULL, mgr->ctx.ipc, TELEMETRY_GPU, NULL);
    break;
  case SNI_MENU_AOD_DASHBOARD:
    popups_show_telemetry(NULL, mgr->ctx.ipc, TELEMETRY_AOD, NULL);
    break;
  case SNI_MENU_KERNEL_SETTINGS:
    open_card_window(mgr, id, "Kernel Settings", "kernel-settings");
    break;
  case SNI_MENU_NETWORK_SETTINGS:
    open_card_window(mgr, id, "Network Settings", "network-settings");
    break;
  case SNI_MENU_GAMES_LIST:
    popups_show_games_list(NULL, mgr->ctx.ipc);
    break;
  case SNI_MENU_PROFILES_MANAGER:
    popups_show_profile_mgmt(NULL, mgr->ctx.ipc);
    break;
  case SNI_MENU_IRQ_MAP:
    popups_show_topology_map(NULL, mgr->ctx.ipc);
    break;
  case SNI_MENU_DEV_ENV:
    handle_dev_env(mgr);
    break;
  case SNI_MENU_EMERGENCY_OVERRIDE:
    handle_emergency_override(mgr);
    break;
  default:
    break;
  }
}

void sni_windows_gtk_close_all(sniWINDOWS_GTK *mgr) {
  if (!mgr)
    return;
  for (int i = 0; i < SNI_WIN_SLOTS; i++) {
    if (mgr->slots[i].win) {
      GtkWindow *win = mgr->slots[i].win;
      mgr->slots[i].win = NULL;
      gtk_window_destroy(win);
    }
    if (mgr->slots[i].card_id[0]) {
      widgets_destroy_standalone_card(mgr->slots[i].card_id);
      mgr->slots[i].card_id[0] = '\0';
    }
  }
}

void sni_windows_gtk_set_emergency_confirm_hook(sniWINDOWS_GTK *mgr,
                                                sniCONFIRM_HOOK hook,
                                                void *userdata) {
  if (!mgr)
    return;
  mgr->emergency_hook = hook;
  mgr->emergency_hook_data = userdata;
}

bool sni_windows_gtk_has_open_target(const sniWINDOWS_GTK *mgr, sniMENU_ID id) {
  if (!mgr || id <= 0 || id >= SNI_WIN_SLOTS)
    return false;
  return mgr->slots[id].win != NULL;
}
