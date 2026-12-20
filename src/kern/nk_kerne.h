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

/* One row of 16-bit RGB (native byte order) from the planes times f. */
void nk_u16_zeile(const float *r, const float *g, const float *b, int n, float f,
                  uint16_t *aus);

#ifdef __cplusplus
}
#endif

#endif
