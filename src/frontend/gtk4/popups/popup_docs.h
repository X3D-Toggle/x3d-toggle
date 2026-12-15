#ifndef POPUP_DOCS_H
#define POPUP_DOCS_H

#include "../core/popups.h"

void popup_docs_show_dry_run(uiWINDOW *parent, guiIPC *ipc, StubState *stubs);
void popup_docs_show_journal_maint(uiWINDOW *parent, bool rotate);
void popup_docs_show_viewer(uiWINDOW *parent);

#endif /* POPUP_DOCS_H */
