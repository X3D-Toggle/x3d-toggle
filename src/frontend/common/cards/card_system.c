#include "cards.h"

#include "config.h"

static const cardOPTION k_pstate[] = {
    {"Active", "active"}, {"Passive", "passive"}, {"Guided", "guided"}};
static const cardOPTION k_governors[] = {
    {"Performance", "performance"}, {"Powersave", "powersave"},
    {"Schedutil", "schedutil"}, {"Ondemand", "ondemand"},
    {"Conservative", "conservative"}, {"Userspace", "userspace"}};
static const cardOPTION k_epp[] = {
    {"Performance", "performance"},
    {"Balanced Performance", "balance_performance"},
    {"Balanced Power", "balance_power"},
    {"Power", "power"}};

static const cardITEM k_items[] = {
    {.id = "driver", .label = "Driver Mode",
     .kind = CARD_ITEM_DROPDOWN, .binding = CARD_BIND_MODEL,
     .model_key = "DRIVER", .apply_command = "SET_PSTATE {value}",
     .options = k_pstate,
     .option_count = sizeof(k_pstate) / sizeof(k_pstate[0]),
     .backend_ready = 1},
    {.id = "governor", .label = "Scaling Governor",
     .kind = CARD_ITEM_DROPDOWN, .binding = CARD_BIND_MODEL,
     .model_key = "GOV", .apply_command = "SET_GOVERNOR {value}",
     .options = k_governors,
     .option_count = sizeof(k_governors) / sizeof(k_governors[0]),
     .backend_ready = 1},
    {.id = "epp", .label = "EPP Profile", .kind = CARD_ITEM_DROPDOWN,
     .binding = CARD_BIND_MODEL, .model_key = "EPP",
     .apply_command = "SET_EPP {value}", .options = k_epp,
     .option_count = sizeof(k_epp) / sizeof(k_epp[0]), .backend_ready = 1},
    {.id = "dynamic-epp", .label = "Dynamic EPP",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_STUB,
     .capability_mask = CAP_DYNAMIC_EPP, .value_on = "1", .value_off = "0",
     .backend_ready = 0},
    {.id = "boost", .label = "Precision Boost",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_MODEL,
     .model_key = "BOOST", .apply_command = "SET_BOOST {value}",
     .value_on = "on", .value_off = "off", .backend_ready = 1},
    {.id = "floor-frequency", .label = "Per-Core Frequency Floor",
     .kind = CARD_ITEM_ACTION, .binding = CARD_BIND_STUB,
     .capability_mask = CAP_FLOOR_FREQ, .backend_ready = 0},
};

static const cardSPEC k_card = {
    .id = "system-profile",
    .title = "System Profile",
    .page = CARD_PAGE_CPU,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_system_spec(void) { return &k_card; }