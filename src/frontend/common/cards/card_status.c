#include "cards.h"

static const cardITEM k_items[] = {
    {.id = "daemon", .label = "Daemon Status",
     .kind = CARD_ITEM_TELEMETRY, .binding = CARD_BIND_MODEL,
     .model_key = "DAEMON", .backend_ready = 1},
    {.id = "ipc", .label = "IPC Status", .kind = CARD_ITEM_TELEMETRY,
     .binding = CARD_BIND_MODEL, .model_key = "IPC",
     .backend_ready = 1},
    {.id = "ebpf", .label = "eBPF Health", .kind = CARD_ITEM_TELEMETRY,
     .binding = CARD_BIND_MODEL, .model_key = "EBPF",
     .backend_ready = 1},
    {.id = "scheduler", .label = "Scheduler Mode",
     .kind = CARD_ITEM_TELEMETRY, .binding = CARD_BIND_MODEL,
     .model_key = "SCHED", .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "daemon-status",
    .title = "Daemon Status",
    .page = CARD_PAGE_DASHBOARD,
    .mode = CARD_MODE_CURRENT,
    .origin = CARD_ORIGIN_BUILTIN,
    .clickable = 1,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_status_spec(void) { return &k_card; }