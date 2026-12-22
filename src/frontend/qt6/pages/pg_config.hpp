#pragma once

#include "../lib/widgets.hpp"

class ConfigPage final : public PageWidget {
public:
    explicit ConfigPage(Controller *controller, QWidget *parent = nullptr);
};
