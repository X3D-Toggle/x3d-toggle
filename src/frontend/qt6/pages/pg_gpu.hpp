#pragma once

#include "../lib/widgets.hpp"

class GpuPage final : public PageWidget {
public:
    explicit GpuPage(Controller *controller, QWidget *parent = nullptr);
};
