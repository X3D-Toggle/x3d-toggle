#ifndef GTK_DETACHED_H
#define GTK_DETACHED_H

#include "view.h"

void detached_attach_registry(const cardREGISTRY *registry);
bool detached_start(gtkVIEW *view, guiIPC *ipc);
bool detached_set_enabled(gtkVIEW *view, guiIPC *ipc, bool enabled);
bool detached_enabled(void);
const char *detached_primary_page(void);
void detached_shutdown(void);

#endif /* GTK_DETACHED_H */