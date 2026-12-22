#include "card_loader.h"

#include "buttons.h"
#include "config.h"
#include "error.h"
#include "ipc.h"
#include "xui.h"

static void loader_report(cardLOAD_REPORT *report, const char *path, int error,
                          const char *message) {
  if (!report)
    return;
  if (report->diagnostic_count >= CARD_LOADER_DIAGNOSTICS_MAX)
    return;
  cardLOAD_DIAGNOSTIC *diagnostic =
      &report->diagnostics[report->diagnostic_count++];
  memset(diagnostic, 0, sizeof(*diagnostic));
  if (path)
    printf_sn(diagnostic->path, sizeof(diagnostic->path), "%s", path);
  if (message)
    printf_sn(diagnostic->message, sizeof(diagnostic->message), "%s", message);
  diagnostic->error = error;
}

static char *loader_trim(char *value) {
  while (*value && isspace((unsigned char)*value))
    value++;
  size_t len = strlen(value);
  while (len > 0 && isspace((unsigned char)value[len - 1]))
    value[--len] = '\0';
  return value;
}

static int loader_safe_token(const char *value) {
  if (!value || !value[0] || strlen(value) > CARD_ID_MAX)
    return 0;
  for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
    if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
        (*p >= '0' && *p <= '9') || *p == '_' || *p == '-' || *p == '.')
      continue;
    return 0;
  }
  return 1;
}

static int loader_safe_text(const char *value, size_t max_len) {
  if (!value || strlen(value) > max_len)
    return 0;
  for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
    if (*p < 0x20 || *p == 0x7f)
      return 0;
  }
  return 1;
}

static int loader_parse_bool(const char *value, int *out) {
  if (strcmp(value, "1") == 0 || strcmp(value, "true") == 0 ||
      strcmp(value, "yes") == 0 || strcmp(value, "on") == 0) {
    *out = 1;
    return 1;
  }
  if (strcmp(value, "0") == 0 || strcmp(value, "false") == 0 ||
      strcmp(value, "no") == 0 || strcmp(value, "off") == 0) {
    *out = 0;
    return 1;
  }
  return 0;
}

static int loader_parse_int(const char *value, int *out) {
  if (!value || !value[0])
    return 0;
  char *end = NULL;
  errno = 0;
  long parsed = strtol(value, &end, 10);
  if (end == value || *end != '\0' || errno == ERANGE ||
      parsed < INT_MIN || parsed > INT_MAX)
    return 0;
  *out = (int)parsed;
  return 1;
}

static int loader_parse_page(const char *value, cardPAGE *page) {
  static const char *const names[CARD_PAGE_COUNT] = {
      "dashboard", "cpu",     "gpu",       "thread", "service",
      "profile",   "advanced", "developer", "extras"};
  for (int i = 0; i < CARD_PAGE_COUNT; i++) {
    if (strcmp(value, names[i]) == 0) {
      *page = (cardPAGE)i;
      return 1;
    }
  }
  return 0;
}

static int loader_parse_mode(const char *value, cardMODE *mode) {
  if (strcmp(value, "current") == 0) {
    *mode = CARD_MODE_CURRENT;
    return 1;
  }
  if (strcmp(value, "staged") == 0) {
    *mode = CARD_MODE_STAGED;
    return 1;
  }
  if (strcmp(value, "immediate") == 0) {
    *mode = CARD_MODE_IMMEDIATE;
    return 1;
  }
  if (strcmp(value, "danger") == 0) {
    *mode = CARD_MODE_DANGER;
    return 1;
  }
  return 0;
}

static int loader_parse_kind(const char *value, cardITEM_KIND *kind) {
  static const char *const names[CARD_ITEM_COUNT] = {
      "telemetry", "toggle", "slider", "number", "dropdown",
      "input", "action", "topology", "log"};
  for (int i = 0; i < CARD_ITEM_COUNT; i++) {
    if (strcmp(value, names[i]) == 0) {
      *kind = (cardITEM_KIND)i;
      return 1;
    }
  }
  return 0;
}

static int loader_parse_binding(const char *value, cardBINDING *binding) {
  if (strcmp(value, "static") == 0)
    *binding = CARD_BIND_STATIC;
  else if (strcmp(value, "model") == 0)
    *binding = CARD_BIND_MODEL;
  else if (strcmp(value, "config") == 0)
    *binding = CARD_BIND_CONFIG;
  else if (strcmp(value, "ipc") == 0)
    *binding = CARD_BIND_READ_COMMAND;
  else if (strcmp(value, "path") == 0)
    *binding = CARD_BIND_READ_PATH;
  else if (strcmp(value, "stub") == 0)
    *binding = CARD_BIND_STUB;
  else
    return 0;
  return 1;
}

static uint64_t loader_capability(const char *name) {
  if (strcmp(name, "CAP_BORE") == 0)
    return CAP_BORE;
  if (strcmp(name, "CAP_THP") == 0)
    return CAP_THP;
  if (strcmp(name, "CAP_SPLIT_LOCK") == 0)
    return CAP_SPLIT_LOCK;
  if (strcmp(name, "CAP_NMI_WATCHDOG") == 0)
    return CAP_NMI_WATCHDOG;
  if (strcmp(name, "CAP_FASTOPEN") == 0)
    return CAP_FASTOPEN;
  if (strcmp(name, "CAP_QDISC") == 0)
    return CAP_QDISC;
  if (strcmp(name, "CAP_AOD") == 0)
    return CAP_AOD;
  if (strcmp(name, "CAP_AOD_SMT") == 0)
    return CAP_AOD_SMT;
  if (strcmp(name, "CAP_DYNAMIC_EPP") == 0)
    return CAP_DYNAMIC_EPP;
  if (strcmp(name, "CAP_FLOOR_FREQ") == 0)
    return CAP_FLOOR_FREQ;
  if (strcmp(name, "CAP_PREFCORE_RANK") == 0)
    return CAP_PREFCORE_RANK;
  if (strcmp(name, "CAP_TCP_CONG") == 0)
    return CAP_TCP_CONG;
  if (strcmp(name, "CAP_PCIE_ASPM") == 0)
    return CAP_PCIE_ASPM;
  if (strcmp(name, "CAP_CPU_DMA_LAT") == 0)
    return CAP_CPU_DMA_LAT;
  if (strcmp(name, "CAP_QT") == 0)
    return CAP_QT;
  return 0;
}

static int loader_parse_caps(char *value, uint64_t *out) {
  if (!out)
    return 0;
  value = loader_trim(value);
  if (!value[0] || strcmp(value, "none") == 0 || strcmp(value, "0") == 0) {
    *out = 0;
    return 1;
  }
  if ((value[0] >= '0' && value[0] <= '9')) {
    return model_parse_capability_mask(value, out);
  }

  uint64_t result = 0;
  char *cursor = value;
  while (cursor && *cursor) {
    char *next = strchr(cursor, '|');
    if (next)
      *next = '\0';
    char *name = loader_trim(cursor);
    uint64_t capability = loader_capability(name);
    if (capability == 0)
      return 0;
    result |= capability;
    cursor = next ? next + 1 : NULL;
  }
  *out = result;
  return 1;
}

static int loader_proc_component_forbidden(const char *path) {
  static const char *const forbidden[] = {
      "root", "cwd", "exe", "fd", "map_files", "ns"};
  const char *cursor = path + sizeof("/proc/") - 1;
  while (*cursor) {
    const char *end = strchr(cursor, '/');
    size_t len = end ? (size_t)(end - cursor) : strlen(cursor);
    for (size_t i = 0; i < sizeof(forbidden) / sizeof(forbidden[0]); i++) {
      size_t expected = strlen(forbidden[i]);
      if (len == expected && strncmp(cursor, forbidden[i], len) == 0)
        return 1;
    }
    if (!end)
      break;
    cursor = end + 1;
  }
  return 0;
}

static int loader_path_allowed(const char *path) {
  if (!path || path[0] != '/' || strstr(path, "..") || strlen(path) > 384)
    return 0;
  if (strncmp(path, "/proc/", 6) == 0)
    return !loader_proc_component_forbidden(path);
  return strncmp(path, "/sys/class/hwmon/", 17) == 0 ||
         strncmp(path, "/sys/devices/", 13) == 0;
}

static int loader_command_allowed(const IpcCommandSpec *spec, int mutation) {
  if (!spec)
    return 0;
  static const char *const read_commands[] = {
      "PING", "MODE", "STATUS", "GET_CONFIG", "GET_TOPOLOGY",
      "POLICY_STATUS", "FLOOR_FREQ_STATUS", "DESKTOP_STATUS",
      "PREFCORE_RANKS", "GAMES_LIST", "ADVANCED_GET", "IRQ_STATUS",
      "AOD_LIVE", "AOD_INFO", "LIVE_SNAPSHOT", "GET_SWITCH_LATENCY"};
  static const char *const mutation_commands[] = {
      "SET_CONFIG", "SET_MODE", "SET_AFFINITY_CONFIG", "SET_CPPC",
      "SET_BOOST", "SET_PARK", "SET_UNPARK", "SET_TDP", "SET_EPP_CCD",
      "SET_EPP", "SET_PSTATE", "SET_GOVERNOR", "SET_PREFCORE",
      "SET_DYNAMIC_EPP", "SET_FLOOR_FREQ", "SET_RUNTIME", "DETECTION_SET",
      "ADVANCED_SET", "SCHEDULER", "IRQ_BIND", "IRQ_RESET", "IRQ_UDEV",
      "NETWORKING_APPLY", "NET_APPLY_PRESET", "SET_ASPM", "SET_DMA_LATENCY",
      "SET_LATENCY_TIMER", "AOD_APPLY", "AOD_SET_SMT"};
  static const char *const backend_mutations[] = {"DESKTOP_SET",
                                                  "NET_KEEPALIVE"};
  if (mutation) {
    for (size_t index = 0;
         index < sizeof(backend_mutations) / sizeof(backend_mutations[0]);
         index++)
      if (strcmp(spec->name, backend_mutations[index]) == 0)
        return 1;
  }
  const char *const *commands =
      mutation ? mutation_commands : read_commands;
  size_t count = mutation
                     ? sizeof(mutation_commands) /
                           sizeof(mutation_commands[0])
                     : sizeof(read_commands) /
                           sizeof(read_commands[0]);
  for (size_t index = 0; index < count; index++)
    if (strcmp(spec->name, commands[index]) == 0)
      return 1;
  return 0;
}

static int loader_expand_validate_command(const char *template,
                                          const char *value, int mutation) {
  if (!template || !template[0] || strlen(template) >= 384)
    return ERR_SYNTAX;
  char command[IPC_FRAME_MAX] = {0};
  const char *token = strstr(template, "{value}");
  if (token) {
    if (!value || !value[0] || strlen(value) > 128 ||
        strchr(token + strlen("{value}"), '{') ||
        strchr(token + strlen("{value}"), '}'))
      return ERR_SYNTAX;
    size_t prefix = (size_t)(token - template);
    size_t value_len = strlen(value);
    size_t suffix_len = strlen(token + strlen("{value}"));
    if (prefix + value_len + suffix_len >= sizeof(command))
      return ERR_LONG;
    memcpy(command, template, prefix);
    memcpy(command + prefix, value, value_len);
    memcpy(command + prefix + value_len, token + strlen("{value}"),
           suffix_len + 1);
    size_t len = prefix + value_len + suffix_len;
    if (len <= 0 || (size_t)len >= sizeof(command))
      return ERR_LONG;
  } else {
    if (strchr(template, '{') || strchr(template, '}'))
      return ERR_SYNTAX;
    printf_sn(command, sizeof(command), "%s", template);
  }

  const IpcCommandSpec *spec = ipc_command_spec(command);
  if (!spec || ipc_command_validate(command, spec) != 0)
    return ERR_SYNTAX;
  if (!loader_command_allowed(spec, mutation))
    return ERR_PERMISSION;
  if (mutation && !spec->mutates)
    return ERR_PERMISSION;
  if (!mutation && (spec->mutates || spec->streams))
    return ERR_PERMISSION;
  return ERR_SUCCESS;
}

static int loader_validate_item(const cardITEM *item) {
  if (!item || !loader_safe_token(item->id) ||
      !loader_safe_text(item->label, CARD_TITLE_MAX) ||
      item->kind < CARD_ITEM_TELEMETRY || item->kind >= CARD_ITEM_COUNT ||
      item->binding < CARD_BIND_STATIC || item->binding > CARD_BIND_STUB)
    return ERR_SYNTAX;
  if (item->option_count > CARD_MAX_OPTIONS)
    return ERR_LONG;
  if ((item->apply_command != NULL) +
          (item->launcher_id != NULL) +
          (item->button_id != NULL) >
      1)
    return ERR_SYNTAX;
  if (item->launcher_id &&
      !button_launcher_supported(item->launcher_id))
    return ERR_PERMISSION;
  if (item->button_id) {
    const buttonSPEC *button = button_find(item->button_id);
    if (!button || !button->backend_ready)
      return ERR_PERMISSION;
  }
  if (item->binding == CARD_BIND_STUB) {
    if (item->model_key || item->config_key || item->read_path ||
        item->read_command || item->apply_command || item->launcher_id ||
        item->button_id || item->value_on || item->value_off ||
        item->backend_ready)
      return ERR_PERMISSION;
    return ERR_SUCCESS;
  }
  if (item->binding == CARD_BIND_MODEL &&
      (!item->model_key || !loader_safe_token(item->model_key)))
    return ERR_SYNTAX;
  if (item->binding == CARD_BIND_CONFIG) {
    if (!item->config_key || !loader_safe_token(item->config_key))
      return ERR_SYNTAX;
    const char *value = item->default_value;
    if (!value || !value[0])
      value = item->value_on;
    if (!value || !value[0])
      return ERR_SYNTAX;
    char command[256];
    int len = printf_sn(command, sizeof(command), "SET_CONFIG %s %s",
                        item->config_key, value);
    if (len <= 0 || (size_t)len >= sizeof(command) ||
        loader_expand_validate_command(command, NULL, 1) != ERR_SUCCESS)
      return ERR_SYNTAX;
    if (item->value_off) {
      len = printf_sn(command, sizeof(command), "SET_CONFIG %s %s",
                      item->config_key, item->value_off);
      if (len <= 0 || (size_t)len >= sizeof(command) ||
          loader_expand_validate_command(command, NULL, 1) != ERR_SUCCESS)
        return ERR_SYNTAX;
    }
  }
  if (item->binding == CARD_BIND_READ_COMMAND &&
      loader_expand_validate_command(item->read_command, NULL, 0) !=
          ERR_SUCCESS)
    return ERR_PERMISSION;
  if (item->binding == CARD_BIND_READ_PATH &&
      !loader_path_allowed(item->read_path))
    return ERR_PERMISSION;
  if (item->apply_command) {
    const char *value = item->default_value ? item->default_value : item->value_on;
    if (strstr(item->apply_command, "{value}") && (!value || !value[0]))
      return ERR_SYNTAX;
    if (loader_expand_validate_command(item->apply_command, value, 1) !=
        ERR_SUCCESS)
      return ERR_PERMISSION;
    if (item->value_off &&
        loader_expand_validate_command(item->apply_command, item->value_off,
                                        1) != ERR_SUCCESS)
      return ERR_PERMISSION;
  }
  return ERR_SUCCESS;
}

int card_loader_validate(const cardSPEC *card) {
  if (!card || !card->items || !loader_safe_token(card->id) ||
      !loader_safe_text(card->title, CARD_TITLE_MAX) ||
      card->page < CARD_PAGE_DASHBOARD || card->page >= CARD_PAGE_COUNT ||
      card->mode < CARD_MODE_CURRENT || card->mode > CARD_MODE_DANGER ||
      card->item_count == 0 || card->item_count > CARD_LOADER_ITEMS_MAX)
    return ERR_SYNTAX;
  if (card->origin == CARD_ORIGIN_BUILTIN ||
      card->mode == CARD_MODE_DANGER)
    return ERR_PERMISSION;

  for (size_t i = 0; i < card->item_count; i++) {
    if (loader_validate_item(&card->items[i]) != ERR_SUCCESS)
      return ERR_SYNTAX;
    for (size_t j = i + 1; j < card->item_count; j++) {
      if (strcmp(card->items[i].id, card->items[j].id) == 0)
        return ERR_SYNTAX;
    }
  }
  return ERR_SUCCESS;
}

static int loader_parse_options(char *value, cardOPTION *options,
                                size_t *option_count) {
  *option_count = 0;
  char *cursor = value;
  while (cursor && *cursor) {
    if (*option_count >= CARD_MAX_OPTIONS)
      return 0;
    char *next = strchr(cursor, ',');
    if (next)
      *next = '\0';
    char *colon = strchr(cursor, ':');
    if (!colon)
      return 0;
    *colon = '\0';
    char *label = loader_trim(cursor);
    char *option_value = loader_trim(colon + 1);
    if (!loader_safe_text(label, 64) || !loader_safe_text(option_value, 64))
      return 0;
    options[*option_count].label = label;
    options[*option_count].value = option_value;
    (*option_count)++;
    cursor = next ? next + 1 : NULL;
  }
  return 1;
}

static int loader_apply_card_field(cardSPEC *card, char *key, char *value) {
  if (strcmp(key, "id") == 0)
    card->id = value;
  else if (strcmp(key, "title") == 0)
    card->title = value;
  else if (strcmp(key, "page") == 0) {
    return loader_parse_page(value, &card->page);
  } else if (strcmp(key, "mode") == 0) {
    return loader_parse_mode(value, &card->mode);
  } else if (strcmp(key, "detached") == 0) {
    return loader_parse_bool(value, &card->detached_allowed);
  } else if (strcmp(key, "clickable") == 0) {
    return loader_parse_bool(value, &card->clickable);
  } else if (strcmp(key, "cap_mask") == 0) {
    return loader_parse_caps(value, &card->capability_mask);
  } else {
    return 0;
  }
  return 1;
}

static int loader_apply_item_field(cardITEM *item,
                                   cardOPTION options[][CARD_MAX_OPTIONS],
                                   size_t item_index, char *key, char *value) {
  if (strcmp(key, "label") == 0)
    item->label = value;
  else if (strcmp(key, "type") == 0)
    return loader_parse_kind(value, &item->kind);
  else if (strcmp(key, "binding") == 0) {
    if (!loader_parse_binding(value, &item->binding))
      return 0;
    if (item->binding == CARD_BIND_STUB)
      item->backend_ready = 0;
  }
  else if (strcmp(key, "model_key") == 0)
    item->model_key = value;
  else if (strcmp(key, "config_key") == 0)
    item->config_key = value;
  else if (strcmp(key, "read_command") == 0)
    item->read_command = value;
  else if (strcmp(key, "apply_command") == 0)
    item->apply_command = value;
  else if (strcmp(key, "read_path") == 0)
    item->read_path = value;
  else if (strcmp(key, "launcher_id") == 0)
    item->launcher_id = value;
  else if (strcmp(key, "button_id") == 0)
    item->button_id = value;
  else if (strcmp(key, "unit") == 0)
    item->unit = value;
  else if (strcmp(key, "default") == 0)
    item->default_value = value;
  else if (strcmp(key, "on") == 0)
    item->value_on = value;
  else if (strcmp(key, "off") == 0)
    item->value_off = value;
  else if (strcmp(key, "min") == 0)
    return loader_parse_int(value, &item->minimum);
  else if (strcmp(key, "max") == 0)
    return loader_parse_int(value, &item->maximum);
  else if (strcmp(key, "step") == 0)
    return loader_parse_int(value, &item->step);
  else if (strcmp(key, "cap_mask") == 0)
    return loader_parse_caps(value, &item->capability_mask);
  else if (strcmp(key, "backend_ready") == 0)
    return loader_parse_bool(value, &item->backend_ready);
  else if (strcmp(key, "options") == 0) {
    if (!loader_parse_options(value, options[item_index],
                              &item->option_count))
      return 0;
    item->options = options[item_index];
  } else {
    return 0;
  }
  return 1;
}

static int loader_parse_buffer(char *buffer, cardSPEC *card,
                               cardITEM items[CARD_LOADER_ITEMS_MAX],
                               cardOPTION options[][CARD_MAX_OPTIONS]) {
  int section = 0;
  int current_item = -1;
  unsigned seen_card_fields = 0;
  size_t item_count = 0;
  char *line = buffer;
  while (line && *line) {
    char *next = strchr(line, '\n');
    if (next)
      *next = '\0';
    char *content = loader_trim(line);
    if (*content && *content != '#' && *content != ';') {
      if (*content == '[') {
        size_t len = strlen(content);
        if (len < 3 || content[len - 1] != ']')
          return 0;
        content[len - 1] = '\0';
        char *name = content + 1;
        if (strcmp(name, "card") == 0) {
          section = 1;
          current_item = -1;
        } else if (strncmp(name, "item.", 5) == 0) {
          if (item_count >= CARD_LOADER_ITEMS_MAX)
            return 0;
          current_item = (int)item_count++;
          memset(&items[current_item], 0, sizeof(items[current_item]));
          items[current_item].id = loader_trim(name + 5);
          items[current_item].kind = CARD_ITEM_TELEMETRY;
          items[current_item].binding = CARD_BIND_STATIC;
          items[current_item].backend_ready = 1;
          items[current_item].step = 1;
          section = 2;
        } else {
          return 0;
        }
      } else {
        char *equals = strchr(content, '=');
        if (!equals)
          return 0;
        *equals = '\0';
        char *key = loader_trim(content);
        char *value = loader_trim(equals + 1);
        if (!key[0] || !value[0])
          return 0;
        if (section == 1) {
          if (strcmp(key, "id") == 0)
            seen_card_fields |= 1U << 0;
          else if (strcmp(key, "title") == 0)
            seen_card_fields |= 1U << 1;
          else if (strcmp(key, "page") == 0)
            seen_card_fields |= 1U << 2;
          else if (strcmp(key, "mode") == 0)
            seen_card_fields |= 1U << 3;
          if (!loader_apply_card_field(card, key, value))
            return 0;
        } else if (section == 2 && current_item >= 0) {
          if (!loader_apply_item_field(
                  &items[current_item], options, (size_t)current_item, key,
                  value))
            return 0;
        } else {
          return 0;
        }
      }
    }
    line = next ? next + 1 : NULL;
  }
  if ((seen_card_fields & 0x0fU) != 0x0fU)
    return 0;
  card->items = items;
  card->item_count = item_count;
  return 1;
}

static int loader_read_file(const char *path, char **out, size_t *out_size) {
  int fd = open(path, O_RDONLY | O_NOFOLLOW);
  if (fd < 0)
    return ERR_IO;
  char *buffer = malloc(CARD_LOADER_FILE_MAX + 1);
  if (!buffer) {
    close(fd);
    return ERR_MEM;
  }
  size_t used = 0;
  while (used < CARD_LOADER_FILE_MAX) {
    ssize_t n = read(fd, buffer + used, CARD_LOADER_FILE_MAX - used);
    if (n > 0) {
      if ((size_t)n > CARD_LOADER_FILE_MAX - used) {
        close(fd);
        free(buffer);
        return ERR_IO;
      }
      used += (size_t)n;
      continue;
    }
    if (n < 0 && errno == EINTR)
      continue;
    if (n < 0) {
      close(fd);
      free(buffer);
      return ERR_IO;
    }
    break;
  }
  if (used == CARD_LOADER_FILE_MAX) {
    char extra = 0;
    ssize_t n = read(fd, &extra, 1);
    if (n != 0) {
      close(fd);
      free(buffer);
      return ERR_LONG;
    }
  }
  close(fd);
  if (used > CARD_LOADER_FILE_MAX) {
    free(buffer);
    return ERR_LONG;
  }
  buffer[used] = '\0';
  *out = buffer;
  *out_size = used;
  return ERR_SUCCESS;
}

int card_loader_load_file(cardREGISTRY *registry, const char *path,
                          cardORIGIN origin, cardLOAD_REPORT *report) {
  if (!registry || !path || path[0] == '\0' ||
      (origin != CARD_ORIGIN_SYSTEM && origin != CARD_ORIGIN_USER))
    return ERR_INVALID_ARGS;
  char *buffer = NULL;
  size_t buffer_size = 0;
  int rc = loader_read_file(path, &buffer, &buffer_size);
  if (rc != ERR_SUCCESS) {
    if (report)
      report->skipped++;
    loader_report(report, path, rc, "could not read card");
    return rc;
  }
  if (buffer_size == 0) {
    free(buffer);
    if (report)
      report->skipped++;
    loader_report(report, path, ERR_SYNTAX, "empty card");
    return ERR_SYNTAX;
  }

  cardSPEC card;
  cardITEM items[CARD_LOADER_ITEMS_MAX];
  cardOPTION options[CARD_LOADER_ITEMS_MAX][CARD_MAX_OPTIONS];
  memset(&card, 0, sizeof(card));
  memset(items, 0, sizeof(items));
  memset(options, 0, sizeof(options));
  card.origin = origin;
  card.mode = CARD_MODE_CURRENT;
  if (!loader_parse_buffer(buffer, &card, items, options) ||
      card_loader_validate(&card) != ERR_SUCCESS) {
    free(buffer);
    if (report)
      report->skipped++;
    loader_report(report, path, ERR_SYNTAX, "invalid or unsafe card");
    return ERR_SYNTAX;
  }

  const cardSPEC *previous = cards_find(registry, card.id);
  int replacing_custom =
      previous && previous->origin != CARD_ORIGIN_BUILTIN;
  rc = cards_add_dropin(registry, &card);
  if (rc == ERR_SUCCESS) {
    if (report) {
      report->loaded++;
      if (replacing_custom)
        report->replaced++;
    }
  } else {
    if (report)
      report->skipped++;
    loader_report(report, path, rc, "card was not registered");
  }
  free(buffer);
  return rc;
}

static int loader_has_conf_suffix(const char *name) {
  size_t len = strlen(name);
  return len > 5 && strcmp(name + len - 5, ".conf") == 0;
}

static void loader_sort_names(char names[][256], size_t count) {
  for (size_t i = 1; i < count; i++) {
    char value[256];
    printf_sn(value, sizeof(value), "%s", names[i]);
    size_t j = i;
    while (j > 0 && strcmp(names[j - 1], value) > 0) {
      printf_sn(names[j], sizeof(names[j]), "%s", names[j - 1]);
      j--;
    }
    printf_sn(names[j], sizeof(names[j]), "%s", value);
  }
}

int card_loader_load_directory(cardREGISTRY *registry, const char *directory,
                               cardORIGIN origin, cardLOAD_REPORT *report) {
  if (!registry || !directory || !directory[0] ||
      (origin != CARD_ORIGIN_SYSTEM && origin != CARD_ORIGIN_USER))
    return ERR_INVALID_ARGS;
  int fd = open(directory, O_RDONLY | O_NOFOLLOW);
  if (fd < 0) {
    if (errno == ENOENT)
      return ERR_SUCCESS;
    loader_report(report, directory, ERR_IO, "could not open card directory");
    return ERR_IO;
  }

  char names[64][256];
  size_t name_count = 0;
  int rc = ERR_SUCCESS;
  char entries[4096];
  int nread = 0;
  while ((nread = getdents64((unsigned int)fd,
                            (struct linux_dirent64 *)entries,
                            sizeof(entries))) > 0) {
    for (int offset = 0; offset < nread;) {
      struct linux_dirent64 *entry =
          (struct linux_dirent64 *)(entries + offset);
      if (entry->d_reclen == 0 || offset + entry->d_reclen > nread) {
        rc = ERR_IO;
        break;
      }
      if (entry->d_type != 10 && loader_has_conf_suffix(entry->d_name)) {
        if (name_count >= sizeof(names) / sizeof(names[0])) {
          rc = ERR_LONG;
          break;
        }
        int len = printf_sn(names[name_count], sizeof(names[name_count]), "%s",
                            entry->d_name);
        if (len <= 0 || (size_t)len >= sizeof(names[name_count])) {
          rc = ERR_LONG;
          break;
        }
        name_count++;
      }
      offset += entry->d_reclen;
    }
    if (rc != ERR_SUCCESS)
      break;
  }
  if (nread < 0)
    rc = ERR_IO;
  close(fd);
  if (rc != ERR_SUCCESS) {
    loader_report(report, directory, rc, "could not enumerate card directory");
    return rc;
  }

  loader_sort_names(names, name_count);
  for (size_t i = 0; i < name_count; i++) {
    char path[768];
    int len = printf_sn(path, sizeof(path), "%s/%s", directory, names[i]);
    if (len <= 0 || (size_t)len >= sizeof(path)) {
      loader_report(report, directory, ERR_LONG, "card path too long");
      continue;
    }
    (void)card_loader_load_file(registry, path, origin, report);
  }
  return ERR_SUCCESS;
}

int card_loader_load(cardREGISTRY *registry, const char *system_directory,
                     const char *user_directory, cardLOAD_REPORT *report) {
  if (!registry)
    return ERR_INVALID_ARGS;
  int system_rc =
      system_directory
          ? card_loader_load_directory(registry, system_directory,
                                       CARD_ORIGIN_SYSTEM, report)
          : ERR_SUCCESS;
  int user_rc =
      user_directory ? card_loader_load_directory(registry, user_directory,
                                                   CARD_ORIGIN_USER, report)
                     : ERR_SUCCESS;
  return system_rc != ERR_SUCCESS ? system_rc : user_rc;
}

int card_loader_load_default(cardREGISTRY *registry, cardLOAD_REPORT *report) {
  if (!registry)
    return ERR_INVALID_ARGS;
  char user_directory[512] = {0};
  const char *xdg = getenv("XDG_CONFIG_HOME");
  if (xdg && xdg[0]) {
    int len = printf_sn(user_directory, sizeof(user_directory),
                        "%s/x3d-toggle/cards.d", xdg);
    if (len <= 0 || (size_t)len >= sizeof(user_directory))
      return ERR_LONG;
  } else {
    const char *home = getenv("HOME");
    if (home && home[0]) {
      int len = printf_sn(user_directory, sizeof(user_directory),
                          "%s/.config/x3d-toggle/cards.d", home);
      if (len <= 0 || (size_t)len >= sizeof(user_directory))
        return ERR_LONG;
    }
  }
  return card_loader_load(registry, "/etc/x3d-toggle.d/cards.d",
                          user_directory[0] ? user_directory : NULL, report);
}

const cardLOAD_DIAGNOSTIC *card_loader_diagnostic_at(
    const cardLOAD_REPORT *report, size_t index) {
  if (!report || index >= report->diagnostic_count)
    return NULL;
  return &report->diagnostics[index];
}