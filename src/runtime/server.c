#include "server.h"

#include "buttons.h"
#include "cards.h"
#include "error.h"
#include "ipc.h"
#include "libc.h"
#include "model.h"
#include "session.h"
#include "xui.h"

typedef struct {
  char method[8];
  char target[160];
  char host[256];
  char origin[512];
  char authorization[SERVER_TOKEN_MAX + 32];
  char content_type[96];
  size_t content_length;
  char body[SERVER_BODY_LIMIT];
} ServerRequest;

typedef struct {
  int fd;
  struct sockaddr_storage address;
} ServerJob;

typedef struct {
  ServerJob jobs[SERVER_QUEUE_CAPACITY];
  size_t head;
  size_t tail;
  size_t count;
  sessionLOCK *mutex;
  sessionCOND *ready;
} ServerQueue;

typedef struct {
  ServerConfig config;
  char token[SERVER_TOKEN_MAX];
  size_t token_length;
  int listen_fd;
  int running;
  int active_connections;
  int active_fds[SERVER_CONNECTION_LIMIT];
  sessionTLS_CTX *ssl_context;
  sessionTHREAD *listener;
  sessionTHREAD *workers[SERVER_WORKER_COUNT];
  int worker_count;
  int listener_started;
  ServerQueue queue;
  cardREGISTRY cards;
  int cards_initialized;
  sessionLOCK *state_mutex;
} ServerState;

static int subscribers[IPC_MAX_SUBSCRIBERS] = {-1, -1, -1, -1,
                                                -1, -1, -1, -1};
static ServerState g_server;

static int server_running(void) {
  return __atomic_load_n(&g_server.running, __ATOMIC_ACQUIRE);
}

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

int server_has_subscribers(void) {
  for (size_t i = 0; i < IPC_MAX_SUBSCRIBERS; i++) {
    if (subscribers[i] >= 0)
      return 1;
  }
  return 0;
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

static int monotonic_ms(long long *out) {
  struct timespec now;
  if (!out || clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    return -1;
  *out = (long long)now.tv_sec * 1000LL +
         (long long)now.tv_nsec / 1000000LL;
  return 0;
}

static int server_job_push(int fd, const struct sockaddr_storage *address) {
  int ok = 0;
  session_lock(g_server.queue.mutex);
  if (server_running() &&
      g_server.queue.count < SERVER_QUEUE_CAPACITY &&
      g_server.active_connections < SERVER_CONNECTION_LIMIT) {
    int slot = -1;
    for (int index = 0; index < SERVER_CONNECTION_LIMIT; index++) {
      if (g_server.active_fds[index] < 0) {
        slot = index;
        break;
      }
    }
    if (slot < 0) {
      session_unlock(g_server.queue.mutex);
      return 0;
    }
    ServerJob *job = &g_server.queue.jobs[g_server.queue.tail];
    job->fd = fd;
    job->address = *address;
    g_server.queue.tail =
        (g_server.queue.tail + 1) % SERVER_QUEUE_CAPACITY;
    g_server.queue.count++;
    g_server.active_fds[slot] = fd;
    g_server.active_connections++;
    session_cond_signal(g_server.queue.ready);
    ok = 1;
  }
  session_unlock(g_server.queue.mutex);
  return ok;
}

static ServerJob server_job_pop(void) {
  ServerJob job = {.fd = -1};
  session_lock(g_server.queue.mutex);
  while (server_running() && g_server.queue.count == 0)
    session_cond_wait(g_server.queue.ready, g_server.queue.mutex);
  if (server_running() && g_server.queue.count > 0) {
    job = g_server.queue.jobs[g_server.queue.head];
    g_server.queue.head =
        (g_server.queue.head + 1) % SERVER_QUEUE_CAPACITY;
    g_server.queue.count--;
  }
  session_unlock(g_server.queue.mutex);
  return job;
}

static void server_job_done(int fd) {
  session_lock(g_server.queue.mutex);
  for (int index = 0; index < SERVER_CONNECTION_LIMIT; index++) {
    if (g_server.active_fds[index] == fd) {
      g_server.active_fds[index] = -1;
      break;
    }
  }
  if (g_server.active_connections > 0)
    g_server.active_connections--;
  session_unlock(g_server.queue.mutex);
}

static int socket_deadlines(int fd, int timeout_ms) {
  struct timeval timeout = {
      .tv_sec = timeout_ms / 1000,
      .tv_usec = (timeout_ms % 1000) * 1000,
  };
  if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                 sizeof(timeout)) != 0)
    return -1;
  return setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout,
                    sizeof(timeout));
}

static void *server_listener(void *userdata) {
  (void)userdata;
  while (1) {
    session_lock(g_server.state_mutex);
    int running = server_running();
    int listen_fd = g_server.listen_fd;
    session_unlock(g_server.state_mutex);
    if (!running)
      break;

    struct pollfd pfd = {.fd = listen_fd, .events = POLLIN, .revents = 0};
    int ready = poll(&pfd, 1, 250);
    if (ready <= 0)
      continue;
    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))
      break;
    struct sockaddr_storage address;
    socklen_t length = sizeof(address);
    int fd = accept4(listen_fd, (struct sockaddr *)&address, &length,
                     SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (fd < 0)
      continue;
    (void)socket_deadlines(fd, SERVER_HANDSHAKE_TIMEOUT_MS);
    if (!server_job_push(fd, &address))
      close(fd);
  }
  return NULL;
}

static int server_remaining_ms(long long deadline) {
  long long now = 0;
  if (monotonic_ms(&now) != 0 || now >= deadline)
    return 0;
  long long remaining = deadline - now;
  return remaining > INT_MAX ? INT_MAX : (int)remaining;
}

static int ssl_wait_ready(int fd, int ssl_error, int timeout_ms) {
  if (timeout_ms <= 0)
    return 0;
  short events = ssl_error == SESSION_TLS_WANT_READ
                     ? POLLIN
                     : ssl_error == SESSION_TLS_WANT_WRITE ? POLLOUT : 0;
  if (!events)
    return -1;
  struct pollfd pfd = {.fd = fd, .events = events, .revents = 0};
  int result = poll(&pfd, 1, timeout_ms);
  if (result != 1 ||
      (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)))
    return 0;
  return (pfd.revents & events) ? 1 : 0;
}

static int ssl_accept_bounded(sessionTLS *ssl, int fd) {
  long long deadline = 0;
  if (monotonic_ms(&deadline) != 0)
    return ERR_IO;
  deadline += SERVER_HANDSHAKE_TIMEOUT_MS;
  while (server_remaining_ms(deadline) > 0) {
    int result = session_tls_accept(ssl);
    if (result == 1)
      return ERR_SUCCESS;
    int error = session_tls_error(ssl, result);
    if (error != SESSION_TLS_WANT_READ && error != SESSION_TLS_WANT_WRITE)
      return ERR_IO;
    if (ssl_wait_ready(fd, error, server_remaining_ms(deadline)) != 1)
      return ERR_TIMEOUT;
  }
  return ERR_TIMEOUT;
}

static int ssl_write_all(sessionTLS *ssl, const char *data, size_t length) {
  long long deadline = 0;
  if (monotonic_ms(&deadline) != 0)
    return ERR_IO;
  deadline += SERVER_RESPONSE_TIMEOUT_MS;
  size_t sent = 0;
  while (sent < length && server_remaining_ms(deadline) > 0) {
    int written = session_tls_write(ssl, data + sent, (int)(length - sent));
    if (written > 0) {
      sent += (size_t)written;
      continue;
    }
    int error = session_tls_error(ssl, written);
    if ((error == SESSION_TLS_WANT_READ ||
         error == SESSION_TLS_WANT_WRITE) &&
        ssl_wait_ready(session_tls_fd(ssl), error,
                       server_remaining_ms(deadline)) == 1)
      continue;
    return ERR_IO;
  }
  return sent == length ? ERR_SUCCESS : ERR_TIMEOUT;
}

static int server_json_escape(char *out, size_t out_size, const char *value) {
  if (!out || out_size < 3 || !value)
    return -1;
  size_t used = 0;
  for (const unsigned char *cursor = (const unsigned char *)value; *cursor;
       cursor++) {
    const char *escape = NULL;
    char temporary[7];
    switch (*cursor) {
    case '"':
      escape = "\\\"";
      break;
    case '\\':
      escape = "\\\\";
      break;
    case '\b':
      escape = "\\b";
      break;
    case '\f':
      escape = "\\f";
      break;
    case '\n':
      escape = "\\n";
      break;
    case '\r':
      escape = "\\r";
      break;
    case '\t':
      escape = "\\t";
      break;
    default:
      if (*cursor < 0x20) {
        printf_sn(temporary, sizeof(temporary), "\\u%04x", *cursor);
        escape = temporary;
      }
      break;
    }
    if (escape) {
      size_t length = strlen(escape);
      if (used + length >= out_size)
        return -1;
      memcpy(out + used, escape, length);
      used += length;
    } else {
      if (used + 1 >= out_size)
        return -1;
      out[used++] = (char)*cursor;
    }
  }
  out[used] = '\0';
  return (int)used;
}

static int server_send_response(sessionTLS *ssl, int status, const char *reason,
                                const char *content_type, const char *body) {
  const char *payload = body ? body : "";
  char header[512];
  int length =
      printf_sn(header, sizeof(header),
                "HTTP/1.1 %d %s\r\n"
                "Content-Type: %s\r\n"
                "Content-Length: %zu\r\n"
                "Connection: close\r\n"
                "Cache-Control: no-store\r\n"
                "X-Content-Type-Options: nosniff\r\n\r\n",
                status, reason, content_type, strlen(payload));
  if (length <= 0 || (size_t)length >= sizeof(header))
    return ERR_LONG;
  if (ssl_write_all(ssl, header, (size_t)length) != ERR_SUCCESS)
    return ERR_IO;
  return ssl_write_all(ssl, payload, strlen(payload));
}

static int server_send_json_error(sessionTLS *ssl, int status,
                                  const char *reason, const char *message) {
  char escaped[256];
  if (server_json_escape(escaped, sizeof(escaped), message) < 0)
    return ERR_LONG;
  char body[512];
  int length =
      printf_sn(body, sizeof(body), "{\"error\":\"%s\"}", escaped);
  if (length <= 0 || (size_t)length >= sizeof(body))
    return ERR_LONG;
  return server_send_response(ssl, status, reason, "application/json", body);
}

static const char *skip_space(const char *cursor) {
  while (cursor && (*cursor == ' ' || *cursor == '\t' ||
                    *cursor == '\r' || *cursor == '\n'))
    cursor++;
  return cursor;
}

static const char *find_header(const char *headers, const char *name) {
  size_t name_length = strlen(name);
  const char *cursor = headers;
  while (cursor && *cursor) {
    const char *line_end = strstr(cursor, "\r\n");
    size_t line_length =
        line_end ? (size_t)(line_end - cursor) : strlen(cursor);
    if (line_length == 0)
      break;
    if (line_length > name_length + 1 &&
        strncasecmp(cursor, name, name_length) == 0 &&
        cursor[name_length] == ':') {
      const char *value = cursor + name_length + 1;
      while (value < cursor + line_length &&
             (*value == ' ' || *value == '\t'))
        value++;
      return value;
    }
    if (!line_end)
      break;
    cursor = line_end + 2;
  }
  return NULL;
}

static int header_count(const char *headers, const char *name) {
  if (!headers || !name)
    return 0;
  size_t name_length = strlen(name);
  int count = 0;
  const char *cursor = headers;
  while (cursor && *cursor) {
    const char *line_end = strstr(cursor, "\r\n");
    size_t line_length =
        line_end ? (size_t)(line_end - cursor) : strlen(cursor);
    if (line_length == 0)
      break;
    if (line_length > name_length &&
        strncasecmp(cursor, name, name_length) == 0 &&
        cursor[name_length] == ':')
      count++;
    if (!line_end)
      break;
    cursor = line_end + 2;
  }
  return count;
}

static int copy_header(const char *headers, const char *name, char *out,
                       size_t out_size) {
  if (!out || out_size == 0)
    return 0;
  out[0] = '\0';
  const char *value = find_header(headers, name);
  if (!value)
    return 0;
  const char *end = strstr(value, "\r\n");
  size_t length = end ? (size_t)(end - value) : strlen(value);
  if (length >= out_size)
    return -1;
  memcpy(out, value, length);
  out[length] = '\0';
  return 1;
}

static int parse_request_line(const char *line, size_t line_length,
                              char *method, size_t method_size, char *target,
                              size_t target_size, char *version,
                              size_t version_size) {
  const char *p = line;
  const char *end = line + line_length;
  const char *tok_start;
  size_t tok_len;

  if (p >= end || isspace((unsigned char)*p))
    return 0;
  tok_start = p;
  while (p < end && !isspace((unsigned char)*p))
    p++;
  tok_len = (size_t)(p - tok_start);
  if (tok_len == 0 || tok_len >= method_size)
    return 0;
  memcpy(method, tok_start, tok_len);
  method[tok_len] = '\0';

  if (p >= end || *p != ' ')
    return 0;
  while (p < end && *p == ' ')
    p++;

  tok_start = p;
  while (p < end && !isspace((unsigned char)*p))
    p++;
  tok_len = (size_t)(p - tok_start);
  if (tok_len == 0 || tok_len >= target_size)
    return 0;
  memcpy(target, tok_start, tok_len);
  target[tok_len] = '\0';

  if (p >= end || *p != ' ')
    return 0;
  while (p < end && *p == ' ')
    p++;

  tok_start = p;
  while (p < end && !isspace((unsigned char)*p))
    p++;
  tok_len = (size_t)(p - tok_start);
  if (tok_len == 0 || tok_len >= version_size || p != end)
    return 0;
  memcpy(version, tok_start, tok_len);
  version[tok_len] = '\0';
  return 1;
}

static int server_read_request(sessionTLS *ssl, ServerRequest *request) {
  if (!ssl || !request)
    return ERR_INVALID_ARGS;
  memset(request, 0, sizeof(*request));
  char raw[SERVER_HEADER_LIMIT + SERVER_BODY_LIMIT + 1];
  size_t used = 0;
  char *headers_end = NULL;
  size_t expected = 0;
  long long deadline = 0;
  int body_deadline = 0;
  if (monotonic_ms(&deadline) != 0)
    return ERR_IO;
  deadline += SERVER_HEADER_TIMEOUT_MS;

  while (used + 1 < sizeof(raw)) {
    int count = session_tls_read(ssl, raw + used, (int)(sizeof(raw) - used - 1));
    if (count <= 0) {
      int error = session_tls_error(ssl, count);
      if ((error == SESSION_TLS_WANT_READ ||
           error == SESSION_TLS_WANT_WRITE) &&
          ssl_wait_ready(session_tls_fd(ssl), error,
                         server_remaining_ms(deadline)) == 1)
        continue;
      return ERR_TIMEOUT;
    }
    if (server_remaining_ms(deadline) <= 0)
      return ERR_TIMEOUT;
    used += (size_t)count;
    raw[used] = '\0';
    headers_end = strstr(raw, "\r\n\r\n");
    if (headers_end) {
      if ((size_t)(headers_end - raw) + 4 > SERVER_HEADER_LIMIT)
        return ERR_LONG;
      const char *content_length =
          find_header(raw + 0, "Content-Length");
      char number[32] = {0};
      if (content_length) {
        const char *line_end = strstr(content_length, "\r\n");
        size_t length =
            line_end ? (size_t)(line_end - content_length)
                     : strlen(content_length);
        if (length == 0 || length >= sizeof(number))
          return ERR_SYNTAX;
        memcpy(number, content_length, length);
        number[length] = '\0';
        char *end = NULL;
        unsigned long long parsed = strtoull(number, &end, 10);
        if (end == number || *end != '\0' || parsed > SERVER_BODY_LIMIT)
          return ERR_LONG;
        request->content_length = (size_t)parsed;
      }
      expected =
          (size_t)(headers_end - raw) + 4 + request->content_length;
      if (expected > sizeof(raw) - 1)
        return ERR_LONG;
      if (!body_deadline && request->content_length > 0) {
        if (monotonic_ms(&deadline) != 0)
          return ERR_IO;
        deadline += SERVER_BODY_TIMEOUT_MS;
        body_deadline = 1;
      }
      if (used >= expected)
        break;
    }
  }
  if (!headers_end || used < expected)
    return ERR_LONG;

  const char *first_line_end = strstr(raw, "\r\n");
  if (!first_line_end)
    return ERR_SYNTAX;
  char first_line[384];
  size_t first_length = (size_t)(first_line_end - raw);
  if (first_length == 0 || first_length >= sizeof(first_line))
    return ERR_SYNTAX;
  memcpy(first_line, raw, first_length);
  first_line[first_length] = '\0';
  char version[32] = {0};
  if (!parse_request_line(first_line, first_length, request->method,
                          sizeof(request->method), request->target,
                          sizeof(request->target), version, sizeof(version)) ||
      strcmp(version, "HTTP/1.1") != 0)
    return ERR_SYNTAX;

  if (header_count(raw, "Host") != 1 ||
      header_count(raw, "Authorization") != 1 ||
      header_count(raw, "Origin") > 1 ||
      header_count(raw, "Content-Type") > 1 ||
      header_count(raw, "Content-Length") > 1)
    return ERR_SYNTAX;
  if (copy_header(raw, "Host", request->host, sizeof(request->host)) < 0 ||
      copy_header(raw, "Authorization", request->authorization,
                  sizeof(request->authorization)) < 0 ||
      copy_header(raw, "Origin", request->origin,
                  sizeof(request->origin)) < 0 ||
      copy_header(raw, "Content-Type", request->content_type,
                  sizeof(request->content_type)) < 0)
    return ERR_LONG;
  if (header_count(raw, "Transfer-Encoding") != 0)
    return ERR_SYNTAX;
  if (request->content_length > 0)
    memcpy(request->body, headers_end + 4, request->content_length);
  request->body[request->content_length] = '\0';
  return ERR_SUCCESS;
}

static int token_matches(const char *authorization) {
  static const char prefix[] = "Bearer ";
  size_t prefix_length = sizeof(prefix) - 1;
  if (!authorization ||
      strncmp(authorization, prefix, prefix_length) != 0)
    return 0;
  const char *provided = authorization + prefix_length;
  size_t provided_length = strlen(provided);
  if (provided_length == 0 || provided_length >= SERVER_TOKEN_MAX)
    return 0;
  size_t difference =
      provided_length ^ g_server.token_length;
  size_t length = provided_length > g_server.token_length
                      ? g_server.token_length
                      : provided_length;
  if (length == 0)
    return 0;
  int match =
      libc_consttime_memcmp(provided, g_server.token,
                            length) == 0;
  return difference == 0 && match;
}

static int origin_allowed(const char *origin) {
  if (!origin || !origin[0])
    return 1;
  if (!g_server.config.allowed_origins[0])
    return 0;
  const char *cursor = g_server.config.allowed_origins;
  size_t wanted = strlen(origin);
  while (*cursor) {
    while (*cursor == ',' || isspace((unsigned char)*cursor))
      cursor++;
    const char *end = cursor;
    while (*end && *end != ',' && !isspace((unsigned char)*end))
      end++;
    if ((size_t)(end - cursor) == wanted &&
        strncmp(cursor, origin, wanted) == 0)
      return 1;
    cursor = end;
  }
  return 0;
}

static int host_allowed(const char *host) {
  if (!host || !host[0])
    return 0;
  char expected[SERVER_ADDRESS_MAX + 16];
  int length;
  if (strchr(g_server.config.address, ':'))
    length = printf_sn(expected, sizeof(expected), "[%s]:%d",
                       g_server.config.address, g_server.config.port);
  else
    length = printf_sn(expected, sizeof(expected), "%s:%d",
                       g_server.config.address, g_server.config.port);
  if (length <= 0 || (size_t)length >= sizeof(expected))
    return 0;
  return strcasecmp(host, expected) == 0;
}

static int server_model_request(void *context, const char *command,
                                char *response, size_t response_size) {
  (void)context;
  return ipc_socket_request(command, response, response_size,
                            IPC_IO_TIMEOUT_MS,
                            IPC_REQUEST_NO_RECOVERY |
                                IPC_REQUEST_QUIET);
}

static int state_json(modelSTATE *model, char *out, size_t out_size) {
  char frame[IPC_RESPONSE_MAX];
  int error = model_send(model, "STATUS", frame, sizeof(frame));
  if (error != ERR_SUCCESS)
    return printf_sn(out, out_size, "{\"connected\":false,\"error\":%d}", error);
  if (model_parse_status(model, frame) != ERR_SUCCESS)
    return printf_sn(out, out_size,
                     "{\"connected\":false,\"error\":%d}", ERR_IPC);

  if (model_send(model, "POLICY_STATUS", frame, sizeof(frame)) ==
          ERR_SUCCESS &&
      model_parse_policy(model, frame) != ERR_SUCCESS)
    model->policy.valid = 0;
  if (model_send(model, "FLOOR_FREQ_STATUS", frame, sizeof(frame)) ==
          ERR_SUCCESS &&
      model_parse_floor(model, frame) != ERR_SUCCESS)
    model->floor.valid = 0;
  if (model_send(model, "DESKTOP_STATUS", frame, sizeof(frame)) ==
          ERR_SUCCESS &&
      model_parse_desktop(model, frame) != ERR_SUCCESS)
    model->desktop.valid = 0;

  char service[256], ipc[256], vcache[256], scheduler[256], driver[256],
      epp[256], governor[256], ppt[256], tdc[256], edc[256], memory[256],
      preset[128], qdisc[128], congestion[128], fastopen[128],
      slow_start[128], tcp_ecn[128], keepalive_time[128],
      keepalive_intvl[128], keepalive_probes[128], aspm[128];
  if (server_json_escape(service, sizeof(service), model->service) < 0 ||
      server_json_escape(ipc, sizeof(ipc), model->ipc_status) < 0 ||
      server_json_escape(vcache, sizeof(vcache), model->vcache) < 0 ||
      server_json_escape(scheduler, sizeof(scheduler), model->scheduler) < 0 ||
      server_json_escape(driver, sizeof(driver), model->driver) < 0 ||
      server_json_escape(epp, sizeof(epp), model->epp) < 0 ||
      server_json_escape(governor, sizeof(governor), model->governor) < 0 ||
      server_json_escape(ppt, sizeof(ppt), model->ppt) < 0 ||
      server_json_escape(tdc, sizeof(tdc), model->tdc) < 0 ||
      server_json_escape(edc, sizeof(edc), model->edc) < 0 ||
      server_json_escape(memory, sizeof(memory), model->mem) < 0 ||
      server_json_escape(preset, sizeof(preset),
                         model->policy.net_preset) < 0 ||
      server_json_escape(qdisc, sizeof(qdisc),
                         model->policy.net_qdisc) < 0 ||
      server_json_escape(congestion, sizeof(congestion),
                         model->policy.net_congestion) < 0 ||
      server_json_escape(fastopen, sizeof(fastopen),
                         model->policy.net_fastopen) < 0 ||
      server_json_escape(slow_start, sizeof(slow_start),
                         model->policy.net_slow_start_idle) < 0 ||
      server_json_escape(tcp_ecn, sizeof(tcp_ecn),
                         model->policy.net_ecn) < 0 ||
      server_json_escape(keepalive_time, sizeof(keepalive_time),
                         model->policy.net_keepalive_time) < 0 ||
      server_json_escape(keepalive_intvl, sizeof(keepalive_intvl),
                         model->policy.net_keepalive_intvl) < 0 ||
      server_json_escape(keepalive_probes, sizeof(keepalive_probes),
                         model->policy.net_keepalive_probes) < 0 ||
      server_json_escape(aspm, sizeof(aspm),
                         model->policy.pcie_aspm) < 0)
    return -1;

  char floor_json[2048] = "[]";
  if (model->floor.valid) {
    size_t used = 0;
    if (used + 1 >= sizeof(floor_json))
      return -1;
    floor_json[used++] = '[';
    const size_t limit = model->floor.count > 128
                             ? 128
                             : model->floor.count;
    for (size_t index = 0; index < limit; index++) {
      int length = printf_sn(floor_json + used, sizeof(floor_json) - used,
                             "%s{\"cpu\":%d,\"khz\":%d}",
                             index ? "," : "", model->floor.core[index],
                             model->floor.khz[index]);
      if (length <= 0 || (size_t)length >= sizeof(floor_json) - used)
        break;
      used += (size_t)length;
    }
    if (used + 2 > sizeof(floor_json))
      return -1;
    floor_json[used++] = ']';
    floor_json[used] = '\0';
  }

  return printf_sn(
      out, out_size,
      "{\"connected\":true,\"service\":\"%s\",\"ipc\":\"%s\","
      "\"scheduler\":\"%s\",\"vcache\":\"%s\",\"driver\":\"%s\","
      "\"epp\":\"%s\",\"governor\":\"%s\",\"ppt\":\"%s\",\"tdc\":\"%s\","
      "\"edc\":\"%s\",\"memory\":\"%s\",\"advanced\":%s,"
      "\"developer\":%s,\"capabilities\":%llu,"
      "\"policy\":{\"valid\":%s,\"stale\":%s,"
      "\"hyst_start_stop\":%d,\"hyst_bearing\":%.2f,"
      "\"hyst_up_threshold\":%d,\"hyst_down_threshold\":%d,"
      "\"hyst_cooldown_s\":%d,\"hyst_sample_ms\":%d,"
      "\"load_estimate\":%.4f,\"net_preset\":\"%s\","
      "\"net_qdisc\":\"%s\",\"net_congestion\":\"%s\","
      "\"net_fastopen\":\"%s\",\"net_slow_start_idle\":\"%s\","
      "\"net_ecn\":\"%s\",\"net_keepalive_time\":\"%s\","
      "\"net_keepalive_intvl\":\"%s\",\"net_keepalive_probes\":\"%s\","
      "\"pcie_aspm\":\"%s\",\"dynamic_epp\":%s,"
      "\"dma_latency_guard\":%s,\"boot_enabled\":%s,"
      "\"boot_known\":%s,\"latency_timer\":%s,"
      "\"latency_ns\":%lld,\"latency_samples\":%llu,"
      "\"latency_result\":%d},"
      "\"floor\":{\"valid\":%s,\"stale\":%s,\"cores\":%s},"
      "\"desktop\":{\"valid\":%s,\"stale\":%s,\"pinned\":%s,"
      "\"plasmoid\":%s,\"sni\":%s,\"sni_style\":%d,\"sni_theme_mode\":%d,"
      "\"sni_badge\":%s,\"sni_tooltip\":%s}}",
      service, ipc, scheduler, vcache, driver, epp, governor, ppt, tdc, edc,
      memory, model->advanced_enabled ? "true" : "false",
      model->dev_enabled ? "true" : "false",
      (unsigned long long)model->capabilities,
      model->policy.valid ? "true" : "false",
      model->policy.stale ? "true" : "false",
      model->policy.hyst_start_stop, model->policy.hyst_bearing,
      model->policy.hyst_up_threshold, model->policy.hyst_down_threshold,
      model->policy.hyst_cooldown_s, model->policy.hyst_sample_ms,
      model->policy.load_estimate, preset, qdisc, congestion, fastopen,
      slow_start, tcp_ecn, keepalive_time, keepalive_intvl,
      keepalive_probes, aspm,
      model->policy.dynamic_epp ? "true" : "false",
      model->policy.dma_latency_guard ? "true" : "false",
      model->policy.boot_enabled ? "true" : "false",
      model->policy.boot_known ? "true" : "false",
      model->policy.latency_timer_enabled ? "true" : "false",
      model->policy.latency_ns,
      (unsigned long long)model->policy.latency_samples,
      model->policy.latency_last_result,
      model->floor.valid ? "true" : "false",
      model->floor.stale ? "true" : "false", floor_json,
      model->desktop.valid ? "true" : "false",
      model->desktop.stale ? "true" : "false",
      model->desktop.pinned ? "true" : "false",
      model->desktop.plasmoid ? "true" : "false",
      model->desktop.sni ? "true" : "false", model->desktop.sni_style,
      model->desktop.sni_theme_mode ? 1 : 0,
      model->desktop.sni_badge ? "true" : "false",
      model->desktop.sni_tooltip ? "true" : "false");
}

typedef struct {
  char kind[16];
  char card_id[CARD_ID_MAX];
  char item_id[CARD_ID_MAX];
  char button_id[CARD_ID_MAX];
  char value[129];
  char action[16];
  char name[64];
  char process[96];
  char route[16];
  char cpu[8];
  char target[96];
  int khz;
  int confirmed;
  int enabled;
  unsigned fields;
} ServerMutation;

enum {
  MUTATION_KIND = 1U << 0,
  MUTATION_CARD = 1U << 1,
  MUTATION_ITEM = 1U << 2,
  MUTATION_BUTTON = 1U << 3,
  MUTATION_VALUE = 1U << 4,
  MUTATION_CONFIRMED = 1U << 5,
  MUTATION_ENABLED = 1U << 6,
  MUTATION_ACTION = 1U << 7,
  MUTATION_NAME = 1U << 8,
  MUTATION_PROCESS = 1U << 9,
  MUTATION_ROUTE = 1U << 10,
  MUTATION_CPU = 1U << 11,
  MUTATION_KHZ = 1U << 12,
  MUTATION_TARGET = 1U << 13,
};

static int json_string(const char **cursor, char *out, size_t out_size) {
  const char *p = *cursor;
  if (*p++ != '"')
    return -1;
  size_t used = 0;
  while (*p && *p != '"') {
    unsigned char character = (unsigned char)*p++;
    if (character == '\\' || character < 0x20 || used + 1 >= out_size)
      return -1;
    out[used++] = (char)character;
  }
  if (*p != '"')
    return -1;
  out[used] = '\0';
  *cursor = p + 1;
  return 0;
}

static int json_integer(const char **cursor, int *out) {
  if (!cursor || !*cursor || !out || **cursor < '0' || **cursor > '9')
    return -1;
  const char *start = *cursor;
  long long value = 0;
  while (**cursor >= '0' && **cursor <= '9') {
    value = value * 10 + (**cursor - '0');
    if (value > INT_MAX)
      return -1;
    (*cursor)++;
  }
  if (*cursor == start)
    return -1;
  *out = (int)value;
  return 0;
}

static int parse_mutation(const char *body, ServerMutation *mutation) {
  if (!body || !mutation)
    return ERR_INVALID_ARGS;
  memset(mutation, 0, sizeof(*mutation));
  const char *cursor = skip_space(body);
  if (*cursor++ != '{')
    return ERR_SYNTAX;

  for (;;) {
    cursor = skip_space(cursor);
    if (*cursor == '}') {
      cursor++;
      break;
    }
    char key[32];
    if (json_string(&cursor, key, sizeof(key)) != 0)
      return ERR_SYNTAX;
    cursor = skip_space(cursor);
    if (*cursor++ != ':')
      return ERR_SYNTAX;
    cursor = skip_space(cursor);

    unsigned bit = 0;
    if (strcmp(key, "kind") == 0)
      bit = MUTATION_KIND;
    else if (strcmp(key, "card_id") == 0)
      bit = MUTATION_CARD;
    else if (strcmp(key, "item_id") == 0)
      bit = MUTATION_ITEM;
    else if (strcmp(key, "button_id") == 0)
      bit = MUTATION_BUTTON;
    else if (strcmp(key, "value") == 0)
      bit = MUTATION_VALUE;
    else if (strcmp(key, "confirmed") == 0)
      bit = MUTATION_CONFIRMED;
    else if (strcmp(key, "enabled") == 0)
      bit = MUTATION_ENABLED;
    else if (strcmp(key, "action") == 0)
      bit = MUTATION_ACTION;
    else if (strcmp(key, "name") == 0)
      bit = MUTATION_NAME;
    else if (strcmp(key, "process") == 0)
      bit = MUTATION_PROCESS;
    else if (strcmp(key, "route") == 0)
      bit = MUTATION_ROUTE;
    else if (strcmp(key, "cpu") == 0)
      bit = MUTATION_CPU;
    else if (strcmp(key, "khz") == 0)
      bit = MUTATION_KHZ;
    else if (strcmp(key, "target") == 0)
      bit = MUTATION_TARGET;
    else
      return ERR_SYNTAX;
    if (mutation->fields & bit)
      return ERR_SYNTAX;
    mutation->fields |= bit;

    if (bit == MUTATION_CONFIRMED || bit == MUTATION_ENABLED) {
      int value = 0;
      if (strncmp(cursor, "true", 4) == 0) {
        value = 1;
        cursor += 4;
      } else if (strncmp(cursor, "false", 5) == 0) {
        cursor += 5;
      } else {
        return ERR_SYNTAX;
      }
      if (bit == MUTATION_CONFIRMED)
        mutation->confirmed = value;
      else
        mutation->enabled = value;
    } else if (bit == MUTATION_KHZ) {
      if (json_integer(&cursor, &mutation->khz) != 0)
        return ERR_SYNTAX;
    } else {
      char *destination = NULL;
      size_t destination_size = 0;
      if (bit == MUTATION_KIND) {
        destination = mutation->kind;
        destination_size = sizeof(mutation->kind);
      } else if (bit == MUTATION_CARD) {
        destination = mutation->card_id;
        destination_size = sizeof(mutation->card_id);
      } else if (bit == MUTATION_ITEM) {
        destination = mutation->item_id;
        destination_size = sizeof(mutation->item_id);
      } else if (bit == MUTATION_BUTTON) {
        destination = mutation->button_id;
        destination_size = sizeof(mutation->button_id);
      } else if (bit == MUTATION_VALUE) {
        destination = mutation->value;
        destination_size = sizeof(mutation->value);
      } else if (bit == MUTATION_ACTION) {
        destination = mutation->action;
        destination_size = sizeof(mutation->action);
      } else if (bit == MUTATION_NAME) {
        destination = mutation->name;
        destination_size = sizeof(mutation->name);
      } else if (bit == MUTATION_PROCESS) {
        destination = mutation->process;
        destination_size = sizeof(mutation->process);
      } else if (bit == MUTATION_ROUTE) {
        destination = mutation->route;
        destination_size = sizeof(mutation->route);
      } else if (bit == MUTATION_CPU) {
        destination = mutation->cpu;
        destination_size = sizeof(mutation->cpu);
      } else {
        destination = mutation->target;
        destination_size = sizeof(mutation->target);
      }
      if (json_string(&cursor, destination, destination_size) != 0)
        return ERR_LONG;
    }

    cursor = skip_space(cursor);
    if (*cursor == ',') {
      cursor++;
      continue;
    }
    if (*cursor == '}') {
      cursor++;
      break;
    }
    return ERR_SYNTAX;
  }

  cursor = skip_space(cursor);
  if (*cursor != '\0' || !(mutation->fields & MUTATION_KIND))
    return ERR_SYNTAX;
  if (strcmp(mutation->kind, "card") == 0) {
    if (!(mutation->fields & MUTATION_CARD) ||
        !(mutation->fields & MUTATION_ITEM))
      return ERR_SYNTAX;
    if (mutation->fields & MUTATION_BUTTON)
      return ERR_SYNTAX;
  } else if (strcmp(mutation->kind, "button") == 0) {
    if (!(mutation->fields & MUTATION_BUTTON))
      return ERR_SYNTAX;
    if ((mutation->fields & (MUTATION_CARD | MUTATION_ITEM | MUTATION_VALUE)))
      return ERR_SYNTAX;
  } else if (strcmp(mutation->kind, "profile") != 0 &&
             strcmp(mutation->kind, "process_rule") != 0 &&
             strcmp(mutation->kind, "floor") != 0 &&
             strcmp(mutation->kind, "dry_run") != 0) {
    return ERR_SYNTAX;
  }
  return ERR_SUCCESS;
}

static int server_card_item_allowed(const char *card_id,
                                    const char *item_id) {
  static const struct {
    const char *card;
    const char *items[24];
  } allowed[] = {
      {"quick-mode-switcher",
       {"cache", "frequency", "dual", "default", "auto", NULL}},
      {"hardware-modes",
       {"mode-cache", "mode-frequency", "mode-dual", "mode-default",
        "mode-auto", NULL}},
      {"system-profile",
       {"driver", "governor", "epp", "dynamic-epp", "boost", NULL}},
      {"load-hysteresis",
       {"start-stop", "bearing", "up-threshold", "down-threshold",
        "cooldown", "sample-window", NULL}},
      {"network-settings",
       {"qdisc", "tcp-congestion", "buffer-preset", "fastopen",
        "slow-start-idle", "tcp-ecn", "5g-keepalive", "nic-coalescing",
        "rp-filter", "source-route", NULL}},
      {"kernel-settings",
       {"sched-bore", "burst-penalty-offset", "burst-inheritance",
        "cfs-slice", "vm-max-map", "split-lock", "nmi-watchdog",
        "pcie-aspm", "cpu-dma-latency", "thp", NULL}},
      {"irq-vectors",
       {"irq-enable", "irq-gpu", "irq-nvme", "irq-usb", "irq-nic",
        "irq-audio", "irq-apply", "irq-reset", NULL}},
      {"irq-affinity-topology",
       {"affinity-level", "cache-mask", "frequency-mask", NULL}},
      {"desktop-options",
       {"pin-desktop", "plasma-widget", "sni-enabled", "sni-style",
        "sni-badge", "sni-tooltip", NULL}},
      {"journal-audits",
       {"debug-logging", "journal-keep", "journal-size",
        "latency-timer", NULL}},
      {"service-behavior",
       {"polling-interval", "load-threshold", "irq-watch",
        "detection-level", "fallback-profile", "runtime-state", "ebpf",
        NULL}},
      {"lifecycle-modes",
       {"wake", "suspend", "disable", "advanced-options", NULL}},
  };
  if (!card_id || !item_id)
    return 0;
  for (size_t card = 0; card < sizeof(allowed) / sizeof(allowed[0]); card++) {
    if (strcmp(card_id, allowed[card].card) != 0)
      continue;
    for (size_t item = 0; item < sizeof(allowed[card].items) /
                                   sizeof(allowed[card].items[0]) &&
                          allowed[card].items[item];
         item++) {
      if (strcmp(item_id, allowed[card].items[item]) == 0)
        return 1;
    }
  }
  return 0;
}

static int server_button_allowed(const char *button_id) {
  static const char *const allowed[] = {
      "reset", "advanced", "developer", "force-unsupported",
      "emergency-override", "service-boot",
  };
  if (!button_id)
    return 0;
  for (size_t index = 0; index < sizeof(allowed) / sizeof(allowed[0]); index++)
    if (strcmp(button_id, allowed[index]) == 0)
      return 1;
  return 0;
}

static int server_card_mutation_shape(const ServerMutation *mutation,
                                      const cardITEM *item) {
  if (!mutation || !item ||
      (mutation->fields &
       ~(MUTATION_KIND | MUTATION_CARD | MUTATION_ITEM | MUTATION_VALUE)))
    return 0;
  int requires_value =
      item->apply_command && strstr(item->apply_command, "{value}");
  switch (item->kind) {
  case CARD_ITEM_TOGGLE:
  case CARD_ITEM_SLIDER:
  case CARD_ITEM_NUMBER:
  case CARD_ITEM_DROPDOWN:
  case CARD_ITEM_INPUT:
    requires_value = 1;
    break;
  default:
    break;
  }
  return requires_value
             ? (mutation->fields & MUTATION_VALUE) != 0 &&
                   mutation->value[0] != '\0'
             : (mutation->fields & MUTATION_VALUE) == 0;
}

static int server_button_mutation_shape(const ServerMutation *mutation) {
  if (!mutation || !mutation->button_id[0])
    return 0;
  if (mutation->fields &
      ~(MUTATION_KIND | MUTATION_BUTTON | MUTATION_ENABLED |
        MUTATION_CONFIRMED))
    return 0;
  if (strcmp(mutation->button_id, "reset") == 0 ||
      strcmp(mutation->button_id, "emergency-override") == 0)
    return mutation->confirmed &&
           (mutation->fields & MUTATION_CONFIRMED) != 0 &&
           (mutation->fields & MUTATION_ENABLED) == 0;
  if ((mutation->fields & MUTATION_ENABLED) == 0 ||
      (mutation->fields & MUTATION_CONFIRMED) != 0)
    return 0;
  return 1;
}

static int mutation_fields_are(const ServerMutation *mutation,
                               unsigned allowed) {
  return mutation &&
         (mutation->fields & ~allowed) == 0;
}

static int valid_profile_name(const char *value) {
  if (!value || !value[0] || strlen(value) >= 64)
    return 0;
  if (!((value[0] >= 'a' && value[0] <= 'z') ||
        (value[0] >= 'A' && value[0] <= 'Z') ||
        (value[0] >= '0' && value[0] <= '9')))
    return 0;
  for (const unsigned char *cursor = (const unsigned char *)value + 1;
       *cursor; cursor++)
    if (!((*cursor >= 'a' && *cursor <= 'z') ||
          (*cursor >= 'A' && *cursor <= 'Z') ||
          (*cursor >= '0' && *cursor <= '9') || *cursor == '.' ||
          *cursor == '_' || *cursor == '-'))
      return 0;
  return strcmp(value, ".") != 0 && strcmp(value, "..") != 0;
}

static int valid_process_name(const char *value) {
  if (!value || !value[0] || strlen(value) >= 96)
    return 0;
  for (const unsigned char *cursor = (const unsigned char *)value;
       *cursor; cursor++)
    if (!((*cursor >= 'a' && *cursor <= 'z') ||
          (*cursor >= 'A' && *cursor <= 'Z') ||
          (*cursor >= '0' && *cursor <= '9') || *cursor == '.' ||
          *cursor == '_' || *cursor == '-'))
      return 0;
  return 1;
}

static int valid_cpu_name(const char *value) {
  if (!value || !value[0])
    return 0;
  if (strcmp(value, "all") == 0)
    return 1;
  char *end = NULL;
  errno = 0;
  long cpu = strtol(value, &end, 10);
  return end != value && !*end && errno != ERANGE &&
         cpu >= 0 && cpu <= 2047;
}

static int valid_dry_target(const char *target) {
  static const char *const allowed[] = {
      "NET_APPLY_PRESET stock",
      "NET_APPLY_PRESET balanced",
      "NET_APPLY_PRESET throughput",
      "SET_DYNAMIC_EPP 0",
      "SET_DYNAMIC_EPP 1",
      "SET_DMA_LATENCY 0",
      "SET_DMA_LATENCY 1",
      "UNIT_BOOT_ENABLE 0",
      "UNIT_BOOT_ENABLE 1",
      "mode cache",
      "mode frequency",
      "mode dual",
      "mode reset",
      "PROFILE load",
      "PROC_RULE apply",
      "EMERGENCY OVERRIDE"};
  if (!target)
    return 0;
  for (size_t index = 0; index < sizeof(allowed) / sizeof(allowed[0]);
       index++)
    if (strcmp(target, allowed[index]) == 0)
      return 1;
  return 0;
}

static int send_structured_command(const char *command) {
  modelSTATE model;
  model_init(&model, server_model_request, NULL);
  char response[IPC_RESPONSE_MAX] = {0};
  return model_send(&model, command, response, sizeof(response));
}

static int apply_structured_mutation(const ServerMutation *mutation) {
  if (!mutation)
    return ERR_INVALID_ARGS;
  char command[256] = {0};
  const unsigned common = MUTATION_KIND;
  if (strcmp(mutation->kind, "profile") == 0) {
    if (strcmp(mutation->action, "purge") == 0) {
      if (!mutation_fields_are(mutation, common | MUTATION_ACTION) ||
          mutation->name[0])
        return ERR_SYNTAX;
      printf_sn(command, sizeof(command), "PROFILE purge");
    } else {
      static const char *const actions[] = {
          "save", "load", "delete", "overwrite", "backup"};
      int allowed = 0;
      for (size_t index = 0;
           index < sizeof(actions) / sizeof(actions[0]); index++)
        allowed |= strcmp(mutation->action, actions[index]) == 0;
      if (!allowed || !valid_profile_name(mutation->name) ||
          !mutation_fields_are(mutation,
                               common | MUTATION_ACTION | MUTATION_NAME))
        return ERR_SYNTAX;
      int length = printf_sn(command, sizeof(command), "PROFILE %s %s",
                             mutation->action, mutation->name);
      if (length <= 0 || (size_t)length >= sizeof(command))
        return ERR_LONG;
    }
    return send_structured_command(command);
  }
  if (strcmp(mutation->kind, "process_rule") == 0) {
    if (!valid_process_name(mutation->process))
      return ERR_SYNTAX;
    if (strcmp(mutation->action, "add") == 0) {
      if ((strcmp(mutation->route, "cache") != 0 &&
           strcmp(mutation->route, "frequency") != 0) ||
          !mutation_fields_are(mutation,
                               common | MUTATION_ACTION | MUTATION_PROCESS |
                                   MUTATION_ROUTE))
        return ERR_SYNTAX;
      int length = printf_sn(command, sizeof(command),
                             "PROC_RULE add %s %s", mutation->process,
                             mutation->route);
      if (length <= 0 || (size_t)length >= sizeof(command))
        return ERR_LONG;
    } else if (strcmp(mutation->action, "remove") == 0) {
      if (mutation->route[0] ||
          !mutation_fields_are(
              mutation, common | MUTATION_ACTION | MUTATION_PROCESS))
        return ERR_SYNTAX;
      int length = printf_sn(command, sizeof(command),
                             "PROC_RULE remove %s", mutation->process);
      if (length <= 0 || (size_t)length >= sizeof(command))
        return ERR_LONG;
    } else {
      return ERR_SYNTAX;
    }
    return send_structured_command(command);
  }
  if (strcmp(mutation->kind, "floor") == 0) {
    if (!valid_cpu_name(mutation->cpu) || mutation->khz < 1 ||
        mutation->khz > 10000000 ||
        !mutation_fields_are(mutation,
                             common | MUTATION_CPU | MUTATION_KHZ))
      return ERR_SYNTAX;
    int length = printf_sn(command, sizeof(command), "SET_FLOOR_FREQ %s %d",
                           mutation->cpu, mutation->khz);
    if (length <= 0 || (size_t)length >= sizeof(command))
      return ERR_LONG;
    return send_structured_command(command);
  }
  if (strcmp(mutation->kind, "dry_run") == 0) {
    if (!valid_dry_target(mutation->target) ||
        !mutation_fields_are(mutation, common | MUTATION_TARGET))
      return ERR_SYNTAX;
    int length = printf_sn(command, sizeof(command), "DRY_RUN %s",
                           mutation->target);
    if (length <= 0 || (size_t)length >= sizeof(command))
      return ERR_LONG;
    return send_structured_command(command);
  }
  return ERR_SYNTAX;
}

static int apply_mutation(const ServerMutation *mutation) {
  if (!mutation)
    return ERR_INVALID_ARGS;
  if (strcmp(mutation->kind, "profile") == 0 ||
      strcmp(mutation->kind, "process_rule") == 0 ||
      strcmp(mutation->kind, "floor") == 0 ||
      strcmp(mutation->kind, "dry_run") == 0)
    return apply_structured_mutation(mutation);
  modelSTATE model;
  model_init(&model, server_model_request, NULL);

  if (strcmp(mutation->kind, "card") == 0) {
    if (!server_card_item_allowed(mutation->card_id, mutation->item_id))
      return ERR_PERMISSION;
    const cardSPEC *card =
        cards_find(&g_server.cards, mutation->card_id);
    if (!card)
      return ERR_SYNTAX;
    const cardITEM *item = NULL;
    for (size_t index = 0; index < card->item_count; index++) {
      if (strcmp(card->items[index].id, mutation->item_id) == 0) {
        item = &card->items[index];
        break;
      }
    }
    if (!item || !item->backend_ready)
      return ERR_UNSUPPORTED;
    if (!server_card_mutation_shape(mutation, item))
      return ERR_SYNTAX;
    const char *value =
        (mutation->fields & MUTATION_VALUE) ? mutation->value : NULL;
    return cards_apply_item(card, item, &model, value,
                            mutation->confirmed);
  }

  if (!server_button_allowed(mutation->button_id))
    return ERR_PERMISSION;
  if (!server_button_mutation_shape(mutation))
    return ERR_SYNTAX;
  const buttonSPEC *button = button_find(mutation->button_id);
  if (!button || !button->backend_ready)
    return ERR_UNSUPPORTED;
  return button_execute(button, &model, mutation->enabled,
                        mutation->confirmed);
}

static int mutation_response(sessionTLS *ssl, const ServerMutation *mutation) {
  int result = apply_mutation(mutation);
  if (result == ERR_TIMEOUT || result == ERR_UNCERTAIN) {
    const char *body = "{\"error\":\"outcome uncertain; not replayed\"}";
    return server_send_response(ssl, 202, "Accepted",
                                "application/json", body);
  }
  if (result != ERR_SUCCESS) {
    char escaped[128];
    const char *message = strerror(-result);
    if (!message)
      message = "action rejected";
    if (server_json_escape(escaped, sizeof(escaped), message) < 0)
      return ERR_LONG;
    char body[256];
    int length =
        printf_sn(body, sizeof(body), "{\"error\":\"%s\",\"code\":%d}",
                  escaped, result);
    if (length <= 0 || (size_t)length >= sizeof(body))
      return ERR_LONG;
    return server_send_response(ssl, 409, "Conflict",
                                "application/json", body);
  }
  return server_send_response(ssl, 200, "OK", "application/json",
                              "{\"applied\":true}");
}

static int stream_events(sessionTLS *ssl) {
  static const char headers[] =
      "HTTP/1.1 200 OK\r\n"
      "Content-Type: text/event-stream\r\n"
      "Cache-Control: no-cache\r\n"
      "Connection: close\r\n\r\n";
  if (ssl_write_all(ssl, headers, sizeof(headers) - 1) != ERR_SUCCESS)
    return ERR_IO;
  int fd = ipc_open_subscription("STATUS", IPC_CONNECT_TIMEOUT_MS);
  if (fd < 0)
    return ssl_write_all(ssl, "event: error\ndata: {\"error\":\"offline\"}\n\n",
                         sizeof("event: error\ndata: "
                                "{\"error\":\"offline\"}\n\n") -
                             1);

  long long started = 0;
  (void)monotonic_ms(&started);
  int events = 0;
  char frame[IPC_RESPONSE_MAX];
  while (server_running() && events < SERVER_MAX_SSE_EVENTS) {
    long long now = 0;
    if (monotonic_ms(&now) != 0 ||
        now - started >= SERVER_SSE_DURATION_MS)
      break;
    int read = ipc_read_frame(fd, frame, sizeof(frame),
                              SERVER_SSE_IDLE_TIMEOUT_MS);
    if (read != ERR_SUCCESS) {
      if (read == ERR_TIMEOUT || read == ERR_IPC) {
        if (ssl_write_all(ssl, ": keepalive\n\n",
                          sizeof(": keepalive\n\n") - 1) != ERR_SUCCESS)
          break;
        continue;
      }
      break;
    }
    char escaped[IPC_RESPONSE_MAX];
    if (server_json_escape(escaped, sizeof(escaped), frame) < 0)
      break;
    char event[IPC_RESPONSE_MAX + 128];
    int length = printf_sn(event, sizeof(event),
                           "event: status\ndata: \"%s\"\n\n", escaped);
    if (length <= 0 || (size_t)length >= sizeof(event) ||
        ssl_write_all(ssl, event, (size_t)length) != ERR_SUCCESS)
      break;
    events++;
  }
  close(fd);
  return ERR_SUCCESS;
}

static int handle_request(sessionTLS *ssl) {
  ServerRequest request;
  int rc = server_read_request(ssl, &request);
  if (rc != ERR_SUCCESS) {
    return server_send_json_error(ssl, 400, "Bad Request",
                                  "Malformed or oversized request");
  }
  if (!token_matches(request.authorization))
    return server_send_json_error(ssl, 401, "Unauthorized",
                                  "Valid backend bearer token required");
  if (!host_allowed(request.host) || !origin_allowed(request.origin))
    return server_send_json_error(ssl, 403, "Forbidden",
                                  "Host or Origin is not permitted");

  if (strcmp(request.method, "GET") == 0 &&
      strcmp(request.target, "/api/v1/state") == 0) {
    modelSTATE model;
    model_init(&model, server_model_request, NULL);
    char body[IPC_RESPONSE_MAX];
    int length = state_json(&model, body, sizeof(body));
    if (length < 0 || (size_t)length >= sizeof(body))
      return server_send_json_error(ssl, 500, "Internal Server Error",
                                    "State serialization failed");
    return server_send_response(ssl, 200, "OK", "application/json", body);
  }

  if (strcmp(request.method, "GET") == 0 &&
      strcmp(request.target, "/api/v1/events") == 0)
    return stream_events(ssl);

  if (strcmp(request.method, "POST") == 0 &&
      strcmp(request.target, "/api/v1/mutations") == 0) {
    if (strcasecmp(request.content_type, "application/json") != 0 ||
        request.content_length == 0)
      return server_send_json_error(ssl, 415, "Unsupported Media Type",
                                    "JSON request required");
    ServerMutation mutation;
    rc = parse_mutation(request.body, &mutation);
    if (rc != ERR_SUCCESS)
      return server_send_json_error(ssl, 400, "Bad Request",
                                    "Invalid mutation payload");
    return mutation_response(ssl, &mutation);
  }

  return server_send_json_error(ssl, 404, "Not Found",
                                "Route is not available");
}

static void *server_worker(void *userdata) {
  (void)userdata;
  while (1) {
    ServerJob job = server_job_pop();
    if (job.fd < 0)
      break;
    (void)socket_deadlines(job.fd, SERVER_HANDSHAKE_TIMEOUT_MS);
    sessionTLS *ssl = session_tls_new(g_server.ssl_context, job.fd);
    if (!ssl || ssl_accept_bounded(ssl, job.fd) != ERR_SUCCESS) {
      if (ssl)
        session_tls_free(ssl);
      close(job.fd);
      server_job_done(job.fd);
      continue;
    }
    (void)handle_request(ssl);
    session_tls_shutdown(ssl);
    session_tls_free(ssl);
    close(job.fd);
    server_job_done(job.fd);
  }
  return NULL;
}

static int load_token(const char *path) {
  if (!path || !path[0])
    return ERR_CONF;
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return ERR_IO;
  struct stat info;
  if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) ||
      (info.st_mode & 0077) != 0) {
    close(fd);
    return ERR_PERMISSION;
  }
  ssize_t length =
      read(fd, g_server.token, sizeof(g_server.token) - 1);
  close(fd);
  while (length > 0 &&
         (g_server.token[length - 1] == '\n' ||
          g_server.token[length - 1] == '\r'))
    length--;
  if (length < 16 || length >= (ssize_t)sizeof(g_server.token))
    return ERR_CONF;
  g_server.token[length] = '\0';
  g_server.token_length = (size_t)length;
  return ERR_SUCCESS;
}

static int bind_listener(const ServerConfig *config) {
  int family = AF_INET;
  struct sockaddr_in address4;
  struct sockaddr_in6 address6;
  struct sockaddr *address = NULL;
  socklen_t address_length = 0;
  if (inet_pton(AF_INET, config->address, &address4.sin_addr) == 1) {
    if ((ntohl(address4.sin_addr.s_addr) >> 24) != 127)
      return ERR_PERMISSION;
    memset(&address4, 0, sizeof(address4));
    address4.sin_family = AF_INET;
    (void)inet_pton(AF_INET, config->address, &address4.sin_addr);
    address4.sin_port = htons((unsigned short)config->port);
    address = (struct sockaddr *)&address4;
    address_length = sizeof(address4);
  } else if (inet_pton(AF_INET6, config->address, &address6.sin6_addr) ==
             1) {
    if (!IN6_IS_ADDR_LOOPBACK(&address6.sin6_addr))
      return ERR_PERMISSION;
    family = AF_INET6;
    memset(&address6, 0, sizeof(address6));
    address6.sin6_family = AF_INET6;
    (void)inet_pton(AF_INET6, config->address, &address6.sin6_addr);
    address6.sin6_port = htons((unsigned short)config->port);
    address = (struct sockaddr *)&address6;
    address_length = sizeof(address6);
  } else {
    return ERR_SYNTAX;
  }
  if (config->port <= 0 || config->port > 65535)
    return ERR_SYNTAX;

  int fd = socket(family, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  if (fd < 0)
    return ERR_SOCKET;
  int enabled = 1;
  (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &enabled,
                   sizeof(enabled));
  if (bind(fd, address, address_length) != 0 || listen(fd, 32) != 0) {
    close(fd);
    return ERR_BIND;
  }
  return fd;
}

int server_start(const ServerConfig *config) {
  if (!config)
    return ERR_INVALID_ARGS;
  if (signal(SIGPIPE, SIG_IGN) == SIG_ERR)
    return ERR_IO;
  session_lock(g_server.state_mutex);
  if (server_running()) {
    session_unlock(g_server.state_mutex);
    return ERR_STATUS;
  }
  session_unlock(g_server.state_mutex);

  g_server.config = *config;
  if (!config->enabled)
    return ERR_SUCCESS;
  if (config->address[0] == '\0' || config->port <= 0 ||
      !config->tls_cert[0] || !config->tls_key[0] ||
      !config->token_file[0])
    return ERR_CONF;
  if (load_token(config->token_file) != ERR_SUCCESS)
    return ERR_PERMISSION;

  sessionTLS_CTX *context =
      session_tls_ctx_new(config->tls_cert, config->tls_key);
  if (!context)
    return ERR_CONF;

  int listen_fd = bind_listener(config);
  if (listen_fd < 0) {
    session_tls_ctx_free(context);
    return listen_fd;
  }

  cards_init(&g_server.cards);
  g_server.cards_initialized = 1;
  g_server.ssl_context = context;
  g_server.listen_fd = listen_fd;
  __atomic_store_n(&g_server.running, 1, __ATOMIC_RELEASE);
  g_server.active_connections = 0;
  g_server.listener = session_thread_start(server_listener, NULL);
  if (!g_server.listener) {
    __atomic_store_n(&g_server.running, 0, __ATOMIC_RELEASE);
    close(listen_fd);
    g_server.listen_fd = -1;
    session_tls_ctx_free(context);
    g_server.ssl_context = NULL;
    cards_shutdown(&g_server.cards);
    g_server.cards_initialized = 0;
    return ERR_IO;
  }
  g_server.listener_started = 1;
  g_server.worker_count = 0;
  for (int index = 0; index < SERVER_WORKER_COUNT; index++) {
    g_server.workers[index] = session_thread_start(server_worker, NULL);
    if (!g_server.workers[index]) {
      server_stop();
      return ERR_IO;
    }
    g_server.worker_count++;
  }
  return ERR_SUCCESS;
}

int server_reload(const ServerConfig *config) {
  server_stop();
  return server_start(config);
}

void server_stop(void) {
  session_lock(g_server.state_mutex);
  int running = server_running();
  __atomic_store_n(&g_server.running, 0, __ATOMIC_RELEASE);
  int listen_fd = g_server.listen_fd;
  g_server.listen_fd = -1;
  session_unlock(g_server.state_mutex);
  if (!running && !g_server.ssl_context)
    return;

  if (listen_fd >= 0)
    close(listen_fd);
  session_lock(g_server.queue.mutex);
  for (int index = 0; index < SERVER_CONNECTION_LIMIT; index++) {
    if (g_server.active_fds[index] >= 0) {
      shutdown(g_server.active_fds[index], SHUT_RDWR);
    }
  }
  session_cond_broadcast(g_server.queue.ready);
  session_unlock(g_server.queue.mutex);

  if (running) {
    if (g_server.listener_started) {
      session_thread_join(g_server.listener);
      g_server.listener = NULL;
    }
    for (int index = 0; index < g_server.worker_count; index++) {
      session_thread_join(g_server.workers[index]);
      g_server.workers[index] = NULL;
    }
  }
  g_server.listener_started = 0;
  g_server.worker_count = 0;
  while (g_server.queue.count > 0) {
    int fd = g_server.queue.jobs[g_server.queue.head].fd;
    g_server.queue.head =
        (g_server.queue.head + 1) % SERVER_QUEUE_CAPACITY;
    g_server.queue.count--;
    close(fd);
    server_job_done(fd);
  }
  if (g_server.ssl_context)
    session_tls_ctx_free(g_server.ssl_context);
  g_server.ssl_context = NULL;
  if (g_server.cards_initialized) {
    cards_shutdown(&g_server.cards);
    g_server.cards_initialized = 0;
  }
  memset(g_server.token, 0, sizeof(g_server.token));
  g_server.token_length = 0;
}

int server_config_snapshot(ServerConfig *out);

static void server_state_init(void) __attribute__((constructor));
static void server_state_init(void) {
  memset(&g_server, 0, sizeof(g_server));
  g_server.listen_fd = -1;
  for (int index = 0; index < SERVER_CONNECTION_LIMIT; index++)
    g_server.active_fds[index] = -1;
  g_server.listener_started = 0;
  g_server.worker_count = 0;
  g_server.state_mutex = session_lock_new();
  g_server.queue.mutex = session_lock_new();
  g_server.queue.ready = session_cond_new();
}

static void server_state_destroy(void) __attribute__((destructor));
static void server_state_destroy(void) {
  server_stop();
  session_cond_free(g_server.queue.ready);
  g_server.queue.ready = NULL;
  session_lock_free(g_server.queue.mutex);
  g_server.queue.mutex = NULL;
  session_lock_free(g_server.state_mutex);
  g_server.state_mutex = NULL;
}
