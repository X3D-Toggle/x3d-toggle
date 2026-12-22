#pragma once

#include "../lib/controller.hpp"

#include <QDialog>

class FloorFrequencyDialog final : public QDialog {
    Q_OBJECT

public:
    explicit FloorFrequencyDialog(Controller *controller,
                                  QWidget *parent = nullptr);
};
