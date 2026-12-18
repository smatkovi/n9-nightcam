// Image processing for the night modes. Plain loops over QImage scanlines,
// C++98 (the Harmattan toolchain is GCC 4.4), no Qt GUI beyond QImage, so the
// same file builds on the PC for tests (tools/test-bildarbeit.sh).
#ifndef BILDARBEIT_H
#define BILDARBEIT_H

#include <QImage>
#include <QString>
#include <QStringList>

namespace Bildarbeit {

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
