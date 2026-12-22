#include "cards.h"

static const cardITEM k_items[] = {
    {.id = "cpu-load", .label = "CPU Load", .kind = CARD_ITEM_TELEMETRY,
     .binding = CARD_BIND_MODEL, .model_key = "CPU_LOAD",
     .default_value = "N/A", .backend_ready = 1},
    {.id = "cpu-clocks", .label = "Average / Peak Clocks",
     .kind = CARD_ITEM_TELEMETRY, .binding = CARD_BIND_MODEL,
     .model_key = "CPU_CLOCKS", .default_value = "N/A",
     .backend_ready = 1},
    {.id = "cpu-temperatures", .label = "Temperatures",
     .kind = CARD_ITEM_TELEMETRY, .binding = CARD_BIND_MODEL,
     .model_key = "CPU_TEMP", .default_value = "N/A",
     .backend_ready = 1},
    {.id = "cpu-power", .label = "Package Power",
     .kind = CARD_ITEM_TELEMETRY, .binding = CARD_BIND_MODEL,
     .model_key = "PPT", .backend_ready = 1},
    {.id = "active-profile", .label = "Active Profile",
     .kind = CARD_ITEM_TELEMETRY, .binding = CARD_BIND_MODEL,
     .model_key = "DRIVER", .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "cpu-dashboard",
    .title = "CPU Dashboard",
    .page = CARD_PAGE_CPU,
    .mode = CARD_MODE_CURRENT,
    .origin = CARD_ORIGIN_BUILTIN,
    .detached_allowed = 1,
    .clickable = 1,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_cpu_spec(void) { return &k_card; }