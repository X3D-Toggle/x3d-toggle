#ifndef GTK_API_HEADERS_H
#define GTK_API_HEADERS_H

#if defined(GUI_BUILD) || defined(SYSTEM_LIBC_BUILD)
#include "libc.h"
#else
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gtkAPP_IMPL gtkAPP;
typedef struct shellSTATE_IMPL shellSTATE;
typedef struct gtkWINDOW_IMPL gtkWINDOW;
typedef struct gtkWIDGET_IMPL gtkWIDGET;
typedef struct dialogSTATE_IMPL dialogSTATE;
typedef struct toastSTATE_IMPL toastSTATE;
typedef struct timerSTATE_IMPL timerSTATE;
typedef struct sliderSTATE_IMPL sliderSTATE;
typedef struct fdWATCH_IMPL fdWATCH;

typedef enum {
  FILE_PICK_OPEN = 0,
  FILE_PICK_SAVE,
  FILE_PICK_FOLDER
} filePICK_MODE;

typedef enum {
  DIALOG_CANCEL = 0,
  DIALOG_DISCARD,
  DIALOG_SAVE,
  DIALOG_CONFIRM
} dialogCHOICE;

typedef enum {
  DIALOG_EXTERNAL_TERMINAL = 0,
  DIALOG_EXTERNAL_TEXT,
  DIALOG_EXTERNAL_MESSAGE
} dialogEXTERNAL_KIND;

typedef enum {
  SHELL_ACTION_APPLY = 0,
  SHELL_ACTION_CANCEL,
  SHELL_ACTION_DEFAULT,
  SHELL_ACTION_QUIT,
  SHELL_ACTION_BACK
} shellACTION;

typedef struct {
  unsigned theme_index;
  unsigned color_index;
  unsigned font_index;
  int font_size_pt;
  unsigned update_interval_ms;
} themeVIEW_PREFS;

typedef enum {
  CONTROL_ALIGN_FILL = 0,
  CONTROL_ALIGN_START,
  CONTROL_ALIGN_END,
  CONTROL_ALIGN_CENTER
} controlALIGN;

typedef struct {
  const char *key;
  const char *value;
} controlKV_ROW;

#define TELEMETRY_VISUAL_MAX_METRICS 6
#define TELEMETRY_VISUAL_MAX_ROWS 8

typedef struct {
  char name[32];
  char unit[16];
  double value;
  double maximum;
} telemetryVISUAL_METRIC;

typedef struct {
  char subtitle[192];
  char row_keys[TELEMETRY_VISUAL_MAX_ROWS][32];
  char row_values[TELEMETRY_VISUAL_MAX_ROWS][192];
  size_t row_count;
  unsigned key_column_width;
  telemetryVISUAL_METRIC metrics[TELEMETRY_VISUAL_MAX_METRICS];
  size_t metric_count;
} telemetryVISUAL_DATA;

typedef bool (*telemetryVISUAL_SAMPLER)(telemetryVISUAL_DATA *out,
                                        void *userdata);
typedef void (*telemetrySCOPE_CALLBACK)(unsigned selected_index,
                                        void *userdata);

typedef struct {
  const char *id;
  const char *label;
  dialogCHOICE choice;
  bool suggested;
  bool destructive;
} dialogACTION;

typedef void (*appACTIVATE_CALLBACK)(gtkAPP *app, void *userdata);
typedef int (*appCOMMAND_CALLBACK)(gtkAPP *app, int argc, char **argv,
                                        void *userdata);
typedef void (*widgetCALLBACK)(gtkWIDGET *widget, void *userdata);
typedef bool (*widgetAPPLY_CALLBACK)(gtkWIDGET *widget, void *userdata);
typedef bool (*timerCALLBACK)(void *userdata);
typedef bool (*fdWATCH_CALLBACK)(int fd, void *userdata);
typedef void (*filePICK_CALLBACK)(const char *path, void *userdata);
typedef void (*destroyCALLBACK)(void *userdata);
typedef void (*dialogCALLBACK)(dialogCHOICE choice, void *userdata);
typedef void (*navigationCALLBACK)(const char *page_id, void *userdata);
typedef bool (*shellCLOSE_CALLBACK)(void *userdata);
typedef bool (*shellACTION_CALLBACK)(shellACTION action, void *userdata);
typedef void (*cardORDER_CALLBACK)(const char *page_key, const char *order_csv,
                                   void *userdata);
typedef bool (*dialogEXTERNAL_CALLBACK)(dialogEXTERNAL_KIND kind,
                                         gtkWINDOW *parent,
                                         const char *payload,
                                         void *userdata);

typedef struct {
  appACTIVATE_CALLBACK activate;
  appACTIVATE_CALLBACK shutdown;
  appCOMMAND_CALLBACK command_line;
  void *userdata;
} appCALLBACKS;

bool app_types_register(void);

gtkAPP *app_new(const char *application_id,
                  const appCALLBACKS *callbacks);
int app_run(gtkAPP *app, int argc, char **argv);
void app_hold(gtkAPP *app);
void app_release(gtkAPP *app);
void app_quit(gtkAPP *app);
void app_unref(gtkAPP *app);
void app_open_uri(gtkWINDOW *parent, const char *uri);

shellSTATE *shell_new(gtkAPP *app);
void shell_free(shellSTATE *shell);
void shell_present(shellSTATE *shell);
void shell_hide(shellSTATE *shell);
bool shell_is_visible(const shellSTATE *shell);
void shell_close(shellSTATE *shell);
gtkWINDOW *shell_window(shellSTATE *shell);
toastSTATE *shell_toast(shellSTATE *shell);
gtkWIDGET *shell_add_page(shellSTATE *shell, const char *page_id,
                            const char *title);
void shell_show_page(shellSTATE *shell, const char *page_id);
const char *shell_visible_page(const shellSTATE *shell);
bool shell_add_navigation(shellSTATE *shell, const char *page_id,
                             const char *title, bool subnav, bool hidden);
void shell_add_separator(shellSTATE *shell);
void shell_set_navigation_visible(shellSTATE *shell, const char *page_id,
                                     bool visible);
void shell_select_navigation(shellSTATE *shell, const char *page_id);
void shell_set_actions(shellSTATE *shell, bool can_apply, bool can_cancel,
                          bool can_default);
void shell_set_actions_visible(shellSTATE *shell, bool visible);
void shell_hide_sidebar(shellSTATE *shell);
void shell_connect_navigation(shellSTATE *shell,
                                 navigationCALLBACK callback,
                                 void *userdata);
void shell_connect_action(shellSTATE *shell,
                             shellACTION_CALLBACK callback, void *userdata);
void shell_connect_close(shellSTATE *shell, shellCLOSE_CALLBACK callback,
                            void *userdata);

bool theme_init(void);
bool theme_apply(const themeVIEW_PREFS *prefs);
void theme_shutdown(void);

bool resource_read_text(const char *resource_path, char *out,
                           size_t out_size);
bool resource_exists(const char *resource_path);

timerSTATE *timer_add(unsigned interval_ms, bool repeat,
                      timerCALLBACK callback, void *userdata,
                      destroyCALLBACK destroy);
void timer_remove(timerSTATE *timer);
fdWATCH *fd_watch_add(int fd, fdWATCH_CALLBACK callback, void *userdata,
                      destroyCALLBACK destroy);
void fd_watch_remove(fdWATCH *watch);

bool window_apply_hints(gtkWINDOW *window, bool sticky, bool below);
gtkWINDOW *window_new(gtkWINDOW *parent, const char *title, int width,
                        int height, bool modal, gtkWIDGET **content_out);
gtkWINDOW *window_new_with_header_widget(gtkWINDOW *parent, const char *title,
                                         int width, int height, bool modal,
                                         gtkWIDGET *title_widget,
                                         gtkWIDGET **content_out);
void window_set_default_action(gtkWINDOW *window, gtkWIDGET *button);
gtkWINDOW *window_telemetry_visualizer_new(gtkWINDOW *parent, const char *title,
                                           unsigned interval_ms,
                                           telemetryVISUAL_SAMPLER sampler,
                                           void *userdata,
                                           destroyCALLBACK destroy);
gtkWINDOW *window_telemetry_visualizer_new_scoped(
    gtkWINDOW *parent, const char *title, unsigned interval_ms,
    const char *const *scope_labels, size_t scope_count, unsigned initial_scope,
    telemetrySCOPE_CALLBACK on_scope_changed, telemetryVISUAL_SAMPLER sampler,
    void *userdata, destroyCALLBACK destroy);
void window_present(gtkWINDOW *window);
void window_close(gtkWINDOW *window);
void window_set_resizable(gtkWINDOW *window, bool resizable);
void window_set_size(gtkWINDOW *window, int width, int height);
bool window_get_size(gtkWINDOW *window, int *width, int *height);
typedef void (*windowBOOL_CALLBACK)(gtkWINDOW *window, bool value,
                                    void *userdata);
bool window_is_maximized(const gtkWINDOW *window);
void window_connect_maximized(gtkWINDOW *window,
                              windowBOOL_CALLBACK callback, void *userdata);
void window_set_destroy_with_parent(gtkWINDOW *window, bool enabled);
void window_connect_destroy(gtkWINDOW *window, destroyCALLBACK callback,
                            void *userdata);

dialogSTATE *dialog_choice(gtkWINDOW *parent, const char *heading,
                           const char *body,
                           const dialogACTION *actions,
                           size_t action_count,
                           dialogCHOICE default_choice,
                           dialogCHOICE close_choice,
                           dialogCALLBACK callback, void *userdata,
                           destroyCALLBACK destroy);
void dialog_external_set(dialogEXTERNAL_CALLBACK callback,
                            void *userdata);
bool dialog_external_run(dialogEXTERNAL_KIND kind, gtkWINDOW *parent,
                            const char *payload);
void dialog_file_pick(gtkWINDOW *parent, const char *title, filePICK_MODE mode,
                      const char *initial_path, filePICK_CALLBACK callback,
                      void *userdata);

bool toast_show(toastSTATE *host, const char *message,
                   unsigned timeout_ms);

gtkWIDGET *card_current_new(const char *title, bool clickable);
gtkWIDGET *card_current_body(gtkWIDGET *widget);
void card_current_add_header_suffix(gtkWIDGET *widget, gtkWIDGET *suffix);
void card_current_connect_activated(gtkWIDGET *widget,
                                         widgetCALLBACK callback,
                                         void *userdata);
void card_current_set_hover_hint(gtkWIDGET *widget, const char *hint);

gtkWIDGET *staged_new(const char *title, bool standalone);
gtkWIDGET *staged_body(gtkWIDGET *widget);
void staged_add_header_suffix(gtkWIDGET *widget, gtkWIDGET *suffix);
void staged_add_left_action(gtkWIDGET *widget, gtkWIDGET *action);
void staged_set_grid_items(gtkWIDGET *widget,
                                     gtkWIDGET *const *items,
                                     size_t item_count);
void staged_set_action_bar(gtkWIDGET *widget,
                                     gtkWIDGET *const *items,
                                     size_t item_count);
void staged_set_action_bar_visible(gtkWIDGET *widget, bool visible);
void staged_watch_control(gtkWIDGET *widget, gtkWIDGET *control);
bool staged_get_syncing(const gtkWIDGET *widget);
void staged_set_syncing(gtkWIDGET *widget, bool syncing);
bool staged_get_dirty(const gtkWIDGET *widget);
void staged_set_dirty(gtkWIDGET *widget, bool dirty);
bool staged_apply(gtkWIDGET *widget);
void staged_cancel(gtkWIDGET *widget);
void staged_default(gtkWIDGET *widget);
void staged_connect_default(gtkWIDGET *widget,
                                      widgetCALLBACK callback,
                                      void *userdata);
void staged_connect_cancel(gtkWIDGET *widget,
                                     widgetCALLBACK callback,
                                     void *userdata);
void staged_connect_apply(gtkWIDGET *widget,
                                    widgetAPPLY_CALLBACK callback,
                                    void *userdata);
void staged_connect_close(gtkWIDGET *widget,
                                    widgetCALLBACK callback,
                                    void *userdata);
void staged_connect_dirty(gtkWIDGET *widget,
                                    widgetCALLBACK callback,
                                    void *userdata);

gtkWIDGET *immediate_new(const char *title);
gtkWIDGET *immediate_body(gtkWIDGET *widget);
void immediate_set_grid_items(gtkWIDGET *widget,
                                        gtkWIDGET *const *items,
                                        size_t item_count);
void immediate_set_action_bar(gtkWIDGET *widget,
                                        gtkWIDGET *const *items,
                                        size_t item_count);

gtkWIDGET *danger_new(const char *title, const char *description,
                               const char *button_label,
                               const char *confirm_heading,
                               const char *confirm_body);
void danger_connect_confirmed(gtkWIDGET *widget,
                                        widgetCALLBACK callback,
                                        void *userdata);

gtkWIDGET *control_grid_new(void);
void control_grid_pack_centered(gtkWIDGET *grid, gtkWIDGET *const *items,
                           size_t item_count);
void control_grid_pack_columns(gtkWIDGET *grid, gtkWIDGET *const *items,
                               size_t item_count, unsigned cols);
void control_grid_attach(gtkWIDGET *grid, gtkWIDGET *item, unsigned column,
                    unsigned row, unsigned width, unsigned height);
void control_grid_set_homogeneous(gtkWIDGET *grid, bool columns, bool rows);
void control_grid_set_spacing(gtkWIDGET *grid, unsigned column_spacing,
                              unsigned row_spacing);
gtkWIDGET *control_grid_child_at(gtkWIDGET *grid, int column, int row);
gtkWIDGET *control_card_grid_new(unsigned columns);
void control_card_grid_append(gtkWIDGET *card_grid, gtkWIDGET *card);
void control_card_grid_append_named(gtkWIDGET *card_grid, gtkWIDGET *card,
                                    const char *card_id);
void control_card_grid_set_column_banner(gtkWIDGET *card_grid, unsigned column,
                                         gtkWIDGET *banner);
void control_card_grid_set_columns(gtkWIDGET *card_grid, unsigned columns);
void control_card_grid_set_reposition(gtkWIDGET *card_grid, bool enabled);
void control_card_grid_set_order(gtkWIDGET *card_grid, const char *order_csv);
bool control_card_grid_get_order(const gtkWIDGET *card_grid, char *out,
                                 size_t out_size);
bool control_card_grid_move(gtkWIDGET *card_grid, const char *src_id,
                            const char *dst_id);
bool control_card_grid_move_to_column(gtkWIDGET *card_grid, const char *src_id,
                                      unsigned column);
void control_card_grid_connect_reordered(gtkWIDGET *card_grid,
                                         const char *page_key,
                                         cardORDER_CALLBACK callback,
                                         void *userdata);
void control_card_grid_relayout(gtkWIDGET *card_grid);
void control_card_grid_set_expand_cards(gtkWIDGET *card_grid, bool expand,
                                        gtkWIDGET *priority_card);
gtkWIDGET *control_box_new(bool vertical, unsigned spacing);
gtkWIDGET *control_label_new(const char *text);
void control_label_set_text(gtkWIDGET *label, const char *text);
void control_label_set_kv_rows(gtkWIDGET *label, const controlKV_ROW *rows,
                               size_t count, unsigned indent_spaces,
                               unsigned key_column_width);
void control_label_set_kv_inline(gtkWIDGET *label, const char *key,
                                 const char *value);
void control_label_set_ellipsize(gtkWIDGET *label, bool enabled);
void control_label_set_selectable(gtkWIDGET *label, bool selectable);
gtkWIDGET *control_toggle_new(const char *label);
gtkWIDGET *control_checkbox_new(const char *label);
gtkWIDGET *control_progress_bar_new(void);
void control_progress_bar_set(gtkWIDGET *bar, double fraction,
                              const char *text);
gtkWIDGET *control_popup_button_new(const char *label);
gtkWIDGET *control_action_button_new(const char *label);
gtkWIDGET *control_action_bar_new(gtkWIDGET *const *buttons, size_t count);
gtkWIDGET *control_button_new(const char *label);
gtkWIDGET *control_entry_new(const char *placeholder);
gtkWIDGET *control_number_new(int minimum, int maximum, int step, int initial);
gtkWIDGET *control_dropdown_new(const char *const *labels, size_t label_count);
void control_dropdown_set_compact_closed(gtkWIDGET *dropdown);
void control_dropdown_set_items(gtkWIDGET *dropdown, const char *const *labels,
                                size_t label_count);
gtkWIDGET *control_list_box_new(void);
void control_list_box_clear(gtkWIDGET *list_box);
void control_list_box_append_row(gtkWIDGET *list_box, const char *row_id,
                                 const char *text);
int control_list_box_selected_index(const gtkWIDGET *list_box);
bool control_list_box_selected_id(const gtkWIDGET *list_box, char *out,
                                  size_t out_size);
gtkWIDGET *control_text_view_new(const char *text, bool editable);
void control_text_view_set_plain(gtkWIDGET *widget, const char *text);
void control_text_view_append(gtkWIDGET *widget, const char *text);
void control_text_view_set_markdown(gtkWIDGET *widget, const char *markdown);
void control_text_view_scroll_end(gtkWIDGET *widget);
gtkWIDGET *control_scrolled_new(gtkWIDGET *child);
gtkWIDGET *control_expander_new(const char *label, gtkWIDGET *child);

sliderSTATE *control_slider_new(double minimum, double maximum, double step,
                        double initial, const char *unit);
gtkWIDGET *control_slider_widget(sliderSTATE *slider);
void control_slider_set_bounds(sliderSTATE *slider, double minimum, double maximum,
                          double step);
void control_slider_set_value(sliderSTATE *slider, double value);
int control_slider_get_int(sliderSTATE *slider);

void widget_set_text(gtkWIDGET *widget, const char *text);
bool widget_get_text(const gtkWIDGET *widget, char *out, size_t out_size);
void widget_set_active(gtkWIDGET *widget, bool active);
bool widget_get_active(const gtkWIDGET *widget);
void widget_set_int(gtkWIDGET *widget, int value);
int widget_get_int(const gtkWIDGET *widget);
void widget_set_selected(gtkWIDGET *widget, unsigned index);
unsigned widget_get_selected(const gtkWIDGET *widget);
void widget_set_css_class(gtkWIDGET *widget, const char *css_class);
void widget_remove_css_class(gtkWIDGET *widget, const char *css_class);
void widget_set_size_request(gtkWIDGET *widget, int width, int height);
void widget_set_align(gtkWIDGET *widget, controlALIGN halign,
                      controlALIGN valign);
void widget_set_margins(gtkWIDGET *widget, int start, int end, int top,
                        int bottom);
void widget_set_expand(gtkWIDGET *widget, bool horizontal, bool vertical);
void widget_connect_clicked(gtkWIDGET *widget, widgetCALLBACK callback,
                               void *userdata);
void widget_connect_changed(gtkWIDGET *widget, widgetCALLBACK callback,
                               void *userdata);

gtkWIDGET *control_form_row_new(const char *title, const char *subtitle,
                          gtkWIDGET *control);
gtkWIDGET *control_live_toggle_row_new(const char *title, const char *subtitle,
                                 gtkWIDGET **toggle_out);
gtkWIDGET *control_subsection_label_new(const char *title);
gtkWIDGET *control_page_header_new(const char *title);
gtkWIDGET *control_page_box_new(gtkWIDGET *stack, const char *page_name,
                          const char *title);

void widget_append(gtkWIDGET *parent, gtkWIDGET *child);
void widget_set_visible(gtkWIDGET *widget, bool visible);
void widget_set_sensitive(gtkWIDGET *widget, bool sensitive);
void widget_set_tooltip(gtkWIDGET *widget, const char *text);

bool widget_tree_has_staged(const gtkWIDGET *root);
bool widget_tree_has_dirty(const gtkWIDGET *root);
bool widget_tree_apply_dirty(gtkWIDGET *root);
void widget_tree_cancel_dirty(gtkWIDGET *root);
void widget_tree_default_all(gtkWIDGET *root);
void widget_tree_connect_dirty(gtkWIDGET *root, widgetCALLBACK callback,
                           void *userdata);

#ifdef __cplusplus
}
#endif

#endif /* GTK_API_HEADERS_H */