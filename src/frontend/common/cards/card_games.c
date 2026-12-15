#include "cards.h"

static const cardITEM k_items[] = {
    {.id = "game-list", .label = "Active Trigger List",
     .kind = CARD_ITEM_LOG, .binding = CARD_BIND_READ_COMMAND,
     .read_command = "GAMES_LIST", .backend_ready = 1},
    {.id = "game-add", .label = "Add Executable",
     .kind = CARD_ITEM_INPUT, .binding = CARD_BIND_STATIC,
     .apply_command = "GAME_ADD {value}", .backend_ready = 1},
    {.id = "game-remove", .label = "Remove Executable",
     .kind = CARD_ITEM_INPUT, .binding = CARD_BIND_STATIC,
     .apply_command = "GAME_REMOVE {value}", .backend_ready = 1},
    {.id = "game-sync", .label = "Sync Game Profile",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STATIC,
     .apply_command = "CONFIG_SYNC", .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "games-profile",
    .title = "Games Profile",
    .page = CARD_PAGE_PROFILE,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_games_spec(void) { return &k_card; }