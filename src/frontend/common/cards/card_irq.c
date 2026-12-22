#include "cards.h"

#include "config.h"

static const cardOPTION k_levels[] = {
    {"Automatic", "0"}, {"By Die", "1"}, {"Manual", "2"}};

static const cardITEM k_items[] = {
    {.id = "affinity-level", .label = "Affinity Level",
     .kind = CARD_ITEM_DROPDOWN, .binding = CARD_BIND_CONFIG,
     .config_key = "AFFINITY_LEVEL", .options = k_levels,
     .option_count = sizeof(k_levels) / sizeof(k_levels[0]),
     .default_value = "0", .backend_ready = 1},
    {.id = "cache-mask", .label = "Cache Cores",
     .kind = CARD_ITEM_INPUT, .binding = CARD_BIND_CONFIG,
     .config_key = "AFFINITY_MASK", .default_value = "none",
     .backend_ready = 1},
    {.id = "frequency-mask", .label = "Frequency Cores",
     .kind = CARD_ITEM_INPUT, .binding = CARD_BIND_CONFIG,
     .config_key = "AFFINITY_FREQ_MASK", .default_value = "none",
     .backend_ready = 1},
    {.id = "topology-map", .label = "Topology Pin / Bind Map",
     .kind = CARD_ITEM_TOPOLOGY, .binding = CARD_BIND_READ_COMMAND,
     .read_command = "GET_TOPOLOGY", .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "irq-affinity-topology",
    .title = "Pinning / Affinity Topology Map",
    .page = CARD_PAGE_THREAD,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_irq_spec(void) { return &k_card; }