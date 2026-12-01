#pragma once

#include <QMainWindow>

class QLabel;
class QPushButton;

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override = default;

private slots:
    void onRefreshStatus();
    void onToggleMode();

private:
    void setupUi();

    QLabel *m_statusLabel{nullptr};
    QPushButton *m_toggleButton{nullptr};
    QPushButton *m_refreshButton{nullptr};
};