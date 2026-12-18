// PC test of src/Bildarbeit.cpp against the desktop Qt 4.8 of the QtSDK.
//   tools/test-bildarbeit.sh hell IN.jpg OUT.jpg
//   tools/test-bildarbeit.sh stapel OUT.jpg IN1.jpg IN2.jpg ...
#include <QCoreApplication>
#include <QImage>
#include <QStringList>
#include <QTime>
#include <cstdio>
#include "../src/Bildarbeit.h"

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QStringList a = app.arguments();
    QTime t;
    t.start();
    if (a.size() == 4 && a[1] == "hell") {
        QImage aus = Bildarbeit::aufhellen(QImage(a[2]));
        aus.save(a[3], 0, 92);
        printf("hell %dx%d in %d ms\n", aus.width(), aus.height(), t.elapsed());
        return 0;
    }
    if (a.size() >= 4 && a[1] == "stapel") {
        Bildarbeit::Ergebnis e;
        QImage aus = Bildarbeit::stapeln(a.mid(3), &e);
        if (!e.ok) { printf("Fehler: %s\n", qPrintable(e.fehler)); return 1; }
        aus.save(a[2], 0, 92);
        printf("stapel %d Bilder genutzt, %d ms\n", e.bilderGenutzt, t.elapsed());
        return 0;
    }
    if (a.size() == 4 && a[1] == "versatz") {
        int dx, dy;
        bool ok = Bildarbeit::verschiebungFinden(QImage(a[2]).convertToFormat(QImage::Format_RGB32),
                                                 QImage(a[3]).convertToFormat(QImage::Format_RGB32), &dx, &dy);
        printf("versatz ok=%d dx=%d dy=%d (%d ms)\n", ok, dx, dy, t.elapsed());
        return 0;
    }
    return 2;
}
