/* XUI render adapter for the base CLI.
 * Chooses the decoration XUI output uses: ANSI escapes for terminals, or
 * HTML when X3D_XUI_HTML is set (output embedded in a GUI).
 */

#ifndef XUI_ADAPTER_H
#define XUI_ADAPTER_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  const char *cyan;
  const char *warn;
  const char *dim;
  const char *reset;
  const char *br;
} XuiStyle;

XuiStyle xui_adapter_style(void);

#ifdef __cplusplus
}
#endif

#endif // XUI_ADAPTER_H
