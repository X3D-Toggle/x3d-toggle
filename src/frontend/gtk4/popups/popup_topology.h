#ifndef POPUP_TOPOLOGY_H
#define POPUP_TOPOLOGY_H

#include "../core/popups.h"

void popup_topology_show_floor_freq(gtkWINDOW *parent, guiIPC *ipc);
void popup_topology_show_map(gtkWINDOW *parent, guiIPC *ipc);
void popup_topology_show_map_with_callback(gtkWINDOW *parent, guiIPC *ipc,
                                           const char *initial_mask,
                                           topologyMASK_CALLBACK on_changed,
                                           void *userdata);

#endif /* POPUP_TOPOLOGY_H */
