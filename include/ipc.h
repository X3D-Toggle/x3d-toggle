/* IPC Interface for the X3D Toggle Project
 *
 * `ipc.h` - Header only
 */

#ifndef IPC_H
#define IPC_H

#include "libc.h" // IWYU pragma: keep
#include "ipc_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef IPC_PATH
#define IPC_PATH "/run/x3d-toggle/x3d-toggle.ipc"
#endif
#define MAX_CONNECTIONS 128
#define IPC_GROUP "x3d-toggle"

enum {
  IPC_REQUEST_DEFAULT = 0,
  IPC_REQUEST_QUIET = 1 << 0,
  IPC_REQUEST_NO_RECOVERY = 1 << 1,
};

int ipc_socket_request(const char *cmd, char *response, size_t resp_len,
                       int timeout_ms, unsigned flags);
int ipc_request(const char *cmd, char *response, size_t resp_len,
                unsigned flags);
int ipc_open_subscription(const char *stream, int timeout_ms);
int ipc_read_frame(int fd, char *frame, size_t frame_len, int timeout_ms);
int ipc_write_frame(int fd, const char *command);
int socket_send(const char *cmd, char *response, size_t resp_len);
int socket_probe(void);
int socket_handshake(void);
int socket_setup(void);
void socket_handle(int server_fd);
void socket_broadcast_status(void);
void socket_close_subscribers(void);
void *socket_worker(void *arg);

void worker_start(void);
void worker_stop(void);

#ifdef __cplusplus
}
#endif

#endif // IPC_H

