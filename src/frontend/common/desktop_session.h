#ifndef COMMON_DESKTOP_SESSION_H
#define COMMON_DESKTOP_SESSION_H

#include "model.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  int initialized;
  int sni_enabled;
  int plasmoid_enabled;
} desktopSESSION;

void desktop_session_init(desktopSESSION *session);
int desktop_session_apply(desktopSESSION *session,
                          const desktopSTATE *policy);
void desktop_session_shutdown(desktopSESSION *session);

#ifdef __cplusplus
}
#endif

#endif /* COMMON_DESKTOP_SESSION_H */
