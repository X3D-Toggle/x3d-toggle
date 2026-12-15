#ifndef GTK_FRAME_H
#define GTK_FRAME_H

#include "view.h"

typedef struct frameSTATE frameSTATE;
typedef struct sniGDBUS sniGDBUS;
typedef struct sniPOPOVER_GTK sniPOPOVER_GTK;
typedef struct sniWINDOWS_GTK sniWINDOWS_GTK;

frameSTATE *frame_new(guiIPC *ipc, cardREGISTRY *cards, gtkVIEW *view);
void frame_free(frameSTATE *frame);
gtkVIEW *frame_get_view(const frameSTATE *frame);
const char *frame_get_current_page(const frameSTATE *frame);
void frame_sync_sidebar_gating(frameSTATE *frame);
void frame_sync_global_cta(frameSTATE *frame);
void frame_poll_now(frameSTATE *frame);
void frame_request_navigate(frameSTATE *frame, const char *target_page,
                            bool sync_sidebar);
bool frame_handle_shell_action(frameSTATE *frame, shellACTION action);
bool frame_handle_close(frameSTATE *frame);

void frame_set_sni_tray_mode(frameSTATE *frame, gtkAPP *app,
                             bool start_in_tray);
bool frame_sni_is_active(const frameSTATE *frame);
bool frame_sni_is_app_held(const frameSTATE *frame);
void frame_sni_toggle_popover(frameSTATE *frame);
void frame_raise_main_window(frameSTATE *frame);
void frame_request_explicit_exit(frameSTATE *frame);
sniGDBUS *frame_sni_gdbus(frameSTATE *frame);
sniPOPOVER_GTK *frame_sni_popover(frameSTATE *frame);
sniWINDOWS_GTK *frame_sni_windows(frameSTATE *frame);

#endif /* GTK_FRAME_H */
