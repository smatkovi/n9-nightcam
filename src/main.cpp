// Nachtkamera -- a camera for the Nokia N9 with sport and night modes.
//
// QML 1 interface (qml/main.qml) around one C++ item (src/Kamera.*) whose
// worker thread owns the camera through FCam; the image processing
// (src/Bildarbeit.*) runs in the thread pool after the capture.
#include <QApplication>
#include <QDeclarativeEngine>
#include <QDeclarativeView>
#include <QDir>
#include <QFileInfo>
#include <QUrl>
#include <QtMeeGoGraphicsSystemHelper/QMeeGoGraphicsSystemHelper>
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

    // Stay on the GL graphics system in the background as well (no switch
    // to raster and back while the camera thread may still deliver frames).
    QMeeGoGraphicsSystemHelper::setSwitchPolicy(QMeeGoGraphicsSystemHelper::NoSwitch);

    QDeclarativeView view;
    view.setResizeMode(QDeclarativeView::SizeRootObjectToView);
    view.setSource(QUrl::fromLocalFile(wurzel + QLatin1String("/qml/main.qml")));
    view.showFullScreen();
    const int r = app.exec();
    // Stop the camera thread before the view goes away.
    delete view.rootObject();
    return r;
}
