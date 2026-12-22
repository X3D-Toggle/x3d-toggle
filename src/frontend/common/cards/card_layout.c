#include "cards.h"

static const cardOPTION k_columns[] = {
    {"1 Column", "1"},
    {"2 Columns", "2"},
    {"3 Columns", "3"},
    {"4 Columns", "4"},
};

static const cardITEM k_items[] = {
    {.id = "card-columns",
     .label = "Number of Columns per Page",
     .kind = CARD_ITEM_DROPDOWN,
     .binding = CARD_BIND_STUB,
     .options = k_columns,
     .option_count = sizeof(k_columns) / sizeof(k_columns[0]),
     .default_value = "2",
     .backend_ready = 1},
    {.id = "card-reposition",
     .label = "Card Repositioning",
     .kind = CARD_ITEM_TOGGLE,
     .binding = CARD_BIND_STUB,
     .value_on = "1",
     .value_off = "0",
     .default_value = "1",
     .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "card-behavior",
    .title = "Card Behavior",
    .page = CARD_PAGE_EXTRAS,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_layout_spec(void) { return &k_card; }
