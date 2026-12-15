#ifndef GTK_CLIENT_H
#define GTK_CLIENT_H

#include "libc.h"
#include "model.h"
#include "cards.h"
#include "buttons.h"
#include "ipc_proto.h"
#include "desktop_session.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct guiIPC guiIPC;

typedef struct {
  unsigned theme_index;
  unsigned color_index;
  unsigned font_index;
  int font_size_pt;
  unsigned update_interval_ms;
  unsigned card_columns;
  bool card_reposition;
} themePREFS;

typedef void (*clientCHANGE_CALLBACK)(const guiIPC *ipc, void *userdata);
typedef enum {
  CLIENT_JOB_REFRESH,
  CLIENT_JOB_CARD,
  CLIENT_JOB_BUTTON,
  CLIENT_JOB_COMMAND,
  CLIENT_JOB_DESKTOP,
  CLIENT_JOB_PAGE,
} clientJOB_KIND;

typedef struct {
  char card_id[CARD_ID_MAX];
  size_t value_count;
  cardVALUE values[CARD_MAX_VALUES];
} clientCARD_SNAPSHOT;

typedef struct {
  cardPAGE page;
  size_t card_count;
  clientCARD_SNAPSHOT cards[CARD_MAX_BUILTINS];
} clientPAGE_SNAPSHOT;

typedef struct {
  clientJOB_KIND kind;
  int operation_id;
  int error;
  char response[IPC_RESPONSE_MAX];
  const clientPAGE_SNAPSHOT *page_snapshot;
  void *userdata;
} clientJOB_RESULT;

typedef void (*clientJOB_CALLBACK)(const clientJOB_RESULT *result, void *userdata);

guiIPC *client_new(void);
void client_free(guiIPC *ipc);

modelSTATE *client_model(guiIPC *ipc);
const modelSTATE *client_model_const(const guiIPC *ipc);
void client_set_request(guiIPC *ipc, modelREQUEST request, void *context);
bool client_uses_live_socket(const guiIPC *ipc);
int client_refresh(guiIPC *ipc);
bool client_queue_refresh(guiIPC *ipc, clientJOB_CALLBACK callback, void *userdata);
bool client_queue_poll(guiIPC *ipc, clientJOB_CALLBACK callback, void *userdata);
bool client_queue_card(guiIPC *ipc, const cardSPEC *card, const cardITEM *item,
                    const char *value, bool confirmed,
                    clientJOB_CALLBACK callback, void *userdata);
bool client_queue_button(guiIPC *ipc, const buttonSPEC *button, bool enabled,
                      bool confirmed, clientJOB_CALLBACK callback,
                      void *userdata);
bool client_queue_command(guiIPC *ipc, int operation_id, const char *command,
                       clientJOB_CALLBACK callback, void *userdata);
bool client_queue_desktop(guiIPC *ipc, clientJOB_CALLBACK callback, void *userdata);
bool client_queue_page(guiIPC *ipc, const cardREGISTRY *registry,
                       cardPAGE page, clientJOB_CALLBACK callback,
                       void *userdata);
size_t client_pump(guiIPC *ipc);
bool client_busy(const guiIPC *ipc);
void client_set_change_callback(guiIPC *ipc, clientCHANGE_CALLBACK callback,
                             void *userdata);

uint64_t client_get_caps(const guiIPC *ipc);
bool client_get_force_unsupported(const guiIPC *ipc);
bool client_get_adv_enabled(const guiIPC *ipc);
bool client_get_dev_enabled(const guiIPC *ipc);
bool client_get_aod_supported(const guiIPC *ipc);
bool client_get_aod_reboot_pending(const guiIPC *ipc);
bool client_has_cap(const guiIPC *ipc, uint64_t cap_mask);
unsigned client_get_update_interval_ms(const guiIPC *ipc);
unsigned client_get_card_columns(const guiIPC *ipc);
bool client_get_card_reposition(const guiIPC *ipc);

void client_set_force_unsupported(guiIPC *ipc, bool force);
void client_set_adv_enabled(guiIPC *ipc, bool enabled);
void client_set_dev_enabled(guiIPC *ipc, bool enabled);
void client_set_aod_reboot_pending(guiIPC *ipc, bool pending);
void client_set_update_interval_ms(guiIPC *ipc, unsigned interval_ms);
void client_set_card_columns(guiIPC *ipc, unsigned columns);
void client_set_card_reposition(guiIPC *ipc, bool enabled);

void client_load_theme_prefs(themePREFS *prefs);
bool client_save_theme_prefs(const themePREFS *prefs);
bool client_load_card_order(const char *page_key, char *out, size_t out_size);
bool client_save_card_order(const char *page_key, const char *order_csv);

#ifdef __cplusplus
}
#endif

#endif /* GTK_CLIENT_H */
