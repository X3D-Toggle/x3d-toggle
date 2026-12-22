#ifndef SERVER_H
#define SERVER_H

#include "ipc_proto.h"

enum {
  SERVER_ADDRESS_MAX = 128,
  SERVER_PATH_MAX = 384,
  SERVER_ORIGIN_LIST_MAX = 768,
  SERVER_TOKEN_MAX = 256,
  SERVER_WORKER_COUNT = 4,
  SERVER_QUEUE_CAPACITY = 16,
  SERVER_CONNECTION_LIMIT = 20,
  SERVER_SSE_LIMIT = 2,
  SERVER_HEADER_LIMIT = 8192,
  SERVER_BODY_LIMIT = 4096,
  SERVER_HANDSHAKE_TIMEOUT_MS = 5000,
  SERVER_HEADER_TIMEOUT_MS = 5000,
  SERVER_BODY_TIMEOUT_MS = 5000,
  SERVER_RESPONSE_TIMEOUT_MS = 5000,
  SERVER_SSE_IDLE_TIMEOUT_MS = 5000,
  SERVER_SSE_DURATION_MS = 30000,
  SERVER_MAX_SSE_EVENTS = 64
};

typedef struct {
  int enabled;
  char address[SERVER_ADDRESS_MAX];
  int port;
  char tls_cert[SERVER_PATH_MAX];
  char tls_key[SERVER_PATH_MAX];
  char token_file[SERVER_PATH_MAX];
  char allowed_origins[SERVER_ORIGIN_LIST_MAX];
} ServerConfig;

int server_start(const ServerConfig *config);
int server_reload(const ServerConfig *config);
void server_stop(void);
int server_config_snapshot(ServerConfig *out);

int server_add_subscriber(int fd);
int server_has_subscribers(void);
void server_broadcast_event(const char *payload);
void server_close_subscribers(void);

#endif /* SERVER_H */
