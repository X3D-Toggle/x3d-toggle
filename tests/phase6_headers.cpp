#include "../src/frontend/gtk4/core/linker.h"
#include "../src/frontend/gtk4/core/popups.h"
#include "../src/frontend/gtk4/core/view.h"
#include "../src/frontend/gtk4/core/widgets.h"

static_assert(sizeof(themePREFS) >= sizeof(unsigned));
static_assert(CARD_PAGE_COUNT == 9);

int main() {
  pgCTX context = {};
  pgMODULE module = {};
  (void)context;
  (void)module;
  return 0;
}
