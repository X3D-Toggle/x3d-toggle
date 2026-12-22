#ifndef GTK_ZENITY_H
#define GTK_ZENITY_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GTK_ZENITY_TITLE_MAX 128U
#define GTK_ZENITY_PAYLOAD_MAX 8192U
#define GTK_ZENITY_TIMEOUT_DEFAULT_MS 60000U
#define GTK_ZENITY_TIMEOUT_MAX_MS 300000U

typedef enum {
  GTK_ZENITY_TERMINAL = 0,
  GTK_ZENITY_TEXT,
  GTK_ZENITY_MESSAGE
} gtkZenityOperation;

typedef enum {
  GTK_ZENITY_RESULT_OK = 0,
  GTK_ZENITY_RESULT_CANCEL,
  GTK_ZENITY_RESULT_UNAVAILABLE,
  GTK_ZENITY_RESULT_TIMEOUT,
  GTK_ZENITY_RESULT_ERROR,
  GTK_ZENITY_RESULT_INVALID_ARGUMENT
} gtkZenityResult;

typedef struct {
  /* Values match uiEXTERNAL_DIALOG_KIND for direct Phase 5 adaptation. */
  gtkZenityOperation operation;
  /* NULL selects "X3D Toggle"; otherwise bounded to GTK_ZENITY_TITLE_MAX. */
  const char *title;
  /* Required, non-empty, and bounded to GTK_ZENITY_PAYLOAD_MAX. */
  const char *payload;
  /* Zero selects GTK_ZENITY_TIMEOUT_DEFAULT_MS. */
  unsigned timeout_ms;
} gtkZenityRequest;

gtkZenityResult gtk_zenity_run(const gtkZenityRequest *request);
gtkZenityResult gtk_zenity_panel_run(void);
int gtk_zenity_parse_ipc_reply(const char *wire, char *payload,
                               size_t payload_size);
const char *gtk_zenity_friendly_mode(const char *raw);
const char *gtk_zenity_mode_tag(const char *raw);
const char *gtk_zenity_result_string(gtkZenityResult result);
int gtk_zenity_main(int argc, char **argv);

#ifdef __cplusplus
}
#endif

#endif /* GTK_ZENITY_H */
