#include "network.h"

#include "error.h"
#include "sysfs.h"
#include "xui.h"

#define NETWORK_ENTRY_UNSET -1

typedef struct {
  const char *key;
  const char *primary;
  const char *secondary;
  int flag_value;
} NetworkKey;

typedef struct {
  const char *key;
  const char *value;
} NetworkValue;

static const NetworkKey k_keys[] = {
    {"net.core.default_qdisc", "/proc/sys/net/core/default_qdisc", NULL, 0},
    {"net.ipv4.tcp_fastopen", "/proc/sys/net/ipv4/tcp_fastopen", NULL, 1},
    {"net.ipv4.conf.all.rp_filter",
     "/proc/sys/net/ipv4/conf/all/rp_filter",
     "/proc/sys/net/ipv4/conf/default/rp_filter", 1},
    {"net.ipv4.conf.all.accept_source_route",
     "/proc/sys/net/ipv4/conf/all/accept_source_route",
     "/proc/sys/net/ipv4/conf/default/accept_source_route", 1},
    {"net.ipv4.tcp_congestion_control",
     "/proc/sys/net/ipv4/tcp_congestion_control", NULL, 0},
    {"net.ipv4.tcp_available_congestion_control",
     "/proc/sys/net/ipv4/tcp_available_congestion_control", NULL, 0},
    {"net.core.rmem_max", "/proc/sys/net/core/rmem_max", NULL, 1},
    {"net.core.wmem_max", "/proc/sys/net/core/wmem_max", NULL, 1},
    {"net.ipv4.tcp_rmem", "/proc/sys/net/ipv4/tcp_rmem", NULL, 0},
    {"net.ipv4.tcp_wmem", "/proc/sys/net/ipv4/tcp_wmem", NULL, 0},
    {"net.core.netdev_max_backlog", "/proc/sys/net/core/netdev_max_backlog",
     NULL, 1},
    {"net.ipv4.tcp_max_syn_backlog",
     "/proc/sys/net/ipv4/tcp_max_syn_backlog", NULL, 1},
    {"net.ipv4.tcp_slow_start_after_idle",
     "/proc/sys/net/ipv4/tcp_slow_start_after_idle", NULL, 1},
    {"net.ipv4.tcp_ecn", "/proc/sys/net/ipv4/tcp_ecn", NULL, 1},
    {"net.ipv4.tcp_keepalive_time",
     "/proc/sys/net/ipv4/tcp_keepalive_time", NULL, 1},
    {"net.ipv4.tcp_keepalive_intvl",
     "/proc/sys/net/ipv4/tcp_keepalive_intvl", NULL, 1},
    {"net.ipv4.tcp_keepalive_probes",
     "/proc/sys/net/ipv4/tcp_keepalive_probes", NULL, 1},
};

static const NetworkValue k_stock[] = {
    {"net.ipv4.tcp_congestion_control", "cubic"},
    {"net.core.rmem_max", "212992"},
    {"net.core.wmem_max", "212992"},
    {"net.ipv4.tcp_rmem", "4096 131072 6291456"},
    {"net.ipv4.tcp_wmem", "4096 16384 4194304"},
    {"net.core.netdev_max_backlog", "1000"},
    {"net.ipv4.tcp_max_syn_backlog", "2048"},
    {"net.ipv4.tcp_slow_start_after_idle", "1"},
    {"net.ipv4.tcp_ecn", "2"},
    {"net.ipv4.tcp_keepalive_time", "7200"},
    {"net.ipv4.tcp_keepalive_intvl", "75"},
    {"net.ipv4.tcp_keepalive_probes", "9"},
};

static const NetworkValue k_balanced[] = {
    {"net.ipv4.tcp_congestion_control", "cubic"},
    {"net.core.rmem_max", "16777216"},
    {"net.core.wmem_max", "16777216"},
    {"net.ipv4.tcp_rmem", "4096 1048576 16777216"},
    {"net.ipv4.tcp_wmem", "4096 1048576 16777216"},
    {"net.core.netdev_max_backlog", "4096"},
    {"net.ipv4.tcp_max_syn_backlog", "8192"},
    {"net.ipv4.tcp_slow_start_after_idle", "0"},
    {"net.ipv4.tcp_ecn", "2"},
    {"net.ipv4.tcp_keepalive_time", "600"},
    {"net.ipv4.tcp_keepalive_intvl", "30"},
    {"net.ipv4.tcp_keepalive_probes", "6"},
};

static const NetworkValue k_throughput[] = {
    {"net.ipv4.tcp_congestion_control", "cubic"},
    {"net.core.rmem_max", "33554432"},
    {"net.core.wmem_max", "33554432"},
    {"net.ipv4.tcp_rmem", "4096 2097152 33554432"},
    {"net.ipv4.tcp_wmem", "4096 2097152 33554432"},
    {"net.core.netdev_max_backlog", "8192"},
    {"net.ipv4.tcp_max_syn_backlog", "16384"},
    {"net.ipv4.tcp_slow_start_after_idle", "0"},
    {"net.ipv4.tcp_ecn", "2"},
    {"net.ipv4.tcp_keepalive_time", "300"},
    {"net.ipv4.tcp_keepalive_intvl", "30"},
    {"net.ipv4.tcp_keepalive_probes", "5"},
};

static networkREAD_FN g_read = NULL;
static networkWRITE_FN g_write = NULL;
static void *g_io_context = NULL;

static int production_read(void *context, const char *path, char *out,
                           size_t out_size) {
  (void)context;
  return sysctl_read(path, out, out_size) == 0 ? ERR_SUCCESS : ERR_IO;
}

static int production_write(void *context, const char *path,
                            const char *value) {
  (void)context;
  return sysctl_write(path, value) == 0 ? ERR_SUCCESS : ERR_IO;
}

static networkREAD_FN read_callback(void) {
  return g_read ? g_read : production_read;
}

static networkWRITE_FN write_callback(void) {
  return g_write ? g_write : production_write;
}

static const NetworkKey *find_key(const char *key) {
  if (!key)
    return NULL;
  for (size_t index = 0; index < sizeof(k_keys) / sizeof(k_keys[0]); index++)
    if (strcmp(k_keys[index].key, key) == 0)
      return &k_keys[index];
  return NULL;
}

static int valid_integer(const char *value, long minimum, long maximum) {
  if (!value || !value[0])
    return 0;
  char *end = NULL;
  errno = 0;
  long parsed = strtol(value, &end, 10);
  return end != value && *end == '\0' && errno != ERANGE &&
         parsed >= minimum && parsed <= maximum;
}

static int valid_space_integer_list(const char *value) {
  if (!value)
    return 0;
  int values = 0;
  const char *cursor = value;
  while (*cursor) {
    while (*cursor == ' ')
      cursor++;
    const char *start = cursor;
    while (*cursor >= '0' && *cursor <= '9')
      cursor++;
    if (start == cursor || !(*cursor == '\0' || *cursor == ' '))
      return 0;
    values++;
    if (*cursor == '\0')
      break;
  }
  return values == 3;
}

static int valid_setting_value(const NetworkKey *entry, const char *value) {
  if (!entry || !value || !value[0] || strlen(value) >= NETWORK_VALUE_MAX)
    return 0;
  if (!entry->flag_value) {
    if (strcmp(entry->key, "net.core.default_qdisc") == 0)
      return strcmp(value, "fq_codel") == 0 || strcmp(value, "cake") == 0 ||
             strcmp(value, "fq") == 0 || strcmp(value, "pfifo_fast") == 0;
    if (strcmp(entry->key, "net.ipv4.tcp_congestion_control") == 0) {
      char available[NETWORK_VALUE_MAX];
      if (network_read("net.ipv4.tcp_available_congestion_control",
                       available, sizeof(available)) != ERR_SUCCESS)
        return 0;
      const char *cursor = available;
      size_t length = strlen(value);
      while (*cursor) {
        while (*cursor == ' ')
          cursor++;
        const char *end = cursor;
        while (*end && *end != ' ')
          end++;
        if ((size_t)(end - cursor) == length &&
            strncmp(cursor, value, length) == 0)
          return 1;
        cursor = end;
      }
      return 0;
    }
    if (strcmp(entry->key, "net.ipv4.tcp_rmem") == 0 ||
        strcmp(entry->key, "net.ipv4.tcp_wmem") == 0)
      return valid_space_integer_list(value);
    return 0;
  }
  if (strcmp(entry->key, "net.ipv4.tcp_fastopen") == 0)
    return valid_integer(value, 0, 3);
  if (strstr(entry->key, "rp_filter"))
    return valid_integer(value, 0, 2);
  if (strcmp(entry->key, "net.ipv4.conf.all.accept_source_route") == 0 ||
      strcmp(entry->key, "net.ipv4.tcp_slow_start_after_idle") == 0)
    return valid_integer(value, 0, 1);
  if (strcmp(entry->key, "net.ipv4.tcp_ecn") == 0)
    return valid_integer(value, 0, 2);
  return valid_integer(value, 0, 2147483647L);
}

static int transaction_append(networkTRANSACTION *transaction,
                              const char *path, const char *previous) {
  if (!transaction)
    return ERR_SUCCESS;
  if (transaction->count >= NETWORK_TRANSACTION_MAX)
    return ERR_LONG;
  size_t index = transaction->count++;
  printf_sn(transaction->path[index], sizeof(transaction->path[index]), "%s",
            path);
  printf_sn(transaction->previous[index],
            sizeof(transaction->previous[index]), "%s", previous);
  return ERR_SUCCESS;
}

static int network_values_equal(const char *path, const char *expected,
                                const char *actual);

static int rollback_internal(networkTRANSACTION *transaction) {
  int result = ERR_SUCCESS;
  if (!transaction)
    return result;
  networkWRITE_FN write_fn = write_callback();
  networkREAD_FN read_fn = read_callback();
  for (size_t index = transaction->count; index-- > 0;) {
    char verified[NETWORK_VALUE_MAX] = {0};
    if (write_fn(g_io_context, transaction->path[index],
                 transaction->previous[index]) != ERR_SUCCESS ||
        read_fn(g_io_context, transaction->path[index], verified,
                sizeof(verified)) != ERR_SUCCESS ||
        !network_values_equal(transaction->path[index],
                              transaction->previous[index], verified))
      result = ERR_UNCERTAIN;
  }
  if (result == ERR_SUCCESS)
    network_transaction_clear(transaction);
  return result;
}

static int numeric_words_equal(const char *left, const char *right) {
  for (int index = 0; index < 3; index++) {
    while (*left == ' ' || *left == '\t')
      left++;
    while (*right == ' ' || *right == '\t')
      right++;
    char *left_end = NULL;
    char *right_end = NULL;
    errno = 0;
    long left_value = strtol(left, &left_end, 10);
    if (errno == ERANGE || left_end == left)
      return 0;
    errno = 0;
    long right_value = strtol(right, &right_end, 10);
    if (errno == ERANGE || right_end == right || left_value != right_value)
      return 0;
    left = left_end;
    right = right_end;
  }
  while (*left == ' ' || *left == '\t')
    left++;
  while (*right == ' ' || *right == '\t')
    right++;
  return *left == '\0' && *right == '\0';
}

static int network_values_equal(const char *path, const char *expected,
                                const char *actual) {
  if (strstr(path, "/tcp_rmem") || strstr(path, "/tcp_wmem"))
    return numeric_words_equal(expected, actual);
  return strcmp(expected, actual) == 0;
}

static int apply_path(networkTRANSACTION *transaction, const char *path,
                      const char *value) {
  networkREAD_FN read_fn = read_callback();
  networkWRITE_FN write_fn = write_callback();
  char previous[NETWORK_VALUE_MAX] = {0};
  int read_result = read_fn(g_io_context, path, previous, sizeof(previous));
  if (read_result != ERR_SUCCESS) {
    if (errno == ENOENT || errno == EACCES)
      return errno == EACCES ? ERR_PERMISSION : ERR_UNSUPPORTED;
    return ERR_IO;
  }
  if (transaction_append(transaction, path, previous) != ERR_SUCCESS)
    return ERR_LONG;
  if (write_fn(g_io_context, path, value) != ERR_SUCCESS) {
    int rollback = rollback_internal(transaction);
    return rollback == ERR_SUCCESS ? ERR_IO : ERR_UNCERTAIN;
  }
  char verified[NETWORK_VALUE_MAX] = {0};
  if (read_fn(g_io_context, path, verified, sizeof(verified)) != ERR_SUCCESS ||
      !network_values_equal(path, value, verified)) {
    int rollback = rollback_internal(transaction);
    return rollback == ERR_SUCCESS ? ERR_IO : ERR_UNCERTAIN;
  }
  return ERR_SUCCESS;
}

int network_read(const char *key, char *out, size_t out_size) {
  const NetworkKey *entry = find_key(key);
  if (!entry || !out || out_size < 2)
    return ERR_INVALID_ARGS;
  int result = read_callback()(g_io_context, entry->primary, out, out_size);
  return result == ERR_SUCCESS ? ERR_SUCCESS : ERR_IO;
}

int network_apply_setting(const char *key, const char *value,
                          networkTRANSACTION *transaction) {
  networkTRANSACTION local;
  int owns_transaction = transaction == NULL;
  if (owns_transaction) {
    network_transaction_clear(&local);
    transaction = &local;
  } else {
    network_transaction_clear(transaction);
  }
  const NetworkKey *entry = find_key(key);
  if (!entry || !valid_setting_value(entry, value) ||
      strcmp(key, "net.ipv4.tcp_available_congestion_control") == 0)
    return ERR_SYNTAX;

  int result = apply_path(transaction, entry->primary, value);
  if (result == ERR_SUCCESS && entry->secondary) {
    result = apply_path(transaction, entry->secondary, value);
    if (result != ERR_SUCCESS)
      (void)rollback_internal(transaction);
  }
  if (owns_transaction && result == ERR_SUCCESS)
    network_transaction_clear(transaction);
  return result;
}

static int preset_values(const char *name, const NetworkValue **values,
                         size_t *count) {
  char canonical[32] = {0};
  if (network_canonical_preset(name, canonical, sizeof(canonical)) !=
      ERR_SUCCESS)
    return ERR_SYNTAX;
  if (strcmp(canonical, "stock") == 0) {
    *values = k_stock;
    *count = sizeof(k_stock) / sizeof(k_stock[0]);
  } else if (strcmp(canonical, "balanced") == 0) {
    *values = k_balanced;
    *count = sizeof(k_balanced) / sizeof(k_balanced[0]);
  } else {
    *values = k_throughput;
    *count = sizeof(k_throughput) / sizeof(k_throughput[0]);
  }
  return ERR_SUCCESS;
}

int network_apply_preset(const char *name, networkTRANSACTION *transaction) {
  networkTRANSACTION local;
  int owns_transaction = transaction == NULL;
  if (owns_transaction) {
    network_transaction_clear(&local);
    transaction = &local;
  } else {
    network_transaction_clear(transaction);
  }
  const NetworkValue *values = NULL;
  size_t count = 0;
  int result = preset_values(name, &values, &count);
  if (result != ERR_SUCCESS)
    return result;

  size_t applied = 0;
  for (size_t index = 0; index < count; index++) {
    const NetworkKey *entry = find_key(values[index].key);
    if (!entry)
      return ERR_CONF;
    networkREAD_FN read_fn = read_callback();
    char current[NETWORK_VALUE_MAX] = {0};
    if (read_fn(g_io_context, entry->primary, current, sizeof(current)) !=
        ERR_SUCCESS) {
      if (errno == ENOENT)
        continue;
      if (rollback_internal(transaction) != ERR_SUCCESS)
        return ERR_UNCERTAIN;
      return ERR_IO;
    }
    result = apply_path(transaction, entry->primary, values[index].value);
    if (result != ERR_SUCCESS) {
      if (rollback_internal(transaction) != ERR_SUCCESS)
        return ERR_UNCERTAIN;
      return result == ERR_UNSUPPORTED ? ERR_UNSUPPORTED : result;
    }
    if (entry->secondary) {
      result = apply_path(transaction, entry->secondary, values[index].value);
      if (result != ERR_SUCCESS) {
        if (rollback_internal(transaction) != ERR_SUCCESS)
          return ERR_UNCERTAIN;
        return result;
      }
    }
    applied++;
  }
  if (applied > 0) {
    if (owns_transaction)
      network_transaction_clear(transaction);
    return ERR_SUCCESS;
  }
  return ERR_UNSUPPORTED;
}

int network_apply_keepalive(int enabled, networkTRANSACTION *transaction) {
  if (enabled != 0 && enabled != 1)
    return ERR_INVALID_ARGS;
  networkTRANSACTION local;
  int owns_transaction = transaction == NULL;
  if (owns_transaction) {
    network_transaction_clear(&local);
    transaction = &local;
  } else {
    network_transaction_clear(transaction);
  }
  static const struct {
    const char *key;
    const char *enabled;
    const char *disabled;
  } values[] = {
      {"net.ipv4.tcp_keepalive_time", "300", "7200"},
      {"net.ipv4.tcp_keepalive_intvl", "30", "75"},
      {"net.ipv4.tcp_keepalive_probes", "5", "9"},
  };
  for (size_t index = 0; index < sizeof(values) / sizeof(values[0]); index++) {
    const NetworkKey *entry = find_key(values[index].key);
    if (!entry)
      return ERR_CONF;
    int result = apply_path(transaction, entry->primary,
                            enabled ? values[index].enabled
                                    : values[index].disabled);
    if (result != ERR_SUCCESS) {
      if (rollback_internal(transaction) != ERR_SUCCESS)
        return ERR_UNCERTAIN;
      return result;
    }
  }
  if (owns_transaction)
    network_transaction_clear(transaction);
  return ERR_SUCCESS;
}

int network_canonical_preset(const char *name, char *out, size_t out_size) {
  if (!name || !out || out_size < 2)
    return ERR_INVALID_ARGS;
  const char *canonical = NULL;
  if (strcmp(name, "stock") == 0)
    canonical = "stock";
  else if (strcmp(name, "balanced") == 0 || strcmp(name, "1g") == 0)
    canonical = "balanced";
  else if (strcmp(name, "throughput") == 0 || strcmp(name, "2.5g") == 0)
    canonical = "throughput";
  if (!canonical)
    return ERR_SYNTAX;
  size_t length = strlen(canonical);
  if (length >= out_size)
    return ERR_LONG;
  memcpy(out, canonical, length + 1);
  return ERR_SUCCESS;
}

int network_validate_preset(const char *name) {
  char canonical[32] = {0};
  return network_canonical_preset(name, canonical, sizeof(canonical)) ==
         ERR_SUCCESS;
}

int network_preset_describe(const char *name, char *out, size_t out_size) {
  if (!out || out_size == 0)
    return ERR_INVALID_ARGS;
  char canonical[32] = {0};
  int result = network_canonical_preset(name, canonical, sizeof(canonical));
  if (result != ERR_SUCCESS)
    return result;
  int length =
      printf_sn(out, out_size,
                "network preset %s: congestion, socket buffers, backlog, "
                "slow-start, ECN, keepalive", canonical);
  return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
}

int network_rollback(networkTRANSACTION *transaction) {
  return rollback_internal(transaction);
}

void network_transaction_clear(networkTRANSACTION *transaction) {
  if (transaction)
    memset(transaction, 0, sizeof(*transaction));
}

void network_io_override(networkREAD_FN read_fn, networkWRITE_FN write_fn,
                         void *context) {
  g_read = read_fn;
  g_write = write_fn;
  g_io_context = context;
}

void network_io_reset(void) {
  g_read = NULL;
  g_write = NULL;
  g_io_context = NULL;
}

int network_is_key(const char *key) {
  const NetworkKey *entry = find_key(key);
  return entry &&
         strcmp(key, "net.ipv4.tcp_available_congestion_control") != 0;
}

const char *network_config_key(const char *key) {
  if (strcmp(key ? key : "", "net.core.default_qdisc") == 0)
    return "NET_QDISC";
  if (strcmp(key ? key : "", "net.ipv4.tcp_fastopen") == 0)
    return "NET_FASTOPEN";
  if (strcmp(key ? key : "", "net.ipv4.conf.all.rp_filter") == 0)
    return "NET_RP_FILTER";
  if (strcmp(key ? key : "",
             "net.ipv4.conf.all.accept_source_route") == 0)
    return "NET_SOURCE_ROUTE";
  if (strcmp(key ? key : "", "net.ipv4.tcp_congestion_control") == 0)
    return "NET_TCP_CONGESTION";
  if (strcmp(key ? key : "",
             "net.ipv4.tcp_slow_start_after_idle") == 0)
    return "NET_SLOW_START_IDLE";
  if (strcmp(key ? key : "", "net.ipv4.tcp_ecn") == 0)
    return "NET_TCP_ECN";
  return NULL;
}

const char *network_key_for_config(const char *key) {
  if (strcmp(key ? key : "", "NET_QDISC") == 0)
    return "net.core.default_qdisc";
  if (strcmp(key ? key : "", "NET_FASTOPEN") == 0)
    return "net.ipv4.tcp_fastopen";
  if (strcmp(key ? key : "", "NET_RP_FILTER") == 0)
    return "net.ipv4.conf.all.rp_filter";
  if (strcmp(key ? key : "", "NET_SOURCE_ROUTE") == 0)
    return "net.ipv4.conf.all.accept_source_route";
  if (strcmp(key ? key : "", "NET_TCP_CONGESTION") == 0)
    return "net.ipv4.tcp_congestion_control";
  if (strcmp(key ? key : "", "NET_SLOW_START_IDLE") == 0)
    return "net.ipv4.tcp_slow_start_after_idle";
  if (strcmp(key ? key : "", "NET_TCP_ECN") == 0)
    return "net.ipv4.tcp_ecn";
  return NULL;
}