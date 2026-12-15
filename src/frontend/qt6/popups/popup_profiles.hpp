#pragma once

#include "../lib/controller.hpp"

#include <QDialog>

class ProfilesDialog final : public QDialog {
    Q_OBJECT

public:
    explicit ProfilesDialog(Controller *controller,
                            QWidget *parent = nullptr);
};
