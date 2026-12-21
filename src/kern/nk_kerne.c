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

void nk_lichter_weiss(float *R r, float *R g, float *R b, int n, float grenze)
{
    const float ab = 0.92f * grenze, f = 1.f / (0.08f * grenze);
    for (int i = 0; i < n; ++i) {
        const float m = fmax_(r[i], fmax_(g[i], b[i]));
        const float k = fmin_(fmax_((m - ab) * f, 0.f), 1.f);
        r[i] += (m - r[i]) * k;
        g[i] += (m - g[i]) * k;
        b[i] += (m - b[i]) * k;
    }
}

void nk_farbmatrix(float *R r, float *R g, float *R b, int n, const float *m, float grenze)
{
    const float m0 = m[0], m1 = m[1], m2 = m[2], m3 = m[3], m4 = m[4], m5 = m[5],
                m6 = m[6], m7 = m[7], m8 = m[8];
    for (int i = 0; i < n; ++i) {
        const float a = r[i], c = g[i], d = b[i];
        r[i] = fmin_(fmax_(m0 * a + m1 * c + m2 * d, 0.f), grenze);
        g[i] = fmin_(fmax_(m3 * a + m4 * c + m5 * d, 0.f), grenze);
        b[i] = fmin_(fmax_(m6 * a + m7 * c + m8 * d, 0.f), grenze);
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

/* --- exposure fusion ------------------------------------------------------- */

void nk_rgb_ycc_zeile(const uint8_t *R rgb, int n, const float *R gew_lut,
                      uint8_t *R y, float *R cb, float *R cr, uint16_t *R gew)
{
    for (int x = 0; x < n; ++x) {
        const float r = rgb[3 * x], g = rgb[3 * x + 1], b = rgb[3 * x + 2];
        const float l = 0.299f * r + 0.587f * g + 0.114f * b;
        /* Clipped lights come out of the white balance coloured (R and B
         * at 255, G lower: pink). Near clipping, fade to white. */
        const float m = fmax_(r, fmax_(g, b));
        const float k = fmin_(fmax_((m - 235.f) * (1.f / 17.f), 0.f), 1.f);
        const float ly = l + (m - l) * k;
        y[x] = (uint8_t) (ly + 0.5f);
        cb[x] = 0.564f * (b - l) * (1.f - k);
        cr[x] = 0.713f * (r - l) * (1.f - k);
    }
    /* table look-ups: not vectorised, kept out of the loop above */
    for (int x = 0; x < n; ++x)
        gew[x] = (uint16_t) (65535.f * gew_lut[rgb[3 * x]] * gew_lut[rgb[3 * x + 1]]
                             * gew_lut[rgb[3 * x + 2]]);
}

void nk_halb_zeile(const float *R a, const float *R b, int n, uint8_t *R aus)
{
    const int n2 = n / 2;
    for (int i = 0; i < n2; ++i) {
        const float v = 128.5f + 0.25f * (a[2 * i] + a[2 * i + 1] + b[2 * i] + b[2 * i + 1]);
        aus[i] = (uint8_t) fmin_(fmax_(v, 0.f), 255.f);
    }
    if (n & 1) {
        const float v = 128.5f + 0.5f * (a[n - 1] + b[n - 1]);
        aus[n2] = (uint8_t) fmin_(fmax_(v, 0.f), 255.f);
    }
}

void nk_gewichte_normieren(uint16_t *const *gew, int k, int n, float *R summe)
{
    for (int x = 0; x < n; ++x)
        summe[x] = 0.f;
    for (int j = 0; j < k; ++j) {
        const uint16_t *R w = gew[j];
        for (int x = 0; x < n; ++x)
            summe[x] += (float) w[x] + 1.f;
    }
    for (int x = 0; x < n; ++x)
        summe[x] = 65535.f / summe[x];
    for (int j = 0; j < k; ++j) {
        uint16_t *R w = gew[j];
        for (int x = 0; x < n; ++x)
            w[x] = (uint16_t) fmin_(((float) w[x] + 1.f) * summe[x] + 0.5f, 65535.f);
    }
}

void nk_u8_zu_f(const uint8_t *R q, int n, float *R aus)
{
    for (int x = 0; x < n; ++x)
        aus[x] = q[x];
}

void nk_u16_zu_f(const uint16_t *R q, int n, float *R aus)
{
    for (int x = 0; x < n; ++x)
        aus[x] = q[x];
}

void nk_f_zu_u16(const float *R q, int n, uint16_t *R aus)
{
    for (int x = 0; x < n; ++x)
        aus[x] = (uint16_t) fmin_(fmax_(q[x] + 0.5f, 0.f), 65535.f);
}

void nk_runter_h(const float *R p, int n2, float *R aus)
{
    for (int i = 0; i < n2; ++i)
        aus[i] = 0.0625f * (p[2 * i - 2] + p[2 * i + 2])
               + 0.25f * (p[2 * i - 1] + p[2 * i + 1]) + 0.375f * p[2 * i];
}

void nk_runter_v(const float *R r0, const float *R r1, const float *R r2, const float *R r3,
                 const float *R r4, int n, float *R aus)
{
    for (int x = 0; x < n; ++x)
        aus[x] = 0.0625f * (r0[x] + r4[x]) + 0.25f * (r1[x] + r3[x]) + 0.375f * r2[x];
}

void nk_hoch_h(const float *R c, int n2, int n, float *R aus)
{
    const int paare = n / 2;     /* fine pixels 2i and 2i+1, both inside */
    (void) n2;
    for (int i = 0; i < paare; ++i) {
        aus[2 * i] = 0.125f * (c[i - 1] + c[i + 1]) + 0.75f * c[i];
        aus[2 * i + 1] = 0.5f * (c[i] + c[i + 1]);
    }
    if (n & 1) {
        const int i = paare;
        aus[2 * i] = 0.125f * (c[i - 1] + c[i + 1]) + 0.75f * c[i];
    }
}

void nk_hoch_v_gerade(const float *R a, const float *R b, const float *R c, int n, float *R aus)
{
    for (int x = 0; x < n; ++x)
        aus[x] = 0.125f * (a[x] + c[x]) + 0.75f * b[x];
}

void nk_hoch_v_ungerade(const float *R a, const float *R b, int n, float *R aus)
{
    for (int x = 0; x < n; ++x)
        aus[x] = 0.5f * (a[x] + b[x]);
}

void nk_band_u8(float *R akku, const uint8_t *R q, const uint16_t *R gew, const float *R e, int n)
{
    const float k = 1.f / 65535.f;
    if (e) {
        for (int x = 0; x < n; ++x)
            akku[x] += k * (float) gew[x] * ((float) q[x] - e[x]);
    } else {
        for (int x = 0; x < n; ++x)
            akku[x] += k * (float) gew[x] * (float) q[x];
    }
}

void nk_band_f(float *R akku, const float *R q, const float *R gew, const float *R e, int n)
{
    const float k = 1.f / 65535.f;
    if (e) {
        for (int x = 0; x < n; ++x)
            akku[x] += k * gew[x] * (q[x] - e[x]);
    } else {
        for (int x = 0; x < n; ++x)
            akku[x] += k * gew[x] * q[x];
    }
}

void nk_addieren(float *R akku, const float *R e, int n)
{
    for (int x = 0; x < n; ++x)
        akku[x] += e[x];
}

void nk_addieren_u8(const float *R akku, const float *R e, int n, uint8_t *R aus)
{
    for (int x = 0; x < n; ++x)
        aus[x] = (uint8_t) fmin_(fmax_(akku[x] + e[x] + 0.5f, 0.f), 255.f);
}

static inline uint32_t ycc_pixel(float l, float u, float v)
{
    const float r = fmin_(fmax_(l + 1.402f * v + 0.5f, 0.f), 255.f);
    const float g = fmin_(fmax_(l - 0.344f * u - 0.714f * v + 0.5f, 0.f), 255.f);
    const float b = fmin_(fmax_(l + 1.772f * u + 0.5f, 0.f), 255.f);
    return 0xff000000u | ((uint32_t) r << 16) | ((uint32_t) g << 8) | (uint32_t) b;
}

void nk_ycc_rgb_zeile(const uint8_t *R y, const uint8_t *R cb, const uint8_t *R cr, int n,
                      float saettigung, uint32_t *R aus)
{
    /* in pairs that share their colour, so the loop has no index halving */
    const int paare = n / 2;
    for (int i = 0; i < paare; ++i) {
        const float u = saettigung * ((float) cb[i] - 128.f);
        const float v = saettigung * ((float) cr[i] - 128.f);
        aus[2 * i] = ycc_pixel(y[2 * i], u, v);
        aus[2 * i + 1] = ycc_pixel(y[2 * i + 1], u, v);
    }
    if (n & 1) {
        const float u = saettigung * ((float) cb[paare] - 128.f);
        const float v = saettigung * ((float) cr[paare] - 128.f);
        aus[n - 1] = ycc_pixel(y[n - 1], u, v);
    }
}
