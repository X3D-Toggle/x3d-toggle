#include "desktop.h"

#include "error.h"
#include "xui.h"

#ifndef DESKTOP_STATE_DIR
#define DESKTOP_STATE_DIR "/var/lib/x3d-toggle/desktop"
#endif

static char g_root[256] = "";

static const char *root_path(void) {
  return g_root[0] ? g_root : DESKTOP_STATE_DIR;
}

static int state_path(uid_t uid, char *out, size_t out_size) {
  if (uid == 0 || !out || out_size == 0)
    return ERR_INVALID_ARGS;
  int length = printf_sn(out, out_size, "%s/%lu.conf", root_path(),
                         (unsigned long)uid);
  return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
}

static void defaults(desktopPREFS *prefs) {
  memset(prefs, 0, sizeof(*prefs));
  prefs->sni_badge = 1;
  prefs->sni_tooltip = 1;
}

int desktop_valid_key(const char *key) {
  static const char *const keys[] = {
      "PINNED", "PLASMOID", "SNI", "SNI_STYLE", "SNI_THEME_MODE",
      "SNI_BADGE", "SNI_TOOLTIP"};
  if (!key)
    return 0;
  for (size_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index++)
    if (strcmp(key, keys[index]) == 0)
      return 1;
  return 0;
}

static int parse_theme_mode_value(const char *value, int *out) {
  if (!value || !out)
    return 0;
  if (strcmp(value, "0") == 0 || strcmp(value, "system") == 0) {
    *out = 0;
    return 1;
  }
  if (strcmp(value, "1") == 0 || strcmp(value, "user") == 0) {
    *out = 1;
    return 1;
  }
  return 0;
}

static int valid_value(const char *key, const char *value) {
  if (!key || !value)
    return 0;
  if (strcmp(key, "SNI_STYLE") == 0)
    return strcmp(value, "0") == 0 || strcmp(value, "1") == 0 ||
           strcmp(value, "2") == 0;
  if (strcmp(key, "SNI_THEME_MODE") == 0) {
    int parsed = 0;
    return parse_theme_mode_value(value, &parsed);
  }
  return strcmp(value, "0") == 0 || strcmp(value, "1") == 0;
}

static void apply_value(desktopPREFS *prefs, const char *key, int value) {
  if (strcmp(key, "PINNED") == 0)
    prefs->pinned = value;
  else if (strcmp(key, "PLASMOID") == 0)
    prefs->plasmoid = value;
  else if (strcmp(key, "SNI") == 0)
    prefs->sni = value;
  else if (strcmp(key, "SNI_STYLE") == 0)
    prefs->sni_style = value;
  else if (strcmp(key, "SNI_THEME_MODE") == 0)
    prefs->sni_theme_mode = value != 0;
  else if (strcmp(key, "SNI_BADGE") == 0)
    prefs->sni_badge = value;
  else if (strcmp(key, "SNI_TOOLTIP") == 0)
    prefs->sni_tooltip = value;
}

static int parse_key_value(const char *key, const char *value) {
  if (strcmp(key, "SNI_THEME_MODE") == 0) {
    int mode = 0;
    (void)parse_theme_mode_value(value, &mode);
    return mode;
  }
  return atoi(value);
}

static int parse_document(const char *contents, desktopPREFS *prefs) {
  desktopPREFS parsed;
  defaults(&parsed);
  unsigned seen = 0;
  char buffer[512];
  size_t length = strlen(contents);
  if (length == 0 || length >= sizeof(buffer))
    return ERR_CONF;
  memcpy(buffer, contents, length + 1);
  char *line = buffer;
  while (line && *line) {
    char *next = strchr(line, '\n');
    if (next)
      *next++ = '\0';
    while (*line == ' ' || *line == '\t')
      line++;
    size_t line_length = strlen(line);
    while (line_length > 0 &&
           (line[line_length - 1] == '\r' ||
            line[line_length - 1] == ' ' ||
            line[line_length - 1] == '\t'))
      line[--line_length] = '\0';
    if (!line[0] || line[0] == '#') {
      line = next;
      continue;
    }
    char *value = strchr(line, '=');
    if (!value || value == line)
      return ERR_CONF;
    *value++ = '\0';
    if (!desktop_valid_key(line) || !valid_value(line, value))
      return ERR_CONF;
    unsigned bit = 0;
    if (strcmp(line, "PINNED") == 0)
      bit = 1U << 0;
    else if (strcmp(line, "PLASMOID") == 0)
      bit = 1U << 1;
    else if (strcmp(line, "SNI") == 0)
      bit = 1U << 2;
    else if (strcmp(line, "SNI_STYLE") == 0)
      bit = 1U << 3;
    else if (strcmp(line, "SNI_BADGE") == 0)
      bit = 1U << 4;
    else if (strcmp(line, "SNI_TOOLTIP") == 0)
      bit = 1U << 5;
    else
      bit = 1U << 6;
    if (seen & bit)
      return ERR_CONF;
    seen |= bit;
    apply_value(&parsed, line, parse_key_value(line, value));
    line = next;
  }
  if (!prefs)
    return ERR_INVALID_ARGS;
  *prefs = parsed;
  return ERR_SUCCESS;
}

int desktop_get(uid_t uid, desktopPREFS *out) {
  if (!out || uid == 0)
    return ERR_INVALID_ARGS;
  defaults(out);
  char path[384];
  int result = state_path(uid, path, sizeof(path));
  if (result != ERR_SUCCESS)
    return result;
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return errno == ENOENT ? ERR_SUCCESS : ERR_IO;
  char contents[512] = {0};
  size_t used = 0;
  while (used + 1 < sizeof(contents)) {
    ssize_t count = read(fd, contents + used, sizeof(contents) - used - 1);
    if (count <= 0)
      break;
    used += (size_t)count;
  }
  close(fd);
  if (used + 1 >= sizeof(contents))
    return ERR_LONG;
  contents[used] = '\0';
  return parse_document(contents, out);
}

static int write_document(uid_t uid, const desktopPREFS *prefs) {
  char path[384];
  int result = state_path(uid, path, sizeof(path));
  if (result != ERR_SUCCESS)
    return result;
  char temporary[512];
  int length = printf_sn(temporary, sizeof(temporary), "%s.tmp.%d",
                         path, (int)getpid());
  if (length <= 0 || (size_t)length >= sizeof(temporary))
    return ERR_LONG;
  char contents[256];
  length = printf_sn(
      contents, sizeof(contents),
      "PINNED=%d\nPLASMOID=%d\nSNI=%d\nSNI_STYLE=%d\nSNI_THEME_MODE=%d\n"
      "SNI_BADGE=%d\nSNI_TOOLTIP=%d\n",
      prefs->pinned != 0, prefs->plasmoid != 0, prefs->sni != 0,
      prefs->sni_style, prefs->sni_theme_mode != 0, prefs->sni_badge != 0,
      prefs->sni_tooltip != 0);
  if (length <= 0 || (size_t)length >= sizeof(contents))
    return ERR_LONG;
  int fd = open(temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (fd < 0)
    return ERR_IO;
  ssize_t written = write(fd, contents, (size_t)length);
  if (written != length || close(fd) != 0 ||
      chmod(temporary, 0600) != 0 || rename(temporary, path) != 0) {
    (void)unlink(temporary);
    return ERR_IO;
  }
  return ERR_SUCCESS;
}

int desktop_set(uid_t uid, const char *key, const char *value) {
  if (uid == 0 || !desktop_valid_key(key) || !valid_value(key, value))
    return ERR_INVALID_ARGS;
  desktopPREFS prefs;
  int result = desktop_get(uid, &prefs);
  if (result != ERR_SUCCESS)
    return result;
  apply_value(&prefs, key, parse_key_value(key, value));
  return write_document(uid, &prefs);
}

int desktop_format(const desktopPREFS *prefs, char *out, size_t out_size) {
  if (!prefs || !out || out_size == 0)
    return ERR_INVALID_ARGS;
  int length =
      printf_sn(out, out_size,
                "PINNED=%d|PLASMOID=%d|SNI=%d|SNI_STYLE=%d|SNI_THEME_MODE=%d|"
                "SNI_BADGE=%d|SNI_TOOLTIP=%d",
                prefs->pinned != 0, prefs->plasmoid != 0, prefs->sni != 0,
                prefs->sni_style, prefs->sni_theme_mode != 0,
                prefs->sni_badge != 0, prefs->sni_tooltip != 0);
  return length > 0 && (size_t)length < out_size ? ERR_SUCCESS : ERR_LONG;
}

static int payload_has_key(const char *payload, const char *key) {
  if (!payload || !key)
    return 0;
  size_t key_length = strlen(key);
  const char *cursor = payload;
  while (*cursor) {
    if (strncmp(cursor, key, key_length) == 0 && cursor[key_length] == '=')
      return 1;
    const char *next = strchr(cursor, '|');
    if (!next)
      break;
    cursor = next + 1;
  }
  return 0;
}

static int payload_theme_mode(const char *payload, int *out) {
  if (!payload || !out)
    return 0;
  const char *key = "SNI_THEME_MODE";
  size_t key_length = strlen(key);
  const char *cursor = payload;
  while (*cursor) {
    if (strncmp(cursor, key, key_length) == 0 && cursor[key_length] == '=') {
      const char *val = cursor + key_length + 1;
      const char *sep = strchr(val, '|');
      size_t len = sep ? (size_t)(sep - val) : strlen(val);
      char buf[16];
      if (len == 0 || len >= sizeof(buf))
        return 0;
      memcpy(buf, val, len);
      buf[len] = '\0';
      return parse_theme_mode_value(buf, out);
    }
    const char *next = strchr(cursor, '|');
    if (!next)
      break;
    cursor = next + 1;
  }
  return 0;
}

static int payload_integer(const char *payload, const char *key, int *out) {
  if (!payload || !key || !out)
    return 0;
  size_t key_length = strlen(key);
  const char *cursor = payload;
  while (*cursor) {
    if (strncmp(cursor, key, key_length) == 0 &&
        cursor[key_length] == '=') {
      char *end = NULL;
      errno = 0;
      long value = strtol(cursor + key_length + 1, &end, 10);
      if (end == cursor + key_length + 1 || errno == ERANGE ||
          value < INT_MIN || value > INT_MAX ||
          (*end != '|' && *end != '\0'))
        return 0;
      *out = (int)value;
      return 1;
    }
    const char *next = strchr(cursor, '|');
    if (!next)
      break;
    cursor = next + 1;
  }
  return 0;
}

int desktop_parse(const char *payload, desktopPREFS *out) {
  if (!payload || !out)
    return ERR_INVALID_ARGS;
  desktopPREFS parsed;
  defaults(&parsed);
  if (!payload_integer(payload, "PINNED", &parsed.pinned) ||
      !payload_integer(payload, "PLASMOID", &parsed.plasmoid) ||
      !payload_integer(payload, "SNI", &parsed.sni) ||
      !payload_integer(payload, "SNI_BADGE", &parsed.sni_badge) ||
      !payload_integer(payload, "SNI_TOOLTIP", &parsed.sni_tooltip))
    return ERR_IPC;
  if (payload_has_key(payload, "SNI_STYLE")) {
    if (!payload_integer(payload, "SNI_STYLE", &parsed.sni_style) ||
        parsed.sni_style < 0 || parsed.sni_style > 2)
      return ERR_IPC;
  }
  if (payload_has_key(payload, "SNI_THEME_MODE")) {
    if (!payload_theme_mode(payload, &parsed.sni_theme_mode))
      return ERR_IPC;
  }
  *out = parsed;
  return ERR_SUCCESS;
}

void desktop_root_override(const char *root) {
  if (root && strlen(root) < sizeof(g_root))
    printf_sn(g_root, sizeof(g_root), "%s", root);
  else
    g_root[0] = '\0';
}

void desktop_root_reset(void) { g_root[0] = '\0'; }
