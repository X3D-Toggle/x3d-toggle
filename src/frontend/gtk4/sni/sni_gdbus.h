#ifndef GTK_SNI_GDBUS_H
#define GTK_SNI_GDBUS_H

#include "libc.h"
#include "sni_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct sniGDBUS sniGDBUS;

typedef struct {
  void (*on_activate)(int x, int y, void *userdata);
  void (*on_menu_item)(sniMENU_ID id, void *userdata);
  void *userdata;
} sniGDBUS_CALLBACKS;

sniGDBUS *sni_gdbus_new(const sniGDBUS_CALLBACKS *callbacks);
bool sni_gdbus_start(sniGDBUS *ctx);
bool sni_gdbus_start_on_connection(sniGDBUS *ctx, void *gdbus_conn);
void sni_gdbus_update(sniGDBUS *ctx, const sniSTATE *state);
bool sni_gdbus_is_registered(const sniGDBUS *ctx);
const char *sni_gdbus_unique_name(const sniGDBUS *ctx);
void sni_gdbus_stop(sniGDBUS *ctx);
void sni_gdbus_free(sniGDBUS *ctx);

#ifdef __cplusplus
}
#endif

#endif /* GTK_SNI_GDBUS_H */
