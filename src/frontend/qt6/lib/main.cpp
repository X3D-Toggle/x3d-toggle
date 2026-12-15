#include "view.hpp"

#include <QApplication>
#include <QIcon>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("x3d-toggle-gui"));
    app.setApplicationDisplayName(QStringLiteral("X3D Toggle"));
    app.setDesktopFileName(QStringLiteral("x3d-toggle"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("logo")));

    MainWindow window;
    window.show();

    return app.exec();
}