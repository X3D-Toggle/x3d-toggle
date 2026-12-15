#ifndef GTK_CORE_WIDGETS_H
#define GTK_CORE_WIDGETS_H

#include "view.h"

#ifdef __cplusplus
extern "C" {
#endif

uiWIDGET *widgets_build_page(const pgCTX *ctx, cardPAGE page,
                             const char *page_id, const char *title);
uiWIDGET *widgets_page_root(cardPAGE page);
void widgets_refresh_page(cardPAGE page);
bool widgets_page_has_dirty(cardPAGE page);
bool widgets_page_has_staged(cardPAGE page);
bool widgets_page_apply_all(cardPAGE page);
void widgets_page_cancel_all(cardPAGE page);
void widgets_page_default_all(cardPAGE page);
void widgets_page_interval_changed(cardPAGE page, unsigned interval_ms);
bool widgets_set_item_text(cardPAGE page, const char *card_id,
                           const char *item_id, const char *text);
void widgets_shutdown(void);

#ifdef __cplusplus
}
#endif

#endif /* GTK_CORE_WIDGETS_H */