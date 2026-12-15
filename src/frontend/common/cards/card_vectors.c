#include "cards.h"

static const cardITEM k_items[] = {
    {.id = "irq-enable", .label = "IRQ Subsystem",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "IRQ_ENABLE", .default_value = "0",
     .value_on = "1", .value_off = "0", .backend_ready = 1},
    {.id = "irq-gpu", .label = "GPU Interrupts",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "IRQ_GPU", .default_value = "0",
     .value_on = "1", .value_off = "0", .backend_ready = 1},
    {.id = "irq-nvme", .label = "NVMe Storage",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "IRQ_NVME", .default_value = "0",
     .value_on = "1", .value_off = "0", .backend_ready = 1},
    {.id = "irq-usb", .label = "USB Controllers",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "IRQ_USB", .default_value = "0",
     .value_on = "1", .value_off = "0", .backend_ready = 1},
    {.id = "irq-nic", .label = "Network Interfaces",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "IRQ_NIC", .default_value = "0",
     .value_on = "1", .value_off = "0", .backend_ready = 1},
    {.id = "irq-audio", .label = "Audio Devices",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "IRQ_AUDIO", .default_value = "0",
     .value_on = "1", .value_off = "0", .backend_ready = 1},
    {.id = "irq-apply", .label = "Apply IRQ Bindings",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STATIC,
     .apply_command = "IRQ_BIND", .backend_ready = 1},
    {.id = "irq-reset", .label = "Restore IRQ Bindings",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STATIC,
     .apply_command = "IRQ_RESET", .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "irq-vectors",
    .title = "IRQ Vectors",
    .page = CARD_PAGE_THREAD,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_vectors_spec(void) { return &k_card; }