#pragma once

#include "../lib/widgets.hpp"

class DesktopPage final : public PageWidget {
public:
    explicit DesktopPage(Controller *controller, QWidget *parent = nullptr);
};
