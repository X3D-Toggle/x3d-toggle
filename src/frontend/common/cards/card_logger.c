#include "cards.h"

static const cardITEM k_items[] = {
    {.id = "debug-logging", .label = "Debug Logging",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "DEBUG_ENABLE", .value_on = "1", .value_off = "0",
     .backend_ready = 1},
    {.id = "archive-session", .label = "Archive Session",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STATIC,
     .backend_ready = 0},
    {.id = "manual-rotation", .label = "Manual Rotation",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STATIC,
     .backend_ready = 0},
    {.id = "journal-keep", .label = "Retention Days",
     .kind = CARD_ITEM_NUMBER, .binding = CARD_BIND_CONFIG,
     .config_key = "JOURNAL_KEEP", .minimum = 1, .maximum = 365, .step = 1,
     .default_value = "7", .backend_ready = 1},
    {.id = "journal-size", .label = "Maximum Journal Size",
     .kind = CARD_ITEM_INPUT, .binding = CARD_BIND_CONFIG,
     .config_key = "JOURNAL_MAX_MB", .unit = "MB", .default_value = "10",
     .backend_ready = 1},
    {.id = "latency-timer", .label = "Switching Latency Timer",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "LATENCY_TIMER",
     .apply_command = "SET_LATENCY_TIMER {value}",
     .value_on = "1", .value_off = "0", .backend_ready = 1},
    {.id = "dry-run", .label = "Hardware Dry Run",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STATIC,
     .apply_command = "DRY_RUN {value}",
     .backend_ready = 1},
    {.id = "observer", .label = "Real-Time Observer",
     .kind = CARD_ITEM_ACTION, .button_id = "debug",
     .backend_ready = DEV_BUILD_ENABLED},
};

static const cardSPEC k_card = {
    .id = "journal-audits",
    .title = "Journal Maintenance / Rotation Settings / Audits",
    .page = CARD_PAGE_DEVELOPER,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_logger_spec(void) { return &k_card; }