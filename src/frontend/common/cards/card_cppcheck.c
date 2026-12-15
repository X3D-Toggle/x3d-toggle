#include "cards.h"

#define CPPCHECK_TOGGLE(id_value, label_value, config_value)                   \
  {.id = id_value, .label = label_value, .kind = CARD_ITEM_TOGGLE,        \
   .binding = CARD_BIND_CONFIG, .config_key = config_value,               \
   .value_on = "enabled", .value_off = "disabled", .backend_ready = 1}

static const cardITEM k_items[] = {
    CPPCHECK_TOGGLE("all", "All Cppcheck Checks", "LINT_CPPCHECK_ALL"),
    CPPCHECK_TOGGLE("warnings", "Warning Messages",
                    "LINT_CPPCHECK_WARNING"),
    CPPCHECK_TOGGLE("style", "Coding Style Checks",
                    "LINT_CPPCHECK_STYLE"),
    CPPCHECK_TOGGLE("performance", "Performance Suggestions",
                    "LINT_CPPCHECK_PERFORMANCE"),
    CPPCHECK_TOGGLE("portability", "Portability Warnings",
                    "LINT_CPPCHECK_PORTABILITY"),
    CPPCHECK_TOGGLE("information", "Informational Messages",
                    "LINT_CPPCHECK_INFORMATION"),
    CPPCHECK_TOGGLE("unused", "Unused Functions and Variables",
                    "LINT_CPPCHECK_UNUSED"),
};

static const cardSPEC k_card = {
    .id = "cppcheck",
    .title = "Cppcheck Bug Hunting",
    .page = CARD_PAGE_DEVELOPER,
    .mode = CARD_MODE_IMMEDIATE,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_cppcheck_spec(void) { return &k_card; }