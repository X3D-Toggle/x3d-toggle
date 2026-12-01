/* Main Window Frame Orchestrator Header
 * `gtk_frame.h`
 * Owns main window lifecycle, sidebar navigation, polling cadence, and the
 * uniform Dirty-State Safeguard across all X3dPageModule slices.
 * Strictly zero direct page header dependencies.
 */

#ifndef X3D_GTK_FRAME_H
#define X3D_GTK_FRAME_H

#include "gtk_ipc.h"
#include "gtk_view.h"

typedef struct _X3DgtkFrame X3DgtkFrame;

X3DgtkFrame *frame_new(X3DgtkIpc *ipc, X3DgtkView *view);
void frame_free(X3DgtkFrame *frame);

X3DgtkView *frame_get_view(const X3DgtkFrame *frame);
const char *frame_get_current_page(const X3DgtkFrame *frame);
gboolean frame_is_suppressing_nav(const X3DgtkFrame *frame);
gboolean frame_is_force_closing(const X3DgtkFrame *frame);
void frame_set_force_closing(X3DgtkFrame *frame, gboolean closing);

void frame_sync_sidebar_gating(X3DgtkFrame *frame);
void frame_sync_global_cta(X3DgtkFrame *frame);
void frame_poll_dashboard_now(const X3DgtkFrame *frame);

void frame_perform_switch(X3DgtkFrame *frame, const char *target_page,
                                  gboolean sync_sidebar);
void frame_request_navigate(X3DgtkFrame *frame, const char *target_page,
                                    gboolean sync_sidebar);

#endif /* X3D_GTK_FRAME_H */
