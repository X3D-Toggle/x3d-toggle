#include "cards.h"

static const cardOPTION k_detection[] = {
    {"Strict", "1"}, {"Loose", "2"}};
static const cardOPTION k_fallback[] = {
    {"Default", "default"}, {"Cache", "cache"},
    {"Frequency", "frequency"}, {"Dual", "dual"}};
static const cardOPTION k_states[] = {
    {"Default", "default"}, {"Auto", "auto"}, {"Manual", "manual"}};

static const cardITEM k_items[] = {
    {.id = "polling-interval", .label = "Polling Interval",
     .kind = CARD_ITEM_SLIDER, .binding = CARD_BIND_CONFIG,
     .config_key = "POLLING_INTERVAL", .unit = "s", .minimum = 1,
     .maximum = 3600, .step = 1, .default_value = "3",
     .backend_ready = 1},
    {.id = "load-threshold", .label = "Load Threshold",
     .kind = CARD_ITEM_SLIDER, .binding = CARD_BIND_CONFIG,
     .config_key = "LOAD_THRESHOLD", .unit = "%", .minimum = 0,
     .maximum = 100, .step = 1, .default_value = "50",
     .backend_ready = 1},
    {.id = "irq-watch", .label = "Watch Mode",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "IRQ_WATCH", .value_on = "1", .value_off = "0",
     .backend_ready = 1},
    {.id = "detection-level", .label = "Detection Level",
     .kind = CARD_ITEM_DROPDOWN, .binding = CARD_BIND_CONFIG,
     .config_key = "DETECTION_LEVEL", .options = k_detection,
     .option_count = sizeof(k_detection) / sizeof(k_detection[0]),
     .backend_ready = 1},
    {.id = "fallback-profile", .label = "Fallback Profile",
     .kind = CARD_ITEM_DROPDOWN, .binding = CARD_BIND_CONFIG,
     .config_key = "FALLBACK_PROFILE", .options = k_fallback,
     .option_count = sizeof(k_fallback) / sizeof(k_fallback[0]),
     .default_value = "default", .backend_ready = 1},
    {.id = "runtime-state", .label = "State", .kind = CARD_ITEM_DROPDOWN,
     .binding = CARD_BIND_CONFIG, .config_key = "RUNTIME_STATE",
     .options = k_states, .option_count = sizeof(k_states) / sizeof(k_states[0]),
     .backend_ready = 1},
    {.id = "ebpf", .label = "Prefer eBPF Detection",
     .kind = CARD_ITEM_TOGGLE,
     .binding = CARD_BIND_CONFIG, .config_key = "EBPF_ENABLE",
     .value_on = "1", .value_off = "0", .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "service-behavior",
    .title = "Service Behavior",
    .page = CARD_PAGE_SERVICE,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_behavior_spec(void) { return &k_card; }