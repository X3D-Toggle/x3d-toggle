#ifndef GTK_SNI_LAYER_GTK_H
#define GTK_SNI_LAYER_GTK_H

#include "libc.h"
#include "sni_core.h"

#ifdef __cplusplus
extern "C" {
#endif

bool sni_layer_configure_window(void *gtk_window, const char *ns,
                                const sniPANEL_GEOMETRY *geom);

#ifdef __cplusplus
}
#endif

#endif /* GTK_SNI_LAYER_GTK_H */
