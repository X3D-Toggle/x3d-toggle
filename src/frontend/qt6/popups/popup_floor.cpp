#include "popup_floor.hpp"

#include "../lib/theme.hpp"

#include "error.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace {
constexpr int kFloorOperation = 95;
}

FloorFrequencyDialog::FloorFrequencyDialog(Controller *controller,
                                           QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Per-Core Frequency Floor"));
    setMinimumSize(420, 250);
    const ModelViewState &state = controller->modelState();

    auto *root = new QVBoxLayout(this);
    auto *notice = new QLabel(
        QStringLiteral(
            "Choose one CPU or all CPUs. The runtime validates capability, "
            "bounds the frequency, and rolls back every affected core on a "
            "non-uncertain failure."),
        this);
    notice->setWordWrap(true);
    notice->setProperty("notice", true);
    root->addWidget(notice);

    auto *form = new QFormLayout();
    auto *target = new QComboBox(this);
    styleComboBoxPopup(target);
    target->addItem(QStringLiteral("All CPUs"), QStringLiteral("all"));
    for (int index = 0; index < state.floorCores.size(); ++index)
        target->addItem(QStringLiteral("CPU %1 (%2 kHz)")
                            .arg(state.floorCores.at(index))
                            .arg(state.floorFrequencies.at(index)),
                        QString::number(state.floorCores.at(index)));
    form->addRow(QStringLiteral("Target"), target);

    auto *frequency = new QSpinBox(this);
    frequency->setRange(1, 10000000);
    frequency->setSingleStep(100000);
    frequency->setSuffix(QStringLiteral(" kHz"));
    frequency->setValue(state.floorFrequencies.isEmpty()
                            ? 1000000
                            : state.floorFrequencies.first());
    form->addRow(QStringLiteral("Minimum frequency"), frequency);
    root->addLayout(form);

    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Apply |
                                 QDialogButtonBox::Close,
                             this);
    auto *apply = buttons->button(QDialogButtonBox::Apply);
    apply->setEnabled(state.floorValid);
    if (!state.floorValid)
        notice->setText(QStringLiteral(
            "Floor-frequency state is unavailable; refresh the runtime "
            "before applying a floor."));
    connect(apply, &QPushButton::clicked, this, [=, this] {
        const QString command = QStringLiteral("SET_FLOOR_FREQ %1 %2")
                                    .arg(target->currentData().toString())
                                    .arg(frequency->value());
        if (!controller->requestCommands(kFloorOperation,
                                         QStringList{command})) {
            QMessageBox::warning(this, QStringLiteral("Request active"),
                                 QStringLiteral(
                                     "Wait for the active IPC request."));
        }
    });
    connect(controller, &Controller::commandsCompleted, this,
            [this](int operation, const QVector<CommandResult> &results) {
                if (operation != kFloorOperation)
                    return;
                if (results.isEmpty() ||
                    results.first().error != ERR_SUCCESS) {
                    QMessageBox::warning(
                        this, QStringLiteral("Frequency floor"),
                        Controller::errorMessage(
                            results.isEmpty() ? ERR_IPC_VERSION
                                              : results.first().error));
                    return;
                }
                accept();
            });
    const bool floorValid = state.floorValid;
    connect(controller, &Controller::busyChanged, apply,
            [apply, floorValid](bool busy) {
                apply->setEnabled(floorValid && !busy);
            });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}
