#include "cards.h"

static const cardITEM k_items[] = {
    {.id = "start-stop", .label = "Start / Stop",
     .kind = CARD_ITEM_NUMBER, .binding = CARD_BIND_CONFIG,
     .config_key = "HYST_START_STOP", .minimum = 1, .maximum = 30,
     .step = 1, .default_value = "3", .backend_ready = 1},
    {.id = "bearing", .label = "Bearing", .kind = CARD_ITEM_SLIDER,
     .binding = CARD_BIND_CONFIG, .config_key = "HYST_BEARING",
     .unit = "%", .minimum = 0, .maximum = 100, .step = 1,
     .default_value = "50", .backend_ready = 1},
    {.id = "up-threshold", .label = "Up Threshold",
     .kind = CARD_ITEM_NUMBER, .binding = CARD_BIND_CONFIG,
     .config_key = "HYST_UP_THRESH", .unit = "%",
     .minimum = 0, .maximum = 100, .default_value = "65",
     .backend_ready = 1},
    {.id = "down-threshold", .label = "Down Threshold",
     .kind = CARD_ITEM_NUMBER, .binding = CARD_BIND_CONFIG,
     .config_key = "HYST_DOWN_THRESH", .unit = "%",
     .minimum = 0, .maximum = 100, .default_value = "35",
     .backend_ready = 1},
    {.id = "cooldown", .label = "Cooldown Timer",
     .kind = CARD_ITEM_NUMBER, .binding = CARD_BIND_CONFIG,
     .config_key = "HYST_COOLDOWN_S", .unit = "s",
     .minimum = 0, .maximum = 300, .default_value = "5",
     .backend_ready = 1},
    {.id = "sample-window", .label = "Sample Window",
     .kind = CARD_ITEM_NUMBER, .binding = CARD_BIND_CONFIG,
     .config_key = "HYST_SAMPLE_MS", .unit = "ms",
     .minimum = 50, .maximum = 5000, .default_value = "250",
     .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "load-hysteresis",
    .title = "Load / Polling Hysteresis Logic",
    .page = CARD_PAGE_ADVANCED,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_hysteresis_spec(void) { return &k_card; }