#include "cards.h"

#include "config.h"

static const cardOPTION k_aspm[] = {
    {"Default", "default"}, {"Performance", "performance"},
    {"Powersave", "powersave"}, {"Powersupersave", "powersupersave"}};
static const cardOPTION k_thp[] = {
    {"Always", "always"}, {"Madvise", "madvise"}, {"Never", "never"}};

static const cardITEM k_items[] = {
    {.id = "sched-bore", .label = "Sched BORE",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "SCHED_BORE", .value_on = "1", .value_off = "0",
     .apply_command = "ADVANCED_SET kernel.sched_bore {value}",
     .capability_mask = CAP_BORE, .backend_ready = 1},
    {.id = "burst-penalty-offset", .label = "Burst Penalty Offset",
     .kind = CARD_ITEM_NUMBER, .binding = CARD_BIND_CONFIG,
     .config_key = "SCHED_BIT_SHIFT", .minimum = 0, .maximum = 64, .step = 1,
     .apply_command = "ADVANCED_SET kernel.sched_bit_shift {value}",
     .capability_mask = CAP_BORE, .backend_ready = 1},
    {.id = "burst-inheritance", .label = "Burst Inheritance",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "SCHED_BURST_FORK", .value_on = "2", .value_off = "0",
     .apply_command = "ADVANCED_SET kernel.sched_burst_fork_at_init {value}",
     .capability_mask = CAP_BORE, .backend_ready = 1},
    {.id = "cfs-slice", .label = "CFS Bandwidth Slice",
     .kind = CARD_ITEM_NUMBER, .binding = CARD_BIND_CONFIG,
     .config_key = "SCHED_SLICE_US", .minimum = 100, .maximum = 1000000,
     .step = 100, .unit = "us", .capability_mask = CAP_BORE,
     .apply_command = "ADVANCED_SET kernel.sched_cfs_bandwidth_slice_us {value}",
     .backend_ready = 1},
    {.id = "vm-max-map", .label = "VM Max Map Count",
     .kind = CARD_ITEM_INPUT, .binding = CARD_BIND_CONFIG,
     .config_key = "VM_MAX_MAP",
     .apply_command = "ADVANCED_SET vm.max_map_count {value}",
     .backend_ready = 1},
    {.id = "split-lock", .label = "Split-Lock Mitigation",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "SPLIT_LOCK_DETECT", .value_on = "1", .value_off = "0",
     .apply_command = "ADVANCED_SET kernel.split_lock_mitigate {value}",
     .capability_mask = CAP_SPLIT_LOCK, .backend_ready = 1},
    {.id = "nmi-watchdog", .label = "NMI Watchdog",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "NMI_WATCHDOG", .value_on = "1", .value_off = "0",
     .apply_command = "ADVANCED_SET kernel.nmi_watchdog {value}",
     .capability_mask = CAP_NMI_WATCHDOG, .backend_ready = 1},
    {.id = "pcie-aspm", .label = "PCIe ASPM Policy",
     .kind = CARD_ITEM_DROPDOWN, .binding = CARD_BIND_CONFIG,
     .config_key = "PCIE_ASPM", .apply_command = "SET_ASPM {value}",
     .options = k_aspm, .option_count = sizeof(k_aspm) / sizeof(k_aspm[0]),
     .capability_mask = CAP_PCIE_ASPM, .backend_ready = 1},
    {.id = "cpu-dma-latency", .label = "CPU DMA Latency / C-State Guard",
     .kind = CARD_ITEM_TOGGLE, .binding = CARD_BIND_CONFIG,
     .config_key = "DMA_LATENCY_GUARD",
     .apply_command = "SET_DMA_LATENCY {value}",
     .value_on = "1", .value_off = "0",
     .capability_mask = CAP_CPU_DMA_LAT, .backend_ready = 1},
    {.id = "thp", .label = "Transparent Huge Pages",
     .kind = CARD_ITEM_DROPDOWN, .binding = CARD_BIND_CONFIG,
     .config_key = "THP_MODE", .options = k_thp,
     .option_count = sizeof(k_thp) / sizeof(k_thp[0]),
     .apply_command = "ADVANCED_SET target_thp_mode {value}",
     .capability_mask = CAP_THP, .backend_ready = 1},
};

static const cardSPEC k_card = {
    .id = "kernel-settings",
    .title = "Kernel Settings",
    .page = CARD_PAGE_ADVANCED,
    .mode = CARD_MODE_STAGED,
    .origin = CARD_ORIGIN_BUILTIN,
    .items = k_items,
    .item_count = sizeof(k_items) / sizeof(k_items[0]),
};

const cardSPEC *card_kernel_spec(void) { return &k_card; }