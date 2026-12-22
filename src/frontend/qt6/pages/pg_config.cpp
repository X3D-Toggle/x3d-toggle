#include "pg_config.hpp"

ConfigPage::ConfigPage(Controller *controller, QWidget *parent)
    : PageWidget(controller, CARD_PAGE_ADVANCED, PageScope::All, parent)
{
}
