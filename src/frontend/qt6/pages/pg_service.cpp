#include "pg_service.hpp"

ServicePage::ServicePage(Controller *controller, QWidget *parent)
    : PageWidget(controller, CARD_PAGE_SERVICE, PageScope::All, parent)
{
}
