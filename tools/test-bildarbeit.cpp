// PC test of src/Bildarbeit.cpp against the desktop Qt 4.8 of the QtSDK.
//   tools/test-bildarbeit.sh hell IN.jpg OUT.jpg
//   tools/test-bildarbeit.sh stapel OUT.jpg IN1.jpg IN2.jpg ...
//   tools/test-bildarbeit.sh roh sport|nacht OUT.jpg W H IN1.u16 [IN2.u16 ...]
//       raw RGGB frames as plain little-endian 16 bit dumps (black level removed);
//       STAPEL=out.dng also writes the linear planes as the app's _stapel.dng,
//       EV=-2..2 the compensation, HELL=1 the bright neutral night look
//   tools/test-bildarbeit.sh exif IN OUT.jpg   (JPEG with the app's Exif block)
//   tools/test-bildarbeit.sh hdr OUT.jpg REF.jpg IN2.jpg ...
//       exposure fusion of a bracketed series, REF first (SAETTIGUNG=1.1)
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
    if (a.size() == 4 && a[1] == "exif") {
        Bildarbeit::Aufnahmeinfo info;
        info.beschreibung = QString::fromUtf8("Nacht, 5 Bilder, natürlich, +0,5 EV");
        info.belichtungUs = 66000;
        info.iso = 800;
        const bool ok = Bildarbeit::jpegSpeichern(QImage(a[2]), a[3], 92, info);
        printf("exif %s\n", ok ? "written" : "FAILED");
        return ok ? 0 : 1;
    }
    if (a.size() == 4 && a[1] == "versatz") {
        int dx, dy;
        bool ok = Bildarbeit::verschiebungFinden(QImage(a[2]).convertToFormat(QImage::Format_RGB32),
                                                 QImage(a[3]).convertToFormat(QImage::Format_RGB32), &dx, &dy);
        printf("versatz ok=%d dx=%d dy=%d (%d ms)\n", ok, dx, dy, t.elapsed());
        return 0;
    }
    if (a.size() >= 4 && a[1] == "hdr") {
        Bildarbeit::Belichtungsfusion fusion;
        for (int i = 3; i < a.size(); ++i) {
            QImage b = QImage(a[i]).convertToFormat(QImage::Format_RGB32);
            std::vector<unsigned char> rgb(size_t(b.width()) * b.height() * 3);
            for (int y = 0; y < b.height(); ++y) {
                const QRgb *s = reinterpret_cast<const QRgb *>(b.constScanLine(y));
                unsigned char *d = &rgb[size_t(y) * b.width() * 3];
                for (int x = 0; x < b.width(); ++x) {
                    d[3 * x] = qRed(s[x]);
                    d[3 * x + 1] = qGreen(s[x]);
                    d[3 * x + 2] = qBlue(s[x]);
                }
            }
            QTime t1;
            t1.start();
            bool ok = fusion.hinzufuegen(&rgb[0], b.width(), b.height(), b.width() * 3);
            printf("frame %d %s (%d ms)\n", i - 2, ok ? "added" : "REJECTED", t1.elapsed());
        }
        const QByteArray sat = qgetenv("SAETTIGUNG");
        QTime t2;
        t2.start();
        QImage aus = fusion.ergebnis(sat.isEmpty() ? 1.1 : sat.toDouble());
        printf("fusion %dx%d in %d ms (total %d ms)\n", aus.width(), aus.height(), t2.elapsed(), t.elapsed());
        if (aus.isNull() || !aus.save(a[2], 0, 92)) { printf("saving failed\n"); return 1; }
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
        // HELL=1: the bright neutral look instead of the natural one
        QImage aus = Bildarbeit::entwickelnFuer(e, nacht, qgetenv("EV").toDouble(),
                                                qgetenv("HELL").isEmpty());
        if (!aus.save(a[3], 0, 92))
            printf("saving %s failed\n", qPrintable(a[3]));
        printf("roh %dx%d in %d ms\n", aus.width(), aus.height(), t.elapsed());
        return 0;
    }
    return 2;
}
