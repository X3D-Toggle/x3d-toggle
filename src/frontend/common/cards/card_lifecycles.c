#include "cards.h"

static const cardITEM k_items[] = {
    {.id = "wake", .label = "Wake / Poke", .kind = CARD_ITEM_ACTION,
     .apply_command = "DAEMON_WAKE", .backend_ready = 1},
    {.id = "suspend", .label = "Suspend Automation",
     .kind = CARD_ITEM_ACTION, .apply_command = "SET_DAEMON manual",
     .backend_ready = 1},
    {.id = "disable", .label = "Disable Current Session",
     .kind = CARD_ITEM_ACTION, .apply_command = "DAEMON_DISABLE",
     .backend_ready = 1},
    {.id = "boot-persistence", .label = "Start at Boot",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_STUB,
     .button_id = "service-boot", .backend_ready = 0},
    {.id = "advanced-options", .label = "Advanced Options",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "ADVANCED_CONFIG_ENABLE",
     .button_id = "advanced", .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "lifecycle-modes",
    .title = "Lifecycle Modes",
    .page = CARD_PAGE_DAEMON,
    .mode = CARD_MODE_IMMEDIATE,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_lifecycles_spec(void) { return &k_card; }