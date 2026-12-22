/* Bounded, toolkit-neutral IPC client transport. */

#include "ipc.h"
#include "error.h"
#include "xui.h"

static long long ipc_now_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
    return -1;
  return (long long)ts.tv_sec * 1000LL + (long long)ts.tv_nsec / 1000000LL;
}

static int ipc_remaining_ms(long long deadline) {
  long long now = ipc_now_ms();
  if (now < 0 || now >= deadline)
    return 0;
  long long remaining = deadline - now;
  return remaining > INT_MAX ? INT_MAX : (int)remaining;
}

static int ipc_poll_wait(int fd, short events, int timeout_ms) {
  struct pollfd pfd = {.fd = fd, .events = events, .revents = 0};
  int rc = poll(&pfd, 1, timeout_ms);
  if (rc < 0)
    return errno == EINTR ? 0 : -1;
  if (rc == 0)
    return 0;
  if (pfd.revents & events)
    return 1;
  if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))
    return -1;
  return 0;
}

static int ipc_connect_socket(int timeout_ms) {
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0)
    return -1;

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  if (strlen(IPC_PATH) >= sizeof(addr.sun_path)) {
    close(fd);
    errno = EINVAL;
    return -1;
  }
  printf_sn(addr.sun_path, sizeof(addr.sun_path), "%s", IPC_PATH);

  int flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
    close(fd);
    return -1;
  }

  if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0)
    return fd;
  if (errno != EINPROGRESS && errno != EAGAIN) {
    close(fd);
    return -1;
  }
  if (ipc_poll_wait(fd, POLLOUT, timeout_ms) != 1) {
    close(fd);
    errno = ETIMEDOUT;
    return -1;
  }

  int sock_err = 0;
  socklen_t sock_err_len = sizeof(sock_err);
  if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &sock_err, &sock_err_len) != 0 ||
      sock_err != 0) {
    close(fd);
    errno = sock_err ? sock_err : EIO;
    return -1;
  }
  return fd;
}

int ipc_write_frame(int fd, const char *command) {
  if (fd < 0 || !command || !command[0] || strlen(command) >= IPC_FRAME_MAX) {
    errno = EINVAL;
    return ERR_INVALID_ARGS;
  }

  char frame[IPC_FRAME_MAX + 32];
  int frame_len =
      printf_sn(frame, sizeof(frame), "X3D/%d %s\n", IPC_PROTOCOL_VERSION,
                command);
  long long deadline = ipc_now_ms() + IPC_IO_TIMEOUT_MS;
  if (deadline < IPC_IO_TIMEOUT_MS)
    return ERR_IO;
  size_t sent = 0;
  while (sent < (size_t)frame_len) {
    if (ipc_now_ms() >= deadline) {
      errno = ETIMEDOUT;
      return ERR_TIMEOUT;
    }
    ssize_t n = send(fd, frame + sent, (size_t)frame_len - sent, MSG_NOSIGNAL);
    if (n > 0) {
      sent += (size_t)n;
      continue;
    }
    if (n < 0 && errno == EAGAIN) {
      if (ipc_poll_wait(fd, POLLOUT, ipc_remaining_ms(deadline)) == 1)
        continue;
    } else if (n < 0 && errno == EINTR) {
      continue;
    }
    return errno == ETIMEDOUT ? ERR_TIMEOUT : ERR_SOCKET;
  }
  return ERR_SUCCESS;
}

int ipc_read_frame(int fd, char *frame, size_t frame_len, int timeout_ms) {
  if (fd < 0 || !frame || frame_len < 2 || timeout_ms <= 0)
    return ERR_INVALID_ARGS;

  size_t used = 0;
  frame[0] = '\0';
  long long deadline = ipc_now_ms() + timeout_ms;
  if (deadline < timeout_ms)
    return ERR_IO;
  while (used + 1 < frame_len) {
    if (ipc_now_ms() >= deadline) {
      errno = ETIMEDOUT;
      return ERR_IPC;
    }
    size_t avail = frame_len - 1 - used;
    ssize_t peeked = recv(fd, frame + used, avail, MSG_PEEK);
    if (peeked > 0) {
      size_t take = (size_t)peeked;
      int found_nl = 0;
      for (size_t i = 0; i < take; i++) {
        if (frame[used + i] == '\n') {
          take = i + 1;
          found_nl = 1;
          break;
        }
      }
      size_t drained = 0;
      while (drained < take) {
        ssize_t r = read(fd, frame + used + drained, take - drained);
        if (r > 0) {
          drained += (size_t)r;
          continue;
        }
        if (r < 0 && errno == EINTR)
          continue;
        frame[0] = '\0';
        return ERR_SOCKET;
      }
      used += take;
      frame[used] = '\0';
      if (found_nl)
        return ERR_SUCCESS;
      continue;
    }
    if (peeked < 0 && errno == EAGAIN) {
      if (ipc_poll_wait(fd, POLLIN, ipc_remaining_ms(deadline)) == 1)
        continue;
      errno = ETIMEDOUT;
    } else if (peeked < 0 && errno == EINTR) {
      continue;
    }
    if (peeked == 0 && used > 0) {
      frame[used] = '\0';
      return ERR_SUCCESS;
    }
    frame[0] = '\0';
    return errno == ETIMEDOUT ? ERR_TIMEOUT : ERR_SOCKET;
  }
  errno = EINVAL;
  frame[0] = '\0';
  return ERR_IPC;
}

static int ipc_read_reply_once(int fd, char *frame, size_t frame_len,
                               int timeout_ms) {
  if (fd < 0 || !frame || frame_len < 2 || timeout_ms <= 0)
    return ERR_INVALID_ARGS;

  size_t used = 0;
  frame[0] = '\0';
  long long deadline = ipc_now_ms() + timeout_ms;
  if (deadline < timeout_ms)
    return ERR_IO;
  while (used + 1 < frame_len) {
    if (ipc_now_ms() >= deadline) {
      errno = ETIMEDOUT;
      return ERR_IPC;
    }
    ssize_t n = read(fd, frame + used, frame_len - 1 - used);
    if (n > 0) {
      for (ssize_t i = 0; i < n; i++) {
        if (frame[used + (size_t)i] == '\n') {
          used += (size_t)i + 1;
          frame[used] = '\0';
          return ERR_SUCCESS;
        }
      }
      used += (size_t)n;
      frame[used] = '\0';
      continue;
    }
    if (n < 0 && errno == EAGAIN) {
      if (ipc_poll_wait(fd, POLLIN, ipc_remaining_ms(deadline)) == 1)
        continue;
      errno = ETIMEDOUT;
    } else if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n == 0 && used > 0) {
      frame[used] = '\0';
      return ERR_SUCCESS;
    }
    frame[0] = '\0';
    return errno == ETIMEDOUT ? ERR_TIMEOUT : ERR_SOCKET;
  }
  errno = EINVAL;
  frame[0] = '\0';
  return ERR_IPC;
}

static int parse_reply(char *wire, char *response, size_t resp_len) {
  size_t len = strlen(wire);
  while (len > 0 && (wire[len - 1] == '\n' || wire[len - 1] == '\r'))
    wire[--len] = '\0';

  if (strcmp(wire, "OK") == 0) {
    if (response && resp_len > 0)
      printf_sn(response, resp_len, "OK");
    return ERR_SUCCESS;
  }
  if (strncmp(wire, "OK ", 3) == 0) {
    if (response && resp_len > 0) {
      const char *src = wire + 3;
      char *dst = response;
      size_t used = 0;
      while (*src && used + 1 < resp_len) {
        if (*src == '\\' && src[1] != '\0') {
          char next = src[1];
          if (next == 'n') {
            dst[used++] = '\n';
            src += 2;
            continue;
          }
          if (next == 'r') {
            dst[used++] = '\r';
            src += 2;
            continue;
          }
          if (next == '\\') {
            dst[used++] = '\\';
            src += 2;
            continue;
          }
        }
        dst[used++] = *src++;
      }
      dst[used] = '\0';
    }
    return ERR_SUCCESS;
  }
  if (strncmp(wire, "ERR ", 4) == 0) {
    int code = atoi(wire + 4);
    return code < 0 ? code : ERR_IPC;
  }
  if (strcmp(wire, "ERR") == 0)
    return ERR_IPC_VERSION;
  if (strncmp(wire, "ERR_VERSION", 11) == 0)
    return ERR_IPC_VERSION;
  return ERR_IPC_VERSION;
}

int ipc_socket_request(const char *cmd, char *response, size_t resp_len,
                       int timeout_ms, unsigned flags) {
  (void)flags;
  const IpcCommandSpec *spec = ipc_command_spec(cmd);
  if (!spec || ipc_command_validate(cmd, spec) != 0)
    return ERR_SYNTAX;

  int fd = ipc_connect_socket(IPC_CONNECT_TIMEOUT_MS);
  if (fd < 0)
    return errno == EACCES ? ERR_PERMISSION
           : errno == ETIMEDOUT ? ERR_TIMEOUT
                                : ERR_SOCKET;

  int rc = ipc_write_frame(fd, cmd);
  char wire[IPC_RESPONSE_MAX];
  if (rc != ERR_SUCCESS) {
    close(fd);
    return rc;
  }
  rc = ipc_read_reply_once(fd, wire, sizeof(wire), timeout_ms);
  close(fd);
  if (rc != ERR_SUCCESS)
    return ERR_UNCERTAIN;
  return parse_reply(wire, response, resp_len);
}

int ipc_open_subscription(const char *stream, int timeout_ms) {
  char command[64];
  printf_sn(command, sizeof(command), "SUBSCRIBE %s", stream ? stream : "");
  const IpcCommandSpec *spec = ipc_command_spec(command);
  if (!spec || !spec->streams ||
      strcmp(command, "SUBSCRIBE STATUS") != 0)
    return ERR_SYNTAX;

  int fd = ipc_connect_socket(IPC_CONNECT_TIMEOUT_MS);
  if (fd < 0)
    return errno == EACCES ? ERR_PERMISSION
           : errno == ETIMEDOUT ? ERR_TIMEOUT
                                : ERR_SOCKET;
  if (ipc_write_frame(fd, command) != ERR_SUCCESS) {
    close(fd);
    return ERR_SOCKET;
  }

  char wire[128];
  if (ipc_read_frame(fd, wire, sizeof(wire), timeout_ms) != ERR_SUCCESS) {
    close(fd);
    return ERR_UNCERTAIN;
  }
  if (strncmp(wire, "OK SUBSCRIBED\n", 14) != 0) {
    close(fd);
    return ERR_IPC;
  }
  return fd;
}

int socket_handshake(void) {
  char response[64];
  return ipc_socket_request("HELLO 2", response, sizeof(response),
                            IPC_IO_TIMEOUT_MS,
                            IPC_REQUEST_NO_RECOVERY | IPC_REQUEST_QUIET);
}

int socket_send(const char *cmd, char *response, size_t resp_len) {
  return ipc_request(cmd, response, resp_len, IPC_REQUEST_DEFAULT);
}

int socket_probe(void) {
  return ipc_socket_request("PING", NULL, 0, IPC_CONNECT_TIMEOUT_MS,
                            IPC_REQUEST_NO_RECOVERY | IPC_REQUEST_QUIET);
}

/* end of WORKER.C */
