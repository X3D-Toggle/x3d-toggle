/* Modular Page & Popup Linker Header
 * `gtk_linker.h`
 * Central registry that wires gtk_frame, gtk_ipc, pages/gtk_widgets, and all
 * 10 PageModule slices together without exposing page headers to gtk_frame.
 */

#ifndef GTK_LINKER_H
#define GTK_LINKER_H

#include "gtk_view.h"

void linker_register_types(void);
void linker_init(const PageCtx *ctx);
void linker_mount_all(void);
const PageModule *linker_find_page(const char *page_id);
void linker_refresh_active(const char *page_id);
void linker_activate_page(const char *old_page_id, const char *new_page_id);
void linker_deactivate_all(void);
void linker_notify_interval_changed(guint interval_ms);
void linker_broadcast_hw_mode(const char *mode_upper);

#endif /* _GTK_LINKER_H */
