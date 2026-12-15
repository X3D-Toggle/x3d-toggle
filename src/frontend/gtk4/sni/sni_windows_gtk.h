#ifndef GTK_SNI_WINDOWS_GTK_H
#define GTK_SNI_WINDOWS_GTK_H

#include "libc.h"
#include "sni_core.h"
#include "../core/view.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct sniWINDOWS_GTK sniWINDOWS_GTK;
typedef bool (*sniCONFIRM_HOOK)(void *userdata);

sniWINDOWS_GTK *sni_windows_gtk_new(const pgCTX *ctx);
void sni_windows_gtk_free(sniWINDOWS_GTK *mgr);

void sni_windows_gtk_open(sniWINDOWS_GTK *mgr, sniMENU_ID id);
void sni_windows_gtk_close_all(sniWINDOWS_GTK *mgr);
void sni_windows_gtk_set_emergency_confirm_hook(sniWINDOWS_GTK *mgr,
                                                sniCONFIRM_HOOK hook,
                                                void *userdata);
bool sni_windows_gtk_has_open_target(const sniWINDOWS_GTK *mgr, sniMENU_ID id);

#ifdef __cplusplus
}
#endif

#endif /* GTK_SNI_WINDOWS_GTK_H */
