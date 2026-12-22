#include "model.h"

#include "config.h"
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
  model->static_loaded = 0;
  model->policy_dirty = 0;
  model->capabilities = 0;
  model->aod_supported = 0;
  model->irqbalance_active = 0;
  model->ananicy_cpp_active = 0;
  model->gamemode_renice_active = 0;
  model->sched_ext_supported = 0;
  model->sched_ext_active = 0;
  model->sched_ext_partial = 0;
  model->sched_ext_ops[0] = '\0';
  model->cache_mask[0] = '\0';
  model->frequency_mask[0] = '\0';
  model->ccd1_start = 0;
  model->total_cores = 0;
  memset(&model->aod_info, 0, sizeof(model->aod_info));
  memset(&model->aod_live, 0, sizeof(model->aod_live));
  model->policy.valid = 0;
  model->policy.stale = 1;
  model->floor.valid = 0;
  model->floor.stale = 1;
  model->desktop.valid = 0;
  model->desktop.stale = 1;
  model_copy(model->service, sizeof(model->service), "STOPPED");
  model_copy(model->runtime_state, sizeof(model->runtime_state), "UNKNOWN");
  model_copy(model->ipc_status, sizeof(model->ipc_status), "SOCKET OFFLINE");
  model_copy(model->ebpf, sizeof(model->ebpf), "INACTIVE");
  model_copy(model->det_tracked, sizeof(model->det_tracked), "0");
  model_copy(model->detection_engine, sizeof(model->detection_engine),
             "UNKNOWN");
  model_copy(model->detection_reason, sizeof(model->detection_reason), "NONE");
  model->detection_error = 0;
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
  model_copy(model->cpu_load, sizeof(model->cpu_load), "N/A");
  model_copy(model->cpu_clocks, sizeof(model->cpu_clocks), "N/A");
  model_copy(model->cpu_temperature, sizeof(model->cpu_temperature), "N/A");
  model_copy(model->ppt, sizeof(model->ppt), "N/A");
  model_copy(model->tdc, sizeof(model->tdc), "N/A");
  model_copy(model->edc, sizeof(model->edc), "N/A");
  model_copy(model->mem, sizeof(model->mem), "N/A");
  model_copy(model->cpu_throttled, sizeof(model->cpu_throttled), "No");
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
  if (rc == ERR_SUCCESS && spec->privilege != IPC_PRIV_READ)
    model->policy_dirty = 1;
  return rc;
}

int model_parse_status(modelSTATE *model, const char *payload) {
  if (!model || !payload || !payload[0])
    return ERR_INVALID_ARGS;
  modelSTATE *destination = model;
  modelSTATE parsed = *model;
  model = &parsed;

  char found[MODEL_TEXT] = {0};
  if (!model_payload_value(payload, "SERVICE", '|', found, sizeof(found)))
    return ERR_IPC;

  model_copy_payload_field(payload, "SERVICE", '|', model->service,
                           sizeof(model->service), "STOPPED");
  model_copy(model->ipc_status, sizeof(model->ipc_status), "SOCKET ONLINE");
  model_copy_payload_field(payload, "EBPF", '|', model->ebpf,
                           sizeof(model->ebpf), "INACTIVE");
  model_copy_payload_field(payload, "DET_TRACKED", '|', model->det_tracked,
                           sizeof(model->det_tracked), "0");
  model_copy_payload_field(payload, "DET_ENGINE", '|', model->detection_engine,
                           sizeof(model->detection_engine), "UNKNOWN");
  model_copy_payload_field(payload, "DET_REASON", '|', model->detection_reason,
                           sizeof(model->detection_reason), "NONE");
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
  model_copy_payload_field(payload, "CPU_LOAD", '|', model->cpu_load,
                           sizeof(model->cpu_load), "N/A");
  model_copy_payload_field(payload, "CPU_CLOCKS", '|', model->cpu_clocks,
                           sizeof(model->cpu_clocks), "N/A");
  model_copy_payload_field(payload, "CPU_TEMP", '|',
                           model->cpu_temperature,
                           sizeof(model->cpu_temperature), "N/A");
  model_copy_payload_field(payload, "PPT", '|', model->ppt,
                           sizeof(model->ppt), "N/A");
  model_copy_payload_field(payload, "TDC", '|', model->tdc,
                           sizeof(model->tdc), "N/A");
  model_copy_payload_field(payload, "EDC", '|', model->edc,
                           sizeof(model->edc), "N/A");
  model_copy_payload_field(payload, "MEM", '|', model->mem,
                           sizeof(model->mem), "N/A");
  model_copy_payload_field(payload, "CPU_THROTTLED", '|', model->cpu_throttled,
                           sizeof(model->cpu_throttled), "No");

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
  if (model_payload_value(payload, "DET_ERROR", '|', number, sizeof(number))) {
    int detection_error = 0;
    if (!model_parse_integer(number, &detection_error) ||
        detection_error < 0)
      return ERR_IPC;
    model->detection_error = detection_error;
  } else {
    model->detection_error = 0;
  }
  model->irqbalance_active = 0;
  if (model_payload_value(payload, "IRQBALANCE_ACTIVE", '|', number,
                          sizeof(number))) {
    int flag = 0;
    if (model_parse_integer(number, &flag))
      model->irqbalance_active = flag != 0;
  }
  model->ananicy_cpp_active = 0;
  if (model_payload_value(payload, "ANANICY_CPP_ACTIVE", '|', number,
                          sizeof(number))) {
    int flag = 0;
    if (model_parse_integer(number, &flag))
      model->ananicy_cpp_active = flag != 0;
  }
  model->gamemode_renice_active = 0;
  if (model_payload_value(payload, "GAMEMODE_RENICE_ACTIVE", '|', number,
                          sizeof(number))) {
    int flag = 0;
    if (model_parse_integer(number, &flag))
      model->gamemode_renice_active = flag != 0;
  }
  model->sched_ext_supported = 0;
  if (model_payload_value(payload, "SCHED_EXT_SUPPORTED", '|', number,
                          sizeof(number))) {
    int flag = 0;
    if (model_parse_integer(number, &flag))
      model->sched_ext_supported = flag != 0;
  }
  model->sched_ext_active = 0;
  if (model_payload_value(payload, "SCHED_EXT_ACTIVE", '|', number,
                          sizeof(number))) {
    int flag = 0;
    if (model_parse_integer(number, &flag))
      model->sched_ext_active = flag != 0;
  }
  model->sched_ext_partial = 0;
  if (model_payload_value(payload, "SCHED_EXT_PARTIAL", '|', number,
                          sizeof(number))) {
    int flag = 0;
    if (model_parse_integer(number, &flag))
      model->sched_ext_partial = flag != 0;
  }
  model_copy_payload_field(payload, "SCHED_EXT_OPS", '|', model->sched_ext_ops,
                           sizeof(model->sched_ext_ops), "");
  if (!model->sched_ext_active)
    model->sched_ext_ops[0] = '\0';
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
  if (model_payload_value(payload, "THROTTLED", '|', raw, sizeof(raw))) {
    int thr = 0;
    if (!model_parse_int_list(raw, &thr, 1))
      return ERR_IPC;
    model->aod_live.cpu_throttled = thr != 0;
  }
  *destination = parsed_state;
  return ERR_SUCCESS;
}

int model_parse_live_snapshot(modelSTATE *model, const char *payload) {
  if (!model || !payload || !payload[0])
    return ERR_INVALID_ARGS;
  modelSTATE parsed_state = *model;
  int rc = model_parse_status(&parsed_state, payload);
  if (rc != ERR_SUCCESS)
    return rc;

  char raw[160] = {0};
  if (model_payload_value(payload, "AOD_WMI", '|', raw, sizeof(raw))) {
    AodLiveStats live = {0};
    if (!model_parse_integer(raw, &live.wmi_online))
      return ERR_IPC;
    if (model_payload_value(payload, "AOD_PPT", '|', raw, sizeof(raw)) &&
        !model_parse_pair(raw, &live.has_ppt, &live.ppt_val_w, &live.ppt_lim_w))
      return ERR_IPC;
    if (model_payload_value(payload, "AOD_TDC", '|', raw, sizeof(raw)) &&
        !model_parse_pair(raw, &live.has_tdc, &live.tdc_val_a, &live.tdc_lim_a))
      return ERR_IPC;
    if (model_payload_value(payload, "AOD_EDC", '|', raw, sizeof(raw)) &&
        !model_parse_pair(raw, &live.has_edc, &live.edc_val_a, &live.edc_lim_a))
      return ERR_IPC;
    if (model_payload_value(payload, "AOD_MEM", '|', raw, sizeof(raw))) {
      int values[2] = {0};
      if (!model_parse_int_list(raw, values, 2))
        return ERR_IPC;
      live.has_mem = values[0];
      live.mem_mhz = values[1];
    }
    if (model_payload_value(payload, "AOD_THROTTLED", '|', raw, sizeof(raw))) {
      int thr = 0;
      if (!model_parse_int_list(raw, &thr, 1))
        return ERR_IPC;
      live.cpu_throttled = thr != 0;
    }
    parsed_state.aod_live = live;
  }

  *model = parsed_state;
  return ERR_SUCCESS;
}

static int model_parse_policy_int(const char *payload, const char *key,
                                  int *out) {
  char value[96] = {0};
  return model_payload_value(payload, key, '|', value, sizeof(value)) &&
         model_parse_integer(value, out);
}

static int model_parse_policy_long_long(const char *payload, const char *key,
                                        long long *out) {
  if (!out)
    return 0;
  char value[96] = {0};
  if (!model_payload_value(payload, key, '|', value, sizeof(value)))
    return 0;
  char *end = NULL;
  errno = 0;
  long parsed = strtol(value, &end, 10);
  if (end == value || *end != '\0' || errno == ERANGE)
    return 0;
  *out = (long long)parsed;
  return 1;
}

static int model_parse_policy_unsigned_long_long(
    const char *payload, const char *key, unsigned long long *out) {
  if (!out)
    return 0;
  char value[96] = {0};
  if (!model_payload_value(payload, key, '|', value, sizeof(value)))
    return 0;
  char *end = NULL;
  errno = 0;
  unsigned long long parsed = strtoull(value, &end, 10);
  if (end == value || *end != '\0' || errno == ERANGE)
    return 0;
  *out = parsed;
  return 1;
}

static int model_policy_enum(const char *value,
                             const char *const *allowed,
                             size_t allowed_count) {
  if (!value || !allowed)
    return 0;
  for (size_t index = 0; index < allowed_count; index++)
    if (strcmp(value, allowed[index]) == 0)
      return 1;
  return 0;
}

static int model_policy_number(const char *value, long minimum,
                               long maximum) {
  char *end = NULL;
  errno = 0;
  long parsed = value ? strtol(value, &end, 10) : 0;
  return value && end != value && !*end && errno != ERANGE &&
         parsed >= minimum && parsed <= maximum;
}

static int model_policy_optional_number(const char *value, long minimum,
                                        long maximum) {
  return (value && strcmp(value, "N/A") == 0) ||
         model_policy_number(value, minimum, maximum);
}

int model_parse_policy(modelSTATE *model, const char *payload) {
  if (!model || !payload || !payload[0]) {
    if (model) {
      model->policy.valid = 0;
      model->policy.stale = 1;
      model->policy.last_error = ERR_INVALID_ARGS;
    }
    return ERR_INVALID_ARGS;
  }

  policySTATE parsed = {0};
  char raw[MODEL_TEXT] = {0};
  if (!model_parse_policy_int(payload, "HYST_START_STOP",
                              &parsed.hyst_start_stop) ||
      !model_payload_value(payload, "HYST_BEARING", '|', raw,
                           sizeof(raw)) ||
      !model_parse_double_exact(raw, &parsed.hyst_bearing) ||
      !model_parse_policy_int(payload, "HYST_UP_THRESH",
                              &parsed.hyst_up_threshold) ||
      !model_parse_policy_int(payload, "HYST_DOWN_THRESH",
                              &parsed.hyst_down_threshold) ||
      !model_parse_policy_int(payload, "HYST_COOLDOWN_S",
                              &parsed.hyst_cooldown_s) ||
      !model_parse_policy_int(payload, "HYST_SAMPLE_MS",
                              &parsed.hyst_sample_ms) ||
      !model_payload_value(payload, "LOAD_ESTIMATE", '|', raw,
                           sizeof(raw)) ||
      !model_parse_double_exact(raw, &parsed.load_estimate) ||
      !model_payload_value(payload, "NET_PRESET", '|',
                           parsed.net_preset, sizeof(parsed.net_preset)) ||
      !model_payload_value(payload, "NET_QDISC", '|', parsed.net_qdisc,
                           sizeof(parsed.net_qdisc)) ||
      !model_payload_value(payload, "NET_CONGESTION", '|',
                           parsed.net_congestion,
                           sizeof(parsed.net_congestion)) ||
      !model_payload_value(payload, "NET_FASTOPEN", '|',
                           parsed.net_fastopen,
                           sizeof(parsed.net_fastopen)) ||
      !model_payload_value(payload, "NET_SLOW_START_IDLE", '|',
                           parsed.net_slow_start_idle,
                           sizeof(parsed.net_slow_start_idle)) ||
      !model_payload_value(payload, "NET_ECN", '|', parsed.net_ecn,
                           sizeof(parsed.net_ecn)) ||
      !model_payload_value(payload, "NET_KEEPALIVE_TIME", '|',
                           parsed.net_keepalive_time,
                           sizeof(parsed.net_keepalive_time)) ||
      !model_payload_value(payload, "NET_KEEPALIVE_INTVL", '|',
                           parsed.net_keepalive_intvl,
                           sizeof(parsed.net_keepalive_intvl)) ||
      !model_payload_value(payload, "NET_KEEPALIVE_PROBES", '|',
                           parsed.net_keepalive_probes,
                           sizeof(parsed.net_keepalive_probes)) ||
      !model_payload_value(payload, "PCIE_ASPM", '|', parsed.pcie_aspm,
                           sizeof(parsed.pcie_aspm)) ||
      !model_parse_policy_int(payload, "DYNAMIC_EPP",
                              &parsed.dynamic_epp) ||
      !model_parse_policy_int(payload, "DMA_LATENCY_GUARD",
                              &parsed.dma_latency_guard) ||
      !model_parse_policy_int(payload, "BOOT_ENABLED",
                              &parsed.boot_enabled) ||
      !model_parse_policy_int(payload, "BOOT_KNOWN",
                              &parsed.boot_known) ||
      !model_parse_policy_int(payload, "LAT_TIMER",
                              &parsed.latency_timer_enabled) ||
      !model_parse_policy_long_long(payload, "LAT_NS",
                                    &parsed.latency_ns) ||
      !model_parse_policy_unsigned_long_long(payload, "LAT_SAMPLES",
                                            &parsed.latency_samples) ||
      !model_parse_policy_int(payload, "LAT_LAST",
                              &parsed.latency_last_result) ||
      !model_parse_policy_int(payload, "ADVANCED_ENABLED",
                              &parsed.advanced_enabled) ||
      !model_parse_policy_int(payload, "DEV_ENABLED",
                              &parsed.dev_enabled) ||
      !model_parse_policy_int(payload, "FORCE_UNSUPPORTED",
                              &parsed.force_unsupported) ||
      !model_payload_value(payload, "RUNTIME_STATE", '|',
                           parsed.runtime_state,
                           sizeof(parsed.runtime_state))) {
    model->policy.valid = 0;
    model->policy.stale = 1;
    model->policy.last_error = ERR_IPC;
    return ERR_IPC;
  }
  if (parsed.hyst_start_stop < 1 || parsed.hyst_start_stop > 30 ||
      parsed.hyst_bearing < 0.0 || parsed.hyst_bearing > 100.0 ||
      parsed.hyst_up_threshold < 0 || parsed.hyst_up_threshold > 100 ||
      parsed.hyst_down_threshold < 0 ||
      parsed.hyst_down_threshold > 100 ||
      parsed.hyst_up_threshold <= parsed.hyst_down_threshold ||
      parsed.hyst_cooldown_s < 0 || parsed.hyst_cooldown_s > 300 ||
      parsed.hyst_sample_ms < 50 || parsed.hyst_sample_ms > 5000 ||
      parsed.load_estimate < 0.0 || parsed.load_estimate > 100.0 ||
      parsed.dynamic_epp < 0 || parsed.dynamic_epp > 1 ||
      parsed.dma_latency_guard < 0 || parsed.dma_latency_guard > 1 ||
      parsed.boot_enabled < 0 || parsed.boot_enabled > 1 ||
      parsed.boot_known < 0 || parsed.boot_known > 1 ||
      parsed.latency_timer_enabled < 0 ||
      parsed.latency_timer_enabled > 1 ||
      parsed.advanced_enabled < 0 || parsed.advanced_enabled > 1 ||
      parsed.dev_enabled < 0 || parsed.dev_enabled > 1 ||
      parsed.force_unsupported < 0 || parsed.force_unsupported > 1) {
    model->policy.valid = 0;
    model->policy.stale = 1;
    model->policy.last_error = ERR_IPC;
    return ERR_IPC;
  }
  static const char *const presets[] = {
      "stock", "balanced", "throughput", "custom"};
  static const char *const qdiscs[] = {
      "fq_codel", "cake", "fq", "pfifo_fast", "N/A"};
  static const char *const congestion[] = {
      "cubic", "bbr", "bbr2", "reno", "vegas", "westwood", "N/A"};
  static const char *const aspm[] = {
      "default", "performance", "powersave", "powersupersave", "N/A"};
  if (!model_policy_enum(parsed.net_preset, presets,
                         sizeof(presets) / sizeof(presets[0])) ||
      !model_policy_enum(parsed.net_qdisc, qdiscs,
                         sizeof(qdiscs) / sizeof(qdiscs[0])) ||
      !model_policy_enum(parsed.net_congestion, congestion,
                         sizeof(congestion) / sizeof(congestion[0])) ||
      !model_policy_enum(parsed.pcie_aspm, aspm,
                         sizeof(aspm) / sizeof(aspm[0])) ||
      !model_policy_optional_number(parsed.net_fastopen, 0, 3) ||
      !model_policy_optional_number(parsed.net_slow_start_idle, 0, 1) ||
      !model_policy_optional_number(parsed.net_ecn, 0, 2) ||
      !model_policy_optional_number(parsed.net_keepalive_time, 1, 86400) ||
      !model_policy_optional_number(parsed.net_keepalive_intvl, 1, 3600) ||
      !model_policy_optional_number(parsed.net_keepalive_probes, 1, 30)) {
    model->policy.valid = 0;
    model->policy.stale = 1;
    model->policy.last_error = ERR_IPC;
    return ERR_IPC;
  }
  parsed.valid = 1;
  parsed.stale = 0;
  parsed.last_error = ERR_SUCCESS;
  model->policy = parsed;
  return ERR_SUCCESS;
}

int model_parse_floor(modelSTATE *model, const char *payload) {
  if (!model || !payload || !payload[0]) {
    if (model) {
      model->floor.valid = 0;
      model->floor.stale = 1;
      model->floor.last_error = ERR_INVALID_ARGS;
    }
    return ERR_INVALID_ARGS;
  }
  floorSTATE parsed = {0};
  const char *cursor = payload;
  if (strcmp(payload, "EMPTY") == 0) {
    parsed.valid = 1;
    parsed.last_error = ERR_SUCCESS;
    model->floor = parsed;
    return ERR_SUCCESS;
  }
  while (*cursor) {
    if (parsed.count >= MODEL_CORE_MAX)
      goto invalid_floor;
    char *end = NULL;
    errno = 0;
    long core = strtol(cursor, &end, 10);
    if (end == cursor || *end != ':' || errno == ERANGE ||
        core < 0 || core >= MODEL_CORE_MAX)
      goto invalid_floor;
    cursor = end + 1;
    long khz = strtol(cursor, &end, 10);
    if (end == cursor || errno == ERANGE || khz <= 0 ||
        khz > 10000000L || (*end != ',' && *end != '\0'))
      goto invalid_floor;
    for (size_t previous = 0; previous < parsed.count; previous++)
      if (parsed.core[previous] == (int)core)
        goto invalid_floor;
    parsed.core[parsed.count] = (int)core;
    parsed.khz[parsed.count] = (int)khz;
    parsed.count++;
    if (*end == '\0')
      break;
    cursor = end + 1;
  }
  if (parsed.count == 0)
    goto invalid_floor;
  parsed.valid = 1;
  parsed.last_error = ERR_SUCCESS;
  model->floor = parsed;
  return ERR_SUCCESS;

invalid_floor:
  model->floor.valid = 0;
  model->floor.stale = 1;
  model->floor.last_error = ERR_IPC;
  return ERR_IPC;
}

int model_parse_desktop(modelSTATE *model, const char *payload) {
  if (!model || !payload || !payload[0]) {
    if (model) {
      model->desktop.valid = 0;
      model->desktop.stale = 1;
      model->desktop.last_error = ERR_INVALID_ARGS;
    }
    return ERR_INVALID_ARGS;
  }
  desktopSTATE parsed = {0};
  if (!model_parse_policy_int(payload, "PINNED", &parsed.pinned) ||
      !model_parse_policy_int(payload, "PLASMOID", &parsed.plasmoid) ||
      !model_parse_policy_int(payload, "SNI", &parsed.sni) ||
      !model_parse_policy_int(payload, "SNI_BADGE", &parsed.sni_badge) ||
      !model_parse_policy_int(payload, "SNI_TOOLTIP", &parsed.sni_tooltip) ||
      parsed.pinned < 0 || parsed.pinned > 1 ||
      parsed.plasmoid < 0 || parsed.plasmoid > 1 ||
      parsed.sni < 0 || parsed.sni > 1 ||
      parsed.sni_badge < 0 || parsed.sni_badge > 1 ||
      parsed.sni_tooltip < 0 || parsed.sni_tooltip > 1) {
    model->desktop.valid = 0;
    model->desktop.stale = 1;
    model->desktop.last_error = ERR_IPC;
    return ERR_IPC;
  }
  char raw[32] = {0};
  if (model_payload_value(payload, "SNI_STYLE", '|', raw, sizeof(raw))) {
    if (!model_parse_integer(raw, &parsed.sni_style) ||
        parsed.sni_style < 0 || parsed.sni_style > 2) {
      model->desktop.valid = 0;
      model->desktop.stale = 1;
      model->desktop.last_error = ERR_IPC;
      return ERR_IPC;
    }
  }
  if (model_payload_value(payload, "SNI_THEME_MODE", '|', raw, sizeof(raw))) {
    if (strcmp(raw, "0") == 0 || strcmp(raw, "system") == 0) {
      parsed.sni_theme_mode = 0;
    } else if (strcmp(raw, "1") == 0 || strcmp(raw, "user") == 0) {
      parsed.sni_theme_mode = 1;
    } else {
      model->desktop.valid = 0;
      model->desktop.stale = 1;
      model->desktop.last_error = ERR_IPC;
      return ERR_IPC;
    }
  }
  parsed.valid = 1;
  parsed.stale = 0;
  parsed.last_error = ERR_SUCCESS;
  model->desktop = parsed;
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
      {"SERVICE", offsetof(modelSTATE, service)},
      {"RUNTIME_STATE", offsetof(modelSTATE, runtime_state)},
      {"IPC", offsetof(modelSTATE, ipc_status)},
      {"EBPF", offsetof(modelSTATE, ebpf)},
      {"DET_TRACKED", offsetof(modelSTATE, det_tracked)},
      {"DET_ENGINE", offsetof(modelSTATE, detection_engine)},
      {"DET_REASON", offsetof(modelSTATE, detection_reason)},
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
      {"CPU_LOAD", offsetof(modelSTATE, cpu_load)},
      {"CPU_CLOCKS", offsetof(modelSTATE, cpu_clocks)},
      {"CPU_TEMP", offsetof(modelSTATE, cpu_temperature)},
      {"PPT", offsetof(modelSTATE, ppt)},
      {"TDC", offsetof(modelSTATE, tdc)},
      {"EDC", offsetof(modelSTATE, edc)},
      {"MEM", offsetof(modelSTATE, mem)},
      {"CPU_THROTTLED", offsetof(modelSTATE, cpu_throttled)},
      {"CACHE_MASK", offsetof(modelSTATE, cache_mask)},
      {"FREQ_MASK", offsetof(modelSTATE, frequency_mask)},
      {"DESKTOP_PINNED", (size_t)-1},
      {"DESKTOP_PLASMOID", (size_t)-1},
      {"DESKTOP_SNI", (size_t)-1},
      {"DESKTOP_SNI_STYLE", (size_t)-1},
      {"DESKTOP_SNI_THEME_MODE", (size_t)-1},
      {"DESKTOP_SNI_BADGE", (size_t)-1},
      {"DESKTOP_SNI_TOOLTIP", (size_t)-1},
  };
  for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
    if (strcmp(key, fields[i].key) == 0) {
      if (fields[i].offset == (size_t)-1) {
        if (!model->desktop.valid)
          return 0;
        int value = 0;
        if (strcmp(key, "DESKTOP_PINNED") == 0)
          value = model->desktop.pinned;
        else if (strcmp(key, "DESKTOP_PLASMOID") == 0)
          value = model->desktop.plasmoid;
        else if (strcmp(key, "DESKTOP_SNI") == 0)
          value = model->desktop.sni;
        else if (strcmp(key, "DESKTOP_SNI_STYLE") == 0)
          value = model->desktop.sni_style;
        else if (strcmp(key, "DESKTOP_SNI_THEME_MODE") == 0)
          value = model->desktop.sni_theme_mode;
        else if (strcmp(key, "DESKTOP_SNI_BADGE") == 0)
          value = model->desktop.sni_badge;
        else
          value = model->desktop.sni_tooltip;
        int length = printf_sn(out, out_size, "%d", value);
        return length > 0 && (size_t)length < out_size;
      }
      const char *value = (const char *)((const unsigned char *)model +
                                        fields[i].offset);
      model_copy(out, out_size, value);
      return 1;
    }
  }
  out[0] = '\0';
  return 0;
}

static int model_policy_copy_int(char *out, size_t out_size, int value) {
  int length = printf_sn(out, out_size, "%d", value);
  return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
}

int model_policy_get(const modelSTATE *model, const char *key, char *out,
                     size_t out_size) {
  if (!model || !key || !out || out_size == 0)
    return ERR_INVALID_ARGS;
  const policySTATE *policy = &model->policy;
  if (!policy->valid)
    return policy->stale ? ERR_OFFLINE : ERR_UNSUPPORTED;
  if (strcmp(key, "HYST_START_STOP") == 0)
    return model_policy_copy_int(out, out_size, policy->hyst_start_stop);
  if (strcmp(key, "HYST_BEARING") == 0) {
    int length = printf_sn(out, out_size, "%.2f", policy->hyst_bearing);
    return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
  }
  if (strcmp(key, "HYST_UP_THRESH") == 0)
    return model_policy_copy_int(out, out_size,
                                 policy->hyst_up_threshold);
  if (strcmp(key, "HYST_DOWN_THRESH") == 0)
    return model_policy_copy_int(out, out_size,
                                 policy->hyst_down_threshold);
  if (strcmp(key, "HYST_COOLDOWN_S") == 0)
    return model_policy_copy_int(out, out_size,
                                 policy->hyst_cooldown_s);
  if (strcmp(key, "HYST_SAMPLE_MS") == 0)
    return model_policy_copy_int(out, out_size, policy->hyst_sample_ms);
  if (strcmp(key, "NET_PRESET") == 0)
    model_copy(out, out_size, policy->net_preset);
  else if (strcmp(key, "NET_QDISC") == 0)
    model_copy(out, out_size, policy->net_qdisc);
  else if (strcmp(key, "NET_CONGESTION") == 0)
    model_copy(out, out_size, policy->net_congestion);
  else if (strcmp(key, "NET_FASTOPEN") == 0)
    model_copy(out, out_size, policy->net_fastopen);
  else if (strcmp(key, "NET_SLOW_START_IDLE") == 0)
    model_copy(out, out_size, policy->net_slow_start_idle);
  else if (strcmp(key, "NET_TCP_ECN") == 0)
    model_copy(out, out_size, policy->net_ecn);
  else if (strcmp(key, "NET_KEEPALIVE_TIME") == 0)
    model_copy(out, out_size, policy->net_keepalive_time);
  else if (strcmp(key, "NET_KEEPALIVE_INTVL") == 0)
    model_copy(out, out_size, policy->net_keepalive_intvl);
  else if (strcmp(key, "NET_KEEPALIVE_PROBES") == 0)
    model_copy(out, out_size, policy->net_keepalive_probes);
  else if (strcmp(key, "PCIE_ASPM") == 0)
    model_copy(out, out_size, policy->pcie_aspm);
  else if (strcmp(key, "DYNAMIC_EPP") == 0)
    return model_policy_copy_int(out, out_size, policy->dynamic_epp);
  else if (strcmp(key, "DMA_LATENCY_GUARD") == 0)
    return model_policy_copy_int(out, out_size,
                                 policy->dma_latency_guard);
  else if (strcmp(key, "UNIT_BOOT_ENABLED") == 0)
    return policy->boot_known
               ? model_policy_copy_int(out, out_size, policy->boot_enabled)
               : ERR_UNSUPPORTED;
  else if (strcmp(key, "LATENCY_TIMER") == 0)
    return model_policy_copy_int(out, out_size,
                                 policy->latency_timer_enabled);
  else if (strcmp(key, "ADVANCED_CONFIG_ENABLE") == 0)
    return model_policy_copy_int(out, out_size, policy->advanced_enabled);
  else if (strcmp(key, "DEV_ENABLE") == 0)
    return model_policy_copy_int(out, out_size, policy->dev_enabled);
  else if (strcmp(key, "FORCE_UNSUPPORTED_DISPLAY") == 0)
    return model_policy_copy_int(out, out_size, policy->force_unsupported);
  else if (strcmp(key, "RUNTIME_STATE") == 0)
    model_copy(out, out_size, policy->runtime_state);
  else
    return ERR_SYNTAX;
  return ERR_SUCCESS;
}

int model_config_get(modelSTATE *model, const char *key, char *out,
                         size_t out_size) {
  if (!model || !key || !out || out_size == 0)
    return ERR_INVALID_ARGS;
  int policy_result = model_policy_get(model, key, out, out_size);
  if (policy_result == ERR_SUCCESS)
    return ERR_SUCCESS;
  if (policy_result == ERR_UNSUPPORTED || policy_result == ERR_OFFLINE)
    return policy_result;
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
  int rc = model_send(model, command, response, sizeof(response));
  if (rc == ERR_SUCCESS)
    model_invalidate_cache(model);
  return rc;
}

void model_invalidate_cache(modelSTATE *model) {
  if (model)
    model->policy_dirty = 1;
}

static void model_refresh_policy(modelSTATE *model, char *response,
                                 size_t response_size) {
  response[0] = '\0';
  int policy_rc = model_send(model, "POLICY_STATUS", response, response_size);
  if (policy_rc == ERR_SUCCESS)
    policy_rc = model_parse_policy(model, response);
  if (policy_rc != ERR_SUCCESS) {
    model->policy.valid = 0;
    model->policy.stale = 1;
    model->policy.last_error = policy_rc;
  } else {
    model->advanced_enabled = model->policy.advanced_enabled != 0;
    model->dev_enabled = model->policy.dev_enabled != 0;
    model->force_unsupported = model->policy.force_unsupported != 0;
    model_copy(model->runtime_state, sizeof(model->runtime_state),
               model->policy.runtime_state);
  }
}

static void model_refresh_floor(modelSTATE *model, char *response,
                                size_t response_size) {
  response[0] = '\0';
  int floor_rc =
      model_send(model, "FLOOR_FREQ_STATUS", response, response_size);
  if (floor_rc == ERR_SUCCESS)
    floor_rc = model_parse_floor(model, response);
  if (floor_rc != ERR_SUCCESS && floor_rc != ERR_UNSUPPORTED) {
    model->floor.valid = 0;
    model->floor.stale = 1;
    model->floor.last_error = floor_rc;
  }
}

static void model_refresh_desktop(modelSTATE *model, char *response,
                                  size_t response_size) {
  response[0] = '\0';
  int desktop_rc = model_send(model, "DESKTOP_STATUS", response, response_size);
  if (desktop_rc == ERR_SUCCESS)
    desktop_rc = model_parse_desktop(model, response);
  if (desktop_rc != ERR_SUCCESS) {
    model->desktop.valid = 0;
    model->desktop.stale = 1;
    model->desktop.last_error = desktop_rc;
  }
}

int model_refresh_tiered(modelSTATE *model, unsigned flags) {
  if (!model)
    return ERR_INVALID_ARGS;
  if (flags == 0)
    flags = MODEL_REFRESH_LIVE;
  if (!model->connected || !model->static_loaded || model->policy_dirty)
    flags |= MODEL_REFRESH_FULL;

  char response[MODEL_RESPONSE] = {0};
  if (flags & MODEL_REFRESH_LIVE) {
    int rc = model_send(model, "LIVE_SNAPSHOT", response, sizeof(response));
    if (rc == ERR_SUCCESS) {
      rc = model_parse_live_snapshot(model, response);
      if (rc != ERR_SUCCESS) {
        model_reset_offline(model);
        model->last_error = rc;
        return rc;
      }
    } else if (rc == ERR_SYNTAX || rc == ERR_UNSUPPORTED ||
               rc == ERR_IPC_VERSION) {
      response[0] = '\0';
      rc = model_send(model, "STATUS", response, sizeof(response));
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
      memset(&model->aod_live, 0, sizeof(model->aod_live));
      response[0] = '\0';
      if (model_send(model, "AOD_LIVE", response, sizeof(response)) ==
          ERR_SUCCESS)
        (void)model_parse_aod_live(model, response);
    } else {
      model_reset_offline(model);
      model->last_error = rc;
      return rc;
    }
  }

  if (flags & MODEL_REFRESH_STATIC) {
    model->cache_mask[0] = '\0';
    model->frequency_mask[0] = '\0';
    model->ccd1_start = 0;
    model->total_cores = 0;
    memset(&model->aod_info, 0, sizeof(model->aod_info));

    response[0] = '\0';
    if (model_send(model, "GET_TOPOLOGY", response, sizeof(response)) ==
        ERR_SUCCESS)
      (void)model_parse_topology(model, response);

    response[0] = '\0';
    if (model_send(model, "AOD_INFO", response, sizeof(response)) ==
        ERR_SUCCESS)
      (void)model_parse_aod_info(model, response);

    model->static_loaded = 1;
  }

  if (flags & MODEL_REFRESH_POLICY) {
    model_refresh_policy(model, response, sizeof(response));
    model->policy_dirty = 0;
  }
  if (flags & MODEL_REFRESH_FLOOR)
    model_refresh_floor(model, response, sizeof(response));
  if (flags & MODEL_REFRESH_DESKTOP)
    model_refresh_desktop(model, response, sizeof(response));

  model->last_error = ERR_SUCCESS;
  return ERR_SUCCESS;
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

  model_refresh_policy(model, response, sizeof(response));
  model_refresh_floor(model, response, sizeof(response));
  model_refresh_desktop(model, response, sizeof(response));

  model->static_loaded = 1;
  model->policy_dirty = 0;
  model->last_error = ERR_SUCCESS;
  return ERR_SUCCESS;
}

int model_dynamic_epp_visible(const modelSTATE *model) {
  if (!model || !model->connected)
    return 0;
  if (model->force_unsupported)
    return 1;
  if ((model->capabilities & CAP_DYNAMIC_EPP) != 0)
    return 1;
  if (model->dynamic_epp[0] &&
      strcasecmp(model->dynamic_epp, "UNSUPPORTED") != 0 &&
      strcasecmp(model->dynamic_epp, "N/A") != 0)
    return 1;
  return 0;
}

const char *model_dynamic_epp_label(const modelSTATE *model) {
  if (!model || !model->connected)
    return "N/A";
  const char *raw = model->dynamic_epp;
  if (!raw[0] || strcasecmp(raw, "N/A") == 0) {
    if ((model->capabilities & CAP_DYNAMIC_EPP) != 0)
      return model->policy.dynamic_epp ? "ENABLED" : "DISABLED";
    return "UNSUPPORTED";
  }
  if (strcasecmp(raw, "UNSUPPORTED") == 0)
    return "UNSUPPORTED";
  if (strcmp(raw, "1") == 0 || strcasecmp(raw, "ENABLED") == 0 ||
      strcasecmp(raw, "TRUE") == 0 || strcasecmp(raw, "ON") == 0)
    return "ENABLED";
  if (strcmp(raw, "0") == 0 || strcasecmp(raw, "DISABLED") == 0 ||
      strcasecmp(raw, "FALSE") == 0 || strcasecmp(raw, "OFF") == 0)
    return "DISABLED";
  return raw;
}

void model_format_scheduler_mode(const modelSTATE *model, char *out,
                                 size_t out_size) {
  if (!out || out_size == 0)
    return;
  if (!model || !model->connected) {
    model_copy(out, out_size, "INACTIVE");
    return;
  }
  const char *base = model->scheduler[0] ? model->scheduler : "N/A";
  if (!model->sched_ext_active) {
    model_copy(out, out_size, base);
    return;
  }
  const char *ops = model->sched_ext_ops[0] ? model->sched_ext_ops : "active";
  if (strcmp(base, "ACTIVE") == 0) {
    const char *eng = (strcmp(model->detection_engine, "EBPF") == 0 ||
                       strcmp(model->ebpf, "HEALTHY") == 0)
                          ? "eBPF"
                          : "Polling";
    printf_sn(out, out_size, "ACTIVE (%s + scx:%s)", eng, ops);
  } else {
    printf_sn(out, out_size, "%s (scx:%s)", base, ops);
  }
}