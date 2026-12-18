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
#include <QGLWidget>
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

    // Stay on the GL graphics system in the background as well: switching to
    // raster destroys the GL context the viewfinder renderer still uses, and
    // the app crashed right after "Meego graphics system destroyed".
    QMeeGoGraphicsSystemHelper::setSwitchPolicy(QMeeGoGraphicsSystemHelper::NoSwitch);

    QDeclarativeView view;
    // The N9 viewfinder (QGstreamerGLTextureRenderer) draws the camera frames
    // as EGL image textures and needs a current QGLContext while the video
    // item paints. The MeeGo graphics system alone gives none, so the
    // viewfinder stayed black and switching to the background crashed. Nokia's
    // declarative-camera example sets a QGLWidget viewport for the same reason.
    view.setViewport(new QGLWidget);
    view.setResizeMode(QDeclarativeView::SizeRootObjectToView);
    // The viewfinder is a video overlay: without this Qt repaints the whole
    // scene behind it on every frame.
    view.setViewportUpdateMode(QGraphicsView::SmartViewportUpdate);
    // --test: Nokia's own QML Camera element instead of our UI (diagnosis)
    const bool test = app.arguments().contains(QLatin1String("--test"));
    view.setSource(QUrl::fromLocalFile(wurzel + QLatin1String(test ? "/qml/test-kamera.qml"
                                                                   : "/qml/main.qml")));
    view.showFullScreen();
    const int r = app.exec();
    // Stop the camera while the GL viewport still exists: the video renderer
    // holds textures of its context.
    delete view.rootObject();
    return r;
}
