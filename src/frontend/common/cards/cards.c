#include "cards.h"

#include "buttons.h"
#include "error.h"
#include "xui.h"

static const cardSPEC *(*const k_builtin_factories[])(
    void) = {
    card_switcher_spec,  card_gpu_spec,
    card_cpu_spec,       card_irq_spec,
    card_aod_spec,       card_status_spec,
    card_system_spec,    card_about_spec,
    card_modes_spec,     card_vectors_spec,
    card_topology_spec,  card_verification_spec,
    card_behavior_spec,  card_lifecycles_spec,
    card_networking_spec,card_hysteresis_spec,
    card_kernel_spec,    card_clang_spec,
    card_valgrind_spec,  card_cppcheck_spec,
    card_logger_spec,    card_games_spec,
    card_manager_spec,   card_policy_spec,
    card_interface_spec, card_layout_spec,
    card_launcher_spec,  card_options_spec,
};

static char *card_dup_string(const char *value) {
  if (!value)
    return NULL;
  size_t len = strlen(value);
  char *copy = malloc(len + 1);
  if (!copy)
    return NULL;
  memcpy(copy, value, len + 1);
  return copy;
}

static void card_clear_item(cardITEM *item) {
  if (!item)
    return;
  free((void *)item->id);
  free((void *)item->label);
  free((void *)item->model_key);
  free((void *)item->config_key);
  free((void *)item->read_command);
  free((void *)item->apply_command);
  free((void *)item->read_path);
  free((void *)item->launcher_id);
  free((void *)item->button_id);
  free((void *)item->unit);
  free((void *)item->default_value);
  free((void *)item->value_on);
  free((void *)item->value_off);
  if (item->options) {
    cardOPTION *options = (cardOPTION *)item->options;
    for (size_t j = 0; j < item->option_count; j++) {
      free((void *)options[j].label);
      free((void *)options[j].value);
    }
    free(options);
  }
  memset(item, 0, sizeof(*item));
}

static void card_free_items(cardITEM *items, size_t count) {
  if (!items)
    return;
  for (size_t i = 0; i < count; i++) {
    card_clear_item(&items[i]);
  }
  free(items);
}

static void card_free_owned(const cardSPEC *card) {
  if (!card)
    return;
  cardSPEC *owned = (cardSPEC *)card;
  free((void *)owned->id);
  free((void *)owned->title);
  card_free_items((cardITEM *)owned->items, owned->item_count);
  free(owned);
}

static int card_clone_string(const char *source, const char **out) {
  if (!source) {
    *out = NULL;
    return ERR_SUCCESS;
  }
  char *copy = card_dup_string(source);
  if (!copy)
    return ERR_MEM;
  *out = copy;
  return ERR_SUCCESS;
}

static int card_clone_item(const cardITEM *source, cardITEM *out) {
  memset(out, 0, sizeof(*out));
  out->kind = source->kind;
  out->binding = source->binding;
  out->option_count = source->option_count;
  out->minimum = source->minimum;
  out->maximum = source->maximum;
  out->step = source->step;
  out->capability_mask = source->capability_mask;
  out->backend_ready = source->backend_ready;
  const char **strings[] = {
      &out->id,           &out->label,       &out->model_key,
      &out->config_key,   &out->read_command,&out->apply_command,
      &out->read_path,    &out->launcher_id, &out->button_id,
      &out->unit,         &out->default_value,&out->value_on,
      &out->value_off};
  const char *originals[] = {
      source->id,           source->label,       source->model_key,
      source->config_key,   source->read_command,source->apply_command,
      source->read_path,    source->launcher_id, source->button_id,
      source->unit,         source->default_value,source->value_on,
      source->value_off};
  for (size_t i = 0; i < sizeof(strings) / sizeof(strings[0]); i++) {
    *strings[i] = NULL;
    if (originals[i] &&
        card_clone_string(originals[i], strings[i]) != ERR_SUCCESS) {
      card_clear_item(out);
      return ERR_MEM;
    }
  }

  if (source->option_count > 0) {
    cardOPTION *options = malloc(source->option_count * sizeof(*options));
    if (!options) {
      card_clear_item(out);
      return ERR_MEM;
    }
    memset(options, 0, source->option_count * sizeof(*options));
    for (size_t i = 0; i < source->option_count; i++) {
      if (card_clone_string(source->options[i].label, &options[i].label) !=
              ERR_SUCCESS ||
          card_clone_string(source->options[i].value, &options[i].value) !=
              ERR_SUCCESS) {
        out->options = options;
        card_clear_item(out);
        return ERR_MEM;
      }
    }
    out->options = options;
  }
  return ERR_SUCCESS;
}

static cardSPEC *card_clone(const cardSPEC *source) {
  if (!source)
    return NULL;
  cardSPEC *copy = malloc(sizeof(*copy));
  if (!copy)
    return NULL;
  memset(copy, 0, sizeof(*copy));
  *copy = *source;
  copy->id = NULL;
  copy->title = NULL;
  copy->items = NULL;
  if (card_clone_string(source->id, &copy->id) != ERR_SUCCESS ||
      card_clone_string(source->title, &copy->title) != ERR_SUCCESS)
    goto fail;

  cardITEM *items = NULL;
  if (source->item_count > 0) {
    items = malloc(source->item_count * sizeof(*items));
    if (!items)
      goto fail;
    memset(items, 0, source->item_count * sizeof(*items));
    copy->items = items;
    for (size_t i = 0; i < source->item_count; i++) {
      if (card_clone_item(&source->items[i], &items[i]) != ERR_SUCCESS)
        goto fail;
    }
  }
  return copy;

fail:
  card_free_owned(copy);
  return NULL;
}

void cards_init(cardREGISTRY *registry) {
  if (!registry)
    return;
  memset(registry, 0, sizeof(*registry));
  registry->builtin_count =
      sizeof(k_builtin_factories) / sizeof(k_builtin_factories[0]);
  for (size_t i = 0; i < registry->builtin_count; i++)
    registry->entries[i] = k_builtin_factories[i]();
  registry->count = registry->builtin_count;
}

void cards_shutdown(cardREGISTRY *registry) {
  if (!registry)
    return;
  for (size_t i = registry->builtin_count; i < registry->count; i++) {
    if (registry->owned[i])
      card_free_owned(registry->entries[i]);
  }
  memset(registry, 0, sizeof(*registry));
}

size_t cards_count(const cardREGISTRY *registry) {
  return registry ? registry->count : 0;
}

const cardSPEC *cards_at(const cardREGISTRY *registry, size_t index) {
  if (!registry || index >= registry->count)
    return NULL;
  return registry->entries[index];
}

const cardSPEC *cards_find(const cardREGISTRY *registry,
                                  const char *id) {
  if (!registry || !id)
    return NULL;
  for (size_t i = 0; i < registry->count; i++) {
    if (strcmp(registry->entries[i]->id, id) == 0)
      return registry->entries[i];
  }
  return NULL;
}

int cards_page_count(const cardREGISTRY *registry, cardPAGE page) {
  if (!registry || page < CARD_PAGE_DASHBOARD ||
      page >= CARD_PAGE_COUNT)
    return -1;
  int count = 0;
  for (size_t i = 0; i < registry->count; i++) {
    if (registry->entries[i]->page == page)
      count++;
  }
  return count;
}

const cardSPEC *cards_page_at(const cardREGISTRY *registry,
                                     cardPAGE page, size_t index) {
  if (!registry || page < CARD_PAGE_DASHBOARD ||
      page >= CARD_PAGE_COUNT)
    return NULL;
  size_t current = 0;
  for (size_t i = 0; i < registry->count; i++) {
    if (registry->entries[i]->page != page)
      continue;
    if (current++ == index)
      return registry->entries[i];
  }
  return NULL;
}

static int card_index(const cardREGISTRY *registry, const char *id) {
  for (size_t i = 0; i < registry->count; i++) {
    if (strcmp(registry->entries[i]->id, id) == 0)
      return (int)i;
  }
  return -1;
}

int cards_add_dropin(cardREGISTRY *registry,
                         const cardSPEC *dropin) {
  if (!registry || !dropin || !dropin->id || !dropin->title ||
      dropin->origin == CARD_ORIGIN_BUILTIN)
    return ERR_INVALID_ARGS;
  int existing = card_index(registry, dropin->id);
  if (existing >= 0 && existing < (int)registry->builtin_count)
    return ERR_PERMISSION;
  if (existing >= 0 &&
      registry->entries[existing]->origin == CARD_ORIGIN_USER &&
      dropin->origin == CARD_ORIGIN_SYSTEM)
    return ERR_SUCCESS;
  if (existing < 0 &&
      registry->count >=
          CARD_MAX_BUILTINS + CARD_MAX_DROPINS)
    return ERR_LONG;

  cardSPEC *copy = card_clone(dropin);
  if (!copy)
    return ERR_MEM;
  if (existing >= 0) {
    if (registry->owned[existing])
      card_free_owned(registry->entries[existing]);
    registry->entries[existing] = copy;
    registry->owned[existing] = 1;
    return ERR_SUCCESS;
  }
  registry->entries[registry->count] = copy;
  registry->owned[registry->count] = 1;
  registry->count++;
  return ERR_SUCCESS;
}

static void card_trim(char *text) {
  size_t len = strlen(text);
  while (len > 0 && (text[len - 1] == '\n' || text[len - 1] == '\r')) {
    text[--len] = '\0';
  }
}

static int card_copy_value(cardVALUE *value, const char *text, int valid,
                           int enabled) {
  if (!value)
    return ERR_INVALID_ARGS;
  if (!text)
    text = "";
  size_t len = strlen(text);
  if (len >= sizeof(value->text))
    len = sizeof(value->text) - 1;
  memcpy(value->text, text, len);
  value->text[len] = '\0';
  value->valid = valid;
  value->enabled = enabled;
  return ERR_SUCCESS;
}

static int card_open_read_path(const char *path) {
  const char *root = NULL;
  const char *relative = NULL;
  if (path && strncmp(path, "/proc/", 6) == 0) {
    root = "/proc";
    relative = path + 6;
  } else if (path &&
             (strncmp(path, "/sys/class/hwmon/", 17) == 0 ||
              strncmp(path, "/sys/devices/", 13) == 0)) {
    root = "/sys";
    relative = path + 5;
  }
  if (!root || !relative || !relative[0] || strstr(relative, ".."))
    return -1;

  int root_fd = open(root, O_RDONLY);
  if (root_fd < 0)
    return -1;
  struct open_how how;
  memset(&how, 0, sizeof(how));
  how.flags = O_RDONLY | O_CLOEXEC | O_NOFOLLOW;
  how.resolve = RESOLVE_BENEATH | RESOLVE_NO_MAGICLINKS;
  int fd = openat2(root_fd, relative, &how, sizeof(how));
  close(root_fd);
  return fd;
}

static int card_read_path(const char *path, char *out, size_t out_size) {
  int fd = card_open_read_path(path);
  if (fd < 0)
    return ERR_PERMISSION;
  ssize_t n = read(fd, out, out_size - 1);
  close(fd);
  if (n <= 0) {
    out[0] = '\0';
    return ERR_IO;
  }
  out[n] = '\0';
  card_trim(out);
  return ERR_SUCCESS;
}

int cards_populate(const cardSPEC *card, modelSTATE *model,
                       cardVALUE *values, size_t value_capacity,
                       size_t *value_count) {
  if (!card || !model || !values || !value_count ||
      card->item_count > value_capacity)
    return ERR_INVALID_ARGS;
  memset(values, 0, value_capacity * sizeof(*values));
  *value_count = card->item_count;

  for (size_t i = 0; i < card->item_count; i++) {
    const cardITEM *item = &card->items[i];
    uint64_t required_caps = card->capability_mask | item->capability_mask;
    values[i].visible =
        required_caps == 0 || model->force_unsupported ||
        (model->capabilities & required_caps) == required_caps;
    if (values[i].visible && item->launcher_id && !model->force_unsupported)
      values[i].visible = button_launcher_installed(item->launcher_id);
    values[i].enabled = item->backend_ready != 0;
    if (!values[i].visible) {
      values[i].valid = 0;
      continue;
    }
    int rc = ERR_UNSUPPORTED;
    if (item->binding == CARD_BIND_STATIC) {
      rc = card_copy_value(&values[i], item->default_value, 1,
                            item->backend_ready);
    } else if (item->binding == CARD_BIND_MODEL &&
               model_lookup(model, item->model_key, values[i].text,
                                sizeof(values[i].text))) {
      rc = ERR_SUCCESS;
      values[i].valid = 1;
      values[i].enabled = item->backend_ready != 0;
    } else if (item->binding == CARD_BIND_CONFIG && !model->connected) {
      rc = ERR_OFFLINE;
      values[i].valid = 0;
    } else if (item->binding == CARD_BIND_CONFIG) {
      rc = model_config_get(model, item->config_key, values[i].text,
                                sizeof(values[i].text));
      values[i].valid = rc == ERR_SUCCESS;
    } else if (item->binding == CARD_BIND_READ_COMMAND &&
               !model->connected) {
      rc = ERR_OFFLINE;
      values[i].valid = 0;
    } else if (item->binding == CARD_BIND_READ_COMMAND) {
      rc = model_send(model, item->read_command, values[i].text,
                          sizeof(values[i].text));
      values[i].valid = rc == ERR_SUCCESS;
    } else if (item->binding == CARD_BIND_READ_PATH) {
      rc = card_read_path(item->read_path, values[i].text,
                          sizeof(values[i].text));
      values[i].valid = rc == ERR_SUCCESS;
    } else if (item->binding == CARD_BIND_STUB) {
      rc = card_copy_value(&values[i], item->default_value, 1, 0);
      values[i].enabled = 0;
    }
    if (rc != ERR_SUCCESS && values[i].text[0] == '\0')
      model->last_error = rc;
    if (!values[i].valid && item->kind != CARD_ITEM_ACTION &&
        item->kind != CARD_ITEM_TELEMETRY &&
        item->kind != CARD_ITEM_TOPOLOGY &&
        item->kind != CARD_ITEM_LOG)
      values[i].enabled = 0;
  }
  return ERR_SUCCESS;
}

static int card_value_allowed(const char *value) {
  if (!value || !value[0] || strlen(value) > 128)
    return 0;
  for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
    if (*p < 0x20 || *p == 0x7f || *p == '|')
      return 0;
  }
  return 1;
}

static int card_value_matches_item(const cardITEM *item, const char *value) {
  if (!item || !card_value_allowed(value))
    return 0;
  if (item->kind == CARD_ITEM_TOGGLE) {
    return (item->value_on && strcmp(value, item->value_on) == 0) ||
           (item->value_off && strcmp(value, item->value_off) == 0);
  }
  if (item->kind == CARD_ITEM_DROPDOWN && item->option_count > 0) {
    for (size_t i = 0; i < item->option_count; i++) {
      if (strcmp(value, item->options[i].value) == 0)
        return 1;
    }
    return 0;
  }
  if (item->kind == CARD_ITEM_SLIDER || item->kind == CARD_ITEM_NUMBER) {
    char *end = NULL;
    errno = 0;
    long numeric = strtol(value, &end, 10);
    if (end == value || *end != '\0' || errno == ERANGE)
      return 0;
    if (item->minimum != 0 || item->maximum != 0) {
      if (numeric < item->minimum || numeric > item->maximum)
        return 0;
    }
  }
  return 1;
}

static int card_expand_command(const cardITEM *item, const char *value,
                               char *out, size_t out_size) {
  if (!item || !item->apply_command || !card_value_allowed(value))
    return ERR_INVALID_ARGS;
  const char *token = strstr(item->apply_command, "{value}");
  if (!token) {
    int len = printf_sn(out, out_size, "%s", item->apply_command);
    return len > 0 && (size_t)len < out_size ? ERR_SUCCESS : ERR_LONG;
  }
  size_t prefix = (size_t)(token - item->apply_command);
  size_t suffix = strlen(token + strlen("{value}"));
  size_t value_len = strlen(value);
  if (prefix + value_len + suffix >= out_size)
    return ERR_LONG;
  memcpy(out, item->apply_command, prefix);
  memcpy(out + prefix, value, value_len);
  memcpy(out + prefix + value_len, token + strlen("{value}"),
         suffix + 1);
  return ERR_SUCCESS;
}

int cards_apply_item(const cardSPEC *card, const cardITEM *item,
                         modelSTATE *model, const char *value,
                         int confirmed) {
  if (!card || !item)
    return ERR_INVALID_ARGS;
  if (item->binding == CARD_BIND_STUB || !item->backend_ready)
    return ERR_UNSUPPORTED;
  if (item->config_key &&
      strcmp(item->config_key, "NET_PRESET") == 0 && value &&
      strcmp(value, "custom") == 0)
    return ERR_SYNTAX;
  uint64_t required_caps = card->capability_mask | item->capability_mask;
  if (required_caps != 0 &&
      (!model || (!model->force_unsupported &&
                  (model->capabilities & required_caps) != required_caps)))
    return ERR_UNSUPPORTED;
  if (item->launcher_id)
    return button_launch(item->launcher_id);
  if (item->button_id) {
    const buttonSPEC *button = button_find(item->button_id);
    int enabled = value && (strcmp(value, "1") == 0 ||
                            strcmp(value, "enabled") == 0);
    return button_execute(button, model, enabled, confirmed);
  }

  if (item->apply_command && !strstr(item->apply_command, "{value}")) {
    char response[256] = {0};
    return model_send(model, item->apply_command, response, sizeof(response));
  }

  const char *selected = value;
  if (item->kind == CARD_ITEM_TOGGLE && !selected)
    selected = item->value_on;
  if (!selected || !selected[0])
    selected = item->default_value;
  if (!selected || !card_value_matches_item(item, selected))
    return ERR_SYNTAX;

  char command[384] = {0};
  if (item->config_key && !item->apply_command) {
    int len = printf_sn(command, sizeof(command), "SET_CONFIG %s %s",
                        item->config_key, selected);
    if (len <= 0 || (size_t)len >= sizeof(command))
      return ERR_LONG;
  } else {
    int rc = card_expand_command(item, selected, command, sizeof(command));
    if (rc != ERR_SUCCESS)
      return rc;
  }
  char response[256] = {0};
  return model_send(model, command, response, sizeof(response));
}

int cards_item_is_pill(const cardSPEC *card, const cardITEM *item) {
  if (!card || !item)
    return 0;
  if (card->mode == CARD_MODE_DANGER)
    return 0;
  if (item->button_id && strcmp(item->button_id, "emergency") == 0)
    return 0;
  if (card->id && strcmp(card->id, "system-profile") == 0)
    return item->kind == CARD_ITEM_TOGGLE;
  return item->kind == CARD_ITEM_TOGGLE || item->kind == CARD_ITEM_ACTION;
}