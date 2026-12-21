#include "Bildarbeit.h"
#include "kern/nk_kerne.h"

#include <QBuffer>
#include <QDateTime>
#include <QFile>
#include <QImageReader>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>

namespace Bildarbeit {

namespace {

inline int klemmen(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

// Brightness (0..255) of an RGB32 image, averaged over faktor x faktor
// blocks. Small images like this are all the alignment needs.
struct Luma {
    int w, h;
    std::vector<unsigned char> p;
    unsigned char at(int x, int y) const { return p[y * w + x]; }
};

Luma lumaVerkleinert(const QImage &bild, int faktor)
{
    Luma l;
    l.w = bild.width() / faktor;
    l.h = bild.height() / faktor;
    l.p.assign(l.w * l.h, 0);
    std::vector<int> zeile(l.w);
    const int n = faktor * faktor;
    for (int by = 0; by < l.h; ++by) {
        for (int i = 0; i < l.w; ++i)
            zeile[i] = 0;
        for (int yy = 0; yy < faktor; ++yy) {
            const QRgb *s = reinterpret_cast<const QRgb *>(bild.constScanLine(by * faktor + yy));
            for (int bx = 0; bx < l.w; ++bx) {
                int summe = 0;
                const QRgb *q = s + bx * faktor;
                for (int xx = 0; xx < faktor; ++xx) {
                    const QRgb c = q[xx];
                    summe += (77 * qRed(c) + 150 * qGreen(c) + 29 * qBlue(c)) >> 8;
                }
                zeile[bx] += summe;
            }
        }
        for (int bx = 0; bx < l.w; ++bx)
            l.p[by * l.w + bx] = (unsigned char) (zeile[bx] / n);
    }
    return l;
}

// Mean absolute difference between ref(x, y) and bild(x + dx, y + dy) over
// the inner part of the overlap, sampled every schritt pixels. Returns a huge
// value when the overlap is too small to mean anything.
double abweichung(const Luma &ref, const Luma &bild, int dx, int dy, int rand, int schritt)
{
    const int x0 = qMax(rand, rand - dx), x1 = qMin(ref.w - rand, ref.w - rand - dx);
    const int y0 = qMax(rand, rand - dy), y1 = qMin(ref.h - rand, ref.h - rand - dy);
    if (x1 - x0 < ref.w / 3 || y1 - y0 < ref.h / 3)
        return 1e18;
    long long summe = 0;
    long long anzahl = 0;
    for (int y = y0; y < y1; y += schritt) {
        const unsigned char *a = &ref.p[y * ref.w];
        const unsigned char *b = &bild.p[(y + dy) * bild.w + dx];
        for (int x = x0; x < x1; x += schritt) {
            summe += std::abs(int(a[x]) - int(b[x]));
            ++anzahl;
        }
    }
    return anzahl ? double(summe) / anzahl : 1e18;
}

void besteVerschiebung(const Luma &ref, const Luma &bild, int mx, int my, int radius,
                       int rand, int schritt, int *bx, int *by, double *bester)
{
    *bester = 1e18;
    *bx = mx;
    *by = my;
    for (int dy = my - radius; dy <= my + radius; ++dy)
        for (int dx = mx - radius; dx <= mx + radius; ++dx) {
            const double a = abweichung(ref, bild, dx, dy, rand, schritt);
            if (a < *bester) {
                *bester = a;
                *bx = dx;
                *by = dy;
            }
        }
}

QImage laden(const QString &datei)
{
    QImageReader leser(datei);
    QImage bild = leser.read();
    if (bild.isNull())
        return bild;
    if (bild.format() != QImage::Format_RGB32)
        bild = bild.convertToFormat(QImage::Format_RGB32);
    return bild;
}

}  // namespace

namespace {

// Two passes of a box blur ~ a gaussian, in place (NEON kernel).
void kastenWeichF(std::vector<float> &e, int w, int h, int r)
{
    if (r <= 0)
        return;
    std::vector<float> t(e.size()), zeile(w + 2 * r + 1), summe(w);
    nk_kasten_weich(&e[0], w, h, r, &t[0], &zeile[0], &summe[0]);
}

inline float lumaVon(float r, float g, float b)
{
    return 0.299f * r + 0.587f * g + 0.114f * b;
}

// Blur the colour (difference to brightness) with radius rFarbe and the
// brightness itself with rLuma; rLuma 0 keeps the detail.
void glaetten(Ebenen &e, int rFarbe, int rLuma)
{
    // Only the two colour-difference planes are extra; brightness is
    // recomputed from r/g/b on the fly (a full 8 MP picture is 28 MB per
    // float plane, the N9 has no memory to spare).
    const int n = e.w * e.h;
    if (n == 0)
        return;
    const int r = qMax(rFarbe, rLuma);
    std::vector<float> u(n), v(n), t(n), zeile(e.w + 2 * qMax(r, 0) + 1), summe(e.w);
    std::vector<float> yw(rLuma > 0 ? n : 1);
    nk_glaetten(&e.r[0], &e.g[0], &e.b[0], e.w, e.h, rFarbe, rLuma, &u[0], &v[0], &yw[0],
                &t[0], &zeile[0], &summe[0]);
}

// Per channel black point 0.3 % and white point 99.7 % (takes out the blue
// cast of twilight too; gemeinsam: one white range for all channels, which
// keeps it), then a gamma that brings the mean to ziel (0..1), then colour scaled
// by saettigung. Values in are 0..255 floats.
QImage tonwerteEbenen(const Ebenen &e, double ziel, double saettigung, bool gemeinsam = false)
{
    const int BINS = 2048;
    const int n = e.w * e.h;
    const std::vector<float> *k[3] = { &e.r, &e.g, &e.b };
    float schwarz[3], weiss[3];
    for (int c = 0; c < 3; ++c) {
        std::vector<int> hist(BINS, 0);
        const std::vector<float> &p = *k[c];
        int gezaehlt = 0;
        for (int i = 0; i < n; i += 3) {
            ++hist[klemmen(int(p[i] * (BINS / 256.f)), 0, BINS - 1)];
            ++gezaehlt;
        }
        int lauf = 0, lo = 0, hi = BINS - 1;
        bool loGefunden = false;
        for (int i = 0; i < BINS; ++i) {
            lauf += hist[i];
            if (!loGefunden && lauf > gezaehlt * 0.003) {
                lo = i;
                loGefunden = true;
            }
            if (lauf >= gezaehlt * 0.997) {
                hi = i;
                break;
            }
        }
        schwarz[c] = lo * (256.f / BINS);
        weiss[c] = (hi + 1) * (256.f / BINS);
        if (weiss[c] - schwarz[c] < 2.f)
            weiss[c] = schwarz[c] + 2.f;
    }
    if (gemeinsam) {
        // the black points stay per channel: they are offsets (flare, the
        // noise floor), not the colour of the light
        const float w = qMax(weiss[0] - schwarz[0], qMax(weiss[1] - schwarz[1], weiss[2] - schwarz[2]));
        for (int c = 0; c < 3; ++c)
            weiss[c] = schwarz[c] + w;
    }
    // Mean of the stretched picture decides the gamma.
    double summe = 0;
    int zahl = 0;
    for (int i = 0; i < n; i += 7) {
        for (int c = 0; c < 3; ++c) {
            float t = ((*k[c])[i] - schwarz[c]) / (weiss[c] - schwarz[c]);
            summe += t < 0 ? 0 : (t > 1 ? 1 : t);
        }
        zahl += 3;
    }
    const double mittel = zahl ? summe / zahl : 0.5;
    double gamma = 1.0;
    if (mittel > 0.001 && mittel < 0.999)
        gamma = std::log(ziel) / std::log(mittel);
    gamma = gamma < 0.3 ? 0.3 : (gamma > 2.0 ? 2.0 : gamma);
    // gamma through a table over the stretched 0..1 range
    const int T = 4096;
    std::vector<float> kurve(T + 1);
    for (int i = 0; i <= T; ++i)
        kurve[i] = float(255.0 * std::pow(double(i) / T, gamma));

    QImage aus(e.w, e.h, QImage::Format_RGB32);
    std::vector<qint32> idx(3 * e.w);
    std::vector<float> wert(3 * e.w);
    for (int y = 0; y < e.h; ++y) {
        const int i = y * e.w;
        nk_tonwerte_zeile(&e.r[i], &e.g[i], &e.b[i], e.w, schwarz, weiss, &kurve[0], T,
                          float(saettigung), reinterpret_cast<uint32_t *>(aus.scanLine(y)),
                          reinterpret_cast<int32_t *>(&idx[0]), &wert[0]);
    }
    return aus;
}

// Average f x f blocks into float planes.
void verkleinern(const QImage &bild, int f, Ebenen &e)
{
    e.anlegen(bild.width() / f, bild.height() / f);
    const float n = float(f * f);
    for (int y = 0; y < e.h * f; ++y) {
        const QRgb *s = reinterpret_cast<const QRgb *>(bild.constScanLine(y));
        const int o = (y / f) * e.w;
        for (int x = 0; x < e.w * f; ++x) {
            const QRgb c = s[x];
            const int i = o + x / f;
            e.r[i] += qRed(c) / n;
            e.g[i] += qGreen(c) / n;
            e.b[i] += qBlue(c) / n;
        }
    }
}

// Brightness below which 99.7 % of the picture lies, 0..255.
int hellPunkt(const QImage &bild)
{
    std::vector<int> hist(256, 0);
    int n = 0;
    for (int y = 0; y < bild.height(); y += 4) {
        const QRgb *s = reinterpret_cast<const QRgb *>(bild.constScanLine(y));
        for (int x = 0; x < bild.width(); x += 4) {
            ++hist[(77 * qRed(s[x]) + 150 * qGreen(s[x]) + 29 * qBlue(s[x])) >> 8];
            ++n;
        }
    }
    int lauf = 0;
    for (int i = 0; i < 256; ++i) {
        lauf += hist[i];
        if (lauf >= n * 0.997)
            return i;
    }
    return 255;
}

}  // namespace

QImage aufhellen(const QImage &eingang)
{
    const QImage bild = eingang.format() == QImage::Format_RGB32
        ? eingang : eingang.convertToFormat(QImage::Format_RGB32);
    // The darker the frame, the more pixels get averaged into one: a nearly
    // black frame (like 1/15 s at dawn) needs 4x4, a dim one 2x2. The result
    // is always shown at half the camera size.
    const int hell = hellPunkt(bild);
    const int f = hell < 40 ? 4 : (hell < 90 ? 3 : 2);
    Ebenen e;
    verkleinern(bild, f, e);
    glaetten(e, 20 / f + 2, f >= 4 ? 1 : 0);
    QImage aus = tonwerteEbenen(e, 0.40, 0.6);
    const QSize ziel(bild.width() / 2, bild.height() / 2);
    if (aus.size() != ziel)
        aus = aus.scaled(ziel, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    return aus;
}

namespace {

// Brightness of a picture at 1/16, 1/4, 1/2 and full size.
struct Pyramide {
    Luma l16, l4, l2, l1;
    explicit Pyramide(const QImage &bild)
        : l16(lumaVerkleinert(bild, 16)), l4(lumaVerkleinert(bild, 4)),
          l2(lumaVerkleinert(bild, 2)), l1(lumaVerkleinert(bild, 1)) {}
};

bool verschiebung(const Pyramide &ref, const Pyramide &bild, int *dx, int *dy)
{
    // Coarse search on 1/16 size (+-12 there = +-192 px), then refine on
    // 1/4, 1/2 and full size around the previous answer.
    int x = 0, y = 0;
    double grob, fein;
    besteVerschiebung(ref.l16, bild.l16, 0, 0, 12, 2, 1, &x, &y, &grob);
    const double ohne = abweichung(ref.l16, bild.l16, 0, 0, 2, 1);
    besteVerschiebung(ref.l4, bild.l4, 4 * x, 4 * y, 4, 16, 2, &x, &y, &fein);
    besteVerschiebung(ref.l2, bild.l2, 2 * x, 2 * y, 2, 32, 3, &x, &y, &fein);
    besteVerschiebung(ref.l1, bild.l1, 2 * x, 2 * y, 2, 64, 5, &x, &y, &fein);
    *dx = x;
    *dy = y;
    // A match no better than "not moved at all" on a frame that clearly
    // differs means the scene changed (someone walked through): skip it.
    if (grob > 1e17)
        return false;
    if (grob > 12.0 && grob > 0.9 * ohne)
        return false;
    return true;
}

}  // namespace

bool verschiebungFinden(const QImage &referenz, const QImage &bild, int *dx, int *dy)
{
    if (referenz.size() != bild.size())
        return false;
    return verschiebung(Pyramide(referenz), Pyramide(bild), dx, dy);
}

QImage stapeln(const QStringList &dateien, Ergebnis *ergebnis)
{
    Ergebnis dummy;
    Ergebnis *e = ergebnis ? ergebnis : &dummy;
    e->ok = false;
    e->bilderGenutzt = 0;
    if (dateien.isEmpty()) {
        e->fehler = QString::fromUtf8("Keine Bilder aufgenommen.");
        return QImage();
    }
    int w = 0, h = 0;
    std::vector<unsigned short> sr, sg, sb;
    std::vector<unsigned char> anzahl;
    {
        const QImage referenz = laden(dateien.first());
        if (referenz.isNull()) {
            e->fehler = QString::fromUtf8("Erstes Bild lässt sich nicht lesen.");
            return QImage();
        }
        w = referenz.width();
        h = referenz.height();
        // 16 bit sums: up to 257 frames of 255 fit, we take a handful.
        sr.assign(w * h, 0);
        sg.assign(w * h, 0);
        sb.assign(w * h, 0);
        anzahl.assign(w * h, 0);
        const Pyramide refPyramide(referenz);
        for (int i = 0; i < dateien.size(); ++i) {
            const QImage bild = i == 0 ? referenz : laden(dateien.at(i));
            if (bild.isNull() || bild.size() != referenz.size())
                continue;
            int dx = 0, dy = 0;
            if (i > 0 && !verschiebung(refPyramide, Pyramide(bild), &dx, &dy))
                continue;
            for (int y = 0; y < h; ++y) {
                const int qy = y + dy;
                if (qy < 0 || qy >= h)
                    continue;
                const QRgb *s = reinterpret_cast<const QRgb *>(bild.constScanLine(qy));
                const int x0 = qMax(0, -dx), x1 = qMin(w, w - dx);
                const int o = y * w;
                for (int x = x0; x < x1; ++x) {
                    const QRgb c = s[x + dx];
                    sr[o + x] += qRed(c);
                    sg[o + x] += qGreen(c);
                    sb[o + x] += qBlue(c);
                    ++anzahl[o + x];
                }
            }
            ++e->bilderGenutzt;
        }
    }

    Ebenen ebenen;
    ebenen.anlegen(w, h);
    for (int i = 0; i < w * h; ++i) {
        const float n = anzahl[i] ? float(anzahl[i]) : 1.f;
        ebenen.r[i] = sr[i] / n;
        ebenen.g[i] = sg[i] / n;
        ebenen.b[i] = sb[i] / n;
    }
    std::vector<unsigned short>().swap(sr);
    std::vector<unsigned short>().swap(sg);
    std::vector<unsigned short>().swap(sb);
    std::vector<unsigned char>().swap(anzahl);
    glaetten(ebenen, 6, 0);
    QImage aus = tonwerteEbenen(ebenen, 0.36, 0.85);
    e->ok = true;
    return aus;
}


// --- raw ----------------------------------------------------------------------

namespace {
int hotpixelEntfernen(std::vector<float> &p, int w, int h);
}

void rohHalbieren(const unsigned short *roh, int breite, int hoehe, int zeilenBytes,
                  int muster, Ebenen &aus)
{
    aus.anlegen(breite / 2, hoehe / 2);
    // position of red and blue inside the 2x2 quad, greens are the other two
    int rx = 0, ry = 0;
    switch (muster) {
    case BGGR: rx = 1; ry = 1; break;
    case GRBG: rx = 1; ry = 0; break;
    case GBRG: rx = 0; ry = 1; break;
    default: break;
    }
    if (aus.leer())
        return;
    nk_roh_halbieren(roh, breite, hoehe, zeilenBytes, rx, ry, &aus.r[0], &aus.g[0], &aus.b[0]);
    hotpixelEntfernen(aus.r, aus.w, aus.h);
    hotpixelEntfernen(aus.g, aus.w, aus.h);
    hotpixelEntfernen(aus.b, aus.w, aus.h);
}

namespace {

// Hot pixels: a value far above all eight neighbours of the same colour
// plane is a sensor defect (or a cosmic ray), not detail; after aligning the
// frames of a night stack they would turn into short coloured streaks.
int hotpixelEntfernen(std::vector<float> &p, int w, int h)
{
    if (w < 3 || h < 3)
        return 0;
    std::vector<float> zeile0(w), zeile1(w);
    return nk_hotpixel(&p[0], w, h, &zeile0[0], &zeile1[0]);
}

// Brightness below which 99.7 % of the planes lie (sampled).
float hellPunktEbenen(const Ebenen &e)
{
    std::vector<float> werte;
    werte.reserve(e.w * e.h / 49 + 1);
    for (int i = 0; i < e.w * e.h; i += 49)
        werte.push_back(lumaVon(e.r[i], e.g[i], e.b[i]));
    if (werte.empty())
        return 1.f;
    const size_t k = size_t(werte.size() * 0.997);
    std::nth_element(werte.begin(), werte.begin() + (k < werte.size() ? k : werte.size() - 1),
                     werte.end());
    const float v = werte[k < werte.size() ? k : werte.size() - 1];
    return v > 0.01f ? v : 0.01f;
}

void skalieren(Ebenen &e, float f)
{
    if (e.leer())
        return;
    const int n = e.w * e.h;
    nk_mal_klemmen(&e.r[0], n, f, 3.0e38f);
    nk_mal_klemmen(&e.g[0], n, f, 3.0e38f);
    nk_mal_klemmen(&e.b[0], n, f, 3.0e38f);
}

}  // namespace

// Daylight white balance of the N9's raw channels (grey world of a midday
// picture, 2026-12-20, red raised a little towards FCam's D65 matrix) and how
// much of the remaining cast the natural night look takes out.
const float TAG_KR = 1.45f, TAG_KB = 1.42f;
const float NATUR_ANTEIL = 0.35f;
// Camera RGB (white balanced) -> sRGB at half strength: the mean of the
// matrices for light A and D65 derived from FCam's DNG colour matrices,
// halfway mixed with the identity (the full matrix doubles the colour
// noise). Rows sum to 1, so white stays white.
const float NACHT_MATRIX[9] = {
    1.3703f, -0.1615f, -0.2088f, -0.1433f, 1.2310f, -0.0878f, -0.0393f, -0.4140f, 1.4533f };

QImage helligkeitsBild(const Ebenen &e)
{
    const float f = 220.f / hellPunktEbenen(e);
    QImage aus(e.w, e.h, QImage::Format_RGB32);
    for (int y = 0; y < e.h; ++y) {
        const int i = y * e.w;
        nk_helligkeit_zeile(&e.r[i], &e.g[i], &e.b[i], e.w, f,
                            reinterpret_cast<uint32_t *>(aus.scanLine(y)));
    }
    return aus;
}

void grauwelt(const Ebenen &e, float *kr, float *kb)
{
    // the thresholds are meant for planes with the bright end at ~240
    const float f = 240.f / hellPunktEbenen(e);
    const float unten = 2.f / f, oben = 230.f / f;
    double s[3] = { 0, 0, 0 };
    for (int i = 0; i < e.w * e.h; i += 5) {
        const float r = e.r[i], g = e.g[i], b = e.b[i];
        if (r < unten || g < unten || b < unten || r > oben || g > oben || b > oben)
            continue;
        s[0] += r;
        s[1] += g;
        s[2] += b;
    }
    *kr = 1.f;
    *kb = 1.f;
    if (s[0] > 0 && s[1] > 0 && s[2] > 0) {
        const float r = float(s[1] / s[0]), b = float(s[1] / s[2]);
        *kr = r < 0.5f ? 0.5f : (r > 2.5f ? 2.5f : r);
        *kb = b < 0.5f ? 0.5f : (b > 2.5f ? 2.5f : b);
    }
}

QImage entwickeln(Ebenen &e, int rFarbe, int rLuma, double ziel, double saettigung,
                  bool natuerlich)
{
    // Grey world on the mid tones: the raw data has no white balance yet.
    float kr, kb;
    grauwelt(e, &kr, &kb);
    if (natuerlich) {
        // Only part of the way from daylight balance to grey: street lights
        // stay warm and the blue hour blue, as the eye keeps them.
        kr = std::pow(TAG_KR, 1.f - NATUR_ANTEIL) * std::pow(kr, NATUR_ANTEIL);
        kb = std::pow(TAG_KB, 1.f - NATUR_ANTEIL) * std::pow(kb, NATUR_ANTEIL);
    }
    // tonwerteEbenen() works on 0..255 with a fine histogram; bring the
    // bright end (lights excepted) to ~240 first.
    skalieren(e, 240.f / hellPunktEbenen(e));
    // Clip at white: blown lights would otherwise turn coloured once the
    // colour planes are blurred around them.
    if (!e.leer()) {
        const int n = e.w * e.h;
        nk_mal_klemmen(&e.r[0], n, kr, 255.f);
        nk_mal_klemmen(&e.g[0], n, 1.f, 255.f);
        nk_mal_klemmen(&e.b[0], n, kb, 255.f);
        nk_lichter_weiss(&e.r[0], &e.g[0], &e.b[0], n, 255.f);
        // the sensor's own primaries to sRGB: without it orange street
        // light comes out yellow-green and all colours pale
        if (natuerlich)
            nk_farbmatrix(&e.r[0], &e.g[0], &e.b[0], n, NACHT_MATRIX, 255.f);
    }
    glaetten(e, rFarbe, rLuma);
    return tonwerteEbenen(e, ziel, saettigung, natuerlich);
}

QImage entwickelnFuer(Ebenen &e, bool nacht, double ev, bool natuerlich)
{
    // The development brightens to a target mean on its own, which would
    // undo the compensation: scale the target with it (half a stop of
    // target per EV keeps +2 from washing out).
    const double k = std::pow(2.0, 0.5 * ev);
    if (nacht)
        return natuerlich ? entwickeln(e, 6, 0, qBound(0.08, 0.20 * k, 0.5), 1.0, true)
                          : entwickeln(e, 6, 0, qBound(0.08, 0.36 * k, 0.6), 0.85);
    return natuerlich ? entwickeln(e, 12, 1, qBound(0.08, 0.24 * k, 0.5), 0.9, true)
                      : entwickeln(e, 12, 1, qBound(0.08, 0.40 * k, 0.6), 0.7);
}

bool Stapler::hinzufuegen(const Ebenen &bild)
{
    if (bild.leer())
        return false;
    int dx = 0, dy = 0;
    if (m_bilder == 0) {
        m_referenz = helligkeitsBild(bild);
        m_summe.anlegen(bild.w, bild.h);
        m_anzahl.assign(bild.w * bild.h, 0);
    } else {
        if (bild.w != m_summe.w || bild.h != m_summe.h)
            return false;
        if (!verschiebungFinden(m_referenz, helligkeitsBild(bild), &dx, &dy))
            return false;
    }
    const int w = bild.w, h = bild.h;
    for (int y = 0; y < h; ++y) {
        const int qy = y + dy;
        if (qy < 0 || qy >= h)
            continue;
        const int x0 = qMax(0, -dx), x1 = qMin(w, w - dx);
        if (x1 <= x0)
            continue;
        const int i = y * w + x0, q = qy * w + x0 + dx;
        nk_stapel_zeile(&m_summe.r[i], &m_summe.g[i], &m_summe.b[i], &m_anzahl[i],
                        &bild.r[q], &bild.g[q], &bild.b[q], x1 - x0);
    }
    ++m_bilder;
    return true;
}

void Stapler::ergebnis(Ebenen &aus)
{
    aus = Ebenen();
    std::swap(aus, m_summe);
    if (!aus.leer()) {
        std::vector<float> kehrwert(aus.w * aus.h);
        nk_mitteln(&aus.r[0], &aus.g[0], &aus.b[0], &m_anzahl[0], aus.w * aus.h, &kehrwert[0]);
    }
    std::vector<unsigned char>().swap(m_anzahl);
    m_referenz = QImage();
    m_bilder = 0;
}

}

namespace Bildarbeit {

namespace {

// Little-endian TIFF directory with the values that do not fit in the
// entry collected behind it.
class Tiff {
public:
    explicit Tiff(quint32 ifdStart) : m_ifdStart(ifdStart) {}
    void kurz(quint16 tag, const std::vector<quint16> &v) { eintrag(tag, 3, v.size(), roh(v)); }
    void lang(quint16 tag, const std::vector<quint32> &v) { eintrag(tag, 4, v.size(), roh(v)); }
    void bytes(quint16 tag, const QByteArray &v) { eintrag(tag, 1, v.size(), v); }
    void undefiniert(quint16 tag, const QByteArray &v) { eintrag(tag, 7, v.size(), v); }
    void text(quint16 tag, const QByteArray &t) { QByteArray v = t; v.append('\0'); eintrag(tag, 2, v.size(), v); }
    void bruch(quint16 tag, const std::vector<double> &v, bool vorzeichen)
    {
        QByteArray d;
        for (size_t i = 0; i < v.size(); ++i) {
            const qint32 n = qint32(std::floor(v[i] * 1000000.0 + 0.5));
            d.append(roh(std::vector<quint32>(1, quint32(vorzeichen ? n : qMax(n, 0)))));
            d.append(roh(std::vector<quint32>(1, 1000000u)));
        }
        eintrag(tag, vorzeichen ? 10 : 5, v.size(), d);
    }
    // Directory + overflow data; the image data follows at datenStart().
    QByteArray fertig(quint32 *datenStart)
    {
        std::sort(m_eintraege.begin(), m_eintraege.end());
        const quint32 n = quint32(m_eintraege.size());
        quint32 ueberlauf = m_ifdStart + 2 + 12 * n + 4;
        QByteArray ifd, extra;
        ifd.append(roh(std::vector<quint16>(1, quint16(n))));
        for (size_t i = 0; i < m_eintraege.size(); ++i) {
            const E &e = m_eintraege[i];
            ifd.append(roh(std::vector<quint16>(1, e.tag)));
            ifd.append(roh(std::vector<quint16>(1, e.typ)));
            ifd.append(roh(std::vector<quint32>(1, e.anzahl)));
            if (e.daten.size() <= 4) {
                QByteArray v = e.daten;
                v.append(QByteArray(4 - v.size(), '\0'));
                ifd.append(v);
            } else {
                ifd.append(roh(std::vector<quint32>(1, ueberlauf + quint32(extra.size()))));
                extra.append(e.daten);
                if (extra.size() & 1)
                    extra.append('\0');
            }
        }
        ifd.append(roh(std::vector<quint32>(1, 0u)));
        *datenStart = ueberlauf + quint32(extra.size());
        return ifd + extra;
    }

private:
    struct E {
        quint16 tag, typ;
        quint32 anzahl;
        QByteArray daten;
        bool operator<(const E &o) const { return tag < o.tag; }
    };
    template <typename T> static QByteArray roh(const std::vector<T> &v)
    {
        QByteArray d;
        for (size_t i = 0; i < v.size(); ++i)
            for (size_t b = 0; b < sizeof(T); ++b)
                d.append(char((quint64(v[i]) >> (8 * b)) & 0xff));
        return d;
    }
    void eintrag(quint16 tag, quint16 typ, size_t anzahl, const QByteArray &daten)
    {
        E e = { tag, typ, quint32(anzahl), daten };
        m_eintraege.push_back(e);
    }
    quint32 m_ifdStart;
    std::vector<E> m_eintraege;
};

// A LONG entry of a finished (little endian) directory set afterwards, for
// offsets only known once the directory size is.
void eintragSetzen(QByteArray &kopf, quint16 tag, quint32 wert)
{
    const int n = static_cast<uchar>(kopf.at(0)) | (static_cast<uchar>(kopf.at(1)) << 8);
    for (int i = 0; i < n; ++i) {
        const int o = 2 + 12 * i;
        const int t = static_cast<uchar>(kopf.at(o)) | (static_cast<uchar>(kopf.at(o + 1)) << 8);
        if (t == tag)
            for (int b = 0; b < 4; ++b)
                kopf[o + 8 + b] = char((wert >> (8 * b)) & 0xff);
    }
}

}  // namespace

// The N9 sensor's colour matrices (XYZ -> camera) as FCam writes them into
// its DNGs: standard light A and D65.
static const double FARBMATRIX_A[9] = {
    1.695773, -0.439954, -0.192030, -0.195382, 1.193479, -0.019554, 0.114296, 0.279116, 0.548873 };
static const double FARBMATRIX_D65[9] = {
    1.120267, -0.394820, -0.050598, -0.434112, 1.190921, 0.140938, -0.204917, 0.526836, 0.590666 };

bool jpegSpeichern(const QImage &bild, const QString &pfad, int qualitaet, const Aufnahmeinfo &info)
{
    QByteArray jpeg;
    {
        QBuffer puffer(&jpeg);
        puffer.open(QIODevice::WriteOnly);
        if (!bild.save(&puffer, "JPEG", qualitaet))
            return false;
    }
    if (jpeg.size() < 4 || uchar(jpeg.at(0)) != 0xff || uchar(jpeg.at(1)) != 0xd8)
        return false;

    // Exif = a little TIFF: IFD0 (camera, time, description) -> Exif IFD
    const QByteArray zeit =
        QDateTime::currentDateTime().toString(QLatin1String("yyyy:MM:dd HH:mm:ss")).toLatin1();
    Tiff t0(8);
    if (!info.beschreibung.isEmpty())
        t0.text(270, info.beschreibung.toUtf8());
    t0.text(271, "Nokia");
    t0.text(272, "N9");
    t0.kurz(274, std::vector<quint16>(1, 1));
    t0.text(305, "Nachtkamera");
    t0.text(306, zeit);
    t0.lang(34665, std::vector<quint32>(1, 0));     // Exif IFD, set below
    quint32 exifStart = 0;
    QByteArray ifd0 = t0.fertig(&exifStart);
    eintragSetzen(ifd0, 34665, exifStart);
    Tiff t1(exifStart);
    if (info.belichtungUs > 0)
        t1.bruch(33434, std::vector<double>(1, info.belichtungUs / 1e6), false);
    t1.bruch(33437, std::vector<double>(1, 2.2), false);     // f/2.2, fixed
    if (info.iso > 0)
        t1.kurz(34855, std::vector<quint16>(1, quint16(qMin(info.iso, 65535))));
    t1.undefiniert(36864, QByteArray("0230", 4));
    t1.text(36867, zeit);
    t1.text(36868, zeit);
    quint32 ende = 0;
    QByteArray tiff("II*\0\x08\0\0\0", 8);
    tiff += ifd0;
    tiff += t1.fertig(&ende);

    const int laenge = 2 + 6 + tiff.size();
    if (laenge > 0xffff)
        return false;
    QByteArray app1;
    app1.append(char(0xff)).append(char(0xe1));
    app1.append(char(laenge >> 8)).append(char(laenge & 0xff));
    app1.append(QByteArray("Exif\0\0", 6));
    app1 += tiff;
    // after SOI and Qt's JFIF APP0, if there
    int pos = 2;
    if (uchar(jpeg.at(2)) == 0xff && uchar(jpeg.at(3)) == 0xe0 && jpeg.size() > 6)
        pos = 4 + ((uchar(jpeg.at(4)) << 8) | uchar(jpeg.at(5)));
    jpeg.insert(pos, app1);

    QFile datei(pfad);
    if (!datei.open(QIODevice::WriteOnly))
        return false;
    const bool ok = datei.write(jpeg) == jpeg.size();
    datei.close();
    if (!ok)
        datei.remove();
    return ok;
}

bool linearDng(const Ebenen &e, float weiss, int bilder, const QString &pfad)
{
    if (e.leer())
        return false;
    // 16 bit with headroom for the averaged fractions: white at weiss * f
    const float f = float(qMin(64.0, 65535.0 / qMax(1.f, weiss * 1.07f)));
    float kr, kb;
    grauwelt(e, &kr, &kb);
    // neutral in camera space = 1 / white balance gains, largest = 1
    double n[3] = { 1.0 / kr, 1.0, 1.0 / kb };
    const double nmax = qMax(n[0], qMax(n[1], n[2]));
    std::vector<double> neutral;
    for (int i = 0; i < 3; ++i)
        neutral.push_back(n[i] / nmax);

    const quint32 w = quint32(e.w), h = quint32(e.h);
    const quint32 groesse = w * h * 6;
    Tiff t(8);
    t.lang(254, std::vector<quint32>(1, 0));
    t.lang(256, std::vector<quint32>(1, w));
    t.lang(257, std::vector<quint32>(1, h));
    t.kurz(258, std::vector<quint16>(3, 16));
    t.kurz(259, std::vector<quint16>(1, 1));
    t.kurz(262, std::vector<quint16>(1, 34892));       // LinearRaw
    t.text(270, QString::fromLatin1("Nachtkamera: linear planes of %1 frame(s), 2x2 binned, "
                                    "before development").arg(bilder).toLatin1());
    t.text(271, "Nokia");
    t.text(272, "Nokia N9");
    t.kurz(274, std::vector<quint16>(1, 1));
    t.kurz(277, std::vector<quint16>(1, 3));
    t.lang(278, std::vector<quint32>(1, h));
    t.lang(279, std::vector<quint32>(1, groesse));
    t.kurz(284, std::vector<quint16>(1, 1));
    t.text(305, "Nachtkamera");
    t.text(306, QDateTime::currentDateTime().toString(QLatin1String("yyyy:MM:dd HH:mm:ss")).toLatin1());
    QByteArray version;
    version.append(char(1)).append(char(4)).append(char(0)).append(char(0));
    t.bytes(50706, version);
    version[1] = char(1);
    t.bytes(50707, version);
    t.text(50708, "Nokia N9");
    t.kurz(50714, std::vector<quint16>(3, 0));
    t.lang(50717, std::vector<quint32>(3, quint32(weiss * f + 0.5f)));
    t.bruch(50721, std::vector<double>(FARBMATRIX_A, FARBMATRIX_A + 9), true);
    t.bruch(50722, std::vector<double>(FARBMATRIX_D65, FARBMATRIX_D65 + 9), true);
    t.bruch(50728, neutral, false);
    t.kurz(50778, std::vector<quint16>(1, 17));
    t.kurz(50779, std::vector<quint16>(1, 21));
    // filled in once the directory size is known
    t.lang(273, std::vector<quint32>(1, 0));
    quint32 daten = 0;
    QByteArray kopf = t.fertig(&daten);
    eintragSetzen(kopf, 273, daten);    // the real strip offset

    QFile datei(pfad + QLatin1String(".tmp"));
    if (!datei.open(QIODevice::WriteOnly))
        return false;
    QByteArray anfang("II*\0", 4);
    anfang.append(char(8)).append(char(0)).append(char(0)).append(char(0));
    bool ok = datei.write(anfang) == 8 && datei.write(kopf) == kopf.size();
    std::vector<quint16> zeile(w * 3);
    for (quint32 y = 0; ok && y < h; ++y) {
        nk_u16_zeile(&e.r[y * w], &e.g[y * w], &e.b[y * w], int(w), f, &zeile[0]);
#if Q_BYTE_ORDER == Q_BIG_ENDIAN
        // the file says little endian
        for (quint32 i = 0; i < 3 * w; ++i)
            zeile[i] = quint16((zeile[i] >> 8) | (zeile[i] << 8));
#endif
        ok = datei.write(reinterpret_cast<const char *>(&zeile[0]), qint64(w) * 6) == qint64(w) * 6;
    }
    datei.close();
    if (!ok) {
        datei.remove();
        return false;
    }
    QFile::remove(pfad);
    return datei.rename(pfad);
}

// --- exposure fusion ----------------------------------------------------------

namespace {

enum Quelltyp { U8, U16, F32 };

void zeileLaden(const void *q, Quelltyp typ, int w, int y, float *aus)
{
    const long i = long(y) * w;
    if (typ == U8)
        nk_u8_zu_f(static_cast<const unsigned char *>(q) + i, w, aus);
    else if (typ == U16)
        nk_u16_zu_f(static_cast<const unsigned short *>(q) + i, w, aus);
    else
        std::memcpy(aus, static_cast<const float *>(q) + i, sizeof(float) * w);
}

// One pyramid step down: binomial filter, every second pixel and row.
void runter(const void *q, Quelltyp typ, int w, int h, std::vector<float> &aus)
{
    const int w2 = (w + 1) / 2, h2 = (h + 1) / 2;
    aus.resize(size_t(w2) * h2);
    std::vector<float> zeile(w + 4);
    std::vector<float> hz(5 * size_t(w2));
    int tag[5] = { -1, -1, -1, -1, -1 };
    for (int j = 0; j < h2; ++j) {
        const float *r[5];
        for (int t = 0; t < 5; ++t) {
            const int y = klemmen(2 * j + t - 2, 0, h - 1), s = y % 5;
            if (tag[s] != y) {
                zeileLaden(q, typ, w, y, &zeile[2]);
                zeile[0] = zeile[1] = zeile[2];
                zeile[w + 2] = zeile[w + 3] = zeile[w + 1];
                nk_runter_h(&zeile[2], w2, &hz[s * size_t(w2)]);
                tag[s] = y;
            }
            r[t] = &hz[s * size_t(w2)];
        }
        nk_runter_v(r[0], r[1], r[2], r[3], r[4], w2, &aus[j * size_t(w2)]);
    }
}

// One pyramid step up, a row at a time: the coarse level c (w2 x h2)
// expanded to fine width w.
class Hoch {
public:
    Hoch(const float *c, int w2, int h2, int w)
        : m_c(c), m_w2(w2), m_h2(h2), m_w(w), m_zeile(w2 + 2), m_hz(3 * size_t(w)), m_aus(w)
    {
        m_tag[0] = m_tag[1] = m_tag[2] = -1;
    }
    const float *zeile(int y)
    {
        const int j = y >> 1;
        if (y & 1)
            nk_hoch_v_ungerade(horizontal(j), horizontal(qMin(j + 1, m_h2 - 1)), m_w, &m_aus[0]);
        else
            nk_hoch_v_gerade(horizontal(qMax(j - 1, 0)), horizontal(j),
                             horizontal(qMin(j + 1, m_h2 - 1)), m_w, &m_aus[0]);
        return &m_aus[0];
    }
private:
    const float *horizontal(int j)
    {
        const int s = j % 3;
        if (m_tag[s] != j) {
            std::memcpy(&m_zeile[1], m_c + size_t(j) * m_w2, sizeof(float) * m_w2);
            m_zeile[0] = m_zeile[1];
            m_zeile[m_w2 + 1] = m_zeile[m_w2];
            nk_hoch_h(&m_zeile[1], m_w2, m_w, &m_hz[s * size_t(m_w)]);
            m_tag[s] = j;
        }
        return &m_hz[s * size_t(m_w)];
    }
    const float *m_c;
    int m_w2, m_h2, m_w;
    std::vector<float> m_zeile, m_hz, m_aus;
    int m_tag[3];
};

typedef std::vector<std::vector<unsigned char> > Ebenen8;
typedef std::vector<std::vector<unsigned short> > Ebenen16;

// Laplace pyramid blend of the planes ein (w x h, 0..255) with the weights
// gew (normalised to 65535 per pixel). gewHalb (optional): the weights one
// level down, i.e. for the half-size colour planes.
void fusionieren(const Ebenen8 &ein, const Ebenen16 &gew, int w, int h,
                 std::vector<unsigned char> &aus, Ebenen16 *gewHalb)
{
    const int k = int(ein.size());
    std::vector<int> ws(1, w), hs(1, h);
    while (ws.size() < 12 && (qMin(ws.back(), hs.back()) > 8 || (gewHalb && ws.size() == 1))) {
        ws.push_back((ws.back() + 1) / 2);
        hs.push_back((hs.back() + 1) / 2);
    }
    const int L = int(ws.size()) - 1;
    std::vector<std::vector<float> > akku(L + 1), g(L + 1), wg(L + 1);
    for (int l = 0; l <= L; ++l)
        akku[l].assign(size_t(ws[l]) * hs[l], 0.f);
    for (int j = 0; j < k; ++j) {
        for (int l = 1; l <= L; ++l) {
            if (l == 1) {
                runter(&ein[j][0], U8, w, h, g[1]);
                runter(&gew[j][0], U16, w, h, wg[1]);
            } else {
                runter(&g[l - 1][0], F32, ws[l - 1], hs[l - 1], g[l]);
                runter(&wg[l - 1][0], F32, ws[l - 1], hs[l - 1], wg[l]);
            }
        }
        if (gewHalb) {
            (*gewHalb)[j].resize(wg[1].size());
            nk_f_zu_u16(&wg[1][0], int(wg[1].size()), &(*gewHalb)[j][0]);
        }
        if (L == 0) {
            nk_band_u8(&akku[0][0], &ein[j][0], &gew[j][0], 0, w * h);
            continue;
        }
        {
            Hoch hoch(&g[1][0], ws[1], hs[1], w);
            for (int y = 0; y < h; ++y) {
                const size_t i = size_t(y) * w;
                nk_band_u8(&akku[0][i], &ein[j][i], &gew[j][i], hoch.zeile(y), w);
            }
        }
        for (int l = 1; l < L; ++l) {
            Hoch hoch(&g[l + 1][0], ws[l + 1], hs[l + 1], ws[l]);
            for (int y = 0; y < hs[l]; ++y) {
                const size_t i = size_t(y) * ws[l];
                nk_band_f(&akku[l][i], &g[l][i], &wg[l][i], hoch.zeile(y), ws[l]);
            }
        }
        nk_band_f(&akku[L][0], &g[L][0], &wg[L][0], 0, int(akku[L].size()));
    }
    g.clear();
    wg.clear();
    aus.resize(size_t(w) * h);
    for (int l = L - 1; l >= 0; --l) {
        Hoch hoch(&akku[l + 1][0], ws[l + 1], hs[l + 1], ws[l]);
        for (int y = 0; y < hs[l]; ++y) {
            const size_t i = size_t(y) * ws[l];
            if (l == 0)
                nk_addieren_u8(&akku[0][i], hoch.zeile(y), w, &aus[i]);
            else
                nk_addieren(&akku[l][i], hoch.zeile(y), ws[l]);
        }
        akku[l + 1] = std::vector<float>();
    }
    if (L == 0) {
        const std::vector<float> null(w, 0.f);
        for (int y = 0; y < h; ++y)
            nk_addieren_u8(&akku[0][size_t(y) * w], &null[0], w, &aus[size_t(y) * w]);
    }
}

// Histogram equalisation: frames of different exposure become comparable
// for the alignment (the order of brightnesses stays, the scale goes).
std::vector<unsigned char> angleichTabelle(const std::vector<unsigned char> &y)
{
    std::vector<double> hist(256, 0.0);
    for (size_t i = 0; i < y.size(); i += 3)
        hist[y[i]] += 1.0;
    std::vector<unsigned char> lut(256);
    double summe = 0, gesamt = 0;
    for (int v = 0; v < 256; ++v)
        gesamt += hist[v];
    for (int v = 0; v < 256; ++v) {
        // middle of the bin, so a flat clipped area lands mid-range of its share
        const double mitte = summe + 0.5 * hist[v];
        summe += hist[v];
        lut[v] = (unsigned char) qBound(0, int(255.0 * mitte / qMax(gesamt, 1.0) + 0.5), 255);
    }
    return lut;
}

QImage halbesGrau(const std::vector<unsigned char> &y, int w, int h,
                  const std::vector<unsigned char> &lut)
{
    const int w2 = w / 2, h2 = h / 2;
    QImage aus(w2, h2, QImage::Format_RGB32);
    for (int j = 0; j < h2; ++j) {
        const unsigned char *a = &y[size_t(2 * j) * w], *b = a + w;
        QRgb *d = reinterpret_cast<QRgb *>(aus.scanLine(j));
        for (int i = 0; i < w2; ++i) {
            const int v = lut[(a[2 * i] + a[2 * i + 1] + b[2 * i] + b[2 * i + 1] + 2) >> 2];
            d[i] = qRgb(v, v, v);
        }
    }
    return aus;
}

// Mean difference of the equalised brightnesses, ref(x, y) against
// bild(x + dx, y + dy), every 4th pixel of the inner part.
double vergleich(const std::vector<unsigned char> &ref, const std::vector<unsigned char> &lr,
                 const std::vector<unsigned char> &bild, const std::vector<unsigned char> &lb,
                 int w, int h, int dx, int dy)
{
    const int rand = 32;
    const int x0 = qMax(rand, rand - dx), x1 = qMin(w - rand, w - rand - dx);
    const int y0 = qMax(rand, rand - dy), y1 = qMin(h - rand, h - rand - dy);
    long long summe = 0, n = 0;
    for (int y = y0; y < y1; y += 4) {
        const unsigned char *a = &ref[size_t(y) * w], *b = &bild[size_t(y + dy) * w + dx];
        for (int x = x0; x < x1; x += 4) {
            summe += std::abs(int(lr[a[x]]) - int(lb[b[x]]));
            ++n;
        }
    }
    return n ? double(summe) / n : 1e18;
}

// p(x, y) = p(x + dx, y + dy), edges repeated
template <typename T>
void verschieben(std::vector<T> &p, int w, int h, int dx, int dy)
{
    if (dx == 0 && dy == 0)
        return;
    std::vector<T> neu(p.size());
    const int x0 = klemmen(-dx, 0, w), x1 = klemmen(w - dx, 0, w);
    for (int y = 0; y < h; ++y) {
        const T *q = &p[size_t(klemmen(y + dy, 0, h - 1)) * w];
        T *d = &neu[size_t(y) * w];
        if (x1 > x0)
            std::memcpy(d + x0, q + x0 + dx, sizeof(T) * (x1 - x0));
        for (int x = 0; x < x0; ++x)
            d[x] = q[klemmen(x + dx, 0, w - 1)];
        for (int x = qMax(x1, x0); x < w; ++x)
            d[x] = q[klemmen(x + dx, 0, w - 1)];
    }
    p.swap(neu);
}

// weight 0 where the shifted frame has no data
void randNullen(std::vector<unsigned short> &g, int w, int h, int dx, int dy)
{
    for (int y = 0; y < h; ++y) {
        unsigned short *d = &g[size_t(y) * w];
        if (y + dy < 0 || y + dy >= h) {
            std::memset(d, 0, sizeof(unsigned short) * w);
            continue;
        }
        for (int x = 0; x < w; ++x)
            if (x + dx < 0 || x + dx >= w)
                d[x] = 0;
    }
}

}  // namespace

bool Belichtungsfusion::hinzufuegen(const unsigned char *rgb, int breite, int hoehe, int zeilenBytes)
{
    const int w = breite, h = hoehe;
    if (w < 64 || h < 64 || (!m_y.empty() && (w != m_w || h != m_h)))
        return false;
    try {
        static float lut[256];
        static bool lutFertig = false;
        if (!lutFertig) {
            // Mertens' well-exposedness, sigma 0.2
            for (int v = 0; v < 256; ++v) {
                const double d = v / 255.0 - 0.5;
                lut[v] = float(std::exp(-d * d / (2 * 0.2 * 0.2)));
            }
            lutFertig = true;
        }
        const int w2 = (w + 1) / 2, h2 = (h + 1) / 2;
        std::vector<unsigned char> y(size_t(w) * h), cb(size_t(w2) * h2), cr(size_t(w2) * h2);
        std::vector<unsigned short> g(size_t(w) * h);
        std::vector<float> cb0(w), cr0(w), cb1(w), cr1(w);
        for (int z = 0; z < h; z += 2) {
            const size_t i = size_t(z) * w;
            nk_rgb_ycc_zeile(rgb + size_t(z) * zeilenBytes, w, lut, &y[i], &cb0[0], &cr0[0], &g[i]);
            if (z + 1 < h) {
                nk_rgb_ycc_zeile(rgb + size_t(z + 1) * zeilenBytes, w, lut, &y[i + w], &cb1[0],
                                 &cr1[0], &g[i + w]);
            } else {
                cb1 = cb0;
                cr1 = cr0;
            }
            nk_halb_zeile(&cb0[0], &cb1[0], w, &cb[size_t(z / 2) * w2]);
            nk_halb_zeile(&cr0[0], &cr1[0], w, &cr[size_t(z / 2) * w2]);
        }
        const std::vector<unsigned char> lut8 = angleichTabelle(y);
        if (m_y.empty()) {
            m_w = w;
            m_h = h;
            m_referenz = halbesGrau(y, w, h, lut8);
            m_refLut = lut8;
        } else {
            // coarse on half size, then +-1 px on full size
            int dx = 0, dy = 0;
            const bool passt = verschiebungFinden(m_referenz, halbesGrau(y, w, h, lut8), &dx, &dy);
            int bx = 2 * dx, by = 2 * dy;
            double bester = 1e18;
            for (int j = -1; j <= 1; ++j)
                for (int i = -1; i <= 1; ++i) {
                    const double a = vergleich(m_y[0], m_refLut, y, lut8, w, h,
                                               2 * dx + i, 2 * dy + j);
                    if (a < bester) {
                        bester = a;
                        bx = 2 * dx + i;
                        by = 2 * dy + j;
                    }
                }
            qWarning("nachtkamera: HDR-Bild %d versetzt um %d,%d (Abweichung %.1f%s)",
                     int(m_y.size()) + 1, bx, by, bester, passt ? "" : ", unsicher");
            verschieben(y, w, h, bx, by);
            verschieben(g, w, h, bx, by);
            randNullen(g, w, h, bx, by);
            const int hx = bx >= 0 ? (bx + 1) / 2 : -((1 - bx) / 2);
            const int hy = by >= 0 ? (by + 1) / 2 : -((1 - by) / 2);
            verschieben(cb, w2, h2, hx, hy);
            verschieben(cr, w2, h2, hx, hy);
        }
        m_y.push_back(std::vector<unsigned char>());
        m_y.back().swap(y);
        m_cb.push_back(std::vector<unsigned char>());
        m_cb.back().swap(cb);
        m_cr.push_back(std::vector<unsigned char>());
        m_cr.back().swap(cr);
        m_gew.push_back(std::vector<unsigned short>());
        m_gew.back().swap(g);
        return true;
    } catch (const std::bad_alloc &) {
        qWarning("nachtkamera: HDR: kein Speicher für Bild %d", int(m_y.size()) + 1);
        return false;
    }
}

QImage Belichtungsfusion::ergebnis(double saettigung)
{
    QImage aus;
    const int k = int(m_y.size()), w = m_w, h = m_h;
    if (k == 0)
        return aus;
    try {
        {
            std::vector<unsigned short *> z(k);
            std::vector<float> summe(w);
            for (int y = 0; y < h; ++y) {
                for (int j = 0; j < k; ++j)
                    z[j] = &m_gew[j][size_t(y) * w];
                nk_gewichte_normieren(&z[0], k, w, &summe[0]);
            }
        }
        const int w2 = (w + 1) / 2, h2 = (h + 1) / 2;
        Ebenen16 gewHalb(k);
        std::vector<unsigned char> y, cb, cr;
        fusionieren(m_y, m_gew, w, h, y, &gewHalb);
        Ebenen8().swap(m_y);
        Ebenen16().swap(m_gew);
        fusionieren(m_cb, gewHalb, w2, h2, cb, 0);
        Ebenen8().swap(m_cb);
        fusionieren(m_cr, gewHalb, w2, h2, cr, 0);
        Ebenen8().swap(m_cr);
        aus = QImage(w, h, QImage::Format_RGB32);
        if (aus.isNull())
            return aus;
        // In the dark even the bright frame stays dark (gain and time at
        // their limits): lift the result so its bright end (0.5 % above)
        // sits near white, linear in light, at most 6x; then a mild gamma
        // if the mean is still very low.
        unsigned char kurve[256];
        {
            std::vector<int> hist(256, 0);
            for (size_t i = 0; i < y.size(); i += 3)
                ++hist[y[i]];
            const double gezaehlt = double((y.size() + 2) / 3);
            int oben = 255;
            for (double lauf = 0; oben > 0; --oben) {
                lauf += hist[oben];
                if (lauf > gezaehlt * 0.005)
                    break;
            }
            const double lin = std::pow(qMax(oben, 1) / 255.0, 2.2);
            const double g = qBound(1.0, std::pow(235.0 / 255.0, 2.2) / lin, 6.0);
            double mittel = 0;
            for (int v = 0; v < 256; ++v)
                mittel += hist[v] * std::pow(qMin(1.0, std::pow(v / 255.0, 2.2) * g), 1 / 2.2);
            mittel /= gezaehlt;
            const double gamma = mittel > 0.01 && mittel < 0.12
                ? qBound(0.75, std::log(0.12) / std::log(mittel), 1.0) : 1.0;
            for (int v = 0; v < 256; ++v) {
                const double t = std::pow(qMin(1.0, std::pow(v / 255.0, 2.2) * g), gamma / 2.2);
                kurve[v] = (unsigned char)(255.0 * t + 0.5);
            }
            if (g > 1.01 || gamma < 0.99)
                qWarning("nachtkamera: HDR aufgehellt: x%.2f, Gamma %.2f", g, gamma);
        }
        for (int z = 0; z < h; ++z) {
            uint32_t *zeile = reinterpret_cast<uint32_t *>(aus.scanLine(z));
            nk_ycc_rgb_zeile(&y[size_t(z) * w], &cb[size_t(z / 2) * w2], &cr[size_t(z / 2) * w2],
                             w, float(saettigung), zeile);
            if (kurve[128] != 128)
                for (int x = 0; x < w; ++x) {
                    const uint32_t p = zeile[x];
                    zeile[x] = 0xff000000u | (uint32_t(kurve[(p >> 16) & 0xff]) << 16)
                        | (uint32_t(kurve[(p >> 8) & 0xff]) << 8) | kurve[p & 0xff];
                }
        }
    } catch (const std::bad_alloc &) {
        qWarning("nachtkamera: HDR: kein Speicher für die Fusion");
        aus = QImage();
    }
    Ebenen8().swap(m_y);
    Ebenen8().swap(m_cb);
    Ebenen8().swap(m_cr);
    Ebenen16().swap(m_gew);
    m_referenz = QImage();
    return aus;
}

}  // namespace Bildarbeit
