#include "model.h"

#include "error.h"
#include "ipc.h"
#include "xui.h"

static int model_default_request(void *context, const char *command,
                                 char *response, size_t response_size) {
  (void)context;
  return ipc_request(command, response, response_size, IPC_REQUEST_QUIET);
}

static void model_copy(char *out, size_t out_size, const char *value) {
  if (!out || out_size == 0)
    return;
  if (!value)
    value = "";
  size_t len = strlen(value);
  if (len >= out_size)
    len = out_size - 1;
  memcpy(out, value, len);
  out[len] = '\0';
}

static int model_payload_value(const char *payload, const char *key, char sep,
                               char *out, size_t out_size) {
  if (!payload || !key || !out || out_size == 0)
    return 0;
  size_t key_len = strlen(key);
  const char *cursor = payload;
  while (*cursor) {
    if (strncmp(cursor, key, key_len) == 0 && cursor[key_len] == '=') {
      const char *value = cursor + key_len + 1;
      const char *end = strchr(value, sep);
      size_t len = end ? (size_t)(end - value) : strlen(value);
      if (len >= out_size)
        len = out_size - 1;
      memcpy(out, value, len);
      out[len] = '\0';
      return 1;
    }
    const char *next = strchr(cursor, sep);
    if (!next)
      break;
    cursor = next + 1;
  }
  out[0] = '\0';
  return 0;
}

static int model_parse_integer(const char *value, int *out) {
  if (!value || !value[0] || !out)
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

int model_parse_capability_mask(const char *value, uint64_t *out) {
  if (!value || !value[0] || !out ||
      value[0] == '+' || value[0] == '-')
    return 0;
  unsigned base = 10;
  const char *cursor = value;
  if (cursor[0] == '0' && (cursor[1] == 'x' || cursor[1] == 'X')) {
    base = 16;
    cursor += 2;
  }
  if (!*cursor)
    return 0;
  uint64_t result = 0;
  const uint64_t maximum = ~(uint64_t)0;
  while (*cursor) {
    unsigned digit;
    if (*cursor >= '0' && *cursor <= '9')
      digit = (unsigned)(*cursor - '0');
    else if (base == 16 && *cursor >= 'a' && *cursor <= 'f')
      digit = (unsigned)(*cursor - 'a') + 10;
    else if (base == 16 && *cursor >= 'A' && *cursor <= 'F')
      digit = (unsigned)(*cursor - 'A') + 10;
    else
      return 0;
    if (digit >= base || result > (maximum - digit) / base)
      return 0;
    result = result * base + digit;
    cursor++;
  }
  *out = result;
  return 1;
}

static int model_copy_payload_field(const char *payload, const char *key,
                                    char sep, char *out, size_t out_size,
                                    const char *fallback) {
  char value[MODEL_TEXT * 2] = {0};
  if (model_payload_value(payload, key, sep, value, sizeof(value))) {
    model_copy(out, out_size, value);
    return 1;
  }
  model_copy(out, out_size, fallback);
  return 0;
}

static int model_parse_int_list(const char *value, int *out, size_t count) {
  if (!value || !out || count == 0)
    return 0;
  const char *cursor = value;
  for (size_t i = 0; i < count; i++) {
    char *end = NULL;
    errno = 0;
    long parsed = strtol(cursor, &end, 10);
    if (end == cursor || errno == ERANGE || parsed < INT_MIN ||
        parsed > INT_MAX)
      return 0;
    out[i] = (int)parsed;
    if (i + 1 == count) {
      return *end == '\0';
    }
    if (*end != ',')
      return 0;
    cursor = end + 1;
  }
  return 0;
}

static int model_parse_double_exact(const char *value, double *out) {
  if (!value || !value[0] || !out)
    return 0;
  const char *p = value;
  int digits = 0;
  int dots = 0;
  if (*p == '-' || *p == '+')
    p++;
  for (; *p; p++) {
    if (*p == '.') {
      if (++dots > 1)
        return 0;
    } else if (*p >= '0' && *p <= '9') {
      digits++;
    } else {
      return 0;
    }
  }
  if (digits == 0)
    return 0;
  *out = atof(value);
  return 1;
}

static void model_reset_offline(modelSTATE *model) {
  if (!model)
    return;
  model->connected = 0;
  model->capabilities = 0;
  model->aod_supported = 0;
  model->cache_mask[0] = '\0';
  model->frequency_mask[0] = '\0';
  model->ccd1_start = 0;
  model->total_cores = 0;
  memset(&model->aod_info, 0, sizeof(model->aod_info));
  memset(&model->aod_live, 0, sizeof(model->aod_live));
  model_copy(model->daemon, sizeof(model->daemon), "STOPPED");
  model_copy(model->daemon_state, sizeof(model->daemon_state), "UNKNOWN");
  model_copy(model->ipc_status, sizeof(model->ipc_status), "SOCKET OFFLINE");
  model_copy(model->ebpf, sizeof(model->ebpf), "INACTIVE");
  model_copy(model->scheduler, sizeof(model->scheduler), "INACTIVE");
  model_copy(model->vcache, sizeof(model->vcache), "N/A");
  model_copy(model->boost, sizeof(model->boost), "N/A");
  model_copy(model->ccd, sizeof(model->ccd), "N/A");
  model_copy(model->ccd0, sizeof(model->ccd0), "N/A");
  model_copy(model->ccd1, sizeof(model->ccd1), "N/A");
  model_copy(model->driver, sizeof(model->driver), "N/A");
  model_copy(model->epp, sizeof(model->epp), "N/A");
  model_copy(model->dynamic_epp, sizeof(model->dynamic_epp), "N/A");
  model_copy(model->governor, sizeof(model->governor), "N/A");
  model_copy(model->smt, sizeof(model->smt), "N/A");
  model_copy(model->platform, sizeof(model->platform), "N/A");
  model_copy(model->ppt, sizeof(model->ppt), "N/A");
  model_copy(model->tdc, sizeof(model->tdc), "N/A");
  model_copy(model->edc, sizeof(model->edc), "N/A");
  model_copy(model->mem, sizeof(model->mem), "N/A");
}

void model_init(modelSTATE *model, modelREQUEST request,
                    void *request_context) {
  if (!model)
    return;
  memset(model, 0, sizeof(*model));
  model->request = request ? request : model_default_request;
  model->request_context = request ? request_context : NULL;
  model_reset_offline(model);
}

int model_send(modelSTATE *model, const char *command, char *response,
                   size_t response_size) {
  if (!model || !command || !response || response_size == 0)
    return ERR_INVALID_ARGS;
  const modelREQUEST request =
      model->request ? model->request : model_default_request;
  const IpcCommandSpec *spec = ipc_command_spec(command);
  if (!spec || ipc_command_validate(command, spec) != 0) {
    model->last_error = ERR_SYNTAX;
    return ERR_SYNTAX;
  }
  response[0] = '\0';
  int rc = request(model->request_context, command, response, response_size);
  model->last_error = rc;
  return rc;
}

int model_parse_status(modelSTATE *model, const char *payload) {
  if (!model || !payload || !payload[0])
    return ERR_INVALID_ARGS;
  modelSTATE *destination = model;
  modelSTATE parsed = *model;
  model = &parsed;

  char found[MODEL_TEXT] = {0};
  if (!model_payload_value(payload, "DAEMON", '|', found, sizeof(found)))
    return ERR_IPC;

  model_copy_payload_field(payload, "DAEMON", '|', model->daemon,
                           sizeof(model->daemon), "STOPPED");
  model_copy(model->ipc_status, sizeof(model->ipc_status), "SOCKET ONLINE");
  model_copy_payload_field(payload, "EBPF", '|', model->ebpf,
                           sizeof(model->ebpf), "INACTIVE");
  model_copy_payload_field(payload, "SCHED", '|', model->scheduler,
                           sizeof(model->scheduler), "INACTIVE");
  model_copy_payload_field(payload, "VCACHE", '|', model->vcache,
                           sizeof(model->vcache), "N/A");
  model_copy_payload_field(payload, "BOOST", '|', model->boost,
                           sizeof(model->boost), "N/A");
  model_copy_payload_field(payload, "CCD", '|', model->ccd,
                           sizeof(model->ccd), "N/A");
  model_copy_payload_field(payload, "CCD0", '|', model->ccd0,
                           sizeof(model->ccd0), "N/A");
  model_copy_payload_field(payload, "CCD1", '|', model->ccd1,
                           sizeof(model->ccd1), "N/A");
  model_copy_payload_field(payload, "DRIVER", '|', model->driver,
                           sizeof(model->driver), "N/A");
  model_copy_payload_field(payload, "EPP", '|', model->epp,
                           sizeof(model->epp), "N/A");
  model_copy_payload_field(payload, "DYNEPP", '|', model->dynamic_epp,
                           sizeof(model->dynamic_epp), "N/A");
  model_copy_payload_field(payload, "GOV", '|', model->governor,
                           sizeof(model->governor), "N/A");
  model_copy_payload_field(payload, "SMT", '|', model->smt,
                           sizeof(model->smt), "N/A");
  model_copy_payload_field(payload, "PLAT", '|', model->platform,
                           sizeof(model->platform), "N/A");
  model_copy_payload_field(payload, "PPT", '|', model->ppt,
                           sizeof(model->ppt), "N/A");
  model_copy_payload_field(payload, "TDC", '|', model->tdc,
                           sizeof(model->tdc), "N/A");
  model_copy_payload_field(payload, "EDC", '|', model->edc,
                           sizeof(model->edc), "N/A");
  model_copy_payload_field(payload, "MEM", '|', model->mem,
                           sizeof(model->mem), "N/A");

  char number[96] = {0};
  if (model_payload_value(payload, "CAPS", '|', number, sizeof(number))) {
    uint64_t caps = 0;
    if (!model_parse_capability_mask(number, &caps))
      return ERR_IPC;
    model->capabilities = caps;
  }
  if (model_payload_value(payload, "AOD_SUP", '|', number, sizeof(number))) {
    int supported = 0;
    if (model_parse_integer(number, &supported))
      model->aod_supported = supported != 0;
  }
  model->connected = 1;
  model->last_error = ERR_SUCCESS;
  *destination = parsed;
  return ERR_SUCCESS;
}

int model_parse_topology(modelSTATE *model, const char *payload) {
  if (!model || !payload || !payload[0])
    return ERR_INVALID_ARGS;
  modelSTATE *destination = model;
  modelSTATE parsed = *model;
  model = &parsed;
  if (!model_copy_payload_field(payload, "CACHE", ';', model->cache_mask,
                                sizeof(model->cache_mask), "") ||
      !model_copy_payload_field(payload, "FREQ", ';',
                                model->frequency_mask,
                                sizeof(model->frequency_mask), ""))
    return ERR_IPC;
  char number[64] = {0};
  if (!model_payload_value(payload, "CCD1", ';', number, sizeof(number)) ||
      !model_parse_integer(number, &model->ccd1_start) ||
      !model_payload_value(payload, "TOTAL", ';', number, sizeof(number)) ||
      !model_parse_integer(number, &model->total_cores))
    return ERR_IPC;
  *destination = parsed;
  return ERR_SUCCESS;
}

int model_parse_aod_info(modelSTATE *model, const char *payload) {
  if (!model || !payload || !payload[0])
    return ERR_INVALID_ARGS;
  modelSTATE *destination = model;
  modelSTATE parsed_state = *model;
  model = &parsed_state;
  char raw[256] = {0};
  if (!model_payload_value(payload, "SUPPORTED", '|', raw, sizeof(raw)) ||
      !model_parse_integer(raw, &model->aod_info.supported))
    return ERR_IPC;

  static const char *const fields[] = {"PPT", "TDC", "EDC", "MEM", "SMT"};

  int parsed[5][7] = {{0}};
  for (size_t i = 0; i < 4; i++) {
    if (!model_payload_value(payload, fields[i], '|', raw, sizeof(raw)) ||
        !model_parse_int_list(raw, parsed[i], 7))
      return ERR_IPC;
  }
  if (!model_payload_value(payload, fields[4], '|', raw, sizeof(raw)) ||
      !model_parse_int_list(raw, parsed[4], 2))
    return ERR_IPC;

  model->aod_info.has_ppt = parsed[0][0];
  model->aod_info.ppt_writable = parsed[0][1];
  model->aod_info.ppt_min_w = parsed[0][2];
  model->aod_info.ppt_max_w = parsed[0][3];
  model->aod_info.ppt_step_w = parsed[0][4];
  model->aod_info.ppt_stock_w = parsed[0][5];
  model->aod_info.ppt_bios_w = parsed[0][6];

  model->aod_info.has_tdc = parsed[1][0];
  model->aod_info.tdc_writable = parsed[1][1];
  model->aod_info.tdc_min_a = parsed[1][2];
  model->aod_info.tdc_max_a = parsed[1][3];
  model->aod_info.tdc_step_a = parsed[1][4];
  model->aod_info.tdc_stock_a = parsed[1][5];
  model->aod_info.tdc_bios_a = parsed[1][6];

  model->aod_info.has_edc = parsed[2][0];
  model->aod_info.has_mem = parsed[3][0];
  model->aod_info.edc_writable = parsed[2][1];
  model->aod_info.edc_min_a = parsed[2][2];
  model->aod_info.edc_max_a = parsed[2][3];
  model->aod_info.edc_step_a = parsed[2][4];
  model->aod_info.edc_stock_a = parsed[2][5];
  model->aod_info.edc_bios_a = parsed[2][6];
  model->aod_info.mem_writable = parsed[3][1];
  model->aod_info.mem_min_mhz = parsed[3][2];
  model->aod_info.mem_max_mhz = parsed[3][3];
  model->aod_info.mem_step_mhz = parsed[3][4];
  model->aod_info.mem_stock_mhz = parsed[3][5];
  model->aod_info.mem_cur_mhz = parsed[3][6];
  model->aod_info.has_smt = parsed[4][0];
  model->aod_info.smt_cur = parsed[4][1];
  *destination = parsed_state;
  return ERR_SUCCESS;
}

static int model_parse_pair(const char *value, int *first, double *second,
                            double *third) {
  char first_value[64] = {0};
  char second_value[64] = {0};
  char third_value[64] = {0};
  const char *cursor = value;
  const char *comma1 = strchr(cursor, ',');
  if (!comma1)
    return 0;
  const char *comma2 = strchr(comma1 + 1, ',');
  if (!comma2 || strchr(comma2 + 1, ','))
    return 0;
  size_t first_len = (size_t)(comma1 - cursor);
  size_t second_len = (size_t)(comma2 - comma1 - 1);
  size_t third_len = strlen(comma2 + 1);
  if (first_len >= sizeof(first_value) || second_len >= sizeof(second_value) ||
      third_len >= sizeof(third_value))
    return 0;
  memcpy(first_value, cursor, first_len);
  memcpy(second_value, comma1 + 1, second_len);
  memcpy(third_value, comma2 + 1, third_len);
  char *end = NULL;
  errno = 0;
  long has = strtol(first_value, &end, 10);
  if (end == first_value || *end != '\0' || errno == ERANGE ||
      has < INT_MIN || has > INT_MAX)
    return 0;
  double current = 0.0;
  double limit = 0.0;
  if (!model_parse_double_exact(second_value, &current) ||
      !model_parse_double_exact(third_value, &limit))
    return 0;
  *first = (int)has;
  *second = current;
  *third = limit;
  return 1;
}

int model_parse_aod_live(modelSTATE *model, const char *payload) {
  if (!model || !payload || !payload[0])
    return ERR_INVALID_ARGS;
  modelSTATE *destination = model;
  modelSTATE parsed_state = *model;
  model = &parsed_state;
  char raw[160] = {0};
  if (!model_payload_value(payload, "WMI", '|', raw, sizeof(raw)) ||
      !model_parse_integer(raw, &model->aod_live.wmi_online))
    return ERR_IPC;

  if (model_payload_value(payload, "PPT", '|', raw, sizeof(raw)) &&
      !model_parse_pair(raw, &model->aod_live.has_ppt,
                        &model->aod_live.ppt_val_w,
                        &model->aod_live.ppt_lim_w))
    return ERR_IPC;
  if (model_payload_value(payload, "TDC", '|', raw, sizeof(raw)) &&
      !model_parse_pair(raw, &model->aod_live.has_tdc,
                        &model->aod_live.tdc_val_a,
                        &model->aod_live.tdc_lim_a))
    return ERR_IPC;
  if (model_payload_value(payload, "EDC", '|', raw, sizeof(raw)) &&
      !model_parse_pair(raw, &model->aod_live.has_edc,
                        &model->aod_live.edc_val_a,
                        &model->aod_live.edc_lim_a))
    return ERR_IPC;

  if (model_payload_value(payload, "MEM", '|', raw, sizeof(raw))) {
    int values[2] = {0};
    if (!model_parse_int_list(raw, values, 2))
      return ERR_IPC;
    model->aod_live.has_mem = values[0];
    model->aod_live.mem_mhz = values[1];
  }
  *destination = parsed_state;
  return ERR_SUCCESS;
}

int model_lookup(const modelSTATE *model, const char *key, char *out,
                     size_t out_size) {
  if (!model || !key || !out || out_size == 0)
    return 0;
  static const struct {
    const char *key;
    const size_t offset;
  } fields[] = {
      {"DAEMON", offsetof(modelSTATE, daemon)},
      {"DAEMON_STATE", offsetof(modelSTATE, daemon_state)},
      {"IPC", offsetof(modelSTATE, ipc_status)},
      {"EBPF", offsetof(modelSTATE, ebpf)},
      {"SCHED", offsetof(modelSTATE, scheduler)},
      {"VCACHE", offsetof(modelSTATE, vcache)},
      {"BOOST", offsetof(modelSTATE, boost)},
      {"CCD", offsetof(modelSTATE, ccd)},
      {"CCD0", offsetof(modelSTATE, ccd0)},
      {"CCD1", offsetof(modelSTATE, ccd1)},
      {"DRIVER", offsetof(modelSTATE, driver)},
      {"EPP", offsetof(modelSTATE, epp)},
      {"DYNEPP", offsetof(modelSTATE, dynamic_epp)},
      {"GOV", offsetof(modelSTATE, governor)},
      {"SMT", offsetof(modelSTATE, smt)},
      {"PLAT", offsetof(modelSTATE, platform)},
      {"PPT", offsetof(modelSTATE, ppt)},
      {"TDC", offsetof(modelSTATE, tdc)},
      {"EDC", offsetof(modelSTATE, edc)},
      {"MEM", offsetof(modelSTATE, mem)},
      {"CACHE_MASK", offsetof(modelSTATE, cache_mask)},
      {"FREQ_MASK", offsetof(modelSTATE, frequency_mask)},
  };
  for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
    if (strcmp(key, fields[i].key) == 0) {
      const char *value = (const char *)((const unsigned char *)model +
                                        fields[i].offset);
      model_copy(out, out_size, value);
      return 1;
    }
  }
  out[0] = '\0';
  return 0;
}

int model_config_get(modelSTATE *model, const char *key, char *out,
                         size_t out_size) {
  if (!model || !key || !out || out_size == 0)
    return ERR_INVALID_ARGS;
  size_t key_len = strlen(key);
  if (key_len == 0 || key_len > 64)
    return ERR_SYNTAX;
  char command[96];
  int len = printf_sn(command, sizeof(command), "GET_CONFIG %s", key);
  if (len <= 0 || (size_t)len >= sizeof(command))
    return ERR_LONG;
  return model_send(model, command, out, out_size);
}

int model_config_set(modelSTATE *model, const char *key,
                         const char *value) {
  if (!model || !key || !value)
    return ERR_INVALID_ARGS;
  if (!key[0] || strlen(key) > 64 || !value[0] || strlen(value) > 128)
    return ERR_SYNTAX;
  char command[256];
  int len =
      printf_sn(command, sizeof(command), "SET_CONFIG %s %s", key, value);
  if (len <= 0 || (size_t)len >= sizeof(command))
    return ERR_LONG;
  char response[64] = {0};
  return model_send(model, command, response, sizeof(response));
}

int model_refresh(modelSTATE *model) {
  if (!model)
    return ERR_INVALID_ARGS;
  char response[MODEL_RESPONSE] = {0};
  int rc = model_send(model, "STATUS", response, sizeof(response));
  if (rc != ERR_SUCCESS) {
    model_reset_offline(model);
    model->last_error = rc;
    return rc;
  }
  rc = model_parse_status(model, response);
  if (rc != ERR_SUCCESS) {
    model_reset_offline(model);
    model->last_error = rc;
    return rc;
  }

  model->cache_mask[0] = '\0';
  model->frequency_mask[0] = '\0';
  model->ccd1_start = 0;
  model->total_cores = 0;
  memset(&model->aod_info, 0, sizeof(model->aod_info));
  memset(&model->aod_live, 0, sizeof(model->aod_live));

  response[0] = '\0';
  if (model_send(model, "GET_TOPOLOGY", response, sizeof(response)) ==
      ERR_SUCCESS)
    (void)model_parse_topology(model, response);

  response[0] = '\0';
  if (model_send(model, "AOD_INFO", response, sizeof(response)) ==
      ERR_SUCCESS)
    (void)model_parse_aod_info(model, response);

  response[0] = '\0';
  if (model_send(model, "AOD_LIVE", response, sizeof(response)) ==
      ERR_SUCCESS)
    (void)model_parse_aod_live(model, response);

  char config[96] = {0};
  if (model_config_get(model, "ADVANCED_CONFIG_ENABLE", config,
                           sizeof(config)) == ERR_SUCCESS)
    model->advanced_enabled = atoi(config) != 0;
  if (model_config_get(model, "DEV_ENABLE", config, sizeof(config)) ==
      ERR_SUCCESS)
    model->dev_enabled = atoi(config) != 0;
  if (model_config_get(model, "FORCE_UNSUPPORTED_DISPLAY", config,
                           sizeof(config)) == ERR_SUCCESS)
    model->force_unsupported = atoi(config) != 0;
  if (model_config_get(model, "DAEMON_STATE", config, sizeof(config)) ==
      ERR_SUCCESS)
    model_copy(model->daemon_state, sizeof(model->daemon_state), config);
  model->last_error = ERR_SUCCESS;
  return ERR_SUCCESS;
}