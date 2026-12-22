#include "card_switcher.h"

static const char *const k_mode_commands[MODE_COUNT] = {
    "SET_MODE cache", "SET_MODE frequency", "SET_MODE dual",
    "SET_MODE default", "SET_MODE auto"};

static const cardITEM k_items[] = {
    {.id = "cache",
     .label = "Cache",
     .kind = CARD_ITEM_ACTION,
     .apply_command = "SET_MODE cache",
     .backend_ready = 1},
    {.id = "frequency",
     .label = "Frequency",
     .kind = CARD_ITEM_ACTION,
     .apply_command = "SET_MODE frequency",
     .backend_ready = 1},
    {.id = "dual",
     .label = "Dual",
     .kind = CARD_ITEM_ACTION,
     .apply_command = "SET_MODE dual",
     .backend_ready = 1},
    {.id = "default",
     .label = "Default",
     .kind = CARD_ITEM_ACTION,
     .apply_command = "SET_MODE default",
     .backend_ready = 1},
    {.id = "auto",
     .label = "Auto",
     .kind = CARD_ITEM_ACTION,
     .apply_command = "SET_MODE auto",
     .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "quick-mode-switcher",
    .title = "Quick Mode Switcher",
    .page = CARD_PAGE_DASHBOARD,
    .mode = CARD_MODE_IMMEDIATE,
    .origin = CARD_ORIGIN_BUILTIN,
    .detached_allowed = 1,
    .clickable = 0,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_switcher_spec(void) { return &k_card; }

const char *card_switcher_mode_command(modeCHOICE choice) {
  if (choice < MODE_CACHE || choice >= MODE_COUNT)
    return NULL;
  return k_mode_commands[choice];
}