#ifndef GTK_CORE_WIDGETS_H
#define GTK_CORE_WIDGETS_H

#include "view.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  const char *command;
  const char *card_id;
  const char *item_id;
  char value[CARD_TEXT_MAX];
} widgetOP;

typedef void (*widgetSNAPSHOT_CALLBACK)(const clientPAGE_SNAPSHOT *snapshot,
                                        void *userdata);

void widgets_op_command(widgetOP *op, const char *command);
void widgets_op_item(widgetOP *op, const char *card_id, const char *item_id,
                     const char *value);
bool widgets_queue_staged_ops(const pgCTX *ctx, gtkWIDGET *staged_card,
                              const widgetOP *ops, size_t op_count,
                              widgetCALLBACK on_success, void *userdata);
bool widgets_request_snapshot(const pgCTX *ctx, cardPAGE page,
                              widgetSNAPSHOT_CALLBACK callback,
                              void *userdata);
const char *widgets_snapshot_text(const clientPAGE_SNAPSHOT *snapshot,
                                  const cardREGISTRY *cards,
                                  const char *card_id, const char *item_id);
bool widgets_text_is_true(const char *text);

gtkWIDGET *widgets_build_page(const pgCTX *ctx, cardPAGE page,
                             const char *page_id, const char *title);
gtkWIDGET *widgets_build_standalone_card(const pgCTX *ctx,
                                         const cardSPEC *spec);
void widgets_destroy_standalone_card(const char *card_id);
void widgets_register_page_root(cardPAGE page, gtkWIDGET *root);
void widgets_register_card_grid(cardPAGE page, gtkWIDGET *grid);
void widgets_register_extra_card_grid(const char *page_key, gtkWIDGET *grid);
void widgets_set_card_columns(unsigned columns);
void widgets_set_card_reposition(bool enabled);
void widgets_append_dropin_cards(const pgCTX *ctx, cardPAGE page,
                                 gtkWIDGET *page_root);
void widgets_refresh_dropin_cards(cardPAGE page);
void widgets_bind_cap(gtkWIDGET *widget, uint64_t cap_mask);
void widgets_sync_caps(const guiIPC *ipc);
bool widgets_queue_staged_commands(const pgCTX *ctx, gtkWIDGET *staged_card,
                                   const char *const *commands,
                                   size_t command_count,
                                   widgetCALLBACK on_success, void *userdata);
gtkWIDGET *widgets_page_root(cardPAGE page);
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