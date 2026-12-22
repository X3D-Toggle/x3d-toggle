#pragma once

#include "../lib/controller.hpp"

#include <QDialog>

class HysteresisDialog final : public QDialog {
    Q_OBJECT

public:
    explicit HysteresisDialog(Controller *controller,
                              QWidget *parent = nullptr);
};
