#ifndef DESKTOP_H
#define DESKTOP_H

#include "libc.h"

typedef struct {
  int pinned;
  int plasmoid;
  int sni;
  int sni_style;
  int sni_theme_mode;
  int sni_badge;
  int sni_tooltip;
} desktopPREFS;

int desktop_get(uid_t uid, desktopPREFS *out);
int desktop_set(uid_t uid, const char *key, const char *value);
int desktop_format(const desktopPREFS *prefs, char *out, size_t out_size);
int desktop_parse(const char *payload, desktopPREFS *out);
int desktop_valid_key(const char *key);
void desktop_root_override(const char *root);
void desktop_root_reset(void);

#endif /* DESKTOP_H */
