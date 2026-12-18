#include "Kamera.h"
#include "Bildarbeit.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QtConcurrentRun>

#include <qcameraexposure.h>
#include <qcamerafocus.h>
#include <qgraphicsvideoitem.h>
#include <qmediaencodersettings.h>

namespace {

// Hidden working directory for frames that only feed the stacking; the
// tracker (and so the gallery) skips dot directories.
QString arbeitsOrdner()
{
    return QDir::homePath() + QLatin1String("/MyDocs/.nachtkamera");
}

struct Arbeit {
    int modus;
    QStringList dateien;   // captured frames, first one is the reference
    QString ziel;          // final picture
    QString roh;           // where to keep the original, empty = delete
};

// Runs in a worker thread (QtConcurrent). Returns the saved file or an
// error text starting with "!".
QString verarbeiten(Arbeit a)
{
    QImage aus;
    if (a.modus == Kamera::SportNacht) {
        QImage bild(a.dateien.first());
        if (bild.isNull())
            return QString::fromUtf8("!Foto lässt sich nicht lesen");
        aus = Bildarbeit::aufhellen(bild);
    } else {
        Bildarbeit::Ergebnis e;
        aus = Bildarbeit::stapeln(a.dateien, &e);
        if (!e.ok)
            return QLatin1String("!") + e.fehler;
    }
    if (!aus.save(a.ziel, "JPEG", 92))
        return QString::fromUtf8("!Speichern fehlgeschlagen (MyDocs voll?)");

    // Originals: keep the first frame next to the result, drop the rest.
    for (int i = 0; i < a.dateien.size(); ++i) {
        if (i == 0 && !a.roh.isEmpty()) {
            if (a.dateien.at(0) != a.roh) {
                QFile::remove(a.roh);
                QFile::rename(a.dateien.at(0), a.roh);
            }
        } else {
            QFile::remove(a.dateien.at(i));
        }
    }
    return a.ziel;
}

const char *modusSchluessel = "modus";

}  // namespace

Kamera::Kamera(QDeclarativeItem *parent)
    : QDeclarativeItem(parent),
      m_kamera(0), m_aufnahme(0), m_sucher(0),
      m_modus(Auto), m_ev(0), m_zeitNenner(60), m_bilderProFoto(5),
      m_originaleBehalten(true), m_aktiv(false), m_aufloesungGesetzt(false),
      m_serieOffen(0), m_serieModus(Auto), m_warteAufFokus(false), m_warteAufBereit(false),
      m_arbeitet(false), m_fokus(0)
{
    setFlag(QGraphicsItem::ItemHasNoContents, false);

    QSettings s;
    m_modus = qBound(0, s.value(QLatin1String(modusSchluessel), int(Auto)).toInt(), 3);
    m_ev = qBound(-2.0, s.value(QLatin1String("ev"), 0.0).toDouble(), 2.0);
    m_zeitNenner = s.value(QLatin1String("zeitNenner"), 60).toInt();
    m_bilderProFoto = s.value(QLatin1String("bilderProFoto"), 5).toInt();
    m_originaleBehalten = s.value(QLatin1String("originaleBehalten"), true).toBool();

    m_kamera = new QCamera(this);
    m_sucher = new QGraphicsVideoItem(this);
    m_sucher->setAspectRatioMode(Qt::KeepAspectRatio);
    m_kamera->setViewfinder(m_sucher);
    m_kamera->setCaptureMode(QCamera::CaptureStillImage);
    m_aufnahme = new QCameraImageCapture(m_kamera, this);

    connect(m_kamera, SIGNAL(statusChanged(QCamera::Status)),
            this, SLOT(kameraStatus(QCamera::Status)));
    connect(m_kamera, SIGNAL(stateChanged(QCamera::State)),
            this, SLOT(kameraZustand(QCamera::State)));
    connect(m_kamera, SIGNAL(error(QCamera::Error)), this, SLOT(kameraFehler(QCamera::Error)));
    connect(m_sucher, SIGNAL(nativeSizeChanged(QSizeF)), this, SLOT(sucherGroesse(QSizeF)));
    qWarning("nachtkamera: Kamera verfuegbar=%d, Fehler=%d", int(m_kamera->isAvailable()),
             int(m_kamera->availabilityError()));
    connect(m_kamera, SIGNAL(lockStatusChanged(QCamera::LockStatus,QCamera::LockChangeReason)),
            this, SLOT(sperreGeaendert(QCamera::LockStatus,QCamera::LockChangeReason)));
    connect(m_aufnahme, SIGNAL(readyForCaptureChanged(bool)), this, SLOT(bereitGeaendert(bool)));
    connect(m_aufnahme, SIGNAL(imageSaved(int,QString)), this, SLOT(gespeichert(int,QString)));
    connect(m_aufnahme, SIGNAL(error(int,QCameraImageCapture::Error,QString)),
            this, SLOT(aufnahmeFehler(int,QCameraImageCapture::Error,QString)));
    connect(&m_arbeit, SIGNAL(finished()), this, SLOT(verarbeitet()));

    m_fokusZeit.setSingleShot(true);
    connect(&m_fokusZeit, SIGNAL(timeout()), this, SLOT(fokusZeitUm()));
    // The exposure the automatic picks is only readable, not signalled
    // reliably by camerabin; poll it for the info line.
    m_belichtungsTakt.setInterval(700);
    connect(&m_belichtungsTakt, SIGNAL(timeout()), this, SLOT(belichtungLesen()));

    QDir().mkpath(fotoOrdner());
    QDir().mkpath(arbeitsOrdner());
}

Kamera::~Kamera()
{
    m_arbeit.waitForFinished();
    if (m_kamera)
        m_kamera->stop();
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

void Kamera::geometryChanged(const QRectF &neu, const QRectF &alt)
{
    m_sucher->setSize(neu.size());
    QDeclarativeItem::geometryChanged(neu, alt);
}

// --- settings ---------------------------------------------------------------

void Kamera::setModus(int m)
{
    m = qBound(0, m, 3);
    if (m == m_modus)
        return;
    m_modus = m;
    einstellungenAnwenden();
    speichernEinstellungen();
    emit modusChanged();
}

void Kamera::setEv(qreal ev)
{
    ev = qBound(-2.0, double(ev), 2.0);
    if (qFuzzyCompare(ev + 10, m_ev + 10))
        return;
    m_ev = ev;
    einstellungenAnwenden();
    speichernEinstellungen();
    emit evChanged();
}

void Kamera::setZeitNenner(int n)
{
    if (n == m_zeitNenner)
        return;
    m_zeitNenner = n;
    einstellungenAnwenden();
    speichernEinstellungen();
    emit zeitNennerChanged();
}

void Kamera::setBilderProFoto(int n)
{
    n = qBound(2, n, 12);
    if (n == m_bilderProFoto)
        return;
    m_bilderProFoto = n;
    speichernEinstellungen();
    emit bilderProFotoChanged();
}

void Kamera::setOriginaleBehalten(bool b)
{
    if (b == m_originaleBehalten)
        return;
    m_originaleBehalten = b;
    speichernEinstellungen();
    emit originaleBehaltenChanged();
}

void Kamera::speichernEinstellungen()
{
    QSettings s;
    s.setValue(QLatin1String(modusSchluessel), m_modus);
    s.setValue(QLatin1String("ev"), double(m_ev));
    s.setValue(QLatin1String("zeitNenner"), m_zeitNenner);
    s.setValue(QLatin1String("bilderProFoto"), m_bilderProFoto);
    s.setValue(QLatin1String("originaleBehalten"), m_originaleBehalten);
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
        m_kamera->start();
        m_belichtungsTakt.start();
    } else {
        m_belichtungsTakt.stop();
        m_fokusZeit.stop();
        m_warteAufFokus = m_warteAufBereit = false;
        if (m_serieOffen > 0) {
            // a night series cannot continue without the camera
            m_serieOffen = 0;
            for (int i = 0; i < m_serieDateien.size(); ++i)
                QFile::remove(m_serieDateien.at(i));
            m_serieDateien.clear();
            setMeldung(QString::fromUtf8("Serie abgebrochen"));
        }
        m_kamera->unlock();
        m_kamera->stop();
        setFokus(0);
    }
    emit aktivChanged();
    emit zustandChanged();
}

// Scene and exposure per mode. Sport Nacht is the only manual one: a fixed
// short time against motion blur and the highest ISO, the picture then gets
// brightened in software.
void Kamera::einstellungenAnwenden()
{
    QCameraExposure *b = m_kamera->exposure();
    if (!b)
        return;
    b->setFlashMode(QCameraExposure::FlashOff);
    switch (m_modus) {
    case Sport:
        b->setExposureMode(QCameraExposure::ExposureSports);
        b->setAutoIsoSensitivity();
        b->setAutoShutterSpeed();
        b->setExposureCompensation(m_ev);
        break;
    case SportNacht:
        b->setExposureMode(QCameraExposure::ExposureManual);
        b->setManualShutterSpeed(1.0 / qMax(1, m_zeitNenner));
        b->setManualIsoSensitivity(800);
        b->setExposureCompensation(0);
        break;
    case Nacht:
        b->setExposureMode(QCameraExposure::ExposureNight);
        b->setAutoIsoSensitivity();
        b->setAutoShutterSpeed();
        b->setExposureCompensation(m_ev);
        break;
    default:
        b->setExposureMode(QCameraExposure::ExposureAuto);
        b->setAutoIsoSensitivity();
        b->setAutoShutterSpeed();
        b->setExposureCompensation(m_ev);
        break;
    }
}

// Largest still size, preferring 16:9 (3552x2000 on the N9, the full width
// of the sensor and the shape of the screen).
void Kamera::aufloesungWaehlen()
{
    if (m_aufloesungGesetzt)
        return;
    const QList<QSize> liste = m_aufnahme->supportedResolutions();
    QSize beste, beste169;
    for (int i = 0; i < liste.size(); ++i) {
        const QSize g = liste.at(i);
        if (g.width() * g.height() > beste.width() * beste.height())
            beste = g;
        const bool breit = qAbs(g.width() * 9 - g.height() * 16) < g.width() / 10;
        if (breit && g.width() * g.height() > beste169.width() * beste169.height())
            beste169 = g;
    }
    QImageEncoderSettings e;
    e.setCodec(QLatin1String("image/jpeg"));
    e.setQuality(QtMultimediaKit::VeryHighQuality);
    if (beste169.isValid())
        e.setResolution(beste169);
    else if (beste.isValid())
        e.setResolution(beste);
    m_aufnahme->setEncodingSettings(e);
    m_aufloesungGesetzt = true;
}

void Kamera::kameraFehler(QCamera::Error e)
{
    qWarning("nachtkamera: Kamerafehler %d: %s", int(e), qPrintable(m_kamera->errorString()));
    setMeldung(QString::fromUtf8("Kamerafehler: ") + m_kamera->errorString());
}

void Kamera::kameraZustand(QCamera::State z)
{
    qWarning("nachtkamera: Zustand %d", int(z));
}

void Kamera::sucherGroesse(const QSizeF &g)
{
    qWarning("nachtkamera: Sucherbild %dx%d, Element %dx%d", int(g.width()), int(g.height()),
             int(m_sucher->size().width()), int(m_sucher->size().height()));
}

void Kamera::kameraStatus(QCamera::Status s)
{
    qWarning("nachtkamera: Status %d", int(s));
    if (s == QCamera::LoadedStatus || s == QCamera::ActiveStatus) {
        aufloesungWaehlen();
        einstellungenAnwenden();
    }
    if (s == QCamera::ActiveStatus && m_meldung == QString::fromUtf8("Kamera startet …"))
        setMeldung(QString());
    else if (s == QCamera::StartingStatus)
        setMeldung(QString::fromUtf8("Kamera startet …"));
    emit zustandChanged();
}

// --- capture ----------------------------------------------------------------

bool Kamera::bereit() const
{
    return m_aktiv && !beschaeftigt() && m_kamera->status() == QCamera::ActiveStatus;
}

void Kamera::bereitGeaendert(bool bereit)
{
    if (bereit && m_warteAufBereit) {
        m_warteAufBereit = false;
        naechstesBild();
    }
    emit zustandChanged();
}

void Kamera::ausloesen()
{
    if (!bereit())
        return;
    m_serieModus = m_modus;
    m_serieName = basisName();
    m_serieDateien.clear();
    m_serieOffen = m_modus == Nacht ? m_bilderProFoto : 1;
    emit zustandChanged();

    // The sport modes fire at once (the train does not wait for the
    // autofocus); the still modes focus first, unless already sharp.
    if ((m_modus == Auto || m_modus == Nacht) && m_fokus != 2) {
        m_warteAufFokus = true;
        setFokus(1);
        m_kamera->searchAndLock(QCamera::LockFocus);
        m_fokusZeit.start(2500);  // in the dark the AF may never report
        if (m_modus == Nacht)
            setMeldung(QString::fromUtf8("Stellt scharf …"));
        return;
    }
    naechstesBild();
}

void Kamera::fokussieren(qreal, qreal)
{
    // camerabin on the N9 only offers plain autofocus of the centre; a tap
    // anywhere starts it.
    if (!m_aktiv || m_serieOffen > 0)
        return;
    setFokus(1);
    m_kamera->unlock();
    m_kamera->searchAndLock(QCamera::LockFocus);
    m_fokusZeit.start(2500);
}

void Kamera::sperreGeaendert(QCamera::LockStatus s, QCamera::LockChangeReason r)
{
    if (s == QCamera::Locked) {
        setFokus(2);
    } else if (s == QCamera::Unlocked && r == QCamera::LockFailed) {
        setFokus(3);
    } else if (s == QCamera::Searching) {
        setFokus(1);
        return;
    } else {
        return;
    }
    m_fokusZeit.stop();
    if (m_warteAufFokus) {
        m_warteAufFokus = false;
        naechstesBild();
    }
}

void Kamera::fokusZeitUm()
{
    if (m_fokus == 1)
        setFokus(3);
    if (m_warteAufFokus) {
        m_warteAufFokus = false;
        naechstesBild();
    }
}

void Kamera::naechstesBild()
{
    if (m_serieOffen <= 0)
        return;
    QString datei;
    if (m_serieModus == Auto || m_serieModus == Sport) {
        datei = fotoOrdner() + QLatin1Char('/') + m_serieName + QLatin1String(".jpg");
    } else {
        datei = arbeitsOrdner() + QLatin1Char('/') + m_serieName
            + QString::fromLatin1("_%1.jpg").arg(m_serieDateien.size() + 1);
    }
    if (m_serieModus == Nacht) {
        setMeldung(QString::fromUtf8("Stillhalten … %1/%2")
                   .arg(m_serieDateien.size() + 1).arg(m_bilderProFoto));
    }
    m_aufnahme->capture(datei);
}

void Kamera::gespeichert(int, const QString &datei)
{
    if (m_serieOffen <= 0)
        return;
    m_serieDateien << datei;
    --m_serieOffen;
    if (m_serieOffen > 0) {
        // next frame of the night series as soon as the camera is ready
        if (m_aufnahme->isReadyForCapture())
            naechstesBild();
        else
            m_warteAufBereit = true;  // bereitGeaendert() continues
        return;
    }
    serieFertig();
}

void Kamera::serieFertig()
{
    m_kamera->unlock();
    setFokus(0);
    if (m_serieModus == Auto || m_serieModus == Sport) {
        m_letztesBild = m_serieDateien.value(0);
        emit letztesBildChanged();
        setMeldung(QString());
        emit zustandChanged();
        return;
    }
    Arbeit a;
    a.modus = m_serieModus;
    a.dateien = m_serieDateien;
    a.ziel = fotoOrdner() + QLatin1Char('/') + m_serieName + QLatin1String(".jpg");
    a.roh = m_originaleBehalten
        ? fotoOrdner() + QLatin1Char('/') + m_serieName + QLatin1String("_roh.jpg")
        : QString();
    m_serieDateien.clear();
    m_arbeitet = true;
    setMeldung(m_serieModus == Nacht ? QString::fromUtf8("Bilder werden übereinandergelegt …")
                                     : QString::fromUtf8("Wird aufgehellt …"));
    emit zustandChanged();
    m_arbeit.setFuture(QtConcurrent::run(verarbeiten, a));
}

void Kamera::verarbeitet()
{
    m_arbeitet = false;
    const QString r = m_arbeit.result();
    if (r.startsWith(QLatin1Char('!'))) {
        setMeldung(r.mid(1));
    } else {
        m_letztesBild = r;
        emit letztesBildChanged();
        setMeldung(QString());
    }
    emit zustandChanged();
}

void Kamera::aufnahmeFehler(int, QCameraImageCapture::Error, const QString &text)
{
    m_warteAufFokus = m_warteAufBereit = false;
    if (m_serieOffen > 0) {
        m_serieOffen = 0;
        for (int i = 0; i < m_serieDateien.size(); ++i)
            QFile::remove(m_serieDateien.at(i));
        m_serieDateien.clear();
    }
    m_kamera->unlock();
    setFokus(0);
    setMeldung(QString::fromUtf8("Aufnahme fehlgeschlagen: ") + text);
    emit zustandChanged();
}

// --- info -------------------------------------------------------------------

void Kamera::belichtungLesen()
{
    qWarning("nachtkamera: (Abfrage) Zustand %d Status %d", int(m_kamera->state()), int(m_kamera->status()));
    QCameraExposure *b = m_kamera->exposure();
    if (!b || m_kamera->status() != QCamera::ActiveStatus)
        return;
    const qreal t = b->shutterSpeed();
    QString text;
    if (t > 0) {
        if (t >= 0.5)
            text = QString::number(t, 'f', 1) + QLatin1String(" s");
        else
            text = QLatin1String("1/") + QString::number(qRound(1.0 / t)) + QLatin1String(" s");
    }
    const int iso = b->isoSensitivity();
    if (iso > 0)
        text += (text.isEmpty() ? QString() : QLatin1String("  ")) + QLatin1String("ISO ")
            + QString::number(iso);
    if (text != m_belichtung) {
        m_belichtung = text;
        emit belichtungChanged();
    }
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
