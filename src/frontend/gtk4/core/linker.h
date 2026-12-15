#ifndef GTK_LINKER_H
#define GTK_LINKER_H

#include "view.h"

void linker_init(const pgCTX *ctx);
void linker_mount_all(void);
const pgMODULE *linker_find_page(const char *page_id);
void linker_refresh_active(const char *page_id);
void linker_activate_page(const char *old_page_id, const char *new_page_id);
void linker_deactivate_all(void);
void linker_notify_interval_changed(unsigned interval_ms);
void linker_broadcast_hw_mode(const char *mode_upper);

#endif /* GTK_LINKER_H */
