#ifndef POPUP_STYLE_H
#define POPUP_STYLE_H

#include "../core/popups.h"

void popup_style_show_kde_sni(uiWINDOW *parent, StubState *stubs);
void popup_style_show_desktop_widgets(uiWINDOW *parent, guiIPC *ipc,
                                      StubState *stubs);
void popup_style_show_telemetry(uiWINDOW *parent, guiIPC *ipc,
                                telemetryKIND kind, const gpuINFO *gpu);

#endif /* POPUP_STYLE_H */
