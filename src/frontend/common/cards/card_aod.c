#include "cards.h"

#include "config.h"

static const cardITEM k_items[] = {
    {.id = "ppt", .label = "PPT", .kind = CARD_ITEM_SLIDER,
     .binding = CARD_BIND_CONFIG, .config_key = "AOD_PPT_W",
     .unit = "W", .minimum = 1, .maximum = 1000, .step = 1,
     .capability_mask = CAP_AOD, .backend_ready = 0},
    {.id = "tdc", .label = "TDC", .kind = CARD_ITEM_SLIDER,
     .binding = CARD_BIND_CONFIG, .config_key = "AOD_TDC_A",
     .unit = "A", .minimum = 1, .maximum = 1000, .step = 1,
     .capability_mask = CAP_AOD, .backend_ready = 0},
    {.id = "edc", .label = "EDC", .kind = CARD_ITEM_SLIDER,
     .binding = CARD_BIND_CONFIG, .config_key = "AOD_EDC_A",
     .unit = "A", .minimum = 1, .maximum = 1000, .step = 1,
     .capability_mask = CAP_AOD, .backend_ready = 0},
    {.id = "mem-clock", .label = "Mem Clock", .kind = CARD_ITEM_SLIDER,
     .binding = CARD_BIND_CONFIG, .config_key = "AOD_MEM_MHZ",
     .unit = "MHz", .minimum = 1, .maximum = 200000, .step = 100,
     .capability_mask = CAP_AOD, .backend_ready = 0},
    {.id = "firmware-smt", .label = "IRQ / Firmware SMT",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "AOD_SMT_ENABLE", .value_on = "1", .value_off = "0",
     .capability_mask = CAP_AOD_SMT, .backend_ready = 0},
};

static const cardSPEC k_card = {
    .id = "aod-controls",
    .title = "AOD Controls (AMD-WMI-AOD)",
    .page = CARD_PAGE_ADVANCED,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .capability_mask = CAP_AOD,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_aod_spec(void) { return &k_card; }