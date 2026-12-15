#ifndef GUI_IPC_H
#define GUI_IPC_H

#include "libc.h"
#include "model.h"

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
} themePREFS;

typedef void (*ipcCHANGE_CALLBACK)(const guiIPC *ipc, void *userdata);

guiIPC *ipc_new(void);
void ipc_free(guiIPC *ipc);

modelSTATE *ipc_model(guiIPC *ipc);
const modelSTATE *ipc_model_const(const guiIPC *ipc);
int ipc_refresh(guiIPC *ipc);
void ipc_set_change_callback(guiIPC *ipc, ipcCHANGE_CALLBACK callback,
                             void *userdata);

uint64_t ipc_get_caps(const guiIPC *ipc);
bool ipc_get_force_unsupported(const guiIPC *ipc);
bool ipc_get_adv_enabled(const guiIPC *ipc);
bool ipc_get_dev_enabled(const guiIPC *ipc);
bool ipc_get_aod_supported(const guiIPC *ipc);
bool ipc_get_aod_reboot_pending(const guiIPC *ipc);
bool ipc_has_cap(const guiIPC *ipc, uint64_t cap_mask);
unsigned ipc_get_update_interval_ms(const guiIPC *ipc);

void ipc_set_force_unsupported(guiIPC *ipc, bool force);
void ipc_set_adv_enabled(guiIPC *ipc, bool enabled);
void ipc_set_dev_enabled(guiIPC *ipc, bool enabled);
void ipc_set_aod_reboot_pending(guiIPC *ipc, bool pending);
void ipc_set_update_interval_ms(guiIPC *ipc, unsigned interval_ms);

void ipc_load_theme_prefs(themePREFS *prefs);
bool ipc_save_theme_prefs(const themePREFS *prefs);

#ifdef __cplusplus
}
#endif

#endif /* GUI_IPC_H */
