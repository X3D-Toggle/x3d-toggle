/* Global App-Level Signal Handlers Header
 * `gtk_handler.h`
 * Binds sidebar row selection, universal sidebar CallToAction buttons,
 * window close-request Dirty-State Safeguard, and global keyboard shortcuts.
 */

#ifndef GTK_HANDLER_H
#define GTK_HANDLER_H

#include "gtk_frame.h"

void handler_bind(X3DgtkFrame *frame);
void handler_on_dirty_notify(GObject *obj, GParamSpec *pspec,
                             gpointer data);

#endif /* GTK_HANDLER_H */
