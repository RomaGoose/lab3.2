#include "src/vfs_window.hpp"

#include <QApplication>

int main(int argc, char* argv[]) {

    QApplication app(argc, argv);
    vfs_window window;
    window.show();

    return app.exec();
}
