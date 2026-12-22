#pragma once

#include "../lib/widgets.hpp"

class DashboardPage final : public PageWidget {
public:
    explicit DashboardPage(Controller *controller, QWidget *parent = nullptr);
};
