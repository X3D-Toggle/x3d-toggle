#ifndef PG_COMMON_H
#define PG_COMMON_H

#include "../core/view.h"
#include "error.h"
#include "libc.h"

static inline void pg_copy(char *out, size_t out_size, const char *text) {
  if (!out || out_size == 0)
    return;
  const char *source = text ? text : "";
  size_t length = strlen(source);
  if (length >= out_size)
    length = out_size - 1;
  memcpy(out, source, length);
  out[length] = '\0';
}

static inline bool pg_text_valid(const char *text) {
  return text && text[0] && strcmp(text, "(null)") != 0 &&
         strcasecmp(text, "N/A") != 0 && strstr(text, "/ f ") == NULL;
}

static inline const char *pg_or(const char *text, const char *fallback) {
  return pg_text_valid(text) ? text : fallback;
}

static inline void pg_lower(char *text) {
  for (size_t i = 0; text && text[i]; i++)
    text[i] = (char)tolower((unsigned char)text[i]);
}

static inline bool pg_read_line(const char *path, char *out, size_t out_size) {
  if (!path || !out || out_size == 0)
    return false;
  out[0] = '\0';
  FILE *file = fopen(path, "r");
  if (!file)
    return false;
  bool ok = fgets(out, (int)out_size, file) != NULL;
  fclose(file);
  if (!ok)
    return false;
  size_t length = strlen(out);
  while (length > 0 && (out[length - 1] == '\n' || out[length - 1] == '\r'))
    out[--length] = '\0';
  return true;
}

static inline bool pg_read_ll(const char *dir, const char *attr,
                              long long *value) {
  char path[640];
  char text[64];
  int length = snprintf(path, sizeof(path), "%s/%s", dir, attr);
  if (length <= 0 || (size_t)length >= sizeof(path) ||
      !pg_read_line(path, text, sizeof(text)))
    return false;
  char *end = NULL;
  errno = 0;
  long long parsed = strtoll(text, &end, 10);
  if (end == text || errno == ERANGE)
    return false;
  *value = parsed;
  return true;
}

static inline gtkWIDGET *pg_value_label(const char *text) {
  gtkWIDGET *label = control_label_new(text);
  widget_set_css_class(label, "x3d-value");
  return label;
}

static inline gtkWIDGET *pg_subtitle_label(const char *text) {
  gtkWIDGET *label = control_label_new(text);
  widget_set_css_class(label, "x3d-gpu-subtitle");
  return label;
}

static inline unsigned pg_index_of(const char *const *values, size_t count,
                                   const char *target) {
  if (!target)
    return 0;
  for (size_t i = 0; i < count; i++) {
    if (strcasecmp(values[i], target) == 0)
      return (unsigned)i;
  }
  return 0;
}

static inline void pg_set_active_class(gtkWIDGET *widget, bool active) {
  if (!widget)
    return;
  if (active)
    widget_set_css_class(widget, "active");
  else
    widget_remove_css_class(widget, "active");
}

static inline void pg_notify(const pgCTX *ctx, const char *message) {
  if (ctx && ctx->toast && message)
    (void)toast_show(ctx->toast, message, 3000);
}

#define PG_COUNT(array) (sizeof(array) / sizeof((array)[0]))

#endif /* PG_COMMON_H */
