#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "detached.h"

#include "error.h"
#include "libc.h"

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define DETACHED_CONFIG "gui.conf"
#define DETACHED_AUTOSTART "x3d-toggle-pinned.desktop"

typedef struct {
  bool enabled;
  char modules[256];
  int width;
  int height;
} detachedCONFIG;

static gtkVIEW *g_view;
static timerSTATE *g_hint_timer;
static bool g_loaded;
static char g_primary[64] = "dashboard";
static const cardREGISTRY *g_registry;
static detachedCONFIG g_config = {
    .modules = "dashboard",
    .width = 520,
    .height = 420,
};

static const char *const k_module_ids[] = {
    "dashboard", "cpu", "gpu", "threads", "service_settings", "profiles",
    "advanced", "developer", "extras"};

static bool module_allowed(const char *module, size_t length) {
  if (!g_registry || !module || length == 0)
    return false;
  for (size_t index = 0; index < cards_count(g_registry); index++) {
    const cardSPEC *card = cards_at(g_registry, index);
    if (!card || !card->detached_allowed ||
        card->page >= CARD_PAGE_COUNT)
      continue;
    const char *page = k_module_ids[card->page];
    if (strlen(page) == length && strncmp(module, page, length) == 0)
      return true;
  }
  return false;
}

static int config_root(char *out, size_t out_size) {
  const char *xdg = getenv("XDG_CONFIG_HOME");
  if (xdg && xdg[0]) {
    int length = snprintf(out, out_size, "%s/x3d-toggle", xdg);
    return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
  }
  const char *home = getenv("HOME");
  if (!home || !home[0])
    return ERR_MISSING;
  int length = snprintf(out, out_size, "%s/.config/x3d-toggle", home);
  return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
}

static int autostart_root(char *out, size_t out_size) {
  const char *xdg = getenv("XDG_CONFIG_HOME");
  if (xdg && xdg[0]) {
    int length = snprintf(out, out_size, "%s/autostart", xdg);
    return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
  }
  const char *home = getenv("HOME");
  if (!home || !home[0])
    return ERR_MISSING;
  int length = snprintf(out, out_size, "%s/.config/autostart", home);
  return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
}

static int ensure_directory(const char *path) {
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

static int ensure_parent(const char *path) {
  char parent[PATH_MAX];
  size_t length = strlen(path);
  if (length >= sizeof(parent))
    return ERR_LONG;
  memcpy(parent, path, length + 1);
  char *separator = strrchr(parent, '/');
  if (!separator)
    return ERR_INVALID_ARGS;
  *separator = '\0';
  int rc = ensure_directory(parent);
  if (rc != ERR_SUCCESS) {
    char *previous = strrchr(parent, '/');
    if (previous) {
      *previous = '\0';
      rc = ensure_directory(parent);
      *previous = '/';
      if (rc == ERR_SUCCESS)
        rc = ensure_directory(parent);
    }
  }
  return rc;
}

static void sanitize_modules(char *out, size_t out_size, const char *input) {
  if (!out || out_size == 0)
    return;
  out[0] = '\0';
  if (!input || !input[0])
    return;
  const char *cursor = input;
  size_t used = 0;
  while (*cursor && used + 1 < out_size) {
    const char *comma = strchr(cursor, ',');
    size_t length = comma ? (size_t)(comma - cursor) : strlen(cursor);
    if (module_allowed(cursor, length)) {
      if (used > 0)
        out[used++] = ',';
      if (length >= out_size - used) {
        if (used > 0 && out[used - 1] == ',')
          used--;
        break;
      }
      memcpy(out + used, cursor, length);
      used += length;
    }
    if (!comma)
      break;
    cursor = comma + 1;
  }
  out[used] = '\0';
}

static void parse_line(detachedCONFIG *config, char *line) {
  char *equals = strchr(line, '=');
  if (!equals)
    return;
  *equals++ = '\0';
  if (strcmp(line, "PINNED_ENABLED") == 0) {
    config->enabled = strcmp(equals, "1") == 0;
  } else if (strcmp(line, "PINNED_MODULES") == 0) {
    sanitize_modules(config->modules, sizeof(config->modules), equals);
  } else if (strcmp(line, "PINNED_GEOMETRY") == 0) {
    int width = 0;
    int height = 0;
    if (sscanf(equals, "%dx%d", &width, &height) == 2 &&
        width >= 360 && width <= 1600 && height >= 240 && height <= 1200) {
      config->width = width;
      config->height = height;
    }
  }
}

static void detached_load(void) {
  if (g_loaded)
    return;
  g_loaded = true;
  char root[PATH_MAX];
  if (config_root(root, sizeof(root)) != ERR_SUCCESS)
    return;
  char path[PATH_MAX];
  int length = snprintf(path, sizeof(path), "%s/%s", root, DETACHED_CONFIG);
  if (length <= 0 || (size_t)length >= sizeof(path))
    return;
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return;
  char buffer[2048];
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
    parse_line(&g_config, line);
  }
  if (!g_config.modules[0])
    strcpy(g_config.modules, "dashboard");
}

static bool atomic_write(const char *path, const char *body, size_t body_size,
                         mode_t mode) {
  if (!path || !body || !body_size || ensure_parent(path) != ERR_SUCCESS)
    return false;
  char temporary[PATH_MAX];
  int length = snprintf(temporary, sizeof(temporary), "%s.tmp.%ld", path,
                        (long)getpid());
  if (length <= 0 || (size_t)length >= sizeof(temporary))
    return false;
  int fd = open(temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC |
                               O_NOFOLLOW,
                mode);
  if (fd < 0)
    return false;
  bool ok = write(fd, body, body_size) == (ssize_t)body_size &&
            fsync(fd) == 0;
  int close_result = close(fd);
  ok = ok && close_result == 0;
  if (!ok) {
    unlink(temporary);
    return false;
  }
  if (rename(temporary, path) != 0) {
    unlink(temporary);
    return false;
  }
  return true;
}

static void read_preserved_theme(const char *path, char *out,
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
    if (strncmp(line, "THEME=", 6) == 0 ||
        strncmp(line, "COLOR_IDX=", 10) == 0 ||
        strncmp(line, "FONT_IDX=", 9) == 0 ||
        strncmp(line, "FONT_SIZE=", 10) == 0 ||
        strncmp(line, "UPDATE_INTERVAL_MS=", 19) == 0) {
      int added = snprintf(out + used, out_size - used, "%s\n", line);
      if (added > 0 && (size_t)added < out_size - used)
        used += (size_t)added;
    }
  }
}

static bool detached_save(const detachedCONFIG *config) {
  if (!config)
    return false;
  char root[PATH_MAX];
  if (config_root(root, sizeof(root)) != ERR_SUCCESS)
    return false;
  char path[PATH_MAX];
  int length = snprintf(path, sizeof(path), "%s/%s", root, DETACHED_CONFIG);
  if (length <= 0 || (size_t)length >= sizeof(path))
    return false;
  char preserved[512];
  read_preserved_theme(path, preserved, sizeof(preserved));
  char body[1024];
  length = snprintf(body, sizeof(body),
                    "%sPINNED_ENABLED=%d\nPINNED_MODULES=%s\n"
                    "PINNED_GEOMETRY=%dx%d\n",
                    preserved, config->enabled ? 1 : 0, config->modules,
                    config->width, config->height);
  return length > 0 && (size_t)length < sizeof(body) &&
         atomic_write(path, body, (size_t)length, 0600);
}

static bool detached_set_autostart(bool enabled) {
  char root[PATH_MAX];
  if (autostart_root(root, sizeof(root)) != ERR_SUCCESS)
    return false;
  char path[PATH_MAX];
  int length =
      snprintf(path, sizeof(path), "%s/%s", root, DETACHED_AUTOSTART);
  if (length <= 0 || (size_t)length >= sizeof(path))
    return false;
  if (!enabled) {
    if (unlink(path) == 0 || errno == ENOENT)
      return true;
    return false;
  }
  static const char desktop[] =
      "[Desktop Entry]\n"
      "Type=Application\n"
      "Name=X3D Toggle Pinned Desktop\n"
      "Exec=/usr/bin/x3d-toggle-gtk4 --pin-desktop\n"
      "Terminal=false\n"
      "NoDisplay=true\n"
      "X-GNOME-Autostart-enabled=true\n";
  return atomic_write(path, desktop, sizeof(desktop) - 1, 0600);
}

static bool hint_callback(void *userdata) {
  (void)userdata;
  gtkWINDOW *window = view_window(g_view);
  bool applied = window_apply_hints(window, true, true);
  if (!applied)
    (void)toast_show(view_toast(g_view),
                        "Desktop hints are unavailable on this display; the "
                        "window remains active.",
                        4000);
  return false;
}

static void hint_destroyed(void *userdata) {
  (void)userdata;
  g_hint_timer = NULL;
}

bool detached_start(gtkVIEW *view, guiIPC *ipc) {
  (void)ipc;
  if (!view || !g_registry)
    return false;
  g_view = view;
  detached_load();
  detachedCONFIG next = g_config;
  next.enabled = true;
  gtkWINDOW *window = view_window(view);
  window_set_size(window, next.width, next.height);
  char primary[64];
  const char *comma = strchr(next.modules, ',');
  size_t length =
      comma ? (size_t)(comma - next.modules) : strlen(next.modules);
  if (length >= sizeof(primary))
    length = sizeof(primary) - 1;
  memcpy(primary, next.modules, length);
  primary[length] = '\0';
  if (!module_allowed(primary, length))
    strcpy(primary, "dashboard");
  if (!detached_save(&next))
    return false;
  g_config = next;
  snprintf(g_primary, sizeof(g_primary), "%s", primary);
  shell_select_navigation(view, primary);
  shell_show_page(view, primary);
  shell_present(view);
  if (g_hint_timer)
    timer_remove(g_hint_timer);
  g_hint_timer =
      timer_add(150, false, hint_callback, NULL, hint_destroyed);
  return true;
}

bool detached_set_enabled(gtkVIEW *view, guiIPC *ipc, bool enabled) {
  (void)ipc;
  if (!g_registry)
    return false;
  g_view = view;
  detached_load();
  detachedCONFIG previous = g_config;
  detachedCONFIG next = g_config;
  next.enabled = enabled;
  if (!detached_save(&next)) {
    return false;
  }
  if (!detached_set_autostart(enabled)) {
    (void)detached_save(&previous);
    return false;
  }
  g_config = next;
  if (enabled && view) {
    window_set_size(view_window(view), g_config.width, g_config.height);
    shell_present(view);
    if (g_hint_timer)
      timer_remove(g_hint_timer);
    g_hint_timer =
        timer_add(150, false, hint_callback, NULL, hint_destroyed);
    return true;
  }
  if (g_hint_timer)
    timer_remove(g_hint_timer);
  g_hint_timer = NULL;
  if (view)
    (void)window_apply_hints(view_window(view), false, false);
  return true;
}

bool detached_enabled(void) {
  detached_load();
  return g_config.enabled;
}

void detached_attach_registry(const cardREGISTRY *registry) {
  g_registry = registry;
  g_loaded = false;
  strcpy(g_config.modules, "dashboard");
  g_config.enabled = false;
  g_config.width = 520;
  g_config.height = 420;
}

const char *detached_primary_page(void) {
  detached_load();
  if (g_config.modules[0]) {
    const char *comma = strchr(g_config.modules, ',');
    size_t length = comma ? (size_t)(comma - g_config.modules)
                          : strlen(g_config.modules);
    if (length < sizeof(g_primary) &&
        module_allowed(g_config.modules, length)) {
      memcpy(g_primary, g_config.modules, length);
      g_primary[length] = '\0';
    }
  }
  return g_primary;
}

void detached_shutdown(void) {
  if (g_hint_timer)
    timer_remove(g_hint_timer);
  g_hint_timer = NULL;
  g_view = NULL;
}