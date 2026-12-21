/* The pixel loops of Bildarbeit, in plain C99 so a current GCC can build
 * them with NEON (-O3 -ffast-math -ftree-vectorize -mfpu=neon): the N9's
 * Cortex-A8 runs float maths on its non-pipelined VFP otherwise, and the
 * Harmattan SDK's GCC 4.4 hardly vectorises. Both GCCs use the hard-float
 * calling convention, so the object links straight into the app.
 *
 * Nothing here allocates or calls the C library: scratch buffers come from
 * the caller. */
#ifndef NK_KERNE_H
#define NK_KERNE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 2x2 Bayer quads -> one pixel each, greens averaged. rx/ry: position of
 * red inside the quad (blue is opposite). Planes are (breite/2)x(hoehe/2). */
void nk_roh_halbieren(const uint16_t *roh, int breite, int hoehe, int zeilen_bytes,
                      int rx, int ry, float *r, float *g, float *b);

/* Sensor defects: a pixel far above its second brightest neighbour becomes
 * the mean of its neighbours without the brightest. zeile0/zeile1: w floats
 * each. Returns how many were replaced. */
int nk_hotpixel(float *p, int w, int h, float *zeile0, float *zeile1);

/* Two passes of a box blur of radius r (~ a gaussian), in place, edges
 * repeated. t: w*h floats, zeile: w + 2r + 1 floats, summe: w floats. */
void nk_kasten_weich(float *e, int w, int h, int r, float *t, float *zeile, float *summe);

/* Colour (difference to brightness) blurred with r_farbe, brightness with
 * r_luma (0 = keep detail). u, v: n floats; yw: n floats (only r_luma > 0);
 * t, zeile, summe as for nk_kasten_weich. */
void nk_glaetten(float *r, float *g, float *b, int w, int h, int r_farbe, int r_luma,
                 float *u, float *v, float *yw, float *t, float *zeile, float *summe);

/* One row of the levels step: per channel black/white point, gamma through
 * kurve (T+1 entries, 0..255), saturation s, packed as 0xffRRGGBB.
 * idx: 3n ints, wert: 3n floats of scratch. */
void nk_tonwerte_zeile(const float *r, const float *g, const float *b, int n,
                       const float *schwarz, const float *weiss, const float *kurve, int T,
                       float s, uint32_t *aus, int32_t *idx, float *wert);

/* Grey 0xffVVVVVV row of f * brightness. */
void nk_helligkeit_zeile(const float *r, const float *g, const float *b, int n, float f,
                         uint32_t *aus);

/* Stacking: one row of a frame added to the sums, the count raised. */
void nk_stapel_zeile(float *sr, float *sg, float *sb, uint8_t *anzahl,
                     const float *qr, const float *qg, const float *qb, int n);

/* Sums -> means (count 0 counts as 1). kehrwert: n floats of scratch. */
void nk_mitteln(float *r, float *g, float *b, const uint8_t *anzahl, int n, float *kehrwert);

/* p[i] = min(p[i] * f, grenze) */
void nk_mal_klemmen(float *p, int n, float f, float grenze);

/* Near grenze (the top 8 %) all channels fade to the largest: clipped
 * lights and snow under them come out white, not pink. */
void nk_lichter_weiss(float *r, float *g, float *b, int n, float grenze);

/* Camera RGB -> sRGB primaries: (r g b) = m (row major) * (r g b),
 * clamped to 0..grenze. */
void nk_farbmatrix(float *r, float *g, float *b, int n, const float *m, float grenze);

/* One row of 16-bit RGB (native byte order) from the planes times f. */
void nk_u16_zeile(const float *r, const float *g, const float *b, int n, float f,
                  uint16_t *aus);

/* --- exposure fusion (HDR mode) --------------------------------------------
 * Mertens, Kautz, Van Reeth 2007: every frame gets a weight per pixel (how
 * well exposed it is there), the frames are blended band by band on Laplace
 * pyramids so the seams between them vanish. The pyramid filter is the
 * 5-tap binomial (1 4 6 4 1)/16. Row kernels; the planes and their
 * memory belong to the caller. */

/* One row of RGB24 (FCam's demosaic) to brightness y (0..255), colour
 * differences cb/cr (around 0) and the exposure weight 0..65535: product
 * over the channels of gew_lut[value] (256 floats, 0..1). */
void nk_rgb_ycc_zeile(const uint8_t *rgb, int n, const float *gew_lut,
                      uint8_t *y, float *cb, float *cr, uint16_t *gew);

/* Two full rows of a colour difference -> one half-width row (2x2 mean,
 * +128, 0..255). n: full width; aus: (n+1)/2. */
void nk_halb_zeile(const float *a, const float *b, int n, uint8_t *aus);

/* Weights of k frames made to sum to 65535 per pixel (each +1 first, so a
 * pixel no frame exposes well gets the plain mean). summe: n floats. */
void nk_gewichte_normieren(uint16_t *const *gew, int k, int n, float *summe);

void nk_u8_zu_f(const uint8_t *q, int n, float *aus);
void nk_u16_zu_f(const uint16_t *q, int n, float *aus);
/* rounded, 0..65535 */
void nk_f_zu_u16(const float *q, int n, uint16_t *aus);

/* Pyramid down, horizontal: aus[i] = binomial around p[2i]; p[-2] .. p[2*n2+1]
 * must be readable (edges repeated by the caller). */
void nk_runter_h(const float *p, int n2, float *aus);
/* Pyramid down, vertical: binomial of five rows. */
void nk_runter_v(const float *r0, const float *r1, const float *r2, const float *r3,
                 const float *r4, int n, float *aus);
/* Pyramid up, horizontal: coarse row c (c[-1] .. c[n2] readable) to n fine
 * pixels: even (c[i-1] + 6c[i] + c[i+1]) / 8, odd (c[i] + c[i+1]) / 2. */
void nk_hoch_h(const float *c, int n2, int n, float *aus);
/* Pyramid up, vertical: even fine rows (a + 6b + c) / 8, odd ones (a + b) / 2. */
void nk_hoch_v_gerade(const float *a, const float *b, const float *c, int n, float *aus);
void nk_hoch_v_ungerade(const float *a, const float *b, int n, float *aus);

/* Blend steps: akku += gew / 65535 * (q - e). e = NULL: without the
 * expanded coarser level (the coarsest band). */
void nk_band_u8(float *akku, const uint8_t *q, const uint16_t *gew, const float *e, int n);
void nk_band_f(float *akku, const float *q, const float *gew, const float *e, int n);
/* Collapse: akku += e; the finest level straight to 0..255. */
void nk_addieren(float *akku, const float *e, int n);
void nk_addieren_u8(const float *akku, const float *e, int n, uint8_t *aus);

/* Brightness plus half-width colour differences (as nk_halb_zeile wrote
 * them) back to 0xffRRGGBB, colour scaled by saettigung. */
void nk_ycc_rgb_zeile(const uint8_t *y, const uint8_t *cb, const uint8_t *cr, int n,
                      float saettigung, uint32_t *aus);

#ifdef __cplusplus
}
#endif

#endif
