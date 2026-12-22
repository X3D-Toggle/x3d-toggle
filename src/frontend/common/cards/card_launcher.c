#include "cards.h"

static const cardOPTION k_launch_modes[] = {
    {"Advanced UX (GTK4 / Qt6)", "ux"},
    {"Simple GUI (KDialog / Zenity)", "gui"},
};

static const cardITEM k_items[] = {
    {.id = "default-launch",
     .label = "UX Interface",
     .kind = CARD_ITEM_DROPDOWN,
     .binding = CARD_BIND_CONFIG,
     .config_key = "DEFAULT_LAUNCH",
     .options = k_launch_modes,
     .option_count = sizeof(k_launch_modes) / sizeof(k_launch_modes[0]),
     .default_value = "ux",
     .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "default-interface",
    .title = "Default Frontend",
    .page = CARD_PAGE_EXTRAS,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_launcher_spec(void) { return &k_card; }
