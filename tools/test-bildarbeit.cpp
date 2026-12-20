// PC test of src/Bildarbeit.cpp against the desktop Qt 4.8 of the QtSDK.
//   tools/test-bildarbeit.sh hell IN.jpg OUT.jpg
//   tools/test-bildarbeit.sh stapel OUT.jpg IN1.jpg IN2.jpg ...
//   tools/test-bildarbeit.sh roh sport|nacht OUT.jpg W H IN1.u16 [IN2.u16 ...]
//       raw RGGB frames as plain little-endian 16 bit dumps (black level removed);
//       STAPEL=out.dng also writes the linear planes as the app's _stapel.dng
#include <QCoreApplication>
#include <QImage>
#include <QStringList>
#include <QTime>
#include <cstdio>
#include <QFile>
#include <vector>
#include <cmath>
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
    if (a.size() >= 7 && a[1] == "roh") {
        const bool nacht = a[2] == "nacht";
        const int w = a[4].toInt(), h = a[5].toInt();
        Bildarbeit::Stapler stapler;
        Bildarbeit::Ebenen e;
        for (int i = 6; i < a.size(); ++i) {
            QFile f(a[i]);
            if (!f.open(QIODevice::ReadOnly)) { printf("cannot read %s\n", qPrintable(a[i])); return 1; }
            QByteArray d = f.readAll();
            if (d.size() < w * h * 2) { printf("%s too short\n", qPrintable(a[i])); return 1; }
            Bildarbeit::rohHalbieren(reinterpret_cast<const unsigned short *>(d.constData()),
                                     w, h, w * 2, Bildarbeit::RGGB, e);
            if (a.size() > 7) {
                bool ok = stapler.hinzufuegen(e);
                printf("frame %d %s\n", i - 5, ok ? "added" : "skipped");
            }
        }
        if (a.size() > 7)
            stapler.ergebnis(e);
        printf("binned %dx%d after %d ms\n", e.w, e.h, t.elapsed());
        // STAPEL=out.dng: the linear planes as the app keeps them with RAW on
        if (!qgetenv("STAPEL").isEmpty()) {
            const bool ok = Bildarbeit::linearDng(e, 959.f, a.size() - 6, QString::fromLocal8Bit(qgetenv("STAPEL")));
            printf("stapel-dng %s after %d ms\n", ok ? "written" : "FAILED", t.elapsed());
        }
        // EV=-2 etc. in the environment: same target scaling as the app
        const double k = std::pow(2.0, 0.5 * qgetenv("EV").toDouble());
        QImage aus = nacht ? Bildarbeit::entwickeln(e, 6, 0, qBound(0.08, 0.36 * k, 0.6), 0.85)
                           : Bildarbeit::entwickeln(e, 12, 1, qBound(0.08, 0.40 * k, 0.6), 0.7);
        if (!aus.save(a[3], 0, 92))
            printf("saving %s failed\n", qPrintable(a[3]));
        printf("roh %dx%d in %d ms\n", aus.width(), aus.height(), t.elapsed());
        return 0;
    }
    return 2;
}
