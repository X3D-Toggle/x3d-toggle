#include "cards.h"

#include "config.h"

static const cardITEM k_items[] = {
    {.id = "cache-mask", .label = "Cache Mask",
     .kind = CARD_ITEM_TELEMETRY, .binding = CARD_BIND_MODEL,
     .model_key = "CACHE_MASK", .backend_ready = 1},
    {.id = "frequency-mask", .label = "Frequency Mask",
     .kind = CARD_ITEM_TELEMETRY, .binding = CARD_BIND_MODEL,
     .model_key = "FREQ_MASK", .backend_ready = 1},
    {.id = "prefcore-ranks", .label = "Preferred Core Ranking",
     .kind = CARD_ITEM_TOPOLOGY, .binding = CARD_BIND_READ_COMMAND,
     .read_command = "PREFCORE_RANKS", .capability_mask = CAP_PREFCORE_RANK,
     .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "ccd-topology",
    .title = "CCD / Die Topology Map",
    .page = CARD_PAGE_THREAD,
    .mode = CARD_MODE_CURRENT,
    .origin = CARD_ORIGIN_BUILTIN,
    .detached_allowed = 1,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_topology_spec(void) { return &k_card; }