#!/bin/sh
# Builds and runs tools/test-bildarbeit.cpp on the PC (desktop Qt 4.8.1 from the QtSDK).
set -e
cd "$(dirname "$0")/.."
QT=${QT_DESKTOP:-$HOME/QtSDK/Desktop/Qt/4.8.1/gcc}
OUT=${TMPDIR:-/tmp}/nightcam-test
mkdir -p "$OUT"
if [ ! -x "$OUT/test" ] || [ src/Bildarbeit.cpp -nt "$OUT/test" ] || [ tools/test-bildarbeit.cpp -nt "$OUT/test" ] \
        || [ src/kern/nk_kerne.c -nt "$OUT/test" ]; then
    gcc -std=c99 -O2 -ffast-math -Wall -c src/kern/nk_kerne.c -o "$OUT/nk_kerne.o"
    g++ -D_GLIBCXX_USE_CXX11_ABI=0 -O2 -w -I"$QT/include" -I"$QT/include/QtCore" -I"$QT/include/QtGui" \
        tools/test-bildarbeit.cpp src/Bildarbeit.cpp "$OUT/nk_kerne.o" -o "$OUT/test" \
        -L"$QT/lib" -lQtGui -lQtCore -Wl,-rpath,"$QT/lib"
fi
export QT_PLUGIN_PATH="$QT/plugins"
exec "$OUT/test" "$@"
