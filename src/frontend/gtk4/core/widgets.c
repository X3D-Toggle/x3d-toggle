#include "widgets.h"

#include "buttons.h"
#include "detached.h"
#include "error.h"
#include "libc.h"
#include "popups.h"

typedef struct {
  const cardITEM *item;
  cardVALUE current;
  gtkWIDGET *control;
  gtkWIDGET *row;
  sliderSTATE *slider;
  const char *const *option_values;
  size_t option_count;
  void *callback_context;
  bool syncing;
} widgetITEM;

typedef struct {
  const cardSPEC *spec;
  pgCTX ctx;
  gtkWIDGET *root;
  widgetITEM *items;
  bool local_interface;
  size_t apply_pending;
  bool apply_failed;
} widgetCARD;

typedef struct {
  bool initialized;
  bool refreshing;
  gtkWIDGET *root;
  gtkWIDGET *card_grid;
  widgetCARD *cards;
  size_t count;
} widgetPAGE;

typedef struct {
  widgetCARD *card;
  size_t item_index;
} widgetACTION;

typedef struct {
  gtkWIDGET *widget;
  uint64_t cap_mask;
} capBINDING;

typedef struct {
  pgCTX ctx;
  gtkWIDGET *card;
  widgetCALLBACK on_success;
  void *userdata;
  size_t pending;
  bool failed;
  uint64_t generation;
} stagedBATCH;

#define WIDGET_EXTRA_GRIDS_MAX 4

typedef struct {
  const char *page_key;
  gtkWIDGET *card_grid;
} widgetEXTRA_GRID;

static widgetPAGE g_pages[CARD_PAGE_COUNT];
static widgetEXTRA_GRID g_extra_grids[WIDGET_EXTRA_GRIDS_MAX];
static size_t g_extra_grid_count;
static capBINDING *g_caps;
static size_t g_cap_count;
static size_t g_cap_capacity;
static uint64_t g_widgets_generation = 1;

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
    (void)toast_show(card->ctx.toast, message, 3000);
}

static bool local_interface_item(const cardSPEC *card,
                                 const cardITEM *item) {
  return card && item && card->origin == CARD_ORIGIN_BUILTIN &&
         strcmp(card->id, "interface-theme") == 0;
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
          strcmp(item->id, "sni-style") == 0) ||
         strcmp(card->id, "profile-manager") == 0 ||
         (strcmp(card->id, "system-profile") == 0 &&
          (strcmp(item->id, "floor-frequency") == 0 ||
           strcmp(item->id, "save-profile") == 0 ||
           strcmp(item->id, "load-profile") == 0));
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
                          control_slider_get_int(item->slider));
    return length > 0 && (size_t)length < out_size;
  }
  switch (item->item->kind) {
  case CARD_ITEM_TOGGLE: {
    const char *value =
        widget_get_active(item->control)
            ? (item->item->value_on ? item->item->value_on : "1")
            : (item->item->value_off ? item->item->value_off : "0");
    int length = snprintf(out, out_size, "%s", value);
    return length > 0 && (size_t)length < out_size;
  }
  case CARD_ITEM_NUMBER:
    return snprintf(out, out_size, "%d",
                    widget_get_int(item->control)) > 0;
  case CARD_ITEM_DROPDOWN: {
    unsigned selected = widget_get_selected(item->control);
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
    return widget_get_text(item->control, out, out_size);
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
    control_slider_set_value(item->slider,
                        (double)parse_int_value(text, fallback, minimum,
                                                maximum));
    return;
  }
  switch (item->item->kind) {
  case CARD_ITEM_TOGGLE:
    widget_set_active(item->control, parse_bool_value(text, item->item));
    break;
  case CARD_ITEM_NUMBER:
    widget_set_int(
        item->control,
        parse_int_value(text, item->item->minimum, item->item->minimum,
                        item->item->maximum));
    break;
  case CARD_ITEM_DROPDOWN:
    widget_set_selected(item->control, option_index(item, text));
    break;
  case CARD_ITEM_INPUT:
  case CARD_ITEM_TELEMETRY:
  case CARD_ITEM_TOPOLOGY:
  case CARD_ITEM_LOG:
    widget_set_text(item->control, text);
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
    client_load_theme_prefs(&prefs);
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
  }
}

static bool apply_interface_theme(widgetCARD *card) {
  themePREFS prefs;
  client_load_theme_prefs(&prefs);
  for (size_t index = 0; index < card->spec->item_count; index++) {
    widgetITEM *item = &card->items[index];
    if (!item->control)
      continue;
    if (strcmp(item->item->id, "theme") == 0)
      prefs.theme_index = widget_get_selected(item->control);
    else if (strcmp(item->item->id, "color") == 0)
      prefs.color_index = widget_get_selected(item->control);
    else if (strcmp(item->item->id, "font") == 0)
      prefs.font_index = widget_get_selected(item->control);
    else if (strcmp(item->item->id, "font-size") == 0)
      prefs.font_size_pt = widget_get_int(item->control);
    else if (strcmp(item->item->id, "refresh-interval") == 0)
      prefs.update_interval_ms =
          (unsigned)widget_get_int(item->control);
  }
  if (!client_save_theme_prefs(&prefs))
    return false;
  themeVIEW_PREFS facade = {
      .theme_index = prefs.theme_index,
      .color_index = prefs.color_index,
      .font_index = prefs.font_index,
      .font_size_pt = prefs.font_size_pt,
      .update_interval_ms = prefs.update_interval_ms,
  };
  if (!theme_apply(&facade))
    return false;
  client_set_update_interval_ms(card->ctx.ipc, prefs.update_interval_ms);
  return true;
}

static void on_card_apply_result(const clientJOB_RESULT *result, void *userdata) {
  widgetCARD *card = userdata;
  if (!card || !result || card->apply_pending == 0)
    return;
  if (result->error != ERR_SUCCESS)
    card->apply_failed = true;
  else if (result->operation_id >= 0 &&
           (size_t)result->operation_id < card->spec->item_count) {
    widgetITEM *item = &card->items[result->operation_id];
    char value[CARD_TEXT_MAX] = {0};
    if (item_value_text(item, value, sizeof(value))) {
      snprintf(item->current.text, sizeof(item->current.text), "%s", value);
      item->current.valid = 1;
    }
  }
  card->apply_pending--;
  if (card->apply_pending != 0)
    return;
  widget_set_sensitive(card->root, true);
  if (card->apply_failed) {
    staged_set_dirty(card->root, true);
    show_message(card, "Apply failed; staged edits were preserved");
  } else {
    staged_set_dirty(card->root, false);
    show_message(card, "Changes applied");
    (void)client_queue_refresh(card->ctx.ipc, NULL, NULL);
  }
  notify_dirty(card);
}

static bool apply_card(widgetCARD *card, bool confirmed) {
  if (!card || !card->ctx.ipc || !card->spec)
    return false;
  if (card->local_interface)
    return apply_interface_theme(card);
  if (client_busy(card->ctx.ipc) || card->apply_pending != 0)
    return false;
  card->apply_failed = false;
  card->apply_pending = 0;
  for (size_t index = 0; index < card->spec->item_count; index++) {
    widgetITEM *item = &card->items[index];
    if (!item->control || !item_is_writable(item->item) ||
        !item->current.enabled)
      continue;
    char value[CARD_TEXT_MAX] = {0};
    if (!item_value_text(item, value, sizeof(value)))
      return false;
    if (strcmp(value, item->current.text) == 0)
      continue;
    if (!client_queue_card(card->ctx.ipc, card->spec, item->item, value,
                        confirmed, on_card_apply_result, card)) {
      card->apply_failed = true;
      break;
    }
    card->apply_pending++;
  }
  if (card->apply_pending == 0)
    return false;
  widget_set_sensitive(card->root, false);
  return !card->apply_failed;
}

static void on_staged_dirty(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  notify_dirty(userdata);
}

static bool on_staged_apply(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  widgetCARD *card = userdata;
  bool ok = apply_card(card, false);
  show_message(card, ok ? "Apply queued" :
                         "Apply could not be queued; edits were preserved");
  if (ok)
    notify_dirty(card);
  return ok;
}

static void populate_card(widgetCARD *card,
                          const clientCARD_SNAPSHOT *snapshot,
                          bool preserve_dirty) {
  if (!card || !card->spec || !card->ctx.ipc || !snapshot)
    return;
  const cardVALUE *values = snapshot->values;
  const size_t count = snapshot->value_count < card->spec->item_count
                           ? snapshot->value_count
                           : card->spec->item_count;
  bool syncing = card->root &&
                 card->spec->mode == CARD_MODE_STAGED;
  if (syncing)
    staged_set_syncing(card->root, true);
  for (size_t index = 0; index < count; index++) {
    card->items[index].current = values[index];
    restore_local_value(card, &card->items[index]);
    bool dirty =
        preserve_dirty && card->spec->mode == CARD_MODE_STAGED &&
        staged_get_dirty(card->root);
    if (!dirty) {
      card->items[index].syncing = true;
      set_item_value(&card->items[index], card->items[index].current.text);
      card->items[index].syncing = false;
    }
    if (card->items[index].control) {
      widget_set_visible(
          card->items[index].row ? card->items[index].row
                                 : card->items[index].control,
          card->items[index].current.visible);
      bool local =
          local_interface_item(card->spec, card->items[index].item) ||
          local_action_item(card->spec, card->items[index].item);
      widget_set_sensitive(card->items[index].control,
                              values[index].enabled || local);
    }
  }
  if (syncing)
    staged_set_syncing(card->root, false);
}

static void request_card_snapshot(widgetPAGE *page);

static void on_page_snapshot(const clientJOB_RESULT *result, void *userdata) {
  widgetPAGE *page = userdata;
  if (!page)
    return;
  page->refreshing = false;
  if (!result || result->kind != CLIENT_JOB_PAGE ||
      result->error != ERR_SUCCESS || !result->page_snapshot) {
    if (page->count > 0)
      show_message(&page->cards[0],
                   "Card state refresh failed; last values were retained");
    return;
  }
  const clientPAGE_SNAPSHOT *snapshot = result->page_snapshot;
  for (size_t card_index = 0; card_index < page->count; card_index++) {
    widgetCARD *card = &page->cards[card_index];
    for (size_t snapshot_index = 0;
         snapshot_index < snapshot->card_count; snapshot_index++) {
      const clientCARD_SNAPSHOT *candidate =
          &snapshot->cards[snapshot_index];
      if (strcmp(card->spec->id, candidate->card_id) == 0) {
        populate_card(card, candidate, true);
        break;
      }
    }
  }
}

static void request_card_snapshot(widgetPAGE *page) {
  if (!page || !page->initialized || page->refreshing || page->count == 0)
    return;
  widgetCARD *first = &page->cards[0];
  if (!client_queue_page(first->ctx.ipc, first->ctx.cards,
                         first->spec->page, on_page_snapshot, page)) {
    show_message(first, "Card state refresh could not be queued");
    return;
  }
  page->refreshing = true;
}

static void on_staged_cancel(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  widgetCARD *card = userdata;
  if (card) {
    for (size_t index = 0; index < card->spec->item_count; index++) {
      widgetITEM *item = &card->items[index];
      item->syncing = true;
      set_item_value(item, item->current.text);
      item->syncing = false;
    }
  }
  notify_dirty(userdata);
}

static void on_staged_default(gtkWIDGET *widget, void *userdata) {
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

static void on_action_result(const clientJOB_RESULT *result, void *userdata) {
  widgetACTION *action = userdata;
  if (!action)
    return;
  show_message(action->card,
               result && result->error == ERR_SUCCESS
                   ? "Action completed"
                   : "Action failed; no automatic retry");
  if (result && result->error == ERR_SUCCESS && action->card)
    (void)client_queue_refresh(action->card->ctx.ipc, NULL, NULL);
  free(action);
}

static bool queue_action(widgetACTION *action, const cardITEM *item,
                         bool confirmed) {
  if (!action || !action->card || !item)
    return false;
  widgetACTION *queued = malloc(sizeof(*queued));
  if (!queued)
    return false;
  *queued = *action;
  if (client_queue_card(queued->card->ctx.ipc, queued->card->spec, item,
                     NULL, confirmed, on_action_result, queued))
    return true;
  free(queued);
  return false;
}

static void apply_confirmed(dialogCHOICE choice, void *userdata) {
  widgetACTION *action = userdata;
  if (!action || choice != DIALOG_CONFIRM)
    return;
  widgetCARD *card = action->card;
  const cardITEM *item = &card->spec->items[action->item_index];
  (void)item;
  if (!queue_action(action, item, true))
    show_message(card, "Action could not be queued");
}

static void destroy_action(void *userdata) { free(userdata); }

static void on_action_clicked(gtkWIDGET *widget, void *userdata) {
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
    if (strcmp(card->spec->id, "profile-manager") == 0) {
      popups_show_profile_mgmt(card->ctx.parent, card->ctx.ipc);
      return;
    }
    if (strcmp(card->spec->id, "system-profile") == 0) {
      if (strcmp(item->id, "save-profile") == 0 ||
          strcmp(item->id, "load-profile") == 0)
        popups_show_profile_mgmt(card->ctx.parent, card->ctx.ipc);
      else
        popups_show_floor_freq(card->ctx.parent, card->ctx.ipc);
      return;
    }
    if (strcmp(card->spec->id, "journal-audits") == 0 &&
        strcmp(item->id, "archive-session") == 0)
      popups_show_journal_maint(card->ctx.parent, false);
    else if (strcmp(card->spec->id, "journal-audits") == 0 &&
             strcmp(item->id, "manual-rotation") == 0)
      popups_show_journal_maint(card->ctx.parent, true);
    else if (strcmp(card->spec->id, "journal-audits") == 0 &&
             strcmp(item->id, "dry-run") == 0)
      popups_show_dry_run(card->ctx.parent, card->ctx.ipc);
    else if (strcmp(card->spec->id, "ccd-topology") == 0)
      popups_show_topology_map(card->ctx.parent, card->ctx.ipc);
    else if (strcmp(item->id, "sni-style") == 0)
      popups_show_sni_style(card->ctx.parent, card->ctx.ipc);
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
    dialogACTION actions[] = {
        {"cancel", "Cancel", DIALOG_CANCEL, false, false},
        {"confirm", "Confirm", DIALOG_CONFIRM, true, true},
    };
    if (!dialog_choice(card->ctx.parent, "Confirm Action", item->label,
                          actions, sizeof(actions) / sizeof(actions[0]),
                          DIALOG_CANCEL, DIALOG_CANCEL,
                          apply_confirmed, confirmation, destroy_action))
      destroy_action(confirmation);
    return;
  }
  if (!queue_action(action, item, false))
    show_message(card, "Action could not be queued");
}

static void on_immediate_result(const clientJOB_RESULT *result, void *userdata) {
  widgetACTION *action = userdata;
  if (!action || !action->card)
    return;
  widgetCARD *card = action->card;
  widgetITEM *item = &card->items[action->item_index];
  item->syncing = false;
  if (!result || result->error != ERR_SUCCESS) {
    set_item_value(item, item->current.text);
    show_message(card, "Immediate update failed; restored last value");
    return;
  }
  char value[CARD_TEXT_MAX] = {0};
  if (item_value_text(item, value, sizeof(value))) {
    snprintf(item->current.text, sizeof(item->current.text), "%s", value);
    item->current.valid = 1;
  }
  (void)client_queue_refresh(card->ctx.ipc, NULL, NULL);
}

static void on_immediate_changed(gtkWIDGET *widget, void *userdata) {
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
      !client_queue_card(card->ctx.ipc, card->spec, item->item, value, false,
                      on_immediate_result, action)) {
    show_message(card, "Immediate update failed; restoring last value");
    item->syncing = true;
    set_item_value(item, item->current.text);
    item->syncing = false;
    return;
  }
  item->syncing = true;
}

static gtkWIDGET *new_item_control(widgetCARD *card, widgetITEM *item,
                                   size_t index) {
  const cardITEM *spec = item->item;
  switch (spec->kind) {
  case CARD_ITEM_TOGGLE:
    item->control = control_toggle_new(spec->label);
    break;
  case CARD_ITEM_SLIDER: {
    int minimum = spec->minimum;
    int maximum = spec->maximum;
    if (maximum <= minimum)
      maximum = minimum + 1;
    int initial =
        parse_int_value(item->current.text, minimum, minimum, maximum);
    item->slider =
        control_slider_new((double)minimum, (double)maximum,
                      (double)(spec->step > 0 ? spec->step : 1),
                      (double)initial, spec->unit);
    item->control = control_slider_widget(item->slider);
    break;
  }
  case CARD_ITEM_NUMBER:
    item->control =
        control_number_new(spec->minimum, spec->maximum, spec->step,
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
    item->control = count ? control_dropdown_new(labels, count)
                          : control_entry_new(spec->label);
    break;
  }
  case CARD_ITEM_INPUT:
    item->control = control_entry_new(spec->label);
    break;
  case CARD_ITEM_ACTION:
    item->control = control_action_button_new(spec->label);
    break;
  case CARD_ITEM_LOG: {
    gtkWIDGET *view = control_text_view_new(item->current.text, false);
    item->control = control_scrolled_new(view);
    break;
  }
  case CARD_ITEM_TELEMETRY:
    item->control = control_label_new(item->current.text);
    break;
  case CARD_ITEM_TOPOLOGY:
    item->control = control_popup_button_new("View Topology");
    break;
  case CARD_ITEM_COUNT:
    break;
  }
  if (!item->control)
    return NULL;

  bool local =
      local_interface_item(card->spec, spec) ||
      local_action_item(card->spec, spec);
  widget_set_sensitive(item->control, item->current.enabled || local);
  set_item_value(item, item->current.text);

  widgetACTION *action = calloc(1, sizeof(*action));
  if (action) {
    action->card = card;
    action->item_index = index;
    item->callback_context = action;
    if (spec->kind == CARD_ITEM_ACTION || spec->kind == CARD_ITEM_TOPOLOGY)
      widget_connect_clicked(item->control, on_action_clicked, action);
    else if (card->spec->mode == CARD_MODE_IMMEDIATE &&
             spec->kind != CARD_ITEM_TELEMETRY &&
             spec->kind != CARD_ITEM_TOPOLOGY &&
             spec->kind != CARD_ITEM_LOG)
      widget_connect_changed(item->control, on_immediate_changed, action);
  }
  return item->control;
}

static void on_card_activated(gtkWIDGET *widget, void *userdata) {
  (void)widget;
  widgetCARD *card = userdata;
  if (!card)
    return;
  if (card->spec->page == CARD_PAGE_DASHBOARD &&
      card->ctx.request_navigate)
    card->ctx.request_navigate(card->ctx.frame, "service_settings", true);
  else if (card->spec->page == CARD_PAGE_CPU)
    popups_show_telemetry(card->ctx.parent, card->ctx.ipc, TELEMETRY_CPU,
                          NULL);
  else if (card->spec->page == CARD_PAGE_GPU)
    popups_show_telemetry(card->ctx.parent, card->ctx.ipc, TELEMETRY_GPU,
                          NULL);
}

static gtkWIDGET *build_card(widgetCARD *card) {
  const cardSPEC *spec = card->spec;
  switch (spec->mode) {
  case CARD_MODE_CURRENT:
    card->root = card_current_new(spec->title, spec->clickable);
    break;
  case CARD_MODE_STAGED:
    card->root = staged_new(spec->title, false);
    break;
  case CARD_MODE_IMMEDIATE:
    card->root = immediate_new(spec->title);
    break;
  case CARD_MODE_DANGER:
    return danger_new(spec->title, "This action requires confirmation",
                                "Confirm", "Confirm Action",
                                "Apply this dangerous action?");
  }
  if (!card->root)
    return NULL;

  gtkWIDGET *body = spec->mode == CARD_MODE_CURRENT
                       ? card_current_body(card->root)
                       : spec->mode == CARD_MODE_STAGED
                             ? staged_body(card->root)
                             : immediate_body(card->root);
  card->items = calloc(spec->item_count, sizeof(*card->items));
  if (!card->items)
    return card->root;

  for (size_t index = 0; index < spec->item_count; index++) {
    widgetITEM *item = &card->items[index];
    item->item = &spec->items[index];
    snprintf(item->current.text, sizeof(item->current.text), "%s",
             item->item->default_value ? item->item->default_value : "");
    item->current.visible = 1;
    item->current.enabled = 0;
    set_local_options(item);
    restore_local_value(card, item);
    gtkWIDGET *control = new_item_control(card, item, index);
    if (!control)
      continue;
    gtkWIDGET *row =
        spec->items[index].kind == CARD_ITEM_ACTION ||
                spec->items[index].kind == CARD_ITEM_LOG
            ? control
            : control_form_row_new(spec->items[index].label,
                              spec->items[index].unit, control);
    item->row = row;
    widget_append(body, row);
    widget_set_visible(row, item->current.visible);
    if (spec->mode == CARD_MODE_STAGED)
      staged_watch_control(card->root, control);
  }
  if (spec->mode == CARD_MODE_STAGED) {
    staged_connect_default(card->root, on_staged_default, card);
    staged_connect_cancel(card->root, on_staged_cancel, card);
    staged_connect_apply(card->root, on_staged_apply, card);
    staged_connect_dirty(card->root, on_staged_dirty, card);
  }
  if (spec->mode == CARD_MODE_CURRENT && spec->clickable)
    card_current_connect_activated(card->root, on_card_activated, card);
  return card->root;
}

gtkWIDGET *widgets_build_page(const pgCTX *ctx, cardPAGE page,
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
    gtkWIDGET *card = build_card(&state->cards[index]);
    if (card)
      widget_append(state->root, card);
  }
  return state->root;
}

void widgets_register_page_root(cardPAGE page, gtkWIDGET *root) {
  if (page >= CARD_PAGE_COUNT)
    return;
  g_pages[page].root = root;
  g_pages[page].initialized = (root != NULL);
}

static const char *page_layout_key(cardPAGE page) {
  switch (page) {
  case CARD_PAGE_DASHBOARD:
    return "dashboard";
  case CARD_PAGE_CPU:
    return "cpu";
  case CARD_PAGE_GPU:
    return "gpu";
  case CARD_PAGE_THREAD:
    return "threads";
  case CARD_PAGE_SERVICE:
    return "service_settings";
  case CARD_PAGE_PROFILE:
    return "profiles";
  case CARD_PAGE_ADVANCED:
    return "advanced";
  case CARD_PAGE_DEVELOPER:
    return "developer";
  case CARD_PAGE_EXTRAS:
    return "extras";
  default:
    return NULL;
  }
}

static void on_card_grid_reordered(const char *page_key, const char *order_csv,
                                   void *userdata) {
  (void)userdata;
  if (page_key && order_csv)
    (void)client_save_card_order(page_key, order_csv);
}

void widgets_register_card_grid(cardPAGE page, gtkWIDGET *grid) {
  if (page >= CARD_PAGE_COUNT)
    return;
  g_pages[page].card_grid = grid;
  if (!grid)
    return;
  const char *key = page_layout_key(page);
  themePREFS prefs;
  client_load_theme_prefs(&prefs);
  control_card_grid_set_reposition(grid, prefs.card_reposition);
  if (key) {
    char saved[1024];
    if (client_load_card_order(key, saved, sizeof(saved)))
      control_card_grid_set_order(grid, saved);
    control_card_grid_connect_reordered(grid, key, on_card_grid_reordered,
                                        NULL);
  }
}

void widgets_register_extra_card_grid(const char *page_key, gtkWIDGET *grid) {
  if (!page_key || !page_key[0] || !grid)
    return;
  size_t slot = g_extra_grid_count;
  for (size_t i = 0; i < g_extra_grid_count; i++) {
    if (g_extra_grids[i].page_key &&
        strcmp(g_extra_grids[i].page_key, page_key) == 0) {
      slot = i;
      break;
    }
  }
  if (slot >= WIDGET_EXTRA_GRIDS_MAX)
    return;
  g_extra_grids[slot].page_key = page_key;
  g_extra_grids[slot].card_grid = grid;
  if (slot == g_extra_grid_count)
    g_extra_grid_count++;

  themePREFS prefs;
  client_load_theme_prefs(&prefs);
  control_card_grid_set_reposition(grid, prefs.card_reposition);
  char saved[1024];
  if (client_load_card_order(page_key, saved, sizeof(saved)))
    control_card_grid_set_order(grid, saved);
  control_card_grid_connect_reordered(grid, page_key, on_card_grid_reordered,
                                      NULL);
}

void widgets_set_card_columns(unsigned columns) {
  for (size_t page = 0; page < CARD_PAGE_COUNT; page++) {
    if (g_pages[page].card_grid)
      control_card_grid_set_columns(g_pages[page].card_grid, columns);
  }
  for (size_t i = 0; i < g_extra_grid_count; i++) {
    if (g_extra_grids[i].card_grid)
      control_card_grid_set_columns(g_extra_grids[i].card_grid, columns);
  }
}

void widgets_set_card_reposition(bool enabled) {
  for (size_t page = 0; page < CARD_PAGE_COUNT; page++) {
    if (g_pages[page].card_grid)
      control_card_grid_set_reposition(g_pages[page].card_grid, enabled);
  }
  for (size_t i = 0; i < g_extra_grid_count; i++) {
    if (g_extra_grids[i].card_grid)
      control_card_grid_set_reposition(g_extra_grids[i].card_grid, enabled);
  }
}

void widgets_append_dropin_cards(const pgCTX *ctx, cardPAGE page,
                                 gtkWIDGET *page_root) {
  if (!ctx || !ctx->cards || !page_root || page >= CARD_PAGE_COUNT)
    return;
  widgetPAGE *state = &g_pages[page];
  if (!state->root)
    state->root = page_root;
  state->initialized = true;
  if (state->cards)
    return;

  size_t total = (size_t)cards_page_count(ctx->cards, page);
  size_t dropin_count = 0;
  for (size_t i = 0; i < total; i++) {
    const cardSPEC *spec = cards_page_at(ctx->cards, page, i);
    if (spec && spec->origin != CARD_ORIGIN_BUILTIN)
      dropin_count++;
  }
  if (dropin_count == 0)
    return;

  state->cards = calloc(dropin_count, sizeof(*state->cards));
  if (!state->cards)
    return;
  state->count = 0;
  for (size_t i = 0; i < total; i++) {
    const cardSPEC *spec = cards_page_at(ctx->cards, page, i);
    if (!spec || spec->origin == CARD_ORIGIN_BUILTIN)
      continue;
    widgetCARD *card = &state->cards[state->count];
    card->ctx = *ctx;
    card->spec = spec;
    card->local_interface = false;
    gtkWIDGET *widget = build_card(card);
    if (widget) {
      if (state->card_grid && page_root == state->card_grid)
        control_card_grid_append_named(page_root, widget, spec->id);
      else
        widget_append(page_root, widget);
      state->count++;
    }
  }
  if (state->card_grid && state->count > 0) {
    const char *key = page_layout_key(page);
    char saved[1024];
    if (key && client_load_card_order(key, saved, sizeof(saved)))
      control_card_grid_set_order(state->card_grid, saved);
  }
}

void widgets_refresh_dropin_cards(cardPAGE page) {
  if (page >= CARD_PAGE_COUNT || !g_pages[page].initialized ||
      g_pages[page].count == 0)
    return;
  request_card_snapshot(&g_pages[page]);
}

void widgets_bind_cap(gtkWIDGET *widget, uint64_t cap_mask) {
  if (!widget || cap_mask == 0)
    return;
  for (size_t i = 0; i < g_cap_count; i++) {
    if (g_caps[i].widget == widget) {
      g_caps[i].cap_mask = cap_mask;
      return;
    }
  }
  if (g_cap_count == g_cap_capacity) {
    size_t next_cap = g_cap_capacity ? g_cap_capacity * 2 : 16;
    capBINDING *grown = realloc(g_caps, next_cap * sizeof(*grown));
    if (!grown)
      return;
    g_caps = grown;
    g_cap_capacity = next_cap;
  }
  g_caps[g_cap_count].widget = widget;
  g_caps[g_cap_count].cap_mask = cap_mask;
  g_cap_count++;
}

void widgets_sync_caps(const guiIPC *ipc) {
  if (!ipc)
    return;
  for (size_t i = 0; i < g_cap_count; i++) {
    if (!g_caps[i].widget)
      continue;
    bool visible = client_has_cap(ipc, g_caps[i].cap_mask);
    if (!visible && widget_tree_has_dirty(g_caps[i].widget))
      widget_tree_cancel_dirty(g_caps[i].widget);
    widget_set_visible(g_caps[i].widget, visible);
  }
}

static void on_staged_batch_result(const clientJOB_RESULT *result,
                                   void *userdata) {
  stagedBATCH *batch = userdata;
  if (!batch || batch->pending == 0)
    return;
  if (!result || result->error != ERR_SUCCESS)
    batch->failed = true;
  batch->pending--;
  if (batch->pending != 0)
    return;
  if (batch->generation == g_widgets_generation && batch->card) {
    widget_set_sensitive(batch->card, true);
    if (batch->failed) {
      staged_set_dirty(batch->card, true);
      if (batch->ctx.toast)
        (void)toast_show(batch->ctx.toast,
                         "Apply failed; staged edits were preserved", 3000);
    } else {
      staged_set_dirty(batch->card, false);
      if (batch->on_success)
        batch->on_success(batch->card, batch->userdata);
      if (batch->ctx.toast)
        (void)toast_show(batch->ctx.toast, "Changes applied", 3000);
      if (batch->ctx.ipc)
        (void)client_queue_refresh(batch->ctx.ipc, NULL, NULL);
    }
    if (batch->ctx.notify_dirty)
      batch->ctx.notify_dirty(batch->card, batch->ctx.notify_dirty_data);
  }
  free(batch);
}

bool widgets_queue_staged_commands(const pgCTX *ctx, gtkWIDGET *staged_card,
                                   const char *const *commands,
                                   size_t command_count,
                                   widgetCALLBACK on_success, void *userdata) {
  if (!ctx || !ctx->ipc || !staged_card || !commands || command_count == 0)
    return false;
  stagedBATCH *batch = calloc(1, sizeof(*batch));
  if (!batch)
    return false;
  batch->ctx = *ctx;
  batch->card = staged_card;
  batch->on_success = on_success;
  batch->userdata = userdata;
  batch->generation = g_widgets_generation;

  for (size_t i = 0; i < command_count; i++) {
    if (!commands[i] || !commands[i][0])
      continue;
    if (!client_queue_command(ctx->ipc, (int)i, commands[i],
                              on_staged_batch_result, batch)) {
      batch->failed = true;
      break;
    }
    batch->pending++;
  }
  if (batch->pending == 0) {
    free(batch);
    if (ctx->toast)
      (void)toast_show(ctx->toast,
                       "Apply could not be queued; edits were preserved", 3000);
    return false;
  }
  widget_set_sensitive(staged_card, false);
  return !batch->failed;
}

gtkWIDGET *widgets_page_root(cardPAGE page) {
  return page < CARD_PAGE_COUNT ? g_pages[page].root : NULL;
}

void widgets_refresh_page(cardPAGE page) {
  if (page >= CARD_PAGE_COUNT || !g_pages[page].initialized)
    return;
  request_card_snapshot(&g_pages[page]);
}

bool widgets_page_has_dirty(cardPAGE page) {
  return page < CARD_PAGE_COUNT &&
         widget_tree_has_dirty(g_pages[page].root);
}

bool widgets_page_has_staged(cardPAGE page) {
  return page < CARD_PAGE_COUNT &&
         widget_tree_has_staged(g_pages[page].root);
}

bool widgets_page_apply_all(cardPAGE page) {
  return page < CARD_PAGE_COUNT &&
         widget_tree_apply_dirty(g_pages[page].root);
}

void widgets_page_cancel_all(cardPAGE page) {
  if (page < CARD_PAGE_COUNT)
    widget_tree_cancel_dirty(g_pages[page].root);
}

void widgets_page_default_all(cardPAGE page) {
  if (page < CARD_PAGE_COUNT)
    widget_tree_default_all(g_pages[page].root);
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

void widgets_op_command(widgetOP *op, const char *command) {
  if (!op)
    return;
  memset(op, 0, sizeof(*op));
  op->command = command;
}

void widgets_op_item(widgetOP *op, const char *card_id, const char *item_id,
                     const char *value) {
  if (!op)
    return;
  memset(op, 0, sizeof(*op));
  op->card_id = card_id;
  op->item_id = item_id;
  snprintf(op->value, sizeof(op->value), "%s", value ? value : "");
}

static const cardITEM *find_card_item(const cardREGISTRY *cards,
                                      const char *card_id,
                                      const char *item_id,
                                      const cardSPEC **spec_out,
                                      size_t *index_out) {
  const cardSPEC *spec = cards && card_id ? cards_find(cards, card_id) : NULL;
  if (!spec || !item_id)
    return NULL;
  for (size_t i = 0; i < spec->item_count; i++) {
    if (spec->items[i].id && strcmp(spec->items[i].id, item_id) == 0) {
      if (spec_out)
        *spec_out = spec;
      if (index_out)
        *index_out = i;
      return &spec->items[i];
    }
  }
  return NULL;
}

bool widgets_queue_staged_ops(const pgCTX *ctx, gtkWIDGET *staged_card,
                              const widgetOP *ops, size_t op_count,
                              widgetCALLBACK on_success, void *userdata) {
  if (!ctx || !ctx->ipc || !staged_card || !ops || op_count == 0)
    return false;
  stagedBATCH *batch = calloc(1, sizeof(*batch));
  if (!batch)
    return false;
  batch->ctx = *ctx;
  batch->card = staged_card;
  batch->on_success = on_success;
  batch->userdata = userdata;
  batch->generation = g_widgets_generation;

  for (size_t i = 0; i < op_count; i++) {
    bool queued = false;
    if (ops[i].command && ops[i].command[0]) {
      queued = client_queue_command(ctx->ipc, (int)i, ops[i].command,
                                    on_staged_batch_result, batch);
    } else if (ops[i].card_id && ops[i].item_id) {
      const cardSPEC *spec = NULL;
      const cardITEM *item = find_card_item(ctx->cards, ops[i].card_id,
                                            ops[i].item_id, &spec, NULL);
      if (!item)
        continue;
      queued = client_queue_card(ctx->ipc, spec, item,
                                 ops[i].value[0] ? ops[i].value : NULL, false,
                                 on_staged_batch_result, batch);
    } else {
      continue;
    }
    if (!queued) {
      batch->failed = true;
      break;
    }
    batch->pending++;
  }
  if (batch->pending == 0) {
    free(batch);
    if (ctx->toast)
      (void)toast_show(ctx->toast,
                       "Apply could not be queued; edits were preserved", 3000);
    return false;
  }
  widget_set_sensitive(staged_card, false);
  return !batch->failed;
}

typedef struct {
  widgetSNAPSHOT_CALLBACK callback;
  void *userdata;
  uint64_t generation;
} snapshotREQUEST;

static void on_snapshot_result(const clientJOB_RESULT *result, void *userdata) {
  snapshotREQUEST *request = userdata;
  if (!request)
    return;
  if (request->generation == g_widgets_generation && request->callback &&
      result && result->error == ERR_SUCCESS && result->page_snapshot)
    request->callback(result->page_snapshot, request->userdata);
  free(request);
}

bool widgets_request_snapshot(const pgCTX *ctx, cardPAGE page,
                              widgetSNAPSHOT_CALLBACK callback,
                              void *userdata) {
  if (!ctx || !ctx->ipc || !ctx->cards || !callback || page >= CARD_PAGE_COUNT)
    return false;
  snapshotREQUEST *request = calloc(1, sizeof(*request));
  if (!request)
    return false;
  request->callback = callback;
  request->userdata = userdata;
  request->generation = g_widgets_generation;
  if (!client_queue_page(ctx->ipc, ctx->cards, page, on_snapshot_result,
                         request)) {
    free(request);
    return false;
  }
  return true;
}

const char *widgets_snapshot_text(const clientPAGE_SNAPSHOT *snapshot,
                                  const cardREGISTRY *cards,
                                  const char *card_id, const char *item_id) {
  if (!snapshot || !card_id || !item_id)
    return NULL;
  size_t index = 0;
  if (!find_card_item(cards, card_id, item_id, NULL, &index))
    return NULL;
  for (size_t i = 0; i < snapshot->card_count; i++) {
    const clientCARD_SNAPSHOT *card = &snapshot->cards[i];
    if (strcmp(card->card_id, card_id) != 0)
      continue;
    if (index >= card->value_count || !card->values[index].text[0])
      return NULL;
    return card->values[index].text;
  }
  return NULL;
}

bool widgets_text_is_true(const char *text) {
  if (!text || !text[0])
    return false;
  return strcmp(text, "1") == 0 || strcmp(text, "2") == 0 ||
         strcasecmp(text, "true") == 0 || strcasecmp(text, "on") == 0 ||
         strcasecmp(text, "yes") == 0 || strcasecmp(text, "enabled") == 0;
}

static void free_card_items(widgetCARD *card) {
  if (!card)
    return;
  if (card->items && card->spec) {
    for (size_t item_index = 0; item_index < card->spec->item_count;
         item_index++)
      free(card->items[item_index].callback_context);
  }
  free(card->items);
  card->items = NULL;
  card->root = NULL;
  card->spec = NULL;
}

#define WIDGET_STANDALONE_MAX 12
static widgetCARD g_standalone[WIDGET_STANDALONE_MAX];
static uint64_t g_standalone_gen[WIDGET_STANDALONE_MAX];

typedef struct {
  size_t slot;
  uint64_t generation;
} standaloneSNAP_CTX;

static void on_standalone_snapshot(const clientPAGE_SNAPSHOT *snapshot,
                                   void *userdata) {
  standaloneSNAP_CTX *sctx = userdata;
  if (!sctx)
    return;
  if (sctx->slot < WIDGET_STANDALONE_MAX &&
      sctx->generation == g_standalone_gen[sctx->slot] &&
      g_standalone[sctx->slot].spec && snapshot) {
    widgetCARD *card = &g_standalone[sctx->slot];
    for (size_t i = 0; i < snapshot->card_count; i++) {
      if (strcmp(card->spec->id, snapshot->cards[i].card_id) == 0) {
        populate_card(card, &snapshot->cards[i], true);
        break;
      }
    }
  }
  free(sctx);
}

gtkWIDGET *widgets_build_standalone_card(const pgCTX *ctx,
                                         const cardSPEC *spec) {
  if (!ctx || !spec)
    return NULL;
  size_t slot = WIDGET_STANDALONE_MAX;
  for (size_t i = 0; i < WIDGET_STANDALONE_MAX; i++) {
    if (g_standalone[i].spec && strcmp(g_standalone[i].spec->id, spec->id) == 0) {
      free_card_items(&g_standalone[i]);
      slot = i;
      break;
    }
    if (!g_standalone[i].spec && slot == WIDGET_STANDALONE_MAX)
      slot = i;
  }
  if (slot >= WIDGET_STANDALONE_MAX)
    return NULL;
  memset(&g_standalone[slot], 0, sizeof(g_standalone[slot]));
  g_standalone_gen[slot]++;
  g_standalone[slot].ctx = *ctx;
  g_standalone[slot].spec = spec;
  g_standalone[slot].local_interface =
      strcmp(spec->id, "interface-theme") == 0;
  gtkWIDGET *root = build_card(&g_standalone[slot]);
  if (!root) {
    free_card_items(&g_standalone[slot]);
    return NULL;
  }
  if (spec->mode == CARD_MODE_STAGED) {
    /* Standalone cards have their own Apply/Cancel/Default actions wired by caller or staged_new */
  }
  standaloneSNAP_CTX *sctx = calloc(1, sizeof(*sctx));
  if (sctx) {
    sctx->slot = slot;
    sctx->generation = g_standalone_gen[slot];
    if (!widgets_request_snapshot(ctx, spec->page, on_standalone_snapshot, sctx))
      free(sctx);
  }
  return root;
}

void widgets_destroy_standalone_card(const char *card_id) {
  if (!card_id || !card_id[0])
    return;
  for (size_t i = 0; i < WIDGET_STANDALONE_MAX; i++) {
    if (g_standalone[i].spec && strcmp(g_standalone[i].spec->id, card_id) == 0) {
      g_standalone_gen[i]++;
      free_card_items(&g_standalone[i]);
    }
  }
}

void widgets_shutdown(void) {
  g_widgets_generation++;
  free(g_caps);
  g_caps = NULL;
  g_cap_count = 0;
  g_cap_capacity = 0;
  memset(g_extra_grids, 0, sizeof(g_extra_grids));
  g_extra_grid_count = 0;
  for (size_t i = 0; i < WIDGET_STANDALONE_MAX; i++) {
    g_standalone_gen[i]++;
    free_card_items(&g_standalone[i]);
  }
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
