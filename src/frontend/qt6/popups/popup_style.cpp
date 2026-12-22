#include "popup_style.hpp"

#include "../lib/theme.hpp"
#include "sni_core.h"

#include "error.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

SniDialog::SniDialog(Controller *controller, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Status Notifier"));
    setMinimumSize(420, 300);
    const ModelViewState &state = controller->modelState();

    auto *root = new QVBoxLayout(this);
    auto *notice = new QLabel(
        QStringLiteral("Desktop policy is stored per user by the runtime. "
                       "Only bounded notifier and desktop preferences are sent."),
        this);
    notice->setWordWrap(true);
    notice->setProperty("notice", true);
    root->addWidget(notice);

    auto *form = new QFormLayout();
    auto *pinned = new QCheckBox(this);
    pinned->setChecked(state.pinnedEnabled);
    form->addRow(QStringLiteral("Pinned dashboard"), pinned);

    auto *plasmoid = new QCheckBox(this);
    plasmoid->setChecked(state.plasmoidEnabled);
    form->addRow(QStringLiteral("Plasma widget"), plasmoid);

    auto *enabled = new QCheckBox(this);
    enabled->setChecked(state.sniEnabled);
    form->addRow(QStringLiteral("Enable notifier"), enabled);

    auto *themeMode = new QComboBox(this);
    styleComboBoxPopup(themeMode);
    themeMode->addItem(QStringLiteral("System Theme"), 0);
    themeMode->addItem(QStringLiteral("User-Defined Theme"), 1);
    const int initialMode =
        state.desktopValid
            ? (state.sniThemeMode ? 1 : 0)
            : (sni_config_load_theme_mode(nullptr) == SNI_THEME_USER ? 1 : 0);
    themeMode->setCurrentIndex(qBound(0, initialMode, themeMode->count() - 1));
    form->addRow(QStringLiteral("Tray & Popover Theme"), themeMode);

    auto *badge = new QCheckBox(this);
    badge->setChecked(state.sniBadge);
    form->addRow(QStringLiteral("Show status badge"), badge);

    auto *tooltip = new QCheckBox(this);
    tooltip->setChecked(state.sniTooltip);
    form->addRow(QStringLiteral("Rich tooltip"), tooltip);

    root->addLayout(form);

    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Apply |
                                 QDialogButtonBox::Close,
                             this);
    auto *apply = buttons->button(QDialogButtonBox::Apply);
    apply->setEnabled(state.desktopValid);
    if (!state.desktopValid)
        notice->setText(QStringLiteral(
            "Desktop policy is unavailable; refresh the runtime before "
            "changing session integration."));
    connect(apply, &QPushButton::clicked, this, [=, this] {
        const QStringList commands = {
            QStringLiteral("DESKTOP_SET PINNED %1")
                .arg(pinned->isChecked() ? 1 : 0),
            QStringLiteral("DESKTOP_SET PLASMOID %1")
                .arg(plasmoid->isChecked() ? 1 : 0),
            QStringLiteral("DESKTOP_SET SNI %1")
                .arg(enabled->isChecked() ? 1 : 0),
            QStringLiteral("DESKTOP_SET SNI_THEME_MODE %1")
                .arg(themeMode->currentIndex() ? 1 : 0),
            QStringLiteral("DESKTOP_SET SNI_BADGE %1")
                .arg(badge->isChecked() ? 1 : 0),
            QStringLiteral("DESKTOP_SET SNI_TOOLTIP %1")
                .arg(tooltip->isChecked() ? 1 : 0),
        };
        (void)sni_config_save_theme_mode(
            nullptr,
            themeMode->currentIndex() ? SNI_THEME_USER : SNI_THEME_SYSTEM);
        if (!controller->requestCommands(92, commands)) {
            QMessageBox::warning(this, QStringLiteral("Request active"),
                                 QStringLiteral(
                                     "Wait for the active IPC request."));
        }
    });
    connect(controller, &Controller::commandsCompleted, this,
            [this](int operation, const QVector<CommandResult> &results) {
                if (operation != 92)
                    return;
                int failure = ERR_SUCCESS;
                for (const CommandResult &res : results) {
                    if (res.error != ERR_SUCCESS) {
                        failure = res.error;
                        break;
                    }
                }
                if (results.isEmpty() || failure != ERR_SUCCESS) {
                    QMessageBox::warning(
                        this, QStringLiteral("Desktop policy"),
                        Controller::errorMessage(
                            results.isEmpty() ? ERR_IPC_VERSION : failure));
                    return;
                }
                accept();
            });
    const bool desktopValid = state.desktopValid;
    connect(controller, &Controller::busyChanged, apply,
            [apply, desktopValid](bool busy) {
                apply->setEnabled(desktopValid && !busy);
            });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}
