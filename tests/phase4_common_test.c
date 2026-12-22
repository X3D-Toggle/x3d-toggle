#include "card_loader.h"
#include "cards.h"
#include "config.h"
#include "error.h"
#include "ipc.h"
#include "model.h"
#include "sni_core.h"
#include "stubs_core.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
  char last_command[384];
  int result;
} FakeTransport;

static int fake_request(void *context, const char *command, char *response,
                        size_t response_size) {
  FakeTransport *transport = context;
  size_t len = strlen(command);
  if (len >= sizeof(transport->last_command))
    return ERR_LONG;
  memcpy(transport->last_command, command, len + 1);
  if (response && response_size > 0)
    snprintf(response, response_size, "OK");
  return transport->result;
}

static void write_fixture(const char *path, const char *contents) {
  FILE *file = fopen(path, "w");
  assert(file != NULL);
  assert(fputs(contents, file) >= 0);
  assert(fclose(file) == 0);
}

static void remove_fixture_file(const char *directory, const char *name) {
  char path[768];
  snprintf(path, sizeof(path), "%s/%s", directory, name);
  (void)unlink(path);
}

static void test_registry(void) {
  cardREGISTRY registry;
  cards_init(&registry);
  assert(cards_count(&registry) == CARD_MAX_BUILTINS);

  for (size_t i = 0; i < cards_count(&registry); i++) {
    const cardSPEC *first = cards_at(&registry, i);
    assert(first != NULL);
    assert(first->id != NULL);
    assert(cards_find(&registry, first->id) == first);
    for (size_t j = i + 1; j < cards_count(&registry); j++)
      assert(strcmp(first->id, cards_at(&registry, j)->id) != 0);
  }

  const cardSPEC *kernel = cards_find(&registry, "kernel-settings");
  assert(kernel != NULL);
  assert(kernel->item_count == 10);
  const cardSPEC *clang = cards_find(&registry, "clang-tidy");
  assert(clang != NULL);
  assert(clang->item_count == 7);
  const cardSPEC *cppcheck = cards_find(&registry, "cppcheck");
  assert(cppcheck != NULL);
  assert(cppcheck->item_count == 7);
  const cardSPEC *logger = cards_find(&registry, "journal-audits");
  assert(logger != NULL);
  assert(logger->items[logger->item_count - 1].backend_ready ==
         DEV_BUILD_ENABLED);

  FakeTransport transport = {.result = ERR_SUCCESS};
  modelSTATE model;
  model_init(&model, fake_request, &transport);
  model.capabilities = 1;
  const cardSPEC *valgrind = cards_find(&registry, "valgrind");
  assert(valgrind != NULL);
  assert(cards_apply_item(valgrind, &valgrind->items[1], &model, "possible",
                          0) == ERR_SUCCESS);
  assert(strcmp(transport.last_command,
                "SET_CONFIG LINT_VALGRIND_KINDS possible") == 0);
  const cardSPEC *network = cards_find(&registry, "network-settings");
  assert(network != NULL);
  size_t srv_en_idx = network->item_count;
  size_t srv_addr_idx = network->item_count;
  for (size_t index = 0; index < network->item_count; index++) {
    if (strcmp(network->items[index].id, "server-enabled") == 0)
      srv_en_idx = index;
    if (strcmp(network->items[index].id, "server-address") == 0)
      srv_addr_idx = index;
  }
  assert(srv_en_idx < network->item_count);
  assert(srv_addr_idx == srv_en_idx + 1);
  assert(network->items[srv_en_idx].kind == CARD_ITEM_TOGGLE);
  assert(cards_apply_item(network, &network->items[srv_en_idx], &model, "1",
                          0) == ERR_SUCCESS);
  assert(strcmp(transport.last_command, "SET_CONFIG SERVER_ENABLED 1") == 0);
  const cardSPEC *switcher = cards_find(&registry, "quick-mode-switcher");
  assert(switcher != NULL);
  const cardSPEC *hardware_modes = cards_find(&registry, "hardware-modes");
  assert(hardware_modes != NULL);
  for (size_t index = 0; index < hardware_modes->item_count; index++)
    assert(hardware_modes->items[index].kind == CARD_ITEM_ACTION);
  const cardSPEC *cpu_dashboard = cards_find(&registry, "cpu-dashboard");
  assert(cpu_dashboard != NULL);
  for (size_t index = 0; index < 3; index++) {
    assert(cpu_dashboard->items[index].binding == CARD_BIND_MODEL);
    assert(cpu_dashboard->items[index].backend_ready == 1);
  }
  assert(cards_apply_item(switcher, &switcher->items[0], &model, NULL, 0) ==
         ERR_SUCCESS);
  assert(strcmp(transport.last_command, "SET_MODE cache") == 0);
  const cardSPEC *policy = cards_find(&registry, "process-policies");
  assert(policy != NULL);
  assert(policy->mode == CARD_MODE_STAGED);
  assert(policy->item_count == 3);
  assert(policy->items[0].kind == CARD_ITEM_DROPDOWN);
  assert(policy->items[1].kind == CARD_ITEM_TOGGLE);
  assert(policy->items[2].kind == CARD_ITEM_TOGGLE);
  assert(cards_apply_item(policy, &policy->items[0], &model, "workstation",
                          0) == ERR_SUCCESS);
  assert(strcmp(transport.last_command,
                "SET_CONFIG PROCESS_DEFAULT_POLICY workstation") == 0);
  assert(cards_apply_item(policy, &policy->items[1], &model, "1", 0) ==
         ERR_SUCCESS);
  assert(strcmp(transport.last_command, "SET_CONFIG PROCESS_GLOBAL_MODE 1") ==
         0);
  assert(cards_apply_item(policy, &policy->items[2], &model, "1", 0) ==
         ERR_SUCCESS);
  assert(strcmp(transport.last_command, "SET_CONFIG PROCESS_NO_IRQ 1") == 0);
  const cardSPEC *options = cards_find(&registry, "desktop-options");
  assert(options != NULL);
  for (size_t index = 0; index < options->item_count; index++) {
    const cardITEM *item = &options->items[index];
    if (strcmp(item->id, "plasma-widget") == 0) {
      assert(item->capability_mask == CAP_QT);
    } else {
      assert(item->capability_mask == 0);
    }
  }
  const cardITEM *emergency = &options->items[options->item_count - 1];
  assert(cards_apply_item(options, emergency, &model, NULL, 0) ==
         ERR_PERMISSION);
  assert(cards_apply_item(options, emergency, &model, NULL, 1) ==
         ERR_SUCCESS);
  assert(strcmp(transport.last_command, "EMERGENCY OVERRIDE") == 0);

  const cardSPEC *vectors = cards_find(&registry, "irq-vectors");
  assert(vectors != NULL);
  size_t vector_toggles = 0;
  for (size_t index = 0; index < vectors->item_count; index++) {
    const cardITEM *item = &vectors->items[index];
    if (item->kind == CARD_ITEM_TOGGLE) {
      assert(item->default_value != NULL &&
             strcmp(item->default_value, "0") == 0);
      vector_toggles++;
    }
  }
  assert(vector_toggles == 6);

  const cardSPEC *irq_topo = cards_find(&registry, "irq-affinity-topology");
  assert(irq_topo != NULL);
  bool found_affinity_level = false;
  for (size_t index = 0; index < irq_topo->item_count; index++) {
    if (strcmp(irq_topo->items[index].id, "affinity-level") == 0) {
      assert(irq_topo->items[index].default_value != NULL &&
             strcmp(irq_topo->items[index].default_value, "0") == 0);
      found_affinity_level = true;
    }
  }
  assert(found_affinity_level);
  cards_shutdown(&registry);
}

static void test_model(void) {
  FakeTransport transport = {.result = ERR_SUCCESS};
  modelSTATE model;
  model_init(&model, fake_request, &transport);
  const char *status =
      "SERVICE=ACTIVE|EBPF=HEALTHY|DET_ENGINE=EBPF|DET_REASON=NONE|"
      "DET_ERROR=0|SCHED=ACTIVE|VCACHE=CACHE|"
      "BOOST=ENABLED|CCD=OPTIMIZED|CCD0=ONLINE|CCD1=ONLINE|"
      "DRIVER=ACTIVE|EPP=PERFORMANCE|DYNEPP=1|GOV=PERFORMANCE|"
      "SMT=ON|PLAT=AM5|CPU_LOAD=42.5 %|CPU_CLOCKS=4200 / 5100 MHz|"
      "CPU_TEMP=71.5 C|CAPS=123|AOD_SUP=1|PPT=80.0 W / 100 W|"
      "TDC=60.0 A / 90 A|EDC=70.0 A / 100 A|MEM=6000 MHz|"
      "IRQBALANCE_ACTIVE=1|ANANICY_CPP_ACTIVE=1|GAMEMODE_RENICE_ACTIVE=1";
  assert(model_parse_status(&model, status) == ERR_SUCCESS);
  assert(model.connected == 1);
  assert(strcmp(model.vcache, "CACHE") == 0);
  assert(strcmp(model.detection_engine, "EBPF") == 0);
  assert(strcmp(model.detection_reason, "NONE") == 0);
  assert(model.detection_error == 0);
  assert(model.capabilities == 123);
  assert(model.aod_supported == 1);
  assert(model.irqbalance_active == 1);
  assert(model.ananicy_cpp_active == 1);
  assert(model.gamemode_renice_active == 1);
  assert(strcmp(model.cpu_load, "42.5 %") == 0);
  assert(strcmp(model.cpu_clocks, "4200 / 5100 MHz") == 0);
  assert(strcmp(model.cpu_temperature, "71.5 C") == 0);
  assert(model_dynamic_epp_visible(&model) == 1);
  assert(strcmp(model_dynamic_epp_label(&model), "ENABLED") == 0);

  modelSTATE unsupported_model;
  model_init(&unsupported_model, fake_request, &transport);
  assert(model_parse_status(
             &unsupported_model,
             "SERVICE=ACTIVE|EPP=PERFORMANCE|DYNEPP=UNSUPPORTED|CAPS=123") ==
         ERR_SUCCESS);
  assert(unsupported_model.irqbalance_active == 0);
  assert(unsupported_model.ananicy_cpp_active == 0);
  assert(unsupported_model.gamemode_renice_active == 0);
  assert(model_dynamic_epp_visible(&unsupported_model) == 0);
  assert(strcmp(model_dynamic_epp_label(&unsupported_model), "UNSUPPORTED") ==
         0);
  unsupported_model.force_unsupported = 1;
  assert(model_dynamic_epp_visible(&unsupported_model) == 1);
  assert(strcmp(model_dynamic_epp_label(&unsupported_model), "UNSUPPORTED") ==
         0);
  char prior_service[sizeof(model.service)];
  snprintf(prior_service, sizeof(prior_service), "%s", model.service);
  assert(model_parse_status(&model, "EBPF=HEALTHY") == ERR_IPC);
  assert(strcmp(model.service, prior_service) == 0);
  assert(model_parse_status(&model,
                            "SERVICE=ACTIVE|DET_ERROR=-1") == ERR_IPC);
  assert(strcmp(model.detection_engine, "EBPF") == 0);

  const char *topology = "CACHE=0-7;FREQ=8-15;CCD1=8;TOTAL=16";
  assert(model_parse_topology(&model, topology) == ERR_SUCCESS);
  assert(strcmp(model.cache_mask, "0-7") == 0);
  assert(model.total_cores == 16);

  uint64_t mask = 0;
  assert(model_parse_capability_mask("123", &mask) == 1);
  assert(mask == 123);
  assert(model_parse_capability_mask("0x1ff", &mask) == 1);
  assert(mask == 0x1ff);
  assert(model_parse_capability_mask("-1", &mask) == 0);
  assert(model_parse_capability_mask("18446744073709551616", &mask) == 0);
  assert(model_parse_status(&model, "SERVICE=ACTIVE|CAPS=-1") == ERR_IPC);
  assert(strcmp(model.service, prior_service) == 0);
  assert(model.capabilities == 123);

  int enabled = 0;
  assert(ipc_decode_bool("1", &enabled) == 1 && enabled == 1);
  assert(ipc_decode_bool("enabled", &enabled) == 1 && enabled == 1);
  assert(ipc_decode_bool("off", &enabled) == 1 && enabled == 0);
}

static void test_loader_and_apply(void) {
  char root[] = "/tmp/phase4-card-test-XXXXXX";
  assert(mkdtemp(root) != NULL);
  char system_dir[512], user_dir[512], path[768];
  snprintf(system_dir, sizeof(system_dir), "%s/system", root);
  snprintf(user_dir, sizeof(user_dir), "%s/user", root);
  assert(mkdir(system_dir, 0700) == 0);
  assert(mkdir(user_dir, 0700) == 0);

  snprintf(path, sizeof(path), "%s/host.conf", system_dir);
  write_fixture(
      path,
      "[card]\n"
      "id=custom-host\n"
      "title=System Host Card\n"
      "page=dashboard\n"
      "mode=staged\n"
      "detached=1\n"
      "cap_mask=0x1\n"
      "[item.temperature]\n"
      "label=Package Temperature\n"
      "type=telemetry\n"
      "binding=path\n"
      "read_path=/sys/class/hwmon/hwmon0/temp1_input\n"
      "[item.debug]\n"
      "label=Debug Logging\n"
      "type=toggle\n"
      "binding=config\n"
      "config_key=DEBUG_ENABLE\n"
      "default=0\n"
      "on=1\n"
      "off=0\n");

  cardREGISTRY registry;
  cardLOAD_REPORT report;
  memset(&report, 0, sizeof(report));
  cards_init(&registry);
  assert(card_loader_load_directory(&registry, system_dir, CARD_ORIGIN_SYSTEM,
                                    &report) == ERR_SUCCESS);
  assert(report.loaded == 1);
  assert(cards_count(&registry) == CARD_MAX_BUILTINS + 1);
  const cardSPEC *card = cards_find(&registry, "custom-host");
  assert(card != NULL);
  assert(strcmp(card->title, "System Host Card") == 0);

  FakeTransport transport = {.result = ERR_SUCCESS};
  modelSTATE model;
  model_init(&model, fake_request, &transport);
  model.capabilities = 1;
  assert(cards_apply_item(card, &card->items[1], &model, "1", 0) ==
         ERR_SUCCESS);
  assert(strcmp(transport.last_command, "SET_CONFIG DEBUG_ENABLE 1") == 0);

  snprintf(path, sizeof(path), "%s/ignored.conf.disabled", user_dir);
  write_fixture(path,
               "[card]\nid=ignored\ntitle=Ignored\npage=dashboard\nmode=current\n"
               "[item.value]\nlabel=Value\ntype=telemetry\nbinding=static\n");
  snprintf(path, sizeof(path), "%s/host.conf", user_dir);
  write_fixture(
      path,
      "[card]\n"
      "id=custom-host\n"
      "title=User Host Card\n"
      "page=dashboard\n"
      "mode=current\n"
      "[item.status]\n"
      "label=Service State\n"
      "type=telemetry\n"
      "binding=model\n"
      "model_key=SERVICE\n");
  assert(card_loader_load_directory(&registry, user_dir, CARD_ORIGIN_USER,
                                    &report) == ERR_SUCCESS);
  assert(cards_count(&registry) == CARD_MAX_BUILTINS + 1);
  card = cards_find(&registry, "custom-host");
  assert(card != NULL);
  assert(strcmp(card->title, "User Host Card") == 0);
  assert(report.replaced == 1);

  cardITEM escape_item = {
      .id = "escape",
      .label = "Escape",
      .kind = CARD_ITEM_TELEMETRY,
      .binding = CARD_BIND_READ_PATH,
      .read_path = "/proc/self/root/etc/passwd",
      .backend_ready = 1,
  };
  cardSPEC escape_card = {
      .id = "escape-defense",
      .title = "Escape Defense",
      .page = CARD_PAGE_DASHBOARD,
      .mode = CARD_MODE_CURRENT,
      .origin = CARD_ORIGIN_USER,
      .items = &escape_item,
      .item_count = 1,
  };
  assert(cards_add_dropin(&registry, &escape_card) == ERR_SUCCESS);
  const cardSPEC *registered_escape =
      cards_find(&registry, "escape-defense");
  cardVALUE escape_value;
  size_t escape_count = 0;
  assert(registered_escape != NULL);
  assert(cards_populate(registered_escape, &model, &escape_value, 1,
                        &escape_count) == ERR_SUCCESS);
  assert(escape_count == 1);
  assert(escape_value.valid == 0);

  const char *invalid[] = {
      "[card]\nid=bad-path\ntitle=Bad Path\npage=dashboard\nmode=current\n"
      "[item.bad]\nlabel=Bad\ntype=telemetry\nbinding=path\n"
      "read_path=/sys/class/hwmon/../../etc/shadow\n",
      "[card]\nid=bad-proc-link\ntitle=Bad Proc Link\npage=dashboard\nmode=current\n"
      "[item.bad]\nlabel=Bad\ntype=telemetry\nbinding=path\n"
      "read_path=/proc/self/root/etc/passwd\n",
      "[card]\nid=bad-command\ntitle=Bad Command\npage=dashboard\nmode=staged\n"
      "[item.bad]\nlabel=Bad\ntype=action\nbinding=static\n"
      "apply_command=PROFILE save demo\n",
      "[card]\nid=bad-raw\ntitle=Bad Raw\npage=dashboard\nmode=staged\n"
      "[item.bad]\nlabel=Bad\ntype=action\nbinding=static\n"
      "apply_command=SET_RAW /sys/test 1\n",
      "[card]\nid=bad-danger\ntitle=Bad Danger\npage=dashboard\nmode=danger\n"
      "[item.bad]\nlabel=Bad\ntype=action\nbinding=static\n"
      "apply_command=RESTORE_DEFAULTS\n",
      "[card]\nid=bad-shell\ntitle=Bad Shell\npage=dashboard\nmode=staged\n"
      "[item.bad]\nlabel=Bad\ntype=action\nbinding=static\n"
      "apply_command=/bin/sh -c id\n",
      "[card]\nid=bad-launcher\ntitle=Bad Launcher\npage=dashboard\nmode=immediate\n"
      "[item.bad]\nlabel=Bad\ntype=action\nbinding=static\n"
      "launcher_id=/tmp/tool\n",
      "[card]\nid=bad-stub-write\ntitle=Bad Stub Write\npage=dashboard\nmode=staged\n"
      "[item.bad]\nlabel=Bad\ntype=toggle\nbinding=stub\n"
      "config_key=DEBUG_ENABLE\ndefault=1\nbackend_ready=1\n",
      "[card]\nid=service-status\ntitle=Replace Builtin\npage=dashboard\n"
      "mode=current\n[item.bad]\nlabel=Status\ntype=telemetry\n"
      "binding=model\nmodel_key=SERVICE\n",
      "[card]\nid=missing-mode\ntitle=Missing Mode\npage=dashboard\n[item.bad]\nlabel=Bad\ntype=telemetry\nbinding=static\n"
  };
  for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
    snprintf(path, sizeof(path), "%s/invalid-%zu.conf", root, i);
    write_fixture(path, invalid[i]);
    size_t before = cards_count(&registry);
    assert(card_loader_load_file(&registry, path, CARD_ORIGIN_USER, &report) !=
           ERR_SUCCESS);
    assert(cards_count(&registry) == before);
  }

  cards_shutdown(&registry);
  remove_fixture_file(user_dir, "host.conf");
  remove_fixture_file(user_dir, "ignored.conf.disabled");
  remove_fixture_file(system_dir, "host.conf");
  (void)rmdir(user_dir);
  (void)rmdir(system_dir);
  for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
    snprintf(path, sizeof(path), "%s/invalid-%zu.conf", root, i);
    (void)unlink(path);
  }
  (void)rmdir(root);
}

static void test_example_template(void) {
  cardREGISTRY registry;
  cardLOAD_REPORT report;
  memset(&report, 0, sizeof(report));
  cards_init(&registry);
  assert(card_loader_load_file(
             &registry, "config/cards.d/example.card.conf.disabled",
             CARD_ORIGIN_USER, &report) == ERR_SUCCESS);
  assert(report.loaded == 1);
  assert(cards_find(&registry, "custom-host-example") != NULL);
  cards_shutdown(&registry);
}

static void test_stubs(void) {
  StubState state;
  stubs_core_init(&state, NULL, NULL);
  assert(state.process_rule_count == 2);
  assert(state.saved_profile_count == 3);
  assert(stubs_core_rule_add(&state, "test", "Cache CCD") == ERR_SUCCESS);
  assert(state.process_rule_count == 3);
  assert(stubs_core_rule_remove(&state, 0) == ERR_SUCCESS);
  assert(state.process_rule_count == 2);

  FakeTransport transport = {.result = ERR_SUCCESS};
  modelSTATE model;
  model_init(&model, fake_request, &transport);
  assert(stubs_core_emergency_override(&state, &model, 0) == ERR_PERMISSION);
  assert(stubs_core_emergency_override(&state, &model, 1) == ERR_SUCCESS);
  assert(strcmp(transport.last_command, "EMERGENCY OVERRIDE") == 0);
  assert(state.process_rule_count == 0);
  assert(state.saved_profile_count == 0);
}

static void test_sched_ext_model(void) {
  modelSTATE model;
  model_init(&model, NULL, NULL);

  const char *full_payload =
      "SERVICE=ACTIVE|EBPF=HEALTHY|DET_ENGINE=EBPF|DET_REASON=NONE|"
      "DET_ERROR=0|SCHED=ACTIVE|VCACHE=CACHE|BOOST=ENABLED|CCD=FULL THROUGHPUT|"
      "CCD0=ONLINE|CCD1=ONLINE|DRIVER=ACTIVE|EPP=BALANCE_PERFORMANCE|"
      "DYNEPP=ENABLED|GOV=POWERSAVE|SMT=ON|PLAT=DESKTOP|CAPS=7|AOD_SUP=0|"
      "DET_TRACKED=2|IRQBALANCE_ACTIVE=1|ANANICY_CPP_ACTIVE=0|"
      "GAMEMODE_RENICE_ACTIVE=1|SCHED_EXT_SUPPORTED=1|SCHED_EXT_ACTIVE=1|"
      "SCHED_EXT_PARTIAL=0|SCHED_EXT_OPS=lavd";
  assert(model_parse_status(&model, full_payload) == ERR_SUCCESS);
  assert(model.sched_ext_supported == 1);
  assert(model.sched_ext_active == 1);
  assert(model.sched_ext_partial == 0);
  assert(strcmp(model.sched_ext_ops, "lavd") == 0);
  assert(model.irqbalance_active == 1);
  assert(model.ananicy_cpp_active == 0);
  assert(model.gamemode_renice_active == 1);

  char sched_buf[128] = {0};
  model_format_scheduler_mode(&model, sched_buf, sizeof(sched_buf));
  assert(strcmp(sched_buf, "ACTIVE (eBPF + scx:lavd)") == 0);

  const char *partial_payload =
      "SERVICE=ACTIVE|EBPF=POLLING (MANUAL)|DET_ENGINE=POLLING|DET_REASON=USER_DISABLED|"
      "DET_ERROR=0|SCHED=ACTIVE|VCACHE=FREQUENCY|BOOST=ENABLED|CCD=FULL THROUGHPUT|"
      "CCD0=ONLINE|CCD1=ONLINE|DRIVER=ACTIVE|EPP=BALANCE_PERFORMANCE|"
      "DYNEPP=DISABLED|GOV=POWERSAVE|SMT=ON|PLAT=DESKTOP|CAPS=7|AOD_SUP=0|"
      "DET_TRACKED=0|SCHED_EXT_SUPPORTED=1|SCHED_EXT_ACTIVE=1|"
      "SCHED_EXT_PARTIAL=1|SCHED_EXT_OPS=bpfland";
  assert(model_parse_status(&model, partial_payload) == ERR_SUCCESS);
  assert(model.sched_ext_supported == 1);
  assert(model.sched_ext_active == 1);
  assert(model.sched_ext_partial == 1);
  assert(strcmp(model.sched_ext_ops, "bpfland") == 0);
  model_format_scheduler_mode(&model, sched_buf, sizeof(sched_buf));
  assert(strcmp(sched_buf, "ACTIVE (Polling + scx:bpfland)") == 0);

  const char *inactive_payload =
      "SERVICE=ACTIVE|EBPF=HEALTHY|DET_ENGINE=EBPF|DET_REASON=NONE|"
      "DET_ERROR=0|SCHED=ACTIVE|VCACHE=FREQUENCY|BOOST=ENABLED|CCD=FULL THROUGHPUT|"
      "CCD0=ONLINE|CCD1=ONLINE|DRIVER=ACTIVE|EPP=BALANCE_PERFORMANCE|"
      "DYNEPP=DISABLED|GOV=POWERSAVE|SMT=ON|PLAT=DESKTOP|CAPS=7|AOD_SUP=0|"
      "DET_TRACKED=0|SCHED_EXT_SUPPORTED=1|SCHED_EXT_ACTIVE=0|"
      "SCHED_EXT_PARTIAL=0|SCHED_EXT_OPS=stale";
  assert(model_parse_status(&model, inactive_payload) == ERR_SUCCESS);
  assert(model.sched_ext_supported == 1);
  assert(model.sched_ext_active == 0);
  assert(model.sched_ext_partial == 0);
  assert(model.sched_ext_ops[0] == '\0');
  model_format_scheduler_mode(&model, sched_buf, sizeof(sched_buf));
  assert(strcmp(sched_buf, "ACTIVE") == 0);
}

typedef struct {
  int total_calls;
  int live_snapshot_calls;
  int status_calls;
  int topology_calls;
  int aod_info_calls;
  int aod_live_calls;
  int policy_calls;
  int floor_calls;
  int desktop_calls;
  int reject_live_snapshot;
} TieredMock;

static int tiered_mock_request(void *context, const char *command,
                               char *response, size_t response_size) {
  TieredMock *m = context;
  m->total_calls++;
  if (strcmp(command, "LIVE_SNAPSHOT") == 0) {
    m->live_snapshot_calls++;
    if (m->reject_live_snapshot)
      return ERR_SYNTAX;
    snprintf(
        response, response_size,
        "SERVICE=ACTIVE|EBPF=HEALTHY|DET_ENGINE=EBPF|DET_REASON=NONE|"
        "DET_ERROR=0|SCHED=ACTIVE|VCACHE=CACHE|BOOST=ENABLED|"
        "CCD=FULL THROUGHPUT|CCD0=ONLINE|CCD1=ONLINE|DRIVER=ACTIVE|"
        "EPP=BALANCE_PERFORMANCE|DYNEPP=ENABLED|GOV=POWERSAVE|SMT=ON|"
        "PLAT=DESKTOP|CAPS=7|AOD_SUP=1|DET_TRACKED=1|"
        "CPU_LOAD=12%%|CPU_CLOCKS=4.5/5.1 GHz|CPU_TEMP=54.2 C|"
        "PPT=65.4 W / 170 W|TDC=42.1 A / 125 A|EDC=78.3 A / 180 A|"
        "MEM=6000 MT/s|CPU_THROTTLED=No|"
        "AOD_WMI=1|AOD_PPT=1,65.4,170|AOD_TDC=1,42.1,125|"
        "AOD_EDC=1,78.3,180|AOD_MEM=1,3000|AOD_THROTTLED=0");
    return ERR_SUCCESS;
  }
  if (strcmp(command, "STATUS") == 0) {
    m->status_calls++;
    snprintf(response, response_size,
             "SERVICE=ACTIVE|EBPF=HEALTHY|DET_ENGINE=EBPF|DET_REASON=NONE|"
             "DET_ERROR=0|SCHED=ACTIVE|VCACHE=CACHE|BOOST=ENABLED|"
             "CCD=FULL THROUGHPUT|CCD0=ONLINE|CCD1=ONLINE|DRIVER=ACTIVE|"
             "EPP=BALANCE_PERFORMANCE|DYNEPP=ENABLED|GOV=POWERSAVE|SMT=ON|"
             "PLAT=DESKTOP|CAPS=7|AOD_SUP=1|DET_TRACKED=1");
    return ERR_SUCCESS;
  }
  if (strcmp(command, "GET_TOPOLOGY") == 0) {
    m->topology_calls++;
    snprintf(response, response_size, "CACHE=0-7;FREQ=8-15;CCD1=8;TOTAL=16");
    return ERR_SUCCESS;
  }
  if (strcmp(command, "AOD_INFO") == 0) {
    m->aod_info_calls++;
    snprintf(response, response_size,
             "SUPPORTED=1|PPT=1,1,65,230,1,170,170|TDC=1,1,60,160,1,125,125|"
             "EDC=1,1,90,225,1,180,180|MEM=1,0,4800,6400,200,5600,3000|"
             "SMT=1,1");
    return ERR_SUCCESS;
  }
  if (strcmp(command, "AOD_LIVE") == 0) {
    m->aod_live_calls++;
    snprintf(response, response_size,
             "WMI=1|PPT=1,65.4,170|TDC=1,42.1,125|EDC=1,78.3,180|MEM=1,3000|"
             "THROTTLED=0");
    return ERR_SUCCESS;
  }
  if (strcmp(command, "POLICY_STATUS") == 0) {
    m->policy_calls++;
    snprintf(response, response_size,
             "HYST_START_STOP=3|HYST_BEARING=1.00|HYST_UP_THRESH=70|"
             "HYST_DOWN_THRESH=30|HYST_COOLDOWN_S=5|HYST_SAMPLE_MS=500|"
             "LOAD_ESTIMATE=12.50|NET_PRESET=stock|NET_QDISC=fq_codel|"
             "NET_CONGESTION=cubic|NET_FASTOPEN=3|NET_SLOW_START_IDLE=0|"
             "NET_ECN=2|NET_KEEPALIVE_TIME=7200|NET_KEEPALIVE_INTVL=75|"
             "NET_KEEPALIVE_PROBES=9|PCIE_ASPM=default|DYNAMIC_EPP=1|"
             "DMA_LATENCY_GUARD=0|BOOT_ENABLED=1|BOOT_KNOWN=1|LAT_TIMER=0|"
             "LAT_NS=0|LAT_SAMPLES=0|LAT_LAST=0|ADVANCED_ENABLED=1|"
             "DEV_ENABLED=0|FORCE_UNSUPPORTED=0|RUNTIME_STATE=DEFAULT");
    return ERR_SUCCESS;
  }
  if (strcmp(command, "FLOOR_FREQ_STATUS") == 0) {
    m->floor_calls++;
    snprintf(response, response_size, "EMPTY");
    return ERR_SUCCESS;
  }
  if (strcmp(command, "DESKTOP_STATUS") == 0) {
    m->desktop_calls++;
    snprintf(response, response_size,
             "PINNED=0|PLASMOID=0|SNI=0|SNI_STYLE=0|SNI_BADGE=0|"
             "SNI_TOOLTIP=0");
    return ERR_SUCCESS;
  }
  return ERR_UNSUPPORTED;
}

static void test_tiered_live_snapshot(void) {
  TieredMock mock = {0};
  modelSTATE model;
  model_init(&model, tiered_mock_request, &mock);

  /* First call promotes to full refresh (LIVE_SNAPSHOT + static + policy/floor/desktop) */
  assert(model_refresh_tiered(&model, MODEL_REFRESH_LIVE) == ERR_SUCCESS);
  assert(mock.live_snapshot_calls == 1);
  assert(mock.topology_calls == 1);
  assert(mock.aod_info_calls == 1);
  assert(mock.policy_calls == 1);
  assert(mock.floor_calls == 1);
  assert(mock.desktop_calls == 1);
  assert(mock.aod_live_calls == 0);
  assert(model.static_loaded == 1);
  assert(model.aod_live.wmi_online == 1);
  assert(model.aod_live.has_ppt == 1);
  assert(model.aod_live.ppt_val_w > 65.0 && model.aod_live.ppt_val_w < 66.0);
  assert(model.aod_live.mem_mhz == 3000);
  assert(model.total_cores == 16);
  assert(model.advanced_enabled == 1);

  /* Subsequent live poll sends ONLY 1 LIVE_SNAPSHOT IPC command */
  int prev_total = mock.total_calls;
  assert(model_refresh_tiered(&model, MODEL_REFRESH_LIVE) == ERR_SUCCESS);
  assert(mock.total_calls == prev_total + 1);
  assert(mock.live_snapshot_calls == 2);
  assert(mock.topology_calls == 1);
  assert(mock.aod_info_calls == 1);
  assert(mock.policy_calls == 1);

  /* Cache invalidation forces full refresh on next tick */
  model_invalidate_cache(&model);
  assert(model_refresh_tiered(&model, MODEL_REFRESH_LIVE) == ERR_SUCCESS);
  assert(mock.live_snapshot_calls == 3);
  assert(mock.policy_calls == 2);
  assert(mock.floor_calls == 2);
  assert(mock.desktop_calls == 2);

  /* Backward compatibility fallback when daemon lacks LIVE_SNAPSHOT */
  TieredMock legacy = {.reject_live_snapshot = 1};
  modelSTATE legacy_model;
  model_init(&legacy_model, tiered_mock_request, &legacy);
  assert(model_refresh_tiered(&legacy_model, MODEL_REFRESH_LIVE) == ERR_SUCCESS);
  assert(legacy.live_snapshot_calls == 1);
  assert(legacy.status_calls == 1);
  assert(legacy.aod_live_calls == 1);
  assert(legacy_model.aod_live.has_ppt == 1);
}

static void test_sni_core(void) {
  sniSTATE st;
  sni_state_init(&st);
  assert(strcmp(st.status, "Passive") == 0);
  assert(st.connected == 0);

  modelSTATE model;
  memset(&model, 0, sizeof(model));
  model.connected = 1;
  model.advanced_enabled = 1;
  model.dev_enabled = 0;
  model.desktop.valid = 1;
  model.desktop.sni = 1;
  model.desktop.sni_style = 1;
  model.desktop.sni_badge = 1;
  model.desktop.sni_tooltip = 1;
  snprintf(model.service, sizeof(model.service), "ACTIVE");
  snprintf(model.vcache, sizeof(model.vcache), "CACHE");
  snprintf(model.boost, sizeof(model.boost), "ENABLED");
  snprintf(model.ebpf, sizeof(model.ebpf), "HEALTHY");

  sni_state_update(&st, &model, "EN=1|STEER=CCD0");
  assert(st.connected == 1);
  assert(st.master_enabled == 1);
  assert(st.advanced_enabled == 1);
  assert(st.irq_active == 1);
  assert(strcmp(st.status, "Active") == 0);
  assert(strcmp(st.icon_name, "x3d-toggle-cache-symbolic") == 0);
  assert(strstr(st.tooltip_desc, "Mode: CACHE") != NULL);
  assert(strstr(st.irq_chip, "Active") != NULL);
  assert(st.changed_status == 1);

  /* Idempotent second update emits 0 delta flags */
  sni_state_update(&st, &model, "EN=1|STEER=CCD0");
  assert(st.changed_title == 0);
  assert(st.changed_icon == 0);
  assert(st.changed_status == 0);
  assert(st.changed_tooltip == 0);

  /* Semantic Freedesktop -symbolic icon transitions */
  snprintf(model.vcache, sizeof(model.vcache), "FREQUENCY");
  sni_state_update(&st, &model, "EN=1|STEER=CCD0");
  assert(strcmp(st.icon_name, "x3d-toggle-freq-symbolic") == 0);
  assert(st.changed_icon == 1);

  snprintf(model.vcache, sizeof(model.vcache), "DEFAULT");
  sni_state_update(&st, &model, "EN=1|STEER=CCD0");
  assert(strcmp(st.icon_name, "x3d-toggle-symbolic") == 0);
  assert(st.changed_icon == 1);

  /* Disconnect transitions to NeedsAttention (stale last-known state) */
  model.connected = 0;
  sni_state_update(&st, &model, NULL);
  assert(st.stale == 1);
  assert(strcmp(st.status, "NeedsAttention") == 0);
  assert(strcmp(st.icon_name, "x3d-toggle-attention-symbolic") == 0);
  assert(st.changed_status == 1);

  /* 13-slot right-click menu catalog */
  size_t count = 0;
  const sniMENU_ITEM *items = sni_menu_catalog(&count);
  assert(items != NULL && count == 13);
  assert(items[9].is_separator == 1);
  const sniMENU_ITEM *em = sni_menu_find(SNI_MENU_EMERGENCY_OVERRIDE);
  assert(em != NULL && em->is_danger == 1 && em->requires_confirm == 1);
  const sniMENU_ITEM *ex = sni_menu_find(SNI_MENU_EXIT);
  assert(ex != NULL && strcmp(ex->label, "Exit") == 0);

  /* 8 sliders + hysteresis clamp guard */
  char cmd[128] = {0};
  assert(sni_build_slider_cmd(SNI_SLIDER_POLLING_INTERVAL, 4, -1, -1, cmd,
                              sizeof(cmd)) == ERR_SUCCESS);
  assert(strcmp(cmd, "SET_CONFIG POLLING_INTERVAL 4") == 0);
  assert(sni_build_slider_cmd(SNI_SLIDER_POLLING_INTERVAL, 99, -1, -1, cmd,
                              sizeof(cmd)) == ERR_INVALID_ARGS);
  assert(sni_build_slider_cmd(SNI_SLIDER_HYST_DOWN, 70, 65, 35, cmd,
                              sizeof(cmd)) == ERR_CONF);
  assert(sni_build_slider_cmd(SNI_SLIDER_HYST_UP, 30, 65, 35, cmd,
                              sizeof(cmd)) == ERR_CONF);
  assert(sni_build_slider_cmd(SNI_SLIDER_HYST_UP, 75, 65, 35, cmd,
                              sizeof(cmd)) == ERR_SUCCESS);
  assert(strcmp(cmd, "SET_CONFIG HYST_UP_THRESH 75") == 0);

  /* Profile list parser & text sanitizer */
  char profiles[8][64];
  size_t pn = sni_parse_profile_list("gaming\nworkstation|NONE|custom_1\n",
                                     profiles, 8);
  assert(pn == 3);
  assert(strcmp(profiles[0], "gaming") == 0);
  assert(strcmp(profiles[1], "workstation") == 0);
  assert(strcmp(profiles[2], "custom_1") == 0);

  char clean[32];
  sni_sanitize_text("  hello\t\nworld  ", clean, sizeof(clean), 31);
  assert(strcmp(clean, "hello world") == 0);

  /* Signal pipe & single-instance socket round-trip */
  int sfd = sni_signal_pipe_open();
  assert(sfd >= 0);
  assert(sni_signal_pipe_fd() == sfd);
  assert(sni_signal_pipe_drain() == 0);
  sni_signal_pipe_close();

  sniINSTANCE inst;
  assert(sni_instance_listen(&inst, "phase4test") >= 0);
  assert(sni_instance_try_activate("phase4test", "TOGGLE\n") == 1);
  char msg[32] = {0};
  assert(sni_instance_accept_cmd(&inst, msg, sizeof(msg)) == 1);
  assert(strcmp(msg, "TOGGLE") == 0);
  sni_instance_close(&inst);

  /* Plasma panel edge detection: prefers systemtray containment over docks */
  char applets_dir[] = "/tmp/phase4-plasma-XXXXXX";
  assert(mkdtemp(applets_dir) != NULL);
  char applets_path[512];
  snprintf(applets_path, sizeof(applets_path),
           "%s/plasma-org.kde.plasma.desktop-appletsrc", applets_dir);
  write_fixture(applets_path,
                "[Containments][1]\n"
                "location=4\n"
                "plugin=org.kde.panel\n"
                "[Containments][2]\n"
                "location=3\n"
                "plugin=org.kde.panel\n"
                "[Containments][2][Applets][10]\n"
                "plugin=org.kde.plasma.systemtray\n");
  sniPANEL_EDGE edge = SNI_PANEL_BOTTOM;
  assert(sni_parse_plasma_panel_edge_file(applets_path, &edge) == 1);
  assert(edge == SNI_PANEL_TOP);

  write_fixture(applets_path,
                "[Containments][5]\n"
                "location=5\n"
                "plugin=org.kde.panel\n");
  assert(sni_parse_plasma_panel_edge_file(applets_path, &edge) == 1);
  assert(edge == SNI_PANEL_LEFT);

  write_fixture(applets_path,
                "[Containments][6]\n"
                "location=6\n"
                "plugin=org.kde.panel\n");
  assert(sni_parse_plasma_panel_edge_file(applets_path, &edge) == 1);
  assert(edge == SNI_PANEL_RIGHT);

  /* Large (>64 KiB) appletsrc with huge panel.colorizer blob before top systray
     + plasmashellrc DodgeWindows geometry check */
  FILE *big = fopen(applets_path, "wb");
  assert(big != NULL);
  fputs("[Containments][123]\n"
        "lastScreen=0\n"
        "location=4\n"
        "plugin=org.kde.panel\n"
        "[Containments][123][Applets][124]\n"
        "plugin=luisbocanegra.panel.colorizer\n"
        "globalSettings=",
        big);
  for (int i = 0; i < 46000; i++)
    fputc('x', big);
  fputs("\n"
        "[Containments][134]\n"
        "lastScreen=1\n"
        "location=4\n"
        "plugin=org.kde.panel\n"
        "globalSettings=",
        big);
  for (int i = 0; i < 20000; i++)
    fputc('y', big);
  fputs("\n"
        "[Containments][235]\n"
        "lastScreen=0\n"
        "location=3\n"
        "plugin=org.kde.panel\n"
        "[Containments][235][Applets][266]\n"
        "location=0\n"
        "plugin=org.kde.plasma.systemtray\n"
        "[Containments][97]\n"
        "lastScreen=1\n"
        "location=3\n"
        "plugin=org.kde.panel\n"
        "[Containments][97][Applets][213]\n"
        "plugin=org.kde.plasma.systemtray\n",
        big);
  fclose(big);

  char shellrc_path[512];
  snprintf(shellrc_path, sizeof(shellrc_path), "%s/plasmashellrc", applets_dir);
  write_fixture(shellrc_path,
                "[PlasmaViews][Panel 123]\n"
                "floating=1\n"
                "panelVisibility=1\n"
                "[PlasmaViews][Panel 123][Defaults]\n"
                "thickness=68\n"
                "[PlasmaViews][Panel 235]\n"
                "floating=0\n"
                "panelVisibility=2\n"
                "[PlasmaViews][Panel 235][Defaults]\n"
                "thickness=32\n"
                "[PlasmaViews][Panel 97]\n"
                "floating=0\n"
                "panelVisibility=0\n"
                "[PlasmaViews][Panel 97][Defaults]\n"
                "thickness=32\n");

  sniPANEL_GEOMETRY geom;
  assert(sni_parse_plasma_panel_geometry_files(applets_path, shellrc_path,
                                               &geom) == 1);
  assert(geom.edge == SNI_PANEL_TOP);
  assert(geom.panel_id == 235);
  assert(geom.thickness == 32);
  assert(geom.floating == 0);
  assert(geom.visibility == 2);
  assert(geom.any_non_exclusive == 1);
  assert(geom.from_plasma == 1);

  /* Pure-libc [sni] INI theme_mode persistence & legacy key tolerance */
  char sni_conf_path[512];
  snprintf(sni_conf_path, sizeof(sni_conf_path), "%s/sni.conf", applets_dir);
  assert(sni_config_load_theme_mode(sni_conf_path) == SNI_THEME_SYSTEM);
  write_fixture(sni_conf_path,
                "[sni]\n"
                "sni_asset = \"plasma\"\n"
                "asset_mode = 2\n");
  assert(sni_config_load_theme_mode(sni_conf_path) == SNI_THEME_SYSTEM);
  assert(sni_config_save_theme_mode(sni_conf_path, SNI_THEME_USER) ==
         ERR_SUCCESS);
  assert(sni_config_load_theme_mode(sni_conf_path) == SNI_THEME_USER);
  assert(sni_config_save_theme_mode(sni_conf_path, SNI_THEME_SYSTEM) ==
         ERR_SUCCESS);
  assert(sni_config_load_theme_mode(sni_conf_path) == SNI_THEME_SYSTEM);

  /* Atomic libc flock Plasmoid/SNI collision lock across processes */
  const char *orig_run = getenv("XDG_RUNTIME_DIR");
  char saved_run[512] = {0};
  int had_run = orig_run != NULL;
  if (had_run)
    snprintf(saved_run, sizeof(saved_run), "%s", orig_run);
  assert(setenv("XDG_RUNTIME_DIR", applets_dir, 1) == 0);
  assert(sni_plasmoid_is_active() == 0);

  int ready_pipe[2] = {-1, -1};
  int done_pipe[2] = {-1, -1};
  assert(pipe(ready_pipe) == 0 && pipe(done_pipe) == 0);
  pid_t child = fork();
  assert(child >= 0);
  if (child == 0) {
    close(ready_pipe[0]);
    close(done_pipe[1]);
    int lfd = sni_plasmoid_lock_acquire();
    char ok = (lfd >= 0) ? '1' : '0';
    ssize_t w = write(ready_pipe[1], &ok, 1);
    (void)w;
    char ch = 0;
    ssize_t r = read(done_pipe[0], &ch, 1);
    (void)r;
    sni_plasmoid_lock_release(lfd);
    close(ready_pipe[1]);
    close(done_pipe[0]);
    _exit(ok == '1' ? 0 : 1);
  }
  close(ready_pipe[1]);
  close(done_pipe[0]);
  char ack = 0;
  assert(read(ready_pipe[0], &ack, 1) == 1 && ack == '1');
  assert(sni_plasmoid_is_active() == 1);
  char go = 'x';
  assert(write(done_pipe[1], &go, 1) == 1);
  close(ready_pipe[0]);
  close(done_pipe[1]);
  int wstatus = 0;
  assert(waitpid(child, &wstatus, 0) == child);
  assert(WIFEXITED(wstatus) && WEXITSTATUS(wstatus) == 0);
  assert(sni_plasmoid_is_active() == 0);

  if (had_run)
    assert(setenv("XDG_RUNTIME_DIR", saved_run, 1) == 0);
  else
    assert(unsetenv("XDG_RUNTIME_DIR") == 0);

  char lock_dir[512];
  snprintf(lock_dir, sizeof(lock_dir), "%s/x3d-toggle", applets_dir);
  (void)rmdir(lock_dir);
  (void)unlink(sni_conf_path);
  (void)unlink(shellrc_path);
  (void)unlink(applets_path);
  (void)rmdir(applets_dir);
  assert(sni_detect_panel_edge(44, 0, 0, 0) == SNI_PANEL_TOP ||
         sni_detect_panel_edge(44, 0, 0, 0) <= SNI_PANEL_RIGHT);

  /* Live SUBSCRIBE STATUS push event parser */
  {
    sniSTATE ev_state;
    sni_state_init(&ev_state);
    ev_state.advanced_enabled = 1;
    ev_state.sni_tooltip = 1;
    assert(sni_state_apply_status_event(&ev_state, "PING\n") == 0);
    assert(sni_state_apply_status_event(
               &ev_state,
               "EVENT STATUS SERVICE=ACTIVE|EBPF=HEALTHY|VCACHE=FREQUENCY\n") == 1);
    assert(ev_state.connected == 1);
    assert(ev_state.advanced_enabled == 1);
    assert(strcmp(ev_state.icon_name, "x3d-toggle-freq-symbolic") == 0);
    assert(strstr(ev_state.tooltip_desc, "FREQUENCY") != NULL);

    assert(sni_state_apply_status_event(
               &ev_state,
               "EVENT STATUS SERVICE=ACTIVE|EBPF=HEALTHY|VCACHE=CACHE\n") == 1);
    assert(ev_state.changed_icon == 1);
    assert(ev_state.changed_tooltip == 1);
    assert(strcmp(ev_state.icon_name, "x3d-toggle-cache-symbolic") == 0);
    assert(strstr(ev_state.tooltip_desc, "CACHE") != NULL);

    /* Identical event leaves changed_* flags cleared (zero churn) */
    assert(sni_state_apply_status_event(
               &ev_state,
               "EVENT STATUS SERVICE=ACTIVE|EBPF=HEALTHY|VCACHE=CACHE\n") == 1);
    assert(ev_state.changed_icon == 0);
    assert(ev_state.changed_tooltip == 0);
  }

  /* Pure-libc XDG desktop login autostart helper */
  {
    assert(sni_lifecycle_command(SNI_LIFECYCLE_AUTOSTART, 1) == NULL);
    assert(sni_lifecycle_command(SNI_LIFECYCLE_AUTOSTART, 0) == NULL);

    const char *orig_cfg = getenv("XDG_CONFIG_HOME");
    char saved_cfg[512] = {0};
    int had_cfg = orig_cfg != NULL;
    if (had_cfg)
      snprintf(saved_cfg, sizeof(saved_cfg), "%s", orig_cfg);

    char auto_cfg[] = "/tmp/phase4-autostart-XXXXXX";
    assert(mkdtemp(auto_cfg) != NULL);
    assert(setenv("XDG_CONFIG_HOME", auto_cfg, 1) == 0);

    char desktop_path[512] = {0};
    assert(sni_autostart_path(desktop_path, sizeof(desktop_path)) ==
           ERR_SUCCESS);
    assert(strstr(desktop_path, "/autostart/x3d-toggle-sni.desktop") != NULL);
    assert(sni_autostart_is_enabled(NULL) == 0);

    /* Enable writes valid XDG autostart desktop entry and updates sniSTATE */
    assert(sni_autostart_set_enabled(NULL, 1, "qt6") == ERR_SUCCESS);
    assert(sni_autostart_is_enabled(NULL) == 1);
    {
      FILE *fp = fopen(desktop_path, "rb");
      assert(fp != NULL);
      char content[1024] = {0};
      size_t n = fread(content, 1, sizeof(content) - 1, fp);
      fclose(fp);
      assert(n > 0);
      assert(strstr(content, "[Desktop Entry]") != NULL);
      assert(strstr(content, "--tray") != NULL);
      assert(strstr(content, "X-GNOME-Autostart-enabled=true") != NULL);
    }
    sniSTATE auto_st;
    sni_state_init(&auto_st);
    sni_state_update(&auto_st, NULL, NULL);
    assert(auto_st.autostart_enabled == 1);

    /* Respects XDG disable overrides (Hidden=true / X-GNOME-Autostart-enabled=false) */
    write_fixture(desktop_path,
                  "[Desktop Entry]\n"
                  "Type=Application\n"
                  "Hidden=true\n");
    assert(sni_autostart_is_enabled(NULL) == 0);

    write_fixture(desktop_path,
                  "[Desktop Entry]\n"
                  "Type=Application\n"
                  "X-GNOME-Autostart-enabled=false\n");
    assert(sni_autostart_is_enabled(NULL) == 0);

    /* Disable removes the entry and flips sniSTATE back to passive */
    assert(sni_autostart_set_enabled(NULL, 0, "qt6") == ERR_SUCCESS);
    assert(sni_autostart_is_enabled(NULL) == 0);
    sni_state_update(&auto_st, NULL, NULL);
    assert(auto_st.autostart_enabled == 0);

    /* Reject symlink target for both read and write/remove */
    assert(symlink("/dev/null", desktop_path) == 0);
    assert(sni_autostart_is_enabled(NULL) == 0);
    assert(sni_autostart_set_enabled(NULL, 1, "qt6") == ERR_IO);
    assert(sni_autostart_set_enabled(NULL, 0, "qt6") == ERR_IO);
    assert(unlink(desktop_path) == 0);

    /* Reject non-directory autostart parent */
    char auto_dir[512];
    snprintf(auto_dir, sizeof(auto_dir), "%s/autostart", auto_cfg);
    assert(rmdir(auto_dir) == 0);
    write_fixture(auto_dir, "blocked\n");
    assert(sni_autostart_set_enabled(NULL, 1, "gtk4") == ERR_IO);
    assert(unlink(auto_dir) == 0);
    assert(rmdir(auto_cfg) == 0);

    if (had_cfg)
      assert(setenv("XDG_CONFIG_HOME", saved_cfg, 1) == 0);
    else
      assert(unsetenv("XDG_CONFIG_HOME") == 0);
  }
}

int main(void) {
  test_registry();
  test_model();
  test_loader_and_apply();
  test_example_template();
  test_stubs();
  test_sched_ext_model();
  test_tiered_live_snapshot();
  test_sni_core();
  puts("phase4-common-ok");
  return 0;
}
