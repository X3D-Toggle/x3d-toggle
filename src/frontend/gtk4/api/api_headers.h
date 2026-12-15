#ifndef GTK_API_HEADERS_H
#define GTK_API_HEADERS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct uiApp uiAPP;
typedef struct uiShell uiSHELL;
typedef struct uiWindow uiWINDOW;
typedef struct uiWidget uiWIDGET;
typedef struct uiDialog uiDIALOG;
typedef struct uiToast uiTOAST;
typedef struct uiTimer uiTIMER;
typedef struct uiSlider uiSLIDER;

typedef enum {
  UI_DIALOG_CANCEL = 0,
  UI_DIALOG_DISCARD,
  UI_DIALOG_SAVE,
  UI_DIALOG_CONFIRM
} uiDIALOG_CHOICE;

typedef enum {
  UI_EXTERNAL_DIALOG_TERMINAL = 0,
  UI_EXTERNAL_DIALOG_TEXT,
  UI_EXTERNAL_DIALOG_MESSAGE
} uiEXTERNAL_DIALOG_KIND;

typedef enum {
  UI_SHELL_ACTION_APPLY = 0,
  UI_SHELL_ACTION_CANCEL,
  UI_SHELL_ACTION_DEFAULT,
  UI_SHELL_ACTION_QUIT,
  UI_SHELL_ACTION_BACK
} uiSHELL_ACTION;

typedef struct {
  unsigned theme_index;
  unsigned color_index;
  unsigned font_index;
  int font_size_pt;
  unsigned update_interval_ms;
} uiTHEME_PREFS;

typedef struct {
  const char *id;
  const char *label;
  uiDIALOG_CHOICE choice;
  bool suggested;
  bool destructive;
} uiDIALOG_ACTION;

typedef void (*uiAppCallback)(uiAPP *app, void *userdata);
typedef int (*uiAppCommandLineCallback)(uiAPP *app, int argc, char **argv,
                                        void *userdata);
typedef void (*uiWidgetCallback)(uiWIDGET *widget, void *userdata);
typedef bool (*uiWidgetApplyCallback)(uiWIDGET *widget, void *userdata);
typedef bool (*uiTimerCallback)(void *userdata);
typedef void (*uiDestroyCallback)(void *userdata);
typedef void (*uiDialogCallback)(uiDIALOG_CHOICE choice, void *userdata);
typedef void (*uiNavigationCallback)(const char *page_id, void *userdata);
typedef bool (*uiShellCloseCallback)(void *userdata);
typedef bool (*uiShellActionCallback)(uiSHELL_ACTION action, void *userdata);
typedef bool (*uiExternalDialogCallback)(uiEXTERNAL_DIALOG_KIND kind,
                                         uiWINDOW *parent,
                                         const char *payload,
                                         void *userdata);

typedef struct {
  uiAppCallback activate;
  uiAppCallback shutdown;
  uiAppCommandLineCallback command_line;
  void *userdata;
} uiAPP_CALLBACKS;

bool ui_types_register(void);

uiAPP *ui_app_new(const char *application_id,
                  const uiAPP_CALLBACKS *callbacks);
int ui_app_run(uiAPP *app, int argc, char **argv);
void ui_app_unref(uiAPP *app);

uiSHELL *ui_shell_new(uiAPP *app);
void ui_shell_free(uiSHELL *shell);
void ui_shell_present(uiSHELL *shell);
void ui_shell_close(uiSHELL *shell);
uiWINDOW *ui_shell_window(uiSHELL *shell);
uiTOAST *ui_shell_toast(uiSHELL *shell);
uiWIDGET *ui_shell_add_page(uiSHELL *shell, const char *page_id,
                            const char *title);
void ui_shell_show_page(uiSHELL *shell, const char *page_id);
bool ui_shell_add_navigation(uiSHELL *shell, const char *page_id,
                             const char *title, bool subnav, bool hidden);
void ui_shell_add_separator(uiSHELL *shell);
void ui_shell_set_navigation_visible(uiSHELL *shell, const char *page_id,
                                     bool visible);
void ui_shell_select_navigation(uiSHELL *shell, const char *page_id);
void ui_shell_set_actions(uiSHELL *shell, bool can_apply, bool can_cancel,
                          bool can_default);
void ui_shell_hide_sidebar(uiSHELL *shell);
void ui_shell_connect_navigation(uiSHELL *shell,
                                 uiNavigationCallback callback,
                                 void *userdata);
void ui_shell_connect_action(uiSHELL *shell,
                             uiShellActionCallback callback, void *userdata);
void ui_shell_connect_close(uiSHELL *shell, uiShellCloseCallback callback,
                            void *userdata);

bool ui_theme_init(void);
bool ui_theme_apply(const uiTHEME_PREFS *prefs);
void ui_theme_shutdown(void);

bool ui_resource_read_text(const char *resource_path, char *out,
                           size_t out_size);
bool ui_resource_exists(const char *resource_path);

uiTIMER *ui_timer_add(unsigned interval_ms, bool repeat,
                      uiTimerCallback callback, void *userdata,
                      uiDestroyCallback destroy);
void ui_timer_remove(uiTIMER *timer);

bool ui_window_apply_hints(uiWINDOW *window, bool sticky, bool below);
uiWINDOW *ui_window_new(uiWINDOW *parent, const char *title, int width,
                        int height, bool modal, uiWIDGET **content_out);
void ui_window_present(uiWINDOW *window);
void ui_window_close(uiWINDOW *window);
void ui_window_set_resizable(uiWINDOW *window, bool resizable);
void ui_window_set_size(uiWINDOW *window, int width, int height);
bool ui_window_get_size(uiWINDOW *window, int *width, int *height);
void ui_window_set_destroy_with_parent(uiWINDOW *window, bool enabled);

uiDIALOG *ui_dialog_choice(uiWINDOW *parent, const char *heading,
                           const char *body,
                           const uiDIALOG_ACTION *actions,
                           size_t action_count,
                           uiDIALOG_CHOICE default_choice,
                           uiDIALOG_CHOICE close_choice,
                           uiDialogCallback callback, void *userdata,
                           uiDestroyCallback destroy);
void ui_external_dialog_set(uiExternalDialogCallback callback,
                            void *userdata);
bool ui_external_dialog_run(uiEXTERNAL_DIALOG_KIND kind, uiWINDOW *parent,
                            const char *payload);

bool ui_toast_show(uiTOAST *host, const char *message,
                   unsigned timeout_ms);

uiWIDGET *ui_current_widget_new(const char *title, bool clickable);
uiWIDGET *ui_current_widget_body(uiWIDGET *widget);
void ui_current_widget_add_header_suffix(uiWIDGET *widget, uiWIDGET *suffix);
void ui_current_widget_connect_activated(uiWIDGET *widget,
                                         uiWidgetCallback callback,
                                         void *userdata);

uiWIDGET *ui_staged_widget_new(const char *title, bool standalone);
uiWIDGET *ui_staged_widget_body(uiWIDGET *widget);
void ui_staged_widget_add_header_suffix(uiWIDGET *widget, uiWIDGET *suffix);
void ui_staged_widget_add_left_action(uiWIDGET *widget, uiWIDGET *action);
void ui_staged_widget_set_grid_items(uiWIDGET *widget,
                                     uiWIDGET *const *items,
                                     size_t item_count);
void ui_staged_widget_watch_control(uiWIDGET *widget, uiWIDGET *control);
bool ui_staged_widget_get_syncing(const uiWIDGET *widget);
void ui_staged_widget_set_syncing(uiWIDGET *widget, bool syncing);
bool ui_staged_widget_get_dirty(const uiWIDGET *widget);
void ui_staged_widget_set_dirty(uiWIDGET *widget, bool dirty);
bool ui_staged_widget_apply(uiWIDGET *widget);
void ui_staged_widget_cancel(uiWIDGET *widget);
void ui_staged_widget_default(uiWIDGET *widget);
void ui_staged_widget_connect_default(uiWIDGET *widget,
                                      uiWidgetCallback callback,
                                      void *userdata);
void ui_staged_widget_connect_cancel(uiWIDGET *widget,
                                     uiWidgetCallback callback,
                                     void *userdata);
void ui_staged_widget_connect_apply(uiWIDGET *widget,
                                    uiWidgetApplyCallback callback,
                                    void *userdata);
void ui_staged_widget_connect_close(uiWIDGET *widget,
                                    uiWidgetCallback callback,
                                    void *userdata);
void ui_staged_widget_connect_dirty(uiWIDGET *widget,
                                    uiWidgetCallback callback,
                                    void *userdata);

uiWIDGET *ui_immediate_widget_new(const char *title);
uiWIDGET *ui_immediate_widget_body(uiWIDGET *widget);
void ui_immediate_widget_set_grid_items(uiWIDGET *widget,
                                        uiWIDGET *const *items,
                                        size_t item_count);

uiWIDGET *ui_danger_widget_new(const char *title, const char *description,
                               const char *button_label,
                               const char *confirm_heading,
                               const char *confirm_body);
void ui_danger_widget_connect_confirmed(uiWIDGET *widget,
                                        uiWidgetCallback callback,
                                        void *userdata);

uiWIDGET *ui_grid_new(void);
void ui_grid_pack_centered(uiWIDGET *grid, uiWIDGET *const *items,
                           size_t item_count);
void ui_grid_attach(uiWIDGET *grid, uiWIDGET *item, unsigned column,
                    unsigned row, unsigned width, unsigned height);
uiWIDGET *ui_box_new(bool vertical, unsigned spacing);
uiWIDGET *ui_label_new(const char *text);
void ui_label_set_text(uiWIDGET *label, const char *text);
uiWIDGET *ui_toggle_new(const char *label);
uiWIDGET *ui_popup_button_new(const char *label);
uiWIDGET *ui_button_new(const char *label);
uiWIDGET *ui_entry_new(const char *placeholder);
uiWIDGET *ui_number_new(int minimum, int maximum, int step, int initial);
uiWIDGET *ui_dropdown_new(const char *const *labels, size_t label_count);
uiWIDGET *ui_text_view_new(const char *text, bool editable);
uiWIDGET *ui_scrolled_new(uiWIDGET *child);

uiSLIDER *ui_slider_new(double minimum, double maximum, double step,
                        double initial, const char *unit);
uiWIDGET *ui_slider_widget(uiSLIDER *slider);
void ui_slider_set_bounds(uiSLIDER *slider, double minimum, double maximum,
                          double step);
void ui_slider_set_value(uiSLIDER *slider, double value);
int ui_slider_get_int(uiSLIDER *slider);

void ui_widget_set_text(uiWIDGET *widget, const char *text);
bool ui_widget_get_text(const uiWIDGET *widget, char *out, size_t out_size);
void ui_widget_set_active(uiWIDGET *widget, bool active);
bool ui_widget_get_active(const uiWIDGET *widget);
void ui_widget_set_int(uiWIDGET *widget, int value);
int ui_widget_get_int(const uiWIDGET *widget);
void ui_widget_set_selected(uiWIDGET *widget, unsigned index);
unsigned ui_widget_get_selected(const uiWIDGET *widget);
void ui_widget_set_css_class(uiWIDGET *widget, const char *css_class);
void ui_widget_set_expand(uiWIDGET *widget, bool horizontal, bool vertical);
void ui_widget_connect_clicked(uiWIDGET *widget, uiWidgetCallback callback,
                               void *userdata);
void ui_widget_connect_changed(uiWIDGET *widget, uiWidgetCallback callback,
                               void *userdata);

uiWIDGET *ui_form_row_new(const char *title, const char *subtitle,
                          uiWIDGET *control);
uiWIDGET *ui_live_toggle_row_new(const char *title, const char *subtitle,
                                 uiWIDGET **toggle_out);
uiWIDGET *ui_subsection_label_new(const char *title);
uiWIDGET *ui_page_header_new(const char *title);
uiWIDGET *ui_page_box_new(uiWIDGET *stack, const char *page_name,
                          const char *title);

void ui_widget_append(uiWIDGET *parent, uiWIDGET *child);
void ui_widget_set_visible(uiWIDGET *widget, bool visible);
void ui_widget_set_sensitive(uiWIDGET *widget, bool sensitive);

bool ui_tree_has_staged(const uiWIDGET *root);
bool ui_tree_has_dirty(const uiWIDGET *root);
bool ui_tree_apply_dirty(uiWIDGET *root);
void ui_tree_cancel_dirty(uiWIDGET *root);
void ui_tree_default_all(uiWIDGET *root);
void ui_tree_connect_dirty(uiWIDGET *root, uiWidgetCallback callback,
                           void *userdata);

#ifdef __cplusplus
}
#endif

#endif /* GTK_API_HEADERS_H */