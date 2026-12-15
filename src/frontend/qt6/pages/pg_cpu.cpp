#include "pg_cpu.hpp"

CpuPage::CpuPage(Controller *controller, QWidget *parent)
    : PageWidget(controller, CARD_PAGE_CPU, PageScope::All, parent)
{
}
