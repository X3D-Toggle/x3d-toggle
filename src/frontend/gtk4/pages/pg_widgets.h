#ifndef PG_WIDGETS_H
#define PG_WIDGETS_H

#include "../core/view.h"

const pgMODULE *pg_widgets_get_module(void);
gtkWIDGET *pg_widgets_build_desktop_section(const pgCTX *ctx);
void pg_widgets_refresh_desktop_section(const pgCTX *ctx);

#endif /* PG_WIDGETS_H */
