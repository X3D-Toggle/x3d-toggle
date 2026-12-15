#ifndef NETWORK_H
#define NETWORK_H

#include "libc.h"

#define NETWORK_TRANSACTION_MAX 24
#define NETWORK_VALUE_MAX 128
#define NETWORK_PATH_MAX 128

typedef int (*networkREAD_FN)(void *context, const char *path, char *out,
                              size_t out_size);
typedef int (*networkWRITE_FN)(void *context, const char *path,
                               const char *value);

typedef struct {
  char path[NETWORK_TRANSACTION_MAX][NETWORK_PATH_MAX];
  char previous[NETWORK_TRANSACTION_MAX][NETWORK_VALUE_MAX];
  size_t count;
} networkTRANSACTION;

int network_read(const char *key, char *out, size_t out_size);
int network_apply_setting(const char *key, const char *value,
                          networkTRANSACTION *transaction);
int network_apply_preset(const char *name, networkTRANSACTION *transaction);
int network_apply_keepalive(int enabled, networkTRANSACTION *transaction);
int network_canonical_preset(const char *name, char *out, size_t out_size);
int network_validate_preset(const char *name);
int network_preset_describe(const char *name, char *out, size_t out_size);
int network_rollback(networkTRANSACTION *transaction);
void network_transaction_clear(networkTRANSACTION *transaction);
void network_io_override(networkREAD_FN read_fn, networkWRITE_FN write_fn,
                         void *context);
void network_io_reset(void);
int network_is_key(const char *key);
const char *network_config_key(const char *key);
const char *network_key_for_config(const char *key);

#endif /* NETWORK_H */