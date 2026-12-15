#include "cards.h"

#ifndef PACKAGE_VERSION_STR
#define PACKAGE_VERSION_STR "2.2.0"
#endif

static const cardITEM k_items[] = {
    {.id = "program", .label = "Program", .kind = CARD_ITEM_TELEMETRY,
     .binding = CARD_BIND_STATIC, .default_value = "X3D Toggle",
     .backend_ready = 1},
    {.id = "version", .label = "Version", .kind = CARD_ITEM_TELEMETRY,
     .binding = CARD_BIND_STATIC, .default_value = PACKAGE_VERSION_STR,
     .backend_ready = 1},
    {.id = "author", .label = "Author", .kind = CARD_ITEM_TELEMETRY,
     .binding = CARD_BIND_STATIC, .default_value = "Pyrotiger",
     .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "about",
    .title = "About",
    .page = CARD_PAGE_EXTRAS,
    .mode = CARD_MODE_CURRENT,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_about_spec(void) { return &k_card; }