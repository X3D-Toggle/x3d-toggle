#include "cards.h"

#include "config.h"

static const cardOPTION k_qdisc[] = {
    {"fq_codel", "fq_codel"}, {"cake", "cake"}, {"fq", "fq"},
    {"pfifo_fast", "pfifo_fast"}};
static const cardOPTION k_buffers[] = {
    {"Stock", "stock"}, {"Balanced", "balanced"},
    {"Throughput", "throughput"}, {"Custom (read-only state)", "custom"}};
static const cardOPTION k_congestion[] = {
    {"Cubic", "cubic"}, {"BBR", "bbr"}, {"BBRv2", "bbr2"},
    {"Reno", "reno"}, {"Vegas", "vegas"}, {"Westwood+", "westwood"}};
static const cardOPTION k_ssh[] = {
    {"Local", "local"}, {"Remote", "remote"}, {"Enabled", "enabled"}};

static const cardITEM k_items[] = {
    {.id = "qdisc", .label = "Default QDisc",
     .kind = CARD_ITEM_DROPDOWN, .binding = CARD_BIND_CONFIG,
     .config_key = "NET_QDISC", .options = k_qdisc,
     .option_count = sizeof(k_qdisc) / sizeof(k_qdisc[0]),
     .apply_command = "ADVANCED_SET net.core.default_qdisc {value}",
     .capability_mask = CAP_QDISC, .backend_ready = 1},
    {.id = "tcp-congestion", .label = "TCP Congestion Control",
     .kind = CARD_ITEM_DROPDOWN, .binding = CARD_BIND_CONFIG,
     .config_key = "NET_TCP_CONGESTION",
     .apply_command =
         "ADVANCED_SET net.ipv4.tcp_congestion_control {value}",
     .options = k_congestion,
     .option_count = sizeof(k_congestion) / sizeof(k_congestion[0]),
     .capability_mask = CAP_TCP_CONG, .backend_ready = 1},
    {.id = "buffer-preset", .label = "Throughput Buffer Preset",
     .kind = CARD_ITEM_DROPDOWN, .binding = CARD_BIND_CONFIG,
     .config_key = "NET_PRESET",
     .apply_command = "NET_APPLY_PRESET {value}",
     .options = k_buffers,
     .option_count = sizeof(k_buffers) / sizeof(k_buffers[0]),
     .default_value = "stock", .backend_ready = 1},
    {.id = "fastopen", .label = "TCP Fast Open",
     .kind = CARD_ITEM_NUMBER, .binding = CARD_BIND_CONFIG,
     .config_key = "NET_FASTOPEN", .minimum = 0, .maximum = 3, .step = 1,
     .apply_command = "ADVANCED_SET net.ipv4.tcp_fastopen {value}",
     .capability_mask = CAP_FASTOPEN, .backend_ready = 1},
    {.id = "slow-start-idle", .label = "TCP Slow Start After Idle",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "NET_SLOW_START_IDLE",
     .apply_command =
         "ADVANCED_SET net.ipv4.tcp_slow_start_after_idle {value}",
     .value_on = "1", .value_off = "0", .backend_ready = 1},
    {.id = "tcp-ecn", .label = "TCP ECN", .kind = CARD_ITEM_TOGGLE,
     .binding = CARD_BIND_CONFIG, .config_key = "NET_TCP_ECN",
     .apply_command = "ADVANCED_SET net.ipv4.tcp_ecn {value}",
     .value_on = "2", .value_off = "0", .backend_ready = 1},
    {.id = "5g-keepalive", .label = "5G / CGNAT Keepalive",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "NET_KEEPALIVE_ENABLED",
     .apply_command = "NET_KEEPALIVE {value}",
     .value_on = "1", .value_off = "0", .backend_ready = 1},
    {.id = "nic-coalescing", .label = "NIC Coalescing Hints",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "IRQ_COALESCE", .value_on = "1", .value_off = "0",
     .backend_ready = 1},
    {.id = "rp-filter", .label = "Reverse Path Filter",
     .kind = CARD_ITEM_NUMBER, .binding = CARD_BIND_CONFIG,
     .config_key = "NET_RP_FILTER", .minimum = 0, .maximum = 2, .step = 1,
     .apply_command =
         "ADVANCED_SET net.ipv4.conf.all.rp_filter {value}",
     .backend_ready = 1},
    {.id = "source-route", .label = "Accept Source Route",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "NET_SOURCE_ROUTE", .value_on = "1", .value_off = "0",
     .apply_command =
         "ADVANCED_SET net.ipv4.conf.all.accept_source_route {value}",
     .backend_ready = 1},
    {.id = "server-enabled", .label = "HTTPS Web Server",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "SERVER_ENABLED", .value_on = "1", .value_off = "0",
     .default_value = "0", .backend_ready = 1},
    {.id = "server-address", .label = "Server IP Address",
     .kind = CARD_ITEM_INPUT, .binding = CARD_BIND_CONFIG,
     .config_key = "SERVER_ADDRESS", .default_value = "127.0.0.1",
     .backend_ready = 1},
    {.id = "server-port", .label = "Server Port",
     .kind = CARD_ITEM_NUMBER, .binding = CARD_BIND_CONFIG,
     .config_key = "SERVER_PORT", .minimum = 1, .maximum = 65535, .step = 1,
     .default_value = "9370", .backend_ready = 1},
    {.id = "ssh-mode", .label = "SSH Mode", .kind = CARD_ITEM_DROPDOWN,
     .binding = CARD_BIND_CONFIG, .config_key = "SERVER_SSH",
     .options = k_ssh, .option_count = sizeof(k_ssh) / sizeof(k_ssh[0]),
     .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "network-settings",
    .title = "Network Settings",
    .page = CARD_PAGE_ADVANCED,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_networking_spec(void) { return &k_card; }