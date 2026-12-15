#ifndef SERVER_H
#define SERVER_H

#include "ipc_proto.h"

int server_add_subscriber(int fd);
void server_broadcast_event(const char *payload);
void server_close_subscribers(void);

#endif /* SERVER_H */
