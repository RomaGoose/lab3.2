#include "src/vfs_window.hpp"

#include <QApplication>
#include <QStringList>
#include <QTimer>

int main(int argc, char* argv[]) {

    QApplication app(argc, argv);
    vfs_window window;
    window.show();

    if (app.arguments().contains(QStringLiteral("--smoke-test"))) {
        QTimer::singleShot(0, &app, &QCoreApplication::quit);
    }

    return app.exec();
}
