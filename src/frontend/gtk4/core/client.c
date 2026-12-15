#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "client.h"

#include "error.h"
#include "cards.h"
#include "libc.h"

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

extern int socket_send(const char *cmd, char *response, size_t resp_len);

typedef struct clientJOB clientJOB;

struct clientJOB {
  clientJOB_KIND kind;
  int operation_id;
  int error;
  unsigned refresh_flags;
  const cardSPEC *card;
  const cardITEM *item;
  const buttonSPEC *button;
  char command[IPC_FRAME_MAX];
  char value[256];
  char response[IPC_RESPONSE_MAX];
  const cardREGISTRY *registry;
  cardPAGE page;
  clientPAGE_SNAPSHOT *page_snapshot;
  desktopSTATE desktop;
  bool enabled;
  bool confirmed;
  clientJOB_CALLBACK callback;
  void *userdata;
  modelSTATE model;
  clientJOB *next;
};

struct guiIPC {
  modelSTATE model;
  modelSTATE worker_model;
  themePREFS prefs;
  bool aod_reboot_pending;
  clientCHANGE_CALLBACK changed;
  void *changed_userdata;
  pthread_t worker;
  pthread_mutex_t mutex;
  pthread_cond_t condition;
  bool worker_started;
  bool shutdown;
  size_t pending;
  clientJOB *queue_head;
  clientJOB *queue_tail;
  clientJOB *complete_head;
  clientJOB *complete_tail;
  desktopSESSION desktop_session;
};

static int client_request(void *context, const char *command, char *response,
                       size_t response_size) {
  (void)context;
  return socket_send(command, response, response_size);
}

static unsigned clamp_unsigned(unsigned value, unsigned minimum,
                               unsigned maximum) {
  if (value < minimum)
    return minimum;
  if (value > maximum)
    return maximum;
  return value;
}

static void client_notify_changed(guiIPC *ipc) {
  if (ipc && ipc->changed)
    ipc->changed(ipc, ipc->changed_userdata);
}

static void client_job_append(clientJOB **head, clientJOB **tail, clientJOB *job) {
  if (*tail)
    (*tail)->next = job;
  else
    *head = job;
  *tail = job;
}

static clientJOB *client_job_take(clientJOB **head, clientJOB **tail) {
  clientJOB *job = *head;
  if (!job)
    return NULL;
  *head = job->next;
  if (!*head)
    *tail = NULL;
  job->next = NULL;
  return job;
}

static void *client_worker_main(void *userdata) {
  guiIPC *ipc = userdata;
  for (;;) {
    pthread_mutex_lock(&ipc->mutex);
    while (!ipc->shutdown && !ipc->queue_head)
      pthread_cond_wait(&ipc->condition, &ipc->mutex);
    if (ipc->shutdown) {
      pthread_mutex_unlock(&ipc->mutex);
      return NULL;
    }
    clientJOB *job =
        client_job_take(&ipc->queue_head, &ipc->queue_tail);
    pthread_mutex_unlock(&ipc->mutex);
    if (!job)
      continue;

    switch (job->kind) {
    case CLIENT_JOB_REFRESH:
      job->error = model_refresh_tiered(
          &ipc->worker_model,
          job->refresh_flags ? job->refresh_flags : MODEL_REFRESH_FULL);
      break;
    case CLIENT_JOB_CARD:
      job->error =
          cards_apply_item(job->card, job->item, &ipc->worker_model,
                           job->value, job->confirmed ? 1 : 0);
      if (job->error == ERR_SUCCESS)
        model_invalidate_cache(&ipc->worker_model);
      break;
    case CLIENT_JOB_BUTTON:
      job->error =
          button_execute(job->button, &ipc->worker_model,
                         job->enabled ? 1 : 0, job->confirmed ? 1 : 0);
      if (job->error == ERR_SUCCESS)
        model_invalidate_cache(&ipc->worker_model);
      break;
    case CLIENT_JOB_COMMAND:
      job->error =
          model_send(&ipc->worker_model, job->command, job->response,
                     sizeof(job->response));
      break;
    case CLIENT_JOB_DESKTOP:
      job->error =
          desktop_session_apply(&ipc->desktop_session, &job->desktop);
      break;
    case CLIENT_JOB_PAGE:
      job->error = ERR_SUCCESS;
      job->page_snapshot->page = job->page;
      job->page_snapshot->card_count =
          (size_t)cards_page_count(job->registry, job->page);
      if (job->page_snapshot->card_count > CARD_MAX_BUILTINS) {
        job->page_snapshot->card_count = CARD_MAX_BUILTINS;
        job->error = ERR_LONG;
      }
      for (size_t index = 0; index < job->page_snapshot->card_count;
           index++) {
        const cardSPEC *card =
            cards_page_at(job->registry, job->page, index);
        clientCARD_SNAPSHOT *snapshot =
            &job->page_snapshot->cards[index];
        if (!card) {
          job->error = ERR_INVALID_ARGS;
          continue;
        }
        snprintf(snapshot->card_id, sizeof(snapshot->card_id), "%s",
                 card->id);
        const int result =
            cards_populate(card, &ipc->worker_model, snapshot->values,
                           CARD_MAX_VALUES, &snapshot->value_count);
        if (result != ERR_SUCCESS)
          job->error = result;
      }
      break;
    }
    job->model = ipc->worker_model;

    pthread_mutex_lock(&ipc->mutex);
    client_job_append(&ipc->complete_head, &ipc->complete_tail, job);
    pthread_mutex_unlock(&ipc->mutex);
  }
}

static bool client_queue_job(guiIPC *ipc, clientJOB *job) {
  if (!job)
    return false;
  if (!ipc || !ipc->worker_started) {
    free(job->page_snapshot);
    free(job);
    return false;
  }
  pthread_mutex_lock(&ipc->mutex);
  if (ipc->shutdown || ipc->pending >= 32) {
    pthread_mutex_unlock(&ipc->mutex);
    free(job->page_snapshot);
    free(job);
    return false;
  }
  ipc->pending++;
  client_job_append(&ipc->queue_head, &ipc->queue_tail, job);
  pthread_cond_signal(&ipc->condition);
  pthread_mutex_unlock(&ipc->mutex);
  return true;
}

static int client_config_directory(char *out, size_t out_size) {
  if (!out || out_size == 0)
    return ERR_INVALID_ARGS;
  const char *base = getenv("XDG_CONFIG_HOME");
  if (base && base[0]) {
    int length = snprintf(out, out_size, "%s/x3d-toggle", base);
    return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
  }
  const char *home = getenv("HOME");
  if (!home || !home[0])
    return ERR_MISSING;
  int length = snprintf(out, out_size, "%s/.config/x3d-toggle", home);
  return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
}

static int client_theme_path(char *out, size_t out_size) {
  char directory[PATH_MAX];
  int rc = client_config_directory(directory, sizeof(directory));
  if (rc != ERR_SUCCESS)
    return rc;
  int length = snprintf(out, out_size, "%s/gui.conf", directory);
  return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
}

static int client_legacy_theme_path(char *out, size_t out_size) {
  char directory[PATH_MAX];
  int rc = client_config_directory(directory, sizeof(directory));
  if (rc != ERR_SUCCESS)
    return rc;
  int length = snprintf(out, out_size, "%s/gtk.conf", directory);
  return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
}

static int client_ensure_directory(const char *path) {
  if (!path || !path[0])
    return ERR_INVALID_ARGS;
  if (mkdir(path, 0700) == 0)
    return ERR_SUCCESS;
  if (errno == EEXIST) {
    struct stat info;
    if (lstat(path, &info) == 0 && S_ISDIR(info.st_mode))
      return ERR_SUCCESS;
  }
  return ERR_IO;
}

static int client_ensure_config_directory(char *directory, size_t size) {
  int rc = client_config_directory(directory, size);
  if (rc != ERR_SUCCESS)
    return rc;
  char *separator = strrchr(directory, '/');
  if (separator) {
    *separator = '\0';
    rc = client_ensure_directory(directory);
    *separator = '/';
    if (rc != ERR_SUCCESS)
      return rc;
  }
  return client_ensure_directory(directory);
}

guiIPC *client_new(void) {
  guiIPC *ipc = calloc(1, sizeof(*ipc));
  if (!ipc)
    return NULL;
  model_init(&ipc->model, client_request, ipc);
  model_init(&ipc->worker_model, client_request, ipc);
  desktop_session_init(&ipc->desktop_session);
  if (pthread_mutex_init(&ipc->mutex, NULL) != 0) {
    free(ipc);
    return NULL;
  }
  // cppcheck-suppress nullPointer
  if (pthread_cond_init(&ipc->condition, NULL) != 0) {
    pthread_mutex_destroy(&ipc->mutex);
    free(ipc);
    return NULL;
  }
  if (pthread_create(&ipc->worker, NULL, client_worker_main, ipc) != 0) {
    pthread_cond_destroy(&ipc->condition);
    pthread_mutex_destroy(&ipc->mutex);
    free(ipc);
    return NULL;
  }
  ipc->worker_started = true;
  client_load_theme_prefs(&ipc->prefs);
  return ipc;
}

void client_free(guiIPC *ipc) {
  if (!ipc)
    return;
  if (!ipc->worker_started) {
    free(ipc);
    return;
  }
  pthread_mutex_lock(&ipc->mutex);
  ipc->shutdown = true;
  pthread_cond_broadcast(&ipc->condition);
  pthread_mutex_unlock(&ipc->mutex);
  struct timespec deadline;
  clock_gettime(CLOCK_REALTIME, &deadline);
  deadline.tv_sec += 2;
  if (pthread_timedjoin_np(ipc->worker, NULL, &deadline) != 0) {
    pthread_detach(ipc->worker);
    return;
  }
  clientJOB *job;
  while ((job = client_job_take(&ipc->queue_head, &ipc->queue_tail))) {
    free(job->page_snapshot);
    free(job);
  }
  while ((job =
              client_job_take(&ipc->complete_head, &ipc->complete_tail))) {
    free(job->page_snapshot);
    free(job);
  }
  desktop_session_shutdown(&ipc->desktop_session);
  pthread_cond_destroy(&ipc->condition);
  pthread_mutex_destroy(&ipc->mutex);
  free(ipc);
}

modelSTATE *client_model(guiIPC *ipc) { return ipc ? &ipc->model : NULL; }

const modelSTATE *client_model_const(const guiIPC *ipc) {
  return ipc ? &ipc->model : NULL;
}

void client_set_request(guiIPC *ipc, modelREQUEST request, void *context) {
  if (!ipc)
    return;
  model_init(&ipc->worker_model, request, context);
  model_init(&ipc->model, request, context);
}

bool client_uses_live_socket(const guiIPC *ipc) {
  return ipc != NULL && ipc->model.request == client_request;
}

int client_refresh(guiIPC *ipc) {
  if (!ipc)
    return ERR_INVALID_ARGS;
  return client_queue_refresh(ipc, NULL, NULL) ? ERR_SUCCESS : ERR_TIMEOUT;
}

bool client_queue_refresh(guiIPC *ipc, clientJOB_CALLBACK callback, void *userdata) {
  clientJOB *job = calloc(1, sizeof(*job));
  if (!job)
    return false;
  job->kind = CLIENT_JOB_REFRESH;
  job->refresh_flags = MODEL_REFRESH_FULL;
  job->callback = callback;
  job->userdata = userdata;
  return client_queue_job(ipc, job);
}

bool client_queue_poll(guiIPC *ipc, clientJOB_CALLBACK callback, void *userdata) {
  clientJOB *job = calloc(1, sizeof(*job));
  if (!job)
    return false;
  job->kind = CLIENT_JOB_REFRESH;
  job->refresh_flags = MODEL_REFRESH_LIVE;
  job->callback = callback;
  job->userdata = userdata;
  return client_queue_job(ipc, job);
}

bool client_queue_card(guiIPC *ipc, const cardSPEC *card, const cardITEM *item,
                    const char *value, bool confirmed,
                    clientJOB_CALLBACK callback, void *userdata) {
  if (!card || !item ||
      (value && strlen(value) >= sizeof(((clientJOB *)0)->value)))
    return false;
  clientJOB *job = calloc(1, sizeof(*job));
  if (!job)
    return false;
  job->kind = CLIENT_JOB_CARD;
  job->card = card;
  job->item = item;
  job->operation_id =
      item >= card->items && item < card->items + card->item_count
          ? (int)(item - card->items)
          : -1;
  job->confirmed = confirmed;
  job->callback = callback;
  job->userdata = userdata;
  if (value)
    memcpy(job->value, value, strlen(value) + 1);
  return client_queue_job(ipc, job);
}

bool client_queue_button(guiIPC *ipc, const buttonSPEC *button, bool enabled,
                      bool confirmed, clientJOB_CALLBACK callback,
                      void *userdata) {
  if (!button)
    return false;
  clientJOB *job = calloc(1, sizeof(*job));
  if (!job)
    return false;
  job->kind = CLIENT_JOB_BUTTON;
  job->button = button;
  job->enabled = enabled;
  job->confirmed = confirmed;
  job->callback = callback;
  job->userdata = userdata;
  return client_queue_job(ipc, job);
}

bool client_queue_command(guiIPC *ipc, int operation_id, const char *command,
                       clientJOB_CALLBACK callback, void *userdata) {
  if (!command || strlen(command) >= IPC_FRAME_MAX)
    return false;
  clientJOB *job = calloc(1, sizeof(*job));
  if (!job)
    return false;
  job->kind = CLIENT_JOB_COMMAND;
  job->operation_id = operation_id;
  job->callback = callback;
  job->userdata = userdata;
  memcpy(job->command, command, strlen(command) + 1);
  return client_queue_job(ipc, job);
}

bool client_queue_desktop(guiIPC *ipc, clientJOB_CALLBACK callback,
                       void *userdata) {
  if (!ipc || !ipc->model.desktop.valid)
    return false;
  clientJOB *job = calloc(1, sizeof(*job));
  if (!job)
    return false;
  job->kind = CLIENT_JOB_DESKTOP;
  job->desktop = ipc->model.desktop;
  job->callback = callback;
  job->userdata = userdata;
  return client_queue_job(ipc, job);
}

bool client_queue_page(guiIPC *ipc, const cardREGISTRY *registry,
                       cardPAGE page, clientJOB_CALLBACK callback,
                       void *userdata) {
  if (!ipc || !registry || page < CARD_PAGE_DASHBOARD ||
      page >= CARD_PAGE_COUNT)
    return false;
  clientJOB *job = calloc(1, sizeof(*job));
  if (!job)
    return false;
  job->page_snapshot = calloc(1, sizeof(*job->page_snapshot));
  if (!job->page_snapshot) {
    free(job);
    return false;
  }
  job->kind = CLIENT_JOB_PAGE;
  job->registry = registry;
  job->page = page;
  job->callback = callback;
  job->userdata = userdata;
  return client_queue_job(ipc, job);
}

size_t client_pump(guiIPC *ipc) {
  if (!ipc)
    return 0;
  pthread_mutex_lock(&ipc->mutex);
  clientJOB *head = ipc->complete_head;
  ipc->complete_head = NULL;
  ipc->complete_tail = NULL;
  pthread_mutex_unlock(&ipc->mutex);
  size_t count = 0;
  while (head) {
    clientJOB *job = head;
    head = job->next;
    job->next = NULL;
    if (job->kind == CLIENT_JOB_REFRESH) {
      job->model.request = ipc->model.request;
      job->model.request_context = ipc->model.request_context;
      ipc->model = job->model;
      client_notify_changed(ipc);
    }
    clientJOB_RESULT result = {
        .kind = job->kind,
        .operation_id = job->operation_id,
        .error = job->error,
        .page_snapshot = job->page_snapshot,
        .userdata = job->userdata,
    };
    memcpy(result.response, job->response, sizeof(result.response));
    if (job->callback)
      job->callback(&result, job->userdata);
    pthread_mutex_lock(&ipc->mutex);
    if (ipc->pending)
      ipc->pending--;
    pthread_mutex_unlock(&ipc->mutex);
    free(job->page_snapshot);
    free(job);
    count++;
  }
  return count;
}

bool client_busy(const guiIPC *ipc) {
  if (!ipc)
    return false;
  pthread_mutex_lock((pthread_mutex_t *)&ipc->mutex);
  const bool busy = ipc->pending != 0;
  pthread_mutex_unlock((pthread_mutex_t *)&ipc->mutex);
  return busy;
}

void client_set_change_callback(guiIPC *ipc, clientCHANGE_CALLBACK callback,
                             void *userdata) {
  if (!ipc)
    return;
  ipc->changed = callback;
  ipc->changed_userdata = userdata;
}

uint64_t client_get_caps(const guiIPC *ipc) {
  return ipc ? ipc->model.capabilities : 0;
}

bool client_get_force_unsupported(const guiIPC *ipc) {
  return ipc && ipc->model.force_unsupported;
}

bool client_get_adv_enabled(const guiIPC *ipc) {
  return ipc && ipc->model.advanced_enabled;
}

bool client_get_dev_enabled(const guiIPC *ipc) {
  return ipc && ipc->model.dev_enabled;
}

bool client_get_aod_supported(const guiIPC *ipc) {
  return ipc && ipc->model.aod_supported;
}

bool client_get_aod_reboot_pending(const guiIPC *ipc) {
  return ipc && ipc->aod_reboot_pending;
}

bool client_has_cap(const guiIPC *ipc, uint64_t cap_mask) {
  if (!ipc || cap_mask == 0 || ipc->model.force_unsupported)
    return true;
  return (ipc->model.capabilities & cap_mask) == cap_mask;
}

unsigned client_get_update_interval_ms(const guiIPC *ipc) {
  return ipc ? ipc->prefs.update_interval_ms : 500;
}

unsigned client_get_card_columns(const guiIPC *ipc) {
  return ipc ? clamp_unsigned(ipc->prefs.card_columns, 1, 4) : 2;
}

bool client_get_card_reposition(const guiIPC *ipc) {
  return ipc ? ipc->prefs.card_reposition : true;
}

void client_set_force_unsupported(guiIPC *ipc, bool force) {
  if (!ipc || ipc->model.force_unsupported == force)
    return;
  ipc->model.force_unsupported = force;
  client_notify_changed(ipc);
}

void client_set_adv_enabled(guiIPC *ipc, bool enabled) {
  if (!ipc || ipc->model.advanced_enabled == enabled)
    return;
  ipc->model.advanced_enabled = enabled;
  client_notify_changed(ipc);
}

void client_set_dev_enabled(guiIPC *ipc, bool enabled) {
  if (!ipc || ipc->model.dev_enabled == enabled)
    return;
  ipc->model.dev_enabled = enabled;
  client_notify_changed(ipc);
}

void client_set_aod_reboot_pending(guiIPC *ipc, bool pending) {
  if (!ipc || ipc->aod_reboot_pending == pending)
    return;
  ipc->aod_reboot_pending = pending;
  client_notify_changed(ipc);
}

void client_set_update_interval_ms(guiIPC *ipc, unsigned interval_ms) {
  if (!ipc)
    return;
  unsigned clamped = clamp_unsigned(interval_ms, 250, 5000);
  if (ipc->prefs.update_interval_ms == clamped)
    return;
  ipc->prefs.update_interval_ms = clamped;
  client_notify_changed(ipc);
}

void client_set_card_columns(guiIPC *ipc, unsigned columns) {
  if (!ipc)
    return;
  unsigned clamped = clamp_unsigned(columns, 1, 4);
  if (ipc->prefs.card_columns == clamped)
    return;
  ipc->prefs.card_columns = clamped;
  client_notify_changed(ipc);
}

void client_set_card_reposition(guiIPC *ipc, bool enabled) {
  if (!ipc || ipc->prefs.card_reposition == enabled)
    return;
  ipc->prefs.card_reposition = enabled;
  client_notify_changed(ipc);
}

static int client_parse_pref_int(const char *value, int minimum, int maximum,
                              int *out) {
  if (!value || !out)
    return 0;
  char *end = NULL;
  errno = 0;
  long parsed = strtol(value, &end, 10);
  if (end == value || *end != '\0' || errno == ERANGE || parsed < minimum ||
      parsed > maximum)
    return 0;
  *out = (int)parsed;
  return 1;
}

static void client_parse_theme_line(themePREFS *prefs, char *line) {
  char *separator = strchr(line, '=');
  if (!separator)
    return;
  *separator++ = '\0';
  int parsed = 0;
  if (strcmp(line, "THEME") == 0) {
    static const char *const themes[] = {
        "obsidian", "imperial", "lact", "light", "dark", "system"};
    for (size_t index = 0; index < sizeof(themes) / sizeof(themes[0]);
         index++) {
      if (strcmp(separator, themes[index]) == 0) {
        prefs->theme_index = (unsigned)index;
        break;
      }
    }
  } else if (strcmp(line, "COLOR_IDX") == 0 &&
             client_parse_pref_int(separator, 0, 5, &parsed)) {
    prefs->color_index = (unsigned)parsed;
  } else if (strcmp(line, "FONT_IDX") == 0 &&
             client_parse_pref_int(separator, 0, 4, &parsed)) {
    prefs->font_index = (unsigned)parsed;
  } else if (strcmp(line, "FONT_SIZE") == 0 &&
             client_parse_pref_int(separator, 9, 18, &parsed)) {
    prefs->font_size_pt = parsed;
  } else if (strcmp(line, "UPDATE_INTERVAL_MS") == 0 &&
             client_parse_pref_int(separator, 250, 5000, &parsed)) {
    prefs->update_interval_ms = (unsigned)parsed;
  } else if (strcmp(line, "CARD_COLUMNS") == 0 &&
             client_parse_pref_int(separator, 1, 4, &parsed)) {
    prefs->card_columns = (unsigned)parsed;
  } else if (strcmp(line, "CARD_REPOSITION") == 0 &&
             client_parse_pref_int(separator, 0, 1, &parsed)) {
    prefs->card_reposition = (parsed != 0);
  }
}

static void client_load_theme_file(themePREFS *prefs, const char *path) {
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return;
  char buffer[4096];
  ssize_t count = read(fd, buffer, sizeof(buffer) - 1);
  close(fd);
  if (count <= 0)
    return;
  buffer[count] = '\0';
  char *cursor = buffer;
  while (cursor && *cursor) {
    char *line = cursor;
    char *next = strchr(cursor, '\n');
    if (next) {
      *next = '\0';
      cursor = next + 1;
    } else {
      cursor = NULL;
    }
    client_parse_theme_line(prefs, line);
  }
}

void client_load_theme_prefs(themePREFS *prefs) {
  if (!prefs)
    return;
  prefs->theme_index = 0;
  prefs->color_index = 0;
  prefs->font_index = 0;
  prefs->font_size_pt = 11;
  prefs->update_interval_ms = 500;
  prefs->card_columns = 2;
  prefs->card_reposition = true;

  char path[PATH_MAX];
  if (client_theme_path(path, sizeof(path)) == ERR_SUCCESS &&
      access(path, R_OK) == 0) {
    client_load_theme_file(prefs, path);
    return;
  }
  if (client_legacy_theme_path(path, sizeof(path)) == ERR_SUCCESS &&
      access(path, R_OK) == 0) {
    client_load_theme_file(prefs, path);
  }
}

static void client_read_preserved_pinned(const char *path, char *out,
                                         size_t out_size) {
  if (!out || out_size == 0)
    return;
  out[0] = '\0';
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return;
  char buffer[4096];
  ssize_t count = read(fd, buffer, sizeof(buffer) - 1);
  close(fd);
  if (count <= 0)
    return;
  buffer[count] = '\0';
  size_t used = 0;
  char *cursor = buffer;
  while (cursor && *cursor) {
    char *line = cursor;
    char *next = strchr(cursor, '\n');
    if (next) {
      *next = '\0';
      cursor = next + 1;
    } else {
      cursor = NULL;
    }
    if (strncmp(line, "PINNED_ENABLED=", 15) == 0 ||
        strncmp(line, "PINNED_MODULES=", 15) == 0 ||
        strncmp(line, "PINNED_GEOMETRY=", 16) == 0) {
      int added = snprintf(out + used, out_size - used, "%s\n", line);
      if (added > 0 && (size_t)added < out_size - used)
        used += (size_t)added;
    }
  }
}

bool client_save_theme_prefs(const themePREFS *prefs) {
  if (!prefs)
    return false;
  char directory[PATH_MAX];
  if (client_ensure_config_directory(directory, sizeof(directory)) !=
      ERR_SUCCESS)
    return false;

  char path[PATH_MAX];
  if (client_theme_path(path, sizeof(path)) != ERR_SUCCESS)
    return false;
  char preserved[512];
  client_read_preserved_pinned(path, preserved, sizeof(preserved));
  char temporary[PATH_MAX];
  int length = snprintf(temporary, sizeof(temporary), "%s.tmp.%ld", path,
                        (long)getpid());
  if (length <= 0 || (size_t)length >= sizeof(temporary))
    return false;

  int fd = open(temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC |
                               O_NOFOLLOW,
                0600);
  if (fd < 0)
    return false;

  static const char *const themes[] = {
      "obsidian", "imperial", "lact", "light", "dark", "system"};
  unsigned theme = prefs->theme_index <
                           sizeof(themes) / sizeof(themes[0])
                       ? prefs->theme_index
                       : 0;
  unsigned interval =
      clamp_unsigned(prefs->update_interval_ms, 250, 5000);
  unsigned columns =
      prefs->card_columns ? clamp_unsigned(prefs->card_columns, 1, 4) : 2;
  int font_size = prefs->font_size_pt;
  if (font_size < 9)
    font_size = 9;
  if (font_size > 18)
    font_size = 18;
  char body[1024];
  length = snprintf(
      body, sizeof(body),
      "THEME=%s\nCOLOR_IDX=%u\nFONT_IDX=%u\nFONT_SIZE=%d\n"
      "UPDATE_INTERVAL_MS=%u\nCARD_COLUMNS=%u\nCARD_REPOSITION=%u\n%s",
      themes[theme], prefs->color_index % 6, prefs->font_index % 5, font_size,
      interval, columns, prefs->card_reposition ? 1U : 0U, preserved);
  bool ok = false;
  if (length > 0 && (size_t)length < sizeof(body) &&
      write(fd, body, (size_t)length) == length && fsync(fd) == 0) {
    ok = close(fd) == 0 && rename(temporary, path) == 0;
  } else {
    close(fd);
  }
  if (!ok)
    unlink(temporary);
  return ok;
}

static int client_card_layout_path(char *path, size_t size) {
  char directory[PATH_MAX];
  int rc = client_config_directory(directory, sizeof(directory));
  if (rc != ERR_SUCCESS)
    return rc;
  int len = snprintf(path, size, "%s/card-layout.conf", directory);
  return len > 0 && (size_t)len < size ? ERR_SUCCESS : ERR_LONG;
}

static bool client_valid_layout_key(const char *key) {
  if (!key || !key[0] || strlen(key) > 48)
    return false;
  for (const char *p = key; *p; p++) {
    char c = *p;
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_';
    if (!ok)
      return false;
  }
  return true;
}

static bool client_valid_layout_csv(const char *csv) {
  if (!csv || strlen(csv) > 1024)
    return false;
  for (const char *p = csv; *p; p++) {
    char c = *p;
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_' || c == ',' ||
              c == '|';
    if (!ok)
      return false;
  }
  return true;
}

bool client_load_card_order(const char *page_key, char *out, size_t out_size) {
  if (!out || out_size == 0)
    return false;
  out[0] = '\0';
  if (!client_valid_layout_key(page_key))
    return false;
  char path[PATH_MAX];
  if (client_card_layout_path(path, sizeof(path)) != ERR_SUCCESS)
    return false;
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return false;
  char buffer[8192];
  ssize_t count = read(fd, buffer, sizeof(buffer) - 1);
  close(fd);
  if (count <= 0)
    return false;
  buffer[count] = '\0';
  size_t klen = strlen(page_key);
  char *cursor = buffer;
  while (cursor && *cursor) {
    char *line = cursor;
    char *next = strchr(cursor, '\n');
    if (next) {
      *next = '\0';
      cursor = next + 1;
    } else {
      cursor = NULL;
    }
    if (strncmp(line, page_key, klen) == 0 && line[klen] == '=') {
      const char *val = line + klen + 1;
      if (!client_valid_layout_csv(val))
        return false;
      size_t vlen = strlen(val);
      if (vlen >= out_size)
        vlen = out_size - 1;
      memcpy(out, val, vlen);
      out[vlen] = '\0';
      return out[0] != '\0';
    }
  }
  return false;
}

bool client_save_card_order(const char *page_key, const char *order_csv) {
  if (!client_valid_layout_key(page_key) || !client_valid_layout_csv(order_csv))
    return false;
  char directory[PATH_MAX];
  if (client_ensure_config_directory(directory, sizeof(directory)) !=
      ERR_SUCCESS)
    return false;
  char path[PATH_MAX];
  if (client_card_layout_path(path, sizeof(path)) != ERR_SUCCESS)
    return false;

  char existing[8192];
  existing[0] = '\0';
  int rfd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (rfd >= 0) {
    ssize_t n = read(rfd, existing, sizeof(existing) - 1);
    close(rfd);
    if (n > 0)
      existing[n] = '\0';
  }

  char output[8192];
  size_t used = 0;
  size_t klen = strlen(page_key);
  bool replaced = false;
  char *cursor = existing;
  while (cursor && *cursor) {
    char *line = cursor;
    char *next = strchr(cursor, '\n');
    if (next) {
      *next = '\0';
      cursor = next + 1;
    } else {
      cursor = NULL;
    }
    if (!line[0])
      continue;
    if (strncmp(line, page_key, klen) == 0 && line[klen] == '=') {
      if (!replaced) {
        int w = snprintf(output + used, sizeof(output) - used, "%s=%s\n",
                         page_key, order_csv);
        if (w <= 0 || (size_t)w >= sizeof(output) - used)
          return false;
        used += (size_t)w;
        replaced = true;
      }
    } else {
      int w = snprintf(output + used, sizeof(output) - used, "%s\n", line);
      if (w <= 0 || (size_t)w >= sizeof(output) - used)
        return false;
      used += (size_t)w;
    }
  }
  if (!replaced) {
    int w = snprintf(output + used, sizeof(output) - used, "%s=%s\n", page_key,
                     order_csv);
    if (w <= 0 || (size_t)w >= sizeof(output) - used)
      return false;
    used += (size_t)w;
  }

  char temporary[PATH_MAX];
  int length = snprintf(temporary, sizeof(temporary), "%s.tmp.%ld", path,
                        (long)getpid());
  if (length <= 0 || (size_t)length >= sizeof(temporary))
    return false;
  int wfd = open(temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC |
                                O_NOFOLLOW,
                 0600);
  if (wfd < 0)
    return false;
  bool ok = false;
  if (write(wfd, output, used) == (ssize_t)used && fsync(wfd) == 0)
    ok = close(wfd) == 0 && rename(temporary, path) == 0;
  else
    close(wfd);
  if (!ok)
    unlink(temporary);
  return ok;
}
