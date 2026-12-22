#include "cards.h"

#define CLANG_TOGGLE(id_value, label_value, config_value)                      \
  {.id = id_value, .label = label_value, .kind = CARD_ITEM_TOGGLE,        \
   .binding = CARD_BIND_CONFIG, .config_key = config_value,               \
   .value_on = "enabled", .value_off = "disabled", .backend_ready = 1}

static const cardITEM k_items[] = {
    CLANG_TOGGLE("diagnostics", "Diagnostics", "LINT_CLANG_DIAGNOSTIC"),
    CLANG_TOGGLE("bugprone", "Bugprone", "LINT_CLANG_BUGPRONE"),
    CLANG_TOGGLE("modernize", "Modernize", "LINT_CLANG_MODERNIZE"),
    CLANG_TOGGLE("readability", "Readability", "LINT_CLANG_READABILITY"),
    CLANG_TOGGLE("performance", "Performance", "LINT_CLANG_PERFORMANCE"),
    CLANG_TOGGLE("portability", "Portability", "LINT_CLANG_PORTABILITY"),
    CLANG_TOGGLE("analyzer", "Analyzer", "LINT_CLANG_ANALYZER"),
};

static const cardSPEC k_card = {
    .id = "clang-tidy",
    .title = "Clang-Tidy Static Analysis",
    .page = CARD_PAGE_DEVELOPER,
    .mode = CARD_MODE_IMMEDIATE,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_clang_spec(void) { return &k_card; }