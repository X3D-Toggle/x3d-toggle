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
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

#define GTK_ZENITY_EXECUTABLE "/usr/bin/zenity"
#define GTK_ZENITY_POLL_NS 20000000L
#define GTK_ZENITY_TERM_GRACE_MS 250U
#define GTK_ZENITY_KILL_GRACE_MS 500U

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
      "Usage: x3d-toggle-zenity [--title TITLE] [--timeout-ms N] "
      "<terminal|text|message> [--payload TEXT | -- TEXT | TEXT]\n");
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
