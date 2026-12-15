#ifndef COMMON_CARDS_H
#define COMMON_CARDS_H

#include "libc.h"
#include "model.h"

#ifndef DEV_BUILD_ENABLED
#define DEV_BUILD_ENABLED 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define CARD_MAX_BUILTINS 28
#define CARD_MAX_DROPINS 64
#define CARD_MAX_VALUES 32
#define CARD_MAX_OPTIONS 12
#define CARD_ID_MAX 48
#define CARD_TITLE_MAX 96
#define CARD_TEXT_MAX 256

typedef enum {
  CARD_PAGE_DASHBOARD = 0,
  CARD_PAGE_CPU,
  CARD_PAGE_GPU,
  CARD_PAGE_THREAD,
  CARD_PAGE_SERVICE,
  CARD_PAGE_PROFILE,
  CARD_PAGE_ADVANCED,
  CARD_PAGE_DEVELOPER,
  CARD_PAGE_EXTRAS,
  CARD_PAGE_COUNT
} cardPAGE;

typedef enum {
  CARD_MODE_CURRENT = 0,
  CARD_MODE_STAGED,
  CARD_MODE_IMMEDIATE,
  CARD_MODE_DANGER
} cardMODE;

typedef enum {
  CARD_ORIGIN_BUILTIN = 0,
  CARD_ORIGIN_SYSTEM,
  CARD_ORIGIN_USER
} cardORIGIN;

typedef enum {
  CARD_ITEM_TELEMETRY = 0,
  CARD_ITEM_TOGGLE,
  CARD_ITEM_SLIDER,
  CARD_ITEM_NUMBER,
  CARD_ITEM_DROPDOWN,
  CARD_ITEM_INPUT,
  CARD_ITEM_ACTION,
  CARD_ITEM_TOPOLOGY,
  CARD_ITEM_LOG,
  CARD_ITEM_COUNT
} cardITEM_KIND;

typedef enum {
  CARD_BIND_STATIC = 0,
  CARD_BIND_MODEL,
  CARD_BIND_CONFIG,
  CARD_BIND_READ_COMMAND,
  CARD_BIND_READ_PATH,
  CARD_BIND_STUB
} cardBINDING;

typedef struct {
  const char *label;
  const char *value;
} cardOPTION;

typedef struct {
  const char *id;
  const char *label;
  cardITEM_KIND kind;
  cardBINDING binding;
  const char *model_key;
  const char *config_key;
  const char *read_command;
  const char *apply_command;
  const char *read_path;
  const char *launcher_id;
  const char *button_id;
  const char *unit;
  const char *default_value;
  const char *value_on;
  const char *value_off;
  const cardOPTION *options;
  size_t option_count;
  int minimum;
  int maximum;
  int step;
  uint64_t capability_mask;
  int backend_ready;
} cardITEM;

typedef struct {
  const char *id;
  const char *title;
  cardPAGE page;
  cardMODE mode;
  cardORIGIN origin;
  uint64_t capability_mask;
  int detached_allowed;
  int clickable;
  const cardITEM *items;
  size_t item_count;
} cardSPEC;

typedef struct {
  char text[CARD_TEXT_MAX];
  int valid;
  int visible;
  int enabled;
} cardVALUE;

typedef struct {
  const cardSPEC *entries[CARD_MAX_BUILTINS + CARD_MAX_DROPINS];
  unsigned owned[CARD_MAX_BUILTINS + CARD_MAX_DROPINS];
  size_t count;
  size_t builtin_count;
} cardREGISTRY;

void cards_init(cardREGISTRY *registry);
void cards_shutdown(cardREGISTRY *registry);
size_t cards_count(const cardREGISTRY *registry);
const cardSPEC *cards_at(const cardREGISTRY *registry, size_t index);
const cardSPEC *cards_find(const cardREGISTRY *registry,
                                  const char *id);
int cards_page_count(const cardREGISTRY *registry, cardPAGE page);
const cardSPEC *cards_page_at(const cardREGISTRY *registry,
                                     cardPAGE page, size_t index);
int cards_add_dropin(cardREGISTRY *registry,
                         const cardSPEC *dropin);
int cards_populate(const cardSPEC *card, modelSTATE *model,
                       cardVALUE *values, size_t value_capacity,
                       size_t *value_count);
int cards_apply_item(const cardSPEC *card, const cardITEM *item,
                         modelSTATE *model, const char *value, int confirmed);
/* Returns 1 when an item should render in a card's 3-column pill grid rather
 * than as a full-width form row (shared across GTK4 and Qt6 frontends). */
int cards_item_is_pill(const cardSPEC *card, const cardITEM *item);

const cardSPEC *card_switcher_spec(void);
const cardSPEC *card_gpu_spec(void);
const cardSPEC *card_cpu_spec(void);
const cardSPEC *card_irq_spec(void);
const cardSPEC *card_aod_spec(void);
const cardSPEC *card_status_spec(void);
const cardSPEC *card_system_spec(void);
const cardSPEC *card_about_spec(void);
const cardSPEC *card_modes_spec(void);
const cardSPEC *card_vectors_spec(void);
const cardSPEC *card_topology_spec(void);
const cardSPEC *card_verification_spec(void);
const cardSPEC *card_behavior_spec(void);
const cardSPEC *card_lifecycles_spec(void);
const cardSPEC *card_networking_spec(void);
const cardSPEC *card_hysteresis_spec(void);
const cardSPEC *card_kernel_spec(void);
const cardSPEC *card_clang_spec(void);
const cardSPEC *card_valgrind_spec(void);
const cardSPEC *card_cppcheck_spec(void);
const cardSPEC *card_logger_spec(void);
const cardSPEC *card_games_spec(void);
const cardSPEC *card_manager_spec(void);
const cardSPEC *card_policy_spec(void);
const cardSPEC *card_interface_spec(void);
const cardSPEC *card_layout_spec(void);
const cardSPEC *card_launcher_spec(void);
const cardSPEC *card_options_spec(void);

#ifdef __cplusplus
}
#endif

#endif /* COMMON_CARDS_H */