#include "pg_thread.hpp"

ThreadPage::ThreadPage(Controller *controller, QWidget *parent)
    : PageWidget(controller, CARD_PAGE_THREAD, PageScope::All, parent)
{
}
