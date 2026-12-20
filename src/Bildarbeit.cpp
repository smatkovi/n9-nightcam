#include "Bildarbeit.h"

#include <QDateTime>
#include <QFile>
#include <QImageReader>
#include <algorithm>
#include <cmath>
#include <cstdlib>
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

// Two passes of a box blur ~ a gaussian, in place.
void kastenWeichF(std::vector<float> &e, int w, int h, int r)
{
    if (r <= 0)
        return;
    std::vector<float> t(e.size());
    const float fenster = 2.f * r + 1.f;
    for (int durchgang = 0; durchgang < 2; ++durchgang) {
        for (int y = 0; y < h; ++y) {
            const float *s = &e[y * w];
            float *d = &t[y * w];
            float summe = 0;
            for (int i = -r; i <= r; ++i)
                summe += s[klemmen(i, 0, w - 1)];
            for (int x = 0; x < w; ++x) {
                d[x] = summe / fenster;
                summe += s[klemmen(x + r + 1, 0, w - 1)] - s[klemmen(x - r, 0, w - 1)];
            }
        }
        std::vector<float> summe(w, 0.f);
        for (int i = -r; i <= r; ++i) {
            const float *s = &t[klemmen(i, 0, h - 1) * w];
            for (int x = 0; x < w; ++x)
                summe[x] += s[x];
        }
        for (int y = 0; y < h; ++y) {
            float *d = &e[y * w];
            const float *plus = &t[klemmen(y + r + 1, 0, h - 1) * w];
            const float *minus = &t[klemmen(y - r, 0, h - 1) * w];
            for (int x = 0; x < w; ++x) {
                d[x] = summe[x] / fenster;
                summe[x] += plus[x] - minus[x];
            }
        }
    }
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
    std::vector<float> u(n), v(n);
    for (int i = 0; i < n; ++i) {
        const float y = lumaVon(e.r[i], e.g[i], e.b[i]);
        u[i] = e.b[i] - y;
        v[i] = e.r[i] - y;
    }
    kastenWeichF(u, e.w, e.h, rFarbe);
    kastenWeichF(v, e.w, e.h, rFarbe);
    std::vector<float> yw;
    if (rLuma > 0) {
        yw.resize(n);
        for (int i = 0; i < n; ++i)
            yw[i] = lumaVon(e.r[i], e.g[i], e.b[i]);
        kastenWeichF(yw, e.w, e.h, rLuma);
    }
    for (int i = 0; i < n; ++i) {
        const float y = rLuma > 0 ? yw[i] : lumaVon(e.r[i], e.g[i], e.b[i]);
        e.r[i] = y + v[i];
        e.b[i] = y + u[i];
        e.g[i] = (y - 0.299f * e.r[i] - 0.114f * e.b[i]) / 0.587f;
    }
}

// Per channel black point 0.3 % and white point 99.7 % (takes out the blue
// cast of twilight too), then a gamma that brings the mean to ziel (0..1),
// then colour scaled by saettigung. Values in are 0..255 floats.
QImage tonwerteEbenen(const Ebenen &e, double ziel, double saettigung)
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
    const float s = float(saettigung);
    for (int y = 0; y < e.h; ++y) {
        QRgb *d = reinterpret_cast<QRgb *>(aus.scanLine(y));
        for (int x = 0; x < e.w; ++x) {
            const int i = y * e.w + x;
            float w3[3];
            for (int c = 0; c < 3; ++c) {
                float t = ((*k[c])[i] - schwarz[c]) / (weiss[c] - schwarz[c]);
                t = t < 0 ? 0 : (t > 1 ? 1 : t);
                w3[c] = kurve[int(t * T)];
            }
            const float l = lumaVon(w3[0], w3[1], w3[2]);
            d[x] = qRgb(klemmen(int(l + (w3[0] - l) * s + 0.5f), 0, 255),
                        klemmen(int(l + (w3[1] - l) * s + 0.5f), 0, 255),
                        klemmen(int(l + (w3[2] - l) * s + 0.5f), 0, 255));
        }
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
    const int bx = 1 - rx, by = 1 - ry;
    const char *basis = reinterpret_cast<const char *>(roh);
    for (int y = 0; y < aus.h; ++y) {
        const unsigned short *z[2] = {
            reinterpret_cast<const unsigned short *>(basis + (2 * y) * zeilenBytes),
            reinterpret_cast<const unsigned short *>(basis + (2 * y + 1) * zeilenBytes)
        };
        float *r = &aus.r[y * aus.w], *g = &aus.g[y * aus.w], *b = &aus.b[y * aus.w];
        for (int x = 0; x < aus.w; ++x) {
            const int x2 = 2 * x;
            r[x] = z[ry][x2 + rx];
            b[x] = z[by][x2 + bx];
            g[x] = 0.5f * (z[ry][x2 + bx] + z[by][x2 + rx]);
        }
    }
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
    int ersetzt = 0;
    std::vector<float> zeile0(p.begin(), p.begin() + w), zeile1(w);
    for (int y = 1; y + 1 < h; ++y) {
        // zeile0 = original row y-1; row y is still original in p
        std::copy(p.begin() + y * w, p.begin() + (y + 1) * w, zeile1.begin());
        const float *o = &zeile0[0], *m = &zeile1[0], *u = &p[(y + 1) * w];
        float *d = &p[y * w];
        for (int x = 1; x + 1 < w; ++x) {
            const float v = m[x];
            // largest and second largest neighbour: two defects side by side
            // must not protect each other, a real light has >= 2 bright ones
            const float nb[8] = { o[x - 1], o[x], o[x + 1], m[x - 1], m[x + 1],
                                  u[x - 1], u[x], u[x + 1] };
            float mx = 0.f, mx2 = 0.f;
            for (int k = 0; k < 8; ++k) {
                if (nb[k] > mx) {
                    mx2 = mx;
                    mx = nb[k];
                } else if (nb[k] > mx2) {
                    mx2 = nb[k];
                }
            }
            if (v > 3.f * mx2 + 16.f) {
                // mean of the neighbours without the largest one
                d[x] = (nb[0] + nb[1] + nb[2] + nb[3] + nb[4] + nb[5] + nb[6] + nb[7] - mx)
                    / 7.f;
                ++ersetzt;
            }
        }
        zeile0.swap(zeile1);
    }
    return ersetzt;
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
    for (int i = 0; i < e.w * e.h; ++i) {
        e.r[i] *= f;
        e.g[i] *= f;
        e.b[i] *= f;
    }
}

}  // namespace

QImage helligkeitsBild(const Ebenen &e)
{
    const float f = 220.f / hellPunktEbenen(e);
    QImage aus(e.w, e.h, QImage::Format_RGB32);
    for (int y = 0; y < e.h; ++y) {
        QRgb *d = reinterpret_cast<QRgb *>(aus.scanLine(y));
        for (int x = 0; x < e.w; ++x) {
            const int i = y * e.w + x;
            const int v = klemmen(int(f * lumaVon(e.r[i], e.g[i], e.b[i])), 0, 255);
            d[x] = qRgb(v, v, v);
        }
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

QImage entwickeln(Ebenen &e, int rFarbe, int rLuma, double ziel, double saettigung)
{
    // Grey world on the mid tones: the raw data has no white balance yet.
    float kr, kb;
    grauwelt(e, &kr, &kb);
    // tonwerteEbenen() works on 0..255 with a fine histogram; bring the
    // bright end (lights excepted) to ~240 first.
    skalieren(e, 240.f / hellPunktEbenen(e));
    // Clip at white: blown lights would otherwise turn coloured once the
    // colour planes are blurred around them.
    for (int i = 0; i < e.w * e.h; ++i) {
        e.r[i] = qMin(e.r[i] * kr, 255.f);
        e.g[i] = qMin(e.g[i], 255.f);
        e.b[i] = qMin(e.b[i] * kb, 255.f);
    }
    glaetten(e, rFarbe, rLuma);
    return tonwerteEbenen(e, ziel, saettigung);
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
        for (int x = x0; x < x1; ++x) {
            const int i = y * w + x, q = qy * w + x + dx;
            m_summe.r[i] += bild.r[q];
            m_summe.g[i] += bild.g[q];
            m_summe.b[i] += bild.b[q];
            ++m_anzahl[i];
        }
    }
    ++m_bilder;
    return true;
}

void Stapler::ergebnis(Ebenen &aus)
{
    aus = Ebenen();
    std::swap(aus, m_summe);
    for (int i = 0; i < aus.w * aus.h; ++i) {
        const float n = m_anzahl[i] ? float(m_anzahl[i]) : 1.f;
        aus.r[i] /= n;
        aus.g[i] /= n;
        aus.b[i] /= n;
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

}  // namespace

// The N9 sensor's colour matrices (XYZ -> camera) as FCam writes them into
// its DNGs: standard light A and D65.
static const double FARBMATRIX_A[9] = {
    1.695773, -0.439954, -0.192030, -0.195382, 1.193479, -0.019554, 0.114296, 0.279116, 0.548873 };
static const double FARBMATRIX_D65[9] = {
    1.120267, -0.394820, -0.050598, -0.434112, 1.190921, 0.140938, -0.204917, 0.526836, 0.590666 };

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
    {
        // the real strip offset into the StripOffsets entry
        const int n = static_cast<uchar>(kopf.at(0)) | (static_cast<uchar>(kopf.at(1)) << 8);
        for (int i = 0; i < n; ++i) {
            const int o = 2 + 12 * i;
            const int tag = static_cast<uchar>(kopf.at(o)) | (static_cast<uchar>(kopf.at(o + 1)) << 8);
            if (tag == 273)
                for (int b = 0; b < 4; ++b)
                    kopf[o + 8 + b] = char((daten >> (8 * b)) & 0xff);
        }
    }

    QFile datei(pfad + QLatin1String(".tmp"));
    if (!datei.open(QIODevice::WriteOnly))
        return false;
    QByteArray anfang("II*\0", 4);
    anfang.append(char(8)).append(char(0)).append(char(0)).append(char(0));
    bool ok = datei.write(anfang) == 8 && datei.write(kopf) == kopf.size();
    std::vector<quint16> zeile(w * 3);
    for (quint32 y = 0; ok && y < h; ++y) {
        const float *r = &e.r[y * w], *g = &e.g[y * w], *b = &e.b[y * w];
        for (quint32 x = 0; x < w; ++x) {
            const float v[3] = { r[x] * f, g[x] * f, b[x] * f };
            for (int c = 0; c < 3; ++c) {
                const float q = v[c] < 0.f ? 0.f : (v[c] > 65535.f ? 65535.f : v[c]);
                const quint16 u = quint16(q + 0.5f);
                // little endian on disk whatever the CPU (the N9 is LE anyway)
                reinterpret_cast<uchar *>(&zeile[x * 3 + c])[0] = uchar(u & 0xff);
                reinterpret_cast<uchar *>(&zeile[x * 3 + c])[1] = uchar(u >> 8);
            }
        }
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

}  // namespace Bildarbeit
