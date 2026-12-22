#pragma once

#include <QDialog>

class DocsDialog final : public QDialog {
    Q_OBJECT

public:
    explicit DocsDialog(QWidget *parent = nullptr);
};
