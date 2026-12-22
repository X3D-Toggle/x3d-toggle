#pragma once

#include "../lib/widgets.hpp"

class ThreadPage final : public PageWidget {
public:
    explicit ThreadPage(Controller *controller, QWidget *parent = nullptr);
};
