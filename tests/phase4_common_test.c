#include "card_loader.h"
#include "cards.h"
#include "error.h"
#include "ipc.h"
#include "model.h"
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
  const cardSPEC *switcher = cards_find(&registry, "quick-mode-switcher");
  assert(switcher != NULL);
  assert(cards_apply_item(switcher, &switcher->items[0], &model, NULL, 0) ==
         ERR_SUCCESS);
  assert(strcmp(transport.last_command, "SET_MODE cache") == 0);
  const cardSPEC *options = cards_find(&registry, "desktop-options");
  assert(options != NULL);
  const cardITEM *emergency = &options->items[options->item_count - 1];
  assert(cards_apply_item(options, emergency, &model, NULL, 0) ==
         ERR_PERMISSION);
  assert(cards_apply_item(options, emergency, &model, NULL, 1) ==
         ERR_SUCCESS);
  assert(strcmp(transport.last_command, "RESTORE_DEFAULTS") == 0);
  cards_shutdown(&registry);
}

static void test_model(void) {
  FakeTransport transport = {.result = ERR_SUCCESS};
  modelSTATE model;
  model_init(&model, fake_request, &transport);
  const char *status =
      "DAEMON=ACTIVE|EBPF=HEALTHY|SCHED=ACTIVE|VCACHE=CACHE|"
      "BOOST=ENABLED|CCD=OPTIMIZED|CCD0=ONLINE|CCD1=ONLINE|"
      "DRIVER=ACTIVE|EPP=PERFORMANCE|DYNEPP=1|GOV=PERFORMANCE|"
      "SMT=ON|PLAT=AM5|CAPS=123|AOD_SUP=1|PPT=80.0 W / 100 W|"
      "TDC=60.0 A / 90 A|EDC=70.0 A / 100 A|MEM=6000 MHz";
  assert(model_parse_status(&model, status) == ERR_SUCCESS);
  assert(model.connected == 1);
  assert(strcmp(model.vcache, "CACHE") == 0);
  assert(model.capabilities == 123);
  assert(model.aod_supported == 1);
  char prior_daemon[sizeof(model.daemon)];
  snprintf(prior_daemon, sizeof(prior_daemon), "%s", model.daemon);
  assert(model_parse_status(&model, "EBPF=HEALTHY") == ERR_IPC);
  assert(strcmp(model.daemon, prior_daemon) == 0);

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
  assert(model_parse_status(&model, "DAEMON=ACTIVE|CAPS=-1") == ERR_IPC);
  assert(strcmp(model.daemon, prior_daemon) == 0);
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
      "label=Daemon State\n"
      "type=telemetry\n"
      "binding=model\n"
      "model_key=DAEMON\n");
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
      "[card]\nid=daemon-status\ntitle=Replace Builtin\npage=dashboard\n"
      "mode=current\n[item.bad]\nlabel=Status\ntype=telemetry\n"
      "binding=model\nmodel_key=DAEMON\n",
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
  assert(strcmp(transport.last_command, "RESTORE_DEFAULTS") == 0);
  assert(state.process_rule_count == 0);
  assert(state.saved_profile_count == 0);
}

int main(void) {
  test_registry();
  test_model();
  test_loader_and_apply();
  test_example_template();
  test_stubs();
  puts("phase4-common-ok");
  return 0;
}
