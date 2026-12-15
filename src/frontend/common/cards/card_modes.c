#include "cards.h"

static const cardITEM k_items[] = {
    {.id = "mode-cache", .label = "Cache", .kind = CARD_ITEM_ACTION,
     .apply_command = "SET_MODE cache", .backend_ready = 1},
    {.id = "mode-cache-no-irq", .label = "Cache (--no-irq)",
     .kind = CARD_ITEM_ACTION, .apply_command = "SET_MODE cache --no-irq",
     .backend_ready = 1},
    {.id = "mode-frequency", .label = "Frequency",
     .kind = CARD_ITEM_ACTION, .apply_command = "SET_MODE frequency",
     .backend_ready = 1},
    {.id = "mode-dual", .label = "Dual", .kind = CARD_ITEM_ACTION,
     .apply_command = "SET_MODE dual", .backend_ready = 1},
    {.id = "mode-default", .label = "Default",
     .kind = CARD_ITEM_ACTION, .apply_command = "SET_MODE default",
     .backend_ready = 1},
    {.id = "mode-auto", .label = "Auto / Reset",
     .kind = CARD_ITEM_ACTION, .apply_command = "SET_MODE auto",
     .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "hardware-modes",
    .title = "Hardware Modes",
    .page = CARD_PAGE_CPU,
    .mode = CARD_MODE_IMMEDIATE,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_modes_spec(void) { return &k_card; }