#include "cards.h"

static const cardITEM k_items[] = {
    {.id = "pin-desktop", .label = "Pin to Desktop",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_STUB,
     .backend_ready = 0},
    {.id = "plasma-widget", .label = "KDE6 Plasma Widget",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_STUB,
     .backend_ready = 0},
    {.id = "sni-enabled", .label = "KDE6 SNI Enabled",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_STUB,
     .backend_ready = 0},
    {.id = "configure-widgets", .label = "Configure Widgets",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STUB},
    {.id = "sni-style", .label = "SNI Style", .kind = CARD_ITEM_DROPDOWN,
     .binding = CARD_BIND_STUB, .default_value = "Obsidian"},
    {.id = "force-unsupported", .label = "Force Show Unsupported Options",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "FORCE_UNSUPPORTED_DISPLAY",
     .button_id = "force-unsupported", .backend_ready = 1},
    {.id = "emergency-override", .label = "Emergency Override",
     .kind = CARD_ITEM_ACTION, .button_id = "emergency-override",
     .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "desktop-options",
    .title = "Desktop Widgets, SNI & Safety Options",
    .page = CARD_PAGE_EXTRAS,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_options_spec(void) { return &k_card; }