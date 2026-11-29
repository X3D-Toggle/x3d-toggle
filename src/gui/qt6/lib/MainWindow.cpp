#include "MainWindow.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QWidget>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setupUi();
    onRefreshStatus();
}

void MainWindow::setupUi()
{
    setWindowTitle(QStringLiteral("X3D Toggle"));
    setMinimumSize(420, 220);

    auto *central = new QWidget(this);
    auto *rootLayout = new QVBoxLayout(central);
    rootLayout->setContentsMargins(16, 16, 16, 16);
    rootLayout->setSpacing(12);

    m_statusLabel = new QLabel(QStringLiteral("Status: Checking..."), central);
    m_statusLabel->setWordWrap(true);
    rootLayout->addWidget(m_statusLabel);

    auto *buttonRow = new QHBoxLayout();
    m_toggleButton = new QPushButton(QStringLiteral("Toggle CCD Mode"), central);
    m_refreshButton = new QPushButton(QStringLiteral("Refresh"), central);

    buttonRow->addWidget(m_toggleButton);
    buttonRow->addWidget(m_refreshButton);
    rootLayout->addLayout(buttonRow);
    rootLayout->addStretch();

    setCentralWidget(central);
    statusBar()->showMessage(QStringLiteral("Ready"));

    connect(m_toggleButton, &QPushButton::clicked, this, &MainWindow::onToggleMode);
    connect(m_refreshButton, &QPushButton::clicked, this, &MainWindow::onRefreshStatus);
}

void MainWindow::onRefreshStatus()
{
    auto *proc = new QProcess(this);
    connect(proc, &QProcess::finished, this, [this, proc](int exitCode, QProcess::ExitStatus status) {
        if (status == QProcess::NormalExit && exitCode == 0) {
            const QString output = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
            m_statusLabel->setText(output.isEmpty() ? QStringLiteral("Status: Active") : output);
            statusBar()->showMessage(QStringLiteral("Status updated"), 3000);
        } else {
            m_statusLabel->setText(QStringLiteral("Status: Failed to query x3d-toggle"));
            statusBar()->showMessage(QStringLiteral("CLI error"), 3000);
        }
        proc->deleteLater();
    });

    proc->start(QStringLiteral("x3d-toggle"), {QStringLiteral("status")});
}

void MainWindow::onToggleMode()
{
    m_toggleButton->setEnabled(false);
    statusBar()->showMessage(QStringLiteral("Applying mode..."));

    auto *proc = new QProcess(this);
    connect(proc, &QProcess::finished, this, [this, proc](int exitCode, QProcess::ExitStatus status) {
        m_toggleButton->setEnabled(true);
        if (status == QProcess::NormalExit && exitCode == 0) {
            onRefreshStatus();
        } else {
            statusBar()->showMessage(QStringLiteral("Failed to toggle mode"), 4000);
        }
        proc->deleteLater();
    });

    proc->start(QStringLiteral("x3d-toggle"), {QStringLiteral("toggle")});
}