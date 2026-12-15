#include "cards.h"

static const cardITEM k_items[] = {
    {.id = "process-rules", .label = "Process Rules",
     .kind = CARD_ITEM_LOG, .binding = CARD_BIND_STUB,
     .default_value = "No process rules"},
    {.id = "profile-add", .label = "Add Process Rule",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STUB},
    {.id = "profile-save", .label = "Save Named Profile",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STUB},
    {.id = "profile-load", .label = "Load Named Profile",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STUB},
    {.id = "profile-delete", .label = "Delete Named Profile",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STUB},
    {.id = "profile-backup", .label = "Backup Profile",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STUB},
};

static const cardSPEC k_card = {
    .id = "profile-manager",
    .title = "Process Profile / Snapshot Management",
    .page = CARD_PAGE_PROFILE,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_manager_spec(void) { return &k_card; }