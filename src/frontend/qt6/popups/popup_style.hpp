#pragma once

#include "../lib/controller.hpp"

#include <QDialog>

class SniDialog final : public QDialog {
    Q_OBJECT

public:
    explicit SniDialog(Controller *controller, QWidget *parent = nullptr);
};
