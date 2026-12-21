#include "Kamera.h"
#include "Bildarbeit.h"
#include "fcam/FCamN9.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMetaObject>
#include <QPainter>
#include <QSettings>
#include <QThread>
#include <QThreadPool>
#include <QTime>
#include <QtConcurrentRun>

#include <cmath>
#include <vector>
#include <unistd.h>

namespace {

const int SUCHER_B = 640, SUCHER_H = 480;   // viewfinder frames, UYVY
const int SUCHER_MAX_ZEIT = 66000;          // viewfinder exposure cap: 15 fps
const int HAND_MAX_ZEIT = 66000;            // Auto: longest exposure held by hand (1/15 s)
const int SPORT_MAX_ZEIT = 4000;            // Sport: 1/250 s
const int NACHT_MAX_ZEIT = 1000000;         // Nacht: 1 s per frame, phone put down
const int NACHT_HAND_MAX_ZEIT = 125000;     // Nacht by hand: 1/8 s per frame
const int TAG_ZEIT = 33333;                 // Tag: gain 1 up to 1/30 s,
const float TAG_GAIN = 4.0f;                //   then gain up to 4,
const int TAG_MAX_ZEIT = 66667;             //   then up to 1/15 s, then more gain
const int SCHAERFE_B = 16, SCHAERFE_H = 12; // sharpness map cells
// HDR: the bracket around the metered exposure, reference first
const double HDR_REIHE[] = { 1.0, 0.25, 4.0 };
const int HDR_HELL_MAX_ZEIT = 125000;       // HDR bright frame in the dark: up to 1/8 s
const int HDR_BILDER = 3;
const double HDR_SAETTIGUNG = 1.1;          // fusion flattens the colour a little

void aufrufen(QObject *ziel, const char *methode)
{
    QMetaObject::invokeMethod(ziel, methode, Qt::QueuedConnection);
}

void aufrufen(QObject *ziel, const char *methode, const QString &text)
{
    QMetaObject::invokeMethod(ziel, methode, Qt::QueuedConnection, Q_ARG(QString, text));
}

void aufrufen(QObject *ziel, const char *methode, int wert)
{
    QMetaObject::invokeMethod(ziel, methode, Qt::QueuedConnection, Q_ARG(int, wert));
}

void aufrufen(QObject *ziel, const char *methode, bool wert)
{
    QMetaObject::invokeMethod(ziel, methode, Qt::QueuedConnection, Q_ARG(bool, wert));
}

// FCam's global event queue: logged and emptied. initialize() fails at
// once while any error event is queued, even an old one from the previous
// session (going to the gallery and back gave "Kamera lässt sich nicht
// starten").
void ereignisseLeeren(const char *wo)
{
    FCam::Event e;
    while (FCam::getNextEvent(&e))
        qWarning("nachtkamera: FCam-Ereignis (%s) Typ %d, %d: %s", wo, e.type, e.data,
                 e.description.c_str());
}

QString zeitText(int us)
{
    if (us >= 450000)
        return QString::number(us / 1e6, 'f', 1) + QLatin1String(" s");
    return QLatin1String("1/") + QString::number(qRound(1e6 / qMax(us, 1))) + QLatin1String(" s");
}

QString belichtungsText(int us, float gain, int bilder)
{
    QString t = zeitText(us) + QString::fromUtf8("  ×")
        + QString::number(gain, 'f', gain < 10 ? 1 : 0);
    if (bilder > 1)
        t += QString::fromUtf8("  · %1 Bilder").arg(bilder);
    return t;
}

// UYVY viewfinder frame -> RGB32, brightness multiplied by verstaerkung
// (preview only; the dark night viewfinder would be black otherwise).
// *mittelY gets the mean brightness of the output.
QImage sucherBild(const FCam::Image &bild, float verstaerkung, int *mittelY)
{
    const int w = bild.width(), h = bild.height();
    QImage aus(w, h, QImage::Format_RGB32);
    const int v = int(verstaerkung * 256);
    long long summe = 0;
    for (int y = 0; y < h; ++y) {
        const unsigned char *s = bild(0, y);
        QRgb *d = reinterpret_cast<QRgb *>(aus.scanLine(y));
        for (int x = 0; x + 1 < w; x += 2, s += 4) {
            const int u = s[0] - 128, vv = s[2] - 128;
            const int rd = (359 * vv) >> 8, gd = (88 * u + 183 * vv) >> 8, bd = (454 * u) >> 8;
            for (int k = 0; k < 2; ++k) {
                const int l = (s[1 + 2 * k] * v) >> 8;
                summe += l;
                const int r = l + rd, g = l - gd, b = l + bd;
                d[x + k] = qRgb(r < 0 ? 0 : (r > 255 ? 255 : r), g < 0 ? 0 : (g > 255 ? 255 : g),
                                b < 0 ? 0 : (b > 255 ? 255 : b));
            }
        }
    }
    *mittelY = int(summe / (w * h));
    return aus;
}

// RGB24 (FCam::demosaic) -> QImage
QImage rgbBild(const FCam::Image &bild)
{
    const int w = bild.width(), h = bild.height();
    QImage aus(w, h, QImage::Format_RGB32);
    for (int y = 0; y < h; ++y) {
        const unsigned char *s = bild(0, y);
        QRgb *d = reinterpret_cast<QRgb *>(aus.scanLine(y));
        for (int x = 0; x < w; ++x, s += 3)
            d[x] = qRgb(s[0], s[1], s[2]);
    }
    return aus;
}

// One picture to finish in the thread pool.
struct Arbeit {
    Kamera *kamera;
    int modus;
    double ev;                  // exposure compensation, also for the raw development
    bool entwickeln;            // raw path (dark): planes -> Bildarbeit::entwickeln
    bool entrauschen;           // normal path: FCam denoise (off at low gain: it blurs)
    bool natuerlich;            // raw path: natural night look
    Bildarbeit::Aufnahmeinfo info;  // for the Exif block
    FCam::Frame bild;           // normal path: demosaic this frame
    std::vector<FCam::Frame> reihe;  // HDR: the bracket, reference first
    Bildarbeit::Ebenen ebenen;  // raw path
    FCam::Frame roh;            // keep as DNG (invalid = no)
    QString ziel;
    QString rohZiel;
    QString stapelZiel;         // raw path: the linear planes as DNG (empty = no)
    int bilder;                 // frames in the planes
    Arbeit()
        : kamera(0), modus(0), ev(0), entwickeln(false), entrauschen(false), natuerlich(true),
          bilder(1) {}
};

// How the picture was taken, for the Exif description: "Nacht, 5 Bilder,
// natürlich, +1,0 EV" and so on (German, as the app).
QString beschreibung(int modus, double ev, int zeitManuell, const Arbeit &a)
{
    static const char *const namen[] = { "Auto", "Sport", "Sport Nacht", "Nacht", "Tag", "HDR" };
    QString s = QString::fromUtf8(namen[qBound(0, modus, 5)]);
    if (modus == Kamera::Hdr)
        s += QString::fromUtf8(", %1 Belichtungen").arg(a.bilder);
    else if (modus == Kamera::Nacht)
        s += QString::fromUtf8(", %1 %2").arg(a.bilder).arg(a.bilder == 1 ? "Bild" : "Bilder");
    if (a.entwickeln)
        s += a.natuerlich ? QString::fromUtf8(", natürlich") : QString::fromUtf8(", hell");
    if (modus != Kamera::SportNacht && ev != 0.0)
        s += QString::fromUtf8(", %1%2 EV").arg(ev > 0 ? "+" : "−")
                 .arg(QString::number(qAbs(ev), 'f', 1).replace(QLatin1Char('.'), QLatin1Char(',')));
    if (zeitManuell > 0)
        s += QString::fromUtf8(", Zeit fest");
    return s;
}

// White level of the N9's raw data (black level already removed).
const float ROH_WEISS = 959.f;

void fertigstellen(Arbeit a)
{
    QTime uhr;
    uhr.start();
    QString ergebnis;
    QImage aus;
    if (a.entwickeln && !a.stapelZiel.isEmpty()) {
        // before entwickeln(), which works on the planes in place
        if (!Bildarbeit::linearDng(a.ebenen, ROH_WEISS, a.bilder, a.stapelZiel))
            qWarning("nachtkamera: %s ließ sich nicht schreiben", qPrintable(a.stapelZiel));
    }
    if (a.entwickeln) {
        aus = Bildarbeit::entwickelnFuer(a.ebenen, a.modus == Kamera::Nacht, a.ev, a.natuerlich);
        a.ebenen = Bildarbeit::Ebenen();
    } else if (!a.reihe.empty()) {
        Bildarbeit::Belichtungsfusion fusion;
        for (size_t i = 0; i < a.reihe.size(); ++i) {
            const bool rauschfilter = a.reihe[i].gain() > 2.0f;
            FCam::Image rgb = FCam::demosaic(a.reihe[i], 50.0f, rauschfilter, 0, 2.2f);
            a.reihe[i] = FCam::Frame();
            if (rgb.valid()
                && !fusion.hinzufuegen(rgb(0, 0), rgb.width(), rgb.height(), rgb.bytesPerRow()))
                qWarning("nachtkamera: HDR-Bild %d nicht verwendet", int(i) + 1);
            qWarning("nachtkamera: HDR-Bild %d entwickelt nach %d ms", int(i) + 1, uhr.elapsed());
        }
        aus = fusion.ergebnis(HDR_SAETTIGUNG);
    } else if (a.bild.valid()) {
        FCam::Image rgb = FCam::demosaic(a.bild, 50.0f, a.entrauschen, 0, 2.2f);
        a.bild = FCam::Frame();
        if (rgb.valid())
            aus = rgbBild(rgb);
    }
    if (aus.isNull())
        ergebnis = QString::fromUtf8("!Bild ließ sich nicht verarbeiten");
    else if (!Bildarbeit::jpegSpeichern(aus, a.ziel, 92, a.info))
        ergebnis = QString::fromUtf8("!Speichern fehlgeschlagen (MyDocs voll?)");
    else
        ergebnis = a.ziel;
    if (a.roh.valid() && !ergebnis.startsWith(QLatin1Char('!')))
        FCam::saveDNG(a.roh, std::string(a.rohZiel.toLocal8Bit().constData()));
    if (!a.stapelZiel.isEmpty() && ergebnis.startsWith(QLatin1Char('!')))
        QFile::remove(a.stapelZiel);
    qWarning("nachtkamera: verarbeitet in %d ms: %s", uhr.elapsed(), qPrintable(ergebnis));
    aufrufen(a.kamera, "verarbeitet", ergebnis);
}

}  // namespace

// --- worker thread ------------------------------------------------------------

// Owns the FCam sensor and lens: streams the viewfinder, meters, focuses
// and takes the pictures. Talks to the item only through queued calls.
class KameraFaden : public QThread
{
public:
    struct Einstellungen {
        int modus;
        double ev;
        int zeitNenner;
        int bilder;
        bool originale;
        bool hand;
        int zeitManuell;        // µs, 0 = automatic (Tag, Auto, Nacht)
        bool natuerlich;        // night look of the raw development
        Einstellungen()
            : modus(0), ev(0), zeitNenner(60), bilder(5), originale(false), hand(false),
              zeitManuell(0), natuerlich(true) {}
    };

    explicit KameraFaden(Kamera *k)
        : m_kamera(k), m_sensor(0), m_linse(0), m_halt(false), m_ausloesen(false),
          m_fokusWunsch(false), m_fx(0.5f), m_fy(0.5f), m_bedarf(33000),
          m_afLaeuft(false), m_afDannAusloesen(false), m_afSchritt(0), m_afWarten(0),
          m_afX0(0), m_afY0(0), m_afX1(0), m_afY1(0), m_fokusStand(0) {}

    // Asks the thread to stop; it ends within ~50 ms, or after the frame it
    // is processing. Never waits (the GUI must not hang on the camera).
    void anhaltenAnfordern()
    {
        QMutexLocker l(&m_sperre);
        m_halt = true;
    }

    void einstellen(const Einstellungen &e)
    {
        QMutexLocker l(&m_sperre);
        m_einst = e;
    }

    void ausloesen(const QString &name)
    {
        QMutexLocker l(&m_sperre);
        m_ausloesen = true;
        m_name = name;
    }

    void fokussieren(float fx, float fy)
    {
        QMutexLocker l(&m_sperre);
        m_fokusWunsch = true;
        m_fx = fx;
        m_fy = fy;
    }

protected:
    void run();

private:
    struct Plan {
        int zeit;
        float gain;
        int bilder;
        bool entwickeln;
    };
    Plan planen(const Einstellungen &e) const;
    void tagBelichtung(double gesamt, int *zeit, float *gain) const;
    void fokusStarten(float fx, float fy);
    void fokusSchritt(const FCam::Frame &f);
    void aufnehmen(const Einstellungen &e, const QString &name);
    bool haltGewuenscht()
    {
        QMutexLocker l(&m_sperre);
        return m_halt;
    }
    // Next frame, polling so a stop request or a lost frame cannot block
    // the thread forever. Invalid frame on timeout or stop.
    FCam::Frame warteAufBild(int ms)
    {
        FCam::Sensor *s = m_sensor;
        QTime uhr;
        uhr.start();
        for (;;) {
            if (s->framesPending() > 0)
                return s->getFrame();
            if (haltGewuenscht() || uhr.elapsed() > ms)
                return FCam::Frame();
            usleep(10000);
        }
    }

    Kamera *m_kamera;
    FCam::N9::Sensor *m_sensor;
    FCam::N9::Lens *m_linse;
    FCam::Shot m_sucher;

    QMutex m_sperre;            // guards the fields up to m_fy
    bool m_halt;
    Einstellungen m_einst;
    bool m_ausloesen;
    QString m_name;
    bool m_fokusWunsch;
    float m_fx, m_fy;

    // metering (worker only): exposure x gain the scene needs, in us
    double m_bedarf;
    // autofocus sweep (worker only)
    bool m_afLaeuft;
    bool m_afDannAusloesen;
    int m_afSchritt, m_afWarten;
    int m_afX0, m_afY0, m_afX1, m_afY1;
    std::vector<float> m_afPos;
    std::vector<double> m_afWert;
    int m_fokusStand;           // 0 none, 2 sharp, 3 failed
    QString m_wartenderName;
    Einstellungen m_wartendeEinst;
};

// Tag and HDR: exposure x gain gesamt split for the lowest noise, but not
// so long that the hand blurs it.
void KameraFaden::tagBelichtung(double gesamt, int *zeit, float *gain) const
{
    const FCam::Sensor *s = m_sensor;
    int z = int(qBound(double(s->minExposure()), gesamt, double(TAG_ZEIT)));
    float g = float(gesamt / z);
    if (g > TAG_GAIN) {
        z = qMax(s->minExposure(), int(qMin(gesamt / TAG_GAIN, double(TAG_MAX_ZEIT))));
        g = float(gesamt / z);
    }
    *zeit = z;
    *gain = qBound(1.0f, g, s->maxGain());
}

KameraFaden::Plan KameraFaden::planen(const Einstellungen &e) const
{
    Plan p;
    p.bilder = 1;
    p.entwickeln = false;
    const FCam::Sensor *s = m_sensor;
    const float maxGain = s->maxGain();
    const double gesamt = m_bedarf * (e.modus == Kamera::SportNacht ? 1.0 : std::pow(2.0, e.ev));
    int grenze = HAND_MAX_ZEIT;
    if (e.modus == Kamera::Sport)
        grenze = SPORT_MAX_ZEIT;
    else if (e.modus == Kamera::SportNacht)
        grenze = 1000000 / qMax(1, e.zeitNenner);
    else if (e.modus == Kamera::Nacht)
        grenze = e.hand ? NACHT_HAND_MAX_ZEIT : NACHT_MAX_ZEIT;
    p.zeit = int(qBound(double(s->minExposure()), gesamt, double(grenze)));
    p.gain = float(qBound(1.0, gesamt / p.zeit, double(maxGain)));
    if (e.modus == Kamera::Tag || e.modus == Kamera::Hdr)
        tagBelichtung(gesamt, &p.zeit, &p.gain);
    const bool manuell = e.zeitManuell > 0
        && (e.modus == Kamera::Auto || e.modus == Kamera::Tag || e.modus == Kamera::Nacht);
    if (manuell) {
        p.zeit = qBound(s->minExposure(), e.zeitManuell, s->maxExposure());
        p.gain = float(qBound(1.0, gesamt / p.zeit, double(maxGain)));
    }
    if (e.modus == Kamera::Hdr) {
        p.bilder = HDR_BILDER;      // never the raw path: the bracket covers the dark
    } else if (e.modus == Kamera::Nacht) {
        p.bilder = qBound(1, e.bilder, 12);
        p.entwickeln = true;
    } else if (e.modus == Kamera::SportNacht) {
        p.entwickeln = true;
    } else {
        // Too dark even at full gain: the brightening raw path instead of
        // a black picture.
        p.entwickeln = gesamt > 1.5 * p.zeit * p.gain;
    }
    return p;
}

void KameraFaden::run()
{
    m_sensor = new FCam::N9::Sensor;
    m_linse = new FCam::N9::Lens;
    FCam::Sensor *s = m_sensor;     // calls through the base class, via the vtable
    FCam::Lens *linse = m_linse;
    s->attach(m_linse);
    ereignisseLeeren("vor dem Start");
    int rc = s->initialize(0);
    if (rc != 0) {
        ereignisseLeeren("Start fehlgeschlagen");
        usleep(200000);
        rc = s->initialize(0);
    }
    if (rc != 0) {
        ereignisseLeeren("zweiter Start fehlgeschlagen");
        aufrufen(m_kamera, "statusMeldung", QString::fromUtf8("Kamera lässt sich nicht starten"));
        delete m_linse;
        delete m_sensor;
        m_linse = 0;
        m_sensor = 0;
        return;
    }

    m_sucher = FCam::Shot();
    m_sucher.exposure = 33000;
    m_sucher.gain = 1.0f;
    m_sucher.frameTime = 33333;
    m_sucher.whiteBalance = 5000;
    m_sucher.image = FCam::Image(SUCHER_B, SUCHER_H, FCam::UYVY, FCam::Image::AutoAllocate);
    m_sucher.histogram.enabled = true;
    m_sucher.histogram.region = FCam::Rect(0, 0, SUCHER_B, SUCHER_H);
    m_sucher.sharpness.enabled = true;
    m_sucher.sharpness.size = FCam::Size(SCHAERFE_B, SCHAERFE_H);
    linse->setFocus(0.3f);      // ~ hyperfocal until the first autofocus
    s->stream(m_sucher);

    bool erstesBild = true;
    int bildNr = 0;
    QString letzteBelichtung;
    for (;;) {
        bool halt, ausloesen, fokus;
        float fx, fy;
        Einstellungen e;
        QString name;
        {
            QMutexLocker l(&m_sperre);
            halt = m_halt;
            ausloesen = m_ausloesen;
            m_ausloesen = false;
            fokus = m_fokusWunsch;
            m_fokusWunsch = false;
            fx = m_fx;
            fy = m_fy;
            e = m_einst;
            name = m_name;
        }
        if (halt)
            break;
        if (fokus && !m_afLaeuft)
            fokusStarten(fx, fy);
        if (ausloesen) {
            // The still modes focus first, unless already sharp; the sport
            // modes fire at once (the train does not wait).
            const bool scharfStellen = (e.modus == Kamera::Auto || e.modus == Kamera::Nacht
                                        || e.modus == Kamera::Tag || e.modus == Kamera::Hdr)
                && m_fokusStand != 2;
            // In the dark the sharpness map is mostly noise and the sweep
            // lands anywhere (night pictures came out with lights as discs):
            // Nacht then focuses at infinity, unless a tap found focus.
            const bool dunkel = m_bedarf > 0.9 * SUCHER_MAX_ZEIT * s->maxGain();
            if (scharfStellen && e.modus == Kamera::Nacht && dunkel) {
                linse->setFocus(linse->farFocus());
                for (int i = 0; i < 50 && linse->focusChanging(); ++i)
                    usleep(20000);
                m_fokusStand = 0;
                qWarning("nachtkamera: dunkel, Fokus unendlich");
                aufnehmen(e, name);
                s->stream(m_sucher);
                continue;
            }
            if (scharfStellen) {
                m_afDannAusloesen = true;
                m_wartenderName = name;
                m_wartendeEinst = e;
                if (!m_afLaeuft)
                    fokusStarten(0.5f, 0.5f);
            } else {
                aufnehmen(e, name);
                s->stream(m_sucher);
                continue;
            }
        }

        FCam::Frame f = warteAufBild(3000);
        if (!f.valid()) {
            if (!haltGewuenscht()) {
                qWarning("nachtkamera: kein Sucherbild seit 3 s, neu anfordern");
                s->stream(m_sucher);
            }
            continue;
        }
        if (f.image().type() != FCam::UYVY || !f.image().valid())
            continue;

        // Exposure stays fixed while the autofocus sweeps, or the sharpness
        // values would change with it.
        if (!m_afLaeuft) {
            FCam::autoExpose(&m_sucher, f, s->maxGain(), SUCHER_MAX_ZEIT);
            FCam::autoWhiteBalance(&m_sucher, f);
            s->stream(m_sucher);
        }

        // Metering: what the automatic reached, plus what is still missing
        // when it is at its limit (preview brightness is gamma coded, ~2.2).
        const double erreicht = double(f.exposure()) * f.gain();
        const float vorschau = float(qBound(1.0, std::sqrt(m_bedarf / qMax(erreicht, 1.0)), 4.0));
        int mittel = 128;
        QImage bild = sucherBild(f.image(), vorschau, &mittel);
        const int yRoh = int(mittel / vorschau);
        double bedarf = erreicht;
        const bool amAnschlag = f.gain() >= s->maxGain() * 0.95f
            && f.exposure() >= SUCHER_MAX_ZEIT * 0.9;
        if (amAnschlag && yRoh < 100)
            bedarf *= qBound(1.0, std::pow(110.0 / qMax(yRoh, 2), 2.2), 64.0);
        m_bedarf = 0.7 * m_bedarf + 0.3 * bedarf;
        m_kamera->sucherbildAbgeben(bild);
        if (erstesBild) {
            erstesBild = false;
            aufrufen(m_kamera, "kameraLaeuft");
        }

        if (m_afLaeuft) {
            fokusSchritt(f);
            if (!m_afLaeuft && m_afDannAusloesen) {
                m_afDannAusloesen = false;
                aufnehmen(m_wartendeEinst, m_wartenderName);
                s->stream(m_sucher);
            }
        }

        if (bildNr % 30 == 0)
            ereignisseLeeren("Sucher");
        if (++bildNr % 5 == 0) {
            const Plan p = planen(e);
            const QString t = belichtungsText(p.zeit, p.gain, p.bilder);
            if (t != letzteBelichtung) {
                letzteBelichtung = t;
                aufrufen(m_kamera, "belichtungMeldung", t);
            }
        }
    }

    s->stopStreaming();
    {
        QTime uhr;
        uhr.start();
        while ((s->shotsPending() > 0 || s->framesPending() > 0) && uhr.elapsed() < 3000) {
            if (s->framesPending() > 0)
                s->getFrame();
            else
                usleep(10000);
        }
    }
    s->stop();
    ereignisseLeeren("Anhalten");
    qWarning("nachtkamera: Kamera angehalten");
    delete m_linse;
    delete m_sensor;
    m_linse = 0;
    m_sensor = 0;
}

// --- autofocus: sweep the lens, take the sharpest position --------------------

void KameraFaden::fokusStarten(float fx, float fy)
{
    // diopters: infinity .. 11 cm, denser at the far end
    static const float pos[] = { 0.0f, 0.35f, 0.7f, 1.1f, 1.6f, 2.3f, 3.2f, 4.5f, 6.3f, 9.0f };
    m_afPos.assign(pos, pos + sizeof pos / sizeof pos[0]);
    m_afWert.assign(m_afPos.size(), 0.0);
    const int cx = qBound(0, int(fx * SCHAERFE_B), SCHAERFE_B - 1);
    const int cy = qBound(0, int(fy * SCHAERFE_H), SCHAERFE_H - 1);
    m_afX0 = qMax(0, cx - 2);
    m_afX1 = qMin(SCHAERFE_B - 1, cx + 2);
    m_afY0 = qMax(0, cy - 2);
    m_afY1 = qMin(SCHAERFE_H - 1, cy + 1);
    m_afSchritt = 0;
    m_afWarten = 2;
    m_afLaeuft = true;
    m_fokusStand = 0;
    FCam::Lens *linse = m_linse;
    linse->setFocus(m_afPos[0]);
    aufrufen(m_kamera, "fokusMeldung", 1);
}

void KameraFaden::fokusSchritt(const FCam::Frame &f)
{
    FCam::Lens *linse = m_linse;
    if (linse->focusChanging())
        return;
    if (m_afWarten > 0) {      // frames still exposed while the lens moved
        --m_afWarten;
        return;
    }
    const FCam::SharpnessMap &k = f.sharpness();
    double summe = 0;
    if (k.valid() && k.width() == SCHAERFE_B && k.height() == SCHAERFE_H) {
        for (int y = m_afY0; y <= m_afY1; ++y)
            for (int x = m_afX0; x <= m_afX1; ++x)
                summe += k(x, y);
    }
    m_afWert[m_afSchritt] = summe;
    if (++m_afSchritt < int(m_afPos.size())) {
        linse->setFocus(m_afPos[m_afSchritt]);
        m_afWarten = 2;
        return;
    }
    int beste = 0;
    double kleinste = m_afWert[0];
    for (int i = 1; i < int(m_afWert.size()); ++i) {
        if (m_afWert[i] > m_afWert[beste])
            beste = i;
        kleinste = qMin(kleinste, m_afWert[i]);
    }
    m_afLaeuft = false;
    qWarning("nachtkamera: Fokus bestes %d (%.2f dpt), Schaerfe %.0f..%.0f", beste,
             m_afPos[beste], kleinste, m_afWert[beste]);
    // No clear peak (dark, flat wall): park at infinity, most night scenes
    // are far away.
    if (m_afWert[beste] <= 0 || m_afWert[beste] < 1.3 * kleinste) {
        linse->setFocus(linse->farFocus());
        m_fokusStand = 3;
    } else {
        linse->setFocus(m_afPos[beste]);
        m_fokusStand = 2;
    }
    aufrufen(m_kamera, "fokusMeldung", m_fokusStand);
}

// --- capture --------------------------------------------------------------------

void KameraFaden::aufnehmen(const Einstellungen &e, const QString &name)
{
    FCam::Sensor *s = m_sensor;
    const Plan p = planen(e);
    const FCam::Size gross = s->maxImageSize();
    qWarning("nachtkamera: Aufnahme Modus %d, %d us, Gain %.2f, %d Bild(er), %s", e.modus,
             p.zeit, p.gain, p.bilder, p.entwickeln ? "entwickeln" : "demosaic");

    FCam::Shot shot = m_sucher;
    shot.histogram.enabled = false;
    shot.sharpness.enabled = false;
    shot.exposure = p.zeit;
    shot.gain = p.gain;
    shot.frameTime = qMax(p.zeit + 1000, s->minFrameTime());
    shot.image = FCam::Image(gross, FCam::RAW, FCam::Image::AutoAllocate);
    std::vector<FCam::Shot> shots(p.bilder, shot);
    const bool hdr = e.modus == Kamera::Hdr;
    if (hdr) {
        const double gesamt = double(p.zeit) * p.gain;
        for (int i = 0; i < p.bilder; ++i) {
            const double soll = gesamt * HDR_REIHE[i];
            tagBelichtung(soll, &shots[i].exposure, &shots[i].gain);
            // In the dark the Tag limits (1/15 s, full gain) leave the bright
            // frame no brighter than the reference: allow it up to 1/8 s.
            if (HDR_REIHE[i] > 1.0 && shots[i].exposure * double(shots[i].gain) < soll * 0.95) {
                const int z = int(qBound(double(shots[i].exposure), soll / s->maxGain(),
                                         double(HDR_HELL_MAX_ZEIT)));
                shots[i].exposure = z;
                shots[i].gain = float(qBound(1.0, soll / z, double(s->maxGain())));
            }
            shots[i].frameTime = qMax(shots[i].exposure + 1000, s->minFrameTime());
            qWarning("nachtkamera: HDR-Reihe %d: %d us, Gain %.2f", i + 1, shots[i].exposure,
                     shots[i].gain);
        }
    }
    s->stopStreaming();
    s->capture(shots);
    if (p.bilder > 1)
        aufrufen(m_kamera, "statusMeldung",
                 QString::fromUtf8("Stillhalten … 1/%1").arg(p.bilder));

    Arbeit a;
    a.kamera = m_kamera;
    a.modus = e.modus;
    a.ev = e.modus == Kamera::SportNacht ? 0.0 : e.ev;
    a.entwickeln = p.entwickeln;
    a.entrauschen = p.gain > 2.0f;
    a.natuerlich = e.natuerlich;
    a.ziel = Kamera::fotoOrdner() + QLatin1Char('/') + name + QLatin1String(".jpg");
    a.rohZiel = Kamera::fotoOrdner() + QLatin1Char('/') + name + QLatin1String("_roh.dng");
    Bildarbeit::Stapler stapler;
    int bekommen = 0, uebersprungen = 0;
    QTime uhr;
    uhr.start();
    while (bekommen < p.bilder) {
        // first frame: pipeline switch to full resolution as well
        const int bildZeit = shots[qMin(bekommen, p.bilder - 1)].frameTime;
        FCam::Frame f = warteAufBild(bildZeit / 1000 + (bekommen == 0 ? 6000 : 3000));
        if (!f.valid()) {
            qWarning("nachtkamera: Bild %d kam nicht (%s)", bekommen + 1,
                     haltGewuenscht() ? "abgebrochen" : "Zeitüberschreitung");
            break;
        }
        const FCam::Image img = f.image();
        // viewfinder frames still in the pipeline come out first
        if (img.type() != FCam::RAW || int(img.width()) != gross.width || !img.valid()) {
            if (++uebersprungen > 20)
                break;
            continue;
        }
        ++bekommen;
        qWarning("nachtkamera: Bild %d nach %d ms: %d us (gewollt %d), Gain %.2f", bekommen,
                 uhr.elapsed(), f.exposure(), p.zeit, f.gain());
        if (bekommen == 1) {
            a.info.belichtungUs = f.exposure();
            a.info.iso = int(f.gain() * 100.0f + 0.5f);
            if (e.originale)
                a.roh = f;
        }
        if (hdr) {
            a.reihe.push_back(f);
        } else if (p.entwickeln) {
            Bildarbeit::Ebenen ebenen;
            Bildarbeit::rohHalbieren(reinterpret_cast<const unsigned short *>(img(0, 0)),
                                     img.width(), img.height(), img.bytesPerRow(),
                                     int(f.platform().bayerPattern()), ebenen);
            if (p.bilder > 1) {
                if (!stapler.hinzufuegen(ebenen))
                    qWarning("nachtkamera: Bild %d passt nicht, verworfen", bekommen);
            } else {
                a.ebenen = ebenen;
            }
        } else {
            a.bild = f;
        }
        qWarning("nachtkamera: Bild %d verarbeitet nach %d ms", bekommen, uhr.elapsed());
        if (bekommen < p.bilder)
            aufrufen(m_kamera, "statusMeldung", QString::fromUtf8("Stillhalten … %1/%2")
                     .arg(bekommen + 1).arg(p.bilder));
    }
    if (p.bilder > 1 && stapler.bilder() > 0) {
        a.bilder = stapler.bilder();
        stapler.ergebnis(a.ebenen);
    }
    // RAW on: the planes the picture is developed from, for Fotoschliff
    if (e.originale && p.entwickeln)
        a.stapelZiel = Kamera::fotoOrdner() + QLatin1Char('/') + name + QLatin1String("_stapel.dng");

    // frames still queued (stopped early): out of the pipeline
    while (s->shotsPending() > 0 || s->framesPending() > 0) {
        FCam::Frame rest = warteAufBild(shots.back().frameTime / 1000 + 2000);
        if (!rest.valid())
            break;
    }
    if (hdr)
        a.bilder = int(a.reihe.size());
    const bool festeZeit = e.zeitManuell > 0
        && (e.modus == Kamera::Auto || e.modus == Kamera::Tag || e.modus == Kamera::Nacht);
    a.info.beschreibung = beschreibung(e.modus, a.ev, festeZeit ? e.zeitManuell : 0, a);
    const bool ok = bekommen > 0 && !haltGewuenscht()
        && (hdr ? !a.reihe.empty() : (p.entwickeln ? !a.ebenen.leer() : a.bild.valid()));
    ereignisseLeeren("Aufnahme");
    aufrufen(m_kamera, "aufnahmeFertig", ok);
    if (ok)
        QtConcurrent::run(fertigstellen, a);
}

// --- item -------------------------------------------------------------------------

Kamera::Kamera(QDeclarativeItem *parent)
    : QDeclarativeItem(parent), m_faden(0), m_alterFaden(0),
      m_modus(Auto), m_ev(0), m_zeitNenner(60), m_bilderProFoto(5),
      m_originaleBehalten(false), m_ausDerHand(false), m_nachtNatuerlich(true), m_zeitManuell(0),
      m_aktiv(false),
      m_laeuft(false), m_nimmtAuf(false), m_arbeitet(false), m_bildUnterwegs(false),
      m_fokus(0)
{
    setFlag(QGraphicsItem::ItemHasNoContents, false);

    QSettings s;
    m_modus = qBound(0, s.value(QLatin1String("modus"), int(Auto)).toInt(), 5);
    m_ev = qBound(-2.0, s.value(QLatin1String("ev"), 0.0).toDouble(), 2.0);
    m_zeitNenner = s.value(QLatin1String("zeitNenner"), 60).toInt();
    m_bilderProFoto = s.value(QLatin1String("bilderProFoto"), 5).toInt();
    m_originaleBehalten = s.value(QLatin1String("originaleBehalten"), false).toBool();
    m_ausDerHand = s.value(QLatin1String("ausDerHand"), false).toBool();
    m_nachtNatuerlich = s.value(QLatin1String("nachtNatuerlich"), true).toBool();
    m_zeitManuell = qMax(0, s.value(QLatin1String("zeitManuell"), 0).toInt());

    QDir().mkpath(fotoOrdner());
}

Kamera::~Kamera()
{
    KameraFaden *f[2] = { m_faden, m_alterFaden };
    for (int i = 0; i < 2; ++i) {
        if (f[i]) {
            f[i]->anhaltenAnfordern();
            f[i]->wait(10000);
            delete f[i];
        }
    }
    QThreadPool::globalInstance()->waitForDone();
}

QString Kamera::fotoOrdner()
{
    return QDir::homePath() + QLatin1String("/MyDocs/DCIM");
}

QString Kamera::basisName()
{
    return QLatin1String("NK_")
        + QDateTime::currentDateTime().toString(QLatin1String("yyyyMMdd_HHmmss"));
}

// --- settings ---------------------------------------------------------------

void Kamera::setModus(int m)
{
    m = qBound(0, m, 5);
    if (m == m_modus)
        return;
    m_modus = m;
    einstellungenWeitergeben();
    speichernEinstellungen();
    emit modusChanged();
}

void Kamera::setEv(qreal ev)
{
    ev = qBound(-2.0, double(ev), 2.0);
    if (qFuzzyCompare(ev + 10, m_ev + 10))
        return;
    m_ev = ev;
    einstellungenWeitergeben();
    speichernEinstellungen();
    emit evChanged();
}

void Kamera::setZeitNenner(int n)
{
    if (n == m_zeitNenner)
        return;
    m_zeitNenner = n;
    einstellungenWeitergeben();
    speichernEinstellungen();
    emit zeitNennerChanged();
}

void Kamera::setBilderProFoto(int n)
{
    n = qBound(2, n, 12);
    if (n == m_bilderProFoto)
        return;
    m_bilderProFoto = n;
    einstellungenWeitergeben();
    speichernEinstellungen();
    emit bilderProFotoChanged();
}

void Kamera::setOriginaleBehalten(bool b)
{
    if (b == m_originaleBehalten)
        return;
    m_originaleBehalten = b;
    einstellungenWeitergeben();
    speichernEinstellungen();
    emit originaleBehaltenChanged();
}

void Kamera::setNachtNatuerlich(bool b)
{
    if (b == m_nachtNatuerlich)
        return;
    m_nachtNatuerlich = b;
    einstellungenWeitergeben();
    speichernEinstellungen();
    emit nachtNatuerlichChanged();
}

void Kamera::setAusDerHand(bool b)
{
    if (b == m_ausDerHand)
        return;
    m_ausDerHand = b;
    einstellungenWeitergeben();
    speichernEinstellungen();
    emit ausDerHandChanged();
}

void Kamera::setZeitManuell(int us)
{
    us = us <= 0 ? 0 : qBound(100, us, 1000000);
    if (us == m_zeitManuell)
        return;
    m_zeitManuell = us;
    einstellungenWeitergeben();
    speichernEinstellungen();
    emit zeitManuellChanged();
}

void Kamera::speichernEinstellungen()
{
    QSettings s;
    s.setValue(QLatin1String("modus"), m_modus);
    s.setValue(QLatin1String("ev"), double(m_ev));
    s.setValue(QLatin1String("zeitNenner"), m_zeitNenner);
    s.setValue(QLatin1String("bilderProFoto"), m_bilderProFoto);
    s.setValue(QLatin1String("originaleBehalten"), m_originaleBehalten);
    s.setValue(QLatin1String("ausDerHand"), m_ausDerHand);
    s.setValue(QLatin1String("nachtNatuerlich"), m_nachtNatuerlich);
    s.setValue(QLatin1String("zeitManuell"), m_zeitManuell);
}

void Kamera::einstellungenWeitergeben()
{
    if (!m_faden)
        return;
    KameraFaden::Einstellungen e;
    e.modus = m_modus;
    e.ev = m_ev;
    e.zeitNenner = m_zeitNenner;
    e.bilder = m_bilderProFoto;
    e.originale = m_originaleBehalten;
    e.hand = m_ausDerHand;
    e.natuerlich = m_nachtNatuerlich;
    e.zeitManuell = m_zeitManuell;
    m_faden->einstellen(e);
}

void Kamera::setAktiv(bool a)
{
    if (a == m_aktiv)
        return;
    m_aktiv = a;
    qWarning("nachtkamera: aktiv=%d", int(a));
    // The camera is a shared resource on Harmattan: release it while in the
    // background so the stock camera (or a call) can have it.
    if (a) {
        fadenStarten();
    } else {
        if (m_faden) {
            // let it finish on its own; fadenFertig() cleans up
            m_faden->anhaltenAnfordern();
            m_alterFaden = m_faden;
            m_faden = 0;
        }
        m_laeuft = false;
        if (m_nimmtAuf) {
            m_nimmtAuf = false;
            setMeldung(QString::fromUtf8("Aufnahme abgebrochen"));
        }
        setFokus(0);
        update();
    }
    emit aktivChanged();
    emit zustandChanged();
}

void Kamera::fadenStarten()
{
    if (m_faden || !m_aktiv)
        return;
    setMeldung(QString::fromUtf8("Kamera startet …"));
    // the old thread still releases the sensor: start when it is done
    if (m_alterFaden)
        return;
    m_faden = new KameraFaden(this);
    connect(m_faden, SIGNAL(finished()), this, SLOT(fadenFertig()), Qt::QueuedConnection);
    einstellungenWeitergeben();
    m_faden->start();
}

void Kamera::fadenFertig()
{
    if (m_alterFaden && m_alterFaden->isFinished()) {
        delete m_alterFaden;
        m_alterFaden = 0;
    }
    if (m_faden && m_faden->isFinished()) {
        // ended by itself: the camera could not be started
        delete m_faden;
        m_faden = 0;
        m_laeuft = false;
        emit zustandChanged();
        return;
    }
    fadenStarten();
}

// --- viewfinder -----------------------------------------------------------------

void Kamera::sucherbildAbgeben(const QImage &bild)
{
    QMutexLocker l(&m_bildSperre);
    m_neuesBild = bild;
    if (!m_bildUnterwegs) {
        m_bildUnterwegs = true;
        aufrufen(this, "sucherbildDa");
    }
}

void Kamera::sucherbildDa()
{
    {
        QMutexLocker l(&m_bildSperre);
        m_bild = m_neuesBild;
        m_neuesBild = QImage();
        m_bildUnterwegs = false;
    }
    update();
}

QRectF Kamera::bildRechteck() const
{
    // 4:3 frame, as large as fits, centred
    const qreal w = width(), h = height();
    qreal bw = w, bh = w * 3 / 4;
    if (bh > h) {
        bh = h;
        bw = h * 4 / 3;
    }
    return QRectF((w - bw) / 2, (h - bh) / 2, bw, bh);
}

void Kamera::paint(QPainter *maler, const QStyleOptionGraphicsItem *, QWidget *)
{
    maler->fillRect(boundingRect(), Qt::black);
    if (!m_bild.isNull() && m_aktiv)
        maler->drawImage(bildRechteck(), m_bild);
}

// --- capture ----------------------------------------------------------------

bool Kamera::bereit() const
{
    return m_aktiv && m_laeuft && !beschaeftigt();
}

void Kamera::ausloesen()
{
    if (!bereit())
        return;
    m_nimmtAuf = true;
    if (m_modus == Nacht && m_fokus != 2)
        setMeldung(QString::fromUtf8("Stellt scharf …"));
    emit zustandChanged();
    m_faden->ausloesen(basisName());
}

void Kamera::fokussieren(qreal x, qreal y)
{
    if (!m_aktiv || !m_faden || beschaeftigt())
        return;
    const QRectF r = bildRechteck();
    if (!r.contains(x, y))
        return;
    m_faden->fokussieren(float((x - r.left()) / r.width()), float((y - r.top()) / r.height()));
}

void Kamera::kameraLaeuft()
{
    m_laeuft = true;
    if (m_meldung == QString::fromUtf8("Kamera startet …"))
        setMeldung(QString());
    emit zustandChanged();
}

void Kamera::belichtungMeldung(const QString &text)
{
    if (text == m_belichtung)
        return;
    m_belichtung = text;
    emit belichtungChanged();
}

void Kamera::fokusMeldung(int f)
{
    setFokus(f);
}

void Kamera::statusMeldung(const QString &text)
{
    setMeldung(text);
}

void Kamera::aufnahmeFertig(bool ok)
{
    if (!m_nimmtAuf)    // a stopped thread reporting late
        return;
    m_nimmtAuf = false;
    if (ok) {
        m_arbeitet = true;
        setMeldung(m_modus == Nacht ? QString::fromUtf8("Bilder werden übereinandergelegt …")
                                    : QString::fromUtf8("Wird gespeichert …"));
    } else {
        setMeldung(QString::fromUtf8("Aufnahme fehlgeschlagen"));
    }
    emit zustandChanged();
}

void Kamera::verarbeitet(const QString &ergebnis)
{
    m_arbeitet = false;
    if (ergebnis.startsWith(QLatin1Char('!'))) {
        setMeldung(ergebnis.mid(1));
    } else {
        m_letztesBild = ergebnis;
        emit letztesBildChanged();
        setMeldung(QString());
    }
    emit zustandChanged();
}

void Kamera::setMeldung(const QString &m)
{
    if (m == m_meldung)
        return;
    m_meldung = m;
    emit zustandChanged();
}

void Kamera::setFokus(int f)
{
    if (f == m_fokus)
        return;
    m_fokus = f;
    emit fokusChanged();
}
