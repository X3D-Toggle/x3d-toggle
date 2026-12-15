#include "cards.h"

static const cardITEM k_items[] = {
    {.id = "gpu-selector", .label = "GPU Selector",
     .kind = CARD_ITEM_DROPDOWN, .binding = CARD_BIND_STUB,
     .default_value = "Auto", .backend_ready = 0},
    {.id = "gpu-load", .label = "GPU Load", .kind = CARD_ITEM_TELEMETRY,
     .binding = CARD_BIND_STUB, .default_value = "N/A",
     .backend_ready = 0},
    {.id = "gpu-clocks", .label = "GPU Clocks",
     .kind = CARD_ITEM_TELEMETRY, .binding = CARD_BIND_STUB,
     .default_value = "N/A", .backend_ready = 0},
    {.id = "gpu-memory", .label = "VRAM Usage",
     .kind = CARD_ITEM_TELEMETRY, .binding = CARD_BIND_STUB,
     .default_value = "N/A", .backend_ready = 0},
    {.id = "gpu-power", .label = "Power (PPT)", .kind = CARD_ITEM_TELEMETRY,
     .binding = CARD_BIND_STUB, .default_value = "N/A",
     .backend_ready = 0},
    {.id = "gpu-temperature", .label = "Temperatures",
     .kind = CARD_ITEM_TELEMETRY, .binding = CARD_BIND_STUB,
     .default_value = "N/A", .backend_ready = 0},
    {.id = "gpu-fan", .label = "Fan Speed",
     .kind = CARD_ITEM_TELEMETRY, .binding = CARD_BIND_STUB,
     .default_value = "N/A", .backend_ready = 0},
    {.id = "launch-lact", .label = "LACT", .kind = CARD_ITEM_ACTION,
     .launcher_id = "lact", .backend_ready = 1},
    {.id = "launch-corectrl", .label = "CoreCtrl",
     .kind = CARD_ITEM_ACTION, .launcher_id = "corectrl",
     .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "gpu-dashboard",
    .title = "GPU Dashboard",
    .page = CARD_PAGE_GPU,
    .mode = CARD_MODE_CURRENT,
    .origin = CARD_ORIGIN_BUILTIN,
    .detached_allowed = 1,
    .clickable = 1,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_gpu_spec(void) { return &k_card; }