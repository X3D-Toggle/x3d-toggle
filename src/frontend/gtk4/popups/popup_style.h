#ifndef POPUP_STYLE_H
#define POPUP_STYLE_H

#include "../core/popups.h"

void popup_style_show_kde_sni(gtkWINDOW *parent, guiIPC *ipc);
void popup_style_show_desktop_widgets(gtkWINDOW *parent, guiIPC *ipc);
void popup_style_show_telemetry(gtkWINDOW *parent, guiIPC *ipc,
                                telemetryKIND kind, const gpuINFO *gpu);
void popup_style_show_hardware_modes(gtkWINDOW *parent, guiIPC *ipc,
                                     void (*on_applied)(void *userdata),
                                     void *userdata);

#endif /* POPUP_STYLE_H */
