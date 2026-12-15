#include "pg_widgets.hpp"

DesktopPage::DesktopPage(Controller *controller, QWidget *parent)
    : PageWidget(controller, CARD_PAGE_EXTRAS, PageScope::DesktopOptions, parent)
{
}
