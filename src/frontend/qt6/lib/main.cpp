#include "sni_core.h"
#include "theme.hpp"
#include "view.hpp"

#include <QApplication>
#include <QIcon>
#include <QSocketNotifier>
#include <QStringList>
#include <QTextStream>

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    application.setApplicationName(QStringLiteral("x3d-toggle-gui"));
    application.setApplicationDisplayName(QStringLiteral("X3D Toggle"));
    application.setApplicationVersion(QStringLiteral("2.2.0"));
    application.setDesktopFileName(QStringLiteral("x3d-toggle"));
    application.setQuitOnLastWindowClosed(false);

    QIcon windowIcon(QStringLiteral(":/org/x3d-toggle/brand/hero.png"));
    application.setWindowIcon(windowIcon.isNull()
                                  ? QIcon(QStringLiteral(
                                        "/usr/share/x3d-toggle/hero.png"))
                                  : windowIcon);

    const QStringList arguments = application.arguments();
    bool pinned = false;
    bool tray = false;
    for (int i = 1; i < arguments.size(); ++i) {
        const QString &arg = arguments.at(i);
        if (arg == QStringLiteral("--version")) {
            QTextStream(stdout) << application.applicationVersion() << '\n';
            return 0;
        }
        if (arg == QStringLiteral("--help")) {
            QTextStream(stdout)
                << "Usage: x3d-toggle-qt6 [--help|--version|--pin-desktop|--tray]\n";
            return 0;
        }
        if (arg == QStringLiteral("--pin-desktop")) {
            pinned = true;
        } else if (arg == QStringLiteral("--tray")) {
            tray = true;
        } else {
            QTextStream(stderr)
                << "x3d-toggle-qt6 accepts --pin-desktop, --tray, --help, or --version.\n";
            return 2;
        }
    }

    if (sni_instance_try_activate("qt6", tray ? "TOGGLE\n" : "RAISE\n") == 1)
        return 0;

    sniINSTANCE instance;
    instance.listen_fd = -1;
    instance.socket_path[0] = '\0';
    (void)sni_instance_listen(&instance, "qt6");

    MainWindow window(pinned, tray);

    QSocketNotifier *instanceNotifier = nullptr;
    if (instance.listen_fd >= 0) {
        instanceNotifier = new QSocketNotifier(
            instance.listen_fd, QSocketNotifier::Read, &application);
        QObject::connect(instanceNotifier, &QSocketNotifier::activated, &window,
                         [&instance, &window]() {
                             char cmd[64];
                             if (sni_instance_accept_cmd(&instance, cmd,
                                                         sizeof(cmd)) > 0) {
                                 if (strncmp(cmd, "TOGGLE", 6) == 0)
                                     window.togglePopover();
                                 else
                                     window.raiseMainWindow();
                             }
                         });
    }

    QSocketNotifier *signalNotifier = nullptr;
    if (sni_signal_pipe_open() >= 0 && sni_signal_pipe_fd() >= 0) {
        signalNotifier = new QSocketNotifier(
            sni_signal_pipe_fd(), QSocketNotifier::Read, &application);
        QObject::connect(signalNotifier, &QSocketNotifier::activated, &window,
                         [&window]() {
                             if (sni_signal_pipe_drain() > 0)
                                 window.requestExplicitExit();
                         });
    }

    if (!tray)
        window.show();

    const int rc = application.exec();
    sni_instance_close(&instance);
    sni_signal_pipe_close();
    return rc;
}
