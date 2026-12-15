#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "ipc.h"

#include "error.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

extern int socket_send(const char *cmd, char *response, size_t resp_len);

struct guiIPC {
  modelSTATE model;
  themePREFS prefs;
  bool aod_reboot_pending;
  ipcCHANGE_CALLBACK changed;
  void *changed_userdata;
};

static int ipc_request(void *context, const char *command, char *response,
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

static void ipc_notify_changed(guiIPC *ipc) {
  if (ipc && ipc->changed)
    ipc->changed(ipc, ipc->changed_userdata);
}

static int ipc_config_directory(char *out, size_t out_size) {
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

static int ipc_theme_path(char *out, size_t out_size) {
  char directory[PATH_MAX];
  int rc = ipc_config_directory(directory, sizeof(directory));
  if (rc != ERR_SUCCESS)
    return rc;
  int length = snprintf(out, out_size, "%s/gtk.conf", directory);
  return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
}

static int ipc_ensure_directory(const char *path) {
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

static int ipc_ensure_config_directory(char *directory, size_t size) {
  int rc = ipc_config_directory(directory, size);
  if (rc != ERR_SUCCESS)
    return rc;
  char *separator = strrchr(directory, '/');
  if (separator) {
    *separator = '\0';
    rc = ipc_ensure_directory(directory);
    *separator = '/';
    if (rc != ERR_SUCCESS)
      return rc;
  }
  return ipc_ensure_directory(directory);
}

guiIPC *ipc_new(void) {
  guiIPC *ipc = calloc(1, sizeof(*ipc));
  if (!ipc)
    return NULL;
  model_init(&ipc->model, ipc_request, ipc);
  ipc_load_theme_prefs(&ipc->prefs);
  return ipc;
}

void ipc_free(guiIPC *ipc) { free(ipc); }

modelSTATE *ipc_model(guiIPC *ipc) { return ipc ? &ipc->model : NULL; }

const modelSTATE *ipc_model_const(const guiIPC *ipc) {
  return ipc ? &ipc->model : NULL;
}

int ipc_refresh(guiIPC *ipc) {
  if (!ipc)
    return ERR_INVALID_ARGS;
  int rc = model_refresh(&ipc->model);
  ipc_notify_changed(ipc);
  return rc;
}

void ipc_set_change_callback(guiIPC *ipc, ipcCHANGE_CALLBACK callback,
                             void *userdata) {
  if (!ipc)
    return;
  ipc->changed = callback;
  ipc->changed_userdata = userdata;
}

uint64_t ipc_get_caps(const guiIPC *ipc) {
  return ipc ? ipc->model.capabilities : 0;
}

bool ipc_get_force_unsupported(const guiIPC *ipc) {
  return ipc && ipc->model.force_unsupported;
}

bool ipc_get_adv_enabled(const guiIPC *ipc) {
  return ipc && ipc->model.advanced_enabled;
}

bool ipc_get_dev_enabled(const guiIPC *ipc) {
  return ipc && ipc->model.dev_enabled;
}

bool ipc_get_aod_supported(const guiIPC *ipc) {
  return ipc && ipc->model.aod_supported;
}

bool ipc_get_aod_reboot_pending(const guiIPC *ipc) {
  return ipc && ipc->aod_reboot_pending;
}

bool ipc_has_cap(const guiIPC *ipc, uint64_t cap_mask) {
  if (!ipc || cap_mask == 0 || ipc->model.force_unsupported)
    return true;
  return (ipc->model.capabilities & cap_mask) == cap_mask;
}

unsigned ipc_get_update_interval_ms(const guiIPC *ipc) {
  return ipc ? ipc->prefs.update_interval_ms : 500;
}

void ipc_set_force_unsupported(guiIPC *ipc, bool force) {
  if (!ipc || ipc->model.force_unsupported == force)
    return;
  ipc->model.force_unsupported = force;
  ipc_notify_changed(ipc);
}

void ipc_set_adv_enabled(guiIPC *ipc, bool enabled) {
  if (!ipc || ipc->model.advanced_enabled == enabled)
    return;
  ipc->model.advanced_enabled = enabled;
  ipc_notify_changed(ipc);
}

void ipc_set_dev_enabled(guiIPC *ipc, bool enabled) {
  if (!ipc || ipc->model.dev_enabled == enabled)
    return;
  ipc->model.dev_enabled = enabled;
  ipc_notify_changed(ipc);
}

void ipc_set_aod_reboot_pending(guiIPC *ipc, bool pending) {
  if (!ipc || ipc->aod_reboot_pending == pending)
    return;
  ipc->aod_reboot_pending = pending;
  ipc_notify_changed(ipc);
}

void ipc_set_update_interval_ms(guiIPC *ipc, unsigned interval_ms) {
  if (!ipc)
    return;
  unsigned clamped = clamp_unsigned(interval_ms, 250, 5000);
  if (ipc->prefs.update_interval_ms == clamped)
    return;
  ipc->prefs.update_interval_ms = clamped;
  ipc_notify_changed(ipc);
}

static int ipc_parse_pref_int(const char *value, int minimum, int maximum,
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

static void ipc_parse_theme_line(themePREFS *prefs, char *line) {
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
             ipc_parse_pref_int(separator, 0, 5, &parsed)) {
    prefs->color_index = (unsigned)parsed;
  } else if (strcmp(line, "FONT_IDX") == 0 &&
             ipc_parse_pref_int(separator, 0, 4, &parsed)) {
    prefs->font_index = (unsigned)parsed;
  } else if (strcmp(line, "FONT_SIZE") == 0 &&
             ipc_parse_pref_int(separator, 9, 18, &parsed)) {
    prefs->font_size_pt = parsed;
  } else if (strcmp(line, "UPDATE_INTERVAL_MS") == 0 &&
             ipc_parse_pref_int(separator, 250, 5000, &parsed)) {
    prefs->update_interval_ms = (unsigned)parsed;
  }
}

void ipc_load_theme_prefs(themePREFS *prefs) {
  if (!prefs)
    return;
  prefs->theme_index = 0;
  prefs->color_index = 0;
  prefs->font_index = 0;
  prefs->font_size_pt = 11;
  prefs->update_interval_ms = 500;

  char path[PATH_MAX];
  if (ipc_theme_path(path, sizeof(path)) != ERR_SUCCESS)
    return;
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
    ipc_parse_theme_line(prefs, line);
  }
}

bool ipc_save_theme_prefs(const themePREFS *prefs) {
  if (!prefs)
    return false;
  char directory[PATH_MAX];
  if (ipc_ensure_config_directory(directory, sizeof(directory)) !=
      ERR_SUCCESS)
    return false;

  char path[PATH_MAX];
  if (ipc_theme_path(path, sizeof(path)) != ERR_SUCCESS)
    return false;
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
  int font_size = prefs->font_size_pt;
  if (font_size < 9)
    font_size = 9;
  if (font_size > 18)
    font_size = 18;
  char body[512];
  length = snprintf(
      body, sizeof(body),
      "THEME=%s\nCOLOR_IDX=%u\nFONT_IDX=%u\nFONT_SIZE=%d\n"
      "UPDATE_INTERVAL_MS=%u\n",
      themes[theme], prefs->color_index % 6, prefs->font_index % 5, font_size,
      interval);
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
