#ifndef CARD_SWITCHER_H
#define CARD_SWITCHER_H

#include "cards.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  MODE_CACHE = 0,
  MODE_FREQUENCY,
  MODE_DUAL,
  MODE_DEFAULT,
  MODE_AUTO,
  MODE_COUNT
} modeCHOICE;

const char *card_switcher_mode_command(modeCHOICE choice);

#ifdef __cplusplus
}
#endif

#endif /* CARD_SWITCHER_H */