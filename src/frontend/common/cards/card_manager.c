#include "cards.h"

static const cardITEM k_items[] = {
    {.id = "process-rules", .label = "Process Rules",
     .kind = CARD_ITEM_LOG, .binding = CARD_BIND_READ_COMMAND,
     .read_command = "PROC_RULE list", .default_value = "No process rules",
     .backend_ready = 1},
    {.id = "profile-add", .label = "Add Process Rule",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STATIC,
     .apply_command = "PROC_RULE add {value}",
     .backend_ready = 1},
    {.id = "profile-save", .label = "Save Named Profile",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STATIC,
     .apply_command = "PROFILE save {value}",
     .backend_ready = 1},
    {.id = "profile-load", .label = "Load Named Profile",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STATIC,
     .apply_command = "PROFILE load {value}",
     .backend_ready = 1},
    {.id = "profile-delete", .label = "Delete Named Profile",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STATIC,
     .apply_command = "PROFILE delete {value}",
     .backend_ready = 1},
    {.id = "profile-backup", .label = "Backup Profile",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STATIC,
     .apply_command = "PROFILE backup {value}",
     .backend_ready = 1},
    {.id = "profile-rule-remove", .label = "Remove Process Rule",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STATIC,
     .apply_command = "PROC_RULE remove {value}",
     .backend_ready = 1},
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