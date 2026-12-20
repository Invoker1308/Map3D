#include "MainWindow.h"
#include <QApplication>
#include <QSurfaceFormat>

int main(int argc, char *argv[])
{
    // Dùng OpenGL desktop (không dùng ANGLE/OpenGL ES) để có GL 3.3 core
    QCoreApplication::setAttribute(Qt::AA_UseDesktopOpenGL);
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);

    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setSamples(4);          // khử răng cưa MSAA 4×
    fmt.setSwapInterval(1);     // vsync
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication app(argc, argv);
    app.setApplicationName("Map3D");
    app.setOrganizationName("Map3D");

    MainWindow w;
    w.resize(1500, 900);
    w.show();
    return app.exec();
}
