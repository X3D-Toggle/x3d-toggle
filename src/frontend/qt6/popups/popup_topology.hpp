#pragma once

#include "../lib/controller.hpp"

#include <QDialog>
#include <QVector>

class QLabel;
class QPushButton;
class QTimer;

class TopologyDialog final : public QDialog {
    Q_OBJECT

public:
    explicit TopologyDialog(Controller *controller,
                            QWidget *parent = nullptr);
    ~TopologyDialog() override;

private slots:
    void pollPrefcoreRanks();
    void onCoreToggled();
    void onCommandsCompleted(int operation,
                             const QVector<CommandResult> &results);
    void updateTopology();

private:
    Controller *m_controller;
    QLabel *m_prefcoreLabel{nullptr};
    QLabel *m_summaryLabel{nullptr};
    QVector<QPushButton *> m_coreButtons;
    QTimer *m_pollTimer{nullptr};
    bool m_syncing{false};
};
