#!/bin/sh
# PC preview of qml/ with a stand-in camera item (tools/probe/probe.cpp).
# Needs an X display, e.g. Xvfb :7 -screen 0 854x480x24 &  DISPLAY=:7
#   tools/probe.sh BACKGROUND.png OUT.png [modus 0-3] [busy 0/1]
set -e
cd "$(dirname "$0")/.."
QT=${QT_DESKTOP:-$HOME/QtSDK/Desktop/Qt/4.8.1/gcc}
KOMP=${QT_KOMPONENTEN:-$HOME/QtSDK/Desktop/Qt/474/gcc}
OUT=${TMPDIR:-/tmp}/nightcam-probe
mkdir -p "$OUT"
if [ ! -x "$OUT/probe" ] || [ tools/probe/probe.cpp -nt "$OUT/probe" ]; then
    "$QT/bin/moc" tools/probe/probe.cpp -o "$OUT/probe.moc"
    INC="-I$QT/include -I$OUT"
    for m in QtCore QtGui QtDeclarative; do INC="$INC -I$QT/include/$m"; done
    g++ -D_GLIBCXX_USE_CXX11_ABI=0 -fPIC -O1 -w $INC tools/probe/probe.cpp -o "$OUT/probe" \
        -L"$QT/lib" -lQtDeclarative -lQtGui -lQtCore -Wl,-rpath,"$QT/lib"
fi
# qt.conf next to the binary: the components plugin finds its theme under
# PREFIX/harmattanthemes of the desktop part of the QtSDK.
cat > "$OUT/qt.conf" <<CONF
[Paths]
Prefix=$KOMP
Imports=$KOMP/imports
Plugins=$QT/plugins
Libraries=$QT/lib
CONF
export KOMP_IMPORTS="$KOMP/imports" QMLDIR="$(pwd)/qml" M_FORCE_LOCAL_THEME=1 LD_LIBRARY_PATH="$QT/lib"
exec "$OUT/probe" "$@" 2>&1 | grep -vE "LocalThemeDaemonClient|^\s*$|Cannot open file|Failed to get image from provider"
