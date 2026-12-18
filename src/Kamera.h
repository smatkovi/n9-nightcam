// The camera as one QML item: viewfinder plus the capture logic of the four
// modes. Built on QtMultimediaKit (QCamera, GStreamer camerabin underneath)
// like Nokia's own QML Camera element, because that is the camera API every
// N9 has; FCam (what rho-cam used) is not in the SDK sysroot.
#ifndef KAMERA_H
#define KAMERA_H

#include <QDeclarativeItem>
#include <QFutureWatcher>
#include <QStringList>
#include <QTimer>

#include <qmobilityglobal.h>
#include <qcamera.h>
#include <qcameraimagecapture.h>
#include <qgraphicsvideoitem.h>
// Harmattan's QtMultimediaKit is built without the QtMobility namespace, so
// QCamera & co. are global here (and signal signatures read "QCamera::...").

class Kamera : public QDeclarativeItem
{
    Q_OBJECT
    Q_ENUMS(Modus)
    // 0 Auto, 1 Sport, 2 Sport Nacht, 3 Nacht (see enum Modus)
    Q_PROPERTY(int modus READ modus WRITE setModus NOTIFY modusChanged)
    // exposure compensation in EV, -2..+2 (Auto, Sport, Nacht)
    Q_PROPERTY(qreal ev READ ev WRITE setEv NOTIFY evChanged)
    // Sport Nacht: exposure time as 1/n s (30, 60, 125)
    Q_PROPERTY(int zeitNenner READ zeitNenner WRITE setZeitNenner NOTIFY zeitNennerChanged)
    // Nacht: frames per picture (3, 5, 8)
    Q_PROPERTY(int bilderProFoto READ bilderProFoto WRITE setBilderProFoto NOTIFY bilderProFotoChanged)
    // keep the unprocessed frame next to the result (as ..._roh.jpg)
    Q_PROPERTY(bool originaleBehalten READ originaleBehalten WRITE setOriginaleBehalten NOTIFY originaleBehaltenChanged)
    Q_PROPERTY(bool aktiv READ aktiv WRITE setAktiv NOTIFY aktivChanged)

    Q_PROPERTY(bool bereit READ bereit NOTIFY zustandChanged)        // shutter usable
    Q_PROPERTY(bool beschaeftigt READ beschaeftigt NOTIFY zustandChanged)
    Q_PROPERTY(QString meldung READ meldung NOTIFY zustandChanged)  // status line, German
    Q_PROPERTY(QString belichtung READ belichtung NOTIFY belichtungChanged)  // "1/60 s  ISO 800"
    Q_PROPERTY(QString letztesBild READ letztesBild NOTIFY letztesBildChanged)
    Q_PROPERTY(int fokus READ fokus NOTIFY fokusChanged)  // 0 none, 1 searching, 2 sharp, 3 failed

public:
    enum Modus { Auto = 0, Sport = 1, SportNacht = 2, Nacht = 3 };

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
    bool aktiv() const { return m_aktiv; }
    void setAktiv(bool a);

    bool bereit() const;
    bool beschaeftigt() const { return m_serieOffen > 0 || m_arbeitet; }
    QString meldung() const { return m_meldung; }
    QString belichtung() const { return m_belichtung; }
    QString letztesBild() const { return m_letztesBild; }
    int fokus() const { return m_fokus; }

    // Directory the pictures go to; the gallery indexes it.
    static QString fotoOrdner();
    // NK_20261218_082613 -- from QDateTime, month counted 1..12 (FCam's
    // Time::toString, which rho-cam used, forgot the +1).
    static QString basisName();

public slots:
    void ausloesen();               // shutter
    void fokussieren(qreal x, qreal y);  // tap on the viewfinder, item coordinates

signals:
    void modusChanged();
    void evChanged();
    void zeitNennerChanged();
    void bilderProFotoChanged();
    void originaleBehaltenChanged();
    void aktivChanged();
    void zustandChanged();
    void belichtungChanged();
    void letztesBildChanged();
    void fokusChanged();

protected:
    void geometryChanged(const QRectF &neu, const QRectF &alt);

private slots:
    void kameraFehler(QCamera::Error e);
    void kameraZustand(QCamera::State z);
    void sucherGroesse(const QSizeF &g);
    void kameraStatus(QCamera::Status s);
    void bereitGeaendert(bool);
    void gespeichert(int id, const QString &datei);
    void aufnahmeFehler(int id, QCameraImageCapture::Error fehler, const QString &text);
    void sperreGeaendert(QCamera::LockStatus s, QCamera::LockChangeReason r);
    void fokusZeitUm();
    void belichtungLesen();
    void verarbeitet();

private:
    void einstellungenAnwenden();
    void aufloesungWaehlen();
    void naechstesBild();
    void serieFertig();
    void setMeldung(const QString &m);
    void setFokus(int f);
    void speichernEinstellungen();

    QCamera *m_kamera;
    QCameraImageCapture *m_aufnahme;
    QGraphicsVideoItem *m_sucher;

    int m_modus;
    qreal m_ev;
    int m_zeitNenner;
    int m_bilderProFoto;
    bool m_originaleBehalten;
    bool m_aktiv;
    bool m_aufloesungGesetzt;

    // the running capture: frames still to take, files taken so far
    int m_serieOffen;
    int m_serieModus;
    bool m_warteAufFokus;
    bool m_warteAufBereit;
    QString m_serieName;
    QStringList m_serieDateien;

    bool m_arbeitet;
    QFutureWatcher<QString> m_arbeit;

    QString m_meldung;
    QString m_belichtung;
    QString m_letztesBild;
    int m_fokus;
    QTimer m_fokusZeit;
    QTimer m_belichtungsTakt;
};

#endif
