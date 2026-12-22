#include "pg_dashboard.hpp"

DashboardPage::DashboardPage(Controller *controller, QWidget *parent)
    : PageWidget(controller, CARD_PAGE_DASHBOARD, PageScope::All, parent)
{
}
