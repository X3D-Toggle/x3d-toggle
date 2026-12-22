#ifndef POPUP_DOCS_H
#define POPUP_DOCS_H

#include "../core/popups.h"

void popup_docs_show_dry_run(gtkWINDOW *parent, guiIPC *ipc);
void popup_docs_show_journal_maint(gtkWINDOW *parent, bool rotate);
void popup_docs_show_viewer(gtkWINDOW *parent);
void popup_docs_show_observer(gtkWINDOW *parent, guiIPC *ipc);
void popup_docs_show_coredumps(gtkWINDOW *parent);

#endif /* POPUP_DOCS_H */
