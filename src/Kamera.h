// The camera as one QML item: viewfinder plus the capture logic of the four
// modes. Built on FCam (the N9's libFCam, declared in fcam/FCamN9.h), which
// gives real manual exposure and gain and the raw sensor data. A worker
// thread (KameraFaden, in Kamera.cpp) owns the sensor; this item only draws
// the viewfinder frames it hands over and keeps the state for QML.
#ifndef KAMERA_H
#define KAMERA_H

#include <QDeclarativeItem>
#include <QImage>
#include <QMutex>

class KameraFaden;

class Kamera : public QDeclarativeItem
{
    Q_OBJECT
    Q_ENUMS(Modus)
    // 0 Auto, 1 Sport, 2 Sport Nacht, 3 Nacht, 4 Tag, 5 HDR (see enum Modus)
    Q_PROPERTY(int modus READ modus WRITE setModus NOTIFY modusChanged)
    // exposure compensation in EV, -2..+2 (Auto, Sport, Nacht)
    Q_PROPERTY(qreal ev READ ev WRITE setEv NOTIFY evChanged)
    // Sport Nacht: exposure time as 1/n s (30, 60, 125)
    Q_PROPERTY(int zeitNenner READ zeitNenner WRITE setZeitNenner NOTIFY zeitNennerChanged)
    // Nacht: frames per picture (3, 5, 8)
    Q_PROPERTY(int bilderProFoto READ bilderProFoto WRITE setBilderProFoto NOTIFY bilderProFotoChanged)
    // keep the raw data of the (first) frame next to the result (..._roh.dng)
    Q_PROPERTY(bool originaleBehalten READ originaleBehalten WRITE setOriginaleBehalten NOTIFY originaleBehaltenChanged)
    // Nacht held by hand: short frames (at most 1/8 s), else up to 1 s each
    Q_PROPERTY(bool ausDerHand READ ausDerHand WRITE setAusDerHand NOTIFY ausDerHandChanged)
    // dark pictures: natural night look (darker, lights keep their colour)
    // or the bright neutral one
    Q_PROPERTY(bool nachtNatuerlich READ nachtNatuerlich WRITE setNachtNatuerlich NOTIFY nachtNatuerlichChanged)
    // fixed exposure time in µs for Tag, Auto and Nacht; 0 = automatic.
    // The gain follows (and EV with it).
    Q_PROPERTY(int zeitManuell READ zeitManuell WRITE setZeitManuell NOTIFY zeitManuellChanged)
    Q_PROPERTY(bool aktiv READ aktiv WRITE setAktiv NOTIFY aktivChanged)

    Q_PROPERTY(bool bereit READ bereit NOTIFY zustandChanged)        // shutter usable
    Q_PROPERTY(bool beschaeftigt READ beschaeftigt NOTIFY zustandChanged)
    Q_PROPERTY(QString meldung READ meldung NOTIFY zustandChanged)  // status line, German
    Q_PROPERTY(QString belichtung READ belichtung NOTIFY belichtungChanged)  // "1/15 s  ×8"
    Q_PROPERTY(QString letztesBild READ letztesBild NOTIFY letztesBildChanged)
    Q_PROPERTY(int fokus READ fokus NOTIFY fokusChanged)  // 0 none, 1 searching, 2 sharp, 3 failed

public:
    enum Modus { Auto = 0, Sport = 1, SportNacht = 2, Nacht = 3, Tag = 4, Hdr = 5 };

    explicit Kamera(QDeclarativeItem *parent = 0);
    ~Kamera();

    int modus() const { return m_modus; }
    void setModus(int m);
    qreal ev() const { return m_ev; }
    void setEv(qreal ev);
    int zeitNenner() const { return m_zeitNenner; }
    void setZeitNenner(int n);
    int bilderProFoto() const { return m_bilderProFoto; }
    void setBilderProFoto(int n);
    bool originaleBehalten() const { return m_originaleBehalten; }
    void setOriginaleBehalten(bool b);
    bool ausDerHand() const { return m_ausDerHand; }
    bool nachtNatuerlich() const { return m_nachtNatuerlich; }
    void setNachtNatuerlich(bool b);
    int zeitManuell() const { return m_zeitManuell; }
    void setZeitManuell(int us);
    void setAusDerHand(bool b);
    bool aktiv() const { return m_aktiv; }
    void setAktiv(bool a);

    bool bereit() const;
    bool beschaeftigt() const { return m_nimmtAuf || m_arbeitet; }
    QString meldung() const { return m_meldung; }
    QString belichtung() const { return m_belichtung; }
    QString letztesBild() const { return m_letztesBild; }
    int fokus() const { return m_fokus; }

    // Directory the pictures go to; the gallery indexes it.
    static QString fotoOrdner();
    // NK_20261218_082613 -- from QDateTime, month counted 1..12 (FCam's
    // Time::toString, which rho-cam used, forgot the +1).
    static QString basisName();

    // Worker thread -> item. The newest viewfinder frame is handed over
    // under a mutex; only one "frame ready" call is queued at a time.
    void sucherbildAbgeben(const QImage &bild);

    void paint(QPainter *maler, const QStyleOptionGraphicsItem *option, QWidget *widget);

public slots:
    void ausloesen();               // shutter
    void fokussieren(qreal x, qreal y);  // tap on the viewfinder, item coordinates

    // called by the worker thread (queued)
    void sucherbildDa();
    void belichtungMeldung(const QString &text);
    void fokusMeldung(int f);
    void statusMeldung(const QString &text);
    void kameraLaeuft();
    void aufnahmeFertig(bool ok);
    void verarbeitet(const QString &ergebnis);
    void fadenFertig();

signals:
    void modusChanged();
    void evChanged();
    void zeitNennerChanged();
    void bilderProFotoChanged();
    void originaleBehaltenChanged();
    void ausDerHandChanged();
    void nachtNatuerlichChanged();
    void zeitManuellChanged();
    void aktivChanged();
    void zustandChanged();
    void belichtungChanged();
    void letztesBildChanged();
    void fokusChanged();

private:
    void einstellungenWeitergeben();
    void fadenStarten();
    void setMeldung(const QString &m);
    void setFokus(int f);
    void speichernEinstellungen();
    QRectF bildRechteck() const;

    KameraFaden *m_faden;
    KameraFaden *m_alterFaden;  // stopping, still releasing the sensor

    int m_modus;
    qreal m_ev;
    int m_zeitNenner;
    int m_bilderProFoto;
    bool m_originaleBehalten;
    bool m_ausDerHand;
    bool m_nachtNatuerlich;
    int m_zeitManuell;
    bool m_aktiv;

    bool m_laeuft;      // viewfinder frames are coming
    bool m_nimmtAuf;    // frames of a picture are being taken
    bool m_arbeitet;    // a picture is being processed / saved

    QMutex m_bildSperre;
    QImage m_neuesBild;     // set by the worker, under m_bildSperre
    bool m_bildUnterwegs;   // a sucherbildDa() call is queued
    QImage m_bild;          // what paint() draws

    QString m_meldung;
    QString m_belichtung;
    QString m_letztesBild;
    int m_fokus;
};

#endif
