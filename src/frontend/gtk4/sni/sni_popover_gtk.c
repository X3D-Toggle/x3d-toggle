#include "sni_popover_gtk.h"

#include "error.h"
#include "sni_layer_gtk.h"

#include <gtk/gtk.h>

#define SNI_POPOVER_POLL_MS 1500
#define SNI_SLIDER_DEBOUNCE_MS 200
#define SNI_OP_IRQ_STATUS 141
#define SNI_OP_PROFILE_LIST 142
#define SNI_OP_CONTROL_CMD 143

typedef struct {
  sniPOPOVER_GTK *pop;
  sniSLIDER_ID id;
  GtkScale *scale;
  GtkLabel *val_label;
  guint debounce_id;
  bool dragging;
  int last_committed;
} sniGTK_SLIDER;

struct sniPOPOVER_GTK {
  guiIPC *ipc;
  sniPOPOVER_CALLBACKS callbacks;
  GtkWindow *win;
  guint poll_timer_id;

  /* Header */
  GtkMenuButton *more_btn;
  GtkToggleButton *pin_btn;

  /* Native GTK4 stack switcher tabs */
  GtkStackSwitcher *tab_switcher;
  GtkStack *stack;
  GtkStackPage *adv_page;

  /* Master + compact status */
  GtkToggleButton *master_toggle;
  GtkLabel *status_summary;
  char svc_text[64];
  char hw_text[64];
  char irq_text[64];

  /* Tab 1 controls */
  GtkDropDown *dd_detection;
  GtkDropDown *dd_fallback;
  GtkDropDown *dd_state;
  GtkToggleButton *tb_watch_mode;
  GtkToggleButton *tb_ebpf;
  GtkDropDown *dd_driver;
  GtkDropDown *dd_governor;
  GtkDropDown *dd_epp;
  GtkToggleButton *tb_pbo;
  GtkDropDown *dd_run_policy;
  GtkDropDown *dd_profile;

  /* Tab 2 controls */
  GtkExpander *irq_expander;
  GtkDropDown *dd_affinity;
  GtkToggleButton *tb_irq_enable;
  GtkToggleButton *tb_irq_nvme;
  GtkToggleButton *tb_irq_nic;
  GtkToggleButton *tb_irq_gpu;
  GtkToggleButton *tb_irq_usb;
  GtkToggleButton *tb_irq_audio;

  /* Footer */
  GtkToggleButton *tb_autostart;
  GtkToggleButton *tb_systemd_unit;

  sniGTK_SLIDER sliders[SNI_SLIDER_COUNT];
  char profile_names[32][64];
  size_t profile_count;

  sniTHEME_MODE theme_mode;
  bool has_synced_theme_mode;
  bool pinned;
  bool syncing;
  bool irq_active;
  int child_popup_open_count;
  bool destroyed;
};

static const char *const k_detect_labels[] = {"Strict", "Loose", NULL};
static const char *const k_detect_vals[] = {"1", "2", NULL};
static const char *const k_fallback_labels[] = {"Default", "Cache", "Frequency",
                                                "Dual", NULL};
static const char *const k_fallback_vals[] = {"default", "cache", "frequency",
                                              "dual", NULL};
static const char *const k_state_labels[] = {"Default", "Auto", "Manual", NULL};
static const char *const k_state_vals[] = {"default", "auto", "manual", NULL};
static const char *const k_driver_vals[] = {"active", "passive", "guided",
                                            NULL};
static const char *const k_gov_vals[] = {"performance", "powersave",
                                         "schedutil",   "ondemand",
                                         "conservative", "userspace", NULL};
static const char *const k_epp_vals[] = {"performance", "balance_performance",
                                         "balance_power", "power", NULL};
static const char *const k_policy_labels[] = {"Gaming", "Unrestricted",
                                              "Frequency", "Workstation", NULL};
static const char *const k_policy_vals[] = {"gaming", "unrestricted",
                                            "frequency", "workstation", NULL};
static const char *const k_aff_labels[] = {"Automatic", "By Die", "Manual",
                                           NULL};
static const char *const k_aff_vals[] = {"0", "1", "2", NULL};

static void format_slider_label(const sniSLIDER_SPEC *spec, int value,
                                char *out, size_t out_sz) {
  if (!spec || !spec->unit || !spec->unit[0])
    snprintf(out, out_sz, "%d", value);
  else
    snprintf(out, out_sz, "%d %s", value, spec->unit);
}

static void dispatch_cmd(sniPOPOVER_GTK *pop, const char *cmd) {
  if (!pop || !pop->ipc || !cmd || !cmd[0])
    return;
  (void)client_queue_command(pop->ipc, SNI_OP_CONTROL_CMD, cmd, NULL, NULL);
}

static void update_status_line(sniPOPOVER_GTK *pop) {
  if (!pop || !pop->status_summary)
    return;
  char line[224];
  snprintf(line, sizeof(line), "Service: %s  •  Mode: %s  •  IRQ: %s",
           pop->svc_text[0] ? pop->svc_text : "Offline",
           pop->hw_text[0] ? pop->hw_text : "Unknown",
           pop->irq_text[0] ? pop->irq_text : "Disabled");
  gtk_label_set_text(pop->status_summary, line);
}

static void on_child_popover_visible(GObject *obj, GParamSpec *pspec,
                                     gpointer userdata) {
  (void)pspec;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->destroyed)
    return;
  bool visible = gtk_widget_get_visible(GTK_WIDGET(obj)) != FALSE;
  sni_popover_gtk_notify_child_popup(pop, visible);
}

static void watch_dropdown_popovers(sniPOPOVER_GTK *pop, GtkWidget *widget) {
  if (!pop || !widget)
    return;
  for (GtkWidget *child = gtk_widget_get_first_child(widget); child;
       child = gtk_widget_get_next_sibling(child)) {
    if (GTK_IS_POPOVER(child)) {
      g_signal_connect(child, "notify::visible",
                       G_CALLBACK(on_child_popover_visible), pop);
    }
    watch_dropdown_popovers(pop, child);
  }
}

static GtkWidget *make_section_label(const char *text) {
  GtkWidget *lbl = gtk_label_new(text);
  gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
  gtk_widget_add_css_class(lbl, "heading");
  return lbl;
}

static GtkWidget *make_form_row(const char *label, GtkWidget *control) {
  GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  GtkWidget *lbl = gtk_label_new(label);
  gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
  gtk_widget_set_hexpand(lbl, TRUE);
  gtk_widget_set_hexpand(control, TRUE);
  gtk_box_append(GTK_BOX(row), lbl);
  gtk_box_append(GTK_BOX(row), control);
  return row;
}

static void set_dropdown_by_val(GtkDropDown *dd, const char *const *vals,
                                const char *target) {
  if (!dd || !vals || !target || !target[0])
    return;
  for (guint i = 0; vals[i] != NULL; i++) {
    if (strcasecmp(vals[i], target) == 0) {
      gtk_drop_down_set_selected(dd, i);
      return;
    }
  }
}

static void update_irq_expander_label(sniPOPOVER_GTK *pop) {
  if (!pop || !pop->irq_expander)
    return;
  gtk_expander_set_label(pop->irq_expander,
                         pop->irq_active ? "IRQ Subsystem  •  Active"
                                         : "IRQ Subsystem  •  Disabled");
}

static void commit_slider(sniPOPOVER_GTK *pop, sniSLIDER_ID id, int value) {
  if (!pop || id < 0 || id >= SNI_SLIDER_COUNT)
    return;
  int peer_up = (int)gtk_range_get_value(
      GTK_RANGE(pop->sliders[SNI_SLIDER_HYST_UP].scale));
  int peer_down = (int)gtk_range_get_value(
      GTK_RANGE(pop->sliders[SNI_SLIDER_HYST_DOWN].scale));

  char cmd[128] = {0};
  if (sni_build_slider_cmd(id, value, peer_up, peer_down, cmd, sizeof(cmd)) !=
      ERR_SUCCESS) {
    sniGTK_SLIDER *row = &pop->sliders[id];
    const sniSLIDER_SPEC *spec = sni_slider_spec(id);
    bool prev = pop->syncing;
    pop->syncing = true;
    gtk_range_set_value(GTK_RANGE(row->scale), (double)row->last_committed);
    char txt[32];
    format_slider_label(spec, row->last_committed, txt, sizeof(txt));
    gtk_label_set_text(row->val_label, txt);
    pop->syncing = prev;
    return;
  }
  pop->sliders[id].last_committed = value;
  dispatch_cmd(pop, cmd);
}

static gboolean on_slider_debounce(gpointer userdata) {
  sniGTK_SLIDER *row = userdata;
  if (!row || !row->pop || row->pop->destroyed)
    return G_SOURCE_REMOVE;
  row->debounce_id = 0;
  if (!row->pop->syncing && !row->dragging) {
    int v = (int)lround(gtk_range_get_value(GTK_RANGE(row->scale)));
    commit_slider(row->pop, row->id, v);
  }
  return G_SOURCE_REMOVE;
}

static void on_slider_value_changed(GtkRange *range, gpointer userdata) {
  sniGTK_SLIDER *row = userdata;
  if (!row || !row->pop)
    return;
  const sniSLIDER_SPEC *spec = sni_slider_spec(row->id);
  int v = (int)lround(gtk_range_get_value(range));
  char txt[32];
  format_slider_label(spec, v, txt, sizeof(txt));
  gtk_label_set_text(row->val_label, txt);
  if (row->pop->syncing || row->dragging)
    return;
  if (row->debounce_id != 0)
    g_source_remove(row->debounce_id);
  row->debounce_id =
      g_timeout_add(SNI_SLIDER_DEBOUNCE_MS, on_slider_debounce, row);
}

static void on_slider_pressed(GtkGestureClick *gesture, gint n_press, gdouble x,
                              gdouble y, gpointer userdata) {
  (void)gesture;
  (void)n_press;
  (void)x;
  (void)y;
  sniGTK_SLIDER *row = userdata;
  if (!row)
    return;
  row->dragging = true;
  if (row->debounce_id != 0) {
    g_source_remove(row->debounce_id);
    row->debounce_id = 0;
  }
}

static void on_slider_released(GtkGestureClick *gesture, gint n_press,
                               gdouble x, gdouble y, gpointer userdata) {
  (void)gesture;
  (void)n_press;
  (void)x;
  (void)y;
  sniGTK_SLIDER *row = userdata;
  if (!row || !row->pop)
    return;
  row->dragging = false;
  if (row->debounce_id != 0) {
    g_source_remove(row->debounce_id);
    row->debounce_id = 0;
  }
  if (!row->pop->syncing) {
    int v = (int)lround(gtk_range_get_value(GTK_RANGE(row->scale)));
    commit_slider(row->pop, row->id, v);
  }
}

static GtkWidget *build_slider_row(sniPOPOVER_GTK *pop, sniSLIDER_ID id) {
  const sniSLIDER_SPEC *spec = sni_slider_spec(id);
  sniGTK_SLIDER *row = &pop->sliders[id];
  row->pop = pop;
  row->id = id;
  row->last_committed = spec->default_value;

  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
  GtkWidget *lbl = gtk_label_new(spec->label);
  gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
  gtk_box_append(GTK_BOX(box), lbl);

  GtkWidget *ctrl_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  GtkWidget *scale = gtk_scale_new_with_range(
      GTK_ORIENTATION_HORIZONTAL, (double)spec->minimum, (double)spec->maximum,
      (double)spec->step);
  gtk_scale_set_draw_value(GTK_SCALE(scale), FALSE);
  gtk_range_set_value(GTK_RANGE(scale), (double)spec->default_value);
  gtk_widget_set_hexpand(scale, TRUE);
  row->scale = GTK_SCALE(scale);

  char init_txt[32];
  format_slider_label(spec, spec->default_value, init_txt, sizeof(init_txt));
  GtkWidget *val = gtk_label_new(init_txt);
  gtk_label_set_xalign(GTK_LABEL(val), 1.0f);
  gtk_widget_set_size_request(val, 46, -1);
  row->val_label = GTK_LABEL(val);

  g_signal_connect(scale, "value-changed", G_CALLBACK(on_slider_value_changed),
                   row);
  GtkGesture *click = gtk_gesture_click_new();
  gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(click),
                                             GTK_PHASE_CAPTURE);
  g_signal_connect(click, "pressed", G_CALLBACK(on_slider_pressed), row);
  g_signal_connect(click, "released", G_CALLBACK(on_slider_released), row);
  gtk_widget_add_controller(scale, GTK_EVENT_CONTROLLER(click));

  gtk_box_append(GTK_BOX(ctrl_row), scale);
  gtk_box_append(GTK_BOX(ctrl_row), val);
  gtk_box_append(GTK_BOX(box), ctrl_row);
  return box;
}

/* Control callbacks */
static void on_master_toggled(GtkToggleButton *btn, gpointer userdata) {
  sniPOPOVER_GTK *pop = userdata;
  if (!pop)
    return;
  bool on = gtk_toggle_button_get_active(btn) != FALSE;
  gtk_button_set_label(GTK_BUTTON(btn), on ? "Active" : "Disabled");
  if (pop->syncing)
    return;
  dispatch_cmd(pop, sni_master_command(on ? 1 : 0));
}

static void on_pin_toggled(GtkToggleButton *btn, gpointer userdata) {
  sniPOPOVER_GTK *pop = userdata;
  if (!pop)
    return;
  pop->pinned = gtk_toggle_button_get_active(btn) != FALSE;
}

static void on_configure_clicked(GtkButton *btn, gpointer userdata) {
  (void)btn;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop)
    return;
  if (!pop->pinned)
    sni_popover_gtk_hide(pop);
  if (pop->callbacks.on_launch_ux)
    pop->callbacks.on_launch_ux(pop->callbacks.userdata);
}

static void on_more_reload(GtkButton *btn, gpointer userdata) {
  (void)btn;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop)
    return;
  gtk_menu_button_popdown(pop->more_btn);
  dispatch_cmd(pop, "CONFIG_SYNC");
}

static void on_more_dry_run(GtkButton *btn, gpointer userdata) {
  (void)btn;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop)
    return;
  gtk_menu_button_popdown(pop->more_btn);
  if (pop->callbacks.on_open_dry_run)
    pop->callbacks.on_open_dry_run(pop->callbacks.userdata);
}

static void on_more_sni_style(GtkButton *btn, gpointer userdata) {
  (void)btn;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop)
    return;
  gtk_menu_button_popdown(pop->more_btn);
  if (pop->callbacks.on_open_sni_style)
    pop->callbacks.on_open_sni_style(pop->callbacks.userdata);
}

static void on_more_docs(GtkButton *btn, gpointer userdata) {
  (void)btn;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop)
    return;
  gtk_menu_button_popdown(pop->more_btn);
  if (pop->callbacks.on_open_docs)
    pop->callbacks.on_open_docs(pop->callbacks.userdata);
}

static void on_dd_detection(GObject *obj, GParamSpec *pspec,
                            gpointer userdata) {
  (void)pspec;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->syncing)
    return;
  guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(obj));
  if (idx < 2) {
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "SET_CONFIG DETECTION_LEVEL %s",
             k_detect_vals[idx]);
    dispatch_cmd(pop, cmd);
  }
}

static void on_dd_fallback(GObject *obj, GParamSpec *pspec, gpointer userdata) {
  (void)pspec;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->syncing)
    return;
  guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(obj));
  if (idx < 4) {
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "SET_CONFIG FALLBACK_PROFILE %s",
             k_fallback_vals[idx]);
    dispatch_cmd(pop, cmd);
  }
}

static void on_dd_state(GObject *obj, GParamSpec *pspec, gpointer userdata) {
  (void)pspec;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->syncing)
    return;
  guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(obj));
  if (idx < 3) {
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "SET_RUNTIME %s", k_state_vals[idx]);
    dispatch_cmd(pop, cmd);
  }
}

static void on_dd_driver(GObject *obj, GParamSpec *pspec, gpointer userdata) {
  (void)pspec;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->syncing)
    return;
  guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(obj));
  if (idx < 3) {
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "SET_PSTATE %s", k_driver_vals[idx]);
    dispatch_cmd(pop, cmd);
  }
}

static void on_dd_governor(GObject *obj, GParamSpec *pspec, gpointer userdata) {
  (void)pspec;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->syncing)
    return;
  guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(obj));
  if (idx < 6) {
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "SET_GOVERNOR %s", k_gov_vals[idx]);
    dispatch_cmd(pop, cmd);
  }
}

static void on_dd_epp(GObject *obj, GParamSpec *pspec, gpointer userdata) {
  (void)pspec;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->syncing)
    return;
  guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(obj));
  if (idx < 4) {
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "SET_EPP %s", k_epp_vals[idx]);
    dispatch_cmd(pop, cmd);
  }
}

static void on_dd_policy(GObject *obj, GParamSpec *pspec, gpointer userdata) {
  (void)pspec;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->syncing)
    return;
  guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(obj));
  if (idx < 4) {
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "SET_CONFIG PROCESS_DEFAULT_POLICY %s",
             k_policy_vals[idx]);
    dispatch_cmd(pop, cmd);
  }
}

static void on_dd_profile(GObject *obj, GParamSpec *pspec, gpointer userdata) {
  (void)pspec;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->syncing)
    return;
  guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(obj));
  if (idx > 0 && (size_t)(idx - 1) < pop->profile_count) {
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "PROFILE load %s", pop->profile_names[idx - 1]);
    dispatch_cmd(pop, cmd);
  }
}

static void on_dd_affinity(GObject *obj, GParamSpec *pspec, gpointer userdata) {
  (void)pspec;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->syncing)
    return;
  guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(obj));
  if (idx < 3) {
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "SET_CONFIG AFFINITY_LEVEL %s", k_aff_vals[idx]);
    dispatch_cmd(pop, cmd);
  }
}

static void on_config_toggle(GtkToggleButton *btn, gpointer userdata) {
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->syncing)
    return;
  const char *key = g_object_get_data(G_OBJECT(btn), "sni-cfg-key");
  if (!key)
    return;
  bool on = gtk_toggle_button_get_active(btn) != FALSE;
  char cmd[64];
  if (strcmp(key, "SET_BOOST") == 0)
    snprintf(cmd, sizeof(cmd), "SET_BOOST %s", on ? "on" : "off");
  else if (strcmp(key, "SYSTEMD_UNIT") == 0)
    snprintf(cmd, sizeof(cmd), "%s",
             sni_lifecycle_command(SNI_LIFECYCLE_SYSTEMD_UNIT, on ? 1 : 0));
  else
    snprintf(cmd, sizeof(cmd), "SET_CONFIG %s %d", key, on ? 1 : 0);
  dispatch_cmd(pop, cmd);
}

static void on_lifecycle_clicked(GtkButton *btn, gpointer userdata) {
  sniPOPOVER_GTK *pop = userdata;
  if (!pop)
    return;
  const char *cmd = g_object_get_data(G_OBJECT(btn), "sni-lc-cmd");
  if (cmd)
    dispatch_cmd(pop, cmd);
}

static void on_autostart_toggled(GtkToggleButton *btn, gpointer userdata) {
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->syncing)
    return;
  bool on = gtk_toggle_button_get_active(btn) != FALSE;
  if (sni_autostart_set_enabled(NULL, on ? 1 : 0, "gtk4") != ERR_SUCCESS) {
    bool prev = pop->syncing;
    pop->syncing = true;
    gtk_toggle_button_set_active(btn, sni_autostart_is_enabled(NULL) != 0);
    pop->syncing = prev;
    return;
  }
  if (pop->ipc && !client_busy(pop->ipc))
    (void)client_queue_poll(pop->ipc, NULL, NULL);
}

/* Polling callbacks */
static void on_profile_list_result(const clientJOB_RESULT *result,
                                   void *userdata) {
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->destroyed || !result || result->error != ERR_SUCCESS)
    return;
  pop->profile_count =
      sni_parse_profile_list(result->response, pop->profile_names, 32);
  const char *items[34];
  items[0] = "(Select Profile)";
  for (size_t i = 0; i < pop->profile_count; i++)
    items[i + 1] = pop->profile_names[i];
  items[pop->profile_count + 1] = NULL;
  bool prev = pop->syncing;
  pop->syncing = true;
  GtkStringList *model = gtk_string_list_new(items);
  gtk_drop_down_set_model(pop->dd_profile, G_LIST_MODEL(model));
  g_object_unref(model);
  pop->syncing = prev;
}

static void on_irq_status_result(const clientJOB_RESULT *result,
                                 void *userdata) {
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->destroyed || !result)
    return;
  if (result->error == ERR_SUCCESS) {
    sniSTATE tmp;
    sni_state_init(&tmp);
    sni_state_update(&tmp, NULL, result->response);
    pop->irq_active = tmp.irq_active != 0;
    snprintf(pop->irq_text, sizeof(pop->irq_text), "%s", tmp.irq_chip);
    update_status_line(pop);
    update_irq_expander_label(pop);
  }
  if (pop->ipc && !client_busy(pop->ipc)) {
    (void)client_queue_command(pop->ipc, SNI_OP_PROFILE_LIST, "PROFILE list",
                               on_profile_list_result, pop);
  }
}

static void trigger_popover_poll(sniPOPOVER_GTK *pop) {
  if (!pop || pop->destroyed || !pop->ipc)
    return;
  if (!client_busy(pop->ipc)) {
    (void)client_queue_poll(pop->ipc, NULL, NULL);
  }
  (void)client_queue_command(pop->ipc, SNI_OP_IRQ_STATUS, "IRQ_STATUS",
                             on_irq_status_result, pop);
}

static gboolean on_poll_tick(gpointer userdata) {
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->destroyed || !gtk_widget_get_visible(GTK_WIDGET(pop->win))) {
    if (pop)
      pop->poll_timer_id = 0;
    return G_SOURCE_REMOVE;
  }
  trigger_popover_poll(pop);
  return G_SOURCE_CONTINUE;
}

static void on_popover_map(GtkWidget *widget, gpointer userdata) {
  (void)widget;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->destroyed)
    return;
  if (pop->tb_autostart) {
    bool prev = pop->syncing;
    pop->syncing = true;
    gtk_toggle_button_set_active(pop->tb_autostart,
                                 sni_autostart_is_enabled(NULL) != 0);
    pop->syncing = prev;
  }
  trigger_popover_poll(pop);
  if (pop->poll_timer_id == 0)
    pop->poll_timer_id = g_timeout_add(SNI_POPOVER_POLL_MS, on_poll_tick, pop);
}

static void on_popover_unmap(GtkWidget *widget, gpointer userdata) {
  (void)widget;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop)
    return;
  if (pop->poll_timer_id != 0) {
    g_source_remove(pop->poll_timer_id);
    pop->poll_timer_id = 0;
  }
}

static void on_window_is_active(GObject *obj, GParamSpec *pspec,
                                gpointer userdata) {
  (void)pspec;
  sniPOPOVER_GTK *pop = userdata;
  if (!pop || pop->destroyed)
    return;
  if (!gtk_window_is_active(GTK_WINDOW(obj)))
    sni_popover_gtk_try_dismiss(pop);
}

static gboolean on_key_pressed(GtkEventControllerKey *ctrl, guint keyval,
                               guint keycode, GdkModifierType state,
                               gpointer userdata) {
  (void)ctrl;
  (void)keycode;
  (void)state;
  sniPOPOVER_GTK *pop = userdata;
  if (keyval == GDK_KEY_Escape) {
    sni_popover_gtk_try_dismiss(pop);
    return TRUE;
  }
  return FALSE;
}

static GtkWidget *make_cfg_toggle(sniPOPOVER_GTK *pop, const char *label,
                                  const char *cfg_key) {
  GtkWidget *btn = gtk_toggle_button_new_with_label(label);
  gtk_widget_set_hexpand(btn, TRUE);
  g_object_set_data(G_OBJECT(btn), "sni-cfg-key", (gpointer)cfg_key);
  g_signal_connect(btn, "toggled", G_CALLBACK(on_config_toggle), pop);
  return btn;
}

sniPOPOVER_GTK *sni_popover_gtk_new(guiIPC *ipc,
                                    const sniPOPOVER_CALLBACKS *callbacks) {
  sniPOPOVER_GTK *pop = calloc(1, sizeof(*pop));
  if (!pop)
    return NULL;
  pop->ipc = ipc;
  if (callbacks)
    pop->callbacks = *callbacks;
  snprintf(pop->svc_text, sizeof(pop->svc_text), "Offline");
  snprintf(pop->hw_text, sizeof(pop->hw_text), "Unknown");
  snprintf(pop->irq_text, sizeof(pop->irq_text), "Disabled");

  GtkWidget *win = gtk_window_new();
  pop->win = GTK_WINDOW(win);
  gtk_window_set_title(pop->win, "X3D Toggle");
  gtk_widget_set_size_request(win, 340, 360);
  gtk_window_set_default_size(pop->win, 410, 560);
  gtk_window_set_hide_on_close(pop->win, TRUE);

  pop->theme_mode = sni_config_load_theme_mode(NULL);
  sni_popover_gtk_set_theme_mode(pop, pop->theme_mode);

  sniPANEL_GEOMETRY geom;
  sni_detect_panel_geometry(0, 0, 0, 0, &geom);
  (void)sni_layer_configure_window(pop->win, "dock", &geom);

  GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

  /* A. Native Header Row */
  GtkWidget *title_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
  gtk_widget_set_margin_start(title_row, 14);
  gtk_widget_set_margin_end(title_row, 10);
  gtk_widget_set_margin_top(title_row, 8);
  gtk_widget_set_margin_bottom(title_row, 6);

  GtkWidget *title_lbl = gtk_label_new("X3D Toggle");
  gtk_label_set_xalign(GTK_LABEL(title_lbl), 0.0f);
  gtk_widget_set_hexpand(title_lbl, TRUE);
  gtk_widget_add_css_class(title_lbl, "title-4");
  gtk_box_append(GTK_BOX(title_row), title_lbl);

  GtkWidget *more_btn = gtk_menu_button_new();
  pop->more_btn = GTK_MENU_BUTTON(more_btn);
  gtk_widget_add_css_class(more_btn, "flat");
  gtk_menu_button_set_icon_name(pop->more_btn, "open-menu-symbolic");
  gtk_widget_set_tooltip_text(more_btn, "More Actions");
  GtkWidget *more_pop = gtk_popover_new();
  GtkWidget *more_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
  GtkWidget *b_reload = gtk_button_new_with_label("Reload Daemon Config");
  GtkWidget *b_dry = gtk_button_new_with_label("Hardware Dry Run");
  GtkWidget *b_style = gtk_button_new_with_label("SNI Theme & Tooltip");
  GtkWidget *b_docs = gtk_button_new_with_label("Documentation");
  gtk_widget_add_css_class(b_reload, "flat");
  gtk_widget_add_css_class(b_dry, "flat");
  gtk_widget_add_css_class(b_style, "flat");
  gtk_widget_add_css_class(b_docs, "flat");
  g_signal_connect(b_reload, "clicked", G_CALLBACK(on_more_reload), pop);
  g_signal_connect(b_dry, "clicked", G_CALLBACK(on_more_dry_run), pop);
  g_signal_connect(b_style, "clicked", G_CALLBACK(on_more_sni_style), pop);
  g_signal_connect(b_docs, "clicked", G_CALLBACK(on_more_docs), pop);
  gtk_box_append(GTK_BOX(more_box), b_reload);
  gtk_box_append(GTK_BOX(more_box), b_dry);
  gtk_box_append(GTK_BOX(more_box), b_style);
  gtk_box_append(GTK_BOX(more_box), b_docs);
  gtk_popover_set_child(GTK_POPOVER(more_pop), more_box);
  g_signal_connect(more_pop, "notify::visible",
                   G_CALLBACK(on_child_popover_visible), pop);
  gtk_menu_button_set_popover(pop->more_btn, more_pop);

  GtkWidget *cfg_btn = gtk_button_new_from_icon_name("emblem-system-symbolic");
  gtk_widget_add_css_class(cfg_btn, "flat");
  gtk_widget_set_tooltip_text(cfg_btn, "Configure X3D Toggle");
  g_signal_connect(cfg_btn, "clicked", G_CALLBACK(on_configure_clicked), pop);

  GtkWidget *pin_btn = gtk_toggle_button_new();
  pop->pin_btn = GTK_TOGGLE_BUTTON(pin_btn);
  gtk_widget_add_css_class(pin_btn, "flat");
  gtk_button_set_icon_name(GTK_BUTTON(pin_btn), "view-pin-symbolic");
  gtk_widget_set_tooltip_text(pin_btn, "Keep Open");
  g_signal_connect(pin_btn, "toggled", G_CALLBACK(on_pin_toggled), pop);

  gtk_box_append(GTK_BOX(title_row), more_btn);
  gtk_box_append(GTK_BOX(title_row), cfg_btn);
  gtk_box_append(GTK_BOX(title_row), pin_btn);
  gtk_box_append(GTK_BOX(root), title_row);

  /* B. Native GtkStackSwitcher Tab Bar */
  GtkWidget *switcher = gtk_stack_switcher_new();
  pop->tab_switcher = GTK_STACK_SWITCHER(switcher);
  gtk_widget_set_halign(switcher, GTK_ALIGN_FILL);
  gtk_widget_set_hexpand(switcher, TRUE);
  gtk_widget_set_margin_start(switcher, 12);
  gtk_widget_set_margin_end(switcher, 12);
  gtk_widget_set_margin_bottom(switcher, 6);
  gtk_box_append(GTK_BOX(root), switcher);
  gtk_box_append(GTK_BOX(root), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

  /* C. Compact Master Control & Non-Clipping Status Strip */
  GtkWidget *status_wrap = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_margin_start(status_wrap, 14);
  gtk_widget_set_margin_end(status_wrap, 14);
  gtk_widget_set_margin_top(status_wrap, 8);
  gtk_widget_set_margin_bottom(status_wrap, 8);

  GtkWidget *master_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  GtkWidget *master_lbl = make_section_label("X3D Orchestration");
  gtk_widget_set_hexpand(master_lbl, TRUE);
  GtkWidget *master = gtk_toggle_button_new_with_label("Disabled");
  pop->master_toggle = GTK_TOGGLE_BUTTON(master);
  gtk_widget_set_size_request(master, 92, -1);
  g_signal_connect(master, "toggled", G_CALLBACK(on_master_toggled), pop);
  gtk_box_append(GTK_BOX(master_row), master_lbl);
  gtk_box_append(GTK_BOX(master_row), master);
  gtk_box_append(GTK_BOX(status_wrap), master_row);

  GtkWidget *summary = gtk_label_new("");
  gtk_label_set_xalign(GTK_LABEL(summary), 0.0f);
  gtk_label_set_wrap(GTK_LABEL(summary), TRUE);
  gtk_widget_add_css_class(summary, "dim-label");
  pop->status_summary = GTK_LABEL(summary);
  update_status_line(pop);
  gtk_box_append(GTK_BOX(status_wrap), summary);
  gtk_box_append(GTK_BOX(root), status_wrap);
  gtk_box_append(GTK_BOX(root), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

  /* D. Scrollable Scalable Two-Tab Body */
  GtkWidget *stack = gtk_stack_new();
  pop->stack = GTK_STACK(stack);
  gtk_widget_set_vexpand(stack, TRUE);
  gtk_widget_set_hexpand(stack, TRUE);
  gtk_stack_switcher_set_stack(pop->tab_switcher, pop->stack);

  GtkWidget *tab1_scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(tab1_scroll),
                                 GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_widget_set_vexpand(tab1_scroll, TRUE);
  GtkWidget *tab1 = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_margin_start(tab1, 14);
  gtk_widget_set_margin_end(tab1, 14);
  gtk_widget_set_margin_top(tab1, 8);
  gtk_widget_set_margin_bottom(tab1, 10);

  gtk_box_append(GTK_BOX(tab1), make_section_label("Service Behavior"));
  gtk_box_append(GTK_BOX(tab1),
                 build_slider_row(pop, SNI_SLIDER_POLLING_INTERVAL));
  gtk_box_append(GTK_BOX(tab1),
                 build_slider_row(pop, SNI_SLIDER_LOAD_THRESHOLD));

  pop->dd_detection =
      GTK_DROP_DOWN(gtk_drop_down_new_from_strings(k_detect_labels));
  watch_dropdown_popovers(pop, GTK_WIDGET(pop->dd_detection));
  g_signal_connect(pop->dd_detection, "notify::selected",
                   G_CALLBACK(on_dd_detection), pop);
  gtk_box_append(GTK_BOX(tab1),
                 make_form_row("Detection Level", GTK_WIDGET(pop->dd_detection)));

  pop->dd_fallback =
      GTK_DROP_DOWN(gtk_drop_down_new_from_strings(k_fallback_labels));
  watch_dropdown_popovers(pop, GTK_WIDGET(pop->dd_fallback));
  g_signal_connect(pop->dd_fallback, "notify::selected",
                   G_CALLBACK(on_dd_fallback), pop);
  gtk_box_append(GTK_BOX(tab1),
                 make_form_row("Fallback Profile", GTK_WIDGET(pop->dd_fallback)));

  pop->dd_state = GTK_DROP_DOWN(gtk_drop_down_new_from_strings(k_state_labels));
  watch_dropdown_popovers(pop, GTK_WIDGET(pop->dd_state));
  g_signal_connect(pop->dd_state, "notify::selected", G_CALLBACK(on_dd_state),
                   pop);
  gtk_box_append(GTK_BOX(tab1),
                 make_form_row("Runtime State", GTK_WIDGET(pop->dd_state)));

  GtkWidget *t_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  GtkWidget *w_btn = make_cfg_toggle(pop, "Watch Mode", "IRQ_WATCH");
  GtkWidget *e_btn = make_cfg_toggle(pop, "eBPF Detection", "EBPF_ENABLE");
  pop->tb_watch_mode = GTK_TOGGLE_BUTTON(w_btn);
  pop->tb_ebpf = GTK_TOGGLE_BUTTON(e_btn);
  gtk_box_append(GTK_BOX(t_row), w_btn);
  gtk_box_append(GTK_BOX(t_row), e_btn);
  gtk_box_append(GTK_BOX(tab1), t_row);

  gtk_box_append(GTK_BOX(tab1), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
  gtk_box_append(GTK_BOX(tab1), make_section_label("Hardware & CPU"));

  pop->dd_driver = GTK_DROP_DOWN(gtk_drop_down_new_from_strings(k_driver_vals));
  watch_dropdown_popovers(pop, GTK_WIDGET(pop->dd_driver));
  g_signal_connect(pop->dd_driver, "notify::selected", G_CALLBACK(on_dd_driver),
                   pop);
  gtk_box_append(GTK_BOX(tab1),
                 make_form_row("Driver Mode", GTK_WIDGET(pop->dd_driver)));

  pop->dd_governor = GTK_DROP_DOWN(gtk_drop_down_new_from_strings(k_gov_vals));
  watch_dropdown_popovers(pop, GTK_WIDGET(pop->dd_governor));
  g_signal_connect(pop->dd_governor, "notify::selected",
                   G_CALLBACK(on_dd_governor), pop);
  gtk_box_append(GTK_BOX(tab1),
                 make_form_row("Scaling Governor", GTK_WIDGET(pop->dd_governor)));

  pop->dd_epp = GTK_DROP_DOWN(gtk_drop_down_new_from_strings(k_epp_vals));
  watch_dropdown_popovers(pop, GTK_WIDGET(pop->dd_epp));
  g_signal_connect(pop->dd_epp, "notify::selected", G_CALLBACK(on_dd_epp), pop);
  gtk_box_append(GTK_BOX(tab1),
                 make_form_row("EPP Profile", GTK_WIDGET(pop->dd_epp)));

  GtkWidget *pbo_btn =
      make_cfg_toggle(pop, "PBO / Precision Boost", "SET_BOOST");
  pop->tb_pbo = GTK_TOGGLE_BUTTON(pbo_btn);
  gtk_box_append(GTK_BOX(tab1), pbo_btn);

  gtk_box_append(GTK_BOX(tab1), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
  gtk_box_append(GTK_BOX(tab1), make_section_label("Policy Controls"));

  pop->dd_run_policy =
      GTK_DROP_DOWN(gtk_drop_down_new_from_strings(k_policy_labels));
  watch_dropdown_popovers(pop, GTK_WIDGET(pop->dd_run_policy));
  g_signal_connect(pop->dd_run_policy, "notify::selected",
                   G_CALLBACK(on_dd_policy), pop);
  gtk_box_append(GTK_BOX(tab1),
                 make_form_row("Default Run Policy",
                               GTK_WIDGET(pop->dd_run_policy)));

  const char *const init_profiles[] = {"(Select Profile)", NULL};
  pop->dd_profile =
      GTK_DROP_DOWN(gtk_drop_down_new_from_strings(init_profiles));
  watch_dropdown_popovers(pop, GTK_WIDGET(pop->dd_profile));
  g_signal_connect(pop->dd_profile, "notify::selected",
                   G_CALLBACK(on_dd_profile), pop);
  gtk_box_append(GTK_BOX(tab1),
                 make_form_row("Process Profile", GTK_WIDGET(pop->dd_profile)));

  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(tab1_scroll), tab1);
  gtk_stack_add_titled(pop->stack, tab1_scroll, "settings", "Settings");

  /* Tab 2: Advanced Controls (gated on model->advanced_enabled) */
  GtkWidget *tab2_scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(tab2_scroll),
                                 GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_widget_set_vexpand(tab2_scroll, TRUE);
  GtkWidget *tab2 = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_margin_start(tab2, 14);
  gtk_widget_set_margin_end(tab2, 14);
  gtk_widget_set_margin_top(tab2, 8);
  gtk_widget_set_margin_bottom(tab2, 10);

  GtkWidget *exp = gtk_expander_new("IRQ Subsystem  •  Disabled");
  pop->irq_expander = GTK_EXPANDER(exp);
  gtk_expander_set_expanded(pop->irq_expander, FALSE);

  GtkWidget *irq_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
  pop->dd_affinity = GTK_DROP_DOWN(gtk_drop_down_new_from_strings(k_aff_labels));
  watch_dropdown_popovers(pop, GTK_WIDGET(pop->dd_affinity));
  g_signal_connect(pop->dd_affinity, "notify::selected",
                   G_CALLBACK(on_dd_affinity), pop);
  gtk_box_append(GTK_BOX(irq_box),
                 make_form_row("Affinity Level", GTK_WIDGET(pop->dd_affinity)));

  GtkWidget *irq_grid = gtk_grid_new();
  gtk_grid_set_row_spacing(GTK_GRID(irq_grid), 6);
  gtk_grid_set_column_spacing(GTK_GRID(irq_grid), 6);
  gtk_grid_set_column_homogeneous(GTK_GRID(irq_grid), TRUE);
  GtkWidget *b_en = make_cfg_toggle(pop, "IRQ Subsystem", "IRQ_ENABLE");
  GtkWidget *b_nvme = make_cfg_toggle(pop, "NVMe Storage", "IRQ_NVME");
  GtkWidget *b_nic = make_cfg_toggle(pop, "Network Interfaces", "IRQ_NIC");
  GtkWidget *b_gpu = make_cfg_toggle(pop, "GPU Interrupts", "IRQ_GPU");
  GtkWidget *b_usb = make_cfg_toggle(pop, "USB Controllers", "IRQ_USB");
  GtkWidget *b_aud = make_cfg_toggle(pop, "Audio Devices", "IRQ_AUDIO");
  pop->tb_irq_enable = GTK_TOGGLE_BUTTON(b_en);
  pop->tb_irq_nvme = GTK_TOGGLE_BUTTON(b_nvme);
  pop->tb_irq_nic = GTK_TOGGLE_BUTTON(b_nic);
  pop->tb_irq_gpu = GTK_TOGGLE_BUTTON(b_gpu);
  pop->tb_irq_usb = GTK_TOGGLE_BUTTON(b_usb);
  pop->tb_irq_audio = GTK_TOGGLE_BUTTON(b_aud);
  gtk_grid_attach(GTK_GRID(irq_grid), b_en, 0, 0, 1, 1);
  gtk_grid_attach(GTK_GRID(irq_grid), b_nvme, 1, 0, 1, 1);
  gtk_grid_attach(GTK_GRID(irq_grid), b_nic, 0, 1, 1, 1);
  gtk_grid_attach(GTK_GRID(irq_grid), b_gpu, 1, 1, 1, 1);
  gtk_grid_attach(GTK_GRID(irq_grid), b_usb, 0, 2, 1, 1);
  gtk_grid_attach(GTK_GRID(irq_grid), b_aud, 1, 2, 1, 1);
  gtk_box_append(GTK_BOX(irq_box), irq_grid);
  gtk_expander_set_child(pop->irq_expander, irq_box);
  gtk_box_append(GTK_BOX(tab2), exp);

  gtk_box_append(GTK_BOX(tab2), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
  gtk_box_append(GTK_BOX(tab2), make_section_label("Hysteresis Logic Controls"));

  gtk_box_append(GTK_BOX(tab2),
                 build_slider_row(pop, SNI_SLIDER_HYST_START_STOP));
  gtk_box_append(GTK_BOX(tab2), build_slider_row(pop, SNI_SLIDER_HYST_BEARING));
  gtk_box_append(GTK_BOX(tab2), build_slider_row(pop, SNI_SLIDER_HYST_UP));
  gtk_box_append(GTK_BOX(tab2), build_slider_row(pop, SNI_SLIDER_HYST_DOWN));
  gtk_box_append(GTK_BOX(tab2),
                 build_slider_row(pop, SNI_SLIDER_HYST_COOLDOWN));
  gtk_box_append(GTK_BOX(tab2),
                 build_slider_row(pop, SNI_SLIDER_HYST_SAMPLE_MS));

  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(tab2_scroll), tab2);
  pop->adv_page = gtk_stack_add_titled(pop->stack, tab2_scroll, "advanced",
                                       "Advanced Controls");
  gtk_stack_page_set_visible(pop->adv_page, FALSE);

  gtk_box_append(GTK_BOX(root), stack);

  /* E. Compact Single-Row Footer: Lifecycle Modes Bar */
  gtk_box_append(GTK_BOX(root), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
  GtkWidget *footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  gtk_box_set_homogeneous(GTK_BOX(footer), TRUE);
  gtk_widget_set_margin_start(footer, 12);
  gtk_widget_set_margin_end(footer, 12);
  gtk_widget_set_margin_top(footer, 8);
  gtk_widget_set_margin_bottom(footer, 10);

  GtkWidget *b_wake = gtk_button_new_with_label("Wake");
  g_object_set_data(G_OBJECT(b_wake), "sni-lc-cmd",
                    (gpointer)sni_lifecycle_command(SNI_LIFECYCLE_WAKE, 1));
  g_signal_connect(b_wake, "clicked", G_CALLBACK(on_lifecycle_clicked), pop);

  GtkWidget *b_sleep = gtk_button_new_with_label("Sleep");
  g_object_set_data(G_OBJECT(b_sleep), "sni-lc-cmd",
                    (gpointer)sni_lifecycle_command(SNI_LIFECYCLE_SLEEP, 1));
  g_signal_connect(b_sleep, "clicked", G_CALLBACK(on_lifecycle_clicked), pop);

  GtkWidget *b_auto = gtk_toggle_button_new_with_label("Autostart");
  gtk_widget_set_hexpand(b_auto, TRUE);
  gtk_widget_set_tooltip_text(
      b_auto, "Enable / Disable Desktop Login Autostart for System Tray");
  gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(b_auto),
                               sni_autostart_is_enabled(NULL) != 0);
  g_signal_connect(b_auto, "toggled", G_CALLBACK(on_autostart_toggled), pop);
  pop->tb_autostart = GTK_TOGGLE_BUTTON(b_auto);

  GtkWidget *b_unit = make_cfg_toggle(pop, "Boot Unit", "SYSTEMD_UNIT");
  pop->tb_systemd_unit = GTK_TOGGLE_BUTTON(b_unit);

  gtk_box_append(GTK_BOX(footer), b_wake);
  gtk_box_append(GTK_BOX(footer), b_sleep);
  gtk_box_append(GTK_BOX(footer), b_auto);
  gtk_box_append(GTK_BOX(footer), b_unit);
  gtk_box_append(GTK_BOX(root), footer);

  gtk_window_set_child(pop->win, root);

  g_signal_connect(win, "map", G_CALLBACK(on_popover_map), pop);
  g_signal_connect(win, "unmap", G_CALLBACK(on_popover_unmap), pop);
  g_signal_connect(win, "notify::is-active", G_CALLBACK(on_window_is_active),
                   pop);

  GtkEventController *keys = gtk_event_controller_key_new();
  g_signal_connect(keys, "key-pressed", G_CALLBACK(on_key_pressed), pop);
  gtk_widget_add_controller(win, keys);

  return pop;
}

void sni_popover_gtk_free(sniPOPOVER_GTK *pop) {
  if (!pop)
    return;
  pop->destroyed = true;
  if (pop->poll_timer_id != 0) {
    g_source_remove(pop->poll_timer_id);
    pop->poll_timer_id = 0;
  }
  for (int i = 0; i < SNI_SLIDER_COUNT; i++) {
    if (pop->sliders[i].debounce_id != 0) {
      g_source_remove(pop->sliders[i].debounce_id);
      pop->sliders[i].debounce_id = 0;
    }
  }
  if (pop->win) {
    gtk_window_destroy(pop->win);
    pop->win = NULL;
  }
  free(pop);
}

void sni_popover_gtk_show(sniPOPOVER_GTK *pop) {
  if (!pop || !pop->win)
    return;
  gtk_window_present(pop->win);
  if (pop->poll_timer_id == 0)
    pop->poll_timer_id = g_timeout_add(SNI_POPOVER_POLL_MS, on_poll_tick, pop);
}

void sni_popover_gtk_hide(sniPOPOVER_GTK *pop) {
  if (!pop || !pop->win)
    return;
  gtk_widget_set_visible(GTK_WIDGET(pop->win), FALSE);
  if (pop->poll_timer_id != 0) {
    g_source_remove(pop->poll_timer_id);
    pop->poll_timer_id = 0;
  }
}

void sni_popover_gtk_toggle(sniPOPOVER_GTK *pop) {
  if (!pop || !pop->win)
    return;
  if (gtk_widget_get_visible(GTK_WIDGET(pop->win)))
    sni_popover_gtk_hide(pop);
  else
    sni_popover_gtk_show(pop);
}

void sni_popover_gtk_sync(sniPOPOVER_GTK *pop, const modelSTATE *model,
                          const char *irq_payload) {
  if (!pop || pop->destroyed)
    return;
  pop->syncing = true;

  sniSTATE st;
  sni_state_init(&st);
  sni_state_update(&st, model, irq_payload);

  gtk_toggle_button_set_active(pop->master_toggle, st.master_enabled != 0);
  gtk_button_set_label(GTK_BUTTON(pop->master_toggle),
                       st.master_enabled ? "Active" : "Disabled");
  if (pop->tb_autostart)
    gtk_toggle_button_set_active(pop->tb_autostart, st.autostart_enabled != 0);
  snprintf(pop->svc_text, sizeof(pop->svc_text), "%s", st.service_chip);
  snprintf(pop->hw_text, sizeof(pop->hw_text), "%s",
           st.mode[0] ? st.mode : "Unknown");
  if (irq_payload && irq_payload[0]) {
    pop->irq_active = st.irq_active != 0;
    snprintf(pop->irq_text, sizeof(pop->irq_text), "%s", st.irq_chip);
    update_irq_expander_label(pop);
  }
  update_status_line(pop);

  if (model && model->desktop.valid) {
    sniTHEME_MODE desired =
        model->desktop.sni_theme_mode ? SNI_THEME_USER : SNI_THEME_SYSTEM;
    if (!pop->has_synced_theme_mode || desired != pop->theme_mode) {
      pop->has_synced_theme_mode = true;
      sni_popover_gtk_set_theme_mode(pop, desired);
      (void)sni_config_save_theme_mode(NULL, desired);
    }
  }

  bool adv = model && model->advanced_enabled != 0;
  gtk_stack_page_set_visible(pop->adv_page, adv);
  if (!adv &&
      g_strcmp0(gtk_stack_get_visible_child_name(pop->stack), "advanced") == 0) {
    gtk_stack_set_visible_child_name(pop->stack, "settings");
  }

  if (model && model->connected) {
    set_dropdown_by_val(pop->dd_driver, k_driver_vals, model->driver);
    set_dropdown_by_val(pop->dd_governor, k_gov_vals, model->governor);
    set_dropdown_by_val(pop->dd_epp, k_epp_vals, model->epp);
    gtk_widget_set_sensitive(GTK_WIDGET(pop->dd_epp),
                             !(model->policy.valid &&
                               model->policy.dynamic_epp != 0));
    bool pbo_on = strcasecmp(model->boost, "ENABLED") == 0 ||
                  strcasecmp(model->boost, "ON") == 0 ||
                  strcmp(model->boost, "1") == 0;
    gtk_toggle_button_set_active(pop->tb_pbo, pbo_on);
    gtk_toggle_button_set_active(pop->tb_systemd_unit, st.boot_enabled != 0);

    if (model->policy.valid) {
      set_dropdown_by_val(pop->dd_state, k_state_vals,
                          model->policy.runtime_state);
      const int vals[6] = {
          model->policy.hyst_start_stop,
          (int)model->policy.hyst_bearing,
          model->policy.hyst_up_threshold,
          model->policy.hyst_down_threshold,
          model->policy.hyst_cooldown_s,
          model->policy.hyst_sample_ms,
      };
      const sniSLIDER_ID ids[6] = {
          SNI_SLIDER_HYST_START_STOP, SNI_SLIDER_HYST_BEARING,
          SNI_SLIDER_HYST_UP,         SNI_SLIDER_HYST_DOWN,
          SNI_SLIDER_HYST_COOLDOWN,   SNI_SLIDER_HYST_SAMPLE_MS,
      };
      for (int i = 0; i < 6; i++) {
        sniGTK_SLIDER *row = &pop->sliders[ids[i]];
        if (!row->dragging) {
          const sniSLIDER_SPEC *spec = sni_slider_spec(ids[i]);
          int v = vals[i];
          if (v < spec->minimum)
            v = spec->minimum;
          if (v > spec->maximum)
            v = spec->maximum;
          gtk_range_set_value(GTK_RANGE(row->scale), (double)v);
          row->last_committed = v;
          char txt[32];
          format_slider_label(spec, v, txt, sizeof(txt));
          gtk_label_set_text(row->val_label, txt);
        }
      }
    }
  }

  pop->syncing = false;
}

bool sni_popover_gtk_is_visible(const sniPOPOVER_GTK *pop) {
  return pop && pop->win && gtk_widget_get_visible(GTK_WIDGET(pop->win));
}

bool sni_popover_gtk_is_polling(const sniPOPOVER_GTK *pop) {
  return pop && pop->poll_timer_id != 0;
}

bool sni_popover_gtk_is_advanced_visible(const sniPOPOVER_GTK *pop) {
  return pop && pop->adv_page && gtk_stack_page_get_visible(pop->adv_page);
}

bool sni_popover_gtk_is_irq_expanded(const sniPOPOVER_GTK *pop) {
  return pop && pop->irq_expander &&
         gtk_expander_get_expanded(pop->irq_expander);
}

bool sni_popover_gtk_is_pinned(const sniPOPOVER_GTK *pop) {
  return pop && pop->pinned;
}

void sni_popover_gtk_set_pinned(sniPOPOVER_GTK *pop, bool pinned) {
  if (!pop)
    return;
  pop->pinned = pinned;
  if (pop->pin_btn &&
      (gtk_toggle_button_get_active(pop->pin_btn) != FALSE) != pinned) {
    gtk_toggle_button_set_active(pop->pin_btn, pinned);
  }
}

void sni_popover_gtk_set_theme_mode(sniPOPOVER_GTK *pop, sniTHEME_MODE mode) {
  if (!pop)
    return;
  pop->theme_mode = (mode == SNI_THEME_USER) ? SNI_THEME_USER : SNI_THEME_SYSTEM;
  if (!pop->win)
    return;
  if (pop->theme_mode == SNI_THEME_USER)
    gtk_widget_add_css_class(GTK_WIDGET(pop->win), "x3d-user-theme");
  else
    gtk_widget_remove_css_class(GTK_WIDGET(pop->win), "x3d-user-theme");
}

sniTHEME_MODE sni_popover_gtk_get_theme_mode(const sniPOPOVER_GTK *pop) {
  return pop ? pop->theme_mode : SNI_THEME_SYSTEM;
}

bool sni_popover_gtk_has_user_theme_class(const sniPOPOVER_GTK *pop) {
  return pop && pop->win &&
         gtk_widget_has_css_class(GTK_WIDGET(pop->win), "x3d-user-theme");
}

void sni_popover_gtk_notify_child_popup(sniPOPOVER_GTK *pop, bool opened) {
  if (!pop)
    return;
  if (opened)
    pop->child_popup_open_count++;
  else if (pop->child_popup_open_count > 0)
    pop->child_popup_open_count--;
}

void sni_popover_gtk_try_dismiss(sniPOPOVER_GTK *pop) {
  if (!pop || pop->pinned || pop->child_popup_open_count > 0)
    return;
  if (sni_popover_gtk_is_visible(pop))
    sni_popover_gtk_hide(pop);
}

void sni_popover_gtk_simulate_slider_drag(sniPOPOVER_GTK *pop, sniSLIDER_ID id,
                                          int value, bool release) {
  if (!pop || id < 0 || id >= SNI_SLIDER_COUNT)
    return;
  sniGTK_SLIDER *row = &pop->sliders[id];
  row->dragging = !release;
  gtk_range_set_value(GTK_RANGE(row->scale), (double)value);
  if (release) {
    if (row->debounce_id != 0) {
      g_source_remove(row->debounce_id);
      row->debounce_id = 0;
    }
    commit_slider(pop, id, value);
  }
}
