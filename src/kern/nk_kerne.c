/* See nk_kerne.h. Written as simple loops over restrict pointers so GCC's
 * vectoriser turns them into NEON; branches are selects (fmaxf/fminf and
 * ?: on values), divisions are multiplications by a reciprocal. */
#include "nk_kerne.h"

#define R restrict

static inline int klemmen(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float fmax_(float a, float b) { return a > b ? a : b; }
static inline float fmin_(float a, float b) { return a < b ? a : b; }

void nk_roh_halbieren(const uint16_t *roh, int breite, int hoehe, int zeilen_bytes,
                      int rx, int ry, float *R r, float *R g, float *R b)
{
    const int w = breite / 2, h = hoehe / 2;
    const int bx = 1 - rx, by = 1 - ry;
    const char *basis = (const char *) roh;
    for (int y = 0; y < h; ++y) {
        const uint16_t *z0 = (const uint16_t *) (basis + (long) (2 * y) * zeilen_bytes);
        const uint16_t *z1 = (const uint16_t *) (basis + (long) (2 * y + 1) * zeilen_bytes);
        const uint16_t *R zr = ry ? z1 : z0;    /* row with red */
        const uint16_t *R zb = by ? z1 : z0;    /* row with blue */
        float *R dr = r + (long) y * w, *R dg = g + (long) y * w, *R db = b + (long) y * w;
        for (int x = 0; x < w; ++x) {
            dr[x] = zr[2 * x + rx];
            db[x] = zb[2 * x + bx];
            dg[x] = 0.5f * ((float) zr[2 * x + bx] + (float) zb[2 * x + rx]);
        }
    }
}

/* One row: d (row y, written) from copies o/m of rows y-1/y and row y+1. */
static int hotpixel_zeile(float *R d, const float *R o, const float *R m, const float *R u, int w)
{
    int ersetzt = 0;
    for (int x = 1; x < w - 1; ++x) {
        const float v = m[x];
        const float nb0 = o[x - 1], nb1 = o[x], nb2 = o[x + 1], nb3 = m[x - 1],
                    nb4 = m[x + 1], nb5 = u[x - 1], nb6 = u[x], nb7 = u[x + 1];
        /* largest and second largest neighbour: two defects side by side
         * must not protect each other, a real light has >= 2 bright ones */
        float mx = 0.f, mx2 = 0.f;
#define NB(t) mx2 = fmax_(mx2, fmin_(mx, t)); mx = fmax_(mx, t);
        NB(nb0) NB(nb1) NB(nb2) NB(nb3) NB(nb4) NB(nb5) NB(nb6) NB(nb7)
#undef NB
        const float rest = (nb0 + nb1 + nb2 + nb3 + nb4 + nb5 + nb6 + nb7 - mx) * (1.f / 7.f);
        const int heiss = v > 3.f * mx2 + 16.f;
        d[x] = heiss ? rest : v;
        ersetzt += heiss;
    }
    return ersetzt;
}

int nk_hotpixel(float *p, int w, int h, float *zeile0, float *zeile1)
{
    int ersetzt = 0;
    if (w < 3 || h < 3)
        return 0;
    for (int x = 0; x < w; ++x)
        zeile0[x] = p[x];
    for (int y = 1; y + 1 < h; ++y) {
        /* zeile0 = original row y-1; row y is still original in p */
        float *d = p + (long) y * w;
        for (int x = 0; x < w; ++x)
            zeile1[x] = d[x];
        ersetzt += hotpixel_zeile(d, zeile0, zeile1, p + (long) (y + 1) * w, w);
        float *tausch = zeile0;
        zeile0 = zeile1;
        zeile1 = tausch;
    }
    return ersetzt;
}

void nk_kasten_weich(float *R e, int w, int h, int r, float *R t, float *R zeile, float *R summe)
{
    if (r <= 0 || w <= 0 || h <= 0)
        return;
    const float k = 1.f / (2.f * r + 1.f);
    for (int durchgang = 0; durchgang < 2; ++durchgang) {
        /* horizontal: prefix sums of the edge-padded row (the only serial
         * part, one add per pixel), then window = difference */
        for (int y = 0; y < h; ++y) {
            const float *R s = e + (long) y * w;
            float *R d = t + (long) y * w;
            float lauf = 0.f;
            zeile[0] = 0.f;
            for (int j = 0; j < w + 2 * r; ++j) {
                lauf += s[klemmen(j - r, 0, w - 1)];
                zeile[j + 1] = lauf;
            }
            for (int x = 0; x < w; ++x)
                d[x] = (zeile[x + 2 * r + 1] - zeile[x]) * k;
        }
        /* vertical: running sum per column, all columns at once */
        for (int x = 0; x < w; ++x)
            summe[x] = 0.f;
        for (int i = -r; i <= r; ++i) {
            const float *R s = t + (long) klemmen(i, 0, h - 1) * w;
            for (int x = 0; x < w; ++x)
                summe[x] += s[x];
        }
        for (int y = 0; y < h; ++y) {
            float *R d = e + (long) y * w;
            const float *R plus = t + (long) klemmen(y + r + 1, 0, h - 1) * w;
            const float *R minus = t + (long) klemmen(y - r, 0, h - 1) * w;
            for (int x = 0; x < w; ++x) {
                d[x] = summe[x] * k;
                summe[x] += plus[x] - minus[x];
            }
        }
    }
}

#define LUMA(r, g, b) (0.299f * (r) + 0.587f * (g) + 0.114f * (b))

void nk_glaetten(float *R r, float *R g, float *R b, int w, int h, int r_farbe, int r_luma,
                 float *R u, float *R v, float *R yw, float *R t, float *R zeile, float *R summe)
{
    const long n = (long) w * h;
    for (long i = 0; i < n; ++i) {
        const float y = LUMA(r[i], g[i], b[i]);
        u[i] = b[i] - y;
        v[i] = r[i] - y;
    }
    nk_kasten_weich(u, w, h, r_farbe, t, zeile, summe);
    nk_kasten_weich(v, w, h, r_farbe, t, zeile, summe);
    if (r_luma > 0) {
        for (long i = 0; i < n; ++i)
            yw[i] = LUMA(r[i], g[i], b[i]);
        nk_kasten_weich(yw, w, h, r_luma, t, zeile, summe);
        for (long i = 0; i < n; ++i) {
            const float y = yw[i];
            const float rr = y + v[i], bb = y + u[i];
            r[i] = rr;
            b[i] = bb;
            g[i] = (y - 0.299f * rr - 0.114f * bb) * (1.f / 0.587f);
        }
    } else {
        for (long i = 0; i < n; ++i) {
            const float y = LUMA(r[i], g[i], b[i]);
            const float rr = y + v[i], bb = y + u[i];
            r[i] = rr;
            b[i] = bb;
            g[i] = (y - 0.299f * rr - 0.114f * bb) * (1.f / 0.587f);
        }
    }
}

void nk_tonwerte_zeile(const float *R r, const float *R g, const float *R b, int n,
                       const float *schwarz, const float *weiss, const float *R kurve, int T,
                       float s, uint32_t *R aus, int32_t *R idx, float *R wert)
{
    const float *R k[3] = { r, g, b };
    for (int c = 0; c < 3; ++c) {
        const float *R p = k[c];
        const float sw = schwarz[c], f = (float) T / (weiss[c] - schwarz[c]);
        int32_t *R ix = idx + c * n;
        for (int x = 0; x < n; ++x) {
            float q = (p[x] - sw) * f;
            q = q < 0.f ? 0.f : (q > (float) T ? (float) T : q);
            ix[x] = (int32_t) q;
        }
    }
    /* the gamma table: a gather, stays scalar (integer loads only) */
    for (int i = 0; i < 3 * n; ++i)
        wert[i] = kurve[idx[i]];
    const float *R wr = wert, *R wg = wert + n, *R wb = wert + 2 * n;
    for (int x = 0; x < n; ++x) {
        const float l = LUMA(wr[x], wg[x], wb[x]);
        float fr = l + (wr[x] - l) * s + 0.5f;
        float fg = l + (wg[x] - l) * s + 0.5f;
        float fb = l + (wb[x] - l) * s + 0.5f;
        fr = fr < 0.f ? 0.f : (fr > 255.f ? 255.f : fr);
        fg = fg < 0.f ? 0.f : (fg > 255.f ? 255.f : fg);
        fb = fb < 0.f ? 0.f : (fb > 255.f ? 255.f : fb);
        aus[x] = 0xff000000u | ((uint32_t) fr << 16) | ((uint32_t) fg << 8) | (uint32_t) fb;
    }
}

void nk_helligkeit_zeile(const float *R r, const float *R g, const float *R b, int n, float f,
                         uint32_t *R aus)
{
    for (int x = 0; x < n; ++x) {
        float v = f * LUMA(r[x], g[x], b[x]);
        v = v < 0.f ? 0.f : (v > 255.f ? 255.f : v);
        const uint32_t q = (uint32_t) v;
        aus[x] = 0xff000000u | (q * 0x010101u);
    }
}

void nk_stapel_zeile(float *R sr, float *R sg, float *R sb, uint8_t *R anzahl,
                     const float *R qr, const float *R qg, const float *R qb, int n)
{
    for (int x = 0; x < n; ++x) {
        sr[x] += qr[x];
        sg[x] += qg[x];
        sb[x] += qb[x];
    }
    for (int x = 0; x < n; ++x)
        anzahl[x] = (uint8_t) (anzahl[x] + 1);
}

void nk_mitteln(float *R r, float *R g, float *R b, const uint8_t *R anzahl, int n, float *R kehrwert)
{
    float tabelle[256];
    tabelle[0] = 1.f;
    for (int i = 1; i < 256; ++i)
        tabelle[i] = 1.f / (float) i;
    for (int i = 0; i < n; ++i)
        kehrwert[i] = tabelle[anzahl[i]];
    for (int i = 0; i < n; ++i) {
        r[i] *= kehrwert[i];
        g[i] *= kehrwert[i];
        b[i] *= kehrwert[i];
    }
}

void nk_mal_klemmen(float *R p, int n, float f, float grenze)
{
    for (int i = 0; i < n; ++i) {
        const float v = p[i] * f;
        p[i] = v > grenze ? grenze : v;
    }
}

void nk_u16_zeile(const float *R r, const float *R g, const float *R b, int n, float f,
                  uint16_t *R aus)
{
    for (int x = 0; x < n; ++x) {
        float q0 = r[x] * f + 0.5f, q1 = g[x] * f + 0.5f, q2 = b[x] * f + 0.5f;
        q0 = q0 < 0.f ? 0.f : (q0 > 65535.f ? 65535.f : q0);
        q1 = q1 < 0.f ? 0.f : (q1 > 65535.f ? 65535.f : q1);
        q2 = q2 < 0.f ? 0.f : (q2 > 65535.f ? 65535.f : q2);
        aus[3 * x] = (uint16_t) q0;
        aus[3 * x + 1] = (uint16_t) q1;
        aus[3 * x + 2] = (uint16_t) q2;
    }
}
