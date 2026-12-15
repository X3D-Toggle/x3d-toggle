#include "pg_gpu.hpp"

GpuPage::GpuPage(Controller *controller, QWidget *parent)
    : PageWidget(controller, CARD_PAGE_GPU, PageScope::All, parent)
{
}
