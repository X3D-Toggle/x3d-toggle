#include "popup_docs.hpp"

#include <QDialogButtonBox>
#include <QFile>
#include <QTabWidget>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace {

QString readResource(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QStringLiteral("Documentation resource is unavailable.");
    QByteArray content = file.read(262144);
    if (!file.atEnd())
        content.append(
            "\n\nDocumentation was truncated at the bounded viewer limit.\n");
    return QString::fromUtf8(content);
}

} // namespace

DocsDialog::DocsDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("X3D Toggle Documentation"));
    setMinimumSize(720, 560);

    auto *root = new QVBoxLayout(this);
    auto *tabs = new QTabWidget(this);

    auto *guide = new QTextBrowser(tabs);
    guide->setOpenExternalLinks(false);
    guide->setMarkdown(
        readResource(QStringLiteral(":/org/x3d-toggle/docs/README.md")));
    tabs->addTab(guide, QStringLiteral("Project Guide"));

    auto *customCards = new QTextBrowser(tabs);
    customCards->setOpenExternalLinks(false);
    customCards->setMarkdown(readResource(
        QStringLiteral(":/org/x3d-toggle/docs/CUSTOM_CARDS.md")));
    tabs->addTab(customCards, QStringLiteral("Custom Cards"));

    root->addWidget(tabs);
    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}
