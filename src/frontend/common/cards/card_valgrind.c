#include "cards.h"

static const cardOPTION k_modes[] = {
    {"Full", "full"}, {"Summary", "summary"}, {"Disabled", "disabled"}};
static const cardOPTION k_kinds[] = {
    {"All", "all"}, {"Definite", "definite"}, {"Indirect", "indirect"},
    {"Possible", "possible"}, {"Reachable", "reachable"}};

static const cardITEM k_items[] = {
    {.id = "mode", .label = "Analysis Mode",
     .kind = CARD_ITEM_DROPDOWN, .binding = CARD_BIND_CONFIG,
     .config_key = "LINT_VALGRIND_MODE", .options = k_modes,
     .option_count = sizeof(k_modes) / sizeof(k_modes[0]),
     .backend_ready = 1},
    {.id = "kinds", .label = "Leak Kinds",
     .kind = CARD_ITEM_DROPDOWN, .binding = CARD_BIND_CONFIG,
     .config_key = "LINT_VALGRIND_KINDS", .options = k_kinds,
     .option_count = sizeof(k_kinds) / sizeof(k_kinds[0]),
     .backend_ready = 1},
    {.id = "origins", .label = "Origin Tracking",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "LINT_VALGRIND_ORIGINS", .value_on = "enabled",
     .value_off = "disabled", .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "valgrind",
    .title = "Valgrind Runtime Analysis",
    .page = CARD_PAGE_DEVELOPER,
    .mode = CARD_MODE_IMMEDIATE,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_valgrind_spec(void) { return &k_card; }