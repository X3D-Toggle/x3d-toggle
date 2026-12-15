#ifndef IPC_PROTO_H
#define IPC_PROTO_H

#include "libc.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IPC_PROTOCOL_VERSION 2
#define IPC_FRAME_MAX 2048
#define IPC_RESPONSE_MAX 8192
#define IPC_CONNECT_TIMEOUT_MS 750
#define IPC_IO_TIMEOUT_MS 1500
#define IPC_ACCEPT_TIMEOUT_MS 250
#define IPC_REPLY_TIMEOUT_MS 250
#define IPC_AUTH_TIMEOUT_MS 4000
#define IPC_AUTH_INTERACTIVE_TIMEOUT_MS 60000
#define IPC_SERVICE_TIMEOUT_MS 6000
#define IPC_TOOL_TIMEOUT_MS 60000
#define IPC_SUBSCRIBER_TIMEOUT_MS 12000
#define IPC_DEBUG_TAIL_TIMEOUT_MS 3600000
#define IPC_LINT_TIMEOUT_MS 900000
#define IPC_DIAG_TIMEOUT_MS 300000
#define IPC_MAX_SUBSCRIBERS 8
#define IPC_CHILD_POLL_MS 20
#define IPC_CHILD_REAP_TIMEOUT_MS 500
#define IPC_DRAIN_BUDGET_MS 500

#define IPC_POLKIT_HARDWARE "org.x3d_toggle.command.hardware"
#define IPC_POLKIT_KERNEL "org.x3d_toggle.command.kernel"
#define IPC_POLKIT_IRQ "org.x3d_toggle.command.irq"
#define IPC_POLKIT_AOD "org.x3d_toggle.command.aod"
#define IPC_POLKIT_SERVICE "org.x3d_toggle.command.service"

typedef enum {
  IPC_PRIV_READ = 0,
  IPC_PRIV_SERVICE,
  IPC_PRIV_HARDWARE,
  IPC_PRIV_KERNEL,
  IPC_PRIV_IRQ,
  IPC_PRIV_AOD,
  IPC_PRIV_STREAM
} IpcPrivilege;

typedef struct {
  const char *name;
  size_t prefix_len;
  int takes_argument;
  IpcPrivilege privilege;
  const char *polkit_action;
  int mutates;
  int streams;
  int direct_fallback;
} IpcCommandSpec;

const IpcCommandSpec *ipc_command_spec(const char *request);
int ipc_command_validate(const char *request, const IpcCommandSpec *spec);
int ipc_decode_bool(const char *value, int *out);
const char *ipc_command_polkit_action(const char *request,
                                     const IpcCommandSpec *spec);
int ipc_run_process(const char *path, char *const argv[], int timeout_ms,
                    int quiet);
int ipc_run_process_env(const char *path, char *const argv[],
                        char *const envp[], int timeout_ms, int quiet);
int ipc_run_process_capture(const char *path, char *const argv[],
                            char *const envp[], int timeout_ms,
                            int output_fd);
int ipc_wait_process(pid_t pid, int timeout_ms);
void ipc_process_group_inherit(int enable);
int ipc_polkit_authorize(pid_t peer_pid, uid_t peer_uid,
                         const char *action_id, int allow_interaction);

#ifdef __cplusplus
}
#endif

#endif /* IPC_PROTO_H */
