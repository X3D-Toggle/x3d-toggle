#include "cards.h"

#include "config.h"

static const cardOPTION k_sni_theme_mode[] = {
    {"System Theme", "0"},
    {"User-Defined Theme", "1"}};

static const cardITEM k_items[] = {
    {.id = "pin-desktop", .label = "Pin to Desktop",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_MODEL,
     .model_key = "DESKTOP_PINNED",
     .apply_command = "DESKTOP_SET PINNED {value}",
     .value_on = "1", .value_off = "0", .backend_ready = 1},
    {.id = "plasma-widget", .label = "KDE6 Plasma Widget",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_MODEL,
     .model_key = "DESKTOP_PLASMOID",
     .apply_command = "DESKTOP_SET PLASMOID {value}",
     .value_on = "1", .value_off = "0",
     .capability_mask = CAP_QT, .backend_ready = 1},
    {.id = "sni-enabled", .label = "Status Notifier (SNI)",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_MODEL,
     .model_key = "DESKTOP_SNI",
     .apply_command = "DESKTOP_SET SNI {value}",
     .value_on = "1", .value_off = "0", .backend_ready = 1},
    {.id = "sni-theme-mode", .label = "Tray & Popover Theme",
     .kind = CARD_ITEM_DROPDOWN,
     .binding = CARD_BIND_MODEL, .model_key = "DESKTOP_SNI_THEME_MODE",
     .apply_command = "DESKTOP_SET SNI_THEME_MODE {value}",
     .options = k_sni_theme_mode,
     .option_count = sizeof(k_sni_theme_mode) / sizeof(k_sni_theme_mode[0]),
     .default_value = "0", .backend_ready = 1},
    {.id = "sni-badge", .label = "SNI Status Badge",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_MODEL,
     .model_key = "DESKTOP_SNI_BADGE",
     .apply_command = "DESKTOP_SET SNI_BADGE {value}",
     .value_on = "1", .value_off = "0", .backend_ready = 1},
    {.id = "sni-tooltip", .label = "SNI Rich Tooltip",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_MODEL,
     .model_key = "DESKTOP_SNI_TOOLTIP",
     .apply_command = "DESKTOP_SET SNI_TOOLTIP {value}",
     .value_on = "1", .value_off = "0", .backend_ready = 1},
    {.id = "force-unsupported", .label = "Expose Unsupported Options",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "FORCE_UNSUPPORTED_DISPLAY",
     .button_id = "force-unsupported", .backend_ready = 1},
    {.id = "emergency-override", .label = "Emergency Override",
     .kind = CARD_ITEM_ACTION, .button_id = "emergency-override",
     .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "desktop-options",
    .title = "Desktop Widgets, SNI & Safety Options",
    .page = CARD_PAGE_EXTRAS,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_options_spec(void) { return &k_card; }