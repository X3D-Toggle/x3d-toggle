#include "pg_dev.hpp"

DeveloperPage::DeveloperPage(Controller *controller, QWidget *parent)
    : PageWidget(controller, CARD_PAGE_DEVELOPER, PageScope::All, parent)
{
}
