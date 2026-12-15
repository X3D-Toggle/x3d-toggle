#pragma once

#include "../lib/widgets.hpp"

class CpuPage final : public PageWidget {
public:
    explicit CpuPage(Controller *controller, QWidget *parent = nullptr);
};
