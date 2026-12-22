#ifndef GTK_PG_YCRUNCHER_H
#define GTK_PG_YCRUNCHER_H

#include "../core/view.h"
#include "ycruncher_facade.h"

#ifdef __cplusplus
extern "C" {
#endif

const pgMODULE *pg_ycruncher_get_module(void);
bool pg_ycruncher_is_available(void);
ycFACADE *pg_ycruncher_facade(void);

#ifdef __cplusplus
}
#endif

#endif /* GTK_PG_YCRUNCHER_H */
