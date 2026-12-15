#include "buttons.h"
#include "card_loader.h"
#include "cards.h"
#include "ipc.h"
#include "model.h"
#include "stubs_core.h"
#include "xui_adapter.h"

int main() {
  modelSTATE model{};
  cardREGISTRY registry{};
  StubState stubs{};
  (void)model;
  (void)registry;
  (void)stubs;
  return ipc_command_spec("PING") && xui_adapter_style().cyan ? 0 : 1;
}
