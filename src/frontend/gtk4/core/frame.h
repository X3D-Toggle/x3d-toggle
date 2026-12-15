#ifndef GTK_FRAME_H
#define GTK_FRAME_H

#include "view.h"

typedef struct frameSTATE frameSTATE;

frameSTATE *frame_new(guiIPC *ipc, cardREGISTRY *cards, StubState *stubs,
                      gtkVIEW *view);
void frame_free(frameSTATE *frame);
gtkVIEW *frame_get_view(const frameSTATE *frame);
const char *frame_get_current_page(const frameSTATE *frame);
void frame_sync_sidebar_gating(frameSTATE *frame);
void frame_sync_global_cta(frameSTATE *frame);
void frame_poll_now(frameSTATE *frame);
void frame_request_navigate(frameSTATE *frame, const char *target_page,
                            bool sync_sidebar);
bool frame_handle_shell_action(frameSTATE *frame, uiSHELL_ACTION action);
bool frame_handle_close(frameSTATE *frame);

#endif /* GTK_FRAME_H */
