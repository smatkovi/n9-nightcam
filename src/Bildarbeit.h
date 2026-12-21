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
// natuerlich: white balance only part of the way from daylight to grey
// and one black/white point for all channels (keeps warm lights and the
// blue hour).
QImage entwickeln(Ebenen &e, int rFarbe, int rLuma, double ziel, double saettigung,
                  bool natuerlich = false);

// entwickeln() with the app's settings: nacht = the Nacht mode (stack, only
// colour smoothed), else a single dark frame (Auto, Sport Nacht); ev the
// exposure compensation; natuerlich the darker night look with its colours
// (else the bright, neutral one).
QImage entwickelnFuer(Ebenen &e, bool nacht, double ev, bool natuerlich);

// The JPEG with a small Exif block (camera, time, exposure, ISO, and the
// mode in ImageDescription) so the gallery and later tools see how it was
// taken.
struct Aufnahmeinfo {
    QString beschreibung;       // "Nacht, 5 Bilder" ...
    int belichtungUs;           // per frame, 0 = unknown
    int iso;                    // 0 = unknown
    Aufnahmeinfo() : belichtungUs(0), iso(0) {}
};
bool jpegSpeichern(const QImage &bild, const QString &pfad, int qualitaet, const Aufnahmeinfo &info);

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

// "HDR": a bracketed series blended by exposure fusion (Mertens et al.):
// from every frame the parts it exposes well, mixed band by band on Laplace
// pyramids so no seams show. Frames come as RGB24 rows (FCam's demosaic);
// the first one is the reference the others are aligned to (shift only).
// Keeps brightness, half-size colour and weights of each frame (~5 bytes
// per pixel), the fusion needs ~8 more bytes per pixel while it runs.
class Belichtungsfusion {
public:
    Belichtungsfusion() : m_w(0), m_h(0) {}
    // false: size differs from the first frame, or out of memory
    bool hinzufuegen(const unsigned char *rgb, int breite, int hoehe, int zeilenBytes);
    int bilder() const { return int(m_y.size()); }
    // The fused picture, colour scaled by saettigung; empties the object.
    // Null when nothing was added or memory ran out.
    QImage ergebnis(double saettigung);
private:
    int m_w, m_h;
    std::vector<std::vector<unsigned char> > m_y, m_cb, m_cr;
    std::vector<std::vector<unsigned short> > m_gew;
    QImage m_referenz;                  // alignment: equalised half-size brightness
    std::vector<unsigned char> m_refLut;
};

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
