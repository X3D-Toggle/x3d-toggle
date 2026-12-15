#ifndef COMMON_BUTTONS_H
#define COMMON_BUTTONS_H

#include "libc.h"
#include "model.h"

#ifndef DEV_BUILD_ENABLED
#define DEV_BUILD_ENABLED 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  BUTTON_IPC_ACTION = 0,
  BUTTON_IPC_TOGGLE,
  BUTTON_EXTERNAL,
  BUTTON_UNSUPPORTED
} buttonKIND;

typedef struct {
  const char *id;
  const char *label;
  buttonKIND kind;
  const char *command;
  const char *command_on;
  const char *command_off;
  const char *launcher_id;
  int confirm_required;
  int backend_ready;
} buttonSPEC;

const buttonSPEC *button_catalog(size_t *count);
const buttonSPEC *button_find(const char *id);
int button_launcher_supported(const char *launcher_id);
int button_launcher_installed(const char *launcher_id);
int button_execute(buttonSPEC const *button, modelSTATE *model,
                       int enabled, int confirmed);
int button_launch(const char *launcher_id);

#ifdef __cplusplus
}
#endif

#endif /* COMMON_BUTTONS_H */