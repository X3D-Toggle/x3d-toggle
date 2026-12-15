#ifndef COMMON_MODEL_H
#define COMMON_MODEL_H

#include "aod.h"
#include "libc.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MODEL_TEXT 96
#define MODEL_PATH 256
#define MODEL_RESPONSE 8192

typedef int (*modelREQUEST)(void *context, const char *command,
                                char *response, size_t response_size);

typedef struct {
  int connected;
  int last_error;
  int force_unsupported;
  int advanced_enabled;
  int dev_enabled;

  uint64_t capabilities;
  char daemon[96];
  char daemon_state[64];
  char ipc_status[64];
  char ebpf[96];
  char scheduler[96];
  char vcache[64];
  char boost[64];
  char ccd[96];
  char ccd0[64];
  char ccd1[64];
  char driver[64];
  char epp[64];
  char dynamic_epp[64];
  char governor[64];
  char smt[64];
  char platform[96];
  char ppt[96];
  char tdc[96];
  char edc[96];
  char mem[96];

  char cache_mask[MODEL_PATH];
  char frequency_mask[MODEL_PATH];
  int ccd1_start;
  int total_cores;

  int aod_supported;
  AodState aod_info;
  AodLiveStats aod_live;

  modelREQUEST request;
  void *request_context;
} modelSTATE;

void model_init(modelSTATE *model, modelREQUEST request,
                    void *request_context);
int model_send(modelSTATE *model, const char *command, char *response,
                   size_t response_size);
int model_refresh(modelSTATE *model);
int model_parse_status(modelSTATE *model, const char *payload);
int model_parse_topology(modelSTATE *model, const char *payload);
int model_parse_aod_info(modelSTATE *model, const char *payload);
int model_parse_aod_live(modelSTATE *model, const char *payload);
int model_parse_capability_mask(const char *value, uint64_t *out);
int model_lookup(const modelSTATE *model, const char *key, char *out,
                     size_t out_size);
int model_config_get(modelSTATE *model, const char *key, char *out,
                         size_t out_size);
int model_config_set(modelSTATE *model, const char *key,
                         const char *value);

#ifdef __cplusplus
}
#endif

#endif /* COMMON_MODEL_H */