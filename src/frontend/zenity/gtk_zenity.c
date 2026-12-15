#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "gtk_zenity.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

#define GTK_ZENITY_EXECUTABLE "/usr/bin/zenity"
#define GTK_ZENITY_IPC_PATH "/run/x3d-toggle/x3d-toggle.ipc"
#define GTK_ZENITY_POLL_NS 20000000L
#define GTK_ZENITY_TERM_GRACE_MS 250U
#define GTK_ZENITY_KILL_GRACE_MS 500U
#define GTK_ZENITY_PANEL_TIMEOUT_MS 120000U
#define GTK_ZENITY_IPC_TIMEOUT_MS 1500U
#define GTK_ZENITY_OUTPUT_MAX 512U

static const char zenity_default_title[] = "X3D Toggle";

static int bounded_length(const char *value, size_t maximum,
                          size_t *length_out) {
  for (size_t length = 0; length <= maximum; length++) {
    if (value[length] == '\0') {
      if (length_out)
        *length_out = length;
      return 1;
    }
  }
  return 0;
}

static int valid_title(const char *title) {
  size_t length = 0;
  if (!title || !bounded_length(title, GTK_ZENITY_TITLE_MAX, &length) ||
      length == 0)
    return 0;

  for (const unsigned char *current = (const unsigned char *)title;
       *current != '\0'; current++) {
    if (*current < 0x20 || *current == 0x7f)
      return 0;
  }
  return 1;
}

static int valid_payload(const char *payload, size_t *length_out) {
  size_t length = 0;
  if (!payload ||
      !bounded_length(payload, GTK_ZENITY_PAYLOAD_MAX, &length) ||
      length == 0)
    return 0;

  for (const unsigned char *current = (const unsigned char *)payload;
       *current != '\0'; current++) {
    if ((*current < 0x20 && *current != '\t' && *current != '\n' &&
         *current != '\r') ||
        *current == 0x7f)
      return 0;
  }
  if (length_out)
    *length_out = length;
  return 1;
}

static const char *request_title(const gtkZenityRequest *request) {
  return request && request->title ? request->title : zenity_default_title;
}

static int valid_request(const gtkZenityRequest *request,
                         size_t *payload_length) {
  if (!request || request->operation < GTK_ZENITY_TERMINAL ||
      request->operation > GTK_ZENITY_MESSAGE ||
      !valid_title(request_title(request)) ||
      !valid_payload(request->payload, payload_length))
    return 0;

  return request->timeout_ms <= GTK_ZENITY_TIMEOUT_MAX_MS;
}

static void set_prefixed_argument(char *destination, size_t destination_size,
                                  const char *prefix, const char *value) {
  const size_t prefix_length = strlen(prefix);
  const size_t value_length = strlen(value);
  if (prefix_length + value_length + 1 > destination_size)
    return;
  memcpy(destination, prefix, prefix_length);
  memcpy(destination + prefix_length, value, value_length + 1);
}

static int monotonic_milliseconds(unsigned long long *milliseconds) {
  struct timespec now;
  if (!milliseconds || clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    return 0;
  *milliseconds =
      (unsigned long long)now.tv_sec * 1000ULL +
      (unsigned long long)now.tv_nsec / 1000000ULL;
  return 1;
}

static void sleep_poll_interval(void) {
  const struct timespec interval = {
      .tv_sec = 0, .tv_nsec = GTK_ZENITY_POLL_NS};
  (void)nanosleep(&interval, NULL);
}

static void signal_process_group(pid_t pid, int signal_number) {
  if (kill(-pid, signal_number) < 0)
    (void)kill(pid, signal_number);
}

static int wait_until_reaped(pid_t pid, unsigned timeout_ms) {
  unsigned long long started = 0;
  if (!monotonic_milliseconds(&started))
    return 0;

  for (;;) {
    int status = 0;
    pid_t completed = waitpid(pid, &status, WNOHANG);
    if (completed == pid)
      return 1;
    if (completed < 0 && errno != EINTR)
      return 1;

    unsigned long long now = 0;
    if (!monotonic_milliseconds(&now) || now - started >= timeout_ms)
      return 0;
    sleep_poll_interval();
  }
}

static void terminate_child(pid_t pid) {
  signal_process_group(pid, SIGTERM);
  int reaped = wait_until_reaped(pid, GTK_ZENITY_TERM_GRACE_MS);
  signal_process_group(pid, SIGKILL);
  if (!reaped)
    (void)wait_until_reaped(pid, GTK_ZENITY_KILL_GRACE_MS);
}

static gtkZenityResult result_from_status(int status) {
  if (!WIFEXITED(status))
    return GTK_ZENITY_RESULT_ERROR;

  switch (WEXITSTATUS(status)) {
  case 0:
    return GTK_ZENITY_RESULT_OK;
  case 1:
    return GTK_ZENITY_RESULT_CANCEL;
  case 5:
    return GTK_ZENITY_RESULT_TIMEOUT;
  default:
    return GTK_ZENITY_RESULT_ERROR;
  }
}

static int remaining_milliseconds(unsigned long long started,
                                  unsigned timeout_ms,
                                  unsigned *remaining) {
  unsigned long long now = 0;
  if (!monotonic_milliseconds(&now))
    return -1;
  if (now - started >= timeout_ms)
    return 0;
  if (remaining)
    *remaining = timeout_ms - (unsigned)(now - started);
  return 1;
}

static gtkZenityResult wait_for_child(pid_t pid, unsigned long long started,
                                      unsigned timeout_ms) {
  for (;;) {
    int status = 0;
    pid_t completed = waitpid(pid, &status, WNOHANG);
    if (completed == pid)
      return result_from_status(status);
    if (completed < 0 && errno != EINTR)
      return GTK_ZENITY_RESULT_ERROR;

    unsigned remaining = 0;
    int deadline = remaining_milliseconds(started, timeout_ms, &remaining);
    if (deadline <= 0) {
      terminate_child(pid);
      return deadline < 0 ? GTK_ZENITY_RESULT_ERROR
                          : GTK_ZENITY_RESULT_TIMEOUT;
    }
    sleep_poll_interval();
  }
}

static int send_payload(int descriptor, const char *payload, size_t length,
                        unsigned long long started, unsigned timeout_ms) {
  int descriptor_flags = fcntl(descriptor, F_GETFL);
  if (descriptor_flags < 0 ||
      fcntl(descriptor, F_SETFL, descriptor_flags | O_NONBLOCK) < 0)
    return 0;

  size_t sent = 0;
  while (sent < length) {
    ssize_t count = send(descriptor, payload + sent, length - sent,
#ifdef MSG_NOSIGNAL
                         MSG_NOSIGNAL
#else
                         0
#endif
    );
    if (count > 0) {
      sent += (size_t)count;
      continue;
    }
    if (count < 0 && errno == EINTR)
      continue;
    if (count < 0 && (errno == EPIPE || errno == ECONNRESET))
      return 1;
    if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      unsigned remaining = 0;
      int deadline = remaining_milliseconds(started, timeout_ms, &remaining);
      if (deadline <= 0)
        return deadline < 0 ? 0 : -1;
      struct pollfd writable = {
          .fd = descriptor, .events = POLLOUT, .revents = 0};
      int poll_timeout = remaining > 20U ? 20 : (int)remaining;
      int ready = poll(&writable, 1, poll_timeout);
      if (ready < 0 && errno == EINTR)
        continue;
      if (ready < 0)
        return 0;
      continue;
    }
    return 0;
  }
  return 1;
}

static void redirect_child_output(void) {
  int null_descriptor = open("/dev/null", O_RDWR);
  if (null_descriptor < 0)
    return;
  (void)dup2(null_descriptor, STDOUT_FILENO);
  (void)dup2(null_descriptor, STDERR_FILENO);
  if (null_descriptor > STDERR_FILENO)
    (void)close(null_descriptor);
}

static gtkZenityResult run_zenity(char *const argv[], const char *payload,
                                  size_t payload_length,
                                  unsigned timeout_ms, int payload_on_stdin) {
  unsigned long long started = 0;
  if (!monotonic_milliseconds(&started))
    return GTK_ZENITY_RESULT_ERROR;

  int descriptors[2] = {-1, -1};
  if (payload_on_stdin && socketpair(AF_UNIX, SOCK_STREAM, 0, descriptors) < 0)
    return GTK_ZENITY_RESULT_ERROR;

  pid_t pid = fork();
  if (pid < 0) {
    if (payload_on_stdin) {
      (void)close(descriptors[0]);
      (void)close(descriptors[1]);
    }
    return GTK_ZENITY_RESULT_ERROR;
  }

  if (pid == 0) {
    (void)setpgid(0, 0);
    if (payload_on_stdin) {
      (void)close(descriptors[0]);
      if (dup2(descriptors[1], STDIN_FILENO) < 0)
        _exit(127);
      if (descriptors[1] > STDERR_FILENO)
        (void)close(descriptors[1]);
    } else {
      int null_descriptor = open("/dev/null", O_RDONLY);
      if (null_descriptor >= 0) {
        (void)dup2(null_descriptor, STDIN_FILENO);
        if (null_descriptor > STDERR_FILENO)
          (void)close(null_descriptor);
      }
    }
    redirect_child_output();
    execve(GTK_ZENITY_EXECUTABLE, argv, environ);
    _exit(127);
  }

  (void)setpgid(pid, pid);
  if (payload_on_stdin) {
    (void)close(descriptors[1]);
    int delivered =
        send_payload(descriptors[0], payload, payload_length, started,
                     timeout_ms);
    (void)shutdown(descriptors[0], SHUT_WR);
    (void)close(descriptors[0]);
    if (delivered <= 0) {
      terminate_child(pid);
      return delivered < 0 ? GTK_ZENITY_RESULT_TIMEOUT
                           : GTK_ZENITY_RESULT_ERROR;
    }
  }

  return wait_for_child(pid, started, timeout_ms);
}

gtkZenityResult gtk_zenity_run(const gtkZenityRequest *request) {
  size_t payload_length = 0;
  if (!valid_request(request, &payload_length))
    return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
  if (access(GTK_ZENITY_EXECUTABLE, X_OK) != 0)
    return GTK_ZENITY_RESULT_UNAVAILABLE;

  char title_argument[sizeof("--title=") - 1U + GTK_ZENITY_TITLE_MAX + 1U];
  char text_argument[sizeof("--text=") - 1U + GTK_ZENITY_PAYLOAD_MAX + 1U];
  const char *title = request_title(request);
  set_prefixed_argument(title_argument, sizeof(title_argument), "--title=",
                        title);
  set_prefixed_argument(text_argument, sizeof(text_argument), "--text=",
                        request->payload);

  char *argv[] = {
      (char *)GTK_ZENITY_EXECUTABLE, (char *)"--info",
      title_argument, text_argument, (char *)"--no-markup",
      (char *)"--width=560", NULL, NULL};
  int payload_on_stdin = 0;
  switch (request->operation) {
  case GTK_ZENITY_TERMINAL:
    argv[1] = (char *)"--text-info";
    argv[3] = (char *)"--font=Monospace 10";
    argv[4] = (char *)"--auto-scroll";
    argv[5] = (char *)"--width=820";
    argv[6] = (char *)"--height=520";
    payload_on_stdin = 1;
    break;
  case GTK_ZENITY_TEXT:
    argv[1] = (char *)"--text-info";
    argv[3] = (char *)"--width=720";
    argv[4] = (char *)"--height=480";
    argv[5] = NULL;
    payload_on_stdin = 1;
    break;
  case GTK_ZENITY_MESSAGE:
    break;
  default:
    return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
  }

  unsigned timeout_ms = request->timeout_ms
                            ? request->timeout_ms
                            : GTK_ZENITY_TIMEOUT_DEFAULT_MS;
  return run_zenity(argv, request->payload, payload_length, timeout_ms,
                    payload_on_stdin);
}

const char *gtk_zenity_result_string(gtkZenityResult result) {
  switch (result) {
  case GTK_ZENITY_RESULT_OK:
    return "ok";
  case GTK_ZENITY_RESULT_CANCEL:
    return "cancelled";
  case GTK_ZENITY_RESULT_UNAVAILABLE:
    return "unavailable";
  case GTK_ZENITY_RESULT_TIMEOUT:
    return "timed out";
  case GTK_ZENITY_RESULT_ERROR:
    return "error";
  case GTK_ZENITY_RESULT_INVALID_ARGUMENT:
    return "invalid argument";
  }
  return "unknown result";
}

static void print_usage(FILE *stream) {
  (void)fprintf(
      stream,
      "Usage:\n"
      "  x3d-toggle-zenity                         (Launch interactive Zenity control panel)\n"
      "  x3d-toggle-zenity [--help|--version]\n"
      "  x3d-toggle-zenity [--title TITLE] [--timeout-ms N] "
      "<terminal|text|message> [--payload TEXT | -- TEXT | TEXT]\n");
}

static gtkZenityResult run_zenity_capture(char *const argv[],
                                          unsigned timeout_ms, char *out,
                                          size_t out_size) {
  if (out && out_size > 0)
    out[0] = '\0';
  if (access(GTK_ZENITY_EXECUTABLE, X_OK) != 0)
    return GTK_ZENITY_RESULT_UNAVAILABLE;

  unsigned long long started = 0;
  if (!monotonic_milliseconds(&started))
    return GTK_ZENITY_RESULT_ERROR;

  int pipes[2] = {-1, -1};
  if (out && out_size > 1 && pipe(pipes) < 0)
    return GTK_ZENITY_RESULT_ERROR;

  pid_t pid = fork();
  if (pid < 0) {
    if (pipes[0] >= 0) {
      (void)close(pipes[0]);
      (void)close(pipes[1]);
    }
    return GTK_ZENITY_RESULT_ERROR;
  }

  if (pid == 0) {
    (void)setpgid(0, 0);
    int null_in = open("/dev/null", O_RDONLY);
    if (null_in >= 0) {
      (void)dup2(null_in, STDIN_FILENO);
      if (null_in > STDERR_FILENO)
        (void)close(null_in);
    }
    if (pipes[1] >= 0) {
      (void)close(pipes[0]);
      if (dup2(pipes[1], STDOUT_FILENO) < 0)
        _exit(127);
      if (pipes[1] > STDERR_FILENO)
        (void)close(pipes[1]);
      int null_err = open("/dev/null", O_WRONLY);
      if (null_err >= 0) {
        (void)dup2(null_err, STDERR_FILENO);
        if (null_err > STDERR_FILENO)
          (void)close(null_err);
      }
    } else {
      redirect_child_output();
    }
    execve(GTK_ZENITY_EXECUTABLE, argv, environ);
    _exit(127);
  }

  (void)setpgid(pid, pid);
  if (pipes[1] >= 0) {
    (void)close(pipes[1]);
    int flags = fcntl(pipes[0], F_GETFL);
    if (flags >= 0)
      (void)fcntl(pipes[0], F_SETFL, flags | O_NONBLOCK);
  }

  size_t used = 0;
  int status = 0;
  int exited = 0;
  for (;;) {
    if (pipes[0] >= 0) {
      for (;;) {
        char chunk[256];
        ssize_t n = read(pipes[0], chunk, sizeof(chunk));
        if (n > 0) {
          for (ssize_t i = 0; i < n; i++) {
            if (used + 1 < out_size)
              out[used++] = chunk[i];
          }
          continue;
        }
        if (n == 0) {
          (void)close(pipes[0]);
          pipes[0] = -1;
        }
        break;
      }
    }
    if (!exited) {
      pid_t done = waitpid(pid, &status, WNOHANG);
      if (done == pid)
        exited = 1;
      else if (done < 0 && errno != EINTR) {
        if (pipes[0] >= 0)
          (void)close(pipes[0]);
        return GTK_ZENITY_RESULT_ERROR;
      }
    }
    if (exited && pipes[0] < 0)
      break;

    unsigned remaining = 0;
    int deadline = remaining_milliseconds(started, timeout_ms, &remaining);
    if (deadline <= 0) {
      if (pipes[0] >= 0)
        (void)close(pipes[0]);
      terminate_child(pid);
      return deadline < 0 ? GTK_ZENITY_RESULT_ERROR
                          : GTK_ZENITY_RESULT_TIMEOUT;
    }
    sleep_poll_interval();
  }

  if (out && out_size > 0) {
    out[used] = '\0';
    while (used > 0 &&
           (out[used - 1] == '\n' || out[used - 1] == '\r' ||
            out[used - 1] == ' ' || out[used - 1] == '\t')) {
      out[--used] = '\0';
    }
  }
  return result_from_status(status);
}

static int zenity_ipc_request(const char *command, char *response,
                              size_t response_size) {
  if (!command || !command[0] || !response || response_size < 2)
    return -1;
  response[0] = '\0';

  int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0)
    return -1;
  int fd_flags = fcntl(fd, F_GETFD);
  if (fd_flags >= 0)
    (void)fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC);

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  if (strlen(GTK_ZENITY_IPC_PATH) >= sizeof(addr.sun_path)) {
    (void)close(fd);
    return -1;
  }
  memcpy(addr.sun_path, GTK_ZENITY_IPC_PATH, strlen(GTK_ZENITY_IPC_PATH) + 1U);

  int fl = fcntl(fd, F_GETFL);
  if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0) {
    (void)close(fd);
    return -1;
  }

  if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
    if (errno != EINPROGRESS && errno != EAGAIN) {
      (void)close(fd);
      return -1;
    }
    struct pollfd pfd = {.fd = fd, .events = POLLOUT, .revents = 0};
    if (poll(&pfd, 1, 750) != 1 || !(pfd.revents & POLLOUT)) {
      (void)close(fd);
      return -1;
    }
    int sock_err = 0;
    socklen_t sock_err_len = sizeof(sock_err);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &sock_err, &sock_err_len) != 0 ||
        sock_err != 0) {
      (void)close(fd);
      return -1;
    }
  }

  char frame[1024];
  int frame_len = snprintf(frame, sizeof(frame), "X3D/2 %s\n", command);
  if (frame_len <= 0 || (size_t)frame_len >= sizeof(frame)) {
    (void)close(fd);
    return -1;
  }

  unsigned long long started = 0;
  if (!monotonic_milliseconds(&started)) {
    (void)close(fd);
    return -1;
  }

  size_t sent = 0;
  while (sent < (size_t)frame_len) {
    unsigned remaining = 0;
    if (remaining_milliseconds(started, GTK_ZENITY_IPC_TIMEOUT_MS, &remaining) <=
        0) {
      (void)close(fd);
      return -1;
    }
    ssize_t n = send(fd, frame + sent, (size_t)frame_len - sent,
#ifdef MSG_NOSIGNAL
                     MSG_NOSIGNAL
#else
                     0
#endif
    );
    if (n > 0) {
      sent += (size_t)n;
      continue;
    }
    if (n < 0 && errno == EINTR)
      continue;
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      struct pollfd pfd = {.fd = fd, .events = POLLOUT, .revents = 0};
      (void)poll(&pfd, 1, remaining > 50U ? 50 : (int)remaining);
      continue;
    }
    (void)close(fd);
    return -1;
  }

  size_t used = 0;
  while (used + 1 < response_size) {
    unsigned remaining = 0;
    if (remaining_milliseconds(started, GTK_ZENITY_IPC_TIMEOUT_MS, &remaining) <=
        0) {
      (void)close(fd);
      return -1;
    }
    ssize_t n = read(fd, response + used, response_size - 1 - used);
    if (n > 0) {
      used += (size_t)n;
      response[used] = '\0';
      if (strchr(response, '\n') != NULL)
        break;
      continue;
    }
    if (n == 0)
      break;
    if (errno == EINTR)
      continue;
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      struct pollfd pfd = {.fd = fd, .events = POLLIN, .revents = 0};
      (void)poll(&pfd, 1, remaining > 50U ? 50 : (int)remaining);
      continue;
    }
    (void)close(fd);
    return -1;
  }
  (void)close(fd);

  while (used > 0 &&
         (response[used - 1] == '\n' || response[used - 1] == '\r')) {
    response[--used] = '\0';
  }
  if (used == 0 || strcmp(response, "ERR") == 0 ||
      strncmp(response, "ERR:", 4) == 0 ||
      strcmp(response, "POLKIT_DENIED") == 0) {
    return -1;
  }
  return 0;
}

static void extract_pipe_field(const char *payload, const char *key, char *out,
                               size_t out_size, const char *fallback) {
  if (!out || out_size == 0)
    return;
  out[0] = '\0';
  if (payload && key && key[0]) {
    size_t klen = strlen(key);
    const char *p = payload;
    while (*p) {
      const char *sep = strchr(p, '|');
      size_t seg_len = sep ? (size_t)(sep - p) : strlen(p);
      if (seg_len > klen && strncmp(p, key, klen) == 0 && p[klen] == '=') {
        size_t vlen = seg_len - klen - 1U;
        if (vlen >= out_size)
          vlen = out_size - 1U;
        memcpy(out, p + klen + 1U, vlen);
        out[vlen] = '\0';
        return;
      }
      if (!sep)
        break;
      p = sep + 1;
    }
  }
  if (fallback) {
    size_t flen = strlen(fallback);
    if (flen >= out_size)
      flen = out_size - 1U;
    memcpy(out, fallback, flen);
    out[flen] = '\0';
  }
}

static void panel_show_msg(const char *title, const char *text, int is_error) {
  char title_arg[sizeof("--title=") + GTK_ZENITY_TITLE_MAX];
  char text_arg[sizeof("--text=") + 1024U];
  set_prefixed_argument(title_arg, sizeof(title_arg), "--title=", title);
  set_prefixed_argument(text_arg, sizeof(text_arg), "--text=", text);
  char *argv[] = {(char *)GTK_ZENITY_EXECUTABLE,
                  (char *)(is_error ? "--error" : "--info"),
                  title_arg,
                  text_arg,
                  (char *)"--no-markup",
                  (char *)"--width=480",
                  NULL};
  (void)run_zenity_capture(argv, GTK_ZENITY_PANEL_TIMEOUT_MS, NULL, 0);
}

static int panel_confirm(const char *title, const char *text,
                         int default_cancel) {
  char title_arg[sizeof("--title=") + GTK_ZENITY_TITLE_MAX];
  char text_arg[sizeof("--text=") + 1024U];
  set_prefixed_argument(title_arg, sizeof(title_arg), "--title=", title);
  set_prefixed_argument(text_arg, sizeof(text_arg), "--text=", text);
  char *argv[8];
  int idx = 0;
  argv[idx++] = (char *)GTK_ZENITY_EXECUTABLE;
  argv[idx++] = (char *)"--question";
  argv[idx++] = title_arg;
  argv[idx++] = text_arg;
  argv[idx++] = (char *)"--no-markup";
  argv[idx++] = (char *)"--width=480";
  if (default_cancel)
    argv[idx++] = (char *)"--default-cancel";
  argv[idx] = NULL;
  return run_zenity_capture(argv, GTK_ZENITY_PANEL_TIMEOUT_MS, NULL, 0) ==
         GTK_ZENITY_RESULT_OK;
}

static int panel_entry(const char *title, const char *text, const char *def,
                       char *out, size_t out_size) {
  char title_arg[sizeof("--title=") + GTK_ZENITY_TITLE_MAX];
  char text_arg[sizeof("--text=") + 256U];
  char def_arg[sizeof("--entry-text=") + 64U];
  set_prefixed_argument(title_arg, sizeof(title_arg), "--title=", title);
  set_prefixed_argument(text_arg, sizeof(text_arg), "--text=", text);
  set_prefixed_argument(def_arg, sizeof(def_arg), "--entry-text=", def);
  char *argv[] = {(char *)GTK_ZENITY_EXECUTABLE,
                  (char *)"--entry",
                  title_arg,
                  text_arg,
                  def_arg,
                  (char *)"--width=420",
                  NULL};
  return run_zenity_capture(argv, GTK_ZENITY_PANEL_TIMEOUT_MS, out, out_size) ==
         GTK_ZENITY_RESULT_OK;
}

static int parse_bounded_int(const char *text, int min_v, int max_v, int *out) {
  if (!text || !text[0] || !out)
    return 0;
  char *end = NULL;
  errno = 0;
  long val = strtol(text, &end, 10);
  if (errno != 0 || end == text || *end != '\0' || val < min_v || val > max_v)
    return 0;
  *out = (int)val;
  return 1;
}

static const char *friendly_vcache_mode(const char *raw) {
  if (!raw || !raw[0])
    return "Unknown";
  if (strstr(raw, "dual") || strstr(raw, "Dual"))
    return "Bear (Dual)";
  if (strstr(raw, "cache") || strstr(raw, "Cache"))
    return "Rabbit (Cache)";
  if (strstr(raw, "frequency") || strstr(raw, "Frequency"))
    return "Cheetah (Frequency)";
  if (strcmp(raw, "auto") == 0 || strcmp(raw, "active") == 0 ||
      strcmp(raw, "cppc") == 0)
    return "Elk (Auto)";
  if (strcmp(raw, "default") == 0)
    return "Moose (Default)";
  return raw;
}

static void panel_configure_service(void) {
  const char *title = "Configure Service";
  char resp[256];
  int poll_s = 3;
  int load_pct = 50;
  int detect_lvl = 2;
  int debug_on = 0;
  char def_launch[16] = "ux";

  if (zenity_ipc_request("GET_CONFIG POLLING_INTERVAL", resp, sizeof(resp)) ==
      0)
    (void)parse_bounded_int(resp, 1, 10, &poll_s);
  if (zenity_ipc_request("GET_CONFIG LOAD_THRESHOLD", resp, sizeof(resp)) == 0)
    (void)parse_bounded_int(resp, 10, 90, &load_pct);
  if (zenity_ipc_request("GET_CONFIG DETECTION_LEVEL", resp, sizeof(resp)) == 0)
    (void)parse_bounded_int(resp, 1, 2, &detect_lvl);
  if (zenity_ipc_request("GET_CONFIG DEBUG_ENABLE", resp, sizeof(resp)) == 0)
    debug_on = (strcmp(resp, "1") == 0 || strcmp(resp, "true") == 0) ? 1 : 0;
  if (zenity_ipc_request("GET_CONFIG DEFAULT_LAUNCH", resp, sizeof(resp)) == 0 &&
      (strcmp(resp, "ux") == 0 || strcmp(resp, "gui") == 0)) {
    snprintf(def_launch, sizeof(def_launch), "%s", resp);
  }

  char def_buf[32], in_buf[GTK_ZENITY_OUTPUT_MAX];
  snprintf(def_buf, sizeof(def_buf), "%d", poll_s);
  if (!panel_entry(title, "Poll interval (seconds) - 1..10:", def_buf, in_buf,
                   sizeof(in_buf)))
    return;
  if (!parse_bounded_int(in_buf, 1, 10, &poll_s)) {
    panel_show_msg(title, "Invalid polling interval (expected 1..10).", 1);
    return;
  }

  snprintf(def_buf, sizeof(def_buf), "%d", load_pct);
  if (!panel_entry(title, "Compute load threshold (percent) - 10..90:", def_buf,
                   in_buf, sizeof(in_buf)))
    return;
  if (!parse_bounded_int(in_buf, 10, 90, &load_pct)) {
    panel_show_msg(title, "Invalid compute threshold (expected 10..90).", 1);
    return;
  }

  {
    char *argv[] = {(char *)GTK_ZENITY_EXECUTABLE,
                    (char *)"--list",
                    (char *)"--radiolist",
                    (char *)"--title=Configure Service",
                    (char *)"--text=Game detection mode:",
                    (char *)"--hide-column=2",
                    (char *)"--print-column=2",
                    (char *)"--width=460",
                    (char *)"--height=260",
                    (char *)"--column=",
                    (char *)"--column=Tag",
                    (char *)"--column=Mode",
                    (char *)(detect_lvl == 1 ? "TRUE" : "FALSE"),
                    (char *)"1",
                    (char *)"Strict (1) — Steam/GameMode only",
                    (char *)(detect_lvl != 1 ? "TRUE" : "FALSE"),
                    (char *)"2",
                    (char *)"Loose (2) — Games + desktop heuristics",
                    NULL};
    if (run_zenity_capture(argv, GTK_ZENITY_PANEL_TIMEOUT_MS, in_buf,
                           sizeof(in_buf)) != GTK_ZENITY_RESULT_OK)
      return;
    detect_lvl = (strcmp(in_buf, "1") == 0) ? 1 : 2;
  }

  {
    char *argv[] = {(char *)GTK_ZENITY_EXECUTABLE,
                    (char *)"--list",
                    (char *)"--radiolist",
                    (char *)"--title=Configure Service",
                    (char *)"--text=Debug logging:",
                    (char *)"--hide-column=2",
                    (char *)"--print-column=2",
                    (char *)"--width=460",
                    (char *)"--height=260",
                    (char *)"--column=",
                    (char *)"--column=Tag",
                    (char *)"--column=Level",
                    (char *)(debug_on == 0 ? "TRUE" : "FALSE"),
                    (char *)"0",
                    (char *)"Off (default)",
                    (char *)(debug_on != 0 ? "TRUE" : "FALSE"),
                    (char *)"1",
                    (char *)"Debug (verbose journal)",
                    NULL};
    if (run_zenity_capture(argv, GTK_ZENITY_PANEL_TIMEOUT_MS, in_buf,
                           sizeof(in_buf)) != GTK_ZENITY_RESULT_OK)
      return;
    debug_on = (strcmp(in_buf, "1") == 0) ? 1 : 0;
  }

  {
    char *argv[] = {(char *)GTK_ZENITY_EXECUTABLE,
                    (char *)"--list",
                    (char *)"--radiolist",
                    (char *)"--title=Configure Service",
                    (char *)"--text=Default interface launched by x3d-toggle:",
                    (char *)"--hide-column=2",
                    (char *)"--print-column=2",
                    (char *)"--width=500",
                    (char *)"--height=260",
                    (char *)"--column=",
                    (char *)"--column=Tag",
                    (char *)"--column=Interface",
                    (char *)(strcmp(def_launch, "gui") != 0 ? "TRUE" : "FALSE"),
                    (char *)"ux",
                    (char *)"Advanced UX (GTK4 / Qt6)",
                    (char *)(strcmp(def_launch, "gui") == 0 ? "TRUE" : "FALSE"),
                    (char *)"gui",
                    (char *)"Simple GUI (KDialog / Zenity)",
                    NULL};
    if (run_zenity_capture(argv, GTK_ZENITY_PANEL_TIMEOUT_MS, in_buf,
                           sizeof(in_buf)) != GTK_ZENITY_RESULT_OK)
      return;
    if (strcmp(in_buf, "gui") == 0)
      snprintf(def_launch, sizeof(def_launch), "gui");
    else
      snprintf(def_launch, sizeof(def_launch), "ux");
  }

  char summary[512];
  snprintf(summary, sizeof(summary),
           "Poll interval: %ds\n"
           "Compute threshold: %d%%\n"
           "Game detection mode: %s\n"
           "Debug logging: %s\n"
           "Default CLI interface: %s\n\n"
           "Apply changes?",
           poll_s, load_pct, detect_lvl == 1 ? "Strict (1)" : "Loose (2)",
           debug_on ? "Debug" : "Off",
           strcmp(def_launch, "gui") == 0 ? "Simple GUI (KDialog / Zenity)"
                                          : "Advanced UX (GTK4 / Qt6)");
  if (!panel_confirm(title, summary, 0))
    return;

  char cmd[128];
  int failed = 0;
  snprintf(cmd, sizeof(cmd), "SET_CONFIG POLLING_INTERVAL %d", poll_s);
  failed |= zenity_ipc_request(cmd, resp, sizeof(resp)) != 0;
  snprintf(cmd, sizeof(cmd), "SET_CONFIG LOAD_THRESHOLD %d", load_pct);
  failed |= zenity_ipc_request(cmd, resp, sizeof(resp)) != 0;
  snprintf(cmd, sizeof(cmd), "SET_CONFIG DETECTION_LEVEL %d", detect_lvl);
  failed |= zenity_ipc_request(cmd, resp, sizeof(resp)) != 0;
  snprintf(cmd, sizeof(cmd), "SET_CONFIG DEBUG_ENABLE %d", debug_on);
  failed |= zenity_ipc_request(cmd, resp, sizeof(resp)) != 0;
  snprintf(cmd, sizeof(cmd), "SET_CONFIG DEFAULT_LAUNCH %s", def_launch);
  failed |= zenity_ipc_request(cmd, resp, sizeof(resp)) != 0;
  if (!failed)
    failed |= zenity_ipc_request("CONFIG_SYNC", resp, sizeof(resp)) != 0;

  if (!failed) {
    panel_show_msg(title, "Configuration saved and runtime service synced.", 0);
  } else {
    panel_show_msg(title, "Failed to save configuration through runtime IPC.",
                   1);
  }
}

static void panel_dev_menu(void) {
  const char *title = "X3D Toggle - Dev Mode";
  if (!panel_confirm(
          title,
          "Developer Mode exposes diagnostic and observer tools. Proceed?", 1))
    return;

  for (;;) {
    char choice[GTK_ZENITY_OUTPUT_MAX];
    char *argv[] = {(char *)GTK_ZENITY_EXECUTABLE,
                    (char *)"--list",
                    (char *)"--radiolist",
                    (char *)"--title=X3D Toggle - Dev Mode",
                    (char *)"--text=Developer actions:",
                    (char *)"--hide-column=2",
                    (char *)"--print-column=2",
                    (char *)"--width=480",
                    (char *)"--height=320",
                    (char *)"--column=",
                    (char *)"--column=Tag",
                    (char *)"--column=Action",
                    (char *)"FALSE",
                    (char *)"dev:latency_report",
                    (char *)"Show Last Switch Latency",
                    (char *)"FALSE",
                    (char *)"dev:dry_run",
                    (char *)"Run Mode Switch Dry-Run",
                    (char *)"TRUE",
                    (char *)"dev:exit",
                    (char *)"Exit Developer Mode",
                    NULL};
    if (run_zenity_capture(argv, GTK_ZENITY_PANEL_TIMEOUT_MS, choice,
                           sizeof(choice)) != GTK_ZENITY_RESULT_OK ||
        choice[0] == '\0' || strcmp(choice, "dev:exit") == 0) {
      return;
    }

    char resp[512];
    if (strcmp(choice, "dev:latency_report") == 0) {
      if (zenity_ipc_request("GET_SWITCH_LATENCY", resp, sizeof(resp)) == 0) {
        char msg[600];
        snprintf(msg, sizeof(msg), "Switch Latency:\n%s", resp);
        panel_show_msg(title, msg, 0);
      } else {
        panel_show_msg(title, "Failed to query switch latency.", 1);
      }
    } else if (strcmp(choice, "dev:dry_run") == 0) {
      if (zenity_ipc_request("DRY_RUN mode cache", resp, sizeof(resp)) == 0) {
        char msg[600];
        snprintf(msg, sizeof(msg), "Dry-Run (mode cache):\n%s", resp);
        panel_show_msg(title, msg, 0);
      } else {
        panel_show_msg(title, "Failed to execute dry-run.", 1);
      }
    }
  }
}

gtkZenityResult gtk_zenity_panel_run(void) {
  const char *title = "AMD 3D V-Cache Performance Optimizer Control";
  if (access(GTK_ZENITY_EXECUTABLE, X_OK) != 0) {
    (void)fprintf(stderr, "x3d-toggle-zenity: %s is not installed\n",
                  GTK_ZENITY_EXECUTABLE);
    return GTK_ZENITY_RESULT_UNAVAILABLE;
  }

  for (;;) {
    char status_resp[2048];
    if (zenity_ipc_request("STATUS", status_resp, sizeof(status_resp)) != 0) {
      panel_show_msg("Runtime unavailable",
                     "X3D Toggle is offline; no hardware action was sent.", 1);
      return GTK_ZENITY_RESULT_ERROR;
    }

    char svc[64], vcache[64], cfg_val[64], def_launch[16] = "ux";
    extract_pipe_field(status_resp, "SERVICE", svc, sizeof(svc), "STOPPED");
    extract_pipe_field(status_resp, "VCACHE", vcache, sizeof(vcache), "N/A");
    int debug_on = 0, dev_on = 0;
    if (zenity_ipc_request("GET_CONFIG DEBUG_ENABLE", cfg_val,
                           sizeof(cfg_val)) == 0)
      debug_on =
          (strcmp(cfg_val, "1") == 0 || strcmp(cfg_val, "true") == 0) ? 1 : 0;
    if (zenity_ipc_request("GET_CONFIG DEV_ENABLE", cfg_val, sizeof(cfg_val)) ==
        0)
      dev_on =
          (strcmp(cfg_val, "1") == 0 || strcmp(cfg_val, "true") == 0) ? 1 : 0;
    if (zenity_ipc_request("GET_CONFIG DEFAULT_LAUNCH", cfg_val,
                           sizeof(cfg_val)) == 0 &&
        (strcmp(cfg_val, "ux") == 0 || strcmp(cfg_val, "gui") == 0))
      snprintf(def_launch, sizeof(def_launch), "%s", cfg_val);

    char prompt_arg[512];
    snprintf(prompt_arg, sizeof(prompt_arg),
             "--text=Hardware: %s | Service: %s | Logging: %s | Default UI: %s\n\nSelect Mode:",
             friendly_vcache_mode(vcache), svc, debug_on ? "Debug" : "Off",
             strcmp(def_launch, "gui") == 0 ? "Simple GUI" : "Advanced UX");

    int is_cache = (strstr(vcache, "cache") != NULL ||
                    strstr(vcache, "Cache") != NULL);
    int is_freq = (strstr(vcache, "frequency") != NULL ||
                   strstr(vcache, "Frequency") != NULL);
    int is_dual = (strstr(vcache, "dual") != NULL ||
                   strstr(vcache, "Dual") != NULL);
    int is_auto = (strcmp(vcache, "auto") == 0 || strcmp(vcache, "active") == 0 ||
                   strcmp(vcache, "cppc") == 0);
    int is_def = (strcmp(vcache, "default") == 0);

    char *argv[48];
    int idx = 0;
    argv[idx++] = (char *)GTK_ZENITY_EXECUTABLE;
    argv[idx++] = (char *)"--list";
    argv[idx++] = (char *)"--radiolist";
    argv[idx++] = (char *)"--title=AMD 3D V-Cache Performance Optimizer Control";
    argv[idx++] = prompt_arg;
    argv[idx++] = (char *)"--hide-column=2";
    argv[idx++] = (char *)"--print-column=2";
    argv[idx++] = (char *)"--width=640";
    argv[idx++] = (char *)"--height=460";
    argv[idx++] = (char *)"--column=";
    argv[idx++] = (char *)"--column=Tag";
    argv[idx++] = (char *)"--column=Action";

    argv[idx++] = (char *)(is_cache ? "TRUE" : "FALSE");
    argv[idx++] = (char *)"mode:cache";
    argv[idx++] = (char *)"Rabbit Mode (Gaming/Low Latency - CCD0)";

    argv[idx++] = (char *)(is_freq ? "TRUE" : "FALSE");
    argv[idx++] = (char *)"mode:frequency";
    argv[idx++] = (char *)"Cheetah Mode (LLM/Raw Compute - CCD1)";

    argv[idx++] = (char *)(is_dual ? "TRUE" : "FALSE");
    argv[idx++] = (char *)"mode:dual";
    argv[idx++] = (char *)"Bear Mode (Dual CCD / Full Throughput)";

    argv[idx++] = (char *)(is_auto ? "TRUE" : "FALSE");
    argv[idx++] = (char *)"mode:auto";
    argv[idx++] = (char *)"Elk Mode (Default Scheduler/Disable Automation)";

    argv[idx++] = (char *)(is_def ? "TRUE" : "FALSE");
    argv[idx++] = (char *)"mode:default";
    argv[idx++] = (char *)"Moose Mode (Restore Default Runtime Profile)";

    argv[idx++] = (char *)"FALSE";
    argv[idx++] = (char *)"action:restart_service";
    argv[idx++] = (char *)"Restart/Enable Automation Service";

    argv[idx++] = (char *)"FALSE";
    argv[idx++] = (char *)"action:configure_service";
    argv[idx++] = (char *)"Configure Service & Default UI";

    argv[idx++] = (char *)"FALSE";
    argv[idx++] = (char *)"button:reset";
    argv[idx++] = (char *)"Restore Hardware Defaults";

    if (dev_on) {
      argv[idx++] = (char *)"FALSE";
      argv[idx++] = (char *)"action:developer_tools";
      argv[idx++] = (char *)"Dev Mode - Use at own risk";
    }
    argv[idx] = NULL;

    char selection[GTK_ZENITY_OUTPUT_MAX];
    gtkZenityResult res = run_zenity_capture(argv, GTK_ZENITY_PANEL_TIMEOUT_MS,
                                             selection, sizeof(selection));
    if (res != GTK_ZENITY_RESULT_OK || selection[0] == '\0')
      return GTK_ZENITY_RESULT_OK;

    char resp[256];
    if (strcmp(selection, "action:configure_service") == 0) {
      panel_configure_service();
      continue;
    }
    if (strcmp(selection, "action:developer_tools") == 0) {
      panel_dev_menu();
      continue;
    }
    if (strcmp(selection, "action:restart_service") == 0) {
      int ok = zenity_ipc_request("SERVICE_WAKE", resp, sizeof(resp)) == 0;
      panel_show_msg(title,
                     ok ? "Automation Service resumed and active."
                        : "Failed to wake automation service.",
                     !ok);
      return ok ? GTK_ZENITY_RESULT_OK : GTK_ZENITY_RESULT_ERROR;
    }
    if (strcmp(selection, "button:reset") == 0) {
      if (!panel_confirm(title,
                         "Restore hardware defaults through runtime IPC?", 1))
        continue;
      int ok = zenity_ipc_request("RESTORE_DEFAULTS", resp, sizeof(resp)) == 0;
      panel_show_msg(title,
                     ok ? "Hardware defaults restored."
                        : "Failed to restore hardware defaults.",
                     !ok);
      return ok ? GTK_ZENITY_RESULT_OK : GTK_ZENITY_RESULT_ERROR;
    }
    if (strncmp(selection, "mode:", 5) == 0) {
      const char *mode_name = selection + 5;
      if (strcmp(mode_name, "cache") != 0 &&
          strcmp(mode_name, "frequency") != 0 &&
          strcmp(mode_name, "dual") != 0 && strcmp(mode_name, "auto") != 0 &&
          strcmp(mode_name, "default") != 0) {
        panel_show_msg("Invalid selection",
                       "Zenity returned an unsupported selection.", 1);
        return GTK_ZENITY_RESULT_ERROR;
      }
      char cmd[64];
      snprintf(cmd, sizeof(cmd), "SET_MODE %s", mode_name);
      int ok = zenity_ipc_request(cmd, resp, sizeof(resp)) == 0;
      char msg[160];
      if (ok)
        snprintf(msg, sizeof(msg),
                 "Mode switched to: %s\nHardware Mode Engaged.", mode_name);
      else
        snprintf(msg, sizeof(msg), "Failed to switch mode to %s.", mode_name);
      panel_show_msg(title, msg, !ok);
      return ok ? GTK_ZENITY_RESULT_OK : GTK_ZENITY_RESULT_ERROR;
    }

    panel_show_msg("Invalid selection",
                   "Zenity returned an unsupported selection.", 1);
    return GTK_ZENITY_RESULT_ERROR;
  }
}

static int parse_operation(const char *value, gtkZenityOperation *operation) {
  if (strcmp(value, "terminal") == 0 || strcmp(value, "--terminal") == 0) {
    *operation = GTK_ZENITY_TERMINAL;
    return 1;
  }
  if (strcmp(value, "text") == 0 || strcmp(value, "--text") == 0) {
    *operation = GTK_ZENITY_TEXT;
    return 1;
  }
  if (strcmp(value, "message") == 0 || strcmp(value, "--message") == 0) {
    *operation = GTK_ZENITY_MESSAGE;
    return 1;
  }
  return 0;
}

static int parse_timeout(const char *value, unsigned *timeout_out) {
  if (!value || !value[0] || !timeout_out)
    return 0;

  unsigned long long parsed = 0;
  size_t digits = 0;
  for (const unsigned char *current = (const unsigned char *)value;
       *current != '\0'; current++) {
    if (*current < '0' || *current > '9' || ++digits > 6U)
      return 0;
    unsigned digit = (unsigned)(*current - '0');
    if (parsed >
        ((unsigned long long)GTK_ZENITY_TIMEOUT_MAX_MS - digit) / 10ULL)
      return 0;
    parsed = parsed * 10ULL + digit;
  }
  *timeout_out = (unsigned)parsed;
  return 1;
}

int gtk_zenity_main(int argc, char **argv) {
  if (!argv || argc <= 0) {
    print_usage(stderr);
    return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
  }
  if (argc == 1 || (argc == 2 && strcmp(argv[1], "--panel") == 0)) {
    return (int)gtk_zenity_panel_run();
  }
  if (argc == 2 && strcmp(argv[1], "--version") == 0) {
    (void)fprintf(stdout, "2.2.0\n");
    return GTK_ZENITY_RESULT_OK;
  }
  if (argc == 2 &&
      (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
    print_usage(stdout);
    return GTK_ZENITY_RESULT_OK;
  }
  if (argc < 3) {
    print_usage(stderr);
    return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
  }

  gtkZenityRequest request = {
      .operation = GTK_ZENITY_MESSAGE,
      .title = NULL,
      .payload = NULL,
      .timeout_ms = GTK_ZENITY_TIMEOUT_DEFAULT_MS};
  int operation_seen = 0;
  int title_seen = 0;
  int timeout_seen = 0;
  int payload_seen = 0;

  for (int index = 1; index < argc; index++) {
    const char *argument = argv[index];
    if (!argument) {
      print_usage(stderr);
      return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
    }
    if (strcmp(argument, "--") == 0) {
      if (payload_seen || index + 2 != argc) {
        print_usage(stderr);
        return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
      }
      request.payload = argv[++index];
      payload_seen = 1;
      break;
    }
    if (strcmp(argument, "--title") == 0) {
      if (title_seen || index + 1 >= argc) {
        print_usage(stderr);
        return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
      }
      request.title = argv[++index];
      title_seen = 1;
      continue;
    }
    if (strncmp(argument, "--title=", 8) == 0) {
      if (title_seen) {
        print_usage(stderr);
        return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
      }
      request.title = argument + 8;
      title_seen = 1;
      continue;
    }
    if (strcmp(argument, "--timeout-ms") == 0) {
      if (timeout_seen || index + 1 >= argc ||
          !parse_timeout(argv[++index], &request.timeout_ms)) {
        print_usage(stderr);
        return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
      }
      timeout_seen = 1;
      continue;
    }
    if (strncmp(argument, "--timeout-ms=", 13) == 0) {
      if (timeout_seen ||
          !parse_timeout(argument + 13, &request.timeout_ms)) {
        print_usage(stderr);
        return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
      }
      timeout_seen = 1;
      continue;
    }
    if (strcmp(argument, "--payload") == 0) {
      if (payload_seen || index + 1 >= argc) {
        print_usage(stderr);
        return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
      }
      request.payload = argv[++index];
      payload_seen = 1;
      continue;
    }
    if (strncmp(argument, "--payload=", 10) == 0) {
      if (payload_seen) {
        print_usage(stderr);
        return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
      }
      request.payload = argument + 10;
      payload_seen = 1;
      continue;
    }
    if (!operation_seen &&
        parse_operation(argument, &request.operation)) {
      operation_seen = 1;
      continue;
    }
    if (!payload_seen && argument[0] != '-') {
      request.payload = argument;
      payload_seen = 1;
      continue;
    }

    print_usage(stderr);
    return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
  }

  if (!operation_seen || !payload_seen) {
    print_usage(stderr);
    return GTK_ZENITY_RESULT_INVALID_ARGUMENT;
  }

  gtkZenityResult result = gtk_zenity_run(&request);
  if (result != GTK_ZENITY_RESULT_OK && result != GTK_ZENITY_RESULT_CANCEL)
    (void)fprintf(stderr, "x3d-toggle-zenity: %s\n",
                  gtk_zenity_result_string(result));
  return (int)result;
}
