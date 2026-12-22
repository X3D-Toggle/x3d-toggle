#include "cards.h"

static const cardITEM k_items[] = {
    {.id = "irq-summary", .label = "IRQ / CCD Verification",
     .kind = CARD_ITEM_LOG, .binding = CARD_BIND_READ_COMMAND,
     .read_command = "IRQ_STATUS", .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "irq-verification",
    .title = "Live IRQ / CCD Verification Readout",
    .page = CARD_PAGE_THREAD,
    .mode = CARD_MODE_CURRENT,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_verification_spec(void) { return &k_card; }