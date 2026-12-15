/* Headless IPC event subscriber registry. */

#include "server.h"
#include "error.h"
#include "ipc.h"
#include "xui.h"

static int subscribers[IPC_MAX_SUBSCRIBERS] = {-1, -1, -1, -1,
                                                -1, -1, -1, -1};

static void remove_subscriber(size_t index) {
  if (index < IPC_MAX_SUBSCRIBERS && subscribers[index] >= 0) {
    close(subscribers[index]);
    subscribers[index] = -1;
  }
}

static int subscriber_write_ready(int fd) {
  struct pollfd pfd = {.fd = fd, .events = POLLOUT, .revents = 0};
  int rc = poll(&pfd, 1, 0);
  if (rc <= 0)
    return 0;
  if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))
    return -1;
  return (pfd.revents & POLLOUT) ? 1 : 0;
}

int server_add_subscriber(int fd) {
  if (fd < 0)
    return ERR_INVALID_ARGS;

  for (size_t i = 0; i < IPC_MAX_SUBSCRIBERS; i++) {
    int existing = subscribers[i];
    if (existing < 0)
      continue;
    struct pollfd pfd = {.fd = existing, .events = POLLIN, .revents = 0};
    if (poll(&pfd, 1, 0) > 0 &&
        (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)))
      remove_subscriber(i);
  }

  for (size_t i = 0; i < IPC_MAX_SUBSCRIBERS; i++) {
    if (subscribers[i] < 0) {
      int flags = fcntl(fd, F_GETFL, 0);
      if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0)
        return ERR_IO;
      subscribers[i] = fd;
      return ERR_SUCCESS;
    }
  }
  return ERR_IPC;
}

void server_broadcast_event(const char *payload) {
  if (!payload)
    return;

  char frame[IPC_RESPONSE_MAX];
  int len = printf_sn(frame, sizeof(frame), "EVENT STATUS %s\n", payload);
  if (len <= 0 || (size_t)len >= sizeof(frame))
    return;

  for (size_t i = 0; i < IPC_MAX_SUBSCRIBERS; i++) {
    int fd = subscribers[i];
    if (fd < 0)
      continue;
    int ready = subscriber_write_ready(fd);
    if (ready != 1) {
      remove_subscriber(i);
      continue;
    }

    ssize_t sent = send(fd, frame, (size_t)len, MSG_NOSIGNAL);
    if (sent != len)
      remove_subscriber(i);
  }
}

void server_close_subscribers(void) {
  for (size_t i = 0; i < IPC_MAX_SUBSCRIBERS; i++)
    remove_subscriber(i);
}
