#include "widgets.h"

#include "buttons.h"
#include "detached.h"
#include "error.h"
#include "popups.h"

#include <stdio.h>
#include <stdlib.h>

typedef struct {
  const cardITEM *item;
  cardVALUE current;
  uiWIDGET *control;
  uiWIDGET *row;
  uiSLIDER *slider;
  const char *const *option_values;
  size_t option_count;
  void *callback_context;
  bool syncing;
} widgetITEM;

typedef struct {
  const cardSPEC *spec;
  pgCTX ctx;
  uiWIDGET *root;
  widgetITEM *items;
  bool local_interface;
} widgetCARD;

typedef struct {
  bool initialized;
  uiWIDGET *root;
  widgetCARD *cards;
  size_t count;
} widgetPAGE;

typedef struct {
  widgetCARD *card;
  size_t item_index;
} widgetACTION;

static widgetPAGE g_pages[CARD_PAGE_COUNT];

static const char *const k_color_labels[] = {
    "Theme Default", "Ember", "Gold", "Blue", "Cyan", "Green"};
static const char *const k_color_values[] = {
    "theme-default", "ember", "gold", "blue", "cyan", "green"};
static const char *const k_font_labels[] = {
    "Theme Default", "Inter", "Sans", "Monospace", "Cinzel"};
static const char *const k_font_values[] = {
    "theme-default", "inter", "sans", "monospace", "cinzel"};

static int parse_int_value(const char *text, int fallback, int minimum,
                           int maximum) {
  if (!text || !text[0])
    return fallback;
  char *end = NULL;
  errno = 0;
  long value = strtol(text, &end, 10);
  if (end == text || *end != '\0' || errno == ERANGE || value < minimum ||
      (maximum > minimum && value > maximum))
    return fallback;
  return (int)value;
}

static bool parse_bool_value(const char *text, const cardITEM *item) {
  if (text && item && item->value_on && strcmp(text, item->value_on) == 0)
    return true;
  if (!text || !text[0])
    return false;
  return strcmp(text, "1") == 0 || strcmp(text, "enabled") == 0 ||
         strcmp(text, "true") == 0 || strcmp(text, "on") == 0;
}

static void show_message(const widgetCARD *card, const char *message) {
  if (card && card->ctx.toast)
    (void)ui_toast_show(card->ctx.toast, message, 3000);
}

static bool local_interface_item(const cardSPEC *card,
                                 const cardITEM *item) {
  return card && item && card->origin == CARD_ORIGIN_BUILTIN &&
         strcmp(card->id, "interface-theme") == 0;
}

static bool local_pin_item(const cardSPEC *card, const cardITEM *item) {
  return card && item && card->origin == CARD_ORIGIN_BUILTIN &&
         strcmp(card->id, "desktop-options") == 0 &&
         strcmp(item->id, "pin-desktop") == 0;
}

static bool local_action_item(const cardSPEC *card, const cardITEM *item) {
  if (!card || !item || card->origin != CARD_ORIGIN_BUILTIN)
    return false;
  return (strcmp(card->id, "journal-audits") == 0 &&
          (strcmp(item->id, "archive-session") == 0 ||
           strcmp(item->id, "manual-rotation") == 0 ||
           strcmp(item->id, "dry-run") == 0)) ||
         (strcmp(card->id, "ccd-topology") == 0 &&
          strcmp(item->id, "prefcore-ranks") == 0) ||
         (strcmp(card->id, "desktop-options") == 0 &&
          strcmp(item->id, "configure-widgets") == 0);
}

static void notify_dirty(widgetCARD *card) {
  if (card && card->ctx.notify_dirty)
    card->ctx.notify_dirty(card->root, card->ctx.notify_dirty_data);
}

static void set_local_options(widgetITEM *item) {
  if (!item || !item->item)
    return;
  if (strcmp(item->item->id, "color") == 0) {
    item->option_values = k_color_values;
    item->option_count = sizeof(k_color_values) / sizeof(k_color_values[0]);
  } else if (strcmp(item->item->id, "font") == 0) {
    item->option_values = k_font_values;
    item->option_count = sizeof(k_font_values) / sizeof(k_font_values[0]);
  } else {
    item->option_count = item->item->option_count;
  }
}

static unsigned option_index(const widgetITEM *item, const char *value) {
  if (!item || !value || item->option_count == 0)
    return 0;
  if (item->option_values) {
    for (size_t index = 0; index < item->option_count; index++) {
      if (strcmp(value, item->option_values[index]) == 0)
        return (unsigned)index;
    }
  } else if (item->item) {
    for (size_t index = 0; index < item->option_count; index++) {
      if (strcmp(value, item->item->options[index].value) == 0)
        return (unsigned)index;
    }
  }
  return 0;
}

static bool item_value_text(const widgetITEM *item, char *out,
                            size_t out_size) {
  if (!item || !item->control || !item->item || !out || out_size == 0)
    return false;
  out[0] = '\0';
  if (item->slider) {
    int length = snprintf(out, out_size, "%d",
                          ui_slider_get_int(item->slider));
    return length > 0 && (size_t)length < out_size;
  }
  switch (item->item->kind) {
  case CARD_ITEM_TOGGLE: {
    const char *value =
        ui_widget_get_active(item->control)
            ? (item->item->value_on ? item->item->value_on : "1")
            : (item->item->value_off ? item->item->value_off : "0");
    int length = snprintf(out, out_size, "%s", value);
    return length > 0 && (size_t)length < out_size;
  }
  case CARD_ITEM_NUMBER:
    return snprintf(out, out_size, "%d",
                    ui_widget_get_int(item->control)) > 0;
  case CARD_ITEM_DROPDOWN: {
    unsigned selected = ui_widget_get_selected(item->control);
    const char *value = NULL;
    if (item->option_values && selected < item->option_count)
      value = item->option_values[selected];
    else if (item->item->options &&
             selected < item->item->option_count)
      value = item->item->options[selected].value;
    if (!value)
      value = item->item->default_value ? item->item->default_value : "";
    int length = snprintf(out, out_size, "%s", value);
    return length > 0 && (size_t)length < out_size;
  }
  case CARD_ITEM_INPUT:
    return ui_widget_get_text(item->control, out, out_size);
  default:
    return false;
  }
}

static bool item_is_writable(const cardITEM *item) {
  if (!item)
    return false;
  switch (item->kind) {
  case CARD_ITEM_TOGGLE:
  case CARD_ITEM_SLIDER:
  case CARD_ITEM_NUMBER:
  case CARD_ITEM_DROPDOWN:
  case CARD_ITEM_INPUT:
    return true;
  default:
    return false;
  }
}

static void set_item_value(widgetITEM *item, const char *value) {
  if (!item || !item->control || !item->item)
    return;
  const char *text = value ? value : "";
  if (item->slider) {
    int minimum = item->item->minimum;
    int maximum = item->item->maximum;
    int fallback =
        parse_int_value(item->item->default_value, minimum, minimum, maximum);
    ui_slider_set_value(item->slider,
                        (double)parse_int_value(text, fallback, minimum,
                                                maximum));
    return;
  }
  switch (item->item->kind) {
  case CARD_ITEM_TOGGLE:
    ui_widget_set_active(item->control, parse_bool_value(text, item->item));
    break;
  case CARD_ITEM_NUMBER:
    ui_widget_set_int(
        item->control,
        parse_int_value(text, item->item->minimum, item->item->minimum,
                        item->item->maximum));
    break;
  case CARD_ITEM_DROPDOWN:
    ui_widget_set_selected(item->control, option_index(item, text));
    break;
  case CARD_ITEM_INPUT:
  case CARD_ITEM_TELEMETRY:
  case CARD_ITEM_TOPOLOGY:
  case CARD_ITEM_LOG:
    ui_widget_set_text(item->control, text);
    break;
  default:
    break;
  }
}

static void restore_local_value(widgetCARD *card, widgetITEM *item) {
  if (!card || !item || !item->item)
    return;
  themePREFS prefs;
  if (local_interface_item(card->spec, item->item)) {
    ipc_load_theme_prefs(&prefs);
    if (strcmp(item->item->id, "theme") == 0 &&
        prefs.theme_index < item->option_count) {
      snprintf(item->current.text, sizeof(item->current.text), "%s",
               item->item->options[prefs.theme_index].value);
      item->current.visible = 1;
      item->current.enabled = 1;
    } else if (strcmp(item->item->id, "color") == 0 &&
               prefs.color_index < item->option_count) {
      snprintf(item->current.text, sizeof(item->current.text), "%s",
               k_color_values[prefs.color_index]);
      item->current.visible = 1;
      item->current.enabled = 1;
    } else if (strcmp(item->item->id, "font") == 0 &&
               prefs.font_index < item->option_count) {
      snprintf(item->current.text, sizeof(item->current.text), "%s",
               k_font_values[prefs.font_index]);
      item->current.visible = 1;
      item->current.enabled = 1;
    } else if (strcmp(item->item->id, "font-size") == 0) {
      snprintf(item->current.text, sizeof(item->current.text), "%d",
               prefs.font_size_pt);
      item->current.visible = 1;
      item->current.enabled = 1;
    } else if (strcmp(item->item->id, "refresh-interval") == 0) {
      snprintf(item->current.text, sizeof(item->current.text), "%u",
               prefs.update_interval_ms);
      item->current.visible = 1;
      item->current.enabled = 1;
    }
  } else if (local_pin_item(card->spec, item->item)) {
    snprintf(item->current.text, sizeof(item->current.text), "%d",
             detached_enabled() ? 1 : 0);
    item->current.visible = 1;
    item->current.enabled = 1;
  }
}

static bool apply_interface_theme(widgetCARD *card) {
  themePREFS prefs;
  ipc_load_theme_prefs(&prefs);
  for (size_t index = 0; index < card->spec->item_count; index++) {
    widgetITEM *item = &card->items[index];
    if (!item->control)
      continue;
    if (strcmp(item->item->id, "theme") == 0)
      prefs.theme_index = ui_widget_get_selected(item->control);
    else if (strcmp(item->item->id, "color") == 0)
      prefs.color_index = ui_widget_get_selected(item->control);
    else if (strcmp(item->item->id, "font") == 0)
      prefs.font_index = ui_widget_get_selected(item->control);
    else if (strcmp(item->item->id, "font-size") == 0)
      prefs.font_size_pt = ui_widget_get_int(item->control);
    else if (strcmp(item->item->id, "refresh-interval") == 0)
      prefs.update_interval_ms =
          (unsigned)ui_widget_get_int(item->control);
  }
  if (!ipc_save_theme_prefs(&prefs))
    return false;
  uiTHEME_PREFS facade = {
      .theme_index = prefs.theme_index,
      .color_index = prefs.color_index,
      .font_index = prefs.font_index,
      .font_size_pt = prefs.font_size_pt,
      .update_interval_ms = prefs.update_interval_ms,
  };
  if (!ui_theme_apply(&facade))
    return false;
  ipc_set_update_interval_ms(card->ctx.ipc, prefs.update_interval_ms);
  return true;
}

static bool apply_card(widgetCARD *card, bool confirmed) {
  if (!card || !card->ctx.ipc || !card->spec)
    return false;
  if (card->local_interface)
    return apply_interface_theme(card);
  modelSTATE *model = ipc_model(card->ctx.ipc);
  for (size_t index = 0; index < card->spec->item_count; index++) {
    widgetITEM *item = &card->items[index];
    if (!item->control || !item_is_writable(item->item) ||
        (!item->current.enabled && !local_pin_item(card->spec, item->item)))
      continue;
    char value[CARD_TEXT_MAX] = {0};
    if (!item_value_text(item, value, sizeof(value)))
      return false;
    if (local_pin_item(card->spec, item->item)) {
      if (!detached_set_enabled(card->ctx.view, card->ctx.ipc,
                                parse_bool_value(value, item->item)))
        return false;
      continue;
    }
    if (cards_apply_item(card->spec, item->item, model, value, confirmed) !=
        ERR_SUCCESS)
      return false;
  }
  return true;
}

static void on_staged_dirty(uiWIDGET *widget, void *userdata) {
  (void)widget;
  notify_dirty(userdata);
}

static bool on_staged_apply(uiWIDGET *widget, void *userdata) {
  (void)widget;
  widgetCARD *card = userdata;
  bool ok = apply_card(card, false);
  show_message(card, ok ? "Applied" :
                         "Apply failed; staged edits were preserved");
  if (ok)
    notify_dirty(card);
  return ok;
}

static void populate_card(widgetCARD *card, bool preserve_dirty) {
  if (!card || !card->spec || !card->ctx.ipc)
    return;
  cardVALUE values[CARD_MAX_VALUES] = {{0}};
  size_t count = 0;
  if (cards_populate(card->spec, ipc_model(card->ctx.ipc), values,
                     CARD_MAX_VALUES, &count) != ERR_SUCCESS)
    return;
  bool syncing = card->root &&
                 card->spec->mode == CARD_MODE_STAGED;
  if (syncing)
    ui_staged_widget_set_syncing(card->root, true);
  for (size_t index = 0; index < count; index++) {
    card->items[index].current = values[index];
    restore_local_value(card, &card->items[index]);
    bool dirty =
        preserve_dirty && card->spec->mode == CARD_MODE_STAGED &&
        ui_staged_widget_get_dirty(card->root);
    if (!dirty) {
      card->items[index].syncing = true;
      set_item_value(&card->items[index], card->items[index].current.text);
      card->items[index].syncing = false;
    }
    if (card->items[index].control) {
      ui_widget_set_visible(
          card->items[index].row ? card->items[index].row
                                 : card->items[index].control,
          card->items[index].current.visible);
      bool local =
          local_interface_item(card->spec, card->items[index].item) ||
          local_pin_item(card->spec, card->items[index].item) ||
          local_action_item(card->spec, card->items[index].item);
      ui_widget_set_sensitive(card->items[index].control,
                              values[index].enabled || local);
    }
  }
  if (syncing)
    ui_staged_widget_set_syncing(card->root, false);
}

static void on_staged_cancel(uiWIDGET *widget, void *userdata) {
  (void)widget;
  populate_card(userdata, false);
  notify_dirty(userdata);
}

static void on_staged_default(uiWIDGET *widget, void *userdata) {
  (void)widget;
  widgetCARD *card = userdata;
  if (!card)
    return;
  for (size_t index = 0; index < card->spec->item_count; index++) {
    const cardITEM *item = card->spec->items + index;
    const char *value = item->default_value;
    if (!value && item->options && item->option_count > 0)
      value = item->options[0].value;
    set_item_value(&card->items[index], value);
  }
  notify_dirty(card);
}

static void apply_confirmed(uiDIALOG_CHOICE choice, void *userdata) {
  widgetACTION *action = userdata;
  if (!action || choice != UI_DIALOG_CONFIRM)
    return;
  widgetCARD *card = action->card;
  const cardITEM *item = &card->spec->items[action->item_index];
  int rc = cards_apply_item(card->spec, item, ipc_model(card->ctx.ipc), NULL,
                            1);
  if (rc != ERR_SUCCESS)
    show_message(card, "Action failed; no automatic retry was attempted");
}

static void destroy_action(void *userdata) { free(userdata); }

static void on_action_clicked(uiWIDGET *widget, void *userdata) {
  (void)widget;
  widgetACTION *action = userdata;
  if (!action || !action->card)
    return;
  widgetCARD *card = action->card;
  const cardITEM *item = &card->spec->items[action->item_index];
  if (!item->backend_ready && !local_action_item(card->spec, item)) {
    show_message(card, "This action is unavailable until its backend lands");
    return;
  }
  if (local_action_item(card->spec, item)) {
    if (strcmp(card->spec->id, "journal-audits") == 0 &&
        strcmp(item->id, "archive-session") == 0)
      popups_show_journal_maint(card->ctx.parent, false);
    else if (strcmp(card->spec->id, "journal-audits") == 0 &&
             strcmp(item->id, "manual-rotation") == 0)
      popups_show_journal_maint(card->ctx.parent, true);
    else if (strcmp(card->spec->id, "journal-audits") == 0 &&
             strcmp(item->id, "dry-run") == 0)
      popups_show_dry_run(card->ctx.parent, card->ctx.ipc, card->ctx.stubs);
    else if (strcmp(card->spec->id, "ccd-topology") == 0)
      popups_show_topology_map(card->ctx.parent, card->ctx.ipc,
                               card->ctx.stubs);
    else if (strcmp(item->id, "configure-widgets") == 0)
      popups_show_desktop_widgets(card->ctx.parent, card->ctx.ipc,
                                  card->ctx.stubs);
    else if (strcmp(item->id, "sni-style") == 0)
      popups_show_sni_style(card->ctx.parent, card->ctx.stubs);
    else
      show_message(card, "Unsupported local action");
    return;
  }
  const buttonSPEC *button =
      item->button_id ? button_find(item->button_id) : NULL;
  if (button && button->confirm_required) {
    widgetACTION *confirmation = malloc(sizeof(*confirmation));
    if (!confirmation)
      return;
    *confirmation = *action;
    uiDIALOG_ACTION actions[] = {
        {"cancel", "Cancel", UI_DIALOG_CANCEL, false, false},
        {"confirm", "Confirm", UI_DIALOG_CONFIRM, true, true},
    };
    if (!ui_dialog_choice(card->ctx.parent, "Confirm Action", item->label,
                          actions, sizeof(actions) / sizeof(actions[0]),
                          UI_DIALOG_CANCEL, UI_DIALOG_CANCEL,
                          apply_confirmed, confirmation, destroy_action))
      destroy_action(confirmation);
    return;
  }
  if (cards_apply_item(card->spec, item, ipc_model(card->ctx.ipc), NULL, 0) !=
      ERR_SUCCESS)
    show_message(card, "Action failed");
}

static void on_immediate_changed(uiWIDGET *widget, void *userdata) {
  (void)widget;
  widgetACTION *action = userdata;
  if (!action || !action->card)
    return;
  widgetCARD *card = action->card;
  widgetITEM *item = &card->items[action->item_index];
  if (item->syncing)
    return;
  char value[CARD_TEXT_MAX] = {0};
  if (!item_value_text(item, value, sizeof(value)) ||
      cards_apply_item(card->spec, item->item, ipc_model(card->ctx.ipc),
                       value, 0) != ERR_SUCCESS) {
    show_message(card, "Immediate update failed; restoring last value");
    item->syncing = true;
    set_item_value(item, item->current.text);
    item->syncing = false;
    return;
  }
  snprintf(item->current.text, sizeof(item->current.text), "%s", value);
  item->current.valid = 1;
}

static uiWIDGET *new_item_control(widgetCARD *card, widgetITEM *item,
                                   size_t index) {
  const cardITEM *spec = item->item;
  switch (spec->kind) {
  case CARD_ITEM_TOGGLE:
    item->control = ui_toggle_new(spec->label);
    break;
  case CARD_ITEM_SLIDER: {
    int minimum = spec->minimum;
    int maximum = spec->maximum;
    if (maximum <= minimum)
      maximum = minimum + 1;
    int initial =
        parse_int_value(item->current.text, minimum, minimum, maximum);
    item->slider =
        ui_slider_new((double)minimum, (double)maximum,
                      (double)(spec->step > 0 ? spec->step : 1),
                      (double)initial, spec->unit);
    item->control = ui_slider_widget(item->slider);
    break;
  }
  case CARD_ITEM_NUMBER:
    item->control =
        ui_number_new(spec->minimum, spec->maximum, spec->step,
                      parse_int_value(item->current.text, spec->minimum,
                                      spec->minimum, spec->maximum));
    break;
  case CARD_ITEM_DROPDOWN: {
    const char *labels[CARD_MAX_OPTIONS];
    size_t count = spec->option_count;
    if (local_interface_item(card->spec, spec) &&
        strcmp(spec->id, "color") == 0) {
      for (size_t i = 0; i < sizeof(k_color_labels) / sizeof(k_color_labels[0]);
           i++)
        labels[i] = k_color_labels[i];
      count = sizeof(k_color_labels) / sizeof(k_color_labels[0]);
    } else if (local_interface_item(card->spec, spec) &&
               strcmp(spec->id, "font") == 0) {
      for (size_t i = 0; i < sizeof(k_font_labels) / sizeof(k_font_labels[0]);
           i++)
        labels[i] = k_font_labels[i];
      count = sizeof(k_font_labels) / sizeof(k_font_labels[0]);
    } else {
      for (size_t i = 0; i < count; i++)
        labels[i] = spec->options[i].label;
    }
    item->control = count ? ui_dropdown_new(labels, count)
                          : ui_entry_new(spec->label);
    break;
  }
  case CARD_ITEM_INPUT:
    item->control = ui_entry_new(spec->label);
    break;
  case CARD_ITEM_ACTION:
    item->control = ui_button_new(spec->label);
    break;
  case CARD_ITEM_LOG: {
    uiWIDGET *view = ui_text_view_new(item->current.text, false);
    item->control = ui_scrolled_new(view);
    break;
  }
  case CARD_ITEM_TELEMETRY:
    item->control = ui_label_new(item->current.text);
    break;
  case CARD_ITEM_TOPOLOGY:
    item->control = ui_button_new("View Topology");
    break;
  case CARD_ITEM_COUNT:
    break;
  }
  if (!item->control)
    return NULL;

  bool local =
      local_interface_item(card->spec, spec) ||
      local_pin_item(card->spec, spec) ||
      local_action_item(card->spec, spec);
  ui_widget_set_sensitive(item->control, item->current.enabled || local);
  set_item_value(item, item->current.text);

  widgetACTION *action = calloc(1, sizeof(*action));
  if (action) {
    action->card = card;
    action->item_index = index;
    item->callback_context = action;
    if (spec->kind == CARD_ITEM_ACTION || spec->kind == CARD_ITEM_TOPOLOGY)
      ui_widget_connect_clicked(item->control, on_action_clicked, action);
    else if (card->spec->mode == CARD_MODE_IMMEDIATE &&
             spec->kind != CARD_ITEM_TELEMETRY &&
             spec->kind != CARD_ITEM_TOPOLOGY &&
             spec->kind != CARD_ITEM_LOG)
      ui_widget_connect_changed(item->control, on_immediate_changed, action);
  }
  return item->control;
}

static void on_card_activated(uiWIDGET *widget, void *userdata) {
  (void)widget;
  widgetCARD *card = userdata;
  if (!card)
    return;
  if (card->spec->page == CARD_PAGE_DASHBOARD &&
      card->ctx.request_navigate)
    card->ctx.request_navigate(card->ctx.frame, "daemon_settings", true);
  else if (card->spec->page == CARD_PAGE_CPU)
    popups_show_telemetry(card->ctx.parent, card->ctx.ipc, TELEMETRY_CPU,
                          NULL);
  else if (card->spec->page == CARD_PAGE_GPU)
    popups_show_telemetry(card->ctx.parent, card->ctx.ipc, TELEMETRY_GPU,
                          NULL);
}

static uiWIDGET *build_card(widgetCARD *card) {
  const cardSPEC *spec = card->spec;
  switch (spec->mode) {
  case CARD_MODE_CURRENT:
    card->root = ui_current_widget_new(spec->title, spec->clickable);
    break;
  case CARD_MODE_STAGED:
    card->root = ui_staged_widget_new(spec->title, false);
    break;
  case CARD_MODE_IMMEDIATE:
    card->root = ui_immediate_widget_new(spec->title);
    break;
  case CARD_MODE_DANGER:
    return ui_danger_widget_new(spec->title, "This action requires confirmation",
                                "Confirm", "Confirm Action",
                                "Apply this dangerous action?");
  }
  if (!card->root)
    return NULL;

  uiWIDGET *body = spec->mode == CARD_MODE_CURRENT
                       ? ui_current_widget_body(card->root)
                       : spec->mode == CARD_MODE_STAGED
                             ? ui_staged_widget_body(card->root)
                             : ui_immediate_widget_body(card->root);
  card->items = calloc(spec->item_count, sizeof(*card->items));
  if (!card->items)
    return card->root;

  cardVALUE values[CARD_MAX_VALUES] = {{0}};
  size_t count = 0;
  if (cards_populate(spec, ipc_model(card->ctx.ipc), values,
                     CARD_MAX_VALUES, &count) != ERR_SUCCESS)
    count = 0;
  for (size_t index = 0; index < spec->item_count; index++) {
    widgetITEM *item = &card->items[index];
    item->item = &spec->items[index];
    if (index < count)
      item->current = values[index];
    set_local_options(item);
    restore_local_value(card, item);
    uiWIDGET *control = new_item_control(card, item, index);
    if (!control)
      continue;
    uiWIDGET *row =
        spec->items[index].kind == CARD_ITEM_ACTION ||
                spec->items[index].kind == CARD_ITEM_LOG
            ? control
            : ui_form_row_new(spec->items[index].label,
                              spec->items[index].unit, control);
    item->row = row;
    ui_widget_append(body, row);
    ui_widget_set_visible(row, item->current.visible);
    if (spec->mode == CARD_MODE_STAGED)
      ui_staged_widget_watch_control(card->root, control);
  }
  if (spec->mode == CARD_MODE_STAGED) {
    ui_staged_widget_connect_default(card->root, on_staged_default, card);
    ui_staged_widget_connect_cancel(card->root, on_staged_cancel, card);
    ui_staged_widget_connect_apply(card->root, on_staged_apply, card);
    ui_staged_widget_connect_dirty(card->root, on_staged_dirty, card);
  }
  if (spec->mode == CARD_MODE_CURRENT && spec->clickable)
    ui_current_widget_connect_activated(card->root, on_card_activated, card);
  return card->root;
}

uiWIDGET *widgets_build_page(const pgCTX *ctx, cardPAGE page,
                             const char *page_id, const char *title) {
  if (!ctx || page >= CARD_PAGE_COUNT)
    return NULL;
  widgetPAGE *state = &g_pages[page];
  if (state->initialized)
    return state->root;
  state->initialized = true;
  state->root = view_add_page(ctx->view, page_id, title);
  if (!state->root)
    return NULL;
  state->count = (size_t)cards_page_count(ctx->cards, page);
  state->cards = calloc(state->count, sizeof(*state->cards));
  if (!state->cards && state->count > 0)
    return state->root;
  for (size_t index = 0; index < state->count; index++) {
    state->cards[index].ctx = *ctx;
    state->cards[index].spec = cards_page_at(ctx->cards, page, index);
    state->cards[index].local_interface =
        strcmp(state->cards[index].spec->id, "interface-theme") == 0;
    uiWIDGET *card = build_card(&state->cards[index]);
    if (card)
      ui_widget_append(state->root, card);
  }
  return state->root;
}

uiWIDGET *widgets_page_root(cardPAGE page) {
  return page < CARD_PAGE_COUNT ? g_pages[page].root : NULL;
}

void widgets_refresh_page(cardPAGE page) {
  if (page >= CARD_PAGE_COUNT || !g_pages[page].initialized)
    return;
  widgetPAGE *state = &g_pages[page];
  for (size_t index = 0; index < state->count; index++)
    populate_card(&state->cards[index], true);
}

bool widgets_page_has_dirty(cardPAGE page) {
  return page < CARD_PAGE_COUNT &&
         ui_tree_has_dirty(g_pages[page].root);
}

bool widgets_page_has_staged(cardPAGE page) {
  return page < CARD_PAGE_COUNT &&
         ui_tree_has_staged(g_pages[page].root);
}

bool widgets_page_apply_all(cardPAGE page) {
  return page < CARD_PAGE_COUNT &&
         ui_tree_apply_dirty(g_pages[page].root);
}

void widgets_page_cancel_all(cardPAGE page) {
  if (page < CARD_PAGE_COUNT)
    ui_tree_cancel_dirty(g_pages[page].root);
}

void widgets_page_default_all(cardPAGE page) {
  if (page < CARD_PAGE_COUNT)
    ui_tree_default_all(g_pages[page].root);
}

void widgets_page_interval_changed(cardPAGE page, unsigned interval_ms) {
  (void)page;
  (void)interval_ms;
}

bool widgets_set_item_text(cardPAGE page, const char *card_id,
                           const char *item_id, const char *text) {
  if (page >= CARD_PAGE_COUNT || !card_id || !item_id)
    return false;
  widgetPAGE *state = &g_pages[page];
  for (size_t card_index = 0; card_index < state->count; card_index++) {
    widgetCARD *card = &state->cards[card_index];
    if (!card->spec || strcmp(card->spec->id, card_id) != 0)
      continue;
    for (size_t item_index = 0; item_index < card->spec->item_count;
         item_index++) {
      widgetITEM *item = &card->items[item_index];
      if (!item->item || strcmp(item->item->id, item_id) != 0)
        continue;
      snprintf(item->current.text, sizeof(item->current.text), "%s",
               text ? text : "N/A");
      item->current.valid = 1;
      item->syncing = true;
      set_item_value(item, item->current.text);
      item->syncing = false;
      return true;
    }
  }
  return false;
}

void widgets_shutdown(void) {
  for (size_t page_index = 0; page_index < CARD_PAGE_COUNT; page_index++) {
    widgetPAGE *page = &g_pages[page_index];
    for (size_t card_index = 0; card_index < page->count; card_index++) {
      widgetCARD *card = &page->cards[card_index];
      for (size_t item_index = 0; item_index < card->spec->item_count;
           item_index++)
        free(card->items[item_index].callback_context);
      free(card->items);
    }
    free(page->cards);
    memset(page, 0, sizeof(*page));
  }
}
