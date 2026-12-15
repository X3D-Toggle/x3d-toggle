#ifndef GTK_SNI_POPOVER_GTK_H
#define GTK_SNI_POPOVER_GTK_H

#include "../core/client.h"
#include "libc.h"
#include "sni_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct sniPOPOVER_GTK sniPOPOVER_GTK;

typedef struct {
  void (*on_launch_ux)(void *userdata);
  void (*on_open_docs)(void *userdata);
  void (*on_open_sni_style)(void *userdata);
  void (*on_open_dry_run)(void *userdata);
  void *userdata;
} sniPOPOVER_CALLBACKS;

sniPOPOVER_GTK *sni_popover_gtk_new(guiIPC *ipc,
                                    const sniPOPOVER_CALLBACKS *callbacks);
void sni_popover_gtk_free(sniPOPOVER_GTK *pop);

void sni_popover_gtk_toggle(sniPOPOVER_GTK *pop);
void sni_popover_gtk_show(sniPOPOVER_GTK *pop);
void sni_popover_gtk_hide(sniPOPOVER_GTK *pop);
void sni_popover_gtk_sync(sniPOPOVER_GTK *pop, const modelSTATE *model,
                          const char *irq_payload);

bool sni_popover_gtk_is_visible(const sniPOPOVER_GTK *pop);
bool sni_popover_gtk_is_polling(const sniPOPOVER_GTK *pop);
bool sni_popover_gtk_is_advanced_visible(const sniPOPOVER_GTK *pop);
bool sni_popover_gtk_is_irq_expanded(const sniPOPOVER_GTK *pop);
bool sni_popover_gtk_is_pinned(const sniPOPOVER_GTK *pop);
void sni_popover_gtk_set_pinned(sniPOPOVER_GTK *pop, bool pinned);
void sni_popover_gtk_set_theme_mode(sniPOPOVER_GTK *pop, sniTHEME_MODE mode);
sniTHEME_MODE sni_popover_gtk_get_theme_mode(const sniPOPOVER_GTK *pop);
bool sni_popover_gtk_has_user_theme_class(const sniPOPOVER_GTK *pop);
void sni_popover_gtk_notify_child_popup(sniPOPOVER_GTK *pop, bool opened);
void sni_popover_gtk_try_dismiss(sniPOPOVER_GTK *pop);
void sni_popover_gtk_simulate_slider_drag(sniPOPOVER_GTK *pop, sniSLIDER_ID id,
                                          int value, bool release);

#ifdef __cplusplus
}
#endif

#endif /* GTK_SNI_POPOVER_GTK_H */
