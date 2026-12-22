#include "cards.h"

static const cardOPTION k_policies[] = {
    {"Gaming (V-Cache CCD • nice -5 • BE/0)", "gaming"},
    {"Unrestricted (All Cores Free • nice -1 • BE/0)", "unrestricted"},
    {"Frequency (Freq CCD • nice 0 • BE/0)", "frequency"},
    {"Workstation (Freq CCD • SCHED_BATCH • nice +5 • BE/4)", "workstation"},
};

static const cardITEM k_items[] = {
    {.id = "default-policy", .label = "Default Run Policy",
     .kind = CARD_ITEM_DROPDOWN, .binding = CARD_BIND_CONFIG,
     .config_key = "PROCESS_DEFAULT_POLICY", .options = k_policies,
     .option_count = sizeof(k_policies) / sizeof(k_policies[0]),
     .default_value = "gaming", .backend_ready = 1},
    {.id = "global-mode", .label = "Global Wrapper (--global)",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "PROCESS_GLOBAL_MODE", .value_on = "1", .value_off = "0",
     .default_value = "0", .backend_ready = 1},
    {.id = "no-irq", .label = "Bypass GPU IRQs (--no-irq)",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "PROCESS_NO_IRQ", .value_on = "1", .value_off = "0",
     .default_value = "0", .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "process-policies",
    .title = "Per-Process Workload Policies",
    .page = CARD_PAGE_PROFILE,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_policy_spec(void) { return &k_card; }
