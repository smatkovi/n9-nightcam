// Image processing for the night modes. Plain loops over QImage scanlines,
// C++98 (the Harmattan toolchain is GCC 4.4), no Qt GUI beyond QImage, so the
// same file builds on the PC for tests (tools/test-bildarbeit.sh).
#ifndef BILDARBEIT_H
#define BILDARBEIT_H

#include <QImage>
#include <QString>
#include <QStringList>
#include <vector>

namespace Bildarbeit {

// Float colour planes: averaging and stretching dark pictures needs more
// than 8 bits, or the colour falls apart into blotches after a 10x gain.
struct Ebenen {
    int w, h;
    std::vector<float> r, g, b;
    Ebenen() : w(0), h(0) {}
    void anlegen(int breite, int hoehe)
    {
        w = breite;
        h = hoehe;
        r.assign(w * h, 0.f);
        g.assign(w * h, 0.f);
        b.assign(w * h, 0.f);
    }
    bool leer() const { return w == 0 || h == 0; }
};

// Bayer order of the raw data, as FCam::BayerPattern.
enum Muster { RGGB = 0, BGGR, GRBG, GBRG };

// Raw sensor data (16 bit per pixel, black level already removed, as the
// N9's ISP delivers it) to half-size linear planes: every 2x2 Bayer quad
// becomes one pixel, the two greens averaged. No demosaicing needed, and
// the binning alone halves the noise.
void rohHalbieren(const unsigned short *roh, int breite, int hoehe, int zeilenBytes,
                  int muster, Ebenen &aus);

// Linear planes (any scale) to the finished picture: brightness scaled so
// the bright end sits near the top, colour noise smoothed (radius rFarbe,
// brightness radius rLuma, 0 = keep detail), then levels and gamma as in
// aufhellen() / stapeln().
QImage entwickeln(Ebenen &e, int rFarbe, int rLuma, double ziel, double saettigung);

// White balance of the development (grey world on the mid tones): gains
// for red and blue relative to green.
void grauwelt(const Ebenen &e, float *kr, float *kb);

// The linear planes as they go into entwickeln() -- sensor scale, white at
// weiss -- as a LinearRaw DNG (16 bit RGB, the grey-world white balance as
// AsShotNeutral, the sensor's colour matrices), for later development, e.g.
// by Fotoschliff. bilder: frames averaged, for the description.
bool linearDng(const Ebenen &e, float weiss, int bilder, const QString &pfad);

// Night stacking on linear planes. The first frame is the reference; later
// frames are aligned to it (shift only) and summed, frames that do not
// match are skipped.
class Stapler {
public:
    Stapler() : m_bilder(0) {}
    bool hinzufuegen(const Ebenen &bild);
    int bilder() const { return m_bilder; }
    // Average of all frames that were added; empties the stapler.
    void ergebnis(Ebenen &aus);
private:
    QImage m_referenz;
    Ebenen m_summe;
    std::vector<unsigned char> m_anzahl;
    int m_bilder;
};

// 8-bit grey picture of linear planes, brightened so the bright end is near
// white: what the alignment compares.
QImage helligkeitsBild(const Ebenen &e);

struct Ergebnis {
    bool ok;
    QString fehler;     // human readable, German (shown in the app)
    int bilderGenutzt;  // stacking: frames that made it into the result
};

// "Sport Nacht": one short, dark, noisy frame. Halves the size by 2x2
// averaging (that alone halves the noise), smooths the colour noise, then
// stretches brightness and contrast so the scene becomes visible.
QImage aufhellen(const QImage &bild);

// "Nacht": several frames of a still scene. Aligns each frame to the first
// (shift only), averages them, then brightens like aufhellen() but keeps the
// full resolution because averaging already removed most of the noise.
QImage stapeln(const QStringList &dateien, Ergebnis *ergebnis);

// Shift (dx, dy) in pixels that moves bild onto referenz, found on a small
// brightness pyramid. Returns false when no convincing match was found.
bool verschiebungFinden(const QImage &referenz, const QImage &bild, int *dx, int *dy);

}

#endif
