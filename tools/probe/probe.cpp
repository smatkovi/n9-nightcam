// PC preview of the QML with a stand-in Kamera (no camera on the PC).
//   tools/probe.sh BACKGROUND.png OUT.png [modus] [beschaeftigt]
#include <QApplication>
#include <QDeclarativeEngine>
#include <QDeclarativeItem>
#include <QDeclarativeView>
#include <QPainter>
#include <QTimer>
#include <qdeclarative.h>

static QImage hintergrund;
static int startModus = 0;
static bool startBusy = false;

class Kamera : public QDeclarativeItem {
    Q_OBJECT
    Q_PROPERTY(int modus READ modus WRITE setModus NOTIFY changed)
    Q_PROPERTY(qreal ev READ ev WRITE setEv NOTIFY changed)
    Q_PROPERTY(int zeitNenner READ zeitNenner WRITE setZeitNenner NOTIFY changed)
    Q_PROPERTY(int bilderProFoto READ bilderProFoto WRITE setBilderProFoto NOTIFY changed)
    Q_PROPERTY(bool originaleBehalten READ originaleBehalten WRITE setOriginaleBehalten NOTIFY changed)
    Q_PROPERTY(bool ausDerHand READ ausDerHand WRITE setAusDerHand NOTIFY changed)
    Q_PROPERTY(bool nachtNatuerlich READ nachtNatuerlich WRITE setNachtNatuerlich NOTIFY changed)
    Q_PROPERTY(int zeitManuell READ zeitManuell WRITE setZeitManuell NOTIFY changed)
    Q_PROPERTY(bool aktiv READ aktiv WRITE setAktiv NOTIFY changed)
    Q_PROPERTY(bool bereit READ bereit NOTIFY changed)
    Q_PROPERTY(bool beschaeftigt READ beschaeftigt NOTIFY changed)
    Q_PROPERTY(QString meldung READ meldung NOTIFY changed)
    Q_PROPERTY(QString belichtung READ belichtung NOTIFY changed)
    Q_PROPERTY(QString letztesBild READ letztesBild NOTIFY changed)
    Q_PROPERTY(int fokus READ fokus NOTIFY changed)
public:
    Kamera(QDeclarativeItem *p = 0) : QDeclarativeItem(p), m(startModus), e(0.5), z(60), b(5), o(true), a(false), hd(true), nn(qgetenv("HELL").isEmpty()), zm(qgetenv("ZEIT").toInt())
    { setFlag(ItemHasNoContents, false); }
    int modus() const { return m; } void setModus(int v) { m = v; emit changed(); }
    qreal ev() const { return e; } void setEv(qreal v) { e = v; emit changed(); }
    int zeitNenner() const { return z; } void setZeitNenner(int v) { z = v; emit changed(); }
    int bilderProFoto() const { return b; } void setBilderProFoto(int v) { b = v; emit changed(); }
    bool originaleBehalten() const { return o; } void setOriginaleBehalten(bool v) { o = v; emit changed(); }
    bool ausDerHand() const { return hd; } void setAusDerHand(bool v) { hd = v; emit changed(); }
    bool nachtNatuerlich() const { return nn; } void setNachtNatuerlich(bool v) { nn = v; emit changed(); }
    int zeitManuell() const { return zm; } void setZeitManuell(int v) { zm = v; emit changed(); }
    bool aktiv() const { return a; } void setAktiv(bool v) { a = v; emit changed(); }
    bool bereit() const { return !startBusy; }
    bool beschaeftigt() const { return startBusy; }
    QString meldung() const { return startBusy ? QString::fromUtf8("Stillhalten … 3/5") : QString(); }
    QString belichtung() const { return QString::fromUtf8("1/60 s  ISO 800"); }
    QString letztesBild() const { return QString::fromLatin1(qgetenv("LETZTES")); }
    int fokus() const { return 2; }
    void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *)
    { p->drawImage(boundingRect(), hintergrund); }
public slots:
    void ausloesen() {}
    void fokussieren(qreal, qreal) {}
signals:
    void changed();
private:
    int m; qreal e; int z, b; bool o, a, hd, nn; int zm;
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    hintergrund = QImage(argv[1]);
    if (argc > 3) startModus = atoi(argv[3]);
    if (argc > 4) startBusy = atoi(argv[4]);
    qmlRegisterType<Kamera>("Nachtkamera", 1, 0, "Kamera");
    QDeclarativeView v;
    v.engine()->addImportPath(QString::fromLatin1(qgetenv("KOMP_IMPORTS")));
    v.setResizeMode(QDeclarativeView::SizeRootObjectToView);
    v.setSource(QUrl::fromLocalFile(QString::fromLatin1(qgetenv("QMLDIR")) + "/main.qml"));
    v.resize(854, 480);
    v.show();
    const QString aus = argv[2];
    QTimer::singleShot(1500, &app, SLOT(quit()));
    app.exec();
    QPixmap::grabWidget(&v).save(aus);
    return 0;
}
#include "probe.moc"
