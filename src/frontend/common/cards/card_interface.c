#include "cards.h"

static const cardOPTION k_themes[] = {
    {"Obsidian", "obsidian"}, {"Imperial", "imperial"},
    {"Breeze Slate & Blue", "lact"}, {"Light", "light"}, {"Dark", "dark"},
    {"System", "system"}};

static const cardITEM k_items[] = {
    {.id = "theme", .label = "Main Theme", .kind = CARD_ITEM_DROPDOWN,
     .binding = CARD_BIND_STUB, .options = k_themes,
     .option_count = sizeof(k_themes) / sizeof(k_themes[0]),
     .default_value = "obsidian", .backend_ready = 1},
    {.id = "color", .label = "Color", .kind = CARD_ITEM_DROPDOWN,
     .binding = CARD_BIND_STUB, .default_value = "theme-default",
     .backend_ready = 1},
    {.id = "font", .label = "Font", .kind = CARD_ITEM_DROPDOWN,
     .binding = CARD_BIND_STUB, .default_value = "theme-default",
     .backend_ready = 1},
    {.id = "font-size", .label = "Font Size", .kind = CARD_ITEM_NUMBER,
     .binding = CARD_BIND_STUB, .unit = "pt", .minimum = 8,
     .maximum = 32, .step = 1, .default_value = "12", .backend_ready = 1},
    {.id = "refresh-interval", .label = "Widget Update Interval",
     .kind = CARD_ITEM_NUMBER, .binding = CARD_BIND_STUB,
     .unit = "ms", .minimum = 250, .maximum = 5000, .step = 50,
     .default_value = "500", .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "interface-theme",
    .title = "Interface Theme",
    .page = CARD_PAGE_EXTRAS,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_interface_spec(void) { return &k_card; }