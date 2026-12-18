// Nachtkamera -- a camera for the Nokia N9 with sport and night modes.
//
// QML 1 interface (qml/main.qml) around one C++ item (src/Kamera.*) that
// owns the camera; the image processing (src/Bildarbeit.*) runs in a worker
// thread after the capture.
#include <QApplication>
#include <QDeclarativeEngine>
#include <QDeclarativeView>
#include <QDir>
#include <QFileInfo>
#include <QUrl>
#include <qdeclarative.h>

#include "Kamera.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QLatin1String("nachtkamera"));
    app.setOrganizationName(QLatin1String("nachtkamera"));

    qmlRegisterType<Kamera>("Nachtkamera", 1, 0, "Kamera");

    // /opt/nachtkamera/bin/nachtkamera -> /opt/nachtkamera
    const QString wurzel = QDir(QFileInfo(QCoreApplication::applicationFilePath())
                                .absolutePath() + QLatin1String("/..")).absolutePath();

    QDeclarativeView view;
    view.setResizeMode(QDeclarativeView::SizeRootObjectToView);
    // The viewfinder is a video overlay: without this Qt repaints the whole
    // scene behind it on every frame.
    view.setViewportUpdateMode(QGraphicsView::SmartViewportUpdate);
    view.setSource(QUrl::fromLocalFile(wurzel + QLatin1String("/qml/main.qml")));
    view.showFullScreen();
    return app.exec();
}
