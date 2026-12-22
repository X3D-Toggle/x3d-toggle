#include "popup_profiles.hpp"

#include "../lib/theme.hpp"

#include "error.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace {

constexpr int kProfileListOperation = 93;
constexpr int kProfileActionOperation = 94;

void fillList(QListWidget *list, const QString &response)
{
    list->clear();
    if (response.isEmpty() || response == QStringLiteral("EMPTY")) {
        list->addItem(QStringLiteral("(none)"));
        return;
    }
    for (const QString &line : response.split('\n', Qt::SkipEmptyParts))
        list->addItem(line);
}

bool validName(const QString &value)
{
    static const QRegularExpression pattern(
        QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$"));
    return pattern.match(value).hasMatch();
}

bool validProcess(const QString &value)
{
    static const QRegularExpression pattern(
        QStringLiteral("^[A-Za-z0-9_.-]{1,95}$"));
    return pattern.match(value).hasMatch();
}

} // namespace

ProfilesDialog::ProfilesDialog(Controller *controller, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Profiles and Process Rules"));
    setMinimumSize(620, 520);

    auto *root = new QVBoxLayout(this);
    auto *notice = new QLabel(
        QStringLiteral(
            "Profiles are runtime-validated snapshots. Process rules route a "
            "bounded process name to cache or frequency affinity."),
        this);
    notice->setWordWrap(true);
    notice->setProperty("notice", true);
    root->addWidget(notice);

    auto *profiles = new QGroupBox(QStringLiteral("Saved profiles"), this);
    auto *profileLayout = new QVBoxLayout(profiles);
    auto *profileList = new QListWidget(profiles);
    profileLayout->addWidget(profileList);
    auto *profileName = new QLineEdit(profiles);
    profileName->setPlaceholderText(QStringLiteral("Profile name"));
    profileName->setMaxLength(64);
    profileLayout->addWidget(profileName);

    auto *save = new QPushButton(QStringLiteral("Save snapshot"), profiles);
    auto *load = new QPushButton(QStringLiteral("Load"), profiles);
    auto *backup = new QPushButton(QStringLiteral("Backup"), profiles);
    auto *remove = new QPushButton(QStringLiteral("Delete"), profiles);
    auto *profileActions = new QHBoxLayout();
    profileActions->addWidget(save);
    profileActions->addWidget(load);
    profileActions->addWidget(backup);
    profileActions->addWidget(remove);
    profileLayout->addLayout(profileActions);
    root->addWidget(profiles);

    auto *rules = new QGroupBox(QStringLiteral("Process rules"), this);
    auto *ruleLayout = new QVBoxLayout(rules);
    auto *ruleList = new QListWidget(rules);
    ruleLayout->addWidget(ruleList);
    auto *process = new QLineEdit(rules);
    process->setPlaceholderText(QStringLiteral("Process basename"));
    process->setMaxLength(95);
    auto *route = new QComboBox(rules);
    styleComboBoxPopup(route);
    route->addItems({QStringLiteral("cache"), QStringLiteral("frequency")});
    auto *ruleForm = new QFormLayout();
    ruleForm->addRow(QStringLiteral("Process"), process);
    ruleForm->addRow(QStringLiteral("Route"), route);
    ruleLayout->addLayout(ruleForm);
    auto *addRule = new QPushButton(QStringLiteral("Add / update"), rules);
    auto *removeRule = new QPushButton(QStringLiteral("Remove"), rules);
    auto *ruleActions = new QHBoxLayout();
    ruleActions->addWidget(addRule);
    ruleActions->addWidget(removeRule);
    ruleLayout->addLayout(ruleActions);
    root->addWidget(rules);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    connect(profileList, &QListWidget::currentTextChanged, this,
            [profileName](const QString &text) {
                if (text != QStringLiteral("(none)"))
                    profileName->setText(text);
            });
    connect(ruleList, &QListWidget::currentTextChanged, this,
            [process](const QString &text) {
                if (text != QStringLiteral("(none)"))
                    process->setText(text.section('=', 0, 0));
            });

    auto submit = [this, controller](const QString &command) {
        if (!controller->requestCommands(
                kProfileActionOperation, QStringList{command})) {
            QMessageBox::warning(this, QStringLiteral("Request active"),
                                 QStringLiteral(
                                     "Wait for the active IPC request."));
        }
    };
    connect(save, &QPushButton::clicked, this, [=, this] {
        const QString name = profileName->text().trimmed();
        if (!validName(name)) {
            QMessageBox::warning(
                this, QStringLiteral("Invalid profile name"),
                QStringLiteral("Use 1-64 letters, digits, dot, underscore, "
                               "or hyphen."));
            return;
        }
        submit(QStringLiteral("PROFILE save %1").arg(name));
    });
    auto selectedName = [profileName, profileList]() {
        const QString selected = profileList->currentItem()
                                     ? profileList->currentItem()->text()
                                     : QString();
        return selected == QStringLiteral("(none)")
                   ? profileName->text().trimmed()
                   : selected;
    };
    for (auto *button :
         QList<QPushButton *>{load, backup, remove}) {
        connect(button, &QPushButton::clicked, this, [=, this] {
            const QString name = selectedName();
            if (!validName(name)) {
                QMessageBox::warning(
                    this, QStringLiteral("Select a profile"),
                    QStringLiteral("Choose or enter a valid profile name."));
                return;
            }
            const QString verb = button == load      ? QStringLiteral("load")
                                 : button == backup ? QStringLiteral("backup")
                                                    : QStringLiteral("delete");
            if (button == remove &&
                QMessageBox::question(
                    this, QStringLiteral("Delete profile"),
                    QStringLiteral("Delete profile %1?").arg(name)) !=
                    QMessageBox::Yes)
                return;
            submit(QStringLiteral("PROFILE %1 %2").arg(verb, name));
        });
    }
    connect(addRule, &QPushButton::clicked, this, [=, this] {
        const QString name = process->text().trimmed();
        if (!validProcess(name)) {
            QMessageBox::warning(
                this, QStringLiteral("Invalid process name"),
                QStringLiteral("Use a bounded process basename without "
                               "whitespace or path separators."));
            return;
        }
        submit(QStringLiteral("PROC_RULE add %1 %2")
                   .arg(name, route->currentText()));
    });
    connect(removeRule, &QPushButton::clicked, this, [=, this] {
        const QString name = process->text().trimmed();
        if (!validProcess(name)) {
            QMessageBox::warning(
                this, QStringLiteral("Invalid process name"),
                QStringLiteral("Choose or enter a valid process rule."));
            return;
        }
        submit(QStringLiteral("PROC_RULE remove %1").arg(name));
    });

    auto requestList = [controller] {
        return controller->requestCommands(
            kProfileListOperation,
            {QStringLiteral("PROFILE list"),
             QStringLiteral("PROC_RULE list")});
    };
    connect(controller, &Controller::commandsCompleted, this,
            [=, this](int operation, const QVector<CommandResult> &results) {
                if (operation == kProfileListOperation) {
                    if (results.size() < 2) {
                        QMessageBox::warning(
                            this, QStringLiteral("Profiles unavailable"),
                            Controller::errorMessage(
                                results.isEmpty()
                                    ? ERR_OFFLINE
                                    : results.first().error));
                        return;
                    }
                    if (results.at(0).error == ERR_SUCCESS)
                        fillList(profileList, results.at(0).response);
                    if (results.at(1).error == ERR_SUCCESS)
                        fillList(ruleList, results.at(1).response);
                    return;
                }
                if (operation != kProfileActionOperation)
                    return;
                if (results.isEmpty() ||
                    results.first().error != ERR_SUCCESS) {
                    QMessageBox::warning(
                        this, QStringLiteral("Profile operation"),
                        Controller::errorMessage(
                            results.isEmpty() ? ERR_IPC_VERSION
                                              : results.first().error));
                    return;
                }
                if (!requestList())
                    (void)controller->requestRefresh(CARD_PAGE_PROFILE);
            });

    const QList<QPushButton *> actionButtons{
        save, load, backup, remove, addRule, removeRule};
    connect(controller, &Controller::busyChanged, this,
            [actionButtons](bool busy) {
                for (QPushButton *button : actionButtons)
                    button->setEnabled(!busy);
            });
    for (QPushButton *button : actionButtons)
        button->setEnabled(false);
    if (!requestList())
        notice->setText(QStringLiteral(
            "A request is already active; close and reopen this dialog to "
            "load profiles."));
}
