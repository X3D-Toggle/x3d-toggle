/* XUI render adapter for the base CLI. */

#include "xui_adapter.h"
#include "libc.h"
#include "xui.h"

XuiStyle xui_adapter_style(void) {
  if (getenv("X3D_XUI_HTML")) {
    return (XuiStyle){HTML_CYAN, HTML_RESET, "<br>"};
  }
  return (XuiStyle){COLOR_CYAN, COLOR_RESET, ""};
}
