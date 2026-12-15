#include "popup_baselines.hpp"

#include "error.h"
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

HysteresisDialog::HysteresisDialog(Controller *controller,
                                   QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Load Hysteresis"));
    setMinimumSize(430, 360);
    const ModelViewState &state = controller->modelState();

    auto *root = new QVBoxLayout(this);
    auto *notice = new QLabel(QStringLiteral(
        "EWMA bearing is the retained-prior-load percentage. Higher values "
        "smooth load changes; zero follows the raw sample."),
        this);
    notice->setWordWrap(true);
    notice->setProperty("notice", true);
    root->addWidget(notice);

    auto *form = new QFormLayout();
    auto *startStop = new QSpinBox(this);
    startStop->setRange(1, 30);
    startStop->setValue(qBound(1, state.hystStartStop, 30));
    form->addRow(QStringLiteral("Start / stop threshold"), startStop);

    auto *bearing = new QSlider(Qt::Horizontal, this);
    bearing->setRange(0, 100);
    bearing->setValue(qBound(0, static_cast<int>(state.hystBearing), 100));
    form->addRow(QStringLiteral("Bearing"), bearing);

    auto *up = new QSpinBox(this);
    up->setRange(0, 100);
    up->setSuffix(QStringLiteral(" %"));
    up->setValue(qBound(0, state.hystUpThreshold, 100));
    form->addRow(QStringLiteral("Up threshold"), up);

    auto *down = new QSpinBox(this);
    down->setRange(0, 100);
    down->setSuffix(QStringLiteral(" %"));
    down->setValue(qBound(0, state.hystDownThreshold, 100));
    form->addRow(QStringLiteral("Down threshold"), down);

    auto *cooldown = new QSpinBox(this);
    cooldown->setRange(0, 300);
    cooldown->setSuffix(QStringLiteral(" s"));
    cooldown->setValue(qBound(0, state.hystCooldownS, 300));
    form->addRow(QStringLiteral("Cooldown"), cooldown);

    auto *sample = new QSpinBox(this);
    sample->setRange(50, 5000);
    sample->setSuffix(QStringLiteral(" ms"));
    sample->setValue(qBound(50, state.hystSampleMs, 5000));
    form->addRow(QStringLiteral("Sample window"), sample);

    root->addLayout(form);

    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Apply |
                                 QDialogButtonBox::Close,
                             this);
    auto *apply = buttons->button(QDialogButtonBox::Apply);
    apply->setEnabled(state.policyValid);
    if (!state.policyValid)
        notice->setText(QStringLiteral(
            "Policy state is stale or unavailable; controls are disabled "
            "until a complete refresh succeeds."));
    connect(apply, &QPushButton::clicked, this, [=, this] {
        if (up->value() <= down->value()) {
            QMessageBox::warning(
                this, QStringLiteral("Invalid hysteresis"),
                QStringLiteral("The up threshold must be greater than the "
                               "down threshold."));
            return;
        }
        QStringList commands{
            QStringLiteral("SET_CONFIG HYST_START_STOP %1").arg(
                startStop->value()),
            QStringLiteral("SET_CONFIG HYST_BEARING %1").arg(
                QString::number(bearing->value())),
            QStringLiteral("SET_CONFIG HYST_UP_THRESH %1").arg(up->value()),
            QStringLiteral("SET_CONFIG HYST_DOWN_THRESH %1").arg(
                down->value()),
            QStringLiteral("SET_CONFIG HYST_COOLDOWN_S %1").arg(
                cooldown->value()),
            QStringLiteral("SET_CONFIG HYST_SAMPLE_MS %1").arg(
                sample->value())};
        if (!controller->requestCommands(91, commands)) {
            QMessageBox::warning(this, QStringLiteral("Request active"),
                                 QStringLiteral(
                                     "Wait for the active IPC request."));
        }
    });
    connect(controller, &Controller::commandsCompleted, this,
            [this](int operation, const QVector<CommandResult> &results) {
                if (operation != 91)
                    return;
                for (const CommandResult &result : results) {
                    if (result.error != ERR_SUCCESS) {
                        QMessageBox::warning(
                            this, QStringLiteral("Hysteresis update"),
                            Controller::errorMessage(result.error));
                        return;
                    }
                }
                accept();
            });
    const bool policyValid = state.policyValid;
    connect(controller, &Controller::busyChanged, apply,
            [apply, policyValid](bool busy) {
                apply->setEnabled(policyValid && !busy);
            });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}
